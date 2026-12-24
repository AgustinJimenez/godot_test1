// The checks of the hand grab lab that drive its sliders and the pickup (what each one tests is in the header).
#include "lab_hand_grab_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
constexpr double CLIP_LIMIT = 2.0; // mm: the deepest one part of the hand's skin may go into another
constexpr double THUMB_LIMIT = 9.5; // mm: and the thumb's middle and end bones into a finger (the thumb lies on the index in a fist: soft flesh)
constexpr double PALM_LIMIT = 3.0; // mm: and a finger's skin into the palm
constexpr double WRIST_FLEX = 60.0, WRIST_SIDE = 30.0; // deg a wrist bends to the palm or the back, and sideways
constexpr double WRIST_BREAK = 100.0; // deg: a wrist folded like this is a fault, not a reach that is awkward
const char *const FINGERS_FIRST[] = { "Index", "Middle", "Ring", "Pinky", "Thumb" };

double number(const Dictionary &p_of, const Variant &p_key) {
	return p_of.get(p_key, 0.0);
}

Vector3 rounded(const Vector3 &p_at) {
	return p_at.snapped(Vector3(0.01, 0.01, 0.01));
}
} // namespace

void HandGrabLab::verdict() {
	UtilityFunctions::print(vformat("%s %s%s", check_name, failures.is_empty() ? "PASS" : "FAIL ", String("; ").join(failures)));
	get_tree()->quit(failures.is_empty() ? 0 : 1);
}

LabTask HandGrabLab::close_hand(double p_share, int p_frames) {
	grip_manual = true;
	grip_slider->set_value(p_share);
	co_await lab_physics_frames(this, p_frames);
}

// The item on the pedestal, picked up; ends some frames after the hands are free again.
LabTask HandGrabLab::pick_up_and_settle(String p_id, int p_after, Depths *p_seen) {
	reset_item(p_id);
	co_await lab_physics_frames(this, 5);
	hands->pick_up(pickup);
	const auto look = [&] {
		if (p_seen != nullptr) {
			clip_deepest(*p_seen);
		}
	};
	for (int i = 0; i < 1500 && hands->get_mode() != PlayerItemHands::IDLE; i++) {
		co_await lab_physics_frame(this);
		look();
	}
	for (int i = 0; i < p_after; i++) {
		co_await lab_physics_frame(this);
		look();
	}
}

// --- the fingers against the palm ---

LabTask HandGrabLab::palm_check() {
	check_name = "PALM_CHECK";
	PlayerHandHoldIKModifier *ik = hand();
	ik->set_palm_check_on(true);
	for (const double share : { 0.5, 0.75, 1.0 }) {
		co_await close_hand(share, 90);
		palm_report(vformat("empty hand closed to %.2f of a fist", share));
	}
	String deepest, angles;
	for (const char *digit : FINGERS_FIRST) {
		const Array bones = ik->get_debug_palm_clip().get(String(digit) + "_bones", Array());
		if (lab_is_finger(digit) && bones.size() == 3) {
			deepest += vformat("  %s middle bone %.1f end bone %.1f", digit, bones[1], bones[2]);
		}
		const Array fist = PlayerHandHoldIKModifier::fist_flexion_table()[digit], relief = ik->get__fist_relief().get(digit, Array::make(0.0, 0.0, 0.0)); // (less what the palm took off)
		const auto bend = [&](int p_joint) { return Math::rad_to_deg((double)fist[p_joint] - (double)relief[p_joint]); };
		angles += vformat("  %s %.0f/%.0f/%.0f", digit, bend(0), bend(1), bend(2));
	}
	UtilityFunctions::print("PALM_CHECK deepest into the palm per bone (mm):", deepest);
	UtilityFunctions::print("PALM_CHECK fist joint angles (knuckle/middle/end, degrees):", angles);
	grip_manual = false;
	for (const String &id : items) {
		if (id != "none") {
			co_await pick_up_and_settle(id, 240);
			palm_report("holding " + id);
		}
	}
	verdict();
}

// Per digit: the deepest mm into the palm / the vertices deeper than 1 mm / than 3 mm; then the thumb into the fingers; then how the hand covers the handle it holds.
void HandGrabLab::palm_report(const String &p_label) {
	const Dictionary clip = hand()->get_debug_palm_clip(), cover = hand()->get_debug_coverage();
	if (clip.is_empty()) {
		UtilityFunctions::print(vformat("PALM_CHECK %s: not measured", p_label));
		return;
	}
	String line;
	double worst = 0.0;
	for (const char *digit : FINGERS_FIRST) {
		const Array entry = clip.get(digit, Array::make(0.0, 0, 0));
		line += vformat("  %s %.1f/%d/%d", digit, entry[0], entry[1], entry[2]);
		worst = MAX(worst, (double)entry[0]);
	}
	const Dictionary thumb = clip.get("thumb_in_fingers", Dictionary());
	const Array per_bone = thumb.get("per_bone", Array());
	const double into_finger = per_bone.size() == 3 ? MAX((double)per_bone[1], (double)per_bone[2]) : 0.0;
	UtilityFunctions::print(vformat("PALM_CHECK %s:%s bones %s  | thumb into the %s finger %.1f mm (%d vertices > 1.5 mm) per thumb bone %s", p_label, line, clip.get("Thumb_bones", Array()), thumb.get("finger", "-"), number(thumb, "deepest"),
									thumb.get("count", 0), per_bone),
			vformat("  (palm vertices %d)", clip.get("palm_vertices", 0)));
	if (into_finger > THUMB_LIMIT) {
		fail(vformat("%s: the thumb is %.1f mm into a finger", p_label, into_finger));
	}
	if (worst > PALM_LIMIT) {
		fail(vformat("%s: %.1f mm into the palm", p_label, worst));
	}
	if (cover.is_empty()) {
		return;
	}
	const Array slices = cover["slices"], who = cover["who"], palm = cover["palm"], map = cover["map"], thumb_bones = cover["thumb_bones"];
	String nearest, palm_line;
	PackedStringArray thumb_line, rows;
	int touching = 0, near = 0;
	for (int64_t i = 0; i < slices.size(); i++) {
		nearest += vformat(" %s%.0f", String(who[i]).left(2), (double)slices[i] * 1000.0);
	}
	for (int64_t i = 0; i < palm.size(); i++) {
		palm_line += (double)palm[i] > 0.05 ? String(" -") : vformat(" %.0f", (double)palm[i] * 1000.0);
	}
	for (int64_t i = 0; i < thumb_bones.size(); i++) {
		thumb_line.push_back(vformat("%.1f", (double)thumb_bones[i] * 1000.0));
	}
	for (int64_t i = 0; i < map.size(); i++) {
		const String row = map[i];
		rows.push_back(row);
		touching += row.count("#");
		near += row.count("+");
	}
	UtilityFunctions::print("COVERAGE surface map (a row per 8 mm along the handle, a character per 15 degrees round it; # touching, + within 8 mm, . farther):\n", String("\n").join(rows));
	UtilityFunctions::print(vformat("COVERAGE_THUMB %s: nearest skin per thumb bone (mm) %s", p_label, String("/").join(thumb_line)));
	UtilityFunctions::print(vformat("COVERAGE_CELLS %s: touching %d, within 8 mm %d", p_label, touching, near));
	UtilityFunctions::print("COVERAGE palm only per slice (mm):", palm_line);
	UtilityFunctions::print(vformat("COVERAGE %s: %d of %d slices of 8 mm without contact (gap > 2 mm), the closest skin per slice (mm):%s", p_label, cover["bad"], (int)slices.size(), nearest));
}

// --- the hand's skin against itself ---

void HandGrabLab::clip_deepest(Depths &r_into) const {
	const Dictionary clip = hand()->get_debug_skin_clip(); // "Thumb>Index": mm, "Thumb>Index@": where
	const Array keys = clip.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const String pair = keys[i];
		if (pair.contains(">") && !pair.ends_with("@") && !pair.ends_with("^") && (double)clip[keys[i]] > r_into[pair].first) {
			r_into[pair] = { clip[keys[i]], clip.get(pair + String("@"), Array()) };
		}
	}
}

void HandGrabLab::clip_report(const String &p_label, const Depths &p_seen) {
	double worst = 0.0;
	String worst_pair = "-", line;
	for (const auto &entry : p_seen) {
		const double depth = entry.second.first;
		if (depth > worst) {
			worst = depth;
			worst_pair = entry.first;
		}
		if (depth > 0.5) {
			line += vformat("  %s %.1f%s", entry.first, depth, entry.second.second);
		}
	}
	UtilityFunctions::print(vformat("CLIP_SWEEP %s: worst %s %.1f mm |%s", p_label, worst_pair, worst, line));
	if (worst > CLIP_LIMIT) {
		fail(vformat("%s: %s %.1f mm", p_label, worst_pair, worst));
	}
}

LabTask HandGrabLab::clip_sweep() {
	check_name = "CLIP_SWEEP";
	PlayerHandHoldIKModifier *ik = hand();
	ik->set_skin_clip_on(true);
	for (int tenth = 0; tenth <= 10; tenth++) {
		co_await close_hand(tenth * 0.1, 60);
		Depths seen;
		for (int i = 0; i < 30; i++) {
			co_await lab_physics_frame(this);
			clip_deepest(seen);
		}
		PackedStringArray relief;
		const Array taken = ik->get__fist_relief().get("Index", Array());
		for (int64_t i = 0; i < taken.size(); i++) {
			relief.push_back(vformat("%.0f", Math::rad_to_deg((double)taken[i])));
		}
		clip_report(vformat("empty hand %.2f (index relief %s deg)", tenth * 0.1, String("/").join(relief)), seen);
	}
	UtilityFunctions::print("FIST_THUMB ", ik->get_debug_fist_thumb(), " gap ", ik->get_debug_fist_gap());
	co_await close_hand(0.0, 60); // (the items are picked up by an open hand, as in the game)
	grip_manual = false;
	for (const String &id : items) {
		if (id == "none") {
			continue;
		}
		Depths taking, holding, swinging;
		co_await pick_up_and_settle(id, 240, &taking);
		for (int i = 0; i < 60; i++) { // (the grip has settled)
			co_await lab_physics_frame(this);
			clip_deepest(holding);
		}
		UtilityFunctions::print(vformat("CLIP_SWEEP %s: fingers fanned out for their neighbours %s rad (grip %.2f, looks %d)", id, ik->get__spread_extra(), ik->get__grip_amount(), ik->get__spread_checks()));
		clip_report("picking up " + id, taking);
		clip_report("holding " + id, holding);
		if (hands->can_swing() && hands->swing_carried()) { // (the grip must hold through a blow)
			for (int i = 0; i < 120; i++) {
				co_await lab_physics_frame(this);
				clip_deepest(swinging);
			}
			clip_report("swinging " + id, swinging);
		}
	}
	verdict();
}

// --- the flesh against the extended hand ---

LabTask HandGrabLab::deform_check() {
	PlayerHandHoldIKModifier *ik = hand();
	ik->set_relax_scale(0.0);
	co_await lab_physics_frames(this, 120);
	skin.keep_extended();
	for (const double share : { 0.25, 0.5, 0.75, 1.0 }) {
		ik->set_relax_scale(share);
		co_await lab_physics_frames(this, 120);
		UtilityFunctions::print(vformat("DEFORM_CHECK relaxed pose %.2f: %s", share, skin.deformation()));
	}
	ik->set_relax_scale(PlayerHandHoldIKModifier::relax_scale_default());
	for (const String &id : items) {
		co_await pick_up_and_settle(id, 120);
		UtilityFunctions::print(vformat("DEFORM_CHECK holding %s: %s", id, skin.deformation()));
	}
	ik->set_active(false);
	co_await lab_physics_frames(this, 10);
	UtilityFunctions::print("DEFORM_CHECK animation as it is: ", skin.deformation());
	get_tree()->quit();
}

// The bends (knuckle / middle / end joint, in the plane each digit bends in) of the clips that hold something in the hand, with the hand modifier off.
LabTask HandGrabLab::clip_fingers() {
	Skeleton3D *skeleton = player->skeleton;
	PlayerHandHoldIKModifier *ik = hand();
	ik->set_relax_scale(0.0);
	co_await lab_physics_frames(this, 120);
	skin.keep_extended();
	ik->set_active(false);
	for (const char *clip : { "", "Pistol_Idle", "Pistol_Aim_Neutral", "Sword_Idle", "Idle_Shield", "Walk_Carry", "Spell_Simple_Idle" }) {
		const bool current = String(clip).is_empty();
		if (!current) {
			player->body->play_debug_anim(clip, 0.0);
		}
		co_await lab_physics_frames(this, current ? 5 : 45);
		String line;
		const Vector3 normal = ik->_palm_normal(skeleton, "right");
		for (const char *digit : FINGERS_FIRST) {
			std::vector<Vector3> points = { skeleton->get_bone_global_pose(skin.bone("RightHand")).origin };
			TypedArray<int> chain;
			for (int joint = 1; joint <= 4; joint++) {
				const int bone = skin.digit_bone(digit, joint);
				if (bone >= 0) {
					chain.push_back(bone);
					points.push_back(skeleton->get_bone_global_pose(bone).origin);
				}
			}
			if (chain.size() == 3) {
				points.push_back(ik->_virtual_tip(skeleton, chain));
			}
			const Vector3 axis = (points[2] - points[1]).normalized().cross(normal).normalized();
			PackedStringArray bends;
			for (int k = 0; k < 3; k++) {
				bends.push_back(vformat("%.0f", Math::rad_to_deg((double)ik->_hinge_angle(points[k + 1] - points[k], points[k + 2] - points[k + 1], axis))));
			}
			line += vformat("  %s %s", digit, String("/").join(bends));
		}
		UtilityFunctions::print(vformat("CLIP_FINGERS %s%s", current ? "(current idle)" : clip, line));
		UtilityFunctions::print("   deformation: ", skin.deformation());
	}
	String relaxed;
	for (const char *digit : FINGERS_FIRST) {
		const Array bends = PlayerHandHoldIKModifier::relax_flexion_table()[digit];
		relaxed += vformat("  %s %.0f/%.0f/%.0f", digit, Math::rad_to_deg((double)bends[0]), Math::rad_to_deg((double)bends[1]), Math::rad_to_deg((double)bends[2]));
	}
	UtilityFunctions::print("CLIP_FINGERS (the relaxed hand's targets)", relaxed);
	get_tree()->quit();
}

// The joints of each digit and its tip in the hand's own frame, mm from the wrist: along the fingers, out of the palm, across it.
LabTask HandGrabLab::fist_profile(String p_path) {
	co_await close_hand(1.0, 240);
	const Skeleton3D *skeleton = player->skeleton;
	const LabHandSkin::Frame now = skin.frame();
	const Transform3D world = skeleton->get_global_transform();
	const Vector3 origin = world.xform(skin.final_pose(skin.bone("RightHand")).origin);
	Dictionary fingers, out;
	for (const char *digit : FINGERS_FIRST) {
		Array points;
		const auto add = [&](const Vector3 &p_at) {
			const Vector3 at = (world.xform(p_at) - origin) * 1000.0;
			points.push_back(Array::make(Math::snapped((double)at.dot(now.fingers), 0.1), Math::snapped((double)at.dot(now.normal), 0.1), Math::snapped((double)at.dot(now.across()), 0.1)));
		};
		for (int joint = 1; joint <= 4; joint++) {
			const int bone = skin.digit_bone(digit, joint);
			if (skin.posed(bone)) {
				add(skin.final_pose(bone).origin);
			}
		}
		if (skin.digit_bone(digit, 4) < 0) { // (the tip as the modifier takes it when there is no end bone)
			const int last = skin.digit_bone(digit, 3);
			const Transform3D rest = skeleton->get_bone_global_rest(last);
			add(skin.final_pose(last).xform(rest.basis.inverse().xform((rest.origin - skeleton->get_bone_global_rest(skin.digit_bone(digit, 2)).origin) * 0.7)));
		}
		fingers[digit] = points;
	}
	out["fingers"] = fingers;
	out["relief"] = hand()->get__fist_relief();
	FileAccess::open(p_path, FileAccess::WRITE)->store_string(JSON::stringify(out));
	UtilityFunctions::print("FIST_PROFILE written ", p_path);
	get_tree()->quit();
}

// --- the pickup ---

// The hand must not go more than 3 mm into the item as it lies in the world, nor the shoulder past what a shoulder does.
LabTask HandGrabLab::reach_check() {
	check_name = "REACH_CHECK";
	const double arm_limits[4] = { PlayerHandHoldIKModifier::arm_back_max(), PlayerHandHoldIKModifier::arm_up_max(), PlayerHandHoldIKModifier::arm_out_max(), PlayerHandHoldIKModifier::arm_across_max() };
	for (const String &id : items) {
		reset_item(id);
		co_await lab_physics_frames(this, 5);
		hands->pick_up(pickup);
		hands->set_scrub_active(true);
		const double reach = hands->pick_reach_duration();
		ItemCollider *collider = nullptr;
		double worst = INFINITY, to_palm = 0.0, to_back = 0.0, sideways = 0.0, arm[4] = {};
		int worst_frame = -1;
		String worst_part;
		for (int f = 0; f < (int)(reach * LAB_PICK_FPS); f += 2) {
			hands->set_scrub_time(MIN(f / LAB_PICK_FPS, reach - 0.001));
			co_await lab_physics_frames(this, 2);
			if (hands->get_mode() != PlayerItemHands::REACH) {
				break;
			}
			const Vector2 bend = skin.wrist_bend();
			to_palm = MAX(to_palm, (double)bend.x);
			to_back = MAX(to_back, (double)-bend.x);
			sideways = MAX(sideways, (double)Math::abs(bend.y));
			const Vector4 angles = skin.arm_angles();
			for (int i = 0; i < 4; i++) {
				arm[i] = MAX(arm[i], (double)angles[i]);
			}
			Node3D *model = Object::cast_to<Node3D>((Object *)hands->pickup_model(pickup));
			if (collider == nullptr || collider->get_parent() != model) { // (the item's own triangles)
				collider = ItemCollider::build(model, StringName("world_" + id), pickup->item->grip_hull_inside, true);
				model->add_child(collider);
				collider->place(model->get_global_transform());
			}
			const Transform3D world = player->skeleton->get_global_transform();
			for (const LabHandSkin::Vertex &vertex : skin.vertices) {
				Vector3 at;
				const double gap = skin.place(vertex, at) ? (double)collider->signed_distance(world.xform(at)) : INFINITY;
				if (gap < worst) {
					worst = gap;
					worst_frame = f;
					worst_part = vertex.part;
				}
			}
		}
		UtilityFunctions::print(vformat("REACH_CHECK %s: closest hand skin to the item %.1f mm (frame %d, %s)", id, worst * 1000.0, worst_frame, worst_part));
		UtilityFunctions::print(vformat("REACH_CHECK %s: the upper arm over the reach: behind the chest up to %.0f deg (limit %.0f), above the horizontal up to %.0f deg (%.0f), out to the side up to %.0f deg (%.0f), across the chest up to %.0f deg (%.0f)", id,
				arm[0], arm_limits[0], arm[1], arm_limits[1], arm[2], arm_limits[2], arm[3], arm_limits[3]));
		UtilityFunctions::print(vformat("REACH_CHECK %s: wrist bend over the reach: toward the palm up to %.0f deg, back of the hand up to %.0f deg, sideways up to %.0f deg", id, to_palm, to_back, sideways));
		for (int i = 0; i < 4; i++) {
			if (arm[i] > arm_limits[i] + 10.0) {
				fail(id + String(": the shoulder goes past what a shoulder does"));
				break;
			}
		}
		if (worst < -0.003) {
			fail(vformat("%s: the hand goes %.1f mm into it", id, -worst * 1000.0));
		}
		const double most = MAX(sideways, MAX(to_palm, to_back));
		if (MAX(to_palm, to_back) > WRIST_FLEX || sideways > WRIST_SIDE) {
			UtilityFunctions::print(vformat("REACH_CHECK WARN %s: the wrist bends past what a wrist does (an item lying along the line to the shoulder needs the body to turn)", id));
		}
		if (most > WRIST_BREAK) {
			fail(vformat("%s: the wrist is folded (%.0f deg)", id, most));
		}
	}
	hands->set_scrub_active(false);
	verdict();
}

// The bar picked up from in front, both sides and behind, with the walk round to its side; the wrist must not bend past 35 degrees sideways at the end of the reach.
LabTask HandGrabLab::walk_check() {
	check_name = "WALK_CHECK";
	const Vector3 starts[] = { Vector3(), Vector3(1.0, 0.0, 0.3), Vector3(-1.0, 0.0, 0.3), Vector3(0.0, 0.0, 1.2), Vector3(0.7, 0.0, -0.4) };
	const Vector3 home = player->get_global_position();
	const double home_yaw = player->get_rotation().y;
	for (int i = 0; i < 5; i++) {
		reset_item("metal_bar");
		co_await lab_physics_frames(this, 5);
		player->set_global_position(home + starts[i]);
		player->set_velocity(Vector3());
		const Vector3 look = pickup->get_global_position() - player->get_global_position();
		player->set_rotation(Vector3(0.0, Vector2(look.x, look.z).length() > 0.05 ? Math::atan2(-look.x, -look.z) : home_yaw, 0.0));
		player->_look_yaw = 0.0;
		co_await lab_physics_frames(this, 10);
		hands->pick_up(pickup);
		double sideways = 0.0, flex = 0.0;
		int frames = 0;
		bool reached = false;
		while (hands->get_mode() != PlayerItemHands::IDLE && frames < 1500) {
			co_await lab_physics_frame(this);
			frames++;
			if (hands->get_mode() == PlayerItemHands::REACH && !hands->get_approaching()) {
				reached = true;
				if (hands->get_t() >= 0.9 * PlayerItemHands::reach_time() * hands->_slow()) { // (the arm swings in from where it hung: the bend that counts is the one it takes the item with)
					const Vector2 bend = skin.wrist_bend();
					sideways = MAX(sideways, (double)Math::abs(bend.y));
					flex = MAX(flex, (double)Math::abs(bend.x));
				}
			}
		}
		const bool taken = carried() != nullptr;
		UtilityFunctions::print(vformat("WALK_CHECK start %d (%.1f, %.1f): took it %s after %d frames; wrist bend over the reach: sideways up to %.0f deg, toward the palm/back up to %.0f deg; player at %s", i, starts[i].x, starts[i].z, taken,
				frames, sideways, flex, player->get_global_position()));
		if (!taken || !reached) {
			fail(vformat("start %d: the bar was not taken", i));
		} else if (sideways > 35.0 || flex > WRIST_FLEX) {
			fail(vformat("start %d: the wrist bends %.0f deg", i, MAX(sideways, flex)));
		}
	}
	verdict();
}

// --- the sliders ---

void HandGrabLab::slider_expect(bool p_ok, const String &p_what) {
	UtilityFunctions::print("SLIDER_TEST ", p_ok ? "ok   " : "FAIL ", p_what);
	if (!p_ok) {
		fail(p_what);
	}
}

LabTask HandGrabLab::drag_to(int p_frame) {
	pick_slider->emit_signal("drag_started");
	pick_slider->set_value(p_frame);
	pick_slider->emit_signal("drag_ended", true);
	co_await lab_physics_frames(this, 5);
}

LabTask HandGrabLab::slider_test() {
	check_name = "SLIDER_TEST";
	PlayerHandHoldIKModifier *ik = hand();
	const auto mode = [this] { return PlayerItemHands::mode_name(hands->get_mode()); };
	const auto wrist = [ik] { return lab_side(ik->get_debug_wrist(), "right"); };
	const auto holding = [this] { return carried() != nullptr; };
	const auto reaching = [&] { return hands->get_scrub_active() && hands->get_mode() == PlayerItemHands::REACH && !holding(); };
	const auto on_time = [&](int p_frame) {
		slider_expect(Math::abs(hands->pick_time() - p_frame / LAB_PICK_FPS) < 0.03, vformat("frame %d: the pickup clock is at %.3f s (wanted %.3f)", p_frame, hands->pick_time(), p_frame / LAB_PICK_FPS));
	};
	co_await lab_physics_frames(this, 20);
	slider_expect(hands->get_mode() == PlayerItemHands::IDLE && !holding() && !hands->get_scrub_active(), vformat("at the start: no pickup running, hand empty (mode %s)", mode()));
	const int total = (int)Math::round(hands->pick_total_duration() * LAB_PICK_FPS), grab = (int)Math::round(hands->pick_reach_duration() * LAB_PICK_FPS);
	slider_expect((int)pick_slider->get_max() == total && total > 40, vformat("the slider covers the whole pickup (%d frames, the grab at %d)", total, grab));

	double last_gap = INFINITY;
	bool closing_in = true;
	for (const int at : { 0, 8, 16, 24, grab - 3 }) {
		co_await drag_to(at);
		slider_expect(reaching(), vformat("frame %d: reaching, the item still on the pedestal (mode %s, carried %s)", at, mode(), holding()));
		on_time(at);
		const double gap = wrist().distance_to(hands->_pickup_point());
		closing_in = closing_in && (at < 8 || gap <= last_gap + 0.02);
		last_gap = gap;
		slider_expect(wrist().is_finite(), vformat("frame %d: the wrist is a real position %s", at, rounded(wrist())));
	}
	slider_expect(closing_in, "the hand closes in on the item through the reach (it never moves away from it)");
	for (const int at : { grab + 2, grab + 12, total - 1 }) {
		co_await drag_to(at);
		slider_expect(hands->get_scrub_active() && hands->get_mode() == PlayerItemHands::RETURN && holding(), vformat("frame %d: returning with the item in the hand (mode %s, carried %s)", at, mode(), holding()));
		on_time(at);
	}
	// the fingers close on the item while the hand stays where it took it, then the hand lifts
	co_await drag_to(grab + 1);
	co_await lab_physics_frames(this, 25);
	const Vector3 wrist_grab = wrist();
	const double grip_grab = ik->get__grip_amount();
	co_await drag_to(grab + 14);
	co_await lab_physics_frames(this, 25);
	const Vector3 wrist_closed = wrist();
	const double grip_closed = ik->get__grip_amount();
	slider_expect(grip_closed > grip_grab + 0.3 && grip_closed > 0.5, vformat("after the grab the fingers close on the item (grip %.2f at the grab, %.2f 13 frames later)", grip_grab, grip_closed));
	slider_expect(wrist_grab.distance_to(wrist_closed) < 0.03, vformat("and the hand stays where it took the item meanwhile (moved %.1f cm)", wrist_grab.distance_to(wrist_closed) * 100.0));
	co_await drag_to(total - 1);
	slider_expect(wrist().distance_to(wrist_closed) > 0.08, vformat("then the hand lifts it (moved %.1f cm by the end)", wrist().distance_to(wrist_closed) * 100.0));
	co_await drag_to(20);
	slider_expect(reaching(), vformat("dragged back to frame 20: the item is back on the pedestal and the hand reaches again (mode %s, carried %s)", mode(), holding()));
	slider_expect(Object::cast_to<Inventory>(player->inventory)->count_of(lab_load<Item>(vformat("res://items/%s.tres", selected))) == 0, vformat("dragged back: the inventory has no %s (the pickup was undone)", selected));
	co_await drag_to(total - 1);
	slider_expect(hands->get_mode() == PlayerItemHands::RETURN && holding(), "forward again to the end: the item is in the hand");

	co_await drag_to(30);
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(KEY_G);
	key->set_pressed(true);
	_input(key);
	co_await lab_physics_frames(this, 4);
	slider_expect(!hands->get_scrub_active() && hands->get_mode() == PlayerItemHands::REACH && !holding() && hands->pick_time() < 0.15,
			vformat("G after the slider: the pickup starts again from the beginning (mode %s, clock %.2f s, scrubbing %s)", mode(), hands->pick_time(), hands->get_scrub_active()));
	for (int i = 0; i < 600 && hands->get_mode() != PlayerItemHands::IDLE; i++) { // (a bar is walked round to first)
		co_await lab_physics_frame(this);
	}
	slider_expect(hands->get_mode() == PlayerItemHands::IDLE && holding(), vformat("and it runs through to the item in the hand (mode %s)", mode()));
	co_await drag_to(total - 1);
	grip_manual = false;
	hands->set_scrub_active(false);
	co_await lab_physics_frames(this, 80);
	slider_expect(hands->get_mode() == PlayerItemHands::IDLE && holding(), vformat("Z: the pickup ends by itself, the item stays in the hand (mode %s)", mode()));

	double last = -1.0;
	for (const double value : { 0.0, 0.5, 1.0 }) {
		co_await close_hand(value, 40);
		const double amount = ik->get__grip_amount();
		slider_expect(Math::abs(amount - value) < 0.08, vformat("grip slider %.1f: the grip is %.2f", value, amount));
		slider_expect(amount >= last - 0.01, vformat("grip slider %.1f: the grip only grows as the slider does", value));
		last = amount;
	}
	verdict();
}

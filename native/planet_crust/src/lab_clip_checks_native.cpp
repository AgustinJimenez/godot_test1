#include "lab_clip_checks_native.h"

#include "gvhmr_pack_native.h"
#include "procedural_walk_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>

#include <map>

using namespace godot;

namespace {
Vector3 bone_at(const Skeleton3D *p_skeleton, int p_bone) {
	return p_skeleton->get_bone_global_pose(p_bone).origin;
}

// How far a knee is, seen from the front, from the line between the hip and the ankle.
Vector3 straight_knee(const Vector3 &p_hip, const Vector3 &p_knee, const Vector3 &p_ankle) {
	return p_hip.lerp(p_ankle, Math::inverse_lerp((double)p_hip.y, (double)p_ankle.y, (double)p_knee.y));
}
} // namespace

// ---- the generated walk

constexpr int PHASES = 40;
const char *const REFERENCE = "HY_Walk_Masculine_v2";
const char *const GENERATED = "procedural";

Dictionary ClipWalkCheck::measured(const Dictionary &p_params) const {
	Dictionary params = p_params.duplicate();
	params["skeleton_path"] = "Skeleton3D";
	const Ref<Animation> made = ProceduralWalkNative::generate(profile.duplicate(true), skeleton, roles, params);
	return ProceduralWalkNative::extract(made, skeleton, roles, Dictionary());
}

LabTask ClipWalkCheck::play() {
	verdict = "HY_PROCEDURAL_WALK";
	viewer = memnew(ClipViewer);
	add_child(viewer);
	viewer->variation->set_pressed(false); // (the clips alone)
	viewer->select_clip(REFERENCE);
	skeleton = viewer->skeleton;
	roles = viewer->roles;
	player = viewer->player;
	const Ref<Animation> reference = viewer->library->get_animation(REFERENCE);
	profile = ProceduralWalkNative::extract(reference, skeleton, roles, Dictionary());
	const bool ok = profile.get("ok", false);
	UtilityFunctions::print(vformat("profile ok=%s period=%.3f cadence=%.1f width=%.0f mm messages=%s", ok, profile.get("period", 0), profile.get("cadence", 0), double(profile.get("step_width", 0)) * 1000.0, profile.get("messages", Array())));
	check(ok, "extraction failed");
	if (!ok) {
		finish();
		co_return;
	}
	const Dictionary fit = profile["fit"];
	const double off = fit["worst_position_mm"], turned = fit["worst_rotation_deg"], seam = fit["seam_position_mm"], seam_turn = fit["seam_rotation_deg"];
	UtilityFunctions::print(vformat("fit: worst position %.2f mm (%s), worst rotation %.2f deg (%s), seam %.2f mm %.2f deg over %d frames, %d harmonics, %d channels", off, fit["worst_position_group"], turned,
			fit["worst_rotation_group"], seam, seam_turn, fit["frames_checked"], profile["harmonics"], Dictionary(profile["channels"]).size()));
	check(off < 8.0 && turned < 3.0, "the fit is off the reference frames");
	check(seam < 5.0 && seam_turn < 2.0, vformat("the reference stride does not close: seam %.2f mm %.2f deg", seam, seam_turn));
	check(double(Dictionary(profile["contacts"])["left_heel_strike"]) == 0.0, "phase zero is not the left heel strike");
	for (int count : { 4, 6, 8 }) { // (how few harmonics keep the fit close)
		Dictionary params;
		params["harmonics"] = count;
		const Dictionary small = ProceduralWalkNative::extract(reference, skeleton, roles, params);
		const Dictionary its = small["fit"];
		UtilityFunctions::print(vformat("  %d harmonics: worst position %.2f mm, worst rotation %.2f deg", count, its["worst_position_mm"], its["worst_rotation_deg"]));
	}
	Dictionary params;
	params["skeleton_path"] = "Skeleton3D";
	const Ref<Animation> made = ProceduralWalkNative::generate(profile.duplicate(true), skeleton, roles, params); // (from the profile alone: a plain dictionary)
	check(made.is_valid(), "generate returned nothing");
	if (made.is_null()) {
		finish();
		co_return;
	}
	player->stop();
	viewer->library->add_animation(GENERATED, made);
	int bad = 0;
	for (int track = 0; track < made->get_track_count(); track++) {
		for (int key = 0; key < made->track_get_key_count(track); key++) {
			const Variant value = made->track_get_key_value(track, key);
			if (value.get_type() == Variant::QUATERNION) {
				const Quaternion turn = value;
				bad += turn.is_finite() && Math::abs(turn.length() - 1.0) < 1e-3 ? 0 : 1;
			} else if (value.get_type() == Variant::VECTOR3) {
				bad += Vector3(value).is_finite() ? 0 : 1;
			}
		}
	}
	UtilityFunctions::print(vformat("valid keys: %d tracks, %d bad keys", made->get_track_count(), bad));
	check(bad == 0, "generated keys are not finite unit rotations");
	contacts_and_parameters();
	loop_seam();
	against_reference();
	long_legs();
	finish();
}

void ClipWalkCheck::contacts_and_parameters() {
	const auto number = [](const Dictionary &p_of, const char *p_key) { return double(p_of.get(p_key, 0.0)); };
	const double width = number(profile, "step_width"), period = number(profile, "period");
	const Dictionary again = ProceduralWalkNative::extract(player->get_animation(GENERATED), skeleton, roles, Dictionary());
	check(again.get("ok", false), String("the generated walk's contacts could not be measured: ") + String(Variant(again.get("messages", Array()))));
	if (!bool(again.get("ok", false))) {
		return;
	}
	const Dictionary now = again["contacts"], before = profile["contacts"];
	double worst = 0.0;
	for (const char *key : { "left_heel_strike", "left_toe_off", "right_heel_strike", "right_toe_off" }) {
		const double apart = Math::fposmod(number(now, key) - number(before, key), 1.0);
		worst = MAX(worst, MIN(apart, 1.0 - apart));
	}
	UtilityFunctions::print(vformat("contact timing: worst phase difference %.3f (strikes/lifts %s)", worst, now));
	check(worst < 0.03, vformat("contact timing moved by %.3f of a stride", worst));
	check(Math::abs(number(again, "period") - period) < 0.002, "period changed");
	// the step width and the cadence, each without the other
	Dictionary params;
	params["step_width"] = width + 0.10;
	const Dictionary wide = measured(params);
	UtilityFunctions::print(vformat("wider: asked %.0f mm got %.0f mm, period %.3f (was %.3f)", (width + 0.10) * 1000.0, number(wide, "step_width") * 1000.0, number(wide, "period"), period));
	check(bool(wide.get("ok", false)) && Math::abs(number(wide, "step_width") - width - 0.10) < 0.003, "the feet did not move apart by the asked width");
	check(Math::abs(number(wide, "period") - period) < 0.002, "step width changed the cadence");
	params.clear();
	params["cadence"] = 110.0;
	const Dictionary quick = measured(params);
	UtilityFunctions::print(vformat("cadence 110: period %.3f (asked %.3f) width %.0f mm", number(quick, "period"), 120.0 / 110.0, number(quick, "step_width") * 1000.0));
	check(bool(quick.get("ok", false)) && Math::abs(number(quick, "period") - 120.0 / 110.0) < 0.003, "cadence did not set the period");
	check(Math::abs(number(quick, "step_width") - width) < 0.003, "cadence changed the step width");
	// a narrower stance still stands on the floor: no leg is asked past its reach
	params.clear();
	params["skeleton_path"] = "Skeleton3D";
	params["step_width"] = 0.10;
	const Ref<Animation> narrow = ProceduralWalkNative::generate(profile.duplicate(true), skeleton, roles, params);
	check(narrow.is_valid() && narrow->get_track_count() == player->get_animation(GENERATED)->get_track_count(), "a narrow walk lost tracks");
}

// The biggest turn of any bone from one key to the next: the seam of the loop must not stand out from it.
void ClipWalkCheck::loop_seam() {
	struct Steps {
		double seam = 0.0, inner = 0.0;
		String bone;
	};
	const auto steps_of = [this](const String &p_name) {
		const Ref<Animation> clip = player->get_animation(p_name);
		Steps steps;
		for (int track = 0; track < clip->get_track_count(); track++) {
			if (clip->track_get_type(track) != Animation::TYPE_ROTATION_3D) {
				continue;
			}
			const int keys = clip->track_get_key_count(track);
			for (int key = 1; key < keys; key++) {
				steps.inner = MAX(steps.inner, lab_degrees_between(clip->track_get_key_value(track, key - 1), clip->track_get_key_value(track, key)));
			}
			const double seam = lab_degrees_between(clip->track_get_key_value(track, keys - 1), clip->track_get_key_value(track, 0));
			if (seam > steps.seam) {
				steps.seam = seam;
				steps.bone = String(clip->track_get_path(track)).get_slice(":", 1);
			}
		}
		return steps;
	};
	const Steps made = steps_of(GENERATED), source = steps_of(REFERENCE);
	UtilityFunctions::print(vformat("loop seam: procedural seam %.2f deg (%s) vs its biggest step %.2f deg; reference seam %.2f deg vs step %.2f deg", made.seam, made.bone, made.inner, source.seam, source.inner));
	check(made.seam <= MAX(made.inner * 1.25, 1.0), vformat("the loop seam turns %.2f deg, the clip's own step is %.2f", made.seam, made.inner));
}

double ClipWalkCheck::time_of(int p_phase, bool p_made) const {
	const double phase = double(p_phase) / PHASES;
	if (p_made) {
		return phase * player->get_animation(GENERATED)->get_length();
	}
	return Math::fposmod(double(profile["reference_start"]) + phase * double(profile["period"]), (double)player->get_animation(REFERENCE)->get_length());
}

ClipWalkCheck::Poses ClipWalkCheck::poses(bool p_made) {
	const String name = p_made ? GENERATED : REFERENCE;
	const Ref<Animation> clip = player->get_animation(name);
	player->stop();
	clip->set_loop_mode(Animation::LOOP_NONE);
	player->play(name);
	Poses found(PHASES);
	for (int f = 0; f < PHASES; f++) {
		player->seek(time_of(f, p_made), true);
		for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
			found[f].push_back(skeleton->get_bone_global_pose(bone));
		}
	}
	player->stop();
	clip->set_loop_mode(Animation::LOOP_LINEAR);
	return found;
}

void ClipWalkCheck::against_reference() {
	const Poses source = poses(false), made = poses(true);
	double worst_turn = 0.0, worst_move = 0.0, frame_turn = 0.0;
	String turn_role, move_role;
	int frame_at = 0;
	const Array names = roles.keys();
	for (int i = 0; i < names.size(); i++) {
		const String role = names[i];
		const int bone = clip_bone(skeleton, roles, role);
		if (bone < 0) {
			continue;
		}
		const bool finger = role.contains("Hand") && role.length() > 9; // (the hand preset's)
		for (int f = 0; f < PHASES; f++) {
			const double turn = lab_degrees_between(source[f][bone].basis.get_rotation_quaternion(), made[f][bone].basis.get_rotation_quaternion());
			const double move = source[f][bone].origin.distance_to(made[f][bone].origin) * 1000.0;
			if (turn > frame_turn) {
				frame_turn = turn;
				frame_at = f;
			}
			if (!finger && turn > worst_turn) {
				worst_turn = turn;
				turn_role = role;
			}
			if (!finger && move > worst_move) {
				worst_move = move;
				move_role = role;
			}
		}
	}
	UtilityFunctions::print(vformat("every bone over %d phases: worst turn %.2f deg (%s), worst place %.1f mm (%s); worst frame phase %.3f turns %.2f deg", PHASES, worst_turn, turn_role, worst_move, move_role,
			double(frame_at) / PHASES, frame_turn));
	check(worst_turn < 4.0, vformat("a bone differs from the reference by %.2f deg (%s)", worst_turn, turn_role));
	check(worst_move < 15.0, vformat("a bone is %.1f mm from the reference (%s)", worst_move, move_role));
	knees(source, false);
	knees(made, true);
	soles();
}

void ClipWalkCheck::knees(const Poses &p_poses, bool p_made) {
	const String name = p_made ? "procedural" : "reference";
	double bow = 0.0, least = 999.0, most = -999.0;
	for (const char *side : { "Left", "Right" }) {
		const int bones[3] = { clip_bone(skeleton, roles, String(side) + "UpLeg"), clip_bone(skeleton, roles, String(side) + "Leg"), clip_bone(skeleton, roles, String(side) + "Foot") };
		for (int f = 0; f < PHASES; f++) {
			const Vector3 hip = p_poses[f][bones[0]].origin, knee = p_poses[f][bones[1]].origin, ankle = p_poses[f][bones[2]].origin;
			const Vector3 line = straight_knee(hip, knee, ankle);
			bow = MAX(bow, (double)Math::abs(knee.x - line.x));
			const double flexion = 180.0 - Math::rad_to_deg((hip - knee).angle_to(ankle - knee));
			least = MIN(least, flexion);
			most = MAX(most, flexion);
			if (knee.z < line.z - 0.001 && flexion > 3.0) {
				check(false, vformat("%s: a knee bends backward in phase %d", name, f));
			}
		}
	}
	UtilityFunctions::print(vformat("knees %s: outward bow %.1f mm, flexion %.1f..%.1f deg", name, bow * 1000.0, least, most));
	check(most < 100.0 && least >= -1.0, name + String(" knee flexion out of range"));
	if (p_made) {
		check(bow < 0.03, vformat("the procedural knees bow outward by %.1f mm", bow * 1000.0));
	}
}

// The soles: the vertices under 8 cm in the rest pose that belong to a foot and its toes.
std::vector<ClipWalkCheck::Foot> ClipWalkCheck::shoes() const {
	std::vector<Foot> found;
	skeleton->reset_bone_poses();
	const std::vector<int> feet[2] = { { clip_bone(skeleton, roles, "LeftFoot"), clip_bone(skeleton, roles, "LeftToeBase") }, { clip_bone(skeleton, roles, "RightFoot"), clip_bone(skeleton, roles, "RightToeBase") } };
	for (MeshInstance3D *mesh : clip_meshes(skeleton->get_parent())) {
		for (int surface = 0; mesh->get_mesh().is_valid() && surface < mesh->get_mesh()->get_surface_count(); surface++) {
			Foot foot;
			if (!foot.skin.read(mesh, skeleton, surface)) {
				continue;
			}
			foot.skin.pose(skeleton);
			for (int v = 0; v < foot.skin.vertices.size(); v++) {
				for (int side = 0; side < 2; side++) {
					if (foot.skin.share(v, feet[side]) >= 0.9 && foot.skin.at(v).y < 0.08) {
						foot.sole[side].push_back(v);
					}
				}
			}
			if (!foot.sole[0].empty() || !foot.sole[1].empty()) {
				found.push_back(std::move(foot));
			}
		}
	}
	return found;
}

void ClipWalkCheck::soles() {
	std::vector<Foot> feet = shoes();
	size_t count[2] = {};
	for (const Foot &foot : feet) {
		count[0] += foot.sole[0].size();
		count[1] += foot.sole[1].size();
	}
	if (count[0] == 0 || count[1] == 0) {
		check(false, "no skinned shoe vertices found: the sole check cannot run");
		return;
	}
	const int ankles[2] = { clip_bone(skeleton, roles, "LeftFoot"), clip_bone(skeleton, roles, "RightFoot") };
	const Dictionary contacts = profile["contacts"];
	double floor = 1e9; // the lowest the reference's soles go
	Stance stances[2]; // the reference's, the generated clip's
	for (int made = 0; made < 2; made++) {
		const String name = made ? GENERATED : REFERENCE;
		const Ref<Animation> clip = player->get_animation(name);
		player->stop();
		clip->set_loop_mode(Animation::LOOP_NONE);
		player->play(name);
		double heights[2][PHASES], ahead[2][PHASES];
		Stance &stance = stances[made];
		for (int f = 0; f < PHASES; f++) {
			player->seek(time_of(f, made), true);
			for (int side = 0; side < 2; side++) {
				heights[side][f] = 1e9;
				for (Foot &foot : feet) {
					foot.skin.pose(skeleton);
					for (int v : foot.sole[side]) {
						heights[side][f] = MIN(heights[side][f], (double)foot.skin.at(v).y);
					}
				}
				ahead[side][f] = bone_at(skeleton, ankles[side]).z;
				stance.lowest = MIN(stance.lowest, heights[side][f]);
			}
		}
		clip->set_loop_mode(Animation::LOOP_LINEAR);
		player->stop();
		if (!made) {
			floor = stance.lowest;
		}
		for (int side = 0; side < 2; side++) {
			const String of = side == 0 ? "left" : "right";
			const double strike = contacts[of + String("_heel_strike")];
			const double span = Math::fposmod(double(contacts[of + String("_toe_off")]) - strike, 1.0);
			std::vector<Vector2> points; // in mid stance, the shoe flat on the ground: the phase, how far ahead the foot is
			for (int f = 0; f < PHASES; f++) {
				const double into = Math::fposmod(double(f) / PHASES - strike, 1.0);
				if (into > 0.15 * span && into < 0.85 * span) {
					stance.hover = MAX(stance.hover, heights[side][f] - floor);
					points.push_back(Vector2(into, ahead[side][f]));
				}
			}
			if (points.size() <= 3) {
				continue;
			}
			// the planted foot slides back at a steady speed: what is left over from a straight line is its drift
			double mean_x = 0.0, mean_y = 0.0, xx = 0.0, xy = 0.0;
			for (const Vector2 &point : points) {
				mean_x += point.x / points.size();
				mean_y += point.y / points.size();
			}
			for (const Vector2 &point : points) {
				xx += (point.x - mean_x) * (point.x - mean_x);
				xy += (point.x - mean_x) * (point.y - mean_y);
			}
			for (const Vector2 &point : points) {
				stance.drift = MAX(stance.drift, Math::abs(point.y - mean_y - xy / MAX(xx, 1e-9) * (point.x - mean_x)));
			}
		}
		UtilityFunctions::print(vformat("soles %s: lowest %.1f mm vs the reference floor, mid-stance sole height up to %.1f mm, stance drift off a straight line %.1f mm", made ? "procedural" : "reference",
				(stance.lowest - floor) * 1000.0, stance.hover * 1000.0, stance.drift * 1000.0));
	}
	const Stance &source = stances[0], &now = stances[1];
	check(now.lowest - floor > -0.008, vformat("the procedural soles go %.1f mm under the floor the reference stands on", (floor - now.lowest) * 1000.0));
	check(now.hover < MAX(source.hover, 0.004) + 0.008, vformat("the procedural stance soles hover %.1f mm", now.hover * 1000.0));
	check(now.drift < source.drift + 0.010, vformat("the procedural stance foot drifts %.1f mm (reference %.1f)", now.drift * 1000.0, source.drift * 1000.0));
}

// On a rig with longer legs the curves are scaled by the leg's length and the legs are solved from the rig's own segments.
void ClipWalkCheck::long_legs() {
	Skeleton3D *tall = Object::cast_to<Skeleton3D>(skeleton->duplicate());
	add_child(tall);
	double extra = 0.0;
	for (const char *role : { "LeftLeg", "LeftFoot", "RightLeg", "RightFoot" }) {
		const int bone = clip_bone(tall, roles, role);
		Transform3D rest = tall->get_bone_rest(bone);
		const double before = rest.origin.length();
		rest.origin *= 1.15;
		tall->set_bone_rest(bone, rest);
		extra += (rest.origin.length() - before) * 0.5;
	}
	const int hips = clip_bone(tall, roles, "Hips");
	Transform3D rest = tall->get_bone_rest(hips);
	rest.origin.y += extra;
	tall->set_bone_rest(hips, rest);
	Dictionary params;
	params["skeleton_path"] = "Skeleton3D";
	const Dictionary its = ProceduralWalkNative::extract(ProceduralWalkNative::generate(profile.duplicate(true), tall, roles, params), tall, roles, Dictionary());
	tall->queue_free();
	check(its.get("ok", false), "the long-legged walk could not be measured");
	if (!bool(its.get("ok", false))) {
		return;
	}
	const Dictionary channels = profile["channels"], others = its["channels"];
	double worst = 0.0;
	String worst_name;
	const Array names = channels.keys();
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i];
		if (!name.ends_with(".p.x") && !name.ends_with(".p.y") && !name.ends_with(".p.z")) {
			continue;
		}
		const PackedFloat64Array a = channels[name], b = others.get(name, PackedFloat64Array());
		if (a.size() != b.size()) {
			check(false, String("the long-legged profile lacks channel ") + name);
			continue;
		}
		for (int k = 0; k < a.size(); k++) {
			if (Math::abs(a[k] - b[k]) > worst) {
				worst = Math::abs(a[k] - b[k]);
				worst_name = name;
			}
		}
	}
	const Dictionary fit = its["fit"];
	UtilityFunctions::print(vformat("long legs x1.15: leg length %.3f -> %.3f m, period %.3f, curves in leg lengths differ by %.4f (%s), seam %.2f mm", profile["leg_length"], its["leg_length"], its["period"], worst, worst_name,
			fit["seam_position_mm"]));
	check(worst < 0.01, vformat("the long-legged walk's curves differ by %.4f leg lengths (%s)", worst, worst_name));
	check(Math::abs(double(its["period"]) - double(profile["period"])) < 0.002, "leg length changed the cadence");
}

// ---- the knees of the two walks

LabTask ClipKneeCheck::play() {
	verdict = "HY_WALK_KNEES";
	ClipViewer *viewer = memnew(ClipViewer);
	add_child(viewer);
	for (const char *clip : { "HY_Walk_Default_v2", "HY_Walk_Masculine_v2" }) {
		if (viewer->has_clip(clip)) {
			compare(viewer, clip);
		} else {
			check(false, String(clip) + " is not in the library");
		}
	}
	finish();
	co_return;
}

void ClipKneeCheck::compare(ClipViewer *p_viewer, const String &p_clip) {
	p_viewer->select_clip(p_clip);
	AnimationPlayer *player = p_viewer->player;
	const Skeleton3D *skeleton = p_viewer->skeleton;
	const Dictionary entry = p_viewer->entry(p_clip);
	Dictionary options = GvhmrPack::options_of(entry);
	options["knee_alignment"] = 0.0;
	player->stop();
	p_viewer->library->add_animation("unadjusted", GvhmrPack::retarget(GvhmrPack::source_path(entry), p_viewer->skeleton, p_viewer->roles, options));
	int bones[2][4]; // hip, knee, ankle, toes
	const char *const parts[4] = { "UpLeg", "Leg", "Foot", "ToeBase" };
	for (int side = 0; side < 2; side++) {
		for (int part = 0; part < 4; part++) {
			bones[side][part] = clip_bone(skeleton, p_viewer->roles, String(side == 0 ? "Left" : "Right") + parts[part]);
			if (bones[side][part] < 0) {
				check(false, "the rig has no leg bones");
				return;
			}
		}
	}
	const Dictionary source = JSON::parse_string(FileAccess::get_file_as_string(GvhmrPack::source_path(entry)));
	std::vector<Transform3D> before; // the feet as they are without the alignment
	size_t sample = 0;
	double bow[2] = {}, drift = 0.0, turn = 0.0;
	for (int adjusted = 0; adjusted < 2; adjusted++) {
		const String name = adjusted ? p_clip : String("unadjusted");
		player->get_animation(name)->set_loop_mode(Animation::LOOP_NONE);
		player->play(name);
		for (int frame = 0; frame < (int)source["frames"]; frame++) {
			player->seek(frame / double(source["fps"]), true);
			for (int side = 0; side < 2; side++) {
				const Vector3 knee = bone_at(skeleton, bones[side][1]);
				bow[adjusted] = MAX(bow[adjusted], (double)Math::abs(knee.x - straight_knee(bone_at(skeleton, bones[side][0]), knee, bone_at(skeleton, bones[side][2])).x));
				for (int part = 2; part < 4; part++) {
					const Transform3D pose = skeleton->get_bone_global_pose(bones[side][part]);
					if (!adjusted) {
						before.push_back(pose);
						continue;
					}
					const Transform3D &old = before[sample++];
					drift = MAX(drift, (double)old.origin.distance_to(pose.origin));
					turn = MAX(turn, lab_degrees_between(old.basis.get_rotation_quaternion(), pose.basis.get_rotation_quaternion()));
				}
			}
		}
	}
	player->stop();
	p_viewer->library->remove_animation("unadjusted");
	UtilityFunctions::print(vformat("%s bow %.1f -> %.1f mm, foot drift %.4f mm, turn %.4f deg", p_clip, bow[0] * 1000.0, bow[1] * 1000.0, drift * 1000.0, turn));
	check(bow[1] < bow[0] * 0.5, p_clip + String(": the knees still bow out"));
	check(drift < 0.0001 && turn < 0.1, p_clip + String(": the alignment moves the feet"));
}

// ---- the sleeves and the torso

constexpr int ARM_PHASES = 24;
constexpr double CELL = 0.05; // m

LabTask ClipArmsCheck::play() {
	viewer = memnew(ClipViewer);
	add_child(viewer);
	viewer->variation->set_pressed(false);
	ClipGaitPanel *gait = viewer->gaits[lab_flag("walk") ? 0 : 1];
	viewer->select_clip(gait->reference());
	collect();
	if (!gait->prepare()) {
		UtilityFunctions::push_error(gait->failure);
		get_tree()->quit(1);
		co_return;
	}
	const double start = gait->profile["reference_start"], period = gait->profile["period"];
	UtilityFunctions::print(vformat("ARMS source %s: %s", gait->reference(), measure(gait->reference(), start, period)));
	Skeleton3D *skeleton = viewer->skeleton;
	const Ref<AnimationLibrary> library = viewer->library;
	for (const Vector2 angles : { Vector2(0, 0), Vector2(10, 12), Vector2(14, 16), Vector2(18, 20), Vector2(22, 24) }) { // the arms off the torso, the forearms in
		Dictionary params;
		params["arm_clearance"] = angles.x;
		params["forearm_tuck"] = angles.y;
		const Ref<Animation> clip = gait->generated(params);
		viewer->player->stop();
		if (library->has_animation("_arms")) {
			library->remove_animation("_arms");
		}
		library->add_animation("_arms", clip);
		UtilityFunctions::print(vformat("ARMS procedural %.0f deg: %s", angles.x, measure("_arms", 0.0, clip->get_length())));
		viewer->player->seek(clip->get_length() * 0.3, true);
		skeleton->advance(0.0);
		const auto from_hips = [&](const String &p_role) { return bone_at(skeleton, clip_bone(skeleton, viewer->roles, p_role)).x - bone_at(skeleton, clip_bone(skeleton, viewer->roles, "Hips")).x; };
		UtilityFunctions::print(vformat("  elbows from hips: left x %.3f, right x %.3f (meters, skeleton space)", from_hips("LeftForeArm"), from_hips("RightForeArm")));
	}
	get_tree()->quit();
}

// The vertices of each big mesh that are on an arm (12 cm or more from the shoulder's joint) and on the torso.
void ClipArmsCheck::collect() {
	Skeleton3D *skeleton = viewer->skeleton;
	std::vector<int> arms, torso;
	for (const char *role : { "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand" }) {
		arms.push_back(clip_bone(skeleton, viewer->roles, role));
	}
	for (const char *role : { "Hips", "Spine", "Spine1", "Spine2" }) {
		torso.push_back(clip_bone(skeleton, viewer->roles, role));
	}
	skeleton->reset_bone_poses();
	const Vector3 shoulders[2] = { bone_at(skeleton, arms[0]), bone_at(skeleton, arms[3]) };
	for (MeshInstance3D *mesh : clip_meshes(skeleton->get_parent())) {
		Piece piece;
		if (!mesh->is_visible() || !piece.skin.read(mesh, skeleton) || piece.skin.vertices.size() < 5000) {
			continue;
		}
		piece.skin.pose(skeleton);
		for (int v = 0; v < piece.skin.vertices.size(); v++) {
			if (piece.skin.share(v, arms) >= 0.9) {
				const Vector3 at = piece.skin.at(v);
				if (at.distance_to(shoulders[0]) >= 0.12 && at.distance_to(shoulders[1]) >= 0.12) {
					piece.arms.push_back(v);
				}
			} else if (piece.skin.share(v, torso) >= 0.9) {
				piece.torso.push_back(v);
			}
		}
		if (!piece.arms.empty() && !piece.torso.empty()) {
			UtilityFunctions::print(vformat("ARMS mesh %s: %d arm vertices, %d torso vertices", mesh->get_name(), (int)piece.arms.size(), (int)piece.torso.size()));
			pieces.push_back(std::move(piece));
		}
	}
}

// Over the stride, the arm vertices that are behind the surface of the nearest torso vertex.
String ClipArmsCheck::measure(const String &p_clip, double p_start, double p_length) {
	AnimationPlayer *player = viewer->player;
	const double clip_length = viewer->library->get_animation(p_clip)->get_length();
	player->play(p_clip);
	String out;
	for (Piece &piece : pieces) {
		double worst = 0.0;
		int frames = 0, total = 0;
		for (int p = 0; p < ARM_PHASES; p++) {
			const double at = p_start + p_length * p / ARM_PHASES;
			player->seek(p_start != 0.0 ? Math::fposmod(at, clip_length) : at, true);
			viewer->skeleton->advance(0.0);
			piece.skin.pose(viewer->skeleton);
			std::map<Vector3i, std::vector<std::pair<Vector3, Vector3>>> grid; // the torso's vertices and normals
			const auto cell_of = [](const Vector3 &p_at) { return Vector3i((p_at / CELL).floor()); };
			for (int v : piece.torso) {
				const Vector3 point = piece.skin.at(v);
				grid[cell_of(point)].emplace_back(point, piece.skin.normal(v));
			}
			int hit = 0;
			for (int v : piece.arms) {
				const Vector3 point = piece.skin.at(v);
				const Vector3i base = cell_of(point);
				double best = CELL * CELL, depth = 0.0;
				for (int i = 0; i < 27; i++) {
					const auto cell = grid.find(base + Vector3i(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1));
					if (cell == grid.end()) {
						continue;
					}
					for (const auto &near : cell->second) {
						const double distance = point.distance_squared_to(near.first);
						if (distance < best) {
							best = distance;
							depth = -(point - near.first).dot(near.second);
						}
					}
				}
				if (depth > 0.003) {
					hit++;
					worst = MAX(worst, depth);
				}
			}
			total += hit;
			frames += hit > 0 ? 1 : 0;
		}
		out += vformat("  %s: %d/%d frames, deepest %.0f mm, %.0f verts/frame", piece.skin.mesh->get_name(), frames, ARM_PHASES, worst * 1000.0, double(total) / ARM_PHASES);
	}
	return out;
}

// ---- contact sheets

LabTask ClipWalkCapture::play() {
	const LabOptions options;
	const String out = options.text("dir", "user://procedural_walk");
	const int cycles = options.number("cycles", 2), per = options.number("per", 6);
	const Vector2i crop(300, 440);
	DirAccess::make_dir_recursive_absolute(out);
	ClipViewer *viewer = memnew(ClipViewer);
	add_child(viewer);
	viewer->variation->set_pressed(false);
	ClipGaitPanel *gait = viewer->gaits[(int)options.number("gait", 0)];
	viewer->select_clip(gait->reference());
	viewer->pause->set_pressed(true);
	viewer->distance = options.number("dist", 2.7);
	viewer->pitch = 0.1;
	co_await lab_process_frames(this, 5);
	if (!gait->prepare()) {
		UtilityFunctions::push_error("no procedural walk: ", gait->failure);
		get_tree()->quit(1);
		co_return;
	}
	Dictionary neutral;
	for (const char *trait : ClipGaitPanel::TRAITS) {
		neutral[trait] = 1.0;
	}
	neutral["forward_lean"] = 0.0;
	neutral["cadence"] = gait->profile["cadence"];
	neutral["step_width"] = gait->profile["step_width"];
	AnimationPlayer *player = viewer->player;
	player->stop();
	viewer->library->add_animation("procedural", gait->generated());
	viewer->library->add_animation("neutral", gait->generated(neutral));
	const String rows[3] = { gait->reference(), "procedural", "neutral" };
	const std::pair<const char *, double> views[] = { { "front", 0.0 }, { "back", Math_PI }, { "side", Math_PI * 0.5 } };
	for (const auto &view : views) {
		viewer->yaw = view.second;
		for (int cycle = 0; cycle < cycles; cycle++) {
			const Ref<Image> sheet = Image::create_empty(crop.x * per, crop.y * 3, false, Image::FORMAT_RGBA8);
			for (int row = 0; row < 3; row++) {
				for (int column = 0; column < per; column++) {
					const double phase = double(column) / per;
					player->play(rows[row]);
					player->seek(row == 2 ? phase * player->get_animation(rows[row])->get_length() : gait->time_of(phase, row == 1), true);
					player->set_speed_scale(0.0);
					viewer->skeleton->advance(0.0);
					co_await lab_process_frames(this, 3);
					const Ref<Image> shot = get_viewport()->get_texture()->get_image();
					shot->convert(Image::FORMAT_RGBA8);
					const Vector2i corner(shot->get_width() / 2 - crop.x / 2, shot->get_height() / 2 - crop.y / 2 + 20);
					sheet->blit_rect(shot, Rect2i(corner, crop), Vector2i(column * crop.x, row * crop.y));
				}
			}
			sheet->save_png(vformat("%s/%s_cycle%d.png", out, view.first, cycle + 1));
		}
	}
	UtilityFunctions::print("PROCEDURAL_CAPTURE done ", out);
	get_tree()->quit();
}

// ---- the trace of both skeletons

LabTask ClipPoseTrace::play() {
	const char *const joints[] = { "pelvis", "left_hip", "right_hip", "left_shoulder", "right_shoulder", "head", "left_wrist", "right_wrist", "left_ankle", "right_ankle" };
	const String path = LabOptions().text("trace", "user://hy_pose_trace.csv");
	const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_null()) {
		UtilityFunctions::push_error("Cannot write trace at ", path);
		get_tree()->quit(1);
		co_return;
	}
	ClipViewer *viewer = memnew(ClipViewer);
	add_child(viewer);
	const String name = viewer->clips[viewer->index];
	const String source = GvhmrPack::source_path(viewer->entry(name));
	const Dictionary data = JSON::parse_string(FileAccess::get_file_as_string(source));
	const double fps = data["fps"];
	const int frames = data["frames"];
	if (viewer->raw->is_visible()) {
		viewer->raw_toggled(false);
	}
	viewer->raw->load_source(source);
	PackedStringArray header = { "clip", "rig", "loop", "frame", "clip_s", "elapsed_s", "hips_deg", "hips_step_deg", "shoulders_deg", "pelvis_step_3d_deg", "pelvis_qx", "pelvis_qy", "pelvis_qz", "pelvis_qw" };
	for (const char *joint : joints) {
		for (const char *axis : { "x", "y", "z" }) {
			header.push_back(vformat("%s_%s_m", joint, axis));
		}
	}
	file->store_csv_line(header);
	// the heading of a line across the body, as tools/gvhmr/turn_fix.py has it; only the step is wrapped, so going from 179 to -179 degrees counts as two
	const auto heading = [](const Vector3 &p_across) { return Math::rad_to_deg(Math::atan2((double)-p_across.z, (double)p_across.x)); };
	for (const bool raw : { true, false }) {
		AnimationPlayer *player = raw ? viewer->raw->player : viewer->player;
		const Skeleton3D *skeleton = raw ? viewer->raw->skeleton : viewer->skeleton;
		// (on a looping clip a seek to the end gives frame zero: this keeps the recorded last pose, and the jump back is on the first row of the next loop)
		player->get_animation(player->get_current_animation())->set_loop_mode(Animation::LOOP_NONE);
		std::vector<int> bones;
		for (const char *joint : joints) {
			const int bone = raw ? skeleton->find_bone(joint) : clip_bone(skeleton, viewer->roles, RetargetSmplx::role_map()[StringName(joint)]);
			if (bone < 0) {
				UtilityFunctions::push_error("Missing joint ", joint);
				get_tree()->quit(1);
				co_return;
			}
			bones.push_back(bone);
		}
		double last_yaw = 0.0;
		Quaternion last;
		for (int cycle = 0; cycle < 2; cycle++) {
			for (int frame = 0; frame < frames; frame++) {
				const double time = frame / fps;
				player->seek(MIN(time, (double)player->get_current_animation_length()), true);
				std::vector<Vector3> points;
				for (int bone : bones) {
					points.push_back(skeleton->to_global(bone_at(skeleton, bone)));
				}
				const Quaternion turn = (skeleton->get_global_basis() * skeleton->get_bone_global_pose(bones[0]).basis).orthonormalized().get_rotation_quaternion();
				const double yaw = heading(points[2] - points[1]);
				const bool first = cycle == 0 && frame == 0;
				PackedStringArray row = { name, raw ? "raw" : "avatar" };
				for (const Variant &value : std::initializer_list<Variant>{ cycle + 1, frame, time, time + cycle * (frames - 1) / fps, yaw, first ? 0.0 : (double)Math::wrapf(yaw - last_yaw, -180.0, 180.0),
							 heading(points[4] - points[3]), first ? 0.0 : lab_degrees_between(last, turn), turn.x, turn.y, turn.z, turn.w }) {
					row.push_back(value.stringify());
				}
				for (const Vector3 &point : points) {
					for (int axis = 0; axis < 3; axis++) {
						row.push_back(Variant(point[axis]).stringify());
					}
				}
				file->store_csv_line(row);
				last_yaw = yaw;
				last = turn;
			}
		}
	}
	file->close();
	UtilityFunctions::print(vformat("HY_TRACE %s %d frames at %s fps x 2 cycles x 2 rigs", name, frames, fps));
	get_tree()->quit();
}

// ---- the idle's breaths

LabTask ClipIdleCheck::play() {
	verdict = "IDLE_VARIATION_CHECK";
	const String clip = "HY_Idle_Default_v2";
	const Dictionary manifest = JSON::parse_string(FileAccess::get_file_as_string("res://assets/models/mixamo_characters/Y Bot.character.json"));
	Node *root = lab_scene(manifest["model_path"]);
	add_child(root);
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(root->find_child("Skeleton3D", true, false));
	const Dictionary roles = manifest["humanoid_map"];
	Dictionary entry;
	const Array catalog = GvhmrPack::catalog();
	for (int i = 0; i < catalog.size(); i++) {
		if (String(Dictionary(catalog[i])["name"]) == clip) {
			entry = catalog[i];
		}
	}
	const Ref<Animation> source = GvhmrPack::retarget(GvhmrPack::source_path(entry), skeleton, roles, GvhmrPack::options_of(entry));
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation(clip, source);
	Dictionary settings;
	const std::pair<const char *, double> values[] = { { "normal", 4.1 }, { "spread", 0.5 }, { "deep", 5.6 }, { "depth", 2.2 }, { "deep_gap", 4 }, { "turn", 5.0 }, { "turn_gap", 4 }, { "chance", 60 }, { "sway", 1.1 } };
	for (const auto &one : values) {
		settings[one.first] = one.second;
	}
	ClipIdlePreview preview;
	preview.settings = settings;
	preview.prepare(library, clip, skeleton, roles);
	const std::pair<const char *, double> baked[] = { { "_deep", 1.729 }, { "_left", 3.0 }, { "_right", 3.0 }, { "_sway_left", 0.881 }, { "_sway_right", 0.880 } }; // the most any bone is turned, in degrees
	for (const auto &one : baked) {
		const Ref<Animation> made = library->get_animation(clip + String(one.first));
		double most = 0.0;
		for (int track = 0; track < source->get_track_count(); track++) {
			for (int key = 0; source->track_get_type(track) == Animation::TYPE_ROTATION_3D && key < source->track_get_key_count(track); key++) {
				most = MAX(most, lab_degrees_between(source->track_get_key_value(track, key), made->track_get_key_value(track, key)));
			}
		}
		UtilityFunctions::print(vformat("IDLE_VARIATION_CHECK %s turns a bone up to %.3f deg", one.first, most));
		check(Math::abs(most - one.second) < 0.05, vformat("%s turns a bone up to %.3f deg, not %.3f", one.first, most, one.second));
	}
	Ref<IdleVariationNative> variation;
	variation.instantiate();
	variation->configure(settings);
	variation->set_seed(42);
	variation->start();
	const std::map<String, String> letters = { { "", "." }, { "_deep", "D" }, { "_left", "l" }, { "_right", "r" }, { "_sway_left", "L" }, { "_sway_right", "R" } };
#ifdef REAL_T_IS_DOUBLE // (randf_range draws other numbers in the double build)
	const String expected = "LD.r.RDL..RlDLRrLD.l.D.lRLD.RL.rRDL.RL.lDR.LRLrD.RLDrRLRLDlR";
#else
	const String expected = "LDRlL.RLDRrL.RD..lLDR.LR.DlL..RLDl.RL.Dr..RDLRlLRLDr.RLD.lRL";
#endif
	String breaths;
	double seconds = 0.0;
	for (int i = 0; i < 60; i++) {
		const Dictionary breath = variation->next_breath();
		breaths += letters.at(breath["suffix"]);
		seconds += double(breath["seconds"]);
	}
	UtilityFunctions::print(vformat("IDLE_VARIATION_CHECK 60 breaths %s in %.2f s", breaths, seconds));
	check(breaths == expected, String("the breaths are not ") + expected);
	finish();
	co_return;
}

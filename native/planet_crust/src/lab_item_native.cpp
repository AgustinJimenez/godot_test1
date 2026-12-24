#include "lab_item_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_point_query_parameters3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
constexpr double TABLE_TOP = 0.85;
constexpr double TORSO_HALF_THICKNESS = 0.08; // m: the arm and the item must stay this far from the hips-chest-head line
const Vector3 FLOOR_ITEM_AT(1.6, 0.0, 0.2); // a stone on the floor, away from the table

Vector3 rounded(const Vector3 &p_at) {
	return p_at.snapped(Vector3(0.01, 0.01, 0.01));
}

Ref<Item> item(const String &p_id) {
	return lab_load<Item>(vformat("res://items/%s.tres", p_id));
}

bool in_table(const Vector3 &p_at, double p_give) {
	return Math::abs(p_at.x) < 1.0 && p_at.y < TABLE_TOP - p_give && p_at.z < -0.67 && p_at.z > -1.33;
}

double health_of(const Node *p_node) {
	return p_node->get_node<Health>("Health")->current;
}
} // namespace

void ItemLab::_ready() {
	shots = lab_flag("--item-shots");
	shot_dir = lab_argument("--shot-dir", "E:/Temp/claude/itemshots");
	hand_camera = lab_flag("--hand-cam");
	if (shots) {
		DirAccess::make_dir_recursive_absolute(shot_dir);
	}
	build();
	task = play();
}

void ItemLab::build() {
	lab_sun(this, Vector3(-50.0, 35.0, 0.0))->set_shadow(true);
	lab_sky(this, Color(0.5, 0.55, 0.62), Color(0.55, 0.55, 0.58));
	const struct {
		Vector3 size, at;
		Color color;
	} boxes[] = { { Vector3(30.0, 0.4, 30.0), Vector3(0.0, -0.2, 0.0), Color(0.45, 0.45, 0.42) }, { Vector3(2.0, TABLE_TOP, 0.7), Vector3(0.0, TABLE_TOP * 0.5, -1.0), Color(0.5, 0.36, 0.22) } };
	for (const auto &box : boxes) {
		lab_box_mesh(lab_box(this, box.size, box.at), box.size, Vector3(), lab_paint(box.color));
	}
	player = lab_scene<Player>("res://actors/player/player.tscn");
	player->third_person_start = lab_flag("--third");
	add_child(player);
	player->skeleton->connect("skeleton_updated", callable_mp(this, &ItemLab::on_pose));
	const bool trace = lab_flag("--joint-log=trace");
	if (trace || lab_flag("--joint-log")) {
		joints = memnew(LabJointRecorder)->setup(player->skeleton, "item_lab", trace, player->body->anim_player);
		add_child(joints);
	}
	player->set_global_position(Vector3(0.0, 0.05, 0.6));
	hands = Object::cast_to<PlayerItemHands>(player->item_hands);
	hands->connect("struck", callable_mp(this, &ItemLab::on_struck));
	hands->connect("thrown", callable_mp(this, &ItemLab::on_thrown));
	const bool upper = lab_flag("--upper"), low = lab_flag("--side-floor");
	if (upper || low || hand_camera || lab_flag("--side")) {
		side_camera = memnew(Camera3D);
		add_child(side_camera);
		side_camera->set_fov(upper ? 32.0 : 40.0);
		if (upper) { // the upper body and the table, closer
			side_camera->look_at_from_position(Vector3(2.4, 1.25, -0.2), Vector3(0.0, 1.05, -0.55));
		} else if (low) {
			side_camera->look_at_from_position(Vector3(1.6, 1.0, 2.8), Vector3(1.6, 0.6, 0.65));
		} else {
			side_camera->look_at_from_position(Vector3(3.2, 1.2, -0.5), Vector3(0.0, 0.85, -0.5));
		}
	}
	const auto put = [this](const String &p_name, const String &p_id, const Vector3 &p_at) {
		ItemPickup *pickup = lab_scene<ItemPickup>("res://levels/props/item_pickup.tscn");
		pickup->item = item(p_id);
		add_child(pickup);
		pickup->set_global_position(p_at);
		pickups[p_name] = pickup;
	};
	double x = -0.75;
	for (const String &id : { String("apple"), String("medikit"), String("stone"), String("bar") }) {
		put(id, id == "bar" ? lab_argument("--bar-item", "metal_bar") : id, Vector3(x, TABLE_TOP, -0.7));
		x += 0.5;
	}
	dummy = lab_scene<Node3D>("res://levels/props/target_dummy.tscn");
	add_child(dummy);
	dummy->set_global_position(Vector3(0.0, 0.0, -4.0));
	put("floor_stone", "stone", FLOOR_ITEM_AT);
}

// --- the run ---

void ItemLab::expect(bool p_ok, const String &p_what) {
	done.push_back((p_ok ? "ok " : "FAIL ") + String(p_what));
	if (joints != nullptr) {
		joints->mark(p_what);
	}
	if (!p_ok) {
		failures.push_back(p_what);
	}
}

bool ItemLab::holds(const String &p_id) const {
	const Item *carried = Object::cast_to<Item>((Object *)hands->get_carried());
	return carried != nullptr && String(carried->id) == p_id;
}

int ItemLab::owned(const String &p_id) const {
	return Object::cast_to<Inventory>(player->inventory)->count_of(item(p_id));
}

void ItemLab::place(const Vector3 &p_at, double p_pitch_degrees) {
	player->set_global_position(p_at);
	player->set_velocity(Vector3());
	player->_look_yaw = 0.0;
	player->_look_pitch = Math::deg_to_rad(p_pitch_degrees);
}

LabTask ItemLab::free_hands(int p_wait) {
	co_await lab_physics_frames(this, p_wait + 1);
	while (hands->is_busy()) {
		co_await lab_physics_frame(this);
	}
}

LabTask ItemLab::take(String p_id) {
	doing = "take " + p_id;
	co_await lab_physics_frames(this, 25);
	co_await lab_process_frame(this);
	if (!hands->pick_up(pickups[p_id])) {
		failures.push_back("could not start taking " + p_id);
	} else {
		done.push_back(doing);
		if (joints != nullptr) {
			joints->mark(doing);
		}
	}
	co_await free_hands();
}

LabTask ItemLab::throw_at(Node3D *p_target, String p_what) {
	const double before = health_of(p_target);
	doing = "throw";
	hands->throw_carried();
	co_await free_hands(120);
	expect(health_of(p_target) < before, vformat("%s (%.1f -> %.1f)", p_what, before, health_of(p_target)));
}

LabTask ItemLab::play() {
	const String bar = lab_argument("--bar-item", "metal_bar");
	Health *health = Object::cast_to<Health>(player->health);
	const auto stand_at = [this](const String &p_id) {
		place(Vector3(pickups[p_id]->get_global_position().x, 0.05, -0.3), -38.0);
		player->set_rotation(Vector3());
	};
	co_await free_hands(39);

	stand_at("apple");
	co_await take("apple");
	expect(holds("apple"), "apple in hand");
	if (lab_flag("--apple-only")) {
		co_await free_hands(300);
		finish();
		co_return;
	}
	health->current = 60.0;
	doing = "eat";
	hands->use_carried();
	co_await free_hands();
	expect(health->current > 65.0, vformat("ate the apple: health 60 -> %.0f", health->current));
	expect(owned("apple") == 0, "apple consumed");

	stand_at("medikit");
	co_await take("medikit");
	health->current = 20.0;
	doing = "heal";
	hands->use_carried();
	co_await free_hands();
	expect(health->current >= 69.0, vformat("medikit healed: %.0f", health->current));

	stand_at("stone");
	co_await take("stone");
	expect(holds("stone"), "stone in hand");
	// a swing and a throw are made with room around them (the clips lunge forward: against the table the head goes into it)
	player->set_global_position(Vector3(player->get_global_position().x, 0.05, 0.9));
	player->set_velocity(Vector3());
	doing = "swing stone";
	expect(hands->swing_carried(), "swing with the stone starts");
	co_await free_hands();
	expect(struck, "the stone blow landed");
	place(Vector3(-0.1, 0.05, 1.2), 0.0); // level, in line with the dummy: the hand is 0.18 m to the right of the aim
	co_await throw_at(dummy, "the thrown stone hurt the dummy");
	expect(throw_speed > 5.0, vformat("stone thrown at %.1f m/s", throw_speed));

	stand_at("bar");
	co_await take("bar");
	expect(holds(bar), "bar in hand");
	doing = "walk with the bar";
	co_await free_hands();
	for (int i = 0; i <= 121; i++) { // 2 s
		player->movement_input_override = Vector2(0.0, -1.0);
		player->set_rotation(Vector3());
		if (i < 121) {
			co_await lab_physics_frame(this);
		}
	}
	player->movement_input_override = Variant();
	player->set_rotation(Vector3(0.0, Math_PI, 0.0)); // (the strike goes away from the table: the walk ends next to it, and a long blade's swing went through it)
	co_await free_hands(40);
	struck = false;
	doing = "swing bar";
	expect(hands->swing_carried(), "swing with the bar starts");
	co_await free_hands();
	expect(struck, "the bar blow landed");
	doing = "stow bar";
	expect(hands->stow_carried(), "putting the bar away starts");
	co_await free_hands();
	expect(!holds(bar) && owned(bar) == 1, "the bar is put away and still in the inventory");
	player->set_rotation(Vector3());
	co_await free_hands();

	const Vector3 start = FLOOR_ITEM_AT + Vector3(0.0, 0.05, 1.8); // the player walks up to it first (the E ray reaches further than an arm), then crouches
	place(start, -55.0);
	co_await take("floor_stone");
	const double walked = player->get_global_position().distance_to(start);
	expect(walked > 1.0, vformat("the player walked up to the stone (%.2f m)", walked));
	expect(holds("stone") && owned("stone") >= 1, "stone from the floor in hand");
	expect(table_frames == 0, vformat("no arm point or item inside the table (%d frames, %s)", table_frames, table_parts.keys()));
	expect(torso_frames <= 16 && torso_worst <= 0.05, // (13 today, all brief: the forearm at the start of the return after the stone swing, the item low against the torso in the floor squat; each <= 4 cm)
			vformat("hand, forearm and item stay out of the torso (%d frames, deepest %.3f m, %s)", torso_frames, torso_worst, torso_parts.keys()));
	dummy->set_global_position(Vector3(1.6, 0.0, -1.6)); // 2.4 m away: the first throw was at 4.6 m
	player->_look_pitch = 0.0;
	co_await throw_at(dummy, "the second throw (2.4 m) hurt the dummy too");

	// a different kind of actor: the humanoid NPC (a character body on the actors' layer), with a stone from the inventory
	Node3D *npc = lab_scene<Node3D>("res://actors/npcs/humanoid_actor/humanoid_actor.tscn");
	add_child(npc);
	npc->set_global_position(Vector3(1.6, 0.05, -1.6));
	dummy->set_global_position(Vector3(8.0, 0.0, -4.0));
	const Ref<Item> stone = item("stone");
	Object::cast_to<Inventory>(player->inventory)->add_item(stone, 1);
	player->carry_item(stone);
	hands->set_carried(stone);
	co_await free_hands(60);
	co_await throw_at(npc, "a thrown stone hurt the NPC");
	expect(eye_inside_frames == 0, vformat("the first-person eye was never inside the world's geometry (%d frames; closest to a surface %.2f m)", eye_inside_frames, eye_clearance));
	finish();
}

void ItemLab::on_thrown(Object *p_body) {
	throw_speed = Object::cast_to<RigidBody3D>(p_body)->get_linear_velocity().length();
}

void ItemLab::finish() {
	Dictionary counts;
	const Array frames = updates.values();
	for (int64_t i = 0; i < frames.size(); i++) {
		counts[frames[i]] = (int)counts.get(frames[i], 0) + 1;
	}
	UtilityFunctions::print("EAT_WRIST_TO_HEAD min m: ", Math::snapped(eat_nearest_head, 0.001));
	UtilityFunctions::print("ARM_JUMPS (mm, doing, mode, frame): ", arm_jumps);
	UtilityFunctions::print("FINAL_JUMPS (mm, doing, mode, frame): ", final_jumps);
	UtilityFunctions::print("SKELETON_UPDATES per process frame (updates: frames): ", counts);
	UtilityFunctions::print(vformat("ITEM_CHECK %s reach_errors=%s %s | %s", failures.is_empty() ? "PASS" : "FAIL", hands->get_reach_errors(), String("; ").join(failures), String("; ").join(done)));
	if (lab_flag("--item-check")) {
		get_tree()->quit(failures.is_empty() ? 0 : 1);
	}
}

// --- every frame ---

void ItemLab::_physics_process(double) {
	frame++;
	if (modifier() != nullptr) {
		modifier()->set_record_bones(true);
		measure_clipping();
		measure_arm();
	}
	measure_eye();
}

void ItemLab::_process(double p_delta) {
	if (side_camera != nullptr) {
		side_camera->make_current();
	}
	const Skeleton3D *skeleton = player->skeleton;
	const int bone = skeleton->find_bone(player->body->resolve_bone_name("RightHand"));
	if (hand_camera && bone >= 0) {
		const Vector3 hand = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone).origin);
		hand_focus = focused ? hand_focus.lerp(hand, MIN(p_delta * 5.0, 1.0)) : hand;
		focused = true;
		side_camera->set_fov(38.0);
		side_camera->look_at_from_position(hand_focus + Vector3(0.95, 0.12, 0.2), hand_focus + Vector3(0.0, 0.02, 0.0));
	}
	const uint64_t now = Engine::get_singleton()->get_process_frames();
	if (shots && ((hands->is_busy() && now % 4 == 0) || (hands->get_carried().get_type() == Variant::OBJECT && now % 20 == 0))) {
		lab_picture(this, vformat("%s/item_%03d.png", shot_dir, shot_index++));
	}
}

// The hand and the elbow against the player (the body walking or squatting is no snap of the arm): a move over the limit from one look to the next.
void ItemLab::note_jump(ArmPlace &r_last, const ArmPlace &p_now, double p_limit, Array &r_jumps) const {
	if (r_last.known) {
		const double jump = MAX(p_now.hand.distance_to(r_last.hand), p_now.elbow.distance_to(r_last.elbow));
		if (jump > p_limit) {
			r_jumps.push_back(Array::make(Math::round(jump * 1000.0), doing, PlayerItemHands::mode_name(hands->get_mode()), frame));
		}
	}
	r_last = p_now;
}

// As the skeleton left them (after the animation and every modifier, authored clips included).
void ItemLab::on_pose() {
	if (hands == nullptr) {
		return;
	}
	const uint64_t now = Engine::get_singleton()->get_process_frames();
	updates[now] = (int)updates.get(now, 0) + 1;
	const Skeleton3D *skeleton = player->skeleton;
	const int hand = skeleton->find_bone(player->body->resolve_bone_name("RightHand")), elbow = skeleton->find_bone(player->body->resolve_bone_name("RightForeArm"));
	if (hand < 0 || elbow < 0) {
		return;
	}
	const Transform3D to_player = player->get_global_transform().affine_inverse() * skeleton->get_global_transform();
	last_final.known = last_final.known && frame > 60;
	note_jump(last_final, { true, to_player.xform(skeleton->get_bone_global_pose(hand).origin), to_player.xform(skeleton->get_bone_global_pose(elbow).origin) }, 0.06, final_jumps);
}

// As the hand IK placed them.
void ItemLab::measure_arm() {
	const PlayerHandHoldIKModifier *ik = modifier();
	const Dictionary bones = ik->get_debug_bones(), wrists = ik->get_debug_wrist();
	if (ik->get_weight() <= 0.05 || !wrists.has(StringName("right")) || !bones.has(StringName("RightForeArm"))) {
		last_arm.known = false;
		return;
	}
	const Vector3 wrist = wrists[StringName("right")];
	if (hands->get_mode() == PlayerItemHands::EAT && bones.has(StringName("Head"))) {
		eat_nearest_head = MIN(eat_nearest_head, (double)wrist.distance_to(bones[StringName("Head")]));
	}
	const Transform3D to_player = player->get_global_transform().affine_inverse();
	note_jump(last_arm, { true, to_player.xform(wrist), to_player.xform(Vector3(bones[StringName("RightForeArm")])) }, 0.04, arm_jumps);
}

// The whole arm and the item against the table's box and the torso (a capsule round the spine).
void ItemLab::measure_clipping() {
	const PlayerHandHoldIKModifier *ik = modifier();
	const Dictionary bones = ik->get_debug_bones(), wrists = ik->get_debug_wrist();
	const int mode = hands->get_mode();
	if (mode == PlayerItemHands::CLIP_SWING || mode == PlayerItemHands::CLIP_THROW || mode == PlayerItemHands::CLIP_EAT || mode == PlayerItemHands::EAT || ik->get_weight() <= 0.05 || !wrists.has(StringName("right")) ||
			!bones.has(StringName("Hips"))) {
		return; // (an authored clip's own arm, the IK only follows it; and eating: the hand is at the face, inside the line that ends at the head)
	}
	const auto at = [&](const char *p_role) { return Vector3(bones[StringName(p_role)]); };
	const Vector3 hips = at("Hips"), chest = at("Spine2"), head = at("Head"), shoulder = at("RightArm"), elbow = at("RightForeArm"), wrist = wrists[StringName("right")];
	table_frames += in_table(wrist, 0.02) ? 1 : 0;
	const struct {
		const char *part;
		Vector3 at;
	} probes[] = { { "wrist", wrist }, { "forearm", elbow.lerp(wrist, 0.6) }, { "item", wrist + (wrist - elbow).normalized() * 0.075 }, // (the palm's middle, where the item is held)
		{ "upper_25", shoulder.lerp(elbow, 0.25) }, { "fore_25", elbow.lerp(wrist, 0.25) }, { "upper_50", shoulder.lerp(elbow, 0.5) }, { "fore_50", elbow.lerp(wrist, 0.5) }, { "upper_75", shoulder.lerp(elbow, 0.75) },
		{ "fore_75", elbow.lerp(wrist, 0.75) } };
	Geometry3D *geometry = Geometry3D::get_singleton();
	for (const auto &probe : probes) {
		if (in_table(probe.at, String(probe.part) == "item" ? 0.05 : 0.02)) { // (the item's point is an estimate, and an item rests on the surface: more give)
			table_frames++;
			table_parts[probe.part] = true;
			UtilityFunctions::print("TABLE_IN doing=", doing, " ", probe.part, " ", rounded(probe.at));
		}
		const double depth = TORSO_HALF_THICKNESS -
				MIN(geometry->get_closest_point_to_segment(probe.at, hips, chest).distance_to(probe.at), geometry->get_closest_point_to_segment(probe.at, chest, head).distance_to(probe.at));
		if (depth > 0.0) {
			torso_frames++;
			torso_worst = MAX(torso_worst, depth);
			torso_parts[probe.part] = true;
			UtilityFunctions::print("TORSO_IN doing=", doing, " frame=", frame, " ", probe.part, " depth_mm=", Math::round(depth * 1000.0), " mode=", PlayerItemHands::mode_name(mode));
		}
	}
}

// The first-person eye against the world: frames in which it is inside something, and the closest it came to a surface.
void ItemLab::measure_eye() {
	const Camera3D *camera = player->camera;
	if (camera == nullptr || !camera->is_current()) {
		return;
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	const Vector3 eye = camera->get_global_position();
	Ref<PhysicsPointQueryParameters3D> point;
	point.instantiate();
	point->set_position(eye);
	point->set_collision_mask(1);
	if (!space->intersect_point(point, 1).is_empty()) {
		eye_inside_frames++;
		UtilityFunctions::print("EYE_INSIDE doing=", doing, " frame=", frame, " eye=", eye, " mode=", PlayerItemHands::mode_name(hands->get_mode()));
	}
	for (const Vector3 &way : { Vector3(0, 1, 0), Vector3(0, -1, 0), Vector3(-1, 0, 0), Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 0, 1) }) {
		const Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(eye, eye + way * 0.5, 1));
		if (!hit.is_empty()) {
			eye_clearance = MIN(eye_clearance, (double)eye.distance_to(hit["position"]));
		}
	}
}

// The foot IK labs' bigger nodes: the IK-off / IK-on row, the ledge course and the slope sweep (lab_foot_ik_native.h says what each is).

#include "lab_foot_ik_native.h"

#include "climb_faces_native.h"
#include "climb_props_native.h"
#include "foot_ik_v2_install_native.h"
#include "lab_bvh_native.h"
#include "lab_check_native.h"
#include "player_pose_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/csg_box3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

bool headless_run() {
	return DisplayServer::get_singleton()->get_name() == "headless";
}

void add_backdrop(Node *p_parent, const Color &p_background, const Color &p_ambient) {
	Ref<Environment> sky;
	sky.instantiate();
	sky->set_background(Environment::BG_COLOR);
	sky->set_bg_color(p_background);
	sky->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	sky->set_ambient_light_color(p_ambient);
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(sky);
	p_parent->add_child(world);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50.0, 30.0, 0.0));
	p_parent->add_child(sun);
}

StaticBody3D *box_body(const Vector3 &p_size) {
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(box);
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	body->add_child(shape);
	return body;
}

} // namespace

// --- the IK-off / IK-on row ---

namespace {
constexpr double SPACING = 2.2;
constexpr double LABEL_HEIGHT = 2.25;
constexpr int SETTLE_FRAMES = 120; // the worst case ignores the start
constexpr const char *JOINT_ROLES[] = { "hip", "knee", "foot", "toe" };

struct Clip {
	const char *label;
	const char *name;
	double speed; // m/s: the IK takes a still character as idle (it squats to put a swinging foot on the floor), so each host reports its animation's speed
};
constexpr Clip CLIPS[] = {
	{ "IDLE", "unarmed_idle", 0.0 },
	{ "WALK", "unarmed_walk", 1.6 },
	{ "RUN", "unarmed_sprint", 5.0 },
	{ "STRAFE LEFT", "unarmed_walk_left", 1.4 },
	{ "STRAFE RIGHT", "unarmed_walk_right", 1.4 },
	{ "DIAG FWD-LEFT", "unarmed_walk_fwd_left", 1.6 },
	{ "DIAG FWD-RIGHT", "unarmed_walk_fwd_right", 1.6 },
	{ "CROUCH IDLE", "unarmed_crouch_idle", 0.0 },
	{ "CROUCH WALK", "unarmed_crouch_walk", 1.0 },
};
constexpr int CLIP_COUNT = sizeof(CLIPS) / sizeof(CLIPS[0]);

Transform3D published(const FootIKV2Modifier *p_v2, int p_bone) {
	return p_v2->final_pose[p_bone];
}

String playing(const FootIKV2Modifier *p_v2) {
	return Object::cast_to<PlayerBody>(p_v2->player_body)->anim_player->get_current_animation();
}

double axis_of(Key p_more, Key p_less) {
	const Input *input = Input::get_singleton();
	return (input->is_key_pressed(p_more) ? 1.0 : 0.0) - (input->is_key_pressed(p_less) ? 1.0 : 0.0);
}
} // namespace

void LabFootIkViewer::_ready() {
	PlayerTempWalk::set_use_in_headless(lab_flag("--temp-walk"));
	const int count = CLIP_COUNT * 2;
	if (!embedded) {
		build_stage(count * SPACING + 4.0);
	}
	pairs.resize(CLIP_COUNT);
	for (int i = 0; i < count; i++) {
		build_character(i, count);
	}
	if (!embedded) {
		camera = memnew(Camera3D);
		camera->set_position(Vector3(0.0, 1.5, 6.0));
		add_child(camera);
		camera->set_current(true);
	}
}

void LabFootIkViewer::build_stage(double p_width) {
	add_backdrop(this, Color(0.08, 0.09, 0.11), Color(0.6, 0.62, 0.68));
	CSGBox3D *pad = memnew(CSGBox3D);
	pad->set_size(Vector3(p_width, 0.1, 8.0));
	pad->set_position(Vector3(0.0, -0.05, 0.0));
	pad->set_use_collision(true);
	add_child(pad);
}

void LabFootIkViewer::build_character(int p_index, int p_count) {
	const Clip &clip = CLIPS[p_index / 2];
	const bool ik_on = p_index % 2 == 1;
	Pair &pair = pairs[p_index / 2];
	const double x = (p_index - (p_count - 1) * 0.5) * SPACING;
	CharacterBody3D *root = memnew(CharacterBody3D);
	root->set_collision_layer(0); // the player walks through them, they only need the floor
	root->set_position(Vector3(x, 0.0, 0.0));
	Ref<CapsuleShape3D> shape; // the player scene's
	shape.instantiate();
	shape->set_radius(0.35);
	shape->set_height(1.8);
	CollisionShape3D *capsule = memnew(CollisionShape3D);
	capsule->set_shape(shape);
	capsule->set_position(Vector3(0.0, 0.9, 0.0));
	root->add_child(capsule);
	add_child(root);
	pair.hosts[ik_on] = root;
	PlayerBody *body = memnew(PlayerBody);
	body->set_name("Body");
	root->add_child(body);
	body->play_debug_anim(clip.name, 0.0);
	FootIKV2Modifier *v2 = FootIKV2InstallNative::install(body, body->skeleton);
	const auto text = [&](const String &p_text, int p_size, double p_height) {
		Label3D *made = memnew(Label3D);
		made->set_text(p_text);
		made->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
		made->set_font_size(p_size);
		made->set_outline_size(8);
		made->set_position(Vector3(x, p_height, 0.0));
		add_child(made);
		return made;
	};
	text(vformat("%s\nIK %s", clip.label, ik_on ? "ON" : "OFF"), 36, LABEL_HEIGHT)->set_modulate(ik_on ? Color(0.4, 1.0, 0.5) : Color(1.0, 0.6, 0.4));
	if (!ik_on) {
		pair.off = v2;
		v2->enabled = false;
		return;
	}
	pair.on = v2;
	pair.label = text(String(), 30, LABEL_HEIGHT - 0.4);
	Ref<StandardMaterial3D> red;
	red.instantiate();
	red->set_albedo(Color(1.0, 0.1, 0.1));
	red->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(0.04);
	sphere->set_height(0.08);
	sphere->set_material(red);
	for (const char *side : { "left", "right" }) {
		for (const char *role : JOINT_ROLES) {
			MeshInstance3D *marker = memnew(MeshInstance3D);
			marker->set_mesh(sphere);
			marker->set_visible(false);
			add_child(marker);
			pair.markers[String(side) + "_" + role] = marker;
		}
	}
}

void LabFootIkViewer::_process(double p_delta) {
	if (embedded) {
		return;
	}
	const Input *input = Input::get_singleton();
	const double speed = (input->is_key_pressed(KEY_SHIFT) ? 12.0 : 4.0) * p_delta;
	camera->set_position(camera->get_position() + Vector3(input->get_axis("ui_left", "ui_right") + axis_of(KEY_D, KEY_A), axis_of(KEY_E, KEY_Q), axis_of(KEY_S, KEY_W)) * speed);
}

void LabFootIkViewer::_physics_process(double) {
	frames++;
	for (int i = 0; i < CLIP_COUNT; i++) { // floor contact first, then the speed the skeleton update will read
		for (CharacterBody3D *host : pairs[i].hosts) {
			host->set_velocity(Vector3(0, -1, 0));
			host->move_and_slide();
			host->set_velocity(Vector3(0.0, 0.0, -CLIPS[i].speed));
		}
	}
	if (frames > 10) {
		for (Pair &pair : pairs) {
			measure(pair);
		}
	}
	if (frames == 240 && !embedded && headless_run()) {
		for (const Pair &pair : pairs) {
			UtilityFunctions::print("[V2_COMPARISON] ", playing(pair.on), " passes=", pair.on->debug_passes, vformat(" max_diff_m=%.6f", pair.worst), " bone=", pair.worst_bone, " ",
					vformat("foot_deg_mean=%.2f foot_deg_max=%.2f ankle_dy_m=%.4f ball_dy_m=%.4f pelvis_drop_m=%.3f", pair.degrees_sum / MAX(pair.samples, 1), pair.degrees_max,
							pair.ankle_max, pair.ball_max, pair.drop_max),
					" ", pair.by_bone);
		}
		get_tree()->quit();
	}
}

// The distance between the two published poses (each against its own character's origin): shown over the ON character, the worst kept for the headless run.
void LabFootIkViewer::measure(Pair &r_pair) {
	const FootIKV2Modifier *on = r_pair.on, *off = r_pair.off;
	if (on->final_frame != off->final_frame) {
		return;
	}
	const bool settled = frames > SETTLE_FRAMES;
	const Vector3 on_root = on->get_skeleton()->get_global_position(), off_root = off->get_skeleton()->get_global_position();
	double now = 0.0;
	String now_bone;
	const Array bones = on->final_pose.keys();
	for (int i = 0; i < bones.size(); i++) {
		const int bone = bones[i];
		const double apart = ((published(on, bone).origin - on_root) - (published(off, bone).origin - off_root)).length();
		const String name = on->get_skeleton()->get_bone_name(bone);
		if (apart > now) {
			now = apart;
			now_bone = name;
		}
		if (settled) {
			r_pair.by_bone[name] = MAX((double)r_pair.by_bone.get(name, 0.0), apart);
		}
	}
	measure_feet(r_pair, on_root.y - off_root.y);
	if (settled && now > r_pair.worst) {
		r_pair.worst = now;
		r_pair.worst_bone = now_bone;
	}
	const PackedStringArray errors = joint_errors(r_pair, on_root, off_root);
	r_pair.label->set_text(vformat("%s\nworst %.1f cm (%s)\nfoot turn %.1f deg (mean %.1f)  ankle %+.1f cm", errors.is_empty() ? String("SYNCED") : "DIFF: " + String(", ").join(errors.slice(0, 2)),
			now * 100.0, now_bone, r_pair.degrees_now, r_pair.degrees_sum / MAX(r_pair.samples, 1), r_pair.ankle_now * 100.0));
	r_pair.label->set_modulate(errors.is_empty() ? Color(0.4, 1.0, 0.4) : Color(1.0, 0.35, 0.35));
	if (settled && !errors.is_empty() && frames % 60 == 0) {
		UtilityFunctions::print("[V2_DIFF] ", playing(on), " ", String(", ").join(errors));
	}
}

// What the leg bones' positions cannot show: how far each foot is turned from the animation (a tilted sole lifts the heel or toe off the floor) and how far
// the ankle and ball are raised or sunk, against each character's own origin.
void LabFootIkViewer::measure_feet(Pair &r_pair, double p_root_dy) {
	const Skeleton3D *skeleton = r_pair.on->get_skeleton();
	const bool settled = frames > SETTLE_FRAMES;
	r_pair.degrees_now = r_pair.ankle_now = 0.0;
	for (const char *side : { "l", "r" }) {
		const int foot = skeleton->find_bone(String("foot_") + side), ball = skeleton->find_bone(String("ball_") + side);
		if (foot < 0 || ball < 0 || !r_pair.on->final_pose.has(foot) || !r_pair.on->final_pose.has(ball)) {
			continue;
		}
		const Transform3D on_foot = published(r_pair.on, foot), off_foot = published(r_pair.off, foot);
		r_pair.degrees_now = MAX(r_pair.degrees_now, lab_degrees_between(on_foot.basis.get_rotation_quaternion(), off_foot.basis.get_rotation_quaternion()));
		const double ankle = on_foot.origin.y - off_foot.origin.y - p_root_dy;
		const double low = published(r_pair.on, ball).origin.y - published(r_pair.off, ball).origin.y - p_root_dy;
		if (Math::abs(ankle) > Math::abs(r_pair.ankle_now)) {
			r_pair.ankle_now = ankle;
		}
		if (settled) {
			r_pair.ankle_max = MAX(r_pair.ankle_max, Math::abs(ankle));
			r_pair.ball_max = MAX(r_pair.ball_max, Math::abs(low));
		}
	}
	if (settled) {
		r_pair.drop_max = MAX(r_pair.drop_max, r_pair.on->debug_pelvis_drop);
		r_pair.degrees_sum += r_pair.degrees_now;
		r_pair.degrees_max = MAX(r_pair.degrees_max, r_pair.degrees_now);
		r_pair.samples++;
	}
}

// The hip, knee, foot and toe of both legs whose rotation or place is off the animation's, as "Left Knee (9.1 deg)", worst first; a red sphere marks each.
PackedStringArray LabFootIkViewer::joint_errors(Pair &r_pair, const Vector3 &p_on_root, const Vector3 &p_off_root) {
	constexpr double ROT_BAD = 12.0, ROT_WARN = 8.0, POS_WARN = 0.05; // off by more than ROT_BAD degrees, or by ROT_WARN together with POS_WARN metres
	std::vector<std::pair<double, String>> found;
	const Array sides = r_pair.on->_legs.keys();
	for (int i = 0; i < sides.size(); i++) {
		String side = sides[i];
		const Dictionary leg = r_pair.on->_legs[sides[i]];
		for (const char *role : JOINT_ROLES) {
			const int bone = leg[role];
			MeshInstance3D *marker = r_pair.markers[side + "_" + role];
			bool bad = false;
			if (r_pair.on->final_pose.has(bone) && r_pair.off->final_pose.has(bone)) {
				const Transform3D on = published(r_pair.on, bone), off = published(r_pair.off, bone);
				const double turned = lab_degrees_between(on.basis.orthonormalized().get_rotation_quaternion(), off.basis.orthonormalized().get_rotation_quaternion());
				const double apart = ((on.origin - p_on_root) - (off.origin - p_off_root)).length();
				bad = turned > ROT_BAD || (turned > ROT_WARN && apart > POS_WARN);
				if (bad) {
					found.push_back({ turned, vformat("%s %s (%.1f deg)", side.capitalize(), String(role).capitalize(), turned) });
					marker->set_global_position(on.origin);
				}
			}
			marker->set_visible(bad);
		}
	}
	std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
	PackedStringArray errors;
	for (const auto &entry : found) {
		errors.push_back(entry.second);
	}
	return errors;
}

// --- the ledge course ---

namespace {
const Vector3 AREA(0.0, 0.0, 150.0); // where the climb area stands in the playground: the course is built in its coordinates
constexpr double WALL_Z = 170.0; // the walls' centre, in the world; their faces (toward the stations) are 1 m before it
constexpr double FACE_Z = WALL_Z - 1.0;

// (the lab is still setting up its own children: everything is added a moment later)
void add_box(Node *p_area, const Vector3 &p_at, const Vector3 &p_size) {
	Ref<BoxMesh> box;
	box.instantiate();
	box->set_size(p_size);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(box);
	StaticBody3D *body = box_body(p_size);
	body->add_child(mesh);
	body->set_position(p_at);
	p_area->call_deferred("add_child", body);
}

void add_sign(Node *p_area, const Vector3 &p_at, const String &p_text) {
	Label3D *label = memnew(Label3D);
	label->set_text(p_text);
	label->set_pixel_size(0.01);
	label->set_font_size(48);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	label->set_position(p_at);
	p_area->call_deferred("add_child", label);
}

void add_wall(Node *p_area, const Vector3 &p_base, const Vector3 &p_size, const String &p_text) {
	add_box(p_area, p_base + Vector3(0.0, p_size.y * 0.5, 0.0), p_size);
	add_sign(p_area, p_base + Vector3(0.0, p_size.y + 0.6, -p_size.z * 0.5), p_text);
}

bool one_of(int p_frame, std::initializer_list<int> p_frames) {
	return std::find(p_frames.begin(), p_frames.end(), p_frame) != p_frames.end();
}
} // namespace

Player *LabFootIkLedges::player() const {
	return Object::cast_to<Player>(get_parent()->get_node_or_null(NodePath("Player")));
}

void LabFootIkLedges::_ready() {
	headless = headless_run();
	demo_hold = lab_flag("--demo-hold");
	demo_own_camera = lab_flag("--demo-own-cam");
	if (headless) {
		return;
	}
	Node3D *area = memnew(Node3D);
	area->set_name("LedgeCourse");
	area->set_position(AREA);
	get_parent()->call_deferred("add_child", area);
	const double z = WALL_Z - AREA.z;
	add_wall(area, Vector3(-10.0, 0.0, z), Vector3(6.0, 2.5, 2.0), "Ledge 2.5 m: jump at it");
	add_wall(area, Vector3(-3.0, 0.0, z), Vector3(4.0, 4.0, 2.0), "Tower 4 m: leap from the ledge");
	add_wall(area, Vector3(6.0, 0.0, z), Vector3(8.0, 6.0, 2.0), "Hold wall 6 m: jump on");
	ClimbHoldWall *holds = memnew(ClimbHoldWall);
	holds->set_rows(9);
	holds->set_position(Vector3(6.0, 2.2, z - 1.0));
	holds->set_rotation(Vector3(0.0, Math_PI, 0.0)); // +Z is out of the wall: the face looks toward the ramps
	area->call_deferred("add_child", holds);
	const double beam_x = -22.0;
	for (int step = 0; step < 3; step++) { // three 0.25 m steps up to the 1 m platform
		const double height = 0.25 * (step + 1);
		add_box(area, Vector3(beam_x, height * 0.5, 23.75 + 0.5 * step), Vector3(3.0, height, 0.5));
	}
	add_box(area, Vector3(beam_x, 0.5, 26.5), Vector3(4.0, 1.0, 3.0));
	add_box(area, Vector3(beam_x, 0.5, 33.0), Vector3(0.3, 1.0, 10.0));
	add_box(area, Vector3(beam_x, 0.5, 39.5), Vector3(4.0, 1.0, 3.0));
	add_sign(area, Vector3(beam_x, 2.2, 24.0), "Beam 0.3 m: walk carefully");
	Player *one = player();
	if (one != nullptr && one->climb.is_null()) {
		PlayerClimbInstall::install(one);
	}
	demo_dir = lab_argument("--climb-demo");
	if (one != nullptr && !lab_flag("--mixamo-ledge")) {
		callable_mp(this, &LabFootIkLedges::use_gals_clips).call_deferred(true);
	}
}

void LabFootIkLedges::use_gals_clips(bool p_on) {
	if (gals_apply_ledge_clips(player(), p_on)) {
		gals = p_on;
	}
}

void LabFootIkLedges::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
	if (key != nullptr && key->is_pressed() && !key->is_echo() && key->get_keycode() == KEY_F9) {
		use_gals_clips(!gals);
	}
}

void LabFootIkLedges::_physics_process(double) {
	Player *one = player();
	if (one == nullptr || one->climb.is_null()) {
		return;
	}
	if (!headless) {
		log_live(one);
	}
	if (!demo_dir.is_empty()) {
		demo(one);
	}
}

// Near the ledge (standing still: a line every 30 frames as the reference; climbing, and a second after: every 3rd frame): the state, the clip and EVERY
// bone's place in the wall's frame (x along the wall from the player, y up from the player's feet, z past the wall's face: negative is out of the wall) with
// its global Y and Z axes, so a session's log shows how the body turns without a screenshot.
void LabFootIkLedges::log_live(Player *p_player) {
	const Vector3 at = p_player->get_global_position();
	const bool near = Math::abs(at.x + 10.0) < 4.0 && at.z > WALL_Z - 7.0 && at.z < WALL_Z + 3.0;
	live_idle = p_player->climb->is_active() ? 0 : live_idle + 1;
	live_frame++;
	const bool climbing = live_idle <= 60;
	if (climbing ? live_frame % 3 != 0 : !near || live_frame % 30 != 0) {
		return;
	}
	const Skeleton3D *skeleton = p_player->skeleton;
	const AnimationPlayer *anim = p_player->body->anim_player;
	String line = vformat("CLIMB_ALL f%d st%d clip %s %.2f/%.2f player %+.2f %.2f %+.2f yaw %.0f", live_frame, p_player->climb->state, anim->get_current_animation(),
			anim->get_current_animation_position(), anim->get_current_animation_length(), at.x, at.y, at.z - FACE_Z, Math::rad_to_deg((double)p_player->get_global_rotation().y));
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		const String name = skeleton->get_bone_name(bone);
		bool finger = false;
		for (const char *part : { "Index", "Middle", "Ring", "Pinky", "Thumb" }) {
			finger = finger || name.contains(part);
		}
		if (finger) {
			continue;
		}
		const Transform3D global = skeleton->get_global_transform() * skeleton->get_bone_global_pose(bone);
		const Vector3 y = global.basis.get_column(1), z = global.basis.get_column(2);
		line += vformat(" | %s %+.2f %.2f %+.2f", name.trim_prefix("mixamorig_").trim_prefix("mixamorig:"), global.origin.x - at.x, global.origin.y - at.y, global.origin.z - FACE_Z) +
				vformat(" y %+.2f %+.2f %+.2f z %+.2f %+.2f %+.2f", y.x, y.y, y.z, z.x, z.y, z.z);
	}
	UtilityFunctions::print(line);
}

double LabFootIkLedges::past_wall(Player *p_player, const String &p_role, Vector3 &r_at) const {
	const Skeleton3D *skeleton = p_player->skeleton;
	const int bone = skeleton->find_bone(p_player->body->_target_humanoid_map.get(p_role, ""));
	if (bone < 0) {
		return NAN;
	}
	r_at = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone).origin);
	return r_at.z - FACE_Z;
}

void LabFootIkLedges::shot() const {
	get_viewport()->get_texture()->get_image()->save_png(vformat("%s/demo_%d.png", demo_dir, demo_frame));
}

void LabFootIkLedges::demo(Player *p_player) {
	const int f = ++demo_frame;
	const int state = p_player->climb->state;
	Vector3 at;
	if (f == 60) {
		p_player->set_global_position(Vector3(-10.0, 1.7, WALL_Z - 1.6));
		p_player->set_rotation(Vector3(0.0, Math_PI, 0.0));
		p_player->set_velocity(Vector3());
	}
	if (f > 270 && f < 620 && f % 5 == 0) {
		String deep;
		for (const char *role : { "Hips", "Spine2", "Head", "LeftArm", "LeftHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightLeg", "RightFoot", "RightToeBase" }) {
			const double past = past_wall(p_player, role, at);
			if (!Math::is_nan(past)) {
				deep += vformat(" %s %+.2f", String(role).left(8), past);
			}
		}
		UtilityFunctions::print(vformat("CLIMB_TRACE f%d st%d y%.2f%s", f, state, p_player->get_global_position().y, deep));
	}
	if (f > 60 && f < 620 && state != 0) {
		for (const char *role : { "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase", "Hips", "Spine2" }) {
			const double past = past_wall(p_player, role, at);
			if (past > 0.02 && at.y < 2.45 && at.z < WALL_Z + 1.0) {
				UtilityFunctions::print(vformat("CLIMB_VIOL f%d st%d %s y%.2f in wall %.2f", f, state, role, at.y, past));
			}
		}
	}
	if (f == 200 || (demo_hold && one_of(f, { 86, 92, 98, 104, 110, 116, 122, 130, 140, 160 }))) {
		shot();
		UtilityFunctions::print("CLIMB_DEMO state ", state, " at ", p_player->get_global_position());
		for (const char *role : { "Hips", "Spine2", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase" }) {
			const double past = past_wall(p_player, role, at);
			if (!Math::is_nan(past)) {
				UtilityFunctions::print(vformat("CLIMB_DEMO bone %-12s y %.2f  z past wall %+.2f", role, at.y, past));
			}
		}
		Object *hands = p_player->climb->get_hands();
		const Dictionary targets = hands->get("targets"), wrists = hands->get("debug_wrist");
		for (const char *name : { "left", "right" }) {
			const StringName side = name;
			if (targets.has(side) && wrists.has(side)) {
				const Vector3 target = targets[side], wrist = wrists[side];
				UtilityFunctions::print("CLIMB_DEMO ", side, " target ", target, " wrist ", wrist, " off ", wrist - target);
			}
		}
	}
	if (f == (demo_hold ? 62 : 150) && !demo_own_camera) {
		Camera3D *camera = memnew(Camera3D);
		get_parent()->add_child(camera);
		camera->look_at_from_position(Vector3(-10.0, 1.9, WALL_Z - 4.2), Vector3(-10.0, 1.6, FACE_Z));
		camera->make_current();
	}
	if (f == 270 && !demo_hold) {
		p_player->movement_input_override = Vector2(0.0, -1.0); // W: pull up
	} else if (f == 271) {
		p_player->movement_input_override = Vector2();
	} else if (f == 420) { // on top: step back to the edge facing off it and crouch into a hang
		p_player->set_global_position(Vector3(-10.0, 2.5, WALL_Z - 0.7));
		p_player->set_rotation(Vector3());
		p_player->set_velocity(Vector3());
	} else if (f == 440) {
		Input::get_singleton()->action_press("crouch");
	} else if (f == 442) {
		Input::get_singleton()->action_release("crouch");
	}
	if (one_of(f, { 300, 330, 360, 390, 460, 490, 520, 550 })) {
		shot();
	}
	if (f == (demo_hold ? 170 : 620)) {
		get_tree()->quit();
	}
}

// --- the slope sweep ---

namespace {
constexpr double RAMP_THICKNESS = 0.4;
constexpr int SWEEP_SETTLE = 90; // the body lands and the IK settles
constexpr int SWEEP_WATCH = 240;
} // namespace

void LabFootIkSlopeSweep::_ready() {
	angles = lab_argument("--angles", "5,10,15,20,25,30,35,40,44,46,50,55,60,70").split_floats(",");
	yaws = lab_argument("--yaws", "0,45,90,135,180,-90").split_floats(",");
	if (!headless_run()) {
		add_backdrop(this, Color(0.12, 0.14, 0.18), Color(0.7, 0.72, 0.78));
	}
	StaticBody3D *floor = box_body(Vector3(400.0, 1.0, 400.0)); // far below, so a body sliding off the end of a ramp is caught
	add_child(floor);
	floor->set_position(Vector3(0.0, -60.0, 0.0));
	ramp = box_body(Vector3(24.0, RAMP_THICKNESS, 80.0));
	add_child(ramp);
	player = lab_scene<Player>("res://actors/player/player.tscn");
	add_child(player);
	player->movement_input_override = Vector2();
	begin_case();
}

void LabFootIkSlopeSweep::begin_case() {
	ramp->set_rotation(Vector3(Math::deg_to_rad(angle()), 0.0, 0.0));
	ramp->set_position(Vector3());
	const Transform3D tilted = ramp->get_global_transform();
	player->set_global_position(tilted.xform(Vector3(0.0, RAMP_THICKNESS * 0.5, 0.0)) + Vector3(0.0, 0.4, 0.0)); // a little above the middle of its top
	player->set_rotation(Vector3(0.0, Math::deg_to_rad(yaw()), 0.0));
	player->set_velocity(Vector3());
	uphill = tilted.basis.xform(Vector3(0.0, 0.0, -1.0));
	uphill.y = 0.0;
	uphill = uphill.normalized();
	frame = foot_moves = push_frames = walk_frames = floor_frames = 0;
	have_feet = false;
	max_uphill = 0.0;
}

void LabFootIkSlopeSweep::_physics_process(double) {
	if (at >= cases()) {
		return;
	}
	frame++;
	if (frame == SWEEP_SETTLE) {
		start = player->get_global_position();
	}
	if (frame > SWEEP_SETTLE) {
		watch();
	}
	if (frame < SWEEP_SETTLE + SWEEP_WATCH) {
		return;
	}
	judge();
	if (++at < cases()) {
		begin_case();
		return;
	}
	UtilityFunctions::print(vformat("FOOT_IK_V2_SLOPE_SWEEP %s cases=%d bad=%d floor_max_angle=%.0f", failures == 0 ? "PASS" : "FAIL", cases(), failures,
			Math::rad_to_deg((double)player->get_floor_max_angle())));
	get_tree()->quit(failures == 0 ? 0 : 1);
}

void LabFootIkSlopeSweep::watch() {
	constexpr double FOOT_MOVE = 0.012; // m a planted foot may move against the body in one frame
	const PlayerBody *body = player->body;
	const Skeleton3D *skeleton = body->skeleton;
	FootIKV2Modifier *v2 = Object::cast_to<FootIKV2Modifier>(skeleton->get_node_or_null(NodePath("FootIKV2")));
	if (v2 != nullptr && !v2->ledge_push().is_zero_approx()) {
		push_frames++;
	}
	const String clip = body->anim_player->get_current_animation();
	if (clip.contains("walk") || clip.contains("run") || clip.contains("sprint")) {
		walk_frames++;
	}
	floor_frames += player->is_on_floor() ? 1 : 0;
	max_uphill = MAX(max_uphill, (double)(player->get_global_position() - start).dot(uphill));
	const Transform3D to_local = player->get_global_transform().affine_inverse() * body->get_global_transform();
	bool moves = false;
	const char *names[] = { "foot_l", "foot_r" };
	for (int i = 0; i < 2; i++) {
		const int bone = skeleton->find_bone(names[i]);
		if (bone < 0) {
			continue;
		}
		const Vector3 here = to_local.xform(skeleton->get_bone_global_pose(bone).origin);
		moves = moves || (have_feet && here.distance_to(last_feet[i]) > FOOT_MOVE);
		last_feet[i] = here;
	}
	have_feet = true;
	foot_moves += moves ? 1 : 0;
}

void LabFootIkSlopeSweep::judge() {
	constexpr double STILL_DRIFT = 0.03; // m the body may move over the watch while standing
	constexpr double UPHILL_TOLERANCE = 0.03; // m the body may go UP the slope while sliding
	constexpr int MAX_FOOT_MOVES = 6; // frames with a foot move (a settle can shuffle a foot once or twice)
	const Vector3 moved = player->get_global_position() - start;
	const double drift = moved.length(), downhill = -moved.dot(uphill), stand_limit = Math::rad_to_deg((double)player->get_floor_max_angle());
	const bool standable = angle() <= stand_limit - 0.5, slides = angle() >= stand_limit + 0.5; // (at the limit either is fine)
	PackedStringArray problems;
	if (standable && drift > STILL_DRIFT) {
		problems.push_back(vformat("moved %.3f m", drift));
	}
	if (!standable && max_uphill > UPHILL_TOLERANCE) {
		problems.push_back(vformat("went UP the slope %.3f m", max_uphill));
	}
	if (push_frames > 0) {
		problems.push_back(vformat("ledge push %d frames", push_frames));
	}
	if (walk_frames > 0) {
		problems.push_back(vformat("walk clip %d frames", walk_frames));
	}
	if (standable && foot_moves > MAX_FOOT_MOVES) {
		problems.push_back(vformat("feet moved on %d frames", foot_moves));
	}
	if (slides) {
		const double across = Vector2(moved.x, moved.z).distance_to(Vector2(uphill.x, uphill.z) * -downhill);
		if (across > 0.3 * MAX(downhill, 1.0)) {
			problems.push_back(vformat("slid %.2f m sideways of the fall line (downhill %.2f)", across, downhill));
		}
	}
	failures += problems.is_empty() ? 0 : 1;
	UtilityFunctions::print(vformat("%-5s angle=%4.0f yaw=%5.0f drift=%.3f downhill=%.3f uphill_max=%.3f ", standable ? "STILL" : slides ? "SLIDE" : "LIMIT", angle(), yaw(), drift, downhill, max_uphill) +
			vformat("feet_moves=%d push=%d walk=%d floor=%d/%d %s", foot_moves, push_frames, walk_frames, floor_frames, SWEEP_WATCH,
					problems.is_empty() ? String("OK") : "BAD: " + String(", ").join(problems)));
}

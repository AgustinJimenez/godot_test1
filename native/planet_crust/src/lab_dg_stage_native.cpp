#include "lab_dg_stage_native.h"

#include "lab_stage_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
// The middle of a box whose top starts at y 0, z 0 and goes up towards -Z.
Vector3 ramp_middle(double p_degrees, double p_length, double p_thickness, double p_x = 0.0) {
	const double lean = Math::deg_to_rad(p_degrees), up = Math::sin(lean), along = Math::cos(lean);
	return Vector3(p_x, (p_length * up - p_thickness * along) * 0.5, -(p_length * along + p_thickness * up) * 0.5);
}

DGLocomotionVisual *add_visual(DGLocomotionBody *p_body, bool p_ybot) {
	DGLocomotionVisual *visual = p_ybot ? (DGLocomotionVisual *)memnew(DGYBotVisual) : memnew(DGPlayerVisual);
	visual->body = p_body;
	p_body->add_child(visual);
	p_body->hide_stand_in();
	return visual;
}

const char *yes(bool p_yes) {
	return p_yes ? "true" : "false";
}
} // namespace

// --- the lab ---

void DGLocomotionLab::_ready() {
	demo_walk = lab_flag("--demo-walk");
	build_course();
	body = memnew(DGLocomotionBody);
	body->set_position(Vector3(0.0, 0.1, 2.0));
	add_child(body);
	visual = add_visual(body, lab_flag("--ybot"));

	pivot = memnew(Node3D);
	add_child(pivot);
	SpringArm3D *arm = memnew(SpringArm3D);
	arm->set_length(4.4);
	arm->set_margin(0.2);
	arm->set_collision_mask(1);
	pivot->add_child(arm);
	camera = memnew(Camera3D);
	camera->set_fov(72.0);
	arm->add_child(camera);
	camera->make_current();

	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	hud = memnew(Label);
	hud->set_position(Vector2(24.0, 18.0));
	hud->add_theme_font_size_override("font_size", 16);
	hud->add_theme_color_override("font_color", Color(0.92, 0.95, 0.98));
	hud->add_theme_color_override("font_shadow_color", Color(0.0, 0.0, 0.0, 0.8));
	layer->add_child(hud);
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
}

void DGLocomotionLab::_process(double p_delta) {
	pivot->set_global_position(body->get_global_position() + Vector3(0.0, 1.55, 0.0));
	pivot->set_rotation(Vector3(camera_pitch, camera_yaw, 0.0));
	hud->set_text(text());
}

void DGLocomotionLab::_physics_process(double p_delta) {
	Input *input = Input::get_singleton();
	const Vector2 wanted = demo_walk ? Vector2(0.0, 1.0) : Vector2(input->get_axis("move_left", "move_right"), input->get_axis("move_back", "move_forward")).limit_length(1.0);
	body->set_move_input(Basis(Vector3(0, 1, 0), camera_yaw).xform(Vector3(wanted.x, 0.0, -wanted.y)), wanted.length());
	body->wants_sprint = input->is_action_pressed("sprint");
	body->wants_crouch = input->is_action_pressed("crouch");
	if (input->is_action_just_pressed("jump")) {
		body->request_jump();
	}
	visual->sync(p_delta);
}

void DGLocomotionLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	Input *input = Input::get_singleton();
	const bool captured = input->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> key = p_event;
	if (motion.is_valid() && captured) {
		camera_yaw = Math::wrapf(camera_yaw - motion->get_relative().x * 0.0025, -Math_PI, Math_PI);
		camera_pitch = CLAMP(camera_pitch - motion->get_relative().y * 0.0022, -1.15, 0.55);
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		if (key->get_keycode() == KEY_ESCAPE) {
			input->set_mouse_mode(captured ? Input::MOUSE_MODE_VISIBLE : Input::MOUSE_MODE_CAPTURED);
		} else if (key->get_keycode() == KEY_F3) {
			hud->set_visible(!hud->is_visible());
		}
	}
}

String DGLocomotionLab::text() const {
	return String("DG_GAME_SAMPLE locomotion port - recovered UBendCharacterMovementComponent model\n\n") + vformat("state        %s\n", body->machine.name()) +
			vformat("speed        %5.2f m/s   (ratio %.2f)\n", body->get_planar_speed(), body->get_speed_ratio()) + vformat("heading      %6.1f deg\n", Math::rad_to_deg(body->facing_yaw)) +
			vformat("slope        %6.1f deg\n", body->get_slope()) + vformat("capsule      %4.2f m\n", body->get_capsule_height()) + vformat("grounded     %s\n", body->is_grounded() ? "yes" : "no") +
			"\nWASD move | Shift sprint | Ctrl crouch | Space jump | F3 hud | Esc cursor";
}

void DGLocomotionLab::build_course() {
	lab_sun(this, Vector3(-52.0, -38.0, 0.0), 1.15)->set_shadow(true);
	const Ref<Environment> environment = lab_sky(this, Color(), Color(), 0.55);
	Ref<ProceduralSkyMaterial> look;
	look.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(look);
	environment->set_sky(sky);
	environment->set_background(Environment::BG_SKY);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);

	const Color prop(0.33, 0.30, 0.27);
	add_block(Vector3(60.0, 0.4, 60.0), Vector3(0.0, -0.2, 0.0), Color(0.24, 0.27, 0.24));
	for (const double lean : { 20.0, 40.0 }) { // a comfortable ramp and one near the steepest floor
		add_block(Vector3(4.0, 0.4, 10.0), ramp_middle(lean, 10.0, 0.4, lean * 0.35), Color(0.30, 0.34, 0.40), lean);
	}
	for (int step = 0; step < 4; step++) { // 0.3 m each: too high for a round capsule to roll over, so it is the step-up that climbs them
		const double height = 0.3 * (step + 1);
		add_block(Vector3(3.0, height, 0.6), Vector3(-7.0, height * 0.5, -2.0 - 0.6 * step), prop);
	}
	add_block(Vector3(3.2, 0.3, 4.0), Vector3(0.0, 1.55, -9.0), prop); // a tunnel that has to be crouched through
	for (const double x : { -1.6, 1.6 }) {
		add_block(Vector3(0.3, 1.4, 4.0), Vector3(x, 0.7, -9.0), prop);
	}
	for (int i = 0; i < 6; i++) { // landmarks to turn in place by, behind the start
		add_block(Vector3(0.5, 2.0, 0.5), Vector3(Math::sin(Math_TAU * i / 6.0) * 6.5, 1.0, 9.0 + Math::cos(Math_TAU * i / 6.0) * 6.5), prop);
	}
}

void DGLocomotionLab::add_block(const Vector3 &p_size, const Vector3 &p_at, const Color &p_color, double p_lean) {
	StaticBody3D *block = lab_box(this, p_size, p_at);
	block->set_rotation_degrees(Vector3(p_lean, 0.0, 0.0));
	lab_box_mesh(block, p_size, Vector3(), lab_paint(p_color));
}

// --- the viewer ---

void DGPlayerViewer::_ready() {
	Node3D *model = lab_scene<Node3D>("res://assets/models/dg_game_sample/player_locomotion.glb");
	ERR_FAIL_NULL(model);
	add_child(model);
	const Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(model->find_child("Skeleton3D", true, false));
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(model->find_child("AnimationPlayer", true, false));
	ERR_FAIL_COND(skeleton == nullptr || player == nullptr);
	const String clip = lab_argument("clip", "idle");
	UtilityFunctions::print("bones=", skeleton->get_bone_count());
	if (player->has_animation(clip)) {
		player->play(clip);
		player->seek(0.45, true);
		UtilityFunctions::print("playing ", clip, " tracks=", player->get_animation(clip)->get_track_count());
	} else {
		UtilityFunctions::print("no clip ", clip, "; there are ", String(", ").join(player->get_animation_list()));
	}
	lab_sun(this, Vector3(-35.0, 35.0, 0.0), 0.5);
	lab_sky(this, Color(0.15, 0.17, 0.2), Color(0.55, 0.6, 0.65), 0.3);
	Camera3D *camera = memnew(Camera3D);
	camera->set_fov(45.0);
	add_child(camera);
	camera->look_at_from_position(Vector3(0.0, 1.05, 2.4), Vector3(0.0, 0.95, 0.0));
}

// --- the checks ---

LabTask DGLocomotionCheck::play() {
	verdict = "DG_LOCOMOTION_CHECK";
	const String probe = lab_argument("probe");
	if (probe == "turns") {
		probe_turns();
	} else if (probe == "visual") {
		co_await probe_visual();
	} else if (probe == "slope") {
		co_await probe_slope();
	} else if (probe == "snap") {
		co_await probe_snap();
	} else if (probe == "lab") {
		co_await probe_lab();
	} else {
		UtilityFunctions::print("== DG_GAME_SAMPLE locomotion model ==");
		check_machine();
		co_await check_moves();
		co_await check_ground();
		co_await check_ybot();
		UtilityFunctions::print(vformat("== %d checks, %d failed ==", checks, failures.size()));
	}
	finish();
}

void DGLocomotionCheck::report(const String &p_label, bool p_ok, const String &p_detail) {
	checks++;
	UtilityFunctions::print(vformat("  %s  %-52s %s", p_ok ? "PASS" : "FAIL", p_label, p_detail));
	if (!p_ok) {
		failures.push_back(p_label);
	}
}

void DGLocomotionCheck::block(const Vector3 &p_size, const Vector3 &p_at, double p_lean) {
	StaticBody3D *body = lab_box(this, p_size, p_at);
	body->set_rotation_degrees(Vector3(p_lean, 0.0, 0.0));
	ground.push_back(body);
}

void DGLocomotionCheck::ramp(double p_degrees, double p_length) {
	block(Vector3(6.0, 0.4, p_length), ramp_middle(p_degrees, p_length, 0.4), p_degrees);
}

void DGLocomotionCheck::clear() {
	for (StaticBody3D *body : ground) {
		body->queue_free();
	}
	ground.clear();
	block(Vector3(80.0, 1.0, 80.0), Vector3(0.0, -0.5, 0.0));
}

DGLocomotionBody *DGLocomotionCheck::spawn(const Vector3 &p_at) {
	DGLocomotionBody *body = memnew(DGLocomotionBody);
	body->set_position(p_at);
	add_child(body);
	return body;
}

DGLocomotionVisual *DGLocomotionCheck::dress(DGLocomotionBody *p_body, bool p_ybot) {
	return add_visual(p_body, p_ybot);
}

LabTask DGLocomotionCheck::walk(DGLocomotionBody *p_body, int p_frames, Vector3 p_way, DGLocomotionVisual *p_visual) {
	for (int i = 0; i < p_frames; i++) {
		p_body->set_move_input(p_way, p_way.length());
		if (p_visual != nullptr) {
			p_visual->sync(1.0 / 60.0);
		}
		co_await lab_physics_frame(this);
	}
}

void DGLocomotionCheck::check_machine() {
	const auto after = [](DGLocomotionMachine &p_machine, double p_input, double p_angle, int p_ticks = 1) {
		p_machine.input_magnitude = p_input;
		p_machine.angle_to_input = p_angle;
		for (int i = 0; i < p_ticks; i++) {
			p_machine.tick(1.0 / 60.0);
		}
		return p_machine.name();
	};
	DGLocomotionMachine walks, turns, stops, lets_go;
	String state = after(walks, 0.9, 10.0);
	report("idle -> move under the turn threshold", state == "Move", state);
	state = after(turns, 0.9, 120.0);
	report("idle -> turn beyond the turn threshold", state == "Turn", state);
	state = after(turns, 0.0, 0.0, 120);
	report("turn finishes back to idle", state == "Idle", state);
	after(stops, 0.9, 0.0);
	stops.planar_speed = 0.1;
	state = after(stops, 0.0, 0.0);
	report("move -> idle once input and speed drop", state == "Idle", state);
	const String started = after(lets_go, 0.9, 150.0);
	state = after(lets_go, 0.0, 150.0, 40);
	report("turn can be cancelled after the minimum hold", started == "Turn" && state == "Idle", vformat("%s -> %s", started, state));
}

LabTask DGLocomotionCheck::check_moves() {
	clear();
	DGLocomotionBody *body = spawn();
	co_await lab_physics_frames(this, 8);
	co_await walk(body, 45);
	const double moving = body->get_planar_speed();
	String state = body->machine.name();
	report("forward input accelerates into Move", state == "Move" && moving > 2.0, vformat("state %s, %.2f m/s", state, moving));
	co_await walk(body, 90, Vector3());
	const double stopped = body->get_planar_speed();
	state = body->machine.name();
	report("released input brakes back to Idle", state == "Idle" && stopped < 0.3, vformat("state %s, %.2f m/s", state, stopped));
	body->queue_free();

	body = spawn();
	co_await lab_physics_frames(this, 8);
	co_await walk(body, 80, Vector3(1, 0, 0));
	const double turned = Math::abs(Math::rad_to_deg(body->facing_yaw));
	report("turn in place reaches a 90 deg heading", turned > 70.0, vformat("%.1f deg turned", turned));
	body->queue_free();

	body = spawn();
	co_await lab_physics_frames(this, 8);
	const double standing = body->get_capsule_height();
	body->wants_crouch = true;
	co_await lab_physics_frames(this, 40);
	report("crouch shrinks the capsule", body->get_capsule_height() < standing - 0.4, vformat("%.2f m -> %.2f m", standing, body->get_capsule_height()));
	body->queue_free();

	body = spawn();
	co_await lab_physics_frames(this, 8);
	body->request_jump();
	co_await lab_physics_frames(this, 12);
	state = body->machine.name();
	co_await lab_physics_frames(this, 200);
	report("jump enters Air and lands back on the ground", state == "Air" && body->is_on_floor(), vformat("air state %s, landed %s", state, yes(body->is_on_floor())));
	const double angle = Math::rad_to_deg(body->get_floor_max_angle()), snap = body->get_floor_snap_length();
	report("walkable floor angle is the recovered 44.765 deg", Math::abs(angle - 44.765083) < 0.01, vformat("%.4f deg", angle));
	report("floor snap length is 0.40 m", Math::is_equal_approx(snap, 0.40), vformat("%.2f m", snap));
	body->queue_free();
}

LabTask DGLocomotionCheck::check_ground() {
	for (const double lean : { 20.0, 40.0 }) {
		clear();
		ramp(lean, 24.0);
		DGLocomotionBody *body = spawn(Vector3(0.0, 0.05, 2.0));
		co_await lab_physics_frames(this, 8);
		double steepest = 0.0;
		for (int i = 0; i < 150; i++) {
			co_await walk(body, 1);
			steepest = MAX(steepest, body->get_slope());
		}
		const double up = body->get_global_position().y;
		report(vformat("body climbs a %.0f deg ramp", lean), up > 1.0 && body->is_on_floor(), vformat("y %.2f m, on floor %s", up, yes(body->is_on_floor())));
		report(vformat("slope reported along the movement direction (%.0f deg)", lean), Math::abs(steepest - lean) < 3.0, vformat("%.1f deg measured", steepest));
		body->queue_free();
	}
	clear();
	ramp(50.0, 16.0);
	DGLocomotionBody *body = spawn(Vector3(0.0, 0.05, 2.0));
	co_await lab_physics_frames(this, 8);
	co_await walk(body, 150);
	double up = body->get_global_position().y;
	report("a 50 deg ramp is not walkable", up < 0.35, vformat("y %.2f m (walkable limit is 44.77 deg)", up));
	body->queue_free();

	for (const double height : { 0.35, 0.60 }) { // under MaxStepHeight and over it
		clear();
		block(Vector3(6.0, height, 12.0), Vector3(0.0, height * 0.5, -8.0));
		body = spawn();
		co_await lab_physics_frames(this, 8);
		co_await walk(body, 150);
		up = body->get_global_position().y;
		if (height < 0.5) {
			report("0.35 m step is climbed (MaxStepHeight assist)", up > 0.30 && body->is_on_floor(), vformat("y %.2f m, on floor %s", up, yes(body->is_on_floor())));
		} else {
			report("a 0.60 m step is not climbed", up < 0.20, vformat("y %.2f m (MaxStepHeight is 0.45 m)", up));
		}
		body->queue_free();
	}

	clear();
	block(Vector3(6.0, 0.35, 6.0), Vector3(0.0, 0.175, 3.0));
	body = spawn(Vector3(0.0, 0.36, 3.0));
	co_await lab_physics_frames(this, 20);
	int in_air = 0; // (a real fall of 0.35 m takes about 16 frames)
	for (int i = 0; i < 120; i++) {
		co_await walk(body, 1);
		in_air += body->is_grounded() ? 0 : 1;
	}
	up = body->get_global_position().y;
	report("a 0.35 m drop is snapped, not a fall", in_air <= 4 && up < 0.06 && body->is_grounded(), vformat("%d ungrounded frames, y %.2f m", in_air, up));
	body->queue_free();
}

LabTask DGLocomotionCheck::check_ybot() {
	clear();
	DGLocomotionBody *body = spawn();
	co_await lab_physics_frames(this, 8);
	DGLocomotionVisual *visual = dress(body, true);
	co_await lab_physics_frames(this, 4);
	const bool built = visual->skeleton != nullptr && visual->tree != nullptr && visual->player != nullptr;
	report("visual layer builds a skeleton and animation tree", built, vformat("skeleton %s, tree %s", yes(visual->skeleton != nullptr), yes(visual->tree != nullptr)));
	if (!built) {
		co_return;
	}
	co_await walk(body, 4, Vector3(), visual);
	const String start = visual->playing();
	co_await walk(body, 40, Vector3(0, 0, -1), visual);
	const double moving = visual->blend_position().length();
	co_await walk(body, 60, Vector3(), visual);
	const double stopped = visual->blend_position().length();
	report("animation follows the body state", start == "Locomotion" && visual->playing() == "Locomotion", vformat("%s -> %s", start, visual->playing()));
	report("blend position tracks planar speed", moving > 1.5 && stopped < 0.4, vformat("%.2f m/s moving, %.2f m/s stopped", moving, stopped));
}

// --- the probes ---

LabTask DGLocomotionCheck::probe_visual() {
	clear();
	DGLocomotionBody *body = spawn(Vector3());
	DGLocomotionVisual *visual = dress(body, false);
	co_await walk(body, 10, Vector3(), visual);
	UtilityFunctions::print("clips: ", String(", ").join(visual->player->get_animation_list()));
	UtilityFunctions::print("state after idle: ", visual->playing());
	co_await walk(body, 90, Vector3(0, 0, -1), visual);
	UtilityFunctions::print("state moving: ", visual->playing(), " blend ", visual->blend_position(), " speed ", body->get_velocity().length());
	UtilityFunctions::print("player speed_scale: ", visual->player->get_speed_scale());
	co_await walk(body, 30, Vector3(), visual);
	UtilityFunctions::print("state before jump: ", visual->playing(), " on_floor ", body->is_on_floor());
	body->request_jump();
	PackedStringArray states;
	int in_air = 0;
	for (int i = 0; i < 240; i++) {
		co_await walk(body, 1, Vector3(), visual);
		if (states.is_empty() || states[states.size() - 1] != visual->playing()) {
			states.push_back(visual->playing());
		}
		in_air += body->is_on_floor() ? 0 : 1;
	}
	UtilityFunctions::print("air sequence: ", String(", ").join(states));
	UtilityFunctions::print("airborne frames: ", in_air);
	UtilityFunctions::print("state after landing: ", visual->playing(), " on_floor ", body->is_on_floor());
	check(states.has("Jump") && states.has("LandSoft") && visual->playing() == "Locomotion", "a jump goes through Jump and LandSoft back to Locomotion");
}

LabTask DGLocomotionCheck::probe_states(DGLocomotionBody *p_body, DGLocomotionVisual *p_visual, int p_frames, String p_title) {
	PackedStringArray seen;
	String last;
	for (int i = 0; i < p_frames; i++) {
		co_await walk(p_body, 1, Vector3(0, 0, -1), p_visual);
		if (p_visual->playing() != last || i == 0) {
			last = p_visual->playing();
			seen.push_back(vformat("%s (y %.2f, slope %.1f)", last, p_body->get_global_position().y, p_body->get_slope()));
		}
	}
	UtilityFunctions::print(p_title, ": ", String(", ").join(seen));
	UtilityFunctions::print(p_title, vformat(" end: y %.2f m, slope %.1f deg, grounded %s", p_body->get_global_position().y, p_body->get_slope(), yes(p_body->is_grounded())));
}

LabTask DGLocomotionCheck::probe_slope() {
	clear();
	ramp(20.0, 24.0);
	DGLocomotionBody *body = spawn(Vector3(0.0, 0.05, 2.0));
	DGLocomotionVisual *visual = dress(body, false);
	UtilityFunctions::print("states: ", String(", ").join(visual->state_names()));
	co_await lab_physics_frames(this, 10);
	co_await probe_states(body, visual, 150, "ramp");
	check(visual->playing() == "SlopeUp", "a 20 deg ramp plays SlopeUp");
	body->queue_free();
	for (const double height : { 0.35, 0.60 }) {
		clear();
		block(Vector3(6.0, height, 6.0), Vector3(0.0, height * 0.5, 3.0));
		body = spawn(Vector3(0.0, height + 0.01, 3.0));
		visual = dress(body, false);
		co_await lab_physics_frames(this, 20);
		co_await probe_states(body, visual, 120, vformat("stair %.2f m", height));
		body->queue_free();
	}
}

LabTask DGLocomotionCheck::probe_snap() {
	clear();
	block(Vector3(6.0, 0.35, 6.0), Vector3(0.0, 0.175, 3.0));
	DGLocomotionBody *body = spawn(Vector3(0.0, 0.36, 3.0));
	co_await lab_physics_frames(this, 20);
	UtilityFunctions::print(vformat("settled: y %.3f floor %s snap %.2f", body->get_global_position().y, yes(body->is_on_floor()), body->get_floor_snap_length()));
	int printed = 0;
	for (int i = 0; i < 120; i++) {
		co_await walk(body, 1);
		const Vector3 at = body->get_global_position();
		if (at.z < 0.2 && printed++ < 14) {
			UtilityFunctions::print(vformat("frame %d  z %6.3f  y %6.3f  vy %6.3f  floor %s grounded %s", i, at.z, at.y, body->get_velocity().y, yes(body->is_on_floor()), yes(body->is_grounded())));
		}
	}
	UtilityFunctions::print(vformat("final: y %.3f floor %s", body->get_global_position().y, yes(body->is_on_floor())));
	check(body->is_on_floor(), "it ends on the floor");
}

LabTask DGLocomotionCheck::probe_lab() {
	DGLocomotionLab *lab = lab_scene<DGLocomotionLab>("res://tests/manual/dg_game_sample_locomotion/dg_game_sample_locomotion_lab.tscn");
	add_child(lab);
	for (int i = 0; i < 120; i++) {
		co_await lab_physics_frame(this);
		if (i % 20 == 0) {
			UtilityFunctions::print(vformat("frame %d  pos %s  speed %.2f  state %s", i, lab->body->get_global_position(), lab->body->get_planar_speed(), lab->body->machine.name()));
		}
	}
	UtilityFunctions::print(lab->hud->get_text());
	const Vector3 forward = -lab->body->get_global_basis().get_column(2), to_camera = (lab->camera->get_global_position() - lab->body->get_global_position()).normalized();
	UtilityFunctions::print("dot(to_cam, forward) = ", to_camera.dot(forward));
	check(to_camera.dot(forward) < 0.0, "the camera is behind the body");
}

// A turn clip whose hips end as they began turns in place, and can go on top of the capsule's own turn.
void DGLocomotionCheck::probe_turns() {
	for (const char *turn : { "L90", "R90", "L180", "R180" }) {
		const Ref<Animation> clip = lab_load<Animation>(vformat("res://assets/models/als_retarget_test/ALS_N_TurnIP_%s_on_ybot.res", turn));
		check(clip.is_valid(), vformat("clip %s", turn));
		if (clip.is_null()) {
			continue;
		}
		UtilityFunctions::print(vformat("== TurnIP_%s  length=%.3fs tracks=%d", turn, clip->get_length(), clip->get_track_count()));
		for (int track = 0; track < clip->get_track_count(); track++) {
			const int keys = clip->track_get_key_count(track);
			if (String(clip->track_get_path(track)).contains("Hips") && keys >= 2) {
				UtilityFunctions::print(vformat("   type=%d keys=%d  t0 = %s  tend = %s", clip->track_get_type(track), keys, clip->track_get_key_value(track, 0), clip->track_get_key_value(track, keys - 1)));
			}
		}
	}
}

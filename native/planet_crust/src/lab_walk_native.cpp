#include "lab_walk_native.h"

#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>

using namespace godot;

namespace {
constexpr double MAX_STAIR_CYCLES = 8.0;
constexpr double RIG_LIFT_RATE = 1.2; // m/s (a tread is 0.18 m at once: without it the body of a rig that only plays its clip hops)
const char *const REFERENCES = "references/";

Ref<StandardMaterial3D> flat_paint(const Color &p_color) {
	const Ref<StandardMaterial3D> material = lab_paint(p_color);
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	return material;
}

Label *add_label(Node *p_list, const String &p_text = String(), double p_height = 0.0) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_custom_minimum_size(Vector2(0.0, p_height));
	p_list->add_child(label);
	return label;
}

Button *add_button(Node *p_list, const String &p_text, const Callable &p_action) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->connect("pressed", p_action);
	p_list->add_child(button);
	return button;
}

CheckBox *add_box(Node *p_list, const String &p_text, bool p_on, const Callable &p_action) {
	CheckBox *box = memnew(CheckBox);
	box->set_text(p_text);
	box->set_pressed(p_on);
	box->connect("toggled", p_action);
	p_list->add_child(box);
	return box;
}
} // namespace

void WalkLab::_ready() {
	build_stage();
	build_character();
	build_reference();
	build_joints();
	build_ui();
	metrics.start(mode);
	if (!begin_check()) {
		moving_box->set_pressed_no_signal(true);
		set_moving(true);
	}
}

void WalkLab::_physics_process(double p_delta) {
	if (playing && moving) {
		advance_moving(p_delta);
	} else if (playing) {
		set_frame(frame + p_delta * 60.0 * speed);
	}
}

void WalkLab::_process(double p_delta) {
	update_joints();
	metrics.observe((int)frame, moving, character->get_global_position().z, walk, skeleton, mode != WALK_ORIGINAL ? reference_skeleton : nullptr);
	update_metric_text();
	if (raw.update(this, mode, character->get_global_position(), walk, p_delta)) {
		marks->reset();
		raw_box->set_disabled(!raw.has_clip());
		raw_box->set_text(raw.has_clip() ? "Show raw source (un-retargeted)" : "Show raw source (no raw clip for this mode)");
	}
}

void WalkLab::_exit_tree() {
	trace.flush();
	metrics.close();
}

void WalkLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> key = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MOUSE_BUTTON_LEFT) {
			dragging = button->is_pressed();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP || button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = CLAMP(distance + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -0.3 : 0.3), 1.0, 8.0);
			update_camera();
		}
	} else if (motion.is_valid() && dragging) {
		yaw -= motion->get_relative().x * 0.007;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.007, -0.7, 1.2);
		update_camera();
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		if (key->get_keycode() == KEY_SPACE) {
			on_play();
		} else if (key->get_keycode() == KEY_LEFT || key->get_keycode() == KEY_RIGHT) {
			step_frame(key->get_keycode() == KEY_LEFT ? -1 : 1);
		}
	}
}

// --- the stage and the bodies ---

void WalkLab::build_stage() {
	floor = memnew(Node3D);
	floor->set_name("RecycledFlatFloor");
	add_child(floor);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(80.0, 80.0));
	lab_mesh(floor, plane, Vector3(), lab_paint(Color(0.18, 0.20, 0.23)));
	Ref<ImmediateMesh> grid;
	grid.instantiate();
	grid->surface_begin(Mesh::PRIMITIVE_LINES, flat_paint(Color(0.38, 0.41, 0.45)));
	for (int line = -40; line <= 40; line++) {
		grid->surface_add_vertex(Vector3(line, 0.003, -40.0));
		grid->surface_add_vertex(Vector3(line, 0.003, 40.0));
		grid->surface_add_vertex(Vector3(-40.0, 0.003, line));
		grid->surface_add_vertex(Vector3(40.0, 0.003, line));
	}
	grid->surface_end();
	lab_mesh(floor, grid);
	stairs = memnew(Node3D);
	stairs->set_name("StairStage");
	stairs->set_visible(false);
	add_child(stairs);
	lab_sun(this, Vector3(-50.0, -30.0, 0.0), 0.9);
	camera = memnew(Camera3D);
	camera->set_current(true);
	camera->set_fov(50.0);
	add_child(camera);
}

void WalkLab::build_character() {
	character = lab_scene<Node3D>(WALK_IDLE_MODEL);
	character->set_name("MotusMan");
	character->set_rotation(Vector3(0.0, Math_PI, 0.0)); // (as in player.tscn)
	add_child(character);
	skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(character->find_child("AnimationPlayer", true, false));
	player->play("W1_Stand_Relaxed_Idle_IPC"); // one still pose: a frame is always the same however it is reached
	player->advance(0.0);
	player->pause();
	walk = memnew(WalkLabModifier);
	walk->set_name("ProceduralWalk");
	walk->bank = &bank;
	walk->on_pose = [this]() { trace.capture(character, walk); };
	for (int side = 0; side < 2; side++) {
		walk->neutral[side] = skeleton->get_bone_global_pose(skeleton->find_bone(WALK_JOINT_NAMES[side * 4 + WALK_ANKLE])).origin;
	}
	skeleton->add_child(walk);
	marks = memnew(WalkStepMarks);
	marks->set_name("FootstepPlanDebug");
	marks->walk = walk;
	character->add_child(marks);
	skeleton->set_modifier_callback_mode_process(Skeleton3D::MODIFIER_CALLBACK_MODE_PROCESS_PHYSICS);
	skeleton->advance(0.0); // (or the first picture has the bind pose)
}

void WalkLab::build_reference() {
	ERR_FAIL_COND_MSG(!bank.build(this, skeleton), "Procedural walk lab: could not build reference pose bank");
	reference = lab_scene<Node3D>(WALK_IDLE_MODEL);
	reference->set_rotation(Vector3(0.0, Math_PI, 0.0));
	reference->set_position(Vector3(LANE, 0.0, 0.0));
	add_child(reference);
	reference_skeleton = Object::cast_to<Skeleton3D>(reference->find_child("Skeleton3D", true, false));
	reference_player = Object::cast_to<AnimationPlayer>(reference->find_child("AnimationPlayer", true, false));
	reference_player->stop();
	reference_player->set_root_node(reference_player->get_path_to(reference_skeleton->get_parent()));
	Ref<AnimationLibrary> library;
	library.instantiate();
	for (int one = WALK_UAL; one < WALK_MODES; one++) {
		library->add_animation(walk_mode_name(one), bank.clip(one));
	}
	reference_player->add_animation_library("references", library);
	reference->set_visible(false);
}

void WalkLab::build_joints() {
	side_paint[0] = flat_paint(Color(0.9, 0.25, 1.0));
	side_paint[1] = flat_paint(Color(0.25, 0.65, 1.0));
	joint_lines.instantiate();
	lab_mesh(this, joint_lines);
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(0.026);
	sphere->set_height(0.052);
	for (int i = 0; i < WALK_JOINTS; i++) {
		joint_marks[i] = lab_mesh(this, sphere, Vector3(), side_paint[i / 4]);
	}
}

// --- the walk ---

double WalkLab::travel_per_cycle() const {
	return !walk->on_stair && mode != WALK_ORIGINAL ? bank.travel(mode) : walk->travel();
}

void WalkLab::set_frame(double p_frame) {
	frame = Math::fposmod(p_frame, (double)FRAMES);
	walk->phase = Math::fposmod(frame * Math_TAU / 60.0, Math_TAU);
	pose_reference();
	frame_slider->set_value_no_signal(Math::round(frame));
	update_info();
	if (!playing) {
		skeleton->advance(0.0);
	}
}

void WalkLab::pose_reference() {
	if (mode == WALK_ORIGINAL) {
		return;
	}
	const String clip = String(REFERENCES) + walk_mode_name(mode);
	if (String(reference_player->get_current_animation()) != clip) {
		reference_player->stop();
		reference_skeleton->reset_bone_poses();
		reference_player->play(clip);
		reference_player->pause();
	}
	reference_player->seek(bank.clip(mode)->get_length() * Math::fposmod(walk->phase / Math_TAU, 1.0), true);
	reference_player->advance(0.0);
	reference_skeleton->advance(0.0);
}

void WalkLab::select_mode(int p_mode) {
	walk->course = nullptr;
	course.reset();
	mode = walk->mode = p_mode;
	moving_box->set_text(walk_is_flat(mode) ? "Move forward + plan/contact lock" : "Move forward + lock planted feet");
	walk->on_stair = mode == WALK_STAIR_UP;
	stairs->set_visible(walk->on_stair);
	walk_clear(stairs);
	for (int step = 0; walk->on_stair && step < WalkLabModifier::STAIR_STEPS; step++) {
		for (int lane = 0; lane < 3; lane++) {
			walk_step_box(stairs, lane * LANE, WalkLabModifier::STAIR_START - (step + 0.5) * WalkLabModifier::STAIR_DEPTH, WalkLabModifier::STAIR_DEPTH, step * WalkLabModifier::STAIR_HEIGHT, Color(0.35, 0.38, 0.42));
		}
	}
	metrics.start(mode);
	walk->bob = mode == WALK_ORIGINAL ? 0.025 : 0.0; // (a clip has its own)
	if (mode == WALK_ORIGINAL) {
		reference_player->stop();
	}
	set_speed(mode == WALK_ORIGINAL ? 1.0 : 1.0 / bank.clip(mode)->get_length());
	pose_reference();
	if (walk->on_stair) {
		moving_box->set_pressed_no_signal(true);
	}
	if (walk->on_stair || moving) {
		set_moving(true);
	}
	on_show_reference(show_reference);
	update_info();
}

void WalkLab::set_speed(double p_speed) {
	speed_slider->set_value_no_signal(p_speed);
	speed = speed_slider->get_value(); // (as the slider rounds it)
	for (Parameter &parameter : parameters) {
		parameter.initial = parameter.slider == speed_slider ? speed : parameter.initial;
	}
}

void WalkLab::advance_moving(double p_delta) {
	const bool plain_stair = walk->on_stair && !course;
	const double before = travelled;
	travelled = plain_stair ? MIN(MAX_STAIR_CYCLES, travelled + p_delta * speed) : travelled + p_delta * speed;
	Vector3 at = character->get_global_position();
	at.z -= (travelled - before) * travel_per_cycle();
	double height = walk->root_height(at.z);
	if (walk->on_stair || (course && course->is_climbing(at.z))) {
		for (int side = 0; side < 2; side++) { // (no higher than the foot behind can reach)
			height = walk->has_plant(side) ? MIN(height, walk->plant(side).y - walk->neutral[side].y + 0.02) : height;
		}
	}
	at.y = course ? height : Math::move_toward((double)at.y, height, p_delta * 1.5);
	character->set_global_position(at);
	follow_floor();
	reference_lift = Math::move_toward(reference_lift, WalkRawActor::foot_lift(reference_skeleton, walk), RIG_LIFT_RATE * p_delta);
	place_reference();
	set_frame(travelled * 60.0);
	update_camera();
	if (course && course->is_finished(at.z)) {
		playing = false;
		update_info();
	} else if (plain_stair && (travelled >= MAX_STAIR_CYCLES || at.z <= WalkLabModifier::stair_top())) {
		set_moving(true); // (the stair has no landing: again from the start)
	}
}

void WalkLab::place_reference() {
	reference->set_global_position(character->get_global_position() + Vector3(LANE, reference_lift, 0.0));
}

void WalkLab::follow_floor() {
	Vector3 at = floor->get_position();
	at.z = Math::round((double)character->get_global_position().z);
	floor->set_position(at);
}

void WalkLab::set_moving(bool p_moving) {
	moving = p_moving;
	travelled = 0.0;
	const double z = course ? course->start_z + WalkCourse::APPROACH : walk->on_stair ? 1.4 : 0.0;
	character->set_global_position(Vector3(0.0, walk->root_height(z), z));
	follow_floor();
	reference_lift = 0.0;
	place_reference();
	walk->moving = moving;
	walk->reset_moving_state();
	playing = true;
	set_frame(0.0);
	frame_slider->set_editable(!moving);
	back_button->set_disabled(moving);
	update_camera();
}

void WalkLab::spawn_course() {
	if (!moving) {
		set_moving(true);
	}
	walk->course = nullptr;
	course = std::make_unique<WalkCourse>(character->get_global_position().z);
	walk->course = course.get();
	trace.begin();
	course->build(stairs);
	stairs->set_visible(true);
	playing = true;
	update_info();
}

void WalkLab::step_frame(int p_direction) {
	playing = false;
	if (!moving) {
		set_frame(Math::round(frame) + p_direction);
	} else if (p_direction > 0) {
		advance_moving(1.0 / 60.0);
	}
}

// --- what is seen ---

void WalkLab::update_camera() {
	Vector3 target = character->get_global_position() + Vector3(0.0, 1.0, 0.0);
	target.x += (reference->is_visible() ? 0.7 : 0.0) + (raw.is_visible() ? 0.7 : 0.0);
	camera->set_position(target + Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance);
	camera->look_at(target);
}

void WalkLab::update_info() {
	const String where = moving ? String(vformat("moving %.1fm", Math::abs((double)character->get_global_position().z))) : String("in place");
	info->set_text(vformat("Procedural walk | %s | %s | frame %03d/%03d | %s", mode == WALK_ORIGINAL ? "original" : walk_mode_name(mode), where, (int)frame + 1, FRAMES, playing ? "Playing" : "Paused") +
			raw.summary(reference_skeleton, skeleton, walk));
	raw.label(reference_skeleton, skeleton);
}

void WalkLab::update_joints() {
	const bool known = !walk->poses.empty();
	joint_lines->clear_surfaces();
	String text = known ? "" : "Joint data waiting for first frame";
	for (int side = 0; known && side < 2; side++) {
		const Vector3 *leg = walk->joints + side * 4;
		if (show_joints) {
			joint_lines->surface_begin(Mesh::PRIMITIVE_LINES, side_paint[side]);
			for (int i = 0; i < 3; i++) {
				joint_lines->surface_add_vertex(leg[i]);
				joint_lines->surface_add_vertex(leg[i + 1]);
			}
			joint_lines->surface_end();
		}
		const Vector3 knee = leg[WALK_KNEE], ankle = leg[WALK_ANKLE];
		text += vformat("%s knee %.1f deg (%.2f, %.2f, %.2f)  ankle (%.2f, %.2f, %.2f)", WALK_SIDES[side], walk->seen[side].knee_flex, knee.x, knee.y, knee.z, ankle.x, ankle.y, ankle.z) + String(side == 0 ? "\n" : "");
	}
	for (int i = 0; i < WALK_JOINTS; i++) {
		joint_marks[i]->set_visible(show_joints && known);
		joint_marks[i]->set_global_position(walk->joints[i]);
	}
	joint_label->set_text(text);
}

void WalkLab::update_metric_text() {
	if (metrics.any) {
		metric_label->set_text(vformat(String::utf8("Frame joint step: %.1f° %s  |  source %.1f°\nPose difference: %.1f° %s  |  JSONL: first 240 frames/mode"), metrics.step.degrees, metrics.step.joint, metrics.source_step,
				metrics.pose.degrees, metrics.pose.joint));
	}
}

// --- the panel ---

void WalkLab::build_ui() {
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	panel = memnew(PanelContainer);
	panel->set_position(Vector2(16.0, 16.0));
	panel->set_custom_minimum_size(Vector2(720.0, 0.0));
	layer->add_child(panel);
	VBoxContainer *list = memnew(VBoxContainer);
	panel->add_child(list);
	info = add_label(list);
	add_label(list, "Gait source");
	OptionButton *modes = memnew(OptionButton);
	for (int one = 0; one < WALK_MODES; one++) {
		modes->add_item(walk_mode_label(one));
	}
	modes->connect("item_selected", callable_mp(this, &WalkLab::select_mode));
	list->add_child(modes);
	add_box(list, "Show source animation beside procedural", false, callable_mp(this, &WalkLab::on_show_reference));
	raw_box = add_box(list, "Show raw source (un-retargeted)", false, callable_mp(this, &WalkLab::on_show_raw));
	add_box(list, "Show step plan (next 3 per foot)", true, callable_mp(this, &WalkLab::on_show_marks));
	HBoxContainer *timeline = memnew(HBoxContainer);
	list->add_child(timeline);
	back_button = add_button(timeline, "<", callable_mp(this, &WalkLab::step_frame).bind(-1));
	add_button(timeline, "Play / Pause", callable_mp(this, &WalkLab::on_play));
	add_button(timeline, ">", callable_mp(this, &WalkLab::step_frame).bind(1));
	frame_slider = memnew(HSlider);
	frame_slider->set_max(FRAMES - 1);
	frame_slider->set_step(1.0);
	frame_slider->set_custom_minimum_size(Vector2(270.0, 20.0));
	frame_slider->connect("value_changed", callable_mp(this, &WalkLab::on_scrub));
	list->add_child(frame_slider);
	moving_box = add_box(list, "Move forward + lock planted feet", false, callable_mp(this, &WalkLab::set_moving));
	HBoxContainer *route = memnew(HBoxContainer);
	list->add_child(route);
	add_button(route, "Reset walk", callable_mp(this, &WalkLab::reset_walk));
	add_button(route, "Spawn up + down stairs (3 m ahead)", callable_mp(this, &WalkLab::spawn_course));
	speed_slider = add_parameter(list, "Steps / second", 0.2, 2.0, &speed);
	add_parameter(list, "Stride (m)", 0.0, 0.45, &walk->stride);
	add_parameter(list, "Foot lift (m)", 0.0, 0.30, &walk->lift);
	add_parameter(list, "Walk blend", 0.0, 1.0, &walk->amount);
	add_parameter(list, "Arm swing", 0.0, 0.6, &walk->arm_swing);
	add_parameter(list, "Contact IK (0=off)", 0.0, 1.0, &walk->contact_ik);
	add_button(list, "Reset parameters", callable_mp(this, &WalkLab::on_reset_parameters));
	add_box(list, "Show leg joints (purple left / blue right)", true, callable_mp(this, &WalkLab::on_show_joints));
	joint_label = add_label(list, String(), 52.0);
	metric_label = add_label(list, String(), 52.0);
	add_label(list, "Drag empty space: orbit   Wheel: zoom   Space: pause\nIn-place: scrub/step both ways   Moving: step forward/reset");
	update_camera();
	update_info();
}

HSlider *WalkLab::add_parameter(VBoxContainer *p_list, const String &p_title, double p_low, double p_high, double *p_value) {
	add_label(p_list, p_title);
	HSlider *slider = memnew(HSlider);
	slider->set_min(p_low);
	slider->set_max(p_high);
	slider->set_step(0.01);
	slider->set_value(*p_value);
	slider->connect("value_changed", callable_mp(this, &WalkLab::on_parameter).bind((int)parameters.size()));
	p_list->add_child(slider);
	parameters.push_back({ slider, *p_value, p_value });
	return slider;
}

void WalkLab::on_reset_parameters() {
	for (Parameter &parameter : parameters) {
		parameter.slider->set_value_no_signal(parameter.initial);
		*parameter.value = parameter.slider->get_value();
	}
	if (!playing) {
		skeleton->advance(0.0);
	}
}

void WalkLab::on_play() {
	playing = !playing;
	update_info();
}

void WalkLab::on_scrub(double p_value) {
	playing = false;
	set_frame(p_value);
}

void WalkLab::on_show_reference(bool p_on) {
	show_reference = p_on;
	reference->set_visible(show_reference && mode != WALK_ORIGINAL);
	update_camera();
}

void WalkLab::on_show_raw(bool p_on) {
	raw.shown = p_on;
	raw.show();
}

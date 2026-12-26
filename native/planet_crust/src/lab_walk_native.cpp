#include "lab_walk_native.h"

#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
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
constexpr double FEET_APART = 0.85; // of the distance between the hip joints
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
	body.choose(this);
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
		const double next = frame + p_delta * 60.0 * speed_now(walk->walked);
		laps += Math::floor(next / FRAMES);
		set_frame(next);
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
		} else if (key->get_keycode() == KEY_S) {
			on_stop_go();
		} else if (key->get_keycode() == KEY_A || key->get_keycode() == KEY_D) {
			on_turn(key->get_keycode() == KEY_A ? 1 : -1);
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
	character = body.make(true);
	character->set_name("Human");
	character->set_rotation(Vector3(0.0, Math_PI, 0.0)); // (as in player.tscn)
	add_child(character);
	skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(character->find_child("AnimationPlayer", true, false));
	player->play(WALK_IDLE); // one still pose: a frame is always the same however it is reached
	player->advance(0.0);
	player->pause();
	walk = memnew(WalkLabModifier);
	walk->set_name("ProceduralWalk");
	walk->bank = &bank;
	walk->on_pose = [this]() { trace.capture(character, walk); };
	for (int side = 0; side < 2; side++) {
		walk->neutral[side] = skeleton->get_bone_global_pose(walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_ANKLE])).origin;
	}
	stand_level();
	skeleton->add_child(walk);
	skeleton->move_child(walk, 0); // (before the human's own correctives, which follow the pose)
	marks = memnew(WalkStepMarks);
	marks->set_name("FootstepPlanDebug");
	marks->walk = walk;
	character->add_child(marks);
	skeleton->set_modifier_callback_mode_process(Skeleton3D::MODIFIER_CALLBACK_MODE_PROCESS_PHYSICS);
	skeleton->advance(0.0); // (or the first picture has the bind pose)
}

// The human stands with his feet flat and side by side under his hips, each with its own shoe on the floor: his idle has one foot ahead, which the walk would keep in every step.
void WalkLab::stand_level() {
	const std::vector<Transform3D> level = walk_level_poses(skeleton);
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	const std::array<double, 2> low = shoes.sample(skeleton, level);
	double ahead = 0.0;
	for (int side = 0; side < 2; side++) {
		ahead += skeleton->get_bone_global_pose(walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_HIP])).origin.z * 0.5;
	}
	for (int side = 0; side < 2; side++) {
		const int ankle = walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_ANKLE]);
		const double hip_x = skeleton->get_bone_global_rest(walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_HIP])).origin.x;
		walk->neutral[side] = Vector3(hip_x * FEET_APART, level[ankle].origin.y - low[side], ahead);
		walk->level_foot[side] = level[ankle].basis;
	}
	walk->knees_ahead = true;
}

void WalkLab::build_reference() {
	ERR_FAIL_COND_MSG(!bank.build(this, body, skeleton), "Procedural walk lab: could not build reference pose bank");
	reference = body.make(false);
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
	return walk_is_flat(mode) ? bank.travel(mode) : walk->travel(); // (as its feet are planned)
}

void WalkLab::set_frame(double p_frame) {
	frame = Math::fposmod(p_frame, (double)FRAMES);
	walk->phase = Math::fposmod(frame * Math_TAU / 60.0, Math_TAU);
	walk->walked = moving ? travelled : laps * (FRAMES / 60.0) + frame / 60.0;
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
	walk->bob = mode == WALK_ORIGINAL ? 0.025 : 0.0; // (a clip has its own; so has the style)
	style_panel->set_visible(mode == WALK_ORIGINAL);
	if (mode == WALK_ORIGINAL) {
		reference_player->stop();
	}
	const double of_clip = mode == WALK_ORIGINAL ? 1.0 : 1.0 / bank.clip(mode)->get_length();
	set_speed(mode == WALK_ORIGINAL ? USUAL_PACE : of_clip, mode == WALK_ORIGINAL ? PLAIN_PACE : of_clip);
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

void WalkLab::set_speed(double p_natural, double p_plain) {
	speed_slider->set_value_no_signal(mode == WALK_ORIGINAL && !walk->style.on ? p_plain : p_natural);
	speed = speed_slider->get_value(); // (as the slider rounds it)
	for (Parameter &parameter : parameters) {
		if (parameter.slider == speed_slider) {
			parameter.initial = p_natural;
			parameter.plain = p_plain;
			name_parameter(parameter);
		}
	}
	show_walking_speed();
}

// A person's step is as many times longer as it is quicker: so many m for each step a minute.
void WalkLab::walk_at(double p_speed) {
	constexpr double WALK_RATIO = 0.0065;
	const double pace = Math::sqrt(p_speed * 60.0 / WALK_RATIO) / 120.0, usual = 2.0 * WalkStyle::USUAL_STRIDE / (1.0 - WalkLabModifier::SWING) * USUAL_PACE, share = p_speed / usual;
	speed_slider->set_value(pace);
	slider_of(&walk->stride)->set_value(p_speed * (1.0 - WalkLabModifier::SWING) * 0.5 / pace);
	for (const Parameter &parameter : parameters) {
		if (parameter.value == &walk->arm_swing || parameter.value == &walk->style.pelvis_turn || parameter.value == &walk->style.bob) {
			parameter.slider->set_value(parameter.initial * share);
		}
	}
}

void WalkLab::show_walking_speed() {
	walking_slider->set_value_no_signal(2.0 * walk->stride / (1.0 - WalkLabModifier::SWING) * speed);
	for (const Parameter &parameter : parameters) {
		if (parameter.slider == walking_slider) {
			name_parameter(parameter);
		}
	}
}

void WalkLab::advance_moving(double p_delta) {
	const bool plain_stair = walk->on_stair && !course;
	const double before = travelled;
	const double step = p_delta * speed_now(travelled);
	travelled = plain_stair ? MIN(MAX_STAIR_CYCLES, travelled + step) : travelled + (can_stop() || !walk->pace.steady() ? walk->advance(travelled, step, p_delta) : step);
	Vector3 at = character->get_global_position();
	if (mode == WALK_ORIGINAL && walk->pace.was_turned()) {
		at += character->get_global_basis().xform(walk->pace.path(before, travelled)) * travel_per_cycle();
		character->set_rotation(Vector3(0.0, Math_PI + walk->pace.heading(travelled), 0.0));
	} else {
		at.z -= (mode == WALK_ORIGINAL ? walk->pace.way(before, travelled) : travelled - before) * travel_per_cycle();
	}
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
	at.x = Math::round((double)character->get_global_position().x);
	at.z = Math::round((double)character->get_global_position().z);
	floor->set_position(at);
}

void WalkLab::set_moving(bool p_moving) {
	moving = p_moving;
	travelled = laps = 0.0;
	const double z = course ? course->start_z + WalkCourse::APPROACH : walk->on_stair ? 1.4 : 0.0;
	character->set_global_position(Vector3(0.0, walk->root_height(z), z));
	character->set_rotation(Vector3(0.0, Math_PI, 0.0));
	follow_floor();
	reference_lift = 0.0;
	place_reference();
	walk->moving = moving;
	walk->reset_moving_state();
	show_stop_go();
	playing = true;
	set_frame(0.0);
	frame_slider->set_editable(!moving);
	back_button->set_disabled(moving);
	update_camera();
}

void WalkLab::spawn_course() {
	if (!moving || walk->pace.was_turned()) { // (the stairs are along the way he begins)
		set_moving(true);
	}
	walk->pace.wanted = true; // (he does not stop on a stair)
	walk->course = nullptr;
	course = std::make_unique<WalkCourse>(character->get_global_position().z);
	walk->course = course.get();
	walk->replan();
	trace.begin();
	course->build(stairs);
	stairs->set_visible(true);
	show_stop_go();
	playing = true;
	update_info();
}

void WalkLab::step_frame(int p_direction) {
	playing = false;
	if (!moving) {
		const double next = Math::round(frame) + p_direction;
		laps += Math::floor(next / FRAMES);
		set_frame(next);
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
	const String where = moving ? String(vformat("moving %.1fm", Vector2(character->get_global_position().x, character->get_global_position().z).length())) : String("in place");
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
	go_button = add_button(route, "Stop", callable_mp(this, &WalkLab::on_stop_go));
	turn_buttons[0] = add_button(route, "Turn left", callable_mp(this, &WalkLab::on_turn).bind(1));
	turn_buttons[1] = add_button(route, "Turn right", callable_mp(this, &WalkLab::on_turn).bind(-1));
	add_button(route, "Reset walk", callable_mp(this, &WalkLab::reset_walk));
	add_button(route, "Spawn up + down stairs (3 m ahead)", callable_mp(this, &WalkLab::spawn_course));
	speed_slider = add_parameter(list, "Pace (cycles / second)", 0.2, 2.0, &speed);
	add_parameter(list, "Stride (m)", 0.0, 0.45, &walk->stride, 0.005);
	add_parameter(list, "Foot lift (m)", 0.0, 0.30, &walk->lift);
	add_parameter(list, "Walk blend", 0.0, 1.0, &walk->amount);
	add_parameter(list, "Arm swing", 0.0, 0.6, &walk->arm_swing);
	add_parameter(list, "Contact IK (0=off)", 0.0, 1.0, &walk->contact_ik);
	add_button(list, "Reset parameters", callable_mp(this, &WalkLab::on_reset_parameters));
	add_box(list, "Show leg joints (purple left / blue right)", true, callable_mp(this, &WalkLab::on_show_joints));
	joint_label = add_label(list, String(), 52.0);
	metric_label = add_label(list, String(), 52.0);
	add_label(list, "Drag empty space: orbit   Wheel: zoom   Space: pause   S: stop / walk   A, D: turn\nIn-place: scrub/step both ways   Moving: step forward/reset");
	build_style_ui(layer);
	update_camera();
	update_info();
}

// What makes it look like a person: only of the walk that is made.
void WalkLab::build_style_ui(CanvasLayer *p_layer) {
	style_panel = memnew(PanelContainer);
	style_panel->set_anchors_and_offsets_preset(Control::PRESET_RIGHT_WIDE);
	style_panel->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
	style_panel->set_offset(SIDE_TOP, 16.0);
	style_panel->set_offset(SIDE_RIGHT, -16.0);
	style_panel->set_offset(SIDE_BOTTOM, -16.0);
	p_layer->add_child(style_panel);
	ScrollContainer *scroll = memnew(ScrollContainer); // (more of them than fit a small window)
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	style_panel->add_child(scroll);
	VBoxContainer *list = memnew(VBoxContainer);
	scroll->add_child(list);
	style_box = add_box(list, "Natural motion (off: the plain walk)", walk->style.on, callable_mp(this, &WalkLab::on_style));
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	list->add_child(grid);
	WalkStyle &style = walk->style;
	walking_speed = 2.0 * walk->stride / (1.0 - WalkLabModifier::SWING) * speed;
	walking_slider = add_parameter(grid, "Walking speed (m/s)", 0.4, 1.45, &walking_speed);
	walking_slider->set_tooltip_text("Sets the pace, the stride, the arm swing, the hip turn and the hip bob together; each can still be changed after it");
	add_parameter(grid, "Foot roll", 0.0, 1.5, &style.foot_roll);
	add_parameter(grid, "Toes out (deg)", -5.0, 20.0, &style.toe_out, 0.5);
	add_parameter(grid, "Feet behind the hips (m)", 0.0, 0.12, &style.foot_back, 0.005);
	add_parameter(grid, "Step width", 0.3, 1.3, &style.width);
	add_parameter(grid, "Hip turn (deg)", 0.0, 12.0, &style.pelvis_turn, 0.1);
	add_parameter(grid, "Hip tilt (deg)", 0.0, 8.0, &style.pelvis_tilt, 0.1);
	add_parameter(grid, "Hip sway (m)", 0.0, 0.06, &style.sway, 0.001);
	add_parameter(grid, "Hip bob (m)", 0.0, 0.07, &style.bob, 0.001);
	add_parameter(grid, "Hip surge (m)", 0.0, 0.03, &style.surge, 0.001);
	add_parameter(grid, "Knee give at landing (m)", 0.0, 0.03, &style.landing_give, 0.001);
	add_parameter(grid, "Torso turn (deg)", 0.0, 15.0, &style.chest_turn, 0.1);
	add_parameter(grid, "Lean ahead (deg)", -5.0, 12.0, &style.lean, 0.1);
	add_parameter(grid, "Steady head", 0.0, 1.0, &style.head_steady);
	add_parameter(grid, "Elbow bend (deg)", 0.0, 50.0, &style.elbow, 0.5);
	add_parameter(grid, "Arm lag (% of cycle)", 0.0, 12.0, &style.arm_lag, 0.1);
	add_parameter(grid, "Loose hands", 0.0, 1.0, &style.loose_hands);
	add_parameter(grid, "Vary arms", 0.0, 1.0, &style.arm_variety);
	add_parameter(grid, "Vary steps", 0.0, 1.0, &style.step_variety);
	add_parameter(grid, "Vary pace", 0.0, 1.0, &style.pace);
	add_parameter(grid, "Vary torso + head", 0.0, 1.0, &style.drift);
	add_parameter(grid, "Left / right uneven", 0.0, 1.0, &style.uneven);
	add_parameter(grid, "Look aside (deg)", 0.0, 45.0, &style.glance, 0.5);
	add_parameter(grid, "Steps between looks", 6.0, 60.0, &style.glance_steps, 1.0);
	add_parameter(grid, "Steps to set off", 1.0, 5.0, &style.start_steps, 1.0);
	add_parameter(grid, "Steps to stop", 2.0, 5.0, &style.stop_steps, 1.0);
	add_parameter(grid, "Weight shift first (s)", 0.1, 0.8, &style.brace);
	add_parameter(grid, "Lean to start / stop (deg)", 0.0, 12.0, &style.push_lean, 0.1);
	add_parameter(grid, "Breathing as he stands (deg)", 0.0, 3.0, &style.breath, 0.1);
	add_parameter(grid, "Turn (deg)", 15.0, 180.0, &turn_angle, 5.0);
	add_parameter(grid, "Turn in each step (deg)", 15.0, 60.0, &style.turn_step, 1.0);
	add_parameter(grid, "Slower in a turn", 0.0, 1.0, &style.turn_slow);
	add_parameter(grid, "Head leads the turn", 0.0, 1.0, &style.turn_look);
	add_parameter(grid, "Lean into a turn (deg)", 0.0, 10.0, &style.turn_lean, 0.1);
	add_button(list, "Another variation", callable_mp(this, &WalkLab::on_new_variation));
}

HSlider *WalkLab::add_parameter(Container *p_list, const String &p_title, double p_low, double p_high, double *p_value, double p_step) {
	Label *name = add_label(p_list);
	HSlider *slider = memnew(HSlider);
	slider->set_min(p_low);
	slider->set_max(p_high);
	slider->set_step(p_step);
	slider->set_scrollable(false); // (the wheel is for the list)
	slider->set_value(*p_value);
	slider->set_custom_minimum_size(Vector2(190.0, 0.0));
	slider->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	slider->connect("value_changed", callable_mp(this, &WalkLab::on_parameter).bind((int)parameters.size()));
	p_list->add_child(slider);
	const double plain = p_value == &walk->stride ? WalkLabModifier::PLAIN_STRIDE : p_value == &walk->arm_swing ? WalkLabModifier::PLAIN_ARM_SWING : p_value == &speed ? PLAIN_PACE : *p_value;
	parameters.push_back({ slider, *p_value, p_value, plain, name, p_title });
	name_parameter(parameters.back());
	return slider;
}

HSlider *WalkLab::slider_of(const double *p_value) const {
	for (const Parameter &parameter : parameters) {
		if (parameter.value == p_value) {
			return parameter.slider;
		}
	}
	return nullptr;
}

void WalkLab::name_parameter(const Parameter &p_parameter) {
	p_parameter.name->set_text(vformat("%s  %s", p_parameter.title, String::num(p_parameter.slider->get_value(), 3)));
}

void WalkLab::on_parameter(double p_value, int p_index) {
	*parameters[p_index].value = p_value;
	name_parameter(parameters[p_index]);
	if (parameters[p_index].slider == walking_slider) {
		walk_at(p_value);
	} else if (parameters[p_index].slider == speed_slider || parameters[p_index].value == &walk->stride) {
		show_walking_speed();
	}
	if (!playing) {
		skeleton->advance(0.0);
	}
}

void WalkLab::on_reset_parameters() {
	for (Parameter &parameter : parameters) {
		parameter.slider->set_value_no_signal(walk->style.on ? parameter.initial : parameter.plain);
		*parameter.value = parameter.slider->get_value();
		name_parameter(parameter);
	}
	show_walking_speed();
	if (!playing) {
		skeleton->advance(0.0);
	}
}

// With the stride and the arms that go with it: the plain walk keeps its own.
void WalkLab::on_style(bool p_on) {
	walk->style.on = p_on;
	for (Parameter &parameter : parameters) {
		if (parameter.plain != parameter.initial) {
			parameter.slider->set_value(p_on ? parameter.initial : parameter.plain);
		}
	}
	set_moving(moving);
}

void WalkLab::on_new_variation() {
	walk->style.seed++;
	walk->replan();
	if (!playing) {
		skeleton->advance(0.0);
	}
}

// He stops, or sets off again. (in place there is nowhere to stop)
void WalkLab::on_stop_go() {
	if (!can_stop()) {
		return;
	}
	walk->pace.wanted = !walk->pace.wanted;
	playing = true;
	show_stop_go();
	update_info();
}

// More of it before he is done adds up.
void WalkLab::on_turn(int p_way) {
	if (can_stop()) {
		walk->pace.turn(p_way * Math::deg_to_rad(turn_angle));
		playing = true;
		update_info();
	}
}

void WalkLab::show_stop_go() {
	go_button->set_text(walk->pace.wanted ? "Stop" : "Walk");
	go_button->set_disabled(!can_stop());
	turn_buttons[0]->set_disabled(!can_stop());
	turn_buttons[1]->set_disabled(!can_stop());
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

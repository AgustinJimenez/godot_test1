#include "lab_moves_native.h"

#include "lab_stage_native.h"
#include "lab_walk_bank_native.h"
#include "lab_walk_modifier_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_flow_container.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

using namespace godot;

namespace {
constexpr double FEET_APART = 0.85; // of the distance between the hip joints, as in the walk's lab
constexpr int TREADS = 7;
const Vector3 STAIRS(-7.0, 0.0, -3.0), WALL(8.0, 2.5, -5.0), STAGE(13.0, 1.0, -6.0), SLAB(18.0, 2.5, -5.0); // the foot of the stairs, the middle of the edge, of the low block, and of the edge with no wall under it
constexpr double LANDING = 1.8; // m

Label *add_label(Node *p_list, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	p_list->add_child(label);
	return label;
}

Button *add_button(Node *p_list, const String &p_text, const Callable &p_action) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_focus_mode(Control::FOCUS_NONE); // (the space bar is for the jump)
	button->connect("pressed", p_action);
	p_list->add_child(button);
	return button;
}
} // namespace

void MovesLab::_ready() {
	build_stage();
	body.choose(this);
	build_character();
	build_ui();
	move->put(Vector3(), 0.0);
	move->seed = 1 + (int)(Time::get_singleton()->get_ticks_usec() % 9973);
	for (int i = 1; i < 40; i++) { // (the same again: for the check and for pictures)
		move->seed = lab_flag(vformat("--seed=%d", i)) || (i == 1 && lab_flag("--moves-check")) ? i : move->seed;
	}
	if (lab_flag("--moves-check")) {
		task = check_moves();
		return;
	}
	int only = -1;
	for (int i = 0; i < show_count(); i++) {
		only = lab_flag(String("--show=") + SHOWS[i].name) ? i : only;
	}
	on_show(only);
}

void MovesLab::_physics_process(double p_delta) {
	if (paused) {
		return;
	}
	read_keys();
	move->advance(p_delta, character);
	update_camera(p_delta);
	const String doing = by_hand ? String("you lead him") : showing.is_empty() ? String("ready") : showing;
	info->set_text(vformat("%s | %s | %.1f m/s", doing, String(MoveModifier::state_name(move->now())), move->gait.speed()));
}

void MovesLab::_process(double) {}

// --- the stage and the body ---

void MovesLab::build_stage() {
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(240.0, 240.0));
	lab_mesh(this, plane, Vector3(), lab_paint(Color(0.18, 0.20, 0.23)));
	const Ref<StandardMaterial3D> line = lab_paint(Color(0.34, 0.37, 0.41));
	line->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	Ref<ImmediateMesh> grid;
	grid.instantiate();
	grid->surface_begin(Mesh::PRIMITIVE_LINES, line);
	for (int i = -120; i <= 120; i++) {
		grid->surface_add_vertex(Vector3(i, 0.003, -120.0));
		grid->surface_add_vertex(Vector3(i, 0.003, 120.0));
		grid->surface_add_vertex(Vector3(-120.0, 0.003, i));
		grid->surface_add_vertex(Vector3(120.0, 0.003, i));
	}
	grid->surface_end();
	lab_mesh(this, grid);
	const auto block = [&](const Vector3 &p_low, const Vector3 &p_high, const Color &p_color) {
		lab_box_mesh(this, p_high - p_low, (p_low + p_high) * 0.5, lab_paint(p_color));
		blocks.push_back({ p_low, p_high });
	};
	const double far = STAIRS.z - 2.0 * TREADS * MoveWorld::TREAD - LANDING;
	for (int i = 0; i < TREADS; i++) {
		const double shade = i % 2 == 0 ? 0.36 : 0.42;
		block(Vector3(STAIRS.x - 1.0, 0.0, far + i * MoveWorld::TREAD), Vector3(STAIRS.x + 1.0, (i + 1) * MoveWorld::RISE, STAIRS.z - i * MoveWorld::TREAD), Color(shade, shade + 0.02, shade + 0.05));
	}
	block(Vector3(WALL.x - 2.0, 0.0, WALL.z - 5.0), Vector3(WALL.x + 2.0, WALL.y, WALL.z), Color(0.44, 0.40, 0.36));
	block(Vector3(STAGE.x - 1.5, 0.0, STAGE.z - 2.0), Vector3(STAGE.x + 1.5, STAGE.y, STAGE.z + 2.0), Color(0.36, 0.42, 0.38));
	block(SLAB + Vector3(-1.5, -0.3, -3.0), SLAB + Vector3(1.5, 0.0, 0.0), Color(0.44, 0.40, 0.36));
	block(Vector3(SLAB.x - 1.5, 0.0, SLAB.z - 3.0), Vector3(SLAB.x + 1.5, SLAB.y - 0.3, SLAB.z - 2.2), Color(0.38, 0.36, 0.34));
	lab_sun(this, Vector3(-48.0, -35.0, 0.0), 1.0);
	lab_sky(this, Color(0.30, 0.33, 0.37), Color(0.75, 0.80, 0.90), 0.55);
	camera = memnew(Camera3D);
	camera->set_fov(45.0);
	add_child(camera);
	camera->make_current();
}

void MovesLab::build_character() {
	character = body.make(true);
	character->set_name("Human");
	add_child(character);
	skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(character->find_child("AnimationPlayer", true, false));
	player->play(WALK_IDLE); // one still pose
	player->advance(0.0);
	player->pause();
	// He stands with his feet flat and side by side under his hips (as WalkLab::stand_level).
	const std::vector<Transform3D> level = walk_level_poses(skeleton);
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	const std::array<double, 2> low = shoes.sample(skeleton, level);
	Vector3 neutral[2];
	Basis flat[2];
	double ahead = 0.0;
	for (int side = 0; side < 2; side++) {
		ahead += skeleton->get_bone_global_pose(walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_HIP])).origin.z * 0.5;
	}
	for (int side = 0; side < 2; side++) {
		const int ankle = walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_ANKLE]), hip = walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_HIP]);
		neutral[side] = Vector3(skeleton->get_bone_global_rest(hip).origin.x * FEET_APART, level[ankle].origin.y - low[side], ahead);
		flat[side] = level[ankle].basis;
	}
	move = memnew(MoveModifier);
	move->set_name("ProceduralMoves");
	ERR_FAIL_COND_MSG(!move->prepare(skeleton, neutral, flat), "Procedural moves lab: the body has not all the bones");
	ERR_FAIL_COND_MSG(!move->body.prepare(character, skeleton), "Procedural moves lab: no outline of the body");
	move->clears = !lab_flag("--no-clear");
	move->world.blocks = blocks;
	for (const MoveWorld::Block &block : blocks) {
		move->body.walls.push_back({ block.low, block.high });
	}
	move->ledges.push_back({ WALL, 0.0, 2.0 });
	move->ledges.push_back({ SLAB, 0.0, 1.5 });
	skeleton->add_child(move);
	skeleton->move_child(move, 0); // (before the human's own correctives, which follow the pose)
	skeleton->set_modifier_callback_mode_process(Skeleton3D::MODIFIER_CALLBACK_MODE_PROCESS_PHYSICS);
	if (SkeletonModifier3D *older = Object::cast_to<SkeletonModifier3D>(skeleton->get_node_or_null("ArmClearance"))) { // (MoveBody does it for the whole trunk, and is not late)
		older->set_active(!move->clears && !lab_flag("--bare"));
	}
	skeleton->connect("skeleton_updated", callable_mp(this, &MovesLab::on_posed));
}

void MovesLab::update_camera(double p_delta) {
	const Vector3 wanted = character->get_global_position() + Vector3(0.0, 0.95, 0.0);
	looks_at = looks_at == Vector3() || looks_at.distance_to(wanted) > 4.0 ? wanted : looks_at.lerp(wanted, (real_t)MIN(1.0, 9.0 * p_delta));
	camera->set_position(looks_at + Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance);
	camera->look_at(looks_at);
}

// --- by hand ---

void MovesLab::take_over() {
	if (!by_hand) {
		by_hand = true;
		show_task = LabTask();
		showing = String();
		move->asked.ahead = move->asked.left = 0.0;
		move->sideways = 0.0;
		crouched = move->asked.crouch;
	}
}

void MovesLab::read_keys() {
	const Input *input = Input::get_singleton();
	const auto held = [&](Key p_key) { return input->is_physical_key_pressed(p_key) ? 1.0 : 0.0; };
	const double ahead = held(KEY_W) - held(KEY_S), left = held(KEY_A) - held(KEY_D);
	if ((ahead != 0.0 || left != 0.0) && !by_hand) {
		take_over();
	}
	if (!by_hand) {
		return;
	}
	MoveGait::Asked &asked = move->asked;
	const bool moves = ahead != 0.0 || left != 0.0, looks_ahead = held(KEY_Z) > 0.0;
	const MoveTuning &tuning = move->tuning;
	const double speeds[] = { tuning.walk_speed, tuning.jog_speed, tuning.sprint_speed };
	const double speed = crouched ? tuning.crouch_speed : held(KEY_SHIFT) > 0.0 ? tuning.sprint_speed : speeds[pace];
	asked.crouch = crouched;
	asked.ahead = asked.left = 0.0;
	move->sideways = left;
	if (move->now() != MoveModifier::ON_FEET && move->now() != MoveModifier::GATHERS) {
		return;
	}
	if (looks_ahead) { // he keeps looking away from the camera
		asked.heading = yaw;
		asked.ahead = ahead * (ahead < 0.0 ? 0.75 : MIN(speed, tuning.walk_speed));
		asked.left = left * 0.7;
	} else if (moves) {
		asked.heading = yaw + Math::atan2(left, ahead);
		const double off = Math::abs(Math::fposmod(asked.heading - move->gait.now().heading + Math_PI, Math_TAU) - Math_PI);
		asked.ahead = speed * (off > 1.9 ? 0.15 : 1.0); // (he turns round before he sets off)
	}
}

void MovesLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> key = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MOUSE_BUTTON_LEFT) {
			dragging = button->is_pressed();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP || button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = CLAMP(distance + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -0.3 : 0.3), 1.2, 12.0);
		}
	} else if (motion.is_valid() && dragging) {
		yaw -= motion->get_relative().x * 0.007;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.007, -0.2, 1.4);
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		switch (key->get_physical_keycode()) {
			case KEY_SPACE:
				on_jump();
				break;
			case KEY_C:
				on_crouch();
				break;
			case KEY_X:
				on_edge(false);
				break;
			case KEY_1:
			case KEY_2:
			case KEY_3:
				on_pace(key->get_physical_keycode() - KEY_1);
				break;
			case KEY_P:
				paused = !paused;
				break;
			default:
				break;
		}
	}
}

void MovesLab::on_pace(int p_pace) {
	pace = p_pace;
}

void MovesLab::on_crouch() {
	take_over();
	crouched = !crouched;
}

void MovesLab::on_jump() {
	take_over();
	if (!move->climb()) {
		crouched = false;
		move->jump();
	}
}

void MovesLab::on_edge(bool p_up) {
	take_over();
	if (p_up) {
		move->climb();
	} else if (!move->let_go()) {
		move->lower();
	}
}

void MovesLab::on_show(int p_index) {
	by_hand = false;
	show_task = LabTask();
	show_task = show_all(p_index);
}

// --- the panel ---

void MovesLab::build_ui() {
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_position(Vector2(16.0, 16.0));
	panel->set_custom_minimum_size(Vector2(430.0, 0.0));
	layer->add_child(panel);
	VBoxContainer *list = memnew(VBoxContainer);
	panel->add_child(list);
	info = add_label(list, String());
	add_label(list, "Show him");
	HFlowContainer *shows = memnew(HFlowContainer);
	list->add_child(shows);
	add_button(shows, "All of them", callable_mp(this, &MovesLab::on_show).bind(-1));
	for (int i = 0; i < show_count(); i++) {
		add_button(shows, SHOWS[i].title, callable_mp(this, &MovesLab::on_show).bind(i));
	}
	add_label(list, "Or lead him yourself:\nW A S D: go    1 2 3: walk, jog, sprint    Shift: sprint\nSpace: jump, or climb up from an edge\nC: crouch    Z held: look ahead, step back and aside\nX: let go of an edge, or lower himself over it (his back to it)\nAt the brown wall, Space takes the edge; A D move along it\nDrag: look round    Wheel: nearer    P: pause");
	PanelContainer *right = memnew(PanelContainer);
	right->set_anchors_and_offsets_preset(Control::PRESET_RIGHT_WIDE);
	right->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
	right->set_offset(SIDE_TOP, 16.0);
	right->set_offset(SIDE_RIGHT, -16.0);
	right->set_offset(SIDE_BOTTOM, -16.0);
	layer->add_child(right);
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	right->add_child(scroll);
	VBoxContainer *side = memnew(VBoxContainer);
	scroll->add_child(side);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	side->add_child(grid);
	MoveTuning &tuning = move->tuning;
	add_slider(grid, "Walking speed (m/s)", 0.4, 1.8, &tuning.walk_speed);
	add_slider(grid, "Jogging speed (m/s)", 2.2, 4.0, &tuning.jog_speed);
	add_slider(grid, "Sprinting speed (m/s)", 4.0, 8.0, &tuning.sprint_speed);
	add_slider(grid, "Crouched speed (m/s)", 0.4, 1.5, &tuning.crouch_speed);
	add_slider(grid, "Quickness (m/s2)", 2.0, 8.0, &tuning.push);
	add_slider(grid, "Turning on the spot (deg/s)", 60.0, 300.0, &tuning.turn_rate, 5.0);
	add_slider(grid, "Arm swing", 0.0, 1.6, &tuning.arms);
	add_slider(grid, "Loose arms", 0.0, 2.0, &tuning.loose);
	add_slider(grid, "Foot and knee lift", 0.5, 1.5, &tuning.knees);
	add_slider(grid, "Bounce", 0.0, 1.8, &tuning.bounce);
	add_slider(grid, "Lean", 0.0, 1.8, &tuning.lean);
	add_slider(grid, "Hips and chest turn", 0.0, 1.8, &tuning.twist);
	add_slider(grid, "Step width", 0.5, 1.8, &tuning.width);
	add_slider(grid, "Crouch depth (m)", 0.1, 0.46, &tuning.crouch_depth);
	add_slider(grid, "Shifting as he stands", 0.0, 2.0, &tuning.idle);
	add_slider(grid, "Every step different", 0.0, 1.6, &tuning.variety);
	add_slider(grid, "Left / right uneven", 0.0, 1.0, &tuning.uneven);
	add_slider(grid, "Jump height (m)", 0.15, 0.7, &tuning.jump_height);
	add_slider(grid, "Running jump height (m)", 0.15, 0.7, &tuning.leap_height);
	add_slider(grid, "Climbing pace", 0.5, 1.6, &tuning.climb_pace);
	add_button(side, "Reset sliders", callable_mp(this, &MovesLab::on_usual));
}

void MovesLab::add_slider(Container *p_list, const String &p_title, double p_low, double p_high, double *p_value, double p_step) {
	Label *name = add_label(p_list, String());
	HSlider *slider = memnew(HSlider);
	slider->set_min(p_low);
	slider->set_max(p_high);
	slider->set_step(p_step);
	slider->set_value(*p_value);
	slider->set_scrollable(false); // (the wheel is for the list)
	slider->set_focus_mode(Control::FOCUS_NONE);
	slider->set_custom_minimum_size(Vector2(190.0, 0.0));
	slider->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	p_list->add_child(slider);
	sliders.push_back({ p_title, p_value, *p_value, slider, name });
	name_slider(sliders.back());
	slider->connect("value_changed", callable_mp(this, &MovesLab::on_slider).bind((int)sliders.size() - 1));
}

void MovesLab::name_slider(const Slider &p_slider) {
	p_slider.name->set_text(p_slider.title + String("  ") + String::num(*p_slider.value, 2));
}

void MovesLab::on_slider(double p_value, int p_index) {
	*sliders[p_index].value = p_value;
	name_slider(sliders[p_index]);
}

void MovesLab::on_usual() {
	for (const Slider &one : sliders) {
		one.slider->set_value(one.usual);
	}
}

// --- the moves he shows ---

const MovesLab::Shown MovesLab::SHOWS[] = {
	{ "stand", "Standing", &MovesLab::stands },
	{ "walk", "Walk", &MovesLab::walks },
	{ "turn", "Turn on the spot", &MovesLab::turns },
	{ "jog", "Jog", &MovesLab::jogs },
	{ "sprint", "Sprint", &MovesLab::sprints },
	{ "aside", "Back and aside", &MovesLab::steps_aside },
	{ "crouch", "Crouch", &MovesLab::crouches },
	{ "jump", "Jump", &MovesLab::jumps },
	{ "leap", "Running jump", &MovesLab::leaps },
	{ "up", "Up the stairs", &MovesLab::stairs },
	{ "down", "Down the stairs", &MovesLab::stairs_down },
	{ "edge", "Hang and climb", &MovesLab::edge },
	{ "free", "Hang with no wall", &MovesLab::free_edge },
	{ "drop", "Step off and land", &MovesLab::drops },
	{ "mix", "Changing his mind", &MovesLab::mixes },
	{ "wall", "Stopped by a wall", &MovesLab::walls },
};

int MovesLab::show_count() {
	return (int)std::size(SHOWS);
}

LabTask MovesLab::show_all(int p_only) {
	do {
		for (int i = 0; i < show_count(); i++) {
			if (p_only < 0 || p_only == i) {
				showing = SHOWS[i].title;
				co_await (this->*SHOWS[i].show)();
			}
		}
	} while (p_only < 0);
	showing = String();
	by_hand = true;
	crouched = move->asked.crouch;
}

LabValue<void> MovesLab::wait(double p_seconds) {
	co_await lab_physics_frames(this, MAX(1, (int)Math::round(p_seconds * 60.0)));
}

void MovesLab::begin(const Vector3 &p_at, double p_degrees) {
	move->put(p_at, Math::deg_to_rad(p_degrees));
}

void MovesLab::go(double p_ahead, double p_left) {
	move->asked.ahead = p_ahead;
	move->asked.left = p_left;
}

void MovesLab::face(double p_degrees) {
	move->asked.heading += Math::deg_to_rad(p_degrees);
}

LabValue<void> MovesLab::stands() {
	begin(Vector3());
	co_await wait(9.0);
}

LabValue<void> MovesLab::walks() {
	begin(Vector3());
	co_await wait(1.0);
	go(move->tuning.walk_speed);
	co_await wait(5.0);
	face(70.0);
	co_await wait(3.0);
	go(0.0);
	co_await wait(2.5);
}

LabValue<void> MovesLab::turns() {
	begin(Vector3());
	co_await wait(0.8);
	for (double by : { 90.0, -90.0, 45.0, 180.0 }) {
		face(by);
		co_await wait(Math::abs(by) > 100.0 ? 3.2 : 2.4);
	}
}

LabValue<void> MovesLab::jogs() {
	begin(Vector3());
	co_await wait(0.8);
	go(move->tuning.jog_speed);
	co_await wait(4.0);
	face(80.0);
	co_await wait(2.5);
	go(0.0);
	co_await wait(2.5);
}

LabValue<void> MovesLab::sprints() {
	begin(Vector3());
	co_await wait(0.8);
	go(move->tuning.sprint_speed);
	co_await wait(4.5);
	face(-60.0);
	co_await wait(2.0);
	go(move->tuning.jog_speed);
	co_await wait(1.5);
	go(move->tuning.walk_speed);
	co_await wait(2.0);
	go(move->tuning.sprint_speed);
	co_await wait(2.5);
	go(0.0);
	co_await wait(3.0);
}

LabValue<void> MovesLab::steps_aside() {
	begin(Vector3());
	co_await wait(0.6);
	go(-0.8);
	co_await wait(3.0);
	go(0.0, 0.7);
	co_await wait(3.0);
	go(0.0, -0.7);
	co_await wait(3.0);
	go(0.0);
	co_await wait(1.5);
}

LabValue<void> MovesLab::crouches() {
	begin(Vector3());
	co_await wait(0.6);
	move->asked.crouch = true;
	co_await wait(2.2);
	go(move->tuning.crouch_speed);
	co_await wait(4.0);
	face(90.0);
	co_await wait(2.5);
	go(0.0);
	co_await wait(1.8);
	move->asked.crouch = false;
	co_await wait(1.6);
}

LabValue<void> MovesLab::jumps() {
	begin(Vector3());
	co_await wait(0.8);
	move->jump();
	co_await wait(2.4);
	go(move->tuning.walk_speed);
	co_await wait(2.0);
	move->jump();
	co_await wait(2.4);
	go(0.0);
	co_await wait(1.5);
}

LabValue<void> MovesLab::leaps() {
	begin(Vector3());
	co_await wait(0.4);
	go(move->tuning.jog_speed);
	co_await wait(2.2);
	move->jump();
	co_await wait(2.4);
	go(move->tuning.sprint_speed);
	co_await wait(2.0);
	move->jump();
	co_await wait(2.5);
	go(0.0);
	co_await wait(2.0);
}

LabValue<void> MovesLab::stairs() {
	begin(STAIRS + Vector3(0.0, 0.0, 1.6));
	co_await wait(0.6);
	go(move->tuning.walk_speed);
	co_await wait(6.6);
	go(0.0);
	co_await wait(1.6);
}

LabValue<void> MovesLab::stairs_down() {
	begin(STAIRS + Vector3(0.0, TREADS * MoveWorld::RISE, -TREADS * MoveWorld::TREAD - 0.5));
	co_await wait(0.6);
	go(move->tuning.walk_speed);
	co_await wait(7.0);
	go(0.0);
	co_await wait(1.5);
}

// Till he is up or down, and a little more.
LabValue<void> MovesLab::climbed() {
	co_await wait(0.1);
	while (move->now() == MoveModifier::CLIMBS || move->now() == MoveModifier::LOWERS) {
		co_await wait(0.1);
	}
	co_await wait(1.4);
}

LabValue<void> MovesLab::edge() {
	begin(Vector3(WALL.x, 0.0, WALL.z + 0.58));
	co_await wait(0.8);
	move->jump();
	co_await wait(3.4);
	move->sideways = 1.0;
	co_await wait(2.2);
	move->sideways = -1.0;
	co_await wait(1.2);
	move->sideways = 0.0;
	co_await wait(1.6);
	move->climb();
	co_await climbed();
	move->lower();
	co_await climbed();
	move->let_go();
	co_await wait(2.2);
}

LabValue<void> MovesLab::free_edge() {
	begin(Vector3(SLAB.x, 0.0, SLAB.z + 0.58));
	co_await wait(0.8);
	move->jump();
	co_await wait(2.6);
	move->sideways = -1.0;
	co_await wait(1.1);
	move->sideways = 0.0;
	co_await wait(1.2);
	move->climb();
	co_await climbed();
	move->lower();
	co_await climbed();
	move->let_go();
	co_await wait(2.2);
}

LabValue<void> MovesLab::drops() {
	begin(STAGE + Vector3(0.0, 0.0, 0.6));
	co_await wait(0.6);
	go(move->tuning.walk_speed);
	co_await wait(4.2);
	go(0.0);
	co_await wait(2.0);
}

// One thing into another before the first is done.
LabValue<void> MovesLab::mixes() {
	const MoveTuning &usual = move->tuning;
	begin(Vector3(0.0, 0.0, -20.0));
	co_await wait(0.5);
	go(usual.jog_speed);
	co_await wait(0.35);
	go(0.0);
	co_await wait(0.5);
	go(usual.walk_speed);
	co_await wait(0.9);
	move->asked.crouch = true;
	co_await wait(0.5);
	go(usual.jog_speed); // (as fast as he goes crouched)
	co_await wait(1.6);
	move->asked.crouch = false;
	go(usual.sprint_speed);
	co_await wait(1.4);
	face(180.0);
	co_await wait(1.6);
	move->asked.crouch = true;
	co_await wait(0.8);
	move->jump();
	co_await wait(0.7);
	move->asked.crouch = false;
	go(-0.8);
	co_await wait(1.3);
	face(120.0);
	go(0.0, 0.7);
	co_await wait(1.2);
	go(usual.jog_speed);
	co_await wait(0.7);
	move->jump();
	go(0.0);
	co_await wait(1.5);
	face(-90.0);
	co_await wait(0.4);
	face(150.0);
	co_await wait(0.6);
	go(usual.walk_speed);
	co_await wait(0.4);
	go(0.0);
	co_await wait(3.0);
}

LabValue<void> MovesLab::walls() {
	begin(Vector3(WALL.x + 0.6, 0.0, WALL.z + 5.0));
	co_await wait(0.5);
	go(move->tuning.jog_speed);
	co_await wait(3.0);
	face(-60.0); // (and along it)
	co_await wait(1.6);
	go(0.0);
	co_await wait(2.0);
}

// --- the check ---

void MovesLab::on_posed() {
	final_poses = walk_global_poses(skeleton);
}

LabTask MovesLab::measure(Measured *r_worst) {
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	MoveBody outline;
	outline.prepare(character, skeleton);
	const int bones = skeleton->get_bone_count();
	std::vector<Transform3D> last;
	std::vector<Vector3> was[2];
	double knee[2][2] = {};
	Vector3 ball[2];
	bool stood[2] = {};
	int frame = 0, alone = 0;
	const int hips = walk_bone(skeleton, "Hips");
	const Basis hips_rest = skeleton->get_bone_global_rest(hips).basis.orthonormalized();
	Vector3 palms[2];
	const bool traces = lab_flag("--trace");
	while (true) {
		co_await lab_physics_frame(this);
		frame++;
		if (final_poses.empty()) {
			continue;
		}
		const MovePose &shown = move->shown();
		const std::vector<Transform3D> poses = final_poses;
		const Transform3D drawn = move->drawn;
		const std::array<double, 2> low = shoes.sample(skeleton, poses);
		const auto when = [&](const String &p_what) { return vformat("%s f%d (%s)", p_what, frame, String(MoveModifier::state_name(move->now()))); };
		int holds = 0;
		for (int side = 0; side < 2; side++) {
			const auto joint = [&](int p_which) { return drawn.xform(poses[walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + p_which])].origin); };
			const Vector3 hip = joint(WALK_HIP), middle = joint(WALK_KNEE), ankle = joint(WALK_ANKLE), toe = joint(WALK_TOE);
			const double flex = Math::rad_to_deg((middle - hip).angle_to(ankle - middle));
			const bool down = move->foot_down(side);
			if (frame > 4) {
				const double jolts = Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]);
				(move->gait.speed() > 2.2 || move->since_landed() < 0.15 ? r_worst->hard : r_worst->knee).see(jolts, when(WALK_SIDES[side]));
				r_worst->short_by.see(move->rig.short_by[side], when(WALK_SIDES[side]));
				r_worst->hand.see(move->rig.hand_off[side], when(WALK_SIDES[side]));
				if (down && stood[side]) {
					r_worst->slide.see(Vector2(toe.x - ball[side].x, toe.z - ball[side].z).length(), when(WALK_SIDES[side]));
				}
				const Vector3 lowest = shoes.lowest[side];
				const double over = low[side] - move->world.height(lowest.x, lowest.z, ankle.y + 0.12);
				if (move->now() <= MoveModifier::IN_AIR && over < r_worst->low) {
					r_worst->low = over;
					r_worst->low_where = when(WALK_SIDES[side]) + String(" ") + String(lowest) + String(" ankle ") + String(ankle);
				}
			}
			if (traces) {
				const Vector3 own = drawn.xform_inv(ankle);
				UtilityFunctions::print(vformat("TRACE %d %d %d %.3f %.3f %d %.3f %.3f %.3f %.3f", frame, side, move->now(), move->gait.speed(), move->gait.stand_share(), down ? 1 : 0, move->gait.cycle(side), own.x, own.y, own.z) + vformat(" %.1f %.1f %.4f %.3f %.3f %.3f %.3f", shown[FOOT_PITCH + side], flex, shown[PELVIS_Y], ankle.x, ankle.y, ankle.z, move->rig.short_by[side]));
			}
			const Vector3 palm = drawn.xform(poses[walk_bone(skeleton, String(WALK_SIDES[side]) + "Hand")].origin);
			const bool hand_holds = shown[HAND_ON + side] > 0.95 && move->rig.hand_off[side] < 0.03 && palm.distance_to(palms[side]) < 0.004;
			const bool foot_holds = move->on_wall(side) || (toe.distance_to(ball[side]) < 0.004 && Math::abs(low[side] - move->at_ledge().edge.y) < 0.03);
			holds += (hand_holds ? 1 : 0) + (foot_holds ? 1 : 0);
			palms[side] = palm;
			if (traces && move->now() >= MoveModifier::HANGS) {
				UtilityFunctions::print(vformat("HOLD %d %d %d %d", frame, side, hand_holds ? 1 : 0, foot_holds ? 1 : 0));
			}
			ball[side] = toe;
			stood[side] = down;
			knee[side][1] = knee[side][0];
			knee[side][0] = flex;
		}
		Vector3 thighs[2]; // as his pelvis sees them: x to the left, y up, z ahead
		for (int side = 0; side < 2 && frame > 4; side++) {
			const auto joint = [&](int p_which) { return poses[walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + p_which])].origin; };
			const Basis pelvis = poses[hips].basis.orthonormalized() * hips_rest.inverse();
			const Vector3 thigh = pelvis.xform_inv(joint(WALK_KNEE) - joint(WALK_HIP)).normalized(), shin = pelvis.xform_inv(joint(WALK_ANKLE) - joint(WALK_KNEE)).normalized();
			const double out = side == 0 ? 1.0 : -1.0, flexion = Math::fposmod(Math::rad_to_deg(Math::atan2(thigh.z, -thigh.y)) + 90.0, 360.0) - 90.0, opens = Math::rad_to_deg(Math::asin(CLAMP(thigh.x * out, -1.0, 1.0))), folds = Math::rad_to_deg(thigh.angle_to(shin));
			const Basis swung = Basis(Vector3(1, 0, 0), -Math::deg_to_rad(flexion)) * Basis(Vector3(0, 0, 1), Math::deg_to_rad(opens) * out);
			const Vector3 calf = swung.xform_inv(shin); // (straight down with the knee straight, behind as it bends)
			const double twist = folds > 20.0 ? Math::rad_to_deg(Math::atan2(-calf.x * out, -calf.z)) : 0.0; // (the foot goes in: the thigh is turned out)
			thighs[side] = thigh;
			const String who = when(WALK_SIDES[side]);
			r_worst->flexed.see(MAX(flexion, -flexion * 4.0), who);
			r_worst->opened.see(opens, who);
			r_worst->twisted.see(Math::abs(twist), who);
			r_worst->folded.see(folds, who);
			r_worst->hams.see(flexion - 0.7 * folds, who); // (the muscle behind the thigh is as long as it is: with the knee straight the hip folds less)
			if (traces) {
				UtilityFunctions::print(vformat("JOINT %d %d %.0f %.0f %.0f %.0f", frame, side, flexion, opens, twist, folds) + vformat(" pelvis %.0f hip %.2f knee %.2f ankle %.2f", Math::rad_to_deg(Math::acos(CLAMP(pelvis.get_column(1).y, -1.0, 1.0))), joint(WALK_HIP).y, joint(WALK_KNEE).y, joint(WALK_ANKLE).y));
			}
		}
		if (frame > 4) {
			r_worst->split.see(Math::rad_to_deg(Math::acos(CLAMP(Vector2(thighs[0].x, Vector2(thighs[0].y, thighs[0].z).length()).normalized().dot(Vector2(thighs[1].x, Vector2(thighs[1].y, thighs[1].z).length()).normalized()), -1.0, 1.0))), when("both"));
		}
		for (int side = 0; side < 2 && frame > 4; side++) {
			const String name = WALK_SIDES[side];
			const auto joint = [&](const String &p_which) { return poses[walk_bone(skeleton, name + p_which)].origin; };
			const Vector3 at = joint("Hand"), arm = (at - joint("ForeArm")).normalized(), hand = (joint("HandIndex1") + joint("HandPinky1") - at * 2.0).normalized();
			const double bent = Math::rad_to_deg(arm.angle_to(hand));
			r_worst->wrist.see(bent, when(name));
			if (traces) {
				UtilityFunctions::print(vformat("BENT %d %d %.0f forearm %.2f %.2f %.2f", frame, side, bent, arm.x, arm.y, arm.z));
			}
		}
		alone = holds < 2 && shown[ROOT_Y] < move->at_ledge().edge.y - 0.2 && (move->now() == MoveModifier::CLIMBS || move->now() == MoveModifier::LOWERS) ? alone + 1 : 0;
		r_worst->alone.see(alone, when(vformat("%d", holds)));
		std::vector<Vector3> at(bones);
		for (int bone = 0; bone < bones; bone++) {
			at[bone] = drawn.xform(poses[bone].origin);
			if (frame > 4) {
				const Quaternion from = last[bone].basis.get_rotation_quaternion(), to = poses[bone].basis.get_rotation_quaternion();
				r_worst->turn.see(Math::rad_to_deg(from.angle_to(to)), when(skeleton->get_bone_name(bone)));
				r_worst->jolt.see((at[bone] - was[0][bone] * 2.0 + was[1][bone]).length(), when(skeleton->get_bone_name(bone)));
			}
		}
		if (frame > 4 && (traces || frame % 2 == 1)) {
			for (const MoveWorld::Block &block : blocks) {
				int bone = 0;
				const double depth = outline.in_block(poses, drawn, block.low, block.high, &bone);
				if (traces && depth > 0.004) {
					UtilityFunctions::print(vformat("WALL %d %s %.1f %s", frame, String(MoveModifier::state_name(move->now())), depth * 1000.0, skeleton->get_bone_name(bone)));
				}
				r_worst->walled.see(depth, when(skeleton->get_bone_name(bone)));
			}
			for (int side = 0; side < 2; side++) {
				if (move->on_wall(side)) {
					const Vector3 way = Basis(Vector3(0, 1, 0), Math_PI + move->at_ledge().heading).get_column(2);
					const double gap = way.dot(move->at_ledge().edge) - outline.farthest(poses, drawn, way, walk_bone(skeleton, String(WALK_SIDES[side]) + "Foot"), walk_bone(skeleton, String(WALK_SIDES[side]) + "ToeBase"));
					if (traces) {
						UtilityFunctions::print(vformat("PRESS %d %d %.1f", frame, side, gap * 1000.0));
					}
					r_worst->gap.see(gap, when(WALK_SIDES[side]));
				}
			}
		}
		if (frame > 4 && (traces || frame % 2 == 0)) {
			outline.fit(poses);
			for (int side = 0; side < 2; side++) {
				String where;
				const double depth = outline.deepest(side, poses, &where);
				if (traces) {
					const Vector3 hand = poses[walk_bone(skeleton, String(WALK_SIDES[side]) + "Hand")].origin, elbow = poses[walk_bone(skeleton, String(WALK_SIDES[side]) + "ForeArm")].origin;
					UtilityFunctions::print(vformat("ARM %d %d %.3f %.3f %.3f %.3f %.3f %.3f %.1f %.1f", frame, side, hand.x, hand.y, hand.z, elbow.x, elbow.y, elbow.z, depth * 1000.0, move->body.turned[side]) + vformat(" %.1f %.1f %.1f %.1f", shown[ARM_AHEAD + side], shown[ARM_OUT + side], shown[ARM_IN + side], shown[ELBOW + side]) + " " + where.replace(" ", "_"));
				}
				r_worst->clip.see(depth, when(String(WALK_SIDES[side]) + " " + where));
				r_worst->aside.see(move->body.turned[side], when(WALK_SIDES[side]));
			}
		}
		last = poses;
		was[1] = frame > 1 ? was[0] : at;
		was[0] = at;
	}
}

LabTask MovesLab::check_moves() {
	bool all = true;
	co_await lab_physics_frames(this, 5);
	for (const Slider &one : sliders) { // (everything he can be set to)
		if (lab_flag("--lowest") || lab_flag("--highest")) {
			one.slider->set_value(lab_flag("--lowest") ? one.slider->get_min() : one.slider->get_max());
		}
		if (lab_flag("--loosest") && one.value == &move->tuning.loose) {
			one.slider->set_value(one.slider->get_max());
		}
	}
	for (int i = 0; i < show_count(); i++) {
		if (lab_flag("--only") && !lab_flag(String("--show=") + SHOWS[i].name)) {
			continue;
		}
		move->gait.forget();
		begin(Vector3()); // (each measured from its own first frames: the change of place is no jolt)
		Measured worst;
		LabTask watch;
		showing = SHOWS[i].title;
		auto show = (this->*SHOWS[i].show)();
		co_await lab_physics_frames(this, 3);
		watch = measure(&worst);
		co_await show;
		watch = LabTask();
		const Vector3 at = character->get_global_position();
		const bool ends = move->now() == MoveModifier::ON_FEET && move->gait.is_resting();
		const bool human = worst.wrist.value < 105.0 && worst.flexed.value < 145.0 && worst.opened.value < 55.0 && worst.twisted.value < 55.0 && worst.folded.value < 162.0 && worst.split.value < 80.0 && worst.hams.value < 97.0; // (docs/human_joint_limits.md)
		const bool ok = ends && worst.slide.value < 0.02 && worst.short_by.value < 0.03 && worst.knee.value < 12.0 && worst.hard.value < 22.0 && worst.turn.value < 40.0 && worst.low > -0.03 && worst.hand.value < 0.03 && worst.clip.value < 0.01 && worst.walled.value < 0.01 && worst.gap.value < 0.015 && worst.alone.value < 4.0 && human;
		all = all && ok;
		UtilityFunctions::print(vformat("PROCEDURAL_MOVE %s %s: ends=%s at (%.2f, %.2f, %.2f) slide=%.1fmm %s over_reach=%.1fmm %s knee_jolt=%.1fdeg %s hard=%.1fdeg %s", ok ? "PASS" : "FAIL", SHOWS[i].name, ends, at.x, at.y, at.z, worst.slide.value * 1000.0, worst.slide.where, worst.short_by.value * 1000.0, worst.short_by.where, worst.knee.value, worst.knee.where, worst.hard.value, worst.hard.where) +
				vformat(" turn=%.1fdeg %s jolt=%.1fcm %s shoe_min=%.1fmm %s hand_off=%.1fmm %s", worst.turn.value, worst.turn.where, worst.jolt.value * 100.0, worst.jolt.where, worst.low * 1000.0, worst.low_where, worst.hand.value * 1000.0, worst.hand.where) +
				vformat(" clip=%.1fmm %s aside=%.1fdeg %s", worst.clip.value * 1000.0, worst.clip.where, worst.aside.value, worst.aside.where) +
				vformat(" walled=%.1fmm %s", worst.walled.value * 1000.0, worst.walled.where) +
				vformat(" off_wall=%.1fmm %s alone=%d %s", worst.gap.value * 1000.0, worst.gap.where, (int)worst.alone.value, worst.alone.where) +
				vformat(" wrist=%.0f %s hams=%.0f %s flexed=%.0f %s opened=%.0f %s twisted=%.0f %s folded=%.0f %s split=%.0f %s", worst.wrist.value, worst.wrist.where, worst.hams.value, worst.hams.where, worst.flexed.value, worst.flexed.where, worst.opened.value, worst.opened.where, worst.twisted.value, worst.twisted.where, worst.folded.value, worst.folded.where, worst.split.value, worst.split.where));
	}
	UtilityFunctions::print(String("PROCEDURAL_MOVES_CHECK ") + (all ? "PASS" : "FAIL"));
	get_tree()->quit(all ? 0 : 1);
}

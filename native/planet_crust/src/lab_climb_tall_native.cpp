// The tall wall lab (lab_climb_native.h): free climbing up and down a wall of small ledges.

#include "climb_probe_native.h"
#include "lab_climb_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
constexpr double WALL_HEIGHT = 14.0, WALL_HALF_WIDTH = 5.0;
const Vector3 TILE_SIZE(0.55, 0.14, 0.22);
constexpr double FIRST_ROW = 2.3; // m: the lowest tile's top
constexpr double ROW_GAP = 1.2, SPARSE_ROW_GAP = 2.2; // m between two rows of tiles
constexpr double TOP_GOAL = 12.0; // the body must hang at least this high (the wall top is at 14: the body hangs 1.8 m under it)
constexpr int TIMEOUT_FRAMES = 20000;
constexpr double SNAP_TURN_MAX = 100.0; // deg a joint of the final pose may turn in one frame during the climb
constexpr int SNAP_BODY_MAX = 15; // body-wide jumps (8 joints at once) the whole climb may have: mostly the fingers of a hand flicking as it lets go of an edge, a few where the body goes into or out of a hang clip
const Vector2 DIAGONALS[] = { Vector2(0.7, 0.7), Vector2(-0.7, 0.7), Vector2(-0.7, -0.7), Vector2(0.7, -0.7) }; // up-right, up-left, down-left, down-right
constexpr int DIAGONAL_COUNT = 4;

const Vector3 UP(0, 1, 0);

double sign(double p_value) {
	return p_value > 0.0 ? 1.0 : (p_value < 0.0 ? -1.0 : 0.0);
}

// Along the wall to the right, seen by who faces it.
Vector3 right_along(const Vector3 &p_normal) {
	return (-p_normal).cross(UP).normalized();
}
} // namespace

void ClimbTallWallLab::build() {
	checking = lab_flag("--tall-check");
	keys = lab_flag("--keys");
	human = lab_flag("--human");
	real_input = lab_flag("--real-input") || human || keys;
	junk = lab_flag("--junk");
	gaps = lab_flag("--gaps");
	yaw = Math::deg_to_rad(lab_argument("--yaw", "0").to_float());
	world = memnew(Node3D);
	add_child(world);
	world->set_rotation(Vector3(0.0, yaw, 0.0));
	light();
	box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0), world);
	box(Vector3(0.0, WALL_HEIGHT * 0.5, -0.5), Vector3(WALL_HALF_WIDTH * 2.0, WALL_HEIGHT, 1.0), world);
	// the tiles: staggered rows, each a little off its grid place, from a fixed seed so every run is the same wall
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(5);
	int row = 0;
	for (double top = FIRST_ROW; top < WALL_HEIGHT - 0.9; top += gaps ? SPARSE_ROW_GAP : ROW_GAP, row++) {
		for (double x = -WALL_HALF_WIDTH + 0.9 + (row % 2 == 0 ? 0.0 : (gaps ? 1.5 : 0.7)); x < WALL_HALF_WIDTH - 0.8; x += gaps ? 3.0 : 1.45) {
			const double jitter_x = rng->randf_range(-0.2, 0.2);
			const double jitter_y = rng->randf_range(-0.1, 0.1);
			if (row > 0 && rng->randf() <= 0.15) { // (a few missing, none on the first row)
				continue;
			}
			Vector3 size = TILE_SIZE;
			if (junk) {
				size.x = rng->randf_range(0.4, 1.0);
				size.y = rng->randf_range(0.1, 0.35);
				size.z = rng->randf_range(0.12, 0.45);
			}
			const Vector3 lip(x + jitter_x, top + jitter_y, size.z);
			box(Vector3(lip.x, top + jitter_y - size.y * 0.5, size.z * 0.5), size, world);
			tiles.push_back(lip);
		}
	}
	Vector3 from(0.0, 0.05, 3.2);
	double nearest = 1000.0;
	for (const Vector3 &tile : tiles) { // (the player starts in front of the lowest tile nearest the middle of the wall)
		if (tile.y < FIRST_ROW + 0.5 && Math::abs(tile.x) < nearest) {
			nearest = Math::abs(tile.x);
			from.x = tile.x;
		}
	}
	add_player(world->get_transform().xform(from));
	player->set_rotation(Vector3(0.0, yaw, 0.0));
	player->set_floor_max_angle(Math::deg_to_rad(60.0));
	shuffle()->set_seed(11);
	hands()->set_record_bones(true);
	joints = memnew(LabJointRecorder)->setup(player->skeleton, "tall", lab_flag("--joint-log=trace"), player->body->anim_player);
	joints->print_each = lab_flag("--joint-log");
	add_child(joints);
	if (lab_flag("--probe-debug")) {
		for (const Vector3 &tile : tiles) {
			if (tile.y < 3.0 && Math::abs(tile.x) < 2.0) {
				UtilityFunctions::print("TILE ", tile);
			}
		}
	}
	if (!checking && !lab_flag("--video")) { // (played by hand: a reminder of the controls)
		CanvasLayer *layer = memnew(CanvasLayer);
		Label *label = memnew(Label);
		label->set_text("Tall wall of small ledges (play it by hand)\n"
						"Run at the wall (W) and jump (Space) to catch the lowest ledge.\n"
						"Hanging: hold a direction (W up, S down, A / D along, or two for a diagonal) and press Space to hop to the next edge that way.\n"
						"W alone at the wall's top pulls up. Ctrl / crouch lets go. E at the top edge lowers you over it.");
		label->set_position(Vector2(16.0, 16.0));
		layer->add_child(label);
		add_child(layer);
	}
}

void ClimbTallWallLab::_process(double p_delta) {
	if (camera == nullptr) {
		return;
	}
	if (!camera->is_current()) {
		camera->make_current();
	}
	const Vector3 now = player->get_global_position() + UP;
	focus = focus == Vector3() ? now : focus.lerp(now, CLAMP(p_delta * 4.0, 0.0, 1.0));
	camera->look_at_from_position(focus + Vector3(1.3, 0.3, 1.7), focus);
}

// --- the keys ---

// The direction the player holds: through the player's input override, or (--real-input) through the input actions, as a key would press them.
void ClimbTallWallLab::set_move(const Vector2 &p_direction) {
	if (!real_input) {
		player->movement_input_override = p_direction;
		return;
	}
	free_keys();
	const std::pair<const char *, double> actions[] = { { "move_left", -p_direction.x }, { "move_right", p_direction.x }, { "move_forward", -p_direction.y }, { "move_back", p_direction.y } };
	for (const auto &one : actions) {
		if (keys) {
			key(one.first, one.second > 0.0);
		} else if (one.second > 0.0) {
			Input::get_singleton()->action_press(one.first, one.second);
		} else {
			Input::get_singleton()->action_release(one.first);
		}
	}
}

// A key of the action goes down or up: a key event made from the project's own binding of the action, sent through the engine's input path as if the keyboard had.
void ClimbTallWallLab::key(const StringName &p_action, bool p_down) {
	if (held_keys[p_action] == p_down) {
		return;
	}
	held_keys[p_action] = p_down;
	const TypedArray<InputEvent> events = InputMap::get_singleton()->action_get_events(p_action);
	for (int64_t i = 0; i < events.size(); i++) {
		const Ref<InputEventKey> bound = events[i];
		if (bound.is_valid()) {
			const Ref<InputEventKey> event = bound->duplicate();
			event->set_pressed(p_down);
			Input::get_singleton()->parse_input_event(event);
			Input::get_singleton()->flush_buffered_events(); // (delivered now: it counts as pressed in this physics frame)
			return;
		}
	}
	if (p_down) {
		Input::get_singleton()->action_press(p_action);
	} else {
		Input::get_singleton()->action_release(p_action);
	}
}

void ClimbTallWallLab::hold_key(const StringName &p_action, bool p_down) {
	if (keys) {
		key(p_action, p_down);
	} else if (p_down) {
		Input::get_singleton()->action_press(p_action);
	} else {
		Input::get_singleton()->action_release(p_action);
	}
}

void ClimbTallWallLab::tap_key(const StringName &p_action) {
	hold_key(p_action, true);
	pressed.push_back(p_action);
}

// --- the script ---

void ClimbTallWallLab::start(const char *p_phase) {
	phase = p_phase;
	phase_frame = 0;
	human_waiting = false;
	human_landing = false;
	hop_pending = false;
	joints->phase = phase;
	joints->mark(String("phase ") + phase);
}

void ClimbTallWallLab::fail(const String &p_reason) {
	failures.push_back(p_reason);
	done();
}

void ClimbTallWallLab::_physics_process(double) {
	if (ended) {
		return;
	}
	frame++;
	phase_frame++;
	for (const StringName &action : pressed) {
		hold_key(action, false);
	}
	pressed.clear();
	measure();
	if (!checking) {
		return;
	}
	if (frame > TIMEOUT_FRAMES) {
		fail(vformat("timed out in %s (y %.2f, state %d)", phase, player->get_global_position().y, climb->state));
		return;
	}
	phase_step();
}

// Every mode: the legs and the head through a hop, the hands on their holds in a hang.
void ClimbTallWallLab::measure() {
	const StringName left("left"), right("right");
	const double now[5] = { feet()->along(left), feet()->along(right), feet()->height(left), feet()->height(right), feet()->get_stance() };
	if (climb->state == PlayerClimb::HOP) {
		in_hop = true;
		if (climb->get__hop_dir().y > 0.35 && climb->get__hop_t() > 0.3) {
			hop_head_up = MAX(hop_head_up, ledge_hands()->head_pitch);
		}
	} else if (in_hop) { // (how far a foot, or the stance, jumped between the hop's last frame and the first after it)
		in_hop = false;
		for (int i = 0; i < 5; i++) {
			feet_jump = MAX(feet_jump, Math::abs(now[i] - feet_last[i]));
		}
	}
	std::copy(now, now + 5, feet_last);
	if (!hanging()) {
		return;
	}
	hang_frames++;
	highest = MAX(highest, (double)player->get_global_position().y);
	if (climb->_time > 0.5 && hands()->get_weight() > 0.9) {
		for (const StringName &side : { left, right }) {
			if (!(side == climb->get__hint_side() && climb->get__hint_amount() > 0.02)) { // (the hand that stretches toward the next edge is out of reach of its target on purpose)
				hand_error = MAX(hand_error, hold_error(side));
			}
		}
	}
}

void ClimbTallWallLab::phase_step() {
	const double y = player->get_global_position().y;
	const int64_t now = Engine::get_singleton()->get_physics_frames();
	const bool gave_debug = lab_flag("--probe-debug");
	if (phase == "settle") {
		set_move(Vector2());
		if (phase_frame > 60) {
			start("run");
		}
	} else if (phase == "run") {
		set_move(Vector2(0.0, -1.0));
		if (world->get_global_transform().affine_inverse().xform(player->get_global_position()).z < 1.9) {
			tap_key("jump");
			start("jump");
		}
	} else if (phase == "jump") {
		if (gave_debug && phase_frame % 4 == 0) {
			const Dictionary found = ClimbProbeNative::find(player->get_world_3d(), player->get_global_position(), Vector3(0.0, 0.0, -1.0), player->get_collision_mask(), TypedArray<RID>(Array::make(player->get_rid())));
			UtilityFunctions::print("PROBE at ", player->get_global_position(), " vy ", Math::snapped((double)player->get_velocity().y, 0.1), " -> ", found.get("top", "none"), " cooldown ", climb->_cooldown, " on_floor ", player->is_on_floor());
		}
		if (hanging()) {
			start(gaps ? "up" : "hint");
		} else if (phase_frame > 150) {
			fail(vformat("never caught the first tile (z %.2f y %.2f)", player->get_global_position().z, y));
		}
	} else if (phase == "hint") {
		hint();
	} else if (phase == "hold") {
		keep_hopping();
	} else if (phase == "up") { // forward + the action key on every ready moment: climb to the top
		if (human) {
			human_step(true);
		} else {
			climb_step(true);
		}
	} else if (phase == "stand") { // on top of the wall after the pull-up
		if (up_to == 0) {
			up_to = now;
		}
		set_move(Vector2());
		if (phase_frame > 60) {
			if (Math::abs(y - WALL_HEIGHT) > 0.2 || !player->is_on_floor()) {
				fail(vformat("not standing on top of the wall (y %.2f)", y));
				return;
			}
			mantled = true;
			if (gaps) {
				done();
			} else {
				start("lower");
			}
		}
	} else if (phase == "lower") {
		lower();
	} else if (phase == "side_right") {
		sideways(1.0);
	} else if (phase == "side_left") {
		sideways(-1.0);
	} else if (phase == "down_a") { // a few hops down first: the diagonals are tried from the middle of the wall, where there is an edge above as well
		if (down_from == 0) {
			down_from = now;
			down_y = y;
		}
		if (human) {
			human_step(false, 4, "diag");
		} else {
			climb_step(false, 4, "diag");
		}
	} else if (phase == "diag") {
		diagonals();
	} else if (phase == "down") {
		if (human) {
			human_step(false);
		} else {
			climb_step(false);
		}
	} else if (phase == "drop") {
		if (down_to == 0) {
			down_to = now;
			down_y_end = y;
		}
		set_move(Vector2());
		if (phase_frame == 20 && hanging()) {
			tap_key("crouch");
		} else if (phase_frame > 200) {
			done();
		}
	}
}

// Holding a direction with an edge there, without the action key: the nearer arm stretches toward it (and nothing hops); letting go, it comes back.
void ClimbTallWallLab::hint() {
	if (!climb->ready_for_input()) {
		return;
	}
	hint_frames++;
	const auto next_stage = [&](int p_frames) {
		if (hint_frames > p_frames) {
			hint_stage++;
			hint_frames = 0;
			return true;
		}
		return false;
	};
	if (hint_stage == 0) {
		set_move(Vector2(0.0, -1.0));
		if (hint_frames > 6) {
			hint_peak = MAX(hint_peak, climb->get__hint_amount());
			look_up = MAX(look_up, ledge_hands()->head_pitch);
			const Dictionary targets = hands()->get_targets();
			if (targets.has(climb->get__hint_side())) {
				hint_rise = MAX(hint_rise, at(targets, climb->get__hint_side()).y - (at(climb->_ledge, "point").y - 0.1));
			}
		}
		if (!hanging()) {
			fail("the hint (a direction held without the action key) started a hop or a pull-up");
		} else if (next_stage(60)) {
			look_a = climb->get__look_mult();
		}
	} else if (hint_stage == 1) { // (the direction let go, then up-right held: the head faces right (a turn to the right is negative), with a different strength this time)
		set_move(Vector2());
		next_stage(40);
	} else if (hint_stage == 2) {
		set_move(Vector2(1.0, -1.0));
		if (hint_frames > 8) {
			look_right = MAX(look_right, -ledge_hands()->head_yaw);
		}
		if (next_stage(70)) {
			look_b = climb->get__look_mult();
		}
	} else {
		set_move(Vector2());
		if (hint_frames > 40) {
			hint_after = climb->get__hint_amount();
			start("hold");
		}
	}
}

// The action key and forward held down together, never let go: the hops follow one another by themselves (continuous climbing).
void ClimbTallWallLab::keep_hopping() {
	if (hold_frames == 0) {
		hold_hops_from = climb->hops_made;
		hold_y = player->get_global_position().y;
	}
	hold_frames++;
	set_move(Vector2(0.0, -1.0));
	hold_key("jump", true);
	if (climb->state == PlayerClimb::FREE) {
		fail("continuous climbing let go of the wall");
		return;
	}
	if (hold_frames > 600 || climb->hops_made - hold_hops_from >= 4) {
		hold_key("jump", false);
		set_move(Vector2());
		hold_hops = climb->hops_made - hold_hops_from;
		hops_up += hold_hops; // (they went up too)
		up_y = player->get_global_position().y;
		hold_rise = up_y - hold_y;
		up_from = Engine::get_singleton()->get_physics_frames();
		start("up");
	}
}

// At the top's edge facing off it: crouch lowers into a hang from the wall's top.
void ClimbTallWallLab::lower() {
	set_move(Vector2());
	if (phase_frame == 1) {
		const Vector3 local = world->get_global_transform().affine_inverse().xform(player->get_global_position());
		player->set_global_position(world->get_transform().xform(Vector3(local.x, WALL_HEIGHT, -0.3)));
		player->set_velocity(Vector3());
		climb->face(wall_normal(), 1.0);
	} else if (phase_frame == 12) {
		tap_key("crouch");
	} else if (phase_frame > 20 && hanging()) {
		start("side_right");
	} else if (phase_frame > 400) {
		fail("crouch at the wall's top did not hang");
	}
}

// Holds the direction and presses the action key whenever the body is ready; the phase ends when there is no edge left that way.
void ClimbTallWallLab::climb_step(bool p_up, int p_limit, const char *p_next) {
	const double y = player->get_global_position().y;
	set_move(held != Vector2() ? held : Vector2(0.0, p_up ? -1.0 : 1.0));
	if (climb->state == PlayerClimb::FREE) {
		if (p_up && y > WALL_HEIGHT - 0.6 && hops_up > (gaps ? 2 : 5)) { // (the pull-up onto the wall's top: forward on its edge)
			start("stand");
		} else {
			fail(vformat("the climb let go while going %s at y %.2f", p_up ? "up" : "down", y));
		}
		return;
	}
	if (climb->state == PlayerClimb::HOP) { // (the hop has begun: the direction goes back to the way the climb is going)
		held = Vector2();
		return;
	}
	if (!ready()) {
		hop_pending = false;
		return;
	}
	if (hop_pending) {
		return;
	}
	if (p_limit >= 0 && hops_down >= p_limit) {
		start(p_next);
		return;
	}
	const double side = p_up ? 1.0 : -1.0;
	const Vector2 way(0.0, side);
	if (!next_edge(climb->_ledge, way).is_empty()) {
		tap_key("jump");
		hop_pending = true;
		(p_up ? hops_up : hops_down)++;
		return;
	}
	if (p_up && y > WALL_HEIGHT - 2.2) { // (the last edge under the wall's top: the top is pulled up onto, with forward alone)
		if (++pull_up_frames > 600) {
			fail(vformat("hanging at y %.2f with nothing above and no pull-up", y));
		}
		return;
	}
	// nothing straight that way: a person goes round it, diagonally or along the wall, if from there the way it is going is open
	for (const Vector2 &detour : { Vector2(0.7, 0.7 * side), Vector2(-0.7, 0.7 * side), Vector2(1.0, 0.0), Vector2(-1.0, 0.0) }) {
		const Dictionary there = next_edge(climb->_ledge, detour);
		if (!there.is_empty() && !next_edge(there, way).is_empty()) {
			held = Vector2(detour.x, -detour.y);
			set_move(held);
			tap_key("jump");
			hop_pending = true;
			detours++;
			return;
		}
	}
	if (p_up) {
		fail(vformat("a dead end at y %.2f: nothing above, aside or diagonal", y));
	} else {
		start("drop");
	}
}

void ClimbTallWallLab::sideways(double p_side) {
	set_move(Vector2(p_side, 0.0));
	if (!ready()) {
		hop_pending = false;
		return;
	}
	if (hop_pending) {
		return;
	}
	if (++sideways_done > 2) {
		sideways_done = 0;
		start(p_side > 0.0 ? "side_left" : "down_a");
	} else if (next_edge(climb->_ledge, Vector2(p_side, 0.0)).is_empty()) {
		sideways_done = 99;
	} else {
		tap_key("jump");
		hop_pending = true;
		hops_side++;
	}
}

// One hop in each diagonal: the edge found has to be off to that side and above / below.
void ClimbTallWallLab::diagonals() {
	const Vector2 before = DIAGONALS[MIN(diagonal, DIAGONAL_COUNT - 1)];
	if (diagonal_waiting && climb->state == PlayerClimb::HOP) { // (the hop has begun: the next diagonal may be held now)
		diagonal_waiting = false;
		diagonal++;
	} else if (diagonal_waiting && !hanging()) {
		fail(vformat("the key pressed with %s held did not hop (state %d)", before, climb->state));
		return;
	}
	const Vector2 way = DIAGONALS[MIN(diagonal, DIAGONAL_COUNT - 1)];
	set_move(Vector2(way.x, -way.y));
	if (!ready()) {
		hop_pending = false;
		return;
	}
	if (hop_pending) {
		return;
	}
	if (diagonal >= DIAGONAL_COUNT) {
		start("down");
		return;
	}
	const Dictionary found = next_edge(climb->_ledge, way);
	if (found.is_empty()) {
		diagonal++; // (nothing that way on this wall: it is not a failure, the wall has gaps)
		return;
	}
	const Vector3 moved = at(found, "point") - at(climb->_ledge, "point");
	const double along = moved.dot(right_along(at(climb->_ledge, "normal")));
	expect(sign(along) == sign(way.x) && sign(moved.y) == sign(way.y), vformat("the diagonal hop %s went the wrong way (along %.2f, up %.2f)", way, along, moved.y));
	tap_key("jump");
	hop_pending = true;
	diagonal_waiting = true;
	hops_diagonal++;
}

// --- the grade ---

void ClimbTallWallLab::done() {
	ended = true;
	expect(mantled, "never pulled up onto the wall's top");
	expect(highest >= TOP_GOAL, vformat("only climbed to %.2f m (wanted %.1f)", highest, TOP_GOAL));
	expect(hops_up >= (gaps ? 3 : 8), vformat("only %d hops up", hops_up));
	expect(hops_down >= 8 || gaps, vformat("only %d hops down", hops_down));
	expect(hops_side >= 2 || gaps, vformat("only %d hops sideways", hops_side));
	double worst_turn = 0.0, worst_move = 0.0;
	int body_wide = 0;
	for (const LabJointRecorder::Event &event : joints->events) {
		if (event.phase == "settle" || event.phase == "run" || event.phase == "jump" || event.phase == "lower") { // (the run, the jump and the placement of the lab itself are not the climb)
			continue;
		}
		if (event.kind == "turn") {
			worst_turn = MAX(worst_turn, event.value);
		} else if (event.kind == "move") {
			worst_move = MAX(worst_move, event.value);
		} else {
			body_wide++;
		}
	}
	expect(worst_turn <= SNAP_TURN_MAX, vformat("a joint turned %.0f deg in one frame (limit %.0f)", worst_turn, SNAP_TURN_MAX));
	expect(body_wide <= SNAP_BODY_MAX, vformat("%d body-wide jumps in the climb (limit %d)", body_wide, SNAP_BODY_MAX));
	expect(!human || human_misses == 0, vformat("%d key presses did not hop (the player aimed at a tile in reach)", human_misses));
	expect(!human || human_wrong <= MAX(human_hops / 4, 2), vformat("%d of %d hops went the wrong way for the keys held", human_wrong, human_hops));
	if (gaps) {
		expect(!climb->_leap_clip_for(Vector2(0.0, 1.0)).is_empty(), "the generated leap clips are not in the animation library");
		expect(climb->leaps_made >= 4, vformat("a sparse wall was climbed with only %d gap leaps (wanted 4+)", climb->leaps_made));
	} else {
		expect(hint_peak >= 0.8 && hint_rise >= 0.2 && hint_after <= 0.1,
				vformat("the direction hint: arm stretched %.2f (wanted 0.8+), hand %.2f m above its hold (wanted 0.2+), %.2f left after letting go (wanted under 0.1)", hint_peak, hint_rise, hint_after));
		expect(look_up >= 0.15 && look_right >= 0.15 && !Math::is_equal_approx(look_a, look_b),
				vformat("the head did not face the direction held with its own strength each time: up %.2f rad (wanted 0.15+), right %.2f rad (wanted 0.15+), strengths %.2f / %.2f (must differ)", look_up, look_right, look_a, look_b));
		expect(hold_hops >= 4 && hold_rise >= 2.0, vformat("holding the action key and forward did not keep climbing: %d hops, %.2f m up in %d frames (wanted 4+ hops, 2+ m)", hold_hops, hold_rise, hold_frames));
		expect(player->camera->is_current() || hop_head_up >= 0.12, vformat("the head did not look up while the character hopped up (%.2f rad, wanted 0.12+)", hop_head_up)); // (in first person the view is the head: it is not turned)
		expect(hops_diagonal >= 2, vformat("only %d diagonal hops", hops_diagonal));
	}
	expect(feet_jump <= 0.05, vformat("a foot jumped %.3f m (or the stance) when a hop ended (limit 0.05)", feet_jump));
	expect(hand_error <= 0.1, vformat("a hand was %.3f m from its hold in the hang (limit 0.1)", hand_error));
	const double up_seconds = (up_to - up_from) / 60.0, down_seconds = (down_to - down_from) / 60.0, rose = highest - up_y, sank = down_y - down_y_end;
	UtilityFunctions::print(vformat("TALL_PACE up %.2f m/s (%.1f m in %.1f s), down %.2f m/s (%.1f m in %.1f s)", rose / MAX(up_seconds, 0.01), rose, up_seconds, sank / MAX(down_seconds, 0.01), sank, down_seconds));
	const String line = vformat("human=%s/%d/miss%d/off%d real_input=%s detours=%d highest=%.2f hops up/down/side/diag=%d/%d/%d/%d snaps=turn%.0f/move%.0f/body%d", human, human_hops, human_misses, human_wrong, real_input, detours, highest, hops_up,
			hops_down, hops_side, hops_diagonal, worst_turn, worst_move, body_wide);
	finish("TALL_CHECK", line + vformat(" hint=%.2f/%.2f/%.2f look=up%.2f/right%.2f feet_jump=%.3f hold=%d/%.1f hand_error=%.3f tiles=%d hang_frames=%d", hint_peak, hint_rise, hint_after, look_up, look_right, feet_jump, hold_hops, hold_rise,
								hand_error, (int)tiles.size(), hang_frames));
}

// --- the player who climbs by eye ---

Vector3 ClimbTallWallLab::wall_normal() const {
	return world->get_global_basis().xform(Vector3(0.0, 0.0, 1.0));
}

// Looking at the wall from a viewpoint in front of it, as an eye does: rays are cast over a grid of the wall around `from`, the depth each one hits is compared
// with the wall's plane, and the cells that stand out from it (more than 10 cm) are grouped into shapes: each shape is an edge in sight, at the middle of its width
// and the height of its top. The wall's own top is one too. Nothing here knows how the wall was built, or asks the climb where an edge is.
std::vector<Vector3> ClimbTallWallLab::perceive(const Vector3 &p_from) const {
	constexpr double STEP = 0.05, LEFT = -2.2, LOW = -2.6;
	constexpr int COLS = 88, ROWS = 100;
	const Vector3 normal = wall_normal(), right = right_along(normal);
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	const Vector3 plane_point = p_from - normal * 0.22; // (a point on the wall's plane: the held edge's face is 0.22 in front of it)
	const Vector3 eye = p_from + normal * 3.5 + UP * 0.3;
	const TypedArray<RID> not_me(Array::make(player->get_rid()));
	std::vector<double> depths(COLS * ROWS, NAN); // how far in front of `plane_point` the ray hit (m), along the wall's normal
	std::vector<std::pair<int, int>> votes; // the depth (to 2 cm) most rays hit at is the wall's surface
	for (int col = 0; col < COLS; col++) {
		for (int row = 0; row < ROWS; row++) {
			const Vector3 target = plane_point + right * (LEFT + col * STEP) + UP * (LOW + row * STEP);
			const Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(eye, eye + (target - eye) * 1.6, 1, not_me));
			if (hit.is_empty()) {
				continue;
			}
			const double depth = (at(hit, "position") - plane_point).dot(normal);
			depths[col * ROWS + row] = depth;
			const int bin = (int)Math::round(depth / 0.02);
			auto vote = votes.begin();
			while (vote != votes.end() && vote->first != bin) {
				++vote;
			}
			if (vote == votes.end()) {
				votes.push_back({ bin, 1 });
			} else {
				vote->second++;
			}
		}
	}
	std::pair<int, int> most(0, -1);
	for (const auto &vote : votes) {
		if (vote.second > most.second) {
			most = vote;
		}
	}
	const double wall_depth = most.first * 0.02;
	double wall_top = -1000.0;
	std::vector<char> stands_out(COLS * ROWS, 0);
	for (int cell = 0; cell < COLS * ROWS; cell++) {
		if (Math::is_nan(depths[cell])) {
			continue;
		}
		const double over = depths[cell] - wall_depth;
		if (over > 0.1) {
			stands_out[cell] = 1;
		} else if (Math::abs(over) < 0.06 && Math::abs(LEFT + cell / ROWS * STEP) < 0.1) {
			wall_top = MAX(wall_top, p_from.y + (LOW + cell % ROWS * STEP));
		}
	}
	std::vector<Vector3> found;
	for (int first = 0; first < COLS * ROWS; first++) {
		if (!stands_out[first]) {
			continue;
		}
		std::vector<int> shape = { first }; // the cells joined to it, each taken once
		stands_out[first] = 0;
		int left_col = COLS, right_col = -1, top_row = -1;
		double front = 0.0;
		for (size_t i = 0; i < shape.size(); i++) {
			const int cell = shape[i], col = cell / ROWS, row = cell % ROWS;
			left_col = MIN(left_col, col);
			right_col = MAX(right_col, col);
			top_row = MAX(top_row, row);
			front = MAX(front, depths[cell]);
			const std::pair<bool, int> next[] = { { col + 1 < COLS, cell + ROWS }, { col > 0, cell - ROWS }, { row + 1 < ROWS, cell + 1 }, { row > 0, cell - 1 } };
			for (const auto &one : next) {
				if (one.first && stands_out[one.second]) {
					stands_out[one.second] = 0;
					shape.push_back(one.second);
				}
			}
		}
		if (shape.size() >= 8) {
			found.push_back(plane_point + normal * wall_depth + right * (LEFT + (left_col + right_col) * 0.5 * STEP) + UP * (LOW + (top_row + 0.5) * STEP) + normal * (front - wall_depth));
		}
	}
	if (wall_top > -999.0 && wall_top < p_from.y + 2.4) {
		found.push_back(plane_point + normal * wall_depth + UP * (wall_top - plane_point.y)); // (the top of the wall is an edge in sight too: straight above)
	}
	return found;
}

// The edge to go for from the one held: above within a jump and arms' reach and nearest straight up (or below); none: an edge aside from which one is in reach.
ClimbTallWallLab::Target ClimbTallWallLab::visible_target(const Vector3 &p_from, bool p_up) const {
	const Vector3 right = right_along(wall_normal());
	const double low = gaps ? (p_up ? 1.6 : -3.6) : (p_up ? 0.6 : -1.9), high = gaps ? (p_up ? 2.9 : -1.7) : (p_up ? 1.55 : -0.7);
	const double best_height = gaps ? (p_up ? 2.2 : -2.2) : (p_up ? 1.2 : -1.4);
	const std::vector<Vector3> seen = perceive(p_from);
	Target best;
	double best_score = 1e9;
	for (const Vector3 &tile : seen) {
		const double across = (tile - p_from).dot(right), up = tile.y - p_from.y;
		const double score = Math::abs(across) + Math::abs(up - best_height) * 0.3;
		if (up >= low && up <= high && Math::abs(across) <= (gaps ? 2.6 : 1.7) && score < best_score) {
			best_score = score;
			best = { true, tile, across, up };
		}
	}
	if (best.found) {
		return best;
	}
	for (const Vector3 &tile : seen) { // nothing that way from here: a person goes round the gap
		const double across = (tile - p_from).dot(right), up = tile.y - p_from.y;
		if (Math::abs(up) > 0.35 || Math::abs(across) < 0.7 || Math::abs(across) > 1.9 || Math::abs(across) >= best_score) {
			continue;
		}
		for (const Vector3 &beyond : perceive(tile)) { // (looked at from that tile)
			const double rise = beyond.y - tile.y;
			if (Math::abs((beyond - tile).dot(right)) <= 1.7 && (p_up ? rise >= 0.6 && rise <= 1.55 : rise <= -0.7 && rise >= -1.9)) {
				best_score = Math::abs(across);
				best = { true, tile, across, up };
				break;
			}
		}
	}
	return best;
}

// The hop is over: did it go the way the keys said? (The climb takes the nearest edge that way, not a particular one.)
void ClimbTallWallLab::human_landed() {
	human_landing = false;
	const Vector3 moved = at(climb->_ledge, "point") - human_from;
	const double along = moved.dot(right_along(at(climb->_ledge, "normal")));
	const bool wrong = (human_keys.y < 0.0 && moved.y < 0.3) || (human_keys.y > 0.0 && moved.y > -0.3) || (human_keys.x != 0.0 && sign(along) != sign(human_keys.x));
	human_wrong += wrong ? 1 : 0;
}

// One step of a player going up or down the wall by eye: pick a tile, hold the keys toward it (eight directions: straight, or diagonal when it is clearly to a
// side), press the action key, release the direction once the hop has started, then see which tile it landed on.
void ClimbTallWallLab::human_step(bool p_up, int p_limit, const char *p_next) {
	const double y = player->get_global_position().y;
	const bool leaping = climb->state == PlayerClimb::FREE && !climb->_leap_target.is_empty(); // (a gap leap is in the air: the catch comes)
	if (leaping || climb->state == PlayerClimb::HOP) {
		human_hops += human_waiting ? 1 : 0;
		human_waiting = false;
		set_move(Vector2()); // (the keys are let go once the hop has begun)
		return;
	}
	if (climb->state == PlayerClimb::FREE) {
		if (p_up && y > WALL_HEIGHT - 0.6 && hops_up > (gaps ? 2 : 5)) {
			set_move(Vector2());
			start("stand");
		} else {
			fail(vformat("the player let go (a key press that was not a hop) at y %.2f (last leap refused: %s)", y, climb->leap_reject));
		}
		return;
	}
	if (!hanging()) {
		return;
	}
	if (human_landing && !human_waiting) {
		human_landed();
	}
	if (!climb->ready_for_input()) {
		set_move(Vector2());
		return;
	}
	if (p_limit >= 0 && hops_down >= p_limit) {
		set_move(Vector2());
		start(p_next);
		return;
	}
	if (human_waiting) { // (the key was pressed and nothing began: a miss)
		if (++human_waited > 8) {
			human_waiting = false;
			human_landing = false;
			human_misses++;
			set_move(Vector2());
		}
		return;
	}
	if (p_up && y > WALL_HEIGHT - 2.2) { // (the last edge under the wall's top: forward alone pulls up onto it)
		set_move(Vector2(0.0, -1.0));
		if (++pull_up_frames > 600) {
			fail(vformat("hanging near the top (y %.2f) without pulling up", y));
		}
		return;
	}
	const Vector3 from = at(climb->_ledge, "point");
	const Target target = visible_target(from, p_up);
	if (!target.found) {
		set_move(Vector2());
		if (p_up) {
			fail(vformat("no tile in sight to go to from y %.2f", from.y));
		} else {
			start("drop");
		}
		return;
	}
	const bool level = Math::abs(target.up) < 0.35;
	human_from = from;
	human_keys.y = level ? 0.0 : -sign(target.up); // (forward is up)
	human_keys.x = Math::abs(target.across) > MAX(0.3 * Math::abs(target.up), 0.3) ? sign(target.across) : 0.0;
	set_move(human_keys);
	tap_key("jump");
	human_waiting = true;
	human_waited = 0;
	human_landing = true;
	(level ? detours : (p_up ? hops_up : hops_down))++; // (a sideways step on the way is a detour)
}

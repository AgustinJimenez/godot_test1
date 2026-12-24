// The shared part of the climbing labs, and the small ones: wall run, wall of holds, beam, corners, clip info (lab_climb_native.h).

#include "lab_climb_native.h"

#include "climb_clips_native.h"
#include "climb_grip_native.h"
#include "climb_probe_native.h"
#include "climb_props_native.h"
#include "foot_ik_v2_install_native.h"
#include "lab_check_native.h"
#include "player_balance_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

StaticBody3D *LabClimb::solid(const Ref<Shape3D> &p_shape, const Ref<Mesh> &p_mesh, const Vector3 &p_at, Node *p_parent) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(p_shape);
	body->add_child(shape);
	MeshInstance3D *drawn = memnew(MeshInstance3D);
	drawn->set_mesh(p_mesh);
	body->add_child(drawn);
	(p_parent != nullptr ? p_parent : this)->add_child(body);
	body->set_position(p_at);
	return body;
}

StaticBody3D *LabClimb::box(const Vector3 &p_at, const Vector3 &p_size, Node *p_parent) {
	Ref<BoxShape3D> shape;
	shape.instantiate();
	shape->set_size(p_size);
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	return solid(shape, mesh, p_at, p_parent);
}

StaticBody3D *LabClimb::round_bar(const Vector3 &p_at, double p_radius, double p_height) {
	Ref<CylinderShape3D> shape;
	shape.instantiate();
	shape->set_radius(p_radius);
	shape->set_height(p_height);
	Ref<CylinderMesh> mesh;
	mesh.instantiate();
	mesh->set_top_radius(p_radius);
	mesh->set_bottom_radius(p_radius);
	mesh->set_height(p_height);
	return solid(shape, mesh, p_at);
}

void LabClimb::light(bool p_angled) {
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	if (p_angled) {
		sun->set_rotation_degrees(Vector3(-50.0, 35.0, 0.0));
	}
	add_child(sun);
}

void LabClimb::add_player(const Vector3 &p_at) {
	add_child(player);
	player->set_global_position(p_at);
	FootIKV2InstallNative::install(player->body, player->skeleton);
	climb = PlayerClimbInstall::install(player);
}

void LabClimb::add_camera() {
	camera = memnew(Camera3D);
	add_child(camera);
	camera->make_current();
}

void LabClimb::_ready() {
	player = lab_scene<Player>("res://actors/player/player.tscn"); // (build() puts it in the tree, once the ground is there)
	build();
	if (climb.is_null()) {
		add_player(Vector3());
	}
	if (lab_flag("--video")) {
		add_camera();
	}
	task = play();
}

void LabClimb::_process(double) {
	if (camera != nullptr && lab_flag("--video")) {
		const Vector3 focus = player->get_global_position() + Vector3(0.0, 0.9, 0.0);
		camera->look_at_from_position(focus + camera_offset(), focus);
	}
}

Dictionary LabClimb::next_edge(const Dictionary &p_ledge, const Vector2 &p_direction) const {
	return ClimbProbeNative::find_next(player->get_world_3d(), p_ledge, p_direction, player->get_collision_mask(), TypedArray<RID>(Array::make(player->get_rid())));
}

double LabClimb::hold_error(const StringName &p_side) const {
	const Dictionary targets = hands()->get_targets(), wrists = hands()->get_debug_wrist();
	return targets.has(p_side) && wrists.has(p_side) ? (double)at(wrists, p_side).distance_to(at(targets, p_side)) : -1.0;
}

void LabClimb::place(const Vector3 &p_at, double p_yaw) {
	player->set_global_position(p_at);
	player->set_velocity(Vector3());
	Vector3 turn = player->get_rotation();
	turn.y = p_yaw;
	player->set_rotation(turn);
}

LabTask LabClimb::until(int p_frame, std::function<void()> p_each) {
	while (frame < p_frame) {
		co_await lab_physics_frame(this);
		frame++;
		if (p_each) {
			p_each();
		}
	}
}

LabTask LabClimb::tap(const char *p_action, int p_frames) {
	press(p_action);
	co_await until(frame + p_frames);
	release(p_action);
}

void LabClimb::expect(bool p_ok, const String &p_failure) {
	if (!p_ok) {
		failures.push_back(p_failure);
	}
}

void LabClimb::finish(const char *p_check, const String &p_numbers) {
	UtilityFunctions::print(p_check, failures.is_empty() ? " PASS " : " FAIL ", p_numbers, " ", String("; ").join(failures));
	get_tree()->quit(failures.is_empty() ? 0 : 1);
}

// --- the wall run ---

void ClimbWallRunLab::build() {
	light();
	box(Vector3(0.0, -0.2, 0.0), Vector3(80.0, 0.4, 80.0));
	box(Vector3(2.0, 4.0, -15.0), Vector3(1.0, 8.0, 40.0)); // a wall on the +x side of the lane (its face at x = 1.5)
	box(Vector3(-2.0, 4.0, -15.0), Vector3(1.0, 8.0, 40.0)); // and one on the -x side
	add_player(Vector3());
}

LabTask ClimbWallRunLab::play() {
	if (!lab_flag("--wallrun-check") && !lab_flag("--video")) {
		co_return;
	}
	struct Case {
		int side; // +1: the wall on the right
		bool kick; // kick off with the action key
	};
	PackedStringArray results;
	for (const Case &one : { Case{ 1, false }, Case{ -1, false }, Case{ 1, true } }) {
		// thrown along -z in the lane between the walls, near the wall on that side, 1.2 m up, at 6 m/s
		place(Vector3(one.side * 0.95, 1.2, 4.0));
		player->set_velocity(Vector3(0.0, 2.0, -6.0));
		const int before = climb->wall_runs_made;
		const double from = player->get_global_position().z;
		double along = 0.0;
		bool ran = false, kicked = false;
		frame = 0;
		co_await until(200, [&]() {
			press("sprint");
			move(0.0, -1.0);
			if (climb->state != PlayerClimb::WALLRUN) {
				release("jump");
				return;
			}
			ran = true;
			along = MAX(along, from - player->get_global_position().z);
			if (one.kick && !kicked && frame > 40) {
				kicked = true;
				press("jump");
			}
		});
		const int runs = climb->wall_runs_made - before;
		results.push_back(vformat("%s%s:%.1fm", one.side == 1 ? "R" : "L", one.kick ? "+kick" : "", along));
		expect(runs == 1 && along > 3.0 && ran, vformat("case side %d kick %s: %d wall runs, %.1f m along the wall (wanted 1 and 3+)", one.side, one.kick, runs, along));
		expect(!one.kick || player->get_global_position().y >= 0.0, "fell through the floor");
	}
	release("sprint");
	finish("WALLRUN_CHECK", String(" ").join(results));
}

// --- the wall of holds ---

namespace {
constexpr double HOLDS_X = 8.0, HOLDS_WALL_TOP = 6.0, HOLD_BOTTOM = 2.2, HOLD_TOP = 5.4;
const Vector2 HOLD_SPACING(0.45, 0.4); // m between holds, sideways and up
} // namespace

void ClimbWallLab::build() {
	light();
	box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0));
	box(Vector3(HOLDS_X, HOLDS_WALL_TOP * 0.5, -0.5), Vector3(8.0, HOLDS_WALL_TOP, 1.0));
	ladder = lab_flag("--ladder");
	if (ladder) {
		ClimbLadder *rungs = memnew(ClimbLadder);
		rungs->set_height(HOLD_TOP - 0.3);
		add_child(rungs);
		rungs->set_position(Vector3(HOLDS_X, 0.3, 0.0));
	} else {
		ClimbHoldWall *holds = memnew(ClimbHoldWall);
		holds->set_columns(9);
		holds->set_rows(int((HOLD_TOP - HOLD_BOTTOM) / HOLD_SPACING.y) + 1);
		holds->set_spacing(HOLD_SPACING);
		add_child(holds);
		holds->set_position(Vector3(HOLDS_X, HOLD_BOTTOM, 0.0));
	}
	add_player(Vector3(HOLDS_X, 0.05, 3.2));
	shots = lab_flag("--wall-shots");
	if (shots) {
		add_camera();
		camera->look_at_from_position(Vector3(HOLDS_X + 3.2, 3.6, 3.4), Vector3(HOLDS_X, 3.4, 0.0));
	}
}

void ClimbWallLab::_process(double p_delta) {
	LabClimb::_process(p_delta);
	if (shots && step >= 0 && step_frame % 45 == 20) {
		get_viewport()->get_texture()->get_image()->save_png(vformat("/tmp/wall_%d_%d.png", step, step_frame));
	}
}

LabTask ClimbWallLab::play() {
	if (!lab_flag("--wall-check")) {
		co_return;
	}
	struct Step {
		const char *name;
		Vector2 keys;
		double seconds;
	};
	const std::vector<Step> steps = ladder ? std::vector<Step>{ { "up", Vector2(0, -1), 2.5 }, { "down", Vector2(0, 1), 2.0 }, { "top", Vector2(0, -1), 8.0 } }
										   : std::vector<Step>{ { "up", Vector2(0, -1), 1.5 }, { "right", Vector2(1, 0), 2.5 }, { "up_left", Vector2(-1, -1), 1.5 }, { "down", Vector2(0, 1), 2.0 },
												 { "top", Vector2(0, -1), 7.0 } }; // (the last: all the way up and over the ledge)
	Dictionary moved;
	int foot_frames = 0;
	double foot_error = 0.0;
	co_await until(61);
	do {
		co_await lab_physics_frame(this);
		move(0.0, -1.0);
	} while (player->get_global_position().z >= 1.7);
	press("jump");
	for (frame = 1; frame <= 151; frame++) {
		co_await lab_physics_frame(this);
		release("jump");
		move(0.0, 0.0);
		if (climb->state == PlayerClimb::WALL) {
			break;
		}
	}
	if (climb->state == PlayerClimb::WALL) {
		for (step = 0; step < (int)steps.size() && climb->state == PlayerClimb::WALL; step++) {
			const Step &now = steps[step];
			const Vector3 from = player->get_global_position();
			const int count = int(now.seconds * 60.0);
			for (step_frame = 1; step_frame <= count; step_frame++) {
				co_await lab_physics_frame(this);
				const Dictionary wanted = hands()->get_foot_targets(), ankles = hands()->get_debug_ankle();
				const Array sides = wanted.keys();
				for (int64_t i = 0; i < sides.size() && climb->state == PlayerClimb::WALL; i++) {
					if (ankles.has(sides[i])) {
						foot_frames++;
						foot_error = MAX(foot_error, (double)at(ankles, sides[i]).distance_to(at(wanted, sides[i])));
					}
				}
				// (once over the top, stop: holding on would walk off the back of the 1 m wide top)
				player->movement_input_override = climb->state == PlayerClimb::FREE ? Vector2() : now.keys;
			}
			moved[now.name] = player->get_global_position() - from;
		}
		step = -1;
		frame = 0;
		co_await until(91, [&]() { move(0.0, 0.0); });
	} else {
		expect(false, vformat("never caught a hold (state %d, y %.2f)", climb->state, player->get_global_position().y));
	}
	const Vector3 up = at(moved, "up"), right = at(moved, "right"), up_left = at(moved, "up_left"), down = at(moved, "down");
	const double y = player->get_global_position().y;
	expect(up.y >= 1.0, vformat("climbed up only %.2f m", up.y));
	expect(right.x >= 0.8 || ladder, vformat("traversed right only %.2f m", right.x));
	expect((up_left.y >= 0.4 && up_left.x <= -0.3) || ladder, vformat("diagonal moved (%.2f, %.2f)", up_left.x, up_left.y));
	expect(down.y <= -0.8, vformat("climbed down only %.2f m", -down.y));
	expect(foot_frames >= 30, vformat("feet found a hold on only %d frames", foot_frames));
	expect(Math::abs(y - HOLDS_WALL_TOP) <= 0.1 && player->is_on_floor(), vformat("not standing on the wall top (y %.2f)", y));
	finish("WALL_CHECK", vformat("feet=%d/%.3f up=%.2f right=%.2f diag=(%.2f,%.2f) down=%.2f y=%.2f", foot_frames, foot_error, up.y, right.x, up_left.x, up_left.y, down.y, y));
}

// --- the beam ---

namespace {
constexpr double BEAM_HEIGHT = 1.0, BEAM_FROM = -1.0, BEAM_TO = -6.0; // z where the beam starts and ends
constexpr double BEAM_SLOW = 1.3, BEAM_FAST = 2.5; // m/s: at most on the beam, at least on the end platform
} // namespace

PlayerBalance *ClimbBalanceLab::balance() const {
	return Object::cast_to<PlayerBalance>((Object *)climb->balance);
}

void ClimbBalanceLab::build() {
	light();
	box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0));
	box(Vector3(0.0, BEAM_HEIGHT * 0.5, 1.5), Vector3(4.0, BEAM_HEIGHT, 5.0));
	box(Vector3(0.0, BEAM_HEIGHT * 0.5, (BEAM_FROM + BEAM_TO) * 0.5), Vector3(0.3, BEAM_HEIGHT, BEAM_FROM - BEAM_TO));
	box(Vector3(0.0, BEAM_HEIGHT * 0.5, BEAM_TO - 2.5), Vector3(4.0, BEAM_HEIGHT, 5.0));
	add_player(Vector3(0.0, BEAM_HEIGHT + 0.05, 2.5));
	shots = lab_flag("--balance-shots");
	if (shots) {
		add_camera();
		camera->look_at_from_position(Vector3(3.0, 2.2, -3.5), Vector3(0.0, 1.5, -3.5));
	}
}

void ClimbBalanceLab::_process(double p_delta) {
	LabClimb::_process(p_delta);
	if (shots && frame % 60 == 30 && player->get_global_position().z < -1.5) {
		get_viewport()->get_texture()->get_image()->save_png(vformat("/tmp/balance_%d.png", frame));
	}
}

LabTask ClimbBalanceLab::play() {
	if (lab_flag("--balance-check")) {
		co_await until(lab_flag("--beam-push") ? 59 : 60, [&]() { move(0.0, 0.0); });
		if (lab_flag("--beam-turn")) {
			co_await turn();
		} else if (lab_flag("--beam-push")) {
			co_await push();
		} else {
			co_await walk();
		}
	}
}

LabTask ClimbBalanceLab::walk() {
	double beam_speed = 0.0, end_speed = 0.0, arm_weight = 0.0, arm_spread = 0.0, lowest = INFINITY, z = 0.0;
	do {
		co_await until(frame + 1);
		move(0.0, -1.0);
		z = player->get_global_position().z;
		lowest = MIN(lowest, (double)player->get_global_position().y);
		if (z < BEAM_FROM - 1.2 && z > BEAM_TO + 0.5) { // on the beam, after the arms had time
			beam_speed = MAX(beam_speed, flat_speed());
			const Dictionary targets = hands()->get_targets();
			if (z < BEAM_FROM - 2.0 && targets.has(StringName("left"))) {
				arm_weight = MAX(arm_weight, hands()->get_weight());
				arm_spread = MAX(arm_spread, (double)at(targets, StringName("right")).distance_to(at(targets, StringName("left"))));
			}
		}
		if (z < BEAM_TO - 1.5) {
			end_speed = MAX(end_speed, flat_speed());
		}
	} while (z >= BEAM_TO - 3.0 && frame <= 1500);
	expect(lowest >= BEAM_HEIGHT - 0.2, vformat("fell off (lowest y %.2f)", lowest));
	expect(beam_speed <= BEAM_SLOW && beam_speed > 0.0, vformat("beam speed %.2f (limit %.1f)", beam_speed, BEAM_SLOW));
	expect(arm_weight >= 0.9 && arm_spread >= 1.2, vformat("arms not out (weight %.2f, spread %.2f)", arm_weight, arm_spread));
	expect(end_speed >= BEAM_FAST, vformat("end platform speed %.2f (min %.1f)", end_speed, BEAM_FAST));
	finish("BALANCE_CHECK", vformat("beam_speed=%.2f arm_weight=%.2f arm_spread=%.2f end_speed=%.2f", beam_speed, arm_weight, arm_spread, end_speed));
}

LabTask ClimbBalanceLab::push() {
	const bool quick = lab_flag("--short");
	double lowest = INFINITY, arm_step = 0.0;
	Vector3 last_left;
	const auto watch = [&]() { lowest = MIN(lowest, (double)player->get_global_position().y); };
	while (player->get_global_position().z > (BEAM_FROM + BEAM_TO) * 0.5 && frame < 599) {
		co_await until(frame + 1);
		watch();
		move(0.0, -1.0);
	}
	balance()->wobble_peak = 0.0; // (the peak that counts is the push's own, not one from walking onto the beam)
	const bool on_beam = balance()->balancing && player->get_global_position().y > BEAM_HEIGHT - 0.1;
	const int from = frame + 1;
	co_await until(from + (quick ? 18 : 90) - 1, [&]() {
		watch();
		move(1.0, 0.0); // (sideways: off the beam)
		const Dictionary targets = hands()->get_targets();
		if (targets.has(StringName("left"))) {
			const Vector3 left = at(targets, StringName("left"));
			arm_step = MAX(arm_step, last_left != Vector3() ? Math::abs((double)left.y - last_left.y) : 0.0);
			last_left = left;
		}
	});
	co_await until(from + 240, [&]() {
		watch();
		move(0.0, 0.0);
	});
	const double wobble = balance()->wobble_peak;
	const bool stayed = lowest > BEAM_HEIGHT - 0.2;
	expect(on_beam, "the push did not start on the beam");
	expect(!quick || stayed, "a short push fell");
	expect(quick || !stayed, "a held push did not fall (the commit to the drop is gone)");
	expect(wobble >= 0.5, vformat("the body did not fight for its balance (wobble peak %.2f)", wobble));
	expect(arm_step >= 0.02, vformat("the arms did not flail (biggest step %.3f m a frame)", arm_step));
	finish("BEAM_PUSH_CHECK", vformat("%s lowest_y=%.2f wobble=%.2f arm_step=%.3f wobbles=%d", quick ? "short" : "held", lowest, wobble, arm_step, balance()->wobbles_made));
}

LabTask ClimbBalanceLab::turn() {
	double lowest = INFINITY, last_yaw = 0.0, rate = 0.0, total = 0.0, drift = 0.0, speed_after = -1.0, arrived = -INFINITY;
	do { // out to the middle of the beam
		co_await until(frame + 1);
		move(0.0, -1.0);
		last_yaw = player->get_rotation().y;
		lowest = MIN(lowest, (double)player->get_global_position().y);
	} while (!(player->get_global_position().z < (BEAM_FROM + BEAM_TO) * 0.5 && balance()->balancing));
	const int from = frame;
	const Vector3 pivot = player->get_global_position();
	int turned_at = 0;
	do {
		co_await until(frame + 1);
		move(0.0, 1.0); // (back toward the start: the camera has not moved, the keys point the other way)
		const Vector3 now = player->get_global_position();
		const double yaw = player->get_rotation().y, step = Math::abs(Math::wrapf(yaw - last_yaw, -Math_PI, Math_PI));
		lowest = MIN(lowest, (double)now.y);
		last_yaw = yaw;
		if (balance()->balancing) { // (off the beam the walk's own body catch-up turns the body: that is not the pivot)
			rate = MAX(rate, step * 60.0);
			total += step;
		}
		if (balance()->turning) {
			turned_at = frame;
			drift = MAX(drift, (double)Vector2(now.x - pivot.x, now.z - pivot.z).length());
		} else if (speed_after < 0.0 && turned_at > 0) {
			speed_after = flat_speed();
		}
		arrived = MAX(arrived, (double)now.z);
		if (lab_flag("--balance-trace") && (frame - from) % 6 == 0) {
			UtilityFunctions::print("TRACE f", frame - from, " yaw ", Math::snapped(Math::rad_to_deg(yaw), 0.1), " look ", Math::snapped(Math::rad_to_deg((double)player->look_basis().get_euler().y), 0.1), " turning ",
					balance()->turning, " walk ", Math::snapped(player->walk_speed, 0.01), " speed ", Math::snapped(flat_speed(), 0.01), " z ", Math::snapped((double)now.z, 0.01), " in ", player->debug_movement_input);
		}
	} while (player->get_global_position().z <= BEAM_FROM + 0.8 && frame <= 1800);
	const double seconds = (turned_at - from) / 60.0, degrees = Math::rad_to_deg(total);
	expect(lowest >= BEAM_HEIGHT - 0.2, vformat("fell off (lowest y %.2f)", lowest));
	expect(balance()->turns_made == 1, vformat("%d pivots (wanted 1)", balance()->turns_made));
	expect(degrees >= 150.0, vformat("turned only %.0f deg", degrees));
	expect(degrees <= 260.0, vformat("turned %.0f deg for a half turn (it wobbled)", degrees));
	expect(rate <= PlayerBalance::TURN_RATE * 1.15, vformat("turn rate %.0f deg/s (limit %.0f)", Math::rad_to_deg(rate), Math::rad_to_deg(PlayerBalance::TURN_RATE)));
	expect(seconds <= 2.5, vformat("the pivot took %.1f s", seconds));
	expect(drift <= 0.6, vformat("it walked %.2f m while pivoting (it should stand)", drift));
	expect(arrived > BEAM_FROM + 0.8, vformat("it did not walk back (z %.2f)", arrived));
	finish("BEAM_TURN_CHECK", vformat("pivots=%d turn=%.0fdeg rate=%.0fdeg/s pivot=%.2fs drift=%.2fm speed_after=%.2f", balance()->turns_made, degrees, Math::rad_to_deg(rate), seconds, drift, speed_after));
}

// --- corners ---

namespace {
constexpr double RING_Y = 3.6; // the ring's top

Dictionary ledge_at(const Vector3 &p_point) {
	Dictionary ledge;
	ledge["point"] = p_point;
	ledge["normal"] = Vector3(0.0, 0.0, 1.0);
	ledge["top"] = (double)p_point.y;
	return ledge;
}
} // namespace

// The ledge the player begins on: the middle of a side of the ring, looking at the wall.
Dictionary ClimbCornerLab::start_ledge() const {
	return ledge_at(pipe ? Vector3(0.0, 3.1, 0.45) : (inside ? Vector3(-1.5, RING_Y, -2.7) : Vector3(0.0, RING_Y, 2.3)));
}

void ClimbCornerLab::build() {
	pipe = lab_flag("--pipe-check");
	inside = lab_argument("--corner") == "in";
	light(!pipe);
	box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0));
	const double thick = 0.14; // the ledge
	if (pipe) {
		box(Vector3(0.0, 4.0, -0.5), Vector3(14.0, 8.0, 1.0)); // a wall, its face at z = 0
		round_bar(Vector3(0.0, 3.0, 0.35), 0.1, 10.0)->set_rotation_degrees(Vector3(0.0, 0.0, 90.0)); // (along x, on brackets, 0.25 m off the wall)
	} else if (!inside) {
		box(Vector3(0.0, 4.0, 0.0), Vector3(4.0, 8.0, 4.0)); // the pillar
		box(Vector3(0.0, RING_Y - thick * 0.5, 0.0), Vector3(4.6, thick, 4.6)); // the ring round it (a plate 0.3 wider than the pillar)
	} else {
		for (double side : { -1.0, 1.0 }) {
			box(Vector3(0.0, 4.0, side * 3.25), Vector3(7.0, 8.0, 0.5));
			box(Vector3(side * 3.25, 4.0, 0.0), Vector3(0.5, 8.0, 7.0));
			box(Vector3(0.0, RING_Y - thick * 0.5, side * 2.85), Vector3(6.0, thick, 0.3));
			box(Vector3(side * 2.85, RING_Y - thick * 0.5, 0.0), Vector3(0.3, thick, 6.0));
		}
	}
	add_player(Vector3());
	shuffle()->set_seed(lab_argument("--seed", "11").to_int());
	climb->_ledge = start_ledge();
	player->set_global_position(climb->_hang_position());
	climb->face(Vector3(0.0, 0.0, -1.0), 1.0);
}

LabTask ClimbCornerLab::next_frame() {
	co_await until(frame + 1);
	release("jump");
	if (climb->corners_made != corners_seen) {
		corners_seen = climb->corners_made;
		UtilityFunctions::print("CORNER from ", last_ledge, " to ", climb->get__hop_to());
	}
	if (hanging()) {
		last_ledge = climb->_ledge;
	}
}

LabTask ClimbCornerLab::play() {
	co_await until(1);
	release("jump");
	if (lab_flag("--hard-catch")) {
		player->set_velocity(Vector3(0.0, -8.0, 0.0)); // (a catch out of a fall)
	}
	climb->_catch(start_ledge());
	climb->_begin_adapt(0.0, 0.2);
	while (!ready()) {
		co_await until(frame + 1);
	}
	if (pipe) {
		co_await pipe_walk();
	} else if (lab_flag("--variant-check")) {
		co_await variant();
	} else if (lab_flag("--grip-check")) {
		co_await grip();
	} else {
		co_await corners();
	}
}

LabTask ClimbCornerLab::corners() {
	while (true) {
		co_await next_frame();
		if (climb->state == PlayerClimb::FREE) {
			expect(false, vformat("the player let go at %s", player->get_global_position()));
			break;
		}
		if (ready()) {
			move(1.0, 0.0);
			press("jump");
		} else if (climb->state == PlayerClimb::HOP) {
			free_keys();
		}
		if (climb->corners_made >= 4 && ready()) {
			break;
		}
		if (frame > 7000) {
			expect(false, vformat("timed out: %d corners, %d hops, ledge %s, body %s", climb->corners_made, climb->hops_made, climb->_ledge, player->get_global_position()));
			break;
		}
	}
	expect(!lab_flag("--hard-catch") || climb->fall_catches == 1, vformat("a catch at 8 m/s did not play the fall-catch clip (%d)", climb->fall_catches));
	expect(climb->corners_made >= 4 || lab_flag("--hard-catch"), vformat("only %d corners (wanted 4)", climb->corners_made));
	finish("CORNER_CHECK", vformat("mode=%s corners=%d hops=%d y=%.2f slips=%d slip_hand_error=%.3f", inside ? "in" : "out", climb->corners_made, climb->hops_made, player->get_global_position().y, climb->slips_made, slip_error));
}

// Hanging still with a fast drain, a hand slips (and the body drops), then both let go; on the ground the grip comes back.
LabTask ClimbCornerLab::grip() {
	ClimbGripNative *store = Object::cast_to<ClimbGripNative>((Object *)climb->grip);
	climb->grip_enabled = true;
	store->set_drain_hang(0.2);
	store->set_recover(0.5);
	int waited = 0;
	while (climb->state != PlayerClimb::FREE && waited++ <= 1500) {
		co_await next_frame();
		if (climb->get__slip_age() < PlayerClimb::SLIP_TIME && hands()->get_weight() > 0.9) { // (a slip: how far the wrists are from their holds)
			for (const StringName &side : { StringName("left"), StringName("right") }) {
				if (!climb->get__regrip().has(side)) {
					slip_error = MAX(slip_error, hold_error(side));
				}
			}
		}
	}
	expect(climb->state == PlayerClimb::FREE, vformat("hanging still for %d frames never let go (grip %.2f, %d slips)", waited, store->get_grip(), climb->slips_made));
	for (waited = 0; failures.is_empty() && !player->is_on_floor(); waited++) {
		co_await next_frame();
		expect(waited < 600, "did not land");
	}
	if (failures.is_empty()) {
		co_await until(frame + 181);
		expect(climb->slips_made >= 1, "the grip ran out without a hand slipping first");
		expect(climb->grip_falls == 1, vformat("%d grip falls (wanted 1)", climb->grip_falls));
		expect(climb->slips_made == 0 || slip_error <= 0.1, vformat("in a slip the held hand was %.2f m from its hold (limit 0.10)", slip_error));
		expect(store->get_grip() >= 0.6, vformat("the grip did not come back on the ground (%.2f)", store->get_grip()));
	}
	finish("CORNER_CHECK", vformat("mode=%s corners=%d hops=%d y=%.2f slips=%d slip_hand_error=%.3f", inside ? "in" : "out", climb->corners_made, climb->hops_made, player->get_global_position().y, climb->slips_made, slip_error));
}

LabTask ClimbCornerLab::pipe_walk() {
	const double from = player->get_global_position().x;
	const Dictionary found = ClimbProbeNative::find(player->get_world_3d(), Vector3(0.0, 1.0, 1.2), Vector3(0.0, 0.0, -1.0), player->get_collision_mask(), TypedArray<RID>(Array::make(player->get_rid())));
	expect(!found.is_empty(), "the pipe was not found as an edge from below");
	expect(found.is_empty() || Math::abs((double)found["top"] - 3.1) <= 0.08, vformat("the pipe's top read %.2f (3.10)", found.get("top", 0.0)));
	for (int i = 1; i <= 900; i++) {
		co_await next_frame();
		move(ready() ? 1.0 : 0.0, 0.0);
		if (ready() && i % 30 == 0) {
			press("jump");
		}
		if (climb->state == PlayerClimb::FREE && i > 60) {
			expect(false, vformat("the player let go of the pipe at x %.2f", player->get_global_position().x));
			break;
		}
	}
	const double along = player->get_global_position().x - from;
	expect(along >= 1.5 || !hanging(), vformat("hopped only %.2f m along the pipe", along));
	finish("PIPE_CHECK", vformat("along=%.2f hops=%d", along, climb->hops_made));
}

// The timer of the idle hang variants is brought forward: a variant clip plays and the hands stay on the ledge.
LabTask ClimbCornerLab::variant() {
	double worst = 0.0;
	for (int i = 1; i <= 420; i++) {
		co_await next_frame();
		if (i == 5) {
			climb->_variant_next = climb->_time + 0.2;
		}
		if (!climb->_variant_clip.is_empty() && climb->_time < climb->_variant_until && hands()->get_weight() > 0.9) {
			worst = MAX(worst, MAX(hold_error("left"), hold_error("right")));
		}
	}
	expect(climb->hang_variants_played >= 1, "no hang variant played in 7 s of idle hanging");
	expect(worst <= 0.1, vformat("a hang variant pulled a hand %.2f m off its hold (limit 0.10)", worst));
	finish("VARIANT_CHECK", vformat("played=%d hand_error=%.3f", climb->hang_variants_played, worst));
}

// --- what the clips do ---

LabTask ClimbClipInfo::play() {
	co_await until(20);
	const Ref<AnimationLibrary> library = player->body->anim_player->get_animation_library("moves");
	const Ref<Animation> idle = library->get_animation("unarmed_idle");
	UtilityFunctions::print("CLIP idle hips track ", ClimbClips::hips_track(idle), " tracks ", idle->get_track_count(), " first path ", idle->track_get_path(0), " ", idle->track_get_path(1));
	UtilityFunctions::print("CLIP clips_ok ", climb->clips_ok, " library has ", library->has_animation(ClimbClips::grab()));
	if (lab_flag("--list")) {
		PackedStringArray names;
		const TypedArray<StringName> list = library->get_animation_list();
		for (int64_t i = 0; i < list.size(); i++) {
			names.push_back(vformat("%s(%.2f)", list[i], library->get_animation(list[i])->get_length()));
		}
		UtilityFunctions::print("CLIPLIST ", String(", ").join(names));
	}
	const String only = lab_argument("--file");
	const PackedStringArray files = String(only.is_empty() ? String("hanging_idle,jumping_to_hanging,freehang_climb,idle_to_braced_hang") : only).split(",");
	for (const String &file : files) {
		const Ref<Animation> clip = ClimbClips::retarget(ClimbClips::dir() + file + String(".fbx"), player->skeleton, player->body->_target_humanoid_map, false);
		if (clip.is_null()) {
			UtilityFunctions::print("CLIP ", file, " not loaded");
			continue;
		}
		const int hips = ClimbClips::hips_track(clip), count = clip->track_get_key_count(hips);
		for (int track = 0; track < 3; track++) {
			UtilityFunctions::print("  track ", track, " ", clip->track_get_path(track), " type ", clip->track_get_type(track));
		}
		UtilityFunctions::print("CLIP ", file, " length ", Math::snapped((double)clip->get_length(), 0.01), " s, tracks ", clip->get_track_count(), ", hips keys ", count);
		for (int key : { 0, count / 4, count / 2, count * 3 / 4, count - 1 }) {
			UtilityFunctions::print("  t=", Math::snapped(clip->track_get_key_time(hips, key), 0.01), " hips ", Vector3(clip->track_get_key_value(hips, key)).snapped(Vector3(0.001, 0.001, 0.001)));
		}
		for (String bone : { "mixamorig_LeftHand", "mixamorig_RightHand", "mixamorig_LeftFoot", "mixamorig_RightFoot" }) {
			int found = -1;
			for (int track = 0; track < clip->get_track_count(); track++) {
				if (String(clip->track_get_path(track)).ends_with(":" + bone) && clip->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
					found = track;
				}
			}
			UtilityFunctions::print("   ", bone, " rotation track ", found);
		}
	}
	static const std::pair<const char *, double> ENDS[] = { { "climb_up", 1.0 }, { "climb_down", 0.0 }, { "climb_hang_idle", 0.0 }, { "climb_hang_grab", 1.0 } };
	for (const auto &end : ENDS) { // each clip's start or end against the idle, the worst bones first
		const Ref<Animation> clip = library->get_animation(end.first);
		const double time = clip->get_length() * end.second;
		std::vector<std::pair<double, String>> off;
		for (int track = 0; track < clip->get_track_count(); track++) {
			const int other = clip->track_get_type(track) == Animation::TYPE_ROTATION_3D ? idle->find_track(clip->track_get_path(track), Animation::TYPE_ROTATION_3D) : -1;
			if (other >= 0) {
				off.push_back({ lab_degrees_between(clip->rotation_track_interpolate(track, time), idle->rotation_track_interpolate(other, 0.0)), String(clip->track_get_path(track)).get_slice(":", 1).trim_prefix("mixamorig_") });
			}
		}
		std::stable_sort(off.begin(), off.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
		Array worst;
		for (size_t i = 0; i < MIN((size_t)8, off.size()); i++) {
			worst.append(Array::make(off[i].first, off[i].second));
		}
		UtilityFunctions::print("CLIP ", end.first, " at ", Math::snapped(time, 0.01), " vs idle: ", worst);
	}
	get_tree()->quit();
}

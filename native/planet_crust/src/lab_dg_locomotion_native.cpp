#include "lab_dg_locomotion_native.h"

#include "lab_stage_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/capsule_mesh.hpp>
#include <godot_cpp/classes/kinematic_collision3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>

using namespace godot;

namespace {
// What can be tuned. The walk, jog and sprint come from the constructor at 0x140833d70, and the floor and step values from the defaults at 0x14279041E; the rest is chosen by feel (the README tells which is which).
constexpr double WALK_SPEED = 3.0, JOG_SPEED = 3.75, SPRINT_SPEED = 7.5, CROUCH_SPEED = 1.35; // m/s
constexpr double STRAFE_SCALE = 0.82, BACKWARD_SCALE = 0.68;
constexpr double ACCELERATE_TIME = 0.34, DECELERATE_TIME = 0.24; // s from rest to the target speed, and back
constexpr double AIR_CONTROL = 0.25;
constexpr double TURN_RATE = 480.0; // degrees a second, while it moves
constexpr double JUMP_VELOCITY = 4.2;

constexpr double TURN_ENTER = 55.0; // degrees off that make it turn before it walks
constexpr double TURN_EARLY_OUT = 6.0; // degrees left that end a turn
constexpr double TURN_IN_PLACE_RATE = 300.0; // degrees a second
constexpr double TURN_WINDUP = 0.09, TURN_SETTLE = 0.10; // s
constexpr double TURN_MIN_HOLD = 0.16; // s before letting go can end it

constexpr double DEADZONE = 0.18; // of the input
constexpr double IDLE_SPEED = 0.30; // m/s
constexpr double MOVE_TO_TURN_SPEED = 1.2; // m/s under which going back is a turn in place
constexpr double MOVE_TO_TURN_ANGLE = 100.0; // degrees

constexpr double STAND_HEIGHT = 1.80, CROUCH_HEIGHT = 1.10, RADIUS = 0.34; // m
constexpr double CROUCH_TIME = 0.12; // s

constexpr double FLOOR_ANGLE = 44.765083; // degrees: WalkableFloorAngle
constexpr double FLOOR_SNAP = 0.40; // m: PerchAdditionalHeight
constexpr double MAX_STEP = 0.45; // m: MaxStepHeight
constexpr double STICK_GRACE = 0.15; // s after it last stood in which the sweep may still hold it down: without a limit it would cut the end of every real fall
} // namespace

// --- the states ---

String DGLocomotionMachine::name() const {
	const char *names[] = { "Idle", "Move", "Turn", "Air" };
	return names[state];
}

void DGLocomotionMachine::tick(double p_delta) {
	if (!on_floor) {
		state = AIR;
		return;
	}
	if (state == TURN) {
		turn_elapsed += p_delta;
		if (turn_elapsed >= turn_duration || can_early_out_any_turn_in_progress()) {
			state = input_magnitude > DEADZONE ? MOVE : IDLE;
		}
	} else if (state == MOVE) {
		if (wants_to_transition_move_to_turn()) {
			begin_turn();
		} else if (wants_to_transition_move_to_idle()) {
			state = IDLE;
		}
	} else if (wants_to_transition_idle_to_turn()) { // idle, or just landed
		begin_turn();
	} else {
		state = wants_to_transition_idle_to_move() ? MOVE : IDLE;
	}
}

bool DGLocomotionMachine::wants_to_transition_idle_to_move() const {
	return input_magnitude > DEADZONE && Math::abs(angle_to_input) < TURN_ENTER;
}

bool DGLocomotionMachine::wants_to_transition_idle_to_turn() const {
	return input_magnitude > DEADZONE * 1.5 && Math::abs(angle_to_input) >= TURN_ENTER;
}

bool DGLocomotionMachine::wants_to_transition_move_to_idle() const {
	return input_magnitude < DEADZONE && planar_speed < IDLE_SPEED;
}

bool DGLocomotionMachine::wants_to_transition_move_to_turn() const {
	return input_magnitude > DEADZONE * 1.5 && planar_speed < MOVE_TO_TURN_SPEED && Math::abs(angle_to_input) >= MOVE_TO_TURN_ANGLE;
}

// Letting go may end a turn, but not so soon that a tap makes the state flicker.
bool DGLocomotionMachine::can_early_out_any_turn_in_progress() const {
	return turn_elapsed >= TURN_MIN_HOLD && (input_magnitude < DEADZONE || Math::abs(turn_yaw - turned) < Math::deg_to_rad(TURN_EARLY_OUT));
}

void DGLocomotionMachine::begin_turn() {
	turn_angle = angle_to_input;
	turn_yaw = Math::deg_to_rad(turn_angle);
	turned = 0.0;
	turn_elapsed = 0.0;
	turn_duration = TURN_WINDUP + Math::abs(turn_angle) / TURN_IN_PLACE_RATE + TURN_SETTLE;
	state = TURN;
}

double DGLocomotionMachine::yaw_step() {
	const double time = MAX(0.001, turn_duration - TURN_WINDUP - TURN_SETTLE);
	const double target = turn_yaw * Math::smoothstep(0.0, 1.0, CLAMP((turn_elapsed - TURN_WINDUP) / time, 0.0, 1.0));
	const double step = target - turned;
	turned = target;
	return step;
}

// --- the body ---

void DGLocomotionBody::_ready() {
	height = STAND_HEIGHT;
	capsule.instantiate();
	capsule->set_radius(RADIUS);
	capsule->set_height(STAND_HEIGHT);
	collision = memnew(CollisionShape3D);
	collision->set_shape(capsule);
	collision->set_position(Vector3(0.0, STAND_HEIGHT * 0.5, 0.0));
	add_child(collision);
	set_collision_layer(2);
	set_collision_mask(1);
	set_floor_max_angle(Math::deg_to_rad(FLOOR_ANGLE));
	set_floor_snap_length(FLOOR_SNAP);
	set_floor_stop_on_slope_enabled(true);
	set_floor_constant_speed_enabled(true); // (UE4 does not slow down on slopes)

	stand_in = memnew(Node3D);
	add_child(stand_in);
	Ref<CapsuleMesh> shape;
	shape.instantiate();
	shape->set_radius(RADIUS);
	shape->set_height(STAND_HEIGHT);
	lab_mesh(stand_in, shape, Vector3(0.0, STAND_HEIGHT * 0.5, 0.0), lab_paint(Color(0.36, 0.52, 0.78)));
	lab_box_mesh(stand_in, Vector3(0.22, 0.16, 0.34), Vector3(0.0, STAND_HEIGHT * 0.78, -RADIUS - 0.12), lab_paint(Color(0.95, 0.75, 0.25)));
}

void DGLocomotionBody::set_move_input(const Vector3 &p_direction, double p_magnitude) {
	const Vector3 flat(p_direction.x, 0.0, p_direction.z);
	if (flat.length() > 0.001) {
		move_direction = flat.normalized();
	}
	move_magnitude = CLAMP(p_magnitude, 0.0, 1.0);
	if (move_magnitude <= DEADZONE) {
		move_direction = Vector3();
	}
}

double DGLocomotionBody::get_planar_speed() const {
	return Vector2(get_velocity().x, get_velocity().z).length();
}

double DGLocomotionBody::get_slope() const {
	const Vector3 flat(get_velocity().x, 0.0, get_velocity().z);
	if (!is_grounded() || flat.length() < 0.05) {
		return 0.0;
	}
	return -Math::rad_to_deg(Math::asin(CLAMP((double)get_floor_normal().dot(flat.normalized()), -1.0, 1.0))); // (uphill the floor's normal leans back)
}

void DGLocomotionBody::_physics_process(double p_delta) {
	tick_posture(p_delta);
	machine.on_floor = is_grounded();
	machine.input_magnitude = move_magnitude;
	machine.planar_speed = get_planar_speed();
	machine.angle_to_input = Math::rad_to_deg(angle_to_input());
	machine.tick(p_delta);
	tick_facing(p_delta);
	tick_velocity(p_delta);
	tick_air(p_delta);
	try_step_up();
	move_and_slide();
	stick_to_floor(p_delta);
	speed_ratio = Math::move_toward(speed_ratio, CLAMP(get_planar_speed() / SPRINT_SPEED, 0.0, 1.0), p_delta * 6.0);
}

void DGLocomotionBody::tick_posture(double p_delta) {
	height = Math::move_toward(height, wants_crouch ? CROUCH_HEIGHT : STAND_HEIGHT, (STAND_HEIGHT - CROUCH_HEIGHT) / CROUCH_TIME * p_delta);
	capsule->set_height(height);
	collision->set_position(Vector3(0.0, height * 0.5, 0.0));
	stand_in->set_scale(Vector3(1.0, height / STAND_HEIGHT, 1.0));
}

void DGLocomotionBody::tick_facing(double p_delta) {
	if (machine.state == DGLocomotionMachine::TURN) {
		facing_yaw = Math::wrapf(facing_yaw + machine.yaw_step(), -Math_PI, Math_PI);
	} else if (machine.state == DGLocomotionMachine::MOVE) {
		const double error = angle_to_input();
		if (Math::abs(error) >= 0.001 && forward().dot(move_direction) >= -0.2) { // (it does not spin round to go back)
			const double scale = CLAMP(1.0 - Math::abs(error) / Math_PI * 0.55, 0.45, 1.0); // BendCharacterMovementTurnRateScaleVsStrafeAngleCurve: slower the further it has to turn
			const double most = Math::deg_to_rad(TURN_RATE) * scale * p_delta;
			facing_yaw = Math::wrapf(facing_yaw + CLAMP(error, -most, most), -Math_PI, Math_PI);
		}
	}
	set_rotation(Vector3(0.0, facing_yaw, 0.0));
}

void DGLocomotionBody::tick_velocity(double p_delta) {
	const Vector3 velocity = get_velocity();
	const Vector3 planar(velocity.x, 0.0, velocity.z);
	const bool in_air = !is_grounded();
	Vector3 target;
	if (machine.state != DGLocomotionMachine::TURN && move_magnitude > DEADZONE && !in_air) {
		target = move_direction * (target_speed() * move_magnitude);
	}
	const double time = in_air ? ACCELERATE_TIME / AIR_CONTROL : target == Vector3() ? DECELERATE_TIME : ACCELERATE_TIME;
	const double acceleration = target.length() > 0.01 ? target.length() / time : MAX(0.01, planar.length() / time);
	const Vector3 now = planar.move_toward(target, acceleration * p_delta);
	set_velocity(Vector3(now.x, velocity.y, now.z));
}

void DGLocomotionBody::tick_air(double p_delta) {
	Vector3 velocity = get_velocity();
	if (is_grounded()) {
		velocity.y = jump_wanted ? JUMP_VELOCITY : velocity.y;
	} else {
		velocity.y -= (double)ProjectSettings::get_singleton()->get_setting("physics/3d/default_gravity") * p_delta;
	}
	jump_wanted = false;
	set_velocity(velocity);
}

// UE4's step-up, which CharacterBody3D does not have: without it a 20 cm stair is a wall. It goes up only when what stops it is steeper than a floor may be, the same move is free from MAX_STEP above, and there is
// something to stand on there; then it rises by just the step's height, and move_and_slide carries it on.
void DGLocomotionBody::try_step_up() {
	const Vector3 motion = Vector3(get_velocity().x, 0.0, get_velocity().z) * get_physics_process_delta_time();
	if (!is_grounded() || motion.length_squared() < 1.0e-8) {
		return;
	}
	const Vector3 up = get_up_direction(), lift = up * MAX_STEP;
	const Transform3D here = get_global_transform();
	Ref<KinematicCollision3D> hit;
	hit.instantiate();
	if (!test_move(here, motion, hit) || hit->get_normal().dot(up) > Math::cos(get_floor_max_angle()) - 0.01) {
		return;
	}
	const Transform3D raised = here.translated(lift);
	if (test_move(raised, motion) || test_move(here, lift) || !test_move(raised.translated(motion), -lift, hit)) {
		return; // a wall, no room to rise, or nothing there
	}
	const double rise = hit->get_position().dot(up) - get_global_position().dot(up); // (the body's origin is at its feet)
	if (rise <= 0.001 || rise > MAX_STEP + 0.001) {
		return;
	}
	set_global_position(get_global_position() + up * (rise + 0.001));
	set_velocity(Vector3(get_velocity().x, MAX(0.0, get_velocity().y), get_velocity().z));
}

// Godot snaps to the floor only on the first frame without one, and this capsule's round base can roll off a stair's nose with no contact on that frame: the step would be a fall. UE4 sweeps down instead.
void DGLocomotionBody::stick_to_floor(double p_delta) {
	stuck_to_floor = false;
	if (is_on_floor()) {
		stick_time_left = STICK_GRACE;
		return;
	}
	stick_time_left = MAX(0.0, stick_time_left - p_delta);
	Ref<KinematicCollision3D> hit;
	hit.instantiate();
	if (stick_time_left <= 0.0 || get_velocity().y > 0.01 || !test_move(get_global_transform(), Vector3(0.0, -FLOOR_SNAP, 0.0), hit) || hit->get_normal().dot(get_up_direction()) < Math::cos(get_floor_max_angle()) - 0.01) {
		return;
	}
	const Vector3 at = get_global_position();
	const double drop = at.y - hit->get_position().y; // (0 counts too: after a sweep the capsule lies on the floor, and move_and_slide needs a frame to see it)
	if (drop > 0.0) {
		set_global_position(at - Vector3(0.0, MIN(drop, FLOOR_SNAP), 0.0));
	}
	set_velocity(Vector3(get_velocity().x, 0.0, get_velocity().z));
	stuck_to_floor = true;
}

double DGLocomotionBody::target_speed() const {
	if (wants_crouch) {
		return CROUCH_SPEED;
	}
	const double ahead = forward().dot(move_direction);
	const double speed = wants_sprint && ahead > 0.55 ? SPRINT_SPEED : move_magnitude < 0.55 ? WALK_SPEED : JOG_SPEED;
	return speed * (ahead < -0.35 ? BACKWARD_SCALE : Math::abs(ahead) < 0.55 ? STRAFE_SCALE : 1.0);
}

double DGLocomotionBody::angle_to_input() const {
	return move_direction.length() < 0.001 ? 0.0 : Math::wrapf(Math::atan2((double)-move_direction.x, (double)-move_direction.z) - facing_yaw, -Math_PI, Math_PI);
}

Vector3 DGLocomotionBody::forward() const {
	return Vector3(-Math::sin(facing_yaw), 0.0, -Math::cos(facing_yaw));
}

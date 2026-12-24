#include "lab_als_native.h"

#include "humanoid_retargeter_native.h"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_shape_query_parameters3d.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/world3d.hpp>

using namespace godot;
using namespace als;

namespace {
constexpr double CROUCH_WALK_SPEED = 1.5, CROUCH_RUN_SPEED = 2.0, CROUCH_SPRINT_SPEED = 3.0; // m/s: ALS's
constexpr double ALS_CLIP_WALK = 1.5, ALS_CLIP_RUN = 3.5, ALS_CLIP_SPRINT = 6.0, ALS_CLIP_CROUCH = 1.5; // m/s the clips were made for
constexpr double ALS_PLAY_RATE_MAX = 3.0;
constexpr double ACCELERATION = 12.0, DECELERATION = 16.0;
constexpr double STANCE_BLEND_SPEED = 6.0, SPRINT_BLEND_SPEED = 8.0; // a second
constexpr double STEP_HEIGHT = 0.3; // m: CharacterBody3D does not climb steps by itself
constexpr int AIRBORNE_FRAMES = 12; // off the floor before the animation takes it for a fall: a step of a stair is a frame or two

// turning
constexpr double ROTATION_SPEED = 10.0; // stands for ALS's RotationRateCurve, which is an asset
constexpr double ALS_VELOCITY_TURN = 800.0, ALS_LOOKING_TURN = 500.0; // degrees a second of the first stage
constexpr double ALS_AIM_RATE = 300.0, ALS_AIM_RATE_TIMES = 3.0; // a camera turned this fast makes the body turn this much faster
constexpr double ALS_MOVING_SPEED = 1.5; // m/s over which it turns with no input too
constexpr double ALS_TURN_ANGLE = 45.0, ALS_TURN_AIM_RATE = 50.0, ALS_TURN_LONGEST_DELAY = 0.75; // a turn in place: degrees off, the camera slower than this, and s of wait at 180 degrees (none at 45)
constexpr double ALS_TURN_180 = 130.0; // degrees from which the 180 degree clip is used

// in the air
constexpr double LAND_HEAVY_SPEED = 5.0; // m/s: over what a jump lands with
constexpr double ALS_LEAN_SPEED = 3.5; // m/s of a whole lean
constexpr double ALS_LEAN_INTERP = 4.0;
constexpr double LEAN_DEGREES = 15.0; // (ALS blends to clips of leaning; here the whole character is tilted)
constexpr double ALS_JUMP_RATE_MIN = 1.2, ALS_JUMP_RATE_MAX = 1.5, ALS_JUMP_RATE_SPEED = 6.0;

// the mantle
constexpr double ALS_TRACE_RADIUS = 0.3, ALS_TRACE_PAD = 0.01; // m
constexpr double ALS_INTO_LEDGE = 0.15; // m past the wall the way down is looked for
constexpr double ALS_LIFT = 0.02; // m over the ground the capsule is tried at
constexpr double ALS_HIGH_LEDGE = 1.25; // m from which it is the clip of 2 m
constexpr double ALS_BLEND_IN = 0.2; // s from the pose it came with

struct MantleType { // FALSMantleAsset
	const char *clip, *state;
	double back, below; // m from the ledge to where the clip begins
	double low, high, start; // m of the ledges it is for, and s into it that the lowest begins
	double rate;
};
const MantleType LOW = { "mantle_low", "MantleLow", 0.65, 1.0, 0.5, 1.0, 0.5, 1.0 }, HIGH = { "mantle_high", "MantleHigh", 0.65, 2.0, 1.25, 2.0, 0.6, 1.2 };

struct CameraMode { // ALS_PlayerCameraBehavior's curves
	Vector3 offset; // right, up, ahead
	Vector3 lag; // the same
	double up_standing, up_crouched; // (which of ALS's two is the crouched one is a guess: the higher, as the pivot is lower then)
};
const CameraMode CAMERAS[] = { { Vector3(0.0, 0.20, -3.25), Vector3(5.0, 15.0, 5.0), 0.30, 0.50 }, { Vector3(0.70, 0.35, -2.80), Vector3(8.0, 15.0, 8.0), 0.25, 0.40 } };

double mapped(double p_value, double p_from, double p_to, double p_out_from, double p_out_to) {
	return Math::remap(CLAMP(p_value, MIN(p_from, p_to), MAX(p_from, p_to)), p_from, p_to, p_out_from, p_out_to);
}

double toward(double p_from, double p_to, double p_speed, double p_delta) { // UE's FInterpTo
	return p_from + (p_to - p_from) * CLAMP(p_delta * p_speed, 0.0, 1.0);
}

bool held(const char *p_action) {
	return Input::get_singleton()->is_action_pressed(p_action);
}
} // namespace

// --- the skeleton's modifiers ---

void AlsSpineTwist::_process_modification_with_delta(double) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || body == nullptr || Math::is_zero_approx(twist_yaw)) {
		return;
	}
	const std::pair<const char *, double> spine[] = { { "Spine", 0.25 }, { "Spine1", 0.50 }, { "Spine2", 0.75 } };
	Transform3D poses[3]; // (all read before one is written: each share is of the whole, not on top of the parent's)
	int bones[3];
	for (int i = 0; i < 3; i++) {
		bones[i] = body->bone(skeleton, spine[i].first);
		poses[i] = bones[i] >= 0 ? skeleton->get_bone_global_pose(bones[i]) : Transform3D();
	}
	for (int i = 0; i < 3; i++) {
		if (bones[i] >= 0) {
			skeleton->set_bone_global_pose(bones[i], Transform3D(Basis(Vector3(0, 1, 0), twist_yaw * spine[i].second) * poses[i].basis, poses[i].origin));
		}
	}
}

void AlsMantleHands::_process_modification_with_delta(double) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || body == nullptr || weight <= 0.0) {
		return;
	}
	const Vector3 wanted = skeleton->get_global_transform().affine_inverse().xform(target);
	for (const String &side : { String("Left"), String("Right") }) {
		const int arm = body->bone(skeleton, side + String("Arm")), forearm = body->bone(skeleton, side + String("ForeArm")), hand = body->bone(skeleton, side + String("Hand"));
		if (arm < 0 || forearm < 0 || hand < 0) {
			continue;
		}
		const auto rest = [&](int p_bone) { return skeleton->get_bone_global_rest(p_bone).origin; };
		const double upper = rest(arm).distance_to(rest(forearm)), lower = rest(forearm).distance_to(rest(hand));
		const Vector3 shoulder = skeleton->get_bone_global_pose(arm).origin, elbow = skeleton->get_bone_global_pose(forearm).origin;
		// The hands take hold as the ledge comes within reach: pinned from the start, the arms were stretched at a place too far away, and the hands ended up further from it than with no IK.
		const double reach = upper + lower, near = CLAMP(1.0 - (shoulder.distance_to(wanted) - reach) / (reach * 0.5), 0.0, 1.0);
		if (weight * near <= 0.001) {
			continue;
		}
		const Dictionary solved = HumanoidRetargeter::_solve_two_bone_ik(shoulder, upper, lower, wanted, elbow); // (bent the way the clip bends it)
		const Vector3 wrist = skeleton->get_bone_global_pose(hand).origin;
		aim(skeleton, arm, elbow, solved["elbow"], weight * near);
		aim(skeleton, forearm, wrist, solved["wrist"], weight * near);
	}
}

// Turns a bone so that its child, now at p_child, goes towards p_wanted.
void AlsMantleHands::aim(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_child, const Vector3 &p_wanted, double p_weight) const {
	const Transform3D pose = p_skeleton->get_bone_global_pose(p_bone);
	const int parent = p_skeleton->get_bone_parent(p_bone);
	const Basis over = parent >= 0 ? p_skeleton->get_bone_global_pose(parent).basis : Basis();
	const Basis swing = HumanoidRetargeter::_swing_between((p_child - pose.origin).normalized(), (p_wanted - pose.origin).normalized());
	const Quaternion turned = (over.inverse() * (swing * pose.basis)).get_rotation_quaternion();
	p_skeleton->set_bone_pose_rotation(p_bone, p_skeleton->get_bone_pose_rotation(p_bone).slerp(turned, p_weight));
}

// --- small things ---

AnimationNodeStateMachinePlayback *AlsLocomotionPrototype::playback() const {
	return Object::cast_to<AnimationNodeStateMachinePlayback>((Object *)tree->get("parameters/playback"));
}

double AlsLocomotionPrototype::clip_length(const String &p_clip) const {
	return player->get_animation("clips/" + p_clip)->get_length();
}

void AlsLocomotionPrototype::set_yaw(double p_yaw) {
	const Vector3 now = facing->get_rotation();
	facing->set_rotation(Vector3(now.x, p_yaw, now.z));
}

void AlsLocomotionPrototype::_unhandled_input(const Ref<InputEvent> &p_event) {
	Input *input = Input::get_singleton();
	const bool captured = input->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> key = p_event;
	if (motion.is_valid() && captured) {
		pivot->rotate_y(-motion->get_relative().x * 0.003);
		camera_pitch = CLAMP(camera_pitch - motion->get_relative().y * 0.003, -Math_PI / 3.0, Math_PI / 3.0);
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		if (key->get_keycode() == KEY_ESCAPE) {
			input->set_mouse_mode(captured ? Input::MOUSE_MODE_VISIBLE : Input::MOUSE_MODE_CAPTURED);
		} else if (key->get_keycode() == KEY_G) {
			rotation_mode = rotation_mode == VELOCITY_DIRECTION ? LOOKING_DIRECTION : VELOCITY_DIRECTION;
			show_mode();
		}
	}
}

// --- every frame ---

void AlsLocomotionPrototype::_physics_process(double p_delta) {
	if (body == nullptr) {
		return;
	}
	if (mantling) { // the whole body is led up, with no gravity and no collision
		update_mantle(p_delta);
		return;
	}
	Input *input = Input::get_singleton();
	Vector3 velocity = body->get_velocity();
	if (!body->is_on_floor()) {
		velocity.y -= GRAVITY * p_delta;
		body->set_velocity(velocity);
		fall_speed = velocity.y; // (kept: once it lands, move_and_slide has already made it 0)
		if (input->is_action_just_pressed("jump")) {
			try_start_mantle(false);
		}
	} else if (input->is_action_just_pressed("als_prototype_crouch")) {
		set_crouching(!crouching);
	} else if (input->is_action_just_pressed("jump")) {
		set_crouching(false);
		if (!crouching && !try_start_mantle(true)) {
			body->set_velocity(Vector3(velocity.x, JUMP_VELOCITY, velocity.z));
			set_jump_play_rate();
		}
	}
	walk(p_delta);
}

void AlsLocomotionPrototype::walk(double p_delta) {
	Input *input = Input::get_singleton();
	const Vector2 wanted = Vector2(input->get_axis("move_left", "move_right"), input->get_axis("move_forward", "move_back")).limit_length(1.0);
	const double camera_yaw = pivot->get_rotation().y;
	aim_yaw_rate = camera_yaw_known ? Math::abs(Math::rad_to_deg(Math::wrapf(camera_yaw - last_camera_yaw, -Math_PI, Math_PI))) / p_delta : 0.0;
	last_camera_yaw = camera_yaw;
	camera_yaw_known = true;

	const double speed = held("sprint") ? (crouching ? CROUCH_SPRINT_SPEED : SPRINT_SPEED) : held("als_prototype_walk") ? (crouching ? CROUCH_WALK_SPEED : WALK_SPEED) : (crouching ? CROUCH_RUN_SPEED : RUN_SPEED);
	const Vector3 way = Basis(Vector3(0, 1, 0), camera_yaw).xform(Vector3(wanted.x, 0.0, wanted.y)); // (by the camera, in both rotation modes)
	const bool asked = way.length() > 0.01;
	const Vector3 now = body->get_velocity();
	const Vector3 planar = Vector3(now.x, 0.0, now.z).move_toward(way * speed, (asked ? ACCELERATION : DECELERATION) * p_delta);
	body->set_velocity(Vector3(planar.x, now.y, planar.z));
	update_air_lean(p_delta);
	if (asked && (turning || landing)) { // moving ends a turn or a landing at once
		turning = landing = false;
		playback()->travel("Grounded");
	}
	update_facing(p_delta, asked || planar.length() > ALS_MOVING_SPEED, planar);
	step_up(p_delta);
	body->move_and_slide();
	update_animation(p_delta);
	update_blends(p_delta, planar);
	update_camera(p_delta); // (last: it reads where the body and its head ended up)
}

// Moving, the body turns all the time: to where the camera looks, or to where it goes (sprinting, always that). Standing, ALS only turns in place, and only in Looking Direction; here in both, or the camera could leave
// the body behind for good.
void AlsLocomotionPrototype::update_facing(double p_delta, bool p_moving, const Vector3 &p_velocity) {
	if (turning) {
		update_turn_in_place(p_delta);
	} else if (p_moving) {
		const bool looking = rotation_mode == LOOKING_DIRECTION, along = !looking || (held("sprint") && p_velocity.length() > 0.1);
		turn_check_time = looking ? 0.0 : turn_check_time;
		smooth_character_rotation(along ? Math::atan2((double)-p_velocity.x, (double)-p_velocity.z) : pivot->get_rotation().y, along ? ALS_VELOCITY_TURN : ALS_LOOKING_TURN, p_delta);
	} else if (body->is_on_floor()) {
		check_turn_in_place(p_delta);
	}
}

// ALSBaseCharacter's SmoothCharacterRotation, in two stages: a target goes to the wanted yaw at a constant speed, and the body follows the target by a share of what is left.
void AlsLocomotionPrototype::smooth_character_rotation(double p_yaw, double p_speed, double p_delta) {
	rotation_target_yaw += Math::move_toward(0.0, (double)Math::wrapf(p_yaw - rotation_target_yaw, -Math_PI, Math_PI), Math::deg_to_rad(p_speed) * p_delta);
	const double times = mapped(aim_yaw_rate, 0.0, ALS_AIM_RATE, 1.0, ALS_AIM_RATE_TIMES);
	set_yaw(Math::lerp_angle(yaw(), rotation_target_yaw, 1.0 - Math::exp(-ROTATION_SPEED * times * p_delta)));
}

// TurnInPlaceCheck: the camera has to stay away for a while, the longer the further it is, and a camera turning fast starts nothing.
void AlsLocomotionPrototype::check_turn_in_place(double p_delta) {
	const double off = Math::abs(Math::rad_to_deg(Math::wrapf(pivot->get_rotation().y - yaw(), -Math_PI, Math_PI)));
	if (off <= ALS_TURN_ANGLE || aim_yaw_rate >= ALS_TURN_AIM_RATE) {
		turn_check_time = 0.0;
		return;
	}
	turn_check_time += p_delta;
	if (turn_check_time > mapped(off, ALS_TURN_ANGLE, 180.0, 0.0, ALS_TURN_LONGEST_DELAY)) {
		turn_check_time = 0.0;
		start_turn_in_place();
	}
}

void AlsLocomotionPrototype::start_turn_in_place() {
	const double off = Math::rad_to_deg(Math::wrapf(pivot->get_rotation().y - yaw(), -Math_PI, Math_PI));
	const double angle = Math::abs(off) >= ALS_TURN_180 ? 180.0 : 90.0;
	const String kind = String(off > 0.0 ? "R" : "L") + String::num_int64((int64_t)angle);
	turning = true;
	turn_start_yaw = yaw();
	turn_yaw = Math::deg_to_rad(off > 0.0 ? angle : -angle);
	turn_time = 0.0;
	turn_length = clip_length("turn_" + kind.to_lower());
	playback()->travel("Turn" + kind);
}

// The yaw is turned here, over the length of the clip, not read from the clip's hips.
void AlsLocomotionPrototype::update_turn_in_place(double p_delta) {
	turn_time += p_delta;
	set_yaw(turn_start_yaw + turn_yaw * MIN(turn_time / turn_length, 1.0));
	if (turn_time >= turn_length) {
		turning = false;
		playback()->travel("Grounded");
	}
}

// If the way is blocked, but not from a step's height higher, it is a step: up. The floor snap settles it.
void AlsLocomotionPrototype::step_up(double p_delta) {
	const Vector3 planar(body->get_velocity().x, 0.0, body->get_velocity().z), lift(0.0, STEP_HEIGHT, 0.0);
	const Transform3D here = body->get_global_transform();
	if (body->is_on_floor() && planar.length() >= 0.1 && body->test_move(here, planar * p_delta) && !body->test_move(here.translated(lift), planar * p_delta)) {
		body->set_global_position(body->get_global_position() + lift);
	}
}

void AlsLocomotionPrototype::update_animation(double p_delta) {
	const bool on_floor = body->is_on_floor();
	if (!animation_started) { // (the tree's playback lives only from its first frame on)
		playback()->start(on_floor ? "Grounded" : "Airborne");
		animation_started = true;
		seems_airborne = !on_floor;
	} else {
		airborne_frames = on_floor ? 0 : airborne_frames + 1;
		if (seems_airborne && on_floor) {
			const String clip = Math::abs(fall_speed) >= LAND_HEAVY_SPEED ? "land_heavy" : "land_light";
			turning = seems_airborne = false;
			landing = true;
			land_time = 0.0;
			land_length = clip_length(clip);
			land_node->set_animation("clips/" + clip);
			playback()->travel("Landing");
		} else if (!seems_airborne && airborne_frames >= AIRBORNE_FRAMES) {
			turning = false;
			seems_airborne = true;
			playback()->travel("Airborne");
		}
	}
	if (landing) {
		land_time += p_delta;
		if (land_time >= land_length) {
			landing = false;
			playback()->travel("Grounded");
		}
	}
}

void AlsLocomotionPrototype::update_blends(double p_delta, const Vector3 &p_velocity) {
	const auto set = [this](const char *p_name, const Variant &p_value) { tree->set(String("parameters/") + p_name, p_value); };
	const Vector3 local = facing->get_transform().basis.inverse().xform(p_velocity);
	const Vector2 at(local.x, -local.z);
	set("Grounded/StandBlend/blend_position", at.limit_length(RUN_SPEED)); // (outside its outer ring a blend finds no clip: a sprint stays on the ring of the run and plays faster)
	set("Grounded/CrouchBlend/blend_position", at.limit_length(CROUCH_RUN_SPEED));
	const double speed = p_velocity.length();
	const double clip = crouching ? ALS_CLIP_CROUCH : held("sprint") ? ALS_CLIP_SPRINT : held("als_prototype_walk") ? ALS_CLIP_WALK : ALS_CLIP_RUN; // CalculateStandingPlayRate
	set("Grounded/GroundTimeScale/scale", speed < 0.1 ? 1.0 : CLAMP(speed / clip, 0.0, ALS_PLAY_RATE_MAX));
	sprint_blend = Math::move_toward(sprint_blend, held("sprint") && !crouching && speed > RUN_SPEED * 0.5 ? 1.0 : 0.0, SPRINT_BLEND_SPEED * p_delta);
	stance_blend = Math::move_toward(stance_blend, crouching ? 1.0 : 0.0, STANCE_BLEND_SPEED * p_delta);
	set("Grounded/SprintBlend/blend_amount", sprint_blend);
	set("Grounded/StanceBlend/blend_amount", stance_blend);
	set("Airborne/AirBlend/blend_position", CLAMP((double)body->get_velocity().y, -AIR_BLEND_SPEED, AIR_BLEND_SPEED));
}

// --- crouch, jump, fall ---

void AlsLocomotionPrototype::set_crouching(bool p_crouching) {
	if (p_crouching == crouching || (!p_crouching && !capsule_has_room(body->get_global_position()))) {
		return;
	}
	crouching = p_crouching;
	const double height = crouching ? CROUCH_HEIGHT : CAPSULE_HEIGHT;
	capsule->set_height(height);
	collision->set_position(Vector3(0.0, height * 0.5, 0.0)); // (from the feet up)
	show_mode();
}

// OnJumped's JumpPlayRate: by the speed it jumped with.
void AlsLocomotionPrototype::set_jump_play_rate() {
	const Vector3 now = body->get_velocity();
	tree->set("parameters/Airborne/JumpTimeScale/scale", mapped(Vector2(now.x, now.z).length(), 0.0, ALS_JUMP_RATE_SPEED, ALS_JUMP_RATE_MIN, ALS_JUMP_RATE_MAX));
}

// CalculateAirLeanAmount: it leans with its speed, by the curve of the fall; and comes upright as the ground gets near (ALS blends to a pose of recovery there, which there is no clip for).
void AlsLocomotionPrototype::update_air_lean(double p_delta) {
	double right = 0.0, ahead = 0.0;
	land_prediction = 0.0;
	if (!body->is_on_floor()) {
		const Vector3 now = body->get_velocity(), local = facing->get_transform().basis.inverse().xform(Vector3(now.x, 0.0, now.z) / ALS_LEAN_SPEED);
		const double share = lean_curve->sample(now.y);
		right = local.x * share;
		ahead = -local.z * share;
		land_prediction = calculate_land_prediction();
	}
	lean_right = toward(lean_right, right, ALS_LEAN_INTERP, p_delta);
	lean_ahead = toward(lean_ahead, ahead, ALS_LEAN_INTERP, p_delta);
	const double most = Math::deg_to_rad(LEAN_DEGREES) * (1.0 - land_prediction);
	facing->set_rotation(Vector3(lean_ahead * most, yaw(), -lean_right * most));
}

// CalculateLandPrediction: how near the ground is, 0..1, from a trace as long as the fall is fast (0.5 m at rest, 20 m at 40 m/s).
double AlsLocomotionPrototype::calculate_land_prediction() const {
	const double falling = body->get_velocity().y;
	if (falling >= -2.0) {
		return 0.0;
	}
	Ref<CapsuleShape3D> shape;
	shape.instantiate();
	shape->set_radius(CAPSULE_RADIUS);
	shape->set_height(CAPSULE_HEIGHT);
	Ref<PhysicsShapeQueryParameters3D> query;
	query.instantiate();
	query->set_shape(shape);
	query->set_transform(Transform3D(Basis(), body->get_global_position() + Vector3(0.0, CAPSULE_HEIGHT * 0.5, 0.0)));
	query->set_motion(Vector3(0.0, -mapped(falling, 0.0, -40.0, 0.5, 20.0), 0.0));
	query->set_exclude({ body->get_rid() });
	const PackedRealArray share = body->get_world_3d()->get_direct_space_state()->cast_motion(query);
	return share.size() < 2 || share[0] >= 1.0 ? 0.0 : (double)land_curve->sample(share[0]);
}

// --- the mantle ---

// CapsuleHasRoomCheck: a sphere swept down through the standing capsule's volume. (Godot's cast_motion says nothing of what the sphere is inside of from the start, which ALS checks too: asked for apart.)
bool AlsLocomotionPrototype::capsule_has_room(const Vector3 &p_feet) const {
	const double reach = CAPSULE_HEIGHT * 0.5 - CAPSULE_RADIUS;
	Ref<SphereShape3D> sphere;
	sphere.instantiate();
	sphere->set_radius(CAPSULE_RADIUS);
	Ref<PhysicsShapeQueryParameters3D> query;
	query.instantiate();
	query->set_shape(sphere);
	query->set_transform(Transform3D(Basis(), p_feet + Vector3(0.0, CAPSULE_HEIGHT * 0.5 + ALS_LIFT + reach, 0.0)));
	query->set_exclude({ body->get_rid() });
	PhysicsDirectSpaceState3D *space = body->get_world_3d()->get_direct_space_state();
	if (!space->intersect_shape(query, 1).is_empty()) {
		return false;
	}
	query->set_motion(Vector3(0.0, -2.0 * reach, 0.0));
	const PackedRealArray share = space->cast_motion(query);
	return !share.is_empty() && share[0] >= 1.0;
}

AlsLocomotionPrototype::Hit AlsLocomotionPrototype::probe(const Ref<Shape3D> &p_shape, const Vector3 &p_from, const Vector3 &p_to) const {
	Ref<PhysicsShapeQueryParameters3D> query;
	query.instantiate();
	query->set_shape(p_shape);
	query->set_transform(Transform3D(Basis(), p_from));
	query->set_motion(p_to - p_from);
	query->set_exclude({ body->get_rid() });
	PhysicsDirectSpaceState3D *space = body->get_world_3d()->get_direct_space_state();
	const PackedRealArray share = space->cast_motion(query);
	if (share.size() < 2 || share[0] >= 1.0) {
		return Hit();
	}
	query->set_transform(Transform3D(Basis(), p_from + (p_to - p_from) * share[1])); // (at the first share it does not touch yet)
	query->set_motion(Vector3());
	const Dictionary rest = space->get_rest_info(query);
	return rest.is_empty() ? Hit() : Hit{ true, rest["point"], rest["normal"] };
}

// ALSMantleComponent: a wall within reach, a top to it at a height it can climb, and room to stand there. Standing it reaches higher and further (2.5 and 0.75 m) than caught in a jump (1.5 and 0.7 m).
bool AlsLocomotionPrototype::try_start_mantle(bool p_grounded) {
	const double least = 0.5, most = p_grounded ? 2.5 : 1.5, reach = p_grounded ? 0.75 : 0.7;
	const Vector3 ahead = -facing->get_transform().basis.get_column(2), feet = body->get_global_position(), base = feet + Vector3(0.0, ALS_LIFT, 0.0);
	Ref<CapsuleShape3D> tall; // the whole band of heights at once
	tall.instantiate();
	tall->set_height(2.0 * ALS_TRACE_PAD + most - least);
	tall->set_radius(ALS_TRACE_RADIUS);
	const Vector3 from = base - ahead * ALS_TRACE_RADIUS + Vector3(0.0, (most + least) * 0.5, 0.0);
	const Hit wall = probe(tall, from, from + ahead * reach);
	if (!wall.found || wall.normal.y > Math::cos(body->get_floor_max_angle())) { // (what it could walk up is no wall)
		return false;
	}
	Ref<SphereShape3D> sphere;
	sphere.instantiate();
	sphere->set_radius(ALS_TRACE_RADIUS);
	const Vector3 low = Vector3(wall.at.x, base.y, wall.at.z) - wall.normal * ALS_INTO_LEDGE;
	const Hit top = probe(sphere, low + Vector3(0.0, most + ALS_TRACE_RADIUS + ALS_TRACE_PAD, 0.0), low);
	const double height = top.at.y - feet.y;
	if (!top.found || height < least || height > most || !capsule_has_room(top.at)) {
		return false;
	}

	const bool high = height > ALS_HIGH_LEDGE;
	const MantleType &type = high ? HIGH : LOW;
	mantling = true;
	mantle_hands->weight = 0.0;
	body->set_velocity(Vector3());
	mantle_curves = high ? &mantle_high : &mantle_low;
	mantle_from = feet;
	mantle_to = top.at;
	mantle_clip_from = top.at - ahead * type.back - Vector3(0.0, type.below, 0.0);
	mantle_start = mapped(height, type.low, type.high, type.start, 0.0); // (a lower ledge begins further into the climb. ALS starts the clip there too; here the clip starts at 0: seeking it as the state begins had no effect)
	mantle_rate = type.rate;
	mantle_time = 0.0;
	mantle_length = MIN(clip_length(type.clip), mantle_curves->length - mantle_start) / type.rate;
	mantle_from_yaw = yaw();
	mantle_to_yaw = Math::atan2((double)-ahead.x, (double)-ahead.z);
	tree->set(vformat("parameters/%s/PlayRate/scale", type.state), type.rate);
	playback()->travel(type.state);
	return true;
}

// MantleUpdate: from where it stood towards where the clip begins (along and up at their own times), and from there on to the ledge.
void AlsLocomotionPrototype::update_mantle(double p_delta) {
	mantle_time += p_delta;
	const double at = MIN(mantle_start + mantle_time * mantle_rate, mantle_curves->length);
	const double position = mantle_curves->position->sample(at), along = mantle_curves->along->sample(at), up = mantle_curves->up->sample(at), in = MIN(mantle_time / ALS_BLEND_IN, 1.0);
	Vector3 led = mantle_from.lerp(mantle_clip_from, along);
	led.y = Math::lerp((double)mantle_from.y, (double)mantle_clip_from.y, up);
	body->set_global_position(mantle_from.lerp(led.lerp(mantle_to, position), in));
	set_yaw(Math::lerp_angle(mantle_from_yaw, mantle_to_yaw, Math::smoothstep(0.0, 1.0, MIN(mantle_time / mantle_length * 3.0, 1.0))));
	mantle_hands->target = mantle_to;
	mantle_hands->weight = MAX(along, up) * (1.0 - position) * in; // (they let go as the body comes onto the ledge)
	if (mantle_time >= mantle_length) {
		mantling = false;
		mantle_hands->weight = 0.0;
		body->set_velocity(Vector3());
		body->move_and_slide(); // (so that is_on_floor() is true in the next frame)
		playback()->travel("Grounded");
	}
}

// --- the camera: ALSPlayerCameraManager's CustomCameraBehavior ---

// The middle between the head and the feet. (So it goes down with a crouch by itself.)
Vector3 AlsLocomotionPrototype::third_person_pivot_target() const {
	const Vector3 feet = body->get_global_position();
	const int head = facing->bone(skeleton, "Head");
	return ((head >= 0 ? skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(head).origin) : feet + Vector3(0.0, CAPSULE_HEIGHT, 0.0)) + feet) * 0.5;
}

void AlsLocomotionPrototype::update_camera(double p_delta) {
	const CameraMode &mode = CAMERAS[rotation_mode];
	const Vector3 wanted = third_person_pivot_target();
	if (!camera_started) {
		smoothed_pivot = wanted;
		camera_lag_yaw = pivot->get_rotation().y;
		camera_lag_pitch = camera_pitch;
		camera_started = true;
	}
	const double turn = CLAMP(p_delta * 20.0, 0.0, 1.0);
	camera_lag_yaw = Math::lerp_angle(camera_lag_yaw, (double)pivot->get_rotation().y, turn);
	camera_lag_pitch = Math::lerp_angle(camera_lag_pitch, camera_pitch, turn);
	const Basis level(Vector3(0, 1, 0), camera_lag_yaw); // (the lag is along the camera's yaw only: looking up or down does not change it)
	const Vector3 now = level.inverse().xform(smoothed_pivot), to = level.inverse().xform(wanted);
	smoothed_pivot = level.xform(Vector3(toward(now.x, to.x, mode.lag.x, p_delta), toward(now.y, to.y, mode.lag.y, p_delta), toward(now.z, to.z, mode.lag.z, p_delta)));
	const Vector3 origin = smoothed_pivot + Vector3(0.0, crouching ? mode.up_crouched : mode.up_standing, 0.0);
	const Vector3 angles(camera_lag_pitch, camera_lag_yaw, 0.0);
	Vector3 away = Basis::from_euler(angles).xform(Vector3(mode.offset.x, mode.offset.y, -mode.offset.z));

	Ref<SphereShape3D> sphere; // pulled in by what is in between (ALS looks from a socket at the shoulder, which this rig does not have)
	sphere.instantiate();
	sphere->set_radius(0.15);
	Ref<PhysicsShapeQueryParameters3D> query;
	query.instantiate();
	query->set_shape(sphere);
	query->set_transform(Transform3D(Basis(), origin));
	query->set_motion(away);
	query->set_exclude({ body->get_rid() });
	const PackedRealArray share = body->get_world_3d()->get_direct_space_state()->cast_motion(query);
	if (share.size() >= 2) {
		away *= share[0];
	}
	camera->set_global_position(origin + away);
	camera->set_global_rotation(angles);
}

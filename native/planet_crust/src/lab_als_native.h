#pragma once

// The ALS locomotion prototype (tests/manual/als_locomotion_prototype/als_locomotion_prototype.tscn; the story and the sources of the numbers are in AGENT_TASKS/016): Advanced Locomotion System's third-person walk
// on the Y Bot, by itself, without the game's player. Grounded blend of walk, run, sprint and crouch, turn in place, jump, lean in the air, landing, mantle, and ALS's lagging camera.
//   WASD move, Shift sprint, Alt walk, Ctrl crouch, Space jump or mantle, G the rotation mode (the body looks where the camera looks, or where it goes), Escape lets go of the mouse
// Lengths are in metres (ALS has centimetres). The numbers named ALS_ are the ones of ALS itself, read from its source or its assets; the others are this prototype's.
//
// The check: tests/automated/als_locomotion_prototype/locomotion_test.tscn, headless with --fixed-fps 60. Every part starts with a new scene, so that one failure does not make others.

#include "foot_ik_modifier_native.h"
#include "lab_check_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_node_animation.hpp>
#include <godot_cpp/classes/animation_node_state_machine_playback.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/animation_tree.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/curve.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>

namespace godot {

// The node that turns, and what the foot IK takes for a PlayerBody: it has the character, its AnimationPlayer and its bone names, and none of the set-up of the real one.
class AlsBodyFacade : public PlayerBody {
	GDCLASS(AlsBodyFacade, PlayerBody)

protected:
	static void _bind_methods() {}

public:
	void _ready() override {}
	int bone(const Skeleton3D *p_skeleton, const StringName &p_role) const { return p_skeleton->find_bone(resolve_bone_name(p_role)); }
};

// ALS's spine rotation: the torso turns towards the camera over planted feet, a quarter of the angle at each of the three spine bones (so 0.25, 0.5 and 0.75 of it in all: ALS leaves the rest).
// It is not used. In ALS an animation curve (Enable_SpineRotation) lets it in where there is no aim offset, and the retargeted clips have no curves: driven all the time, the torso swung after the camera with no limit.
class AlsSpineTwist : public SkeletonModifier3D {
	GDCLASS(AlsSpineTwist, SkeletonModifier3D)

protected:
	static void _bind_methods() {}

public:
	const AlsBodyFacade *body = nullptr;
	double twist_yaw = 0.0; // radians from where the body looks to where the camera does

	void _process_modification_with_delta(double p_delta) override;
};

// Both hands on the ledge while it mantles. ALS has none (its clip was made for the one skeleton); on the Y Bot the hands drift off the edge half way up.
class AlsMantleHands : public SkeletonModifier3D {
	GDCLASS(AlsMantleHands, SkeletonModifier3D)

	void aim(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_child, const Vector3 &p_wanted, double p_weight) const;

protected:
	static void _bind_methods() {}

public:
	const AlsBodyFacade *body = nullptr;
	Vector3 target; // in the world
	double weight = 0.0; // 0 the clip, 1 on the target

	void _process_modification_with_delta(double p_delta) override;
};

class AlsLocomotionPrototype : public Node3D {
	GDCLASS(AlsLocomotionPrototype, Node3D)

	friend class AlsLocomotionCheck;

	enum RotationMode { VELOCITY_DIRECTION, LOOKING_DIRECTION };

	struct Hit {
		bool found = false;
		Vector3 at, normal;
	};

	// ALS's PositionCorrectionCurve of a mantle, by the seconds into it: how far it is on the ledge itself, and along and up to where the clip begins.
	struct MantleCurves {
		Ref<Curve> position, along, up;
		double length = 1.0; // s
	};

	CharacterBody3D *body = nullptr;
	CollisionShape3D *collision = nullptr;
	Ref<CapsuleShape3D> capsule;
	AlsBodyFacade *facing = nullptr;
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	AnimationTree *tree = nullptr;
	FootIKV2Modifier *foot_ik = nullptr;
	AlsSpineTwist *spine_twist = nullptr;
	AlsMantleHands *mantle_hands = nullptr;
	Label *mode_label = nullptr;

	Node3D *pivot = nullptr; // its yaw and `camera_pitch` are where the player looks; the camera follows in the world, late
	Camera3D *camera = nullptr;
	double camera_pitch = 0.0, camera_lag_yaw = 0.0, camera_lag_pitch = 0.0;
	Vector3 smoothed_pivot;
	bool camera_started = false;

	RotationMode rotation_mode = LOOKING_DIRECTION; // (ALS_CharacterBP's default)
	double rotation_target_yaw = 0.0;
	double aim_yaw_rate = 0.0, last_camera_yaw = 0.0; // degrees a second
	bool camera_yaw_known = false;

	bool animation_started = false, seems_airborne = false;
	int airborne_frames = 0;
	bool crouching = false;
	double stance_blend = 0.0, sprint_blend = 0.0;

	bool turning = false;
	double turn_check_time = 0.0, turn_start_yaw = 0.0, turn_yaw = 0.0, turn_time = 0.0, turn_length = 0.0;

	bool landing = false;
	double land_time = 0.0, land_length = 0.0, fall_speed = 0.0;
	Ref<AnimationNodeAnimation> land_node;
	double lean_right = 0.0, lean_ahead = 0.0, land_prediction = 0.0;
	Ref<Curve> lean_curve, land_curve;

	bool mantling = false;
	MantleCurves mantle_low, mantle_high;
	const MantleCurves *mantle_curves = nullptr;
	Vector3 mantle_from, mantle_to, mantle_clip_from;
	double mantle_time = 0.0, mantle_length = 0.0, mantle_from_yaw = 0.0, mantle_to_yaw = 0.0, mantle_start = 0.0, mantle_rate = 1.0;

	void make_curves();
	void add_actions();
	void build_terrain();
	void build_player();
	void build_clips();
	void build_tree();
	void show_mode();

	AnimationNodeStateMachinePlayback *playback() const;
	double clip_length(const String &p_clip) const;
	double yaw() const { return facing->get_rotation().y; }
	void set_yaw(double p_yaw);

	void walk(double p_delta);
	void update_facing(double p_delta, bool p_moving, const Vector3 &p_velocity);
	void smooth_character_rotation(double p_yaw, double p_speed, double p_delta);
	void check_turn_in_place(double p_delta);
	void start_turn_in_place();
	void update_turn_in_place(double p_delta);
	void step_up(double p_delta);
	void update_animation(double p_delta);
	void update_blends(double p_delta, const Vector3 &p_velocity);
	void set_crouching(bool p_crouching);
	void set_jump_play_rate();
	void update_air_lean(double p_delta);
	double calculate_land_prediction() const;

	bool capsule_has_room(const Vector3 &p_feet) const;
	Hit probe(const Ref<Shape3D> &p_shape, const Vector3 &p_from, const Vector3 &p_to) const;
	bool try_start_mantle(bool p_grounded);
	void update_mantle(double p_delta);

	Vector3 third_person_pivot_target() const;
	void update_camera(double p_delta);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

class AlsLocomotionCheck : public LabCheck {
	GDCLASS(AlsLocomotionCheck, LabCheck)

	struct MantleRun {
		Vector3 end, target, middle; // where it was after 30% of the time
	};

	AlsLocomotionPrototype *lab = nullptr;
	int section_failures = 0;

	void report(const String &p_label, bool p_ok, const String &p_detail);
	LabTask open(String p_title); // a new scene, the body standing at the start
	LabTask close();
	LabTask drive(double p_speed, int p_frames = 5);
	double converge(double p_aim_rate);
	LabTask stand_at_ledge(double p_x, double p_z);
	LabValue<bool> mantles(double p_x, double p_z, bool p_grounded);
	LabValue<MantleRun> full_mantle(double p_x);
	double twist_of(const StringName &p_role, double p_degrees);
	double head_height() const;
	double tree_value(const String &p_name) const { return lab->tree->get("parameters/" + p_name); }
	double blend_length() const { return Vector2(lab->tree->get("parameters/Grounded/StandBlend/blend_position")).length(); }

	LabTask check_rotation();
	LabTask check_mantle();
	LabTask check_mantle_hands();
	LabTask check_spine();
	LabTask check_camera();
	LabTask check_crouch();
	LabTask check_gaits();
	LabTask check_air_blend();
	LabTask check_jump();

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// What both the prototype and its check use.
namespace als {
constexpr double CAPSULE_RADIUS = 0.35, CAPSULE_HEIGHT = 1.8, CROUCH_HEIGHT = 1.2; // m
constexpr double WALK_SPEED = 1.75, RUN_SPEED = 3.75, SPRINT_SPEED = 6.5; // m/s: ALS's
constexpr double JUMP_VELOCITY = 4.2, GRAVITY = 9.8;
constexpr double AIR_BLEND_SPEED = 1.4; // m/s up or down that are all jump or all fall: well under the jump's own speed, so that the top of the arc is a blend
} // namespace als

} // namespace godot

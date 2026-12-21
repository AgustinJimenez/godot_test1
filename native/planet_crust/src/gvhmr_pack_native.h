#pragma once

// Native ports of the GVHMR / motion matching GDScript stack: RetargetSmplx (role map), SmplxJsonSource (SMPL-X json -> skeleton + animation),
// HandPresets (constant finger poses), GvhmrPack (the clip catalog, retargeted at run time) and MotionMatchingController (pose-search locomotion).

#include "humanoid_retargeter_native.h"
#include "pose_search_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

class RetargetSmplx : public RefCounted {
	GDCLASS(RetargetSmplx, RefCounted)

protected:
	static void _bind_methods();

public:
	// The role map of an SMPL-X skeleton (a GVHMR clip).
	static Dictionary role_map();
};

class SmplxJsonSource : public RefCounted {
	GDCLASS(SmplxJsonSource, RefCounted)

protected:
	static void _bind_methods();

public:
	// Returns {"skeleton": Skeleton3D, "animation": Animation, "fps": float}; the skeleton is named "Skeleton3D".
	static Dictionary load_clip(const String &p_path);
};

class HandPresets : public RefCounted {
	GDCLASS(HandPresets, RefCounted)

protected:
	static void _bind_methods();

public:
	static int apply(const Ref<Animation> &p_animation, Skeleton3D *p_skeleton, const Dictionary &p_humanoid_map, const String &p_preset);
	static Quaternion _curl_turn(Skeleton3D *p_skeleton, int p_bone, int p_tip, int p_hand, double p_angle);
	static double _distance(Skeleton3D *p_skeleton, int p_bone, int p_tip, int p_hand, const Quaternion &p_turn);
	static Transform3D _global(Skeleton3D *p_skeleton, int p_index);
	static void _set_constant(const Ref<Animation> &p_animation, Skeleton3D *p_skeleton, int p_bone, const Quaternion &p_rotation);
};

class GvhmrPack : public RefCounted {
	GDCLASS(GvhmrPack, RefCounted)

protected:
	static void _bind_methods();

public:
	static String dir();
	static Array catalog();
	static String source_path(const Dictionary &p_entry);
	static Dictionary options_of(const Dictionary &p_entry);
	static int add_to(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const PackedStringArray &p_ratings = PackedStringArray({ "ok", "usable" }));
	static int add_named(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const Array &p_names);
	static Ref<Animation> retarget(const String &p_source_json, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const Dictionary &p_options);
};

class MotionMatchingController : public RefCounted {
	GDCLASS(MotionMatchingController, RefCounted)

public:
	Ref<PoseSearchDatabase> database;
	Ref<MotionMatcher> matcher;
	ObjectID skeleton_id;
	Vector2 position; // world x, z of the body
	double yaw = 0.0;
	Vector2 velocity; // world velocity of the body, root motion plus what the game added
	String state = "ground"; // ground | action | hang
	String action_name;
	String clip_name;
	double heading_goal = 0.0;
	bool last_switched = false;

	double _action_time_left = 0.0;
	bool _action_pending = false;
	String _after_action = "ground";
	double _drive = 0.0;
	double _vel_halflife = 0.08;
	double _yaw_halflife = 0.2;

protected:
	static void _bind_methods();

public:
	static String db_manifest();
	Ref<PoseSearchDatabase> get_database() const { return database; }
	Ref<MotionMatcher> get_matcher() const { return matcher; }
	Skeleton3D *get_skeleton() const;
	Vector2 get_position() const { return position; }
	void set_position(const Vector2 &p_value) { position = p_value; }
	double get_yaw() const { return yaw; }
	void set_yaw(double p_value) { yaw = p_value; }
	Vector2 get_velocity() const { return velocity; }
	void set_velocity(const Vector2 &p_value) { velocity = p_value; }
	String get_state() const { return state; }
	String get_action_name() const { return action_name; }
	String get_clip_name() const { return clip_name; }
	double get_heading_goal() const { return heading_goal; }
	bool get_last_switched() const { return last_switched; }

	bool setup(Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const String &p_manifest_path = String());
	void place(const Vector2 &p_position, double p_yaw);
	bool is_busy() const { return state == "action"; }
	Dictionary update(double p_delta, const Dictionary &p_input);
	Dictionary follow(double p_delta, const Vector2 &p_world_velocity, const Vector2 &p_wanted_velocity, double p_facing_yaw, bool p_crouch, bool p_write_pose = true);
	void _start_action(const String &p_action);
};

} // namespace godot

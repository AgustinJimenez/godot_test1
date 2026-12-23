#pragma once

// PlayerRagdoll in native code (it was GDScript): a human ragdoll for the player skeleton (PhysicalBoneSimulator3D + PhysicalBone3D, 6DOF joints).
// Built so it moves like a body, not a doll: every joint has the range of the human joint (a knee bends one way to ~140 degrees, an elbow one way to ~145, a neck turns a little),
// the limbs are damped, and the bodies are light-to-heavy like a person. The joints also have a soft spring towards a curled, fetal-like rest pose, so a body that stops moving
// settles curled up on its side instead of lying in a T.
//
// Joint frame of every bone (found from the rest pose, so it does not depend on how the rig's bones are oriented):
//   y = the bone's own direction (towards its child), the TWIST axis;
//   x = y x flex_target: a rotation about x moves the bone towards flex_target (flexion), positive = flexion;
//   z = x x y: the other bend; positive moves the bone towards swing_target (flipped per side from the geometry).
// Limits are in degrees [lower, upper] on x (flex), y (twist), z (swing).

#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/physical_bone_simulator3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <string>
#include <vector>

namespace godot {

class PlayerRagdoll : public RefCounted {
	GDCLASS(PlayerRagdoll, RefCounted)

public:
	struct BoneSpec {
		const char *bone;
		const char *child; // nullptr: the bone has no child to point at (see `length`)
		double length; // used when there is no child
		double radius;
		double mass;
		bool root;
		const char *flex; // "fwd" forward, "back" backward, "up", "out" away from the body's middle, "side" is symmetric
		const char *swing;
		double x[2], y[2], z[2];
		double fetal[3];
		double k;
	};

private:
	// What the rig knows of one bone with a joint (the old `rig[bone]` dictionary).
	struct RigEntry {
		String bone;
		const BoneSpec *spec = nullptr;
		Basis joint_basis;
		double z_sign = 1.0;
		Transform3D rest_pose;
		double inertia = 0.0;
		double axial = 0.0;
		double length = 0.0;
		double twist_neutral = 0.0;
	};
	struct Hold {
		uint64_t joint_id = 0;
		double left = 0.0;
		String hand;
	};
	struct IkEntry {
		bool has_target = false;
		Vector3 target;
		Vector3 angles = Vector3(40.0f, 0.0f, 30.0f); // upper flex, upper swing, elbow flex found for the target
		double error = 0.0;
	};

	Skeleton3D *skeleton = nullptr;
	PhysicalBoneSimulator3D *simulator = nullptr;
	Dictionary bodies; // bone name -> PhysicalBone3D
	std::vector<RigEntry> rig_entries;
	Dictionary final_pose; // bone index -> Transform3D (skeleton space) AFTER the modifiers
	double curl_strength = 0.6;
	double curl_pose_strength = 0.45;
	double curl_pose_strength_neck = 0.9;
	int grabs = 0;
	std::vector<Hold> _holds;
	bool reach_enabled = true;
	IkEntry _ik[2]; // 0 = left, 1 = right
	int floor_catches = 0;
	double _brace = 0.0;
	String _lead = "l";
	double guard_strength = 1.0;
	Vector3 _reflex; // the fall in the body's frame: x forward (+) / backward (-), y towards its right (+) / left (-), z how hard (0..1)
	Vector3 _facing = Vector3(0.0f, 0.0f, -1.0f);
	double _gate = 1.0;
	bool limp = false;
	bool _limits_eased = false;
	double _limp_for = 0.0;
	double _landed_for = 0.0;
	double _start_pelvis_y = 0.0;
	bool _active = false;
	int _pending_frames = 0;
	Vector3 _pending_velocity;
	Vector3 _pending_impulse;
	void _apply_blow(const Vector3 &p_impulse);
	Dictionary _posed; // bone -> Vector3(flex, twist, swing) deg
	bool _rebuilt = false;
	std::vector<uint64_t> _exceptions;
	Dictionary _start_angles;
	std::vector<uint64_t> _held_modifiers;
	double _time_active = 0.0;
	Dictionary _names; // role -> the skeleton's bone name
	Dictionary _roles; // and back

	RigEntry *_rig_entry(const String &p_bone);
	const RigEntry *_rig_entry(const String &p_bone) const;
	void _map_names();
	String _skeleton_name(const String &p_role) const;
	int _bone(const String &p_role) const;
	String _role_of_bone(int p_bone_index) const;
	double _guard_weight() const;
	void _update_reflex(double p_delta);
	void _update_reach(double p_delta);
	double _leg_weight() const;
	double _height_above_ground(const Vector3 &p_point) const;
	Vector3 _reflex_leg_pose(const String &p_bone) const;
	void _reach_floor(PhysicalBone3D *p_chest, const Vector3 &p_direction, const TypedArray<RID> &p_excluded, double p_delta);
	static Basis _joint_rotation(double p_flex, double p_swing, double p_z_sign);
	Vector3 _hand_at(const String &p_side, double p_upper_flex, double p_upper_swing, double p_elbow) const;
	void _ik_clear();
	void _ik_update();
	Vector3 _reflex_pose(const String &p_bone) const;
	Dictionary _rest_frame() const;
	Vector3 _bone_direction(const String &p_bone, const BoneSpec &p_spec, const Transform3D &p_rest) const;
	double _bone_length(const BoneSpec &p_spec, const Transform3D &p_rest) const;
	static Vector3 _target(const String &p_name, const Dictionary &p_frame, const String &p_bone);
	void _set_joint(PhysicalBone3D *p_body, const BoneSpec &p_spec, const Transform3D &p_rest, const Vector3 &p_direction, const Dictionary &p_frame, const String &p_bone, double p_length);
	String _body_parent_name(const String &p_bone) const;
	Vector3 _horizontal_facing() const;
	void _begin_simulation();
	int _body_parent(int p_bone_index) const;
	void _apply_limits(const String &p_bone, const Vector3 &p_angle);
	void _axis(PhysicalBone3D *p_body, const char *p_axis, double p_lower, double p_upper, double p_rest, double p_stiffness, double p_shift = 0.0);
	Dictionary _pose_curled(const Dictionary &p_start);
	Dictionary _spec_dictionary(const BoneSpec &p_spec) const;
	void _free_holds();

protected:
	static void _bind_methods();

public:
	Skeleton3D *get_skeleton() const { return skeleton; }
	Object *get_simulator() const { return simulator; }
	Dictionary get_bodies() const { return bodies; }
	Dictionary get_rig() const;
	Dictionary get_final_pose() const { return final_pose; }
	double get_curl_strength() const { return curl_strength; }
	void set_curl_strength(double p_value) { curl_strength = p_value; }
	double get_curl_pose_strength() const { return curl_pose_strength; }
	void set_curl_pose_strength(double p_value) { curl_pose_strength = p_value; }
	double get_curl_pose_strength_neck() const { return curl_pose_strength_neck; }
	void set_curl_pose_strength_neck(double p_value) { curl_pose_strength_neck = p_value; }
	int get_grabs() const { return grabs; }
	bool get_reach_enabled() const { return reach_enabled; }
	void set_reach_enabled(bool p_value) { reach_enabled = p_value; }
	int get_floor_catches() const { return floor_catches; }
	double get_guard_strength() const { return guard_strength; }
	void set_guard_strength(double p_value) { guard_strength = p_value; }
	bool get_limp() const { return limp; }
	void set_limp(bool p_value) { limp = p_value; }

	void push(const Vector3 &p_impulse); // another blow on a body that is already down (or about to be): it is thrown again and lies from the start
	double lying_seconds() const { return _limp_for; } // seconds since the body got down to the floor (0 while it falls)
	String ik_check() const;
	bool is_active() const { return _active; }
	// Builds the bodies and joints under `p_skeleton`. `p_exceptions` are the bodies the ragdoll must not collide with (the player's own capsule).
	bool build(Skeleton3D *p_skeleton, const Array &p_exceptions = Array());
	// One physics frame of the "muscles": the joint's angles are pushed back inside the human range by a stiff spring, and pulled towards the curled rest pose by a soft one,
	// both damped by the joint's angular velocity. Gains come from the limb's inertia (frequency and damping ratio), so a hand and a thigh are equally stable.
	void step(double p_delta);
	// Switches the skeleton to the physics: the other modifiers (foot IK, look, grips) are paused, the bodies start from the current animated pose with `p_velocity` (the
	// character's velocity) and the impulse `p_impulse` on the chest.
	void start(const Vector3 &p_velocity = Vector3(), const Vector3 &p_impulse = Vector3());
	void stop();
	// Joint angles in degrees {bone: Vector3(flex, twist, swing)} read from the current pose (for the tests: they must stay inside the limits).
	Dictionary joint_angles() const;
	void _cache_final_pose();
	Transform3D pose_of(int p_bone_index) const;
	static Vector3 decompose(const Basis &p_in_joint);
	void dispose();
};

} // namespace godot

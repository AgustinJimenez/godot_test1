#pragma once

// The small skeleton modifiers of the player, in native code (they were GDScript): PlayerHandGripModifier (a bone-local grip pose over the animation),
// PlayerTorchArmModifier (the torch arm held while another clip plays), PlayerStaggerModifier (the upper body of a shoved body) and
// PlayerInertiaLeanModifier (the chest leans the way the body accelerates). Same names, properties and methods as the scripts had.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class PlayerHandGripModifier : public SkeletonModifier3D {
	GDCLASS(PlayerHandGripModifier, SkeletonModifier3D)

	Dictionary bone_rotations_degrees; // StringName -> Vector3 (deg)

protected:
	static void _bind_methods();

public:
	Dictionary get_bone_rotations_degrees() const { return bone_rotations_degrees; }
	void set_bone_rotations_degrees(const Dictionary &p_value) { bone_rotations_degrees = p_value; }
	void set_bone_rotation(const StringName &p_bone_name, const Vector3 &p_rotation_degrees);
	Vector3 get_bone_rotation(const StringName &p_bone_name) const;
	void reset_bone(const StringName &p_bone_name);
	void reset_all();
	Dictionary get_serializable_values() const;
	void _process_modification_with_delta(double p_delta) override;
};

class PlayerTorchArmModifier : public SkeletonModifier3D {
	GDCLASS(PlayerTorchArmModifier, SkeletonModifier3D)

	Dictionary rotations; // bone name -> its local rotation in the torch pose
	double blend_rate = 6.0;
	StringName upper_arm_bone;
	Basis upper_arm_global;

protected:
	static void _bind_methods();

public:
	Dictionary get_rotations() const { return rotations; }
	void set_rotations(const Dictionary &p_value) { rotations = p_value; }
	double get_blend_rate() const { return blend_rate; }
	void set_blend_rate(double p_value) { blend_rate = p_value; }
	StringName get_upper_arm_bone() const { return upper_arm_bone; }
	void set_upper_arm_bone(const StringName &p_value) { upper_arm_bone = p_value; }
	Basis get_upper_arm_global() const { return upper_arm_global; }
	void set_upper_arm_global(const Basis &p_value) { upper_arm_global = p_value; }
	void update(bool p_wanted, double p_delta);
	static PlayerTorchArmModifier *from_clips(Skeleton3D *p_skeleton, const Ref<Animation> &p_idle, const Ref<Animation> &p_torch_idle, const Callable &p_is_arm_track);
	void _process_modification_with_delta(double p_delta) override;
};

// Shared by the stagger and the inertia lean: the spine / neck bones found by name, and a turn in the skeleton's frame.
struct SpineBones {
	std::vector<int> spine; // spine_01..03
	std::vector<int> neck; // neck_01, Head
	bool found = false;
	void find(Skeleton3D *p_skeleton);
};

class PlayerStaggerModifier : public SkeletonModifier3D {
	GDCLASS(PlayerStaggerModifier, SkeletonModifier3D)

	Vector3 _direction;
	double _amount = 0.0;
	double _wanted = 0.0;
	double _time = 0.0;
	SpineBones _spine;
	std::vector<int> _arms; // upperarm_l, upperarm_r

protected:
	static void _bind_methods();

public:
	void update(const Vector3 &p_direction, double p_amount, double p_delta);
	void _process_modification_with_delta(double p_delta) override;
};

class PlayerInertiaLeanModifier : public SkeletonModifier3D {
	GDCLASS(PlayerInertiaLeanModifier, SkeletonModifier3D)

	bool enabled = true;
	double lean_deg = 0.0;
	Vector3 lean_axis_world;
	Vector3 acceleration_smoothed;
	Vector3 _last_velocity;
	double _peak_speed = 0.0;
	bool _have_last = false;
	double _lean = 0.0;
	Vector3 _direction;
	SpineBones _spine;

protected:
	static void _bind_methods();

public:
	bool get_enabled() const { return enabled; }
	void set_enabled(bool p_value) { enabled = p_value; }
	double get_lean_deg() const { return lean_deg; }
	void set_lean_deg(double p_value) { lean_deg = p_value; }
	Vector3 get_lean_axis_world() const { return lean_axis_world; }
	void set_lean_axis_world(const Vector3 &p_value) { lean_axis_world = p_value; }
	Vector3 get_acceleration_smoothed() const { return acceleration_smoothed; }
	void set_acceleration_smoothed(const Vector3 &p_value) { acceleration_smoothed = p_value; }
	void update(const Vector3 &p_velocity, bool p_grounded, double p_delta);
	void _process_modification_with_delta(double p_delta) override;
};

} // namespace godot

#pragma once

// The edits the generated-clip pack makes to a retargeted clip at load (systems/animation/gvhmr_pack.gd), in native code: loops over every key of the pelvis and joint tracks. Static, pure functions on an
// Animation: damp the rotations toward the first pose, hold the pelvis (all of it, or only its horizontal place), turn the pelvis about the vertical, reverse the clip, take the straight rise out of the
// pelvis's height, measure and rescale its travel.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class GvhmrClipOpsNative : public RefCounted {
	GDCLASS(GvhmrClipOpsNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static void align_walk_knees(const Ref<Animation> &p_animation, Skeleton3D *p_rig, const Dictionary &p_map, double p_strength);
	static void damp_rotations(const Ref<Animation> &p_animation, double p_share);
	static void lock_hips(const Ref<Animation> &p_animation, const String &p_hips);
	static void lock_hips_horizontal(const Ref<Animation> &p_animation, const String &p_hips, const Vector3 &p_rest);
	static void yaw_hips(const Ref<Animation> &p_animation, const String &p_hips, double p_angle);
	static void reverse(const Ref<Animation> &p_animation);
	static void remove_vertical_trend(const Ref<Animation> &p_animation, const String &p_hips);
	static double hips_speed(const Ref<Animation> &p_animation);
	static void scale_source_travel(const Ref<Animation> &p_animation, double p_factor);
};

} // namespace godot

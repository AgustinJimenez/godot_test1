#pragma once

// Native port of components/unreal_mixamo_animation.gd: bakes an Unreal Mannequin animation onto a Mixamo-family character.
// The output is an ordinary Animation resource, so gameplay can add it to the target character's AnimationPlayer without retaining the source rig.

#include "humanoid_retargeter_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

class UnrealMixamoAnimation : public RefCounted {
	GDCLASS(UnrealMixamoAnimation, RefCounted)

protected:
	static void _bind_methods();

public:
	static Ref<Animation> retarget_clip(const String &p_source_scene_path, const StringName &p_source_clip,
			Skeleton3D *p_target_skeleton, const String &p_target_bone_prefix, bool p_force_loop = false);
	static Ref<HumanoidBoneMapConfig> _bone_map_config(const String &p_target_bone_prefix);
};

} // namespace godot

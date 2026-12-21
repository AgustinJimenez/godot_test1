#pragma once

// The runtime half of two character editor scripts: the bone-role mapping of an imported humanoid (was the static functions of
// tools/character_editor/character_editor_rig_handler.gd) and the Human Basic Motions -> numbered Mixamo bone map (was
// RetargetedMixamoAdapter._bone_map_config). The editor's UI scripts call these.

#include "humanoid_retargeter_native.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanoidRigMap : public RefCounted {
	GDCLASS(HumanoidRigMap, RefCounted)

protected:
	static void _bind_methods();

public:
	static Array required_roles(); // [{role, label, aliases}], the roles a rig must have
	static Array all_roles(); // the required ones plus the optional spine, toes and fingers
	static int required_count();
	static int mapped_required_count(const Dictionary &p_mapping);
	static Dictionary auto_map(Skeleton3D *p_skeleton);
	static Dictionary full_map_from_prefix(Skeleton3D *p_skeleton, const String &p_prefix);
	static Dictionary load_profile(const String &p_model_path);
	static String profile_path(const String &p_model_path);
	static Ref<HumanoidBoneMapConfig> mixamo_bone_map_config(const String &p_prefix);
};

} // namespace godot

#include "unreal_mixamo_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
struct BonePair {
	const char *source;
	const char *target;
};
const BonePair CORE_BONES[] = {
	{ "pelvis", "Hips" },
	{ "spine_01", "Spine" },
	{ "spine_02", "Spine1" },
	{ "spine_03", "Spine2" },
	{ "neck_01", "Neck" },
	{ "Head", "Head" },
	{ "clavicle_r", "RightShoulder" },
	{ "upperarm_r", "RightArm" },
	{ "lowerarm_r", "RightForeArm" },
	{ "hand_r", "RightHand" },
	{ "clavicle_l", "LeftShoulder" },
	{ "upperarm_l", "LeftArm" },
	{ "lowerarm_l", "LeftForeArm" },
	{ "hand_l", "LeftHand" },
	{ "thigh_r", "RightUpLeg" },
	{ "calf_r", "RightLeg" },
	{ "foot_r", "RightFoot" },
	{ "ball_r", "RightToeBase" },
	{ "thigh_l", "LeftUpLeg" },
	{ "calf_l", "LeftLeg" },
	{ "foot_l", "LeftFoot" },
	{ "ball_l", "LeftToeBase" },
};
const BonePair FINGERS[] = {
	{ "index", "Index" },
	{ "middle", "Middle" },
	{ "pinky", "Pinky" },
	{ "ring", "Ring" },
	{ "thumb", "Thumb" },
};
} // namespace

void UnrealMixamoAnimation::_bind_methods() {
	ClassDB::bind_static_method("UnrealMixamoAnimation", D_METHOD("retarget_clip", "source_scene_path", "source_clip", "target_skeleton", "target_bone_prefix", "force_loop"), &UnrealMixamoAnimation::retarget_clip, DEFVAL(false));
}

Ref<Animation> UnrealMixamoAnimation::retarget_clip(const String &p_source_scene_path, const StringName &p_source_clip,
		Skeleton3D *p_target_skeleton, const String &p_target_bone_prefix, bool p_force_loop) {
	Ref<PackedScene> packed_scene = ResourceLoader::get_singleton()->load(p_source_scene_path);
	if (packed_scene.is_null()) {
		UtilityFunctions::push_error(vformat("Cannot load animation source: %s", p_source_scene_path));
		return Ref<Animation>();
	}
	Node *source_root = packed_scene->instantiate();
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source_root->find_child("Skeleton3D", true, false));
	AnimationPlayer *source_player = Object::cast_to<AnimationPlayer>(source_root->find_child("AnimationPlayer", true, false));
	if (source_skeleton == nullptr || source_player == nullptr) {
		UtilityFunctions::push_error(vformat("Animation source needs a Skeleton3D and AnimationPlayer: %s", p_source_scene_path));
		memdelete(source_root);
		return Ref<Animation>();
	}
	Ref<Animation> source_animation;
	const TypedArray<StringName> libraries = source_player->get_animation_library_list();
	for (int i = 0; i < libraries.size(); i++) {
		Ref<AnimationLibrary> library = source_player->get_animation_library(libraries[i]);
		if (library.is_valid() && library->has_animation(p_source_clip)) {
			source_animation = library->get_animation(p_source_clip);
			break;
		}
	}
	if (source_animation.is_null()) {
		UtilityFunctions::push_error(vformat("Animation %s was not found in %s", String(p_source_clip), p_source_scene_path));
		memdelete(source_root);
		return Ref<Animation>();
	}
	Ref<Animation> animation = HumanoidRetargeter::retarget_clip(source_skeleton, source_animation, p_target_skeleton, _bone_map_config(p_target_bone_prefix), p_force_loop);
	memdelete(source_root);
	return animation;
}

Ref<HumanoidBoneMapConfig> UnrealMixamoAnimation::_bone_map_config(const String &p_prefix) {
	Ref<HumanoidBoneMapConfig> config;
	config.instantiate();
	config->hips_source = "pelvis";
	config->hips_target = StringName(p_prefix + String("Hips"));
	config->head_source = "Head";
	config->head_target = StringName(p_prefix + String("Head"));
	config->shoulder_l_source = "clavicle_l";
	config->shoulder_l_target = StringName(p_prefix + String("LeftShoulder"));
	config->shoulder_r_source = "clavicle_r";
	config->shoulder_r_target = StringName(p_prefix + String("RightShoulder"));
	Array chains;
	const char *sides[2][2] = { { "hand_l", "Left" }, { "hand_r", "Right" } };
	for (auto &side : sides) {
		Dictionary chain;
		const String name = side[1];
		chain["source_hand"] = String(side[0]);
		chain["target_shoulder"] = p_prefix + name + String("Shoulder");
		chain["target_arm"] = p_prefix + name + String("Arm");
		chain["target_forearm"] = p_prefix + name + String("ForeArm");
		chain["target_hand"] = p_prefix + name + String("Hand");
		chains.push_back(chain);
	}
	config->arm_chains = chains;
	for (const BonePair &pair : CORE_BONES) {
		config->bone_map[StringName(pair.source)] = StringName(p_prefix + String(pair.target));
	}
	for (const char *side : { "r", "l" }) {
		const String target_side = String(side) == "r" ? "Right" : "Left";
		for (const BonePair &finger : FINGERS) {
			for (int joint = 1; joint <= 4; joint++) {
				String source_name = vformat("%s_0%d_%s", finger.source, joint, side);
				if (joint == 4) {
					source_name = vformat("%s_04_leaf_%s", finger.source, side);
				}
				config->bone_map[StringName(source_name)] = StringName(vformat("%s%sHand%s%d", p_prefix, target_side, finger.target, joint));
			}
		}
	}
	return config;
}

#include "lab_walk_body_native.h"

#include "character_store_native.h"
#include "gvhmr_pack_native.h"
#include "human_avatar_native.h"
#include "humanoid_retargeter_native.h"
#include "lab_check_native.h"
#include "lab_stage_native.h"
#include "lab_walk_bank_native.h"
#include "lab_walk_clips_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>

namespace godot {

const char *const WALK_IDLE = "idle";

namespace {
const char *const HUMAN_PREFIX = "mixamorig_";
const char *const PLAYER_IDLE = "HY_Idle_Default_v2"; // (of PlayerIdleVariation)
const char *const CHARACTERS = "user://characters";

template <typename T>
T *part(Node *p_root, const char *p_name) {
	return Object::cast_to<T>(p_root->find_child(p_name, true, false));
}
} // namespace

int walk_bone(const Skeleton3D *p_skeleton, const String &p_name) {
	const int bone = p_skeleton->find_bone(p_name);
	return bone >= 0 ? bone : p_skeleton->find_bone(HUMAN_PREFIX + p_name);
}

String walk_bone_name(const Skeleton3D *p_skeleton, int p_bone) {
	return String(p_skeleton->get_bone_name(p_bone)).trim_prefix(HUMAN_PREFIX);
}

void WalkBody::choose(const Node *p_node) {
	look = HumanAvatar::default_look();
	idle.unref();
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (const String &arg : args) {
		if ((arg.contains("check") || arg.contains("report")) && !args.has("--saved-character")) {
			return;
		}
	}
	const Node *profile = p_node->get_tree()->get_root()->get_node_or_null("PlayerProfile");
	String saved = profile != nullptr ? String(profile->get("human_character")) : String();
	if (saved.is_empty()) {
		const PackedStringArray names = CharacterStore::list_characters(CHARACTERS);
		saved = names.is_empty() ? String() : names[0];
	}
	if (!saved.is_empty()) {
		const Dictionary found = CharacterStore::load_character(CHARACTERS, saved);
		look = found.is_empty() ? look : found;
	}
}

Node3D *WalkBody::make(bool p_dressed) const {
	const bool before = HumanAvatar::get_build_without_head_hair();
	HumanAvatar::set_build_without_head_hair(before || !p_dressed);
	Node3D *body = HumanAvatar::build(look, HumanAvatar::get_saved_hair_lod(), p_dressed, true);
	HumanAvatar::set_build_without_head_hair(before);
	ERR_FAIL_NULL_V_MSG(body, nullptr, "Procedural walk lab: the custom human could not be built");
	add_idle(body);
	return body;
}

// The human has no clips: the idle the player stands in goes in its AnimationPlayer, as WALK_IDLE.
void WalkBody::add_idle(Node3D *p_body) const {
	Skeleton3D *skeleton = part<Skeleton3D>(p_body, "Skeleton3D");
	if (idle.is_null()) {
		Ref<AnimationLibrary> pack;
		pack.instantiate();
		GvhmrPack::add_named(pack, skeleton, lab_roles(skeleton), Array::make(PLAYER_IDLE));
		const StringName name = String("gvhmr_") + PLAYER_IDLE;
		idle = pack->has_animation(name) ? pack->get_animation(name) : from_ual("Idle", skeleton);
		skeleton->reset_bone_poses();
	}
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	p_body->add_child(player);
	player->set_owner(p_body); // (the others are found with their owner too)
	player->set_root_node(player->get_path_to(skeleton->get_parent())); // (the tracks are "Skeleton3D:bone")
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation(WALK_IDLE, idle);
	player->add_animation_library("", library);
}

Ref<Animation> WalkBody::from_ual(const String &p_clip, Skeleton3D *p_target) const {
	Node *ual = lab_scene("res://assets/models/universal_animation_library/UAL1_Standard.glb");
	const Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(PlayerBody::bone_map(), lab_roles(p_target));
	const Ref<Animation> clip = HumanoidRetargeter::retarget_clip(part<Skeleton3D>(ual, "Skeleton3D"), part<AnimationPlayer>(ual, "AnimationPlayer")->get_animation(p_clip), p_target, config, true);
	memdelete(ual);
	return clip;
}

// From the FBX, as the player's are (PlayerStairClips::retargeted).
Ref<Animation> WalkBody::stair_clip(bool p_up, Skeleton3D *p_target) const {
	const String folder = "res://assets/models/stair_clips/";
	Node *source = lab_scene(folder + String(p_up ? "Walking Up The Stairs.fbx" : "Descending Stairs.fbx"));
	const AnimationPlayer *player = Object::cast_to<AnimationPlayer>(source->find_children("*", "AnimationPlayer", true, false)[0]);
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(source->find_children("*", "Skeleton3D", true, false)[0]);
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config(HumanoidRetargeter::detect_bone_prefix(skeleton), lab_roles(p_target));
	const Ref<Animation> clip = HumanoidRetargeter::retarget_clip(skeleton, player->get_animation(player->get_animation_list()[0]), p_target, config, false);
	memdelete(source);
	ERR_FAIL_COND_V(clip.is_null(), clip);
	if (!p_up) {
		walk_restore_descent(clip, p_target);
	}
	walk_in_place(clip);
	return clip;
}

// The scene has the clip and the skeleton it was made for, nothing else.
Ref<Animation> WalkBody::aim_walk(Skeleton3D *p_target) const {
	Node *source = lab_scene("res://assets/animation/aim_walk/aim_walk.scn");
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_family_bone_map_config("", HUMAN_PREFIX);
	const Ref<Animation> clip = HumanoidRetargeter::retarget_clip(part<Skeleton3D>(source, "Skeleton3D"), part<AnimationPlayer>(source, "AnimationPlayer")->get_animation("aim_walk"), p_target, config, true);
	memdelete(source);
	return clip;
}

} // namespace godot

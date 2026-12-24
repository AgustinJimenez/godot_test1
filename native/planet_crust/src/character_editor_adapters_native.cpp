#include "character_editor_adapters_native.h"

#include "human_avatar_native.h"
#include "player_body_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {

Node3D *spawn(const String &p_path, Node3D *p_parent, const Vector3 &p_position) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	ERR_FAIL_COND_V(scene.is_null() || p_parent == nullptr, nullptr);
	Node3D *instance = Object::cast_to<Node3D>(scene->instantiate());
	ERR_FAIL_NULL_V(instance, nullptr);
	instance->set_position(p_position);
	p_parent->add_child(instance);
	return instance;
}

// The player's human with the plain names of the roles ("RightHand", not "mixamorig_RightHand"): the saved poses, the pose helpers and the MCP tools speak of the player's bones by them.
Node3D *plainly_named_human() {
	Node3D *human = HumanAvatar::build(HumanAvatar::default_look(), HumanAvatar::get_saved_hair_lod());
	ERR_FAIL_NULL_V(human, nullptr);
	const String prefix = "mixamorig_";
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(human->find_child("Skeleton3D", true, false));
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		skeleton->set_bone_name(bone, String(skeleton->get_bone_name(bone)).trim_prefix(prefix));
	}
	const TypedArray<Node> parts = human->find_children("*", "", true, false);
	for (int i = 0; i < parts.size(); i++) {
		if (BoneAttachment3D *attachment = Object::cast_to<BoneAttachment3D>((Object *)parts[i])) {
			attachment->set_bone_name(String(attachment->get_bone_name()).trim_prefix(prefix));
		}
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)parts[i]);
		if (part == nullptr || part->get_skin().is_null()) {
			continue;
		}
		const Ref<Skin> skin = part->get_skin()->duplicate(); // (the other humans share it)
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			skin->set_bind_name(bind, String(skin->get_bind_name(bind)).trim_prefix(prefix));
		}
		part->set_skin(skin);
	}
	return human;
}

} // namespace

#define ADAPTER_PROPERTY(TYPE, NAME)                                                        \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CharacterAdapter::get_##NAME);            \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CharacterAdapter::set_##NAME);   \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_" #NAME, "get_" #NAME);

void CharacterAdapter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_node3d"), &CharacterAdapter::get_node3d);
	ClassDB::bind_method(D_METHOD("set_node3d", "value"), &CharacterAdapter::set_node3d);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "set_node3d", "get_node3d");
	ADAPTER_PROPERTY(Variant::OBJECT, skeleton)
	ADAPTER_PROPERTY(Variant::OBJECT, mesh)
	ADAPTER_PROPERTY(Variant::ARRAY, meshes)
	ADAPTER_PROPERTY(Variant::OBJECT, anim_player)
	ADAPTER_PROPERTY(Variant::BOOL, supports_held_object)
	ADAPTER_PROPERTY(Variant::BOOL, supports_isolated_attachment)
	ADAPTER_PROPERTY(Variant::BOOL, supports_comparison)
	ADAPTER_PROPERTY(Variant::STRING, display_name)
	ADAPTER_PROPERTY(Variant::STRING, model_path)
	ADAPTER_PROPERTY(Variant::DICTIONARY, humanoid_map)
	ADAPTER_PROPERTY(Variant::BOOL, has_skin)
	ADAPTER_PROPERTY(Variant::BOOL, humanoid_ready)
	ClassDB::bind_method(D_METHOD("get_global_position"), &CharacterAdapter::get_global_position);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "global_position", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_global_position");
	ClassDB::bind_method(D_METHOD("get_animation_groups"), &CharacterAdapter::get_animation_groups);
	ClassDB::bind_method(D_METHOD("play_debug_anim", "anim_name", "blend_time"), &CharacterAdapter::play_debug_anim, DEFVAL(0.2));
	ClassDB::bind_method(D_METHOD("set_held_flashlight_visible", "enabled"), &CharacterAdapter::set_held_flashlight_visible);
	ClassDB::bind_method(D_METHOD("get_global_visual_bounds"), &CharacterAdapter::get_global_visual_bounds);
	ClassDB::bind_method(D_METHOD("free_node"), &CharacterAdapter::free_node);
}

#undef ADAPTER_PROPERTY

void CharacterAdapter::take_direct_meshes() {
	meshes = TypedArray<MeshInstance3D>();
	for (int i = 0; i < skeleton->get_child_count(); i++) {
		if (MeshInstance3D *part = Object::cast_to<MeshInstance3D>(skeleton->get_child(i))) {
			meshes.append(part);
		}
	}
	mesh = meshes.is_empty() ? nullptr : Object::cast_to<MeshInstance3D>((Object *)meshes[0]);
}

Vector3 CharacterAdapter::get_global_position() const {
	Node3D *node = get_node3d();
	ERR_FAIL_NULL_V(node, Vector3());
	return node->get_global_position();
}

AABB CharacterAdapter::get_global_visual_bounds() const {
	AABB combined;
	bool any = false;
	for (int64_t i = 0; i < meshes.size(); i++) {
		const Variant item = meshes[i];
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>(item.get_validated_object());
		if (part == nullptr || part->get_mesh().is_null()) {
			continue;
		}
		const AABB bounds = part->get_global_transform().xform(part->get_aabb());
		combined = any ? combined.merge(bounds) : bounds;
		any = true;
	}
	if (any) {
		return combined;
	}
	return AABB(get_global_position() + Vector3(-0.5, 0.0, -0.5), Vector3(1.0, 2.0, 1.0));
}

void CharacterAdapter::free_node() {
	if (Node3D *node = get_node3d()) {
		node->queue_free();
	}
}

// ---- mapped -----------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterMappedHumanoidAdapter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bind", "parent", "at_position", "source_path", "character_display_name", "target_map"), &CharacterMappedHumanoidAdapter::bind);
}

Ref<CharacterAdapter> CharacterMappedHumanoidAdapter::bind(Node3D *p_parent, const Vector3 &p_position, const String &p_source_path, const String &p_name, Dictionary p_target_map) {
	Node3D *instance = spawn(p_source_path, p_parent, p_position);
	ERR_FAIL_NULL_V(instance, Ref<CharacterAdapter>(this));
	set_node3d(instance);
	skeleton = Object::cast_to<Skeleton3D>(instance->find_child("Skeleton3D", true, false));
	ERR_FAIL_NULL_V(skeleton, Ref<CharacterAdapter>(this));
	if (p_target_map.is_empty()) {
		for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
			const String name = skeleton->get_bone_name(bone);
			p_target_map[name] = name;
		}
	}
	meshes = TypedArray<MeshInstance3D>();
	const TypedArray<Node> found = instance->find_children("*", "MeshInstance3D", true, false);
	bool skinned = false;
	for (int64_t i = 0; i < found.size(); i++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)found[i]);
		meshes.append(part);
		skinned = skinned || part->get_skin().is_valid() || !part->get_skeleton_path().is_empty();
	}
	mesh = meshes.is_empty() ? nullptr : Object::cast_to<MeshInstance3D>((Object *)meshes[0]);
	anim_player = Object::cast_to<AnimationPlayer>(instance->find_child("AnimationPlayer", true, false));
	if (anim_player == nullptr) {
		anim_player = memnew(AnimationPlayer);
		anim_player->set_name("AnimationPlayer");
		instance->add_child(anim_player);
	}
	// imported GLBs nest the skeleton below an armature: the retargeted tracks use "Skeleton3D:Bone", so its parent is the mixer's root
	anim_player->set_root_node(anim_player->get_path_to(skeleton->get_parent()));
	display_name = p_name;
	model_path = p_source_path;
	humanoid_map = p_target_map.duplicate(true);
	has_skin = skinned;
	humanoid_ready = has_skin;
	supports_held_object = humanoid_ready;
	if (humanoid_ready) {
		UniversalAnimationPools::build_action_pack_library_mapped(skeleton, anim_player, humanoid_map);
		UniversalAnimationPools::build_human_basic_motions_library_mapped(skeleton, anim_player, humanoid_map);
	}
	return Ref<CharacterAdapter>(this);
}

Dictionary CharacterMappedHumanoidAdapter::get_animation_groups() {
	return humanoid_ready ? UniversalAnimationPools::groups() : Dictionary();
}

void CharacterMappedHumanoidAdapter::play_debug_anim(const StringName &p_name, double p_blend_time) {
	UniversalAnimationPools::try_play(anim_player, p_name, p_blend_time);
}

// ---- mixamo -----------------------------------------------------------------------------------------------------------------------------------------------------

void MixamoCharacterAdapter::_bind_methods() {
	ClassDB::bind_static_method(get_class_static(), D_METHOD("create", "parent", "at_position", "model_path", "character_display_name"), &MixamoCharacterAdapter::create);
}

void CharacterAdapter::take_instance(Node3D *p_instance, const String &p_name, const String &p_prefix) {
	set_node3d(p_instance);
	skeleton = Object::cast_to<Skeleton3D>(p_instance->get_node_or_null(NodePath("Skeleton3D")));
	ERR_FAIL_NULL(skeleton);
	take_direct_meshes();
	anim_player = Object::cast_to<AnimationPlayer>(p_instance->get_node_or_null(NodePath("AnimationPlayer")));
	ERR_FAIL_NULL(anim_player);
	supports_held_object = true;
	supports_comparison = false;
	display_name = p_name;
	UniversalAnimationPools::build_action_pack_library(skeleton, anim_player, p_prefix);
	UniversalAnimationPools::build_human_basic_motions_library(skeleton, anim_player, p_prefix);
}

Ref<MixamoCharacterAdapter> MixamoCharacterAdapter::create(Node3D *p_parent, const Vector3 &p_position, const String &p_model_path, const String &p_name) {
	Ref<MixamoCharacterAdapter> adapter;
	adapter.instantiate();
	Node3D *instance = spawn(p_model_path, p_parent, p_position);
	ERR_FAIL_NULL_V(instance, adapter);
	adapter->take_instance(instance, p_name, "mixamorig_");
	adapter->model_path = p_model_path;
	return adapter;
}

Dictionary MixamoCharacterAdapter::get_animation_groups() {
	return UniversalAnimationPools::groups();
}

void MixamoCharacterAdapter::play_debug_anim(const StringName &p_name, double p_blend_time) {
	UniversalAnimationPools::try_play(anim_player, p_name, p_blend_time);
}

void RetargetedMixamoAdapter::_bind_methods() {
	ClassDB::bind_static_method(get_class_static(), D_METHOD("create", "parent", "at_position", "model_path", "character_display_name", "bone_prefix"),
			&RetargetedMixamoAdapter::create);
	ClassDB::bind_static_method(get_class_static(), D_METHOD("_bone_map_config", "bone_prefix"), &RetargetedMixamoAdapter::bone_map_config);
}

Ref<HumanoidBoneMapConfig> RetargetedMixamoAdapter::bone_map_config(const String &p_prefix) {
	return HumanoidRigMap::mixamo_bone_map_config(p_prefix);
}

Dictionary RetargetedMixamoAdapter::get_animation_groups() {
	return UniversalAnimationPools::groups();
}

void RetargetedMixamoAdapter::play_debug_anim(const StringName &p_name, double p_blend_time) {
	UniversalAnimationPools::try_play(anim_player, p_name, p_blend_time);
}

Ref<RetargetedMixamoAdapter> RetargetedMixamoAdapter::create(Node3D *p_parent, const Vector3 &p_position, const String &p_model_path, const String &p_name, const String &p_prefix) {
	Ref<RetargetedMixamoAdapter> adapter;
	adapter.instantiate();
	Node3D *instance = spawn(p_model_path, p_parent, p_position);
	ERR_FAIL_NULL_V(instance, adapter);
	adapter->take_instance(instance, p_name, p_prefix);
	adapter->model_path = p_model_path;
	return adapter;
}

// ---- the player -------------------------------------------------------------------------------------------------------------------------------------------------

void PlayerBodyAdapter::_bind_methods() {
	ClassDB::bind_static_method(get_class_static(), D_METHOD("create", "parent", "at_position"), &PlayerBodyAdapter::create);
}

Ref<PlayerBodyAdapter> PlayerBodyAdapter::create(Node3D *p_parent, const Vector3 &p_position) {
	Ref<PlayerBodyAdapter> adapter;
	adapter.instantiate();
	ERR_FAIL_NULL_V(p_parent, adapter);
	PlayerBody *body = memnew(PlayerBody);
	body->set_name("Body");
	body->set_position(p_position);
	body->set("autoplay_default_animation", false);
	body->_avatar = plainly_named_human(); // (not the character of the profile)
	p_parent->add_child(body);
	adapter->set_node3d(body);
	adapter->skeleton = Object::cast_to<Skeleton3D>((Object *)body->get("skeleton"));
	adapter->mesh = Object::cast_to<MeshInstance3D>((Object *)body->get("mesh"));
	adapter->meshes.append(adapter->mesh.get());
	adapter->anim_player = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
	adapter->supports_held_object = true;
	adapter->supports_isolated_attachment = true;
	adapter->supports_comparison = true;
	adapter->display_name = "Player";
	UniversalAnimationPools::build_action_pack_library(adapter->skeleton, adapter->anim_player, "");
	UniversalAnimationPools::build_human_basic_motions_library(adapter->skeleton, adapter->anim_player, "");
	adapter->model_path = "res://assets/models/humans/male_rigged.glb";
	return adapter;
}

Dictionary PlayerBodyAdapter::get_animation_groups() {
	Node3D *body = get_node3d();
	ERR_FAIL_NULL_V(body, Dictionary());
	Dictionary groups = body->call("get_animation_groups");
	const Dictionary pools = UniversalAnimationPools::groups();
	const Array names = pools.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		groups[names[i]] = pools[names[i]];
	}
	return groups;
}

void PlayerBodyAdapter::play_debug_anim(const StringName &p_name, double p_blend_time) {
	if (!UniversalAnimationPools::try_play(anim_player, p_name, p_blend_time)) {
		if (Node3D *body = get_node3d()) {
			body->call("play_debug_anim", p_name, p_blend_time);
		}
	}
}

void PlayerBodyAdapter::set_held_flashlight_visible(bool p_enabled) {
	if (Node3D *body = get_node3d()) {
		body->call("set_held_flashlight_visible", p_enabled);
	}
}

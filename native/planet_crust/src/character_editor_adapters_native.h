#pragma once

// What the character editor needs from any character it can edit (was tools/character_editor/character_adapter.gd and its four kinds). Most of the editor only
// touches `skeleton` and `anim_player`; `meshes` is for bulk operations, `mesh` for the isolated attachment view.

#include "humanoid_retargeter_native.h"
#include "object_ref.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class CharacterAdapter : public RefCounted {
	GDCLASS(CharacterAdapter, RefCounted)

protected:
	ObjectRef<Node3D> node_ref; // the wrapped character may be freed by others
	ObjectRef<Skeleton3D> skeleton;
	ObjectRef<MeshInstance3D> mesh;
	TypedArray<MeshInstance3D> meshes;
	ObjectRef<AnimationPlayer> anim_player;
	bool supports_held_object = false, supports_isolated_attachment = false, supports_comparison = false, has_skin = false, humanoid_ready = true;
	String display_name, model_path;
	Dictionary humanoid_map;

	static void _bind_methods();
	void take_direct_meshes(); // the MeshInstance3D children of the skeleton
	// a Mixamo-layout instance ("Skeleton3D" with its meshes, "AnimationPlayer"), with both clip pools built for its bone prefix
	void take_instance(Node3D *p_instance, const String &p_name, const String &p_prefix);

public:
	Node3D *get_node3d() const { return node_ref; }
	void set_node3d(Node3D *p_value) { node_ref = p_value; }
	Skeleton3D *get_skeleton() const { return skeleton; }
	void set_skeleton(Skeleton3D *p_value) { skeleton = p_value; }
	MeshInstance3D *get_mesh() const { return mesh; }
	void set_mesh(MeshInstance3D *p_value) { mesh = p_value; }
	TypedArray<MeshInstance3D> get_meshes() const { return meshes; }
	void set_meshes(TypedArray<MeshInstance3D> p_value) { meshes = p_value; }
	AnimationPlayer *get_anim_player() const { return anim_player; }
	void set_anim_player(AnimationPlayer *p_value) { anim_player = p_value; }
	bool get_supports_held_object() const { return supports_held_object; }
	void set_supports_held_object(bool p_value) { supports_held_object = p_value; }
	bool get_supports_isolated_attachment() const { return supports_isolated_attachment; }
	void set_supports_isolated_attachment(bool p_value) { supports_isolated_attachment = p_value; }
	bool get_supports_comparison() const { return supports_comparison; }
	void set_supports_comparison(bool p_value) { supports_comparison = p_value; }
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	String get_model_path() const { return model_path; }
	void set_model_path(const String &p_value) { model_path = p_value; }
	Dictionary get_humanoid_map() const { return humanoid_map; }
	void set_humanoid_map(Dictionary p_value) { humanoid_map = p_value; }
	bool get_has_skin() const { return has_skin; }
	void set_has_skin(bool p_value) { has_skin = p_value; }
	bool get_humanoid_ready() const { return humanoid_ready; }
	void set_humanoid_ready(bool p_value) { humanoid_ready = p_value; }
	Vector3 get_global_position() const;

	virtual Dictionary get_animation_groups() { return Dictionary(); }
	virtual void play_debug_anim(const StringName &p_name, double p_blend_time) {}
	virtual void set_held_flashlight_visible(bool p_enabled) {}
	AABB get_global_visual_bounds() const;
	void free_node();
};

// Imported humanoids whose bone names follow no known convention: the Rig stage supplies the role -> bone map.
class CharacterMappedHumanoidAdapter : public CharacterAdapter {
	GDCLASS(CharacterMappedHumanoidAdapter, CharacterAdapter)

protected:
	static void _bind_methods();

public:
	Ref<CharacterAdapter> bind(Node3D *p_parent, const Vector3 &p_position, const String &p_source_path, const String &p_name, Dictionary p_target_map);
	Dictionary get_animation_groups() override;
	void play_debug_anim(const StringName &p_name, double p_blend_time) override;
};

// A standalone Mixamo FBX with the "mixamorig_" skeleton.
class MixamoCharacterAdapter : public CharacterAdapter {
	GDCLASS(MixamoCharacterAdapter, CharacterAdapter)

protected:
	static void _bind_methods();

public:
	static Ref<MixamoCharacterAdapter> create(Node3D *p_parent, const Vector3 &p_position, const String &p_model_path, const String &p_name);
	Dictionary get_animation_groups() override;
	void play_debug_anim(const StringName &p_name, double p_blend_time) override;
};

// Mixamo characters with a numbered rig prefix ("mixamorig7_"): the clips need the prefix swapped.
class RetargetedMixamoAdapter : public CharacterAdapter {
	GDCLASS(RetargetedMixamoAdapter, CharacterAdapter)

protected:
	static void _bind_methods();

public:
	static Ref<RetargetedMixamoAdapter> create(Node3D *p_parent, const Vector3 &p_position, const String &p_model_path, const String &p_name, const String &p_prefix);
	static Ref<HumanoidBoneMapConfig> bone_map_config(const String &p_prefix);
	Dictionary get_animation_groups() override;
	void play_debug_anim(const StringName &p_name, double p_blend_time) override;
};

// The player character as player.tscn's "Body" node has it, plus the editor's animation pools.
class PlayerBodyAdapter : public CharacterAdapter {
	GDCLASS(PlayerBodyAdapter, CharacterAdapter)

protected:
	static void _bind_methods();

public:
	static Ref<PlayerBodyAdapter> create(Node3D *p_parent, const Vector3 &p_position);
	Dictionary get_animation_groups() override;
	void play_debug_anim(const StringName &p_name, double p_blend_time) override;
	void set_held_flashlight_visible(bool p_enabled) override;
};

} // namespace godot

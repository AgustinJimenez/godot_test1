#pragma once

// Native port of characters/human_avatar.gd: the parametric human of the character editor as a game character, built from a saved CharacterStore state
// without the editor's UI (task 106). The result is a Node3D with a Skeleton3D under it, the shape PlayerBody wants; `HumanAvatar.rig_of(node)` is the HumanRig
// that keeps the skeleton's rest in step with the shapes.

#include "human_hair_native.h"
#include "human_rig_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanAvatar : public RefCounted {
	GDCLASS(HumanAvatar, RefCounted)

protected:
	static void _bind_methods();

public:
	// True while a crowd of stand-ins is built (the foot IK lab's dummies): they get no head hair.
	static void set_build_without_head_hair(bool p_value);
	static bool get_build_without_head_hair();
	// The hair level `build_saved` (the player) grows: 1 is 2.9 M primitives, 2 is 1.0 M
	static void set_saved_hair_lod(int p_value);
	static int get_saved_hair_lod();
	static void clear_caches();

	static Dictionary default_look(); // the character of a player who has made none: the male in the villager clothes
	static Node3D *build_saved(const String &p_character_name, const String &p_dir = "user://characters", bool p_simulate_cloth = false, bool p_hair_async = false);
	static Node3D *build(const Dictionary &p_state, int p_hair_lod = 1, bool p_simulate_cloth = false, bool p_hair_async = false);
	static Ref<HumanRig> rig_of(Node *p_avatar);

	static void _lap(const String &p_label);
	static Dictionary _hair_params(const Dictionary &p_state, const String &p_gender, int p_hair_lod);
	static MeshInstance3D *_hair_piece(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_mesh, const Ref<ShaderMaterial> &p_skin);
};

// Grows the head hair and puts it on the head bone (a BoneAttachment3D: the hair is rigid on the head, so it needs no skin of its own).
// `start()` grows it on a worker thread and attaches it when it is ready (a few seconds later, in the main thread's _process); `finish_now()` does it all here.
class HumanAvatarHairJob : public Node {
	GDCLASS(HumanAvatarHairJob, Node)

	Dictionary state;
	Dictionary params;
	Ref<HumanHairBody> body;
	Ref<ShaderMaterial> skin;
	ObjectID skeleton_id;
	Transform3D head_rest;
	int64_t task = -1;
	Dictionary built;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void setup(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_face_body, const Ref<ShaderMaterial> &p_skin, Skeleton3D *p_skeleton, const Transform3D &p_head_rest);
	void start();
	void _grow();
	void _process(double p_delta) override;
	void finish_now();
	void _attach();
};

} // namespace godot

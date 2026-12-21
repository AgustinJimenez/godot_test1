#pragma once

// Two small player helpers in native code (they were GDScript): PlayerBodyCosmetics (the Character Creator hair / skin tone / eye colour of the two Universal Base Characters
// bodies) and PlayerSkeletonDebugVisualizer (the debug menu's "Show Skeleton": a coloured camera-facing ribbon from every bone to its parent, drawn from the final pose).

#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class PlayerBodyCosmetics : public RefCounted {
	GDCLASS(PlayerBodyCosmetics, RefCounted)

protected:
	static void _bind_methods();

public:
	static void apply_skin_tone(Node3D *p_character, const String &p_kind_id, const String &p_skin_tone_id);
	static void apply_eye_color(Node3D *p_character, const String &p_kind_id, const String &p_eye_color_id);
	// Returns {"hair":, "facial_hair":, "eyebrows":} BoneAttachment3D (or null per slot) - the three head attachment slots are independent. Frees each slot's previous attachment
	// from `existing` first; the caller stores the returned Dictionary and passes it back in as `existing` next time (e.g. after swap_character()).
	static Dictionary apply_head_attachments(Skeleton3D *p_skeleton, const StringName &p_head_bone, const String &p_kind_id, const String &p_hair_id,
			const String &p_facial_hair_id, const String &p_eyebrows_id, const String &p_hair_color_id, const Dictionary &p_existing);
};

class PlayerSkeletonDebugVisualizer : public SkeletonModifier3D {
	GDCLASS(PlayerSkeletonDebugVisualizer, SkeletonModifier3D)

	MeshInstance3D *mesh_instance = nullptr;
	Ref<ImmediateMesh> _immediate_mesh;

	void _add_ribbon_segment(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_cam_pos, const Color &p_color);

protected:
	static void _bind_methods();

public:
	MeshInstance3D *get_mesh_instance() const { return mesh_instance; }
	void _ready() override;
	void _process_modification_with_delta(double p_delta) override;
};

} // namespace godot

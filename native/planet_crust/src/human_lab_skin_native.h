#pragma once

// What tests/manual/humans/human_body_lab.gd feeds the skin shader: the face's landmarks for its zones, the joints (knees, elbows, knuckles, nails, armpits; also
// used by the clothes), the eye centre, the flat skin colour and the skin texture maps.

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanLabSkin : public RefCounted {
	GDCLASS(HumanLabSkin, RefCounted)

protected:
	static void _bind_methods();

public:
	// Worked out once per mesh and kept in its meta "lab_face_frame".
	static void set_face_frame(const Ref<ShaderMaterial> &p_skin, const Ref<Mesh> &p_mesh);
	// p_rig_cache: rig file path -> parsed JSON, owned by the caller.
	static void set_joints(const Ref<ShaderMaterial> &p_skin, MeshInstance3D *p_body, const String &p_gender, const Array &p_garment_materials, Dictionary p_rig_cache);
	// The centre of the +x eyeball, for the eye zones.
	static void set_eye_centre(const Ref<ShaderMaterial> &p_skin, const Ref<Mesh> &p_mesh);
	// The flat colour from p_skin_values "skin_tone" (along the Monk scale) and "undertone".
	static void apply_skin_tone(const Ref<ShaderMaterial> &p_skin, const Dictionary &p_skin_values);
	// One of the shipped skins (assets/models/humans/skins), or "" for the flat colour.
	static void choose_skin(const Ref<ShaderMaterial> &p_skin, const String &p_file_name);
};

} // namespace godot

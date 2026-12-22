#pragma once

// The face pieces of tests/manual/humans/human_body_lab.gd: the body with the face sliders baked in, the eye centres, and the brows and lashes grown on it
// (HumanBrows). The lab owns the nodes and materials.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

namespace godot {

class HumanLabFace : public RefCounted {
	GDCLASS(HumanLabFace, RefCounted)

protected:
	static void _bind_methods();

public:
	// p_source with the face shapes of p_face_values (shape name -> weight) baked in; p_source itself when none is set.
	static Ref<ArrayMesh> face_baked(const Ref<ArrayMesh> &p_source, const Dictionary &p_face_values);
	// [the eye on the +x side, the other]; empty when one side has no vertices.
	static PackedVector3Array eye_centres(const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values);
	// {} without eye centres (keep what is there); else {"node": MeshInstance3D or null, "info": String}.
	static Dictionary brows(const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values, const String &p_gender, const String &p_style_suffix, double p_height_mm, double p_thickness);
	// The lid rim rows of both eyes tied to the neutral body ({"plus": [...], "minus": [...]}); {} without the rows file.
	static Dictionary lash_binds(const String &p_gender, const Ref<ArrayMesh> &p_body);
	// Like brows(); the info is appended to the brows' one.
	static Dictionary lashes(const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values, const Dictionary &p_binds, double p_length, double p_curl, double p_thickness);
};

} // namespace godot

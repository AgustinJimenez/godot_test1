#pragma once

// The calculations of tests/manual/humans/human_body_lab.gd around hair and body meshes: what the hair builder is asked for, how many hairs came out, the scalp
// weights for the skin shader, baking the blend shapes a mesh shows, and the foot length. The lab keeps the nodes, the worker thread and the UI.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class HumanLabHair : public RefCounted {
	GDCLASS(HumanLabHair, RefCounted)

protected:
	static void _bind_methods();

public:
	// The HumanHair parameters for one build. p_lod_row: [share of hairs, points cap, width x, beard, wisps] of level p_lod.
	static Dictionary build_params(const Dictionary &p_style, const Dictionary &p_zones, bool p_preview, const String &p_gender, int64_t p_lod, const Array &p_lod_row, double p_strand_scale);
	// The head hairs of a built mesh with p_vertices vertices in all (the beard is not head hair).
	static int64_t real_hairs(const Ref<ArrayMesh> &p_built, int64_t p_vertices);
	static Color brow_colour_for(const Color &p_head);
	// The scalp weights of the hair mesh as a texture of the skin material; p_body_vertices is only printed.
	static void upload_scalp(const Ref<ShaderMaterial> &p_skin, const Ref<ArrayMesh> &p_built, int64_t p_body_vertices);
	// The instance's mesh with every blend shape it shows baked in by HumanHair (the mesh itself when none shows).
	static Ref<ArrayMesh> shaped_mesh(MeshInstance3D *p_instance);
	// The same, keeping every surface's arrays and materials and leaving no shapes: the cloth solver reads only the base vertices.
	static Ref<ArrayMesh> baked_mesh(MeshInstance3D *p_instance);
	// "" (the base) and each of p_feet_keys at full weight -> the left foot's length (m).
	static Dictionary measure_feet(const Ref<ArrayMesh> &p_body, const PackedStringArray &p_feet_keys);
};

} // namespace godot

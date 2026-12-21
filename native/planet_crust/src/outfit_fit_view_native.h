#pragma once

// Native ports of ui/outfit_fit/visualization.gd, body_occlusion.gd and presentation.gd: the body contact cache and the temporary clipping-colour meshes, the
// body triangles hidden under rigid opaque garments, and the Character Creator's diagnostic materials. Imported body and garment meshes stay untouched.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class OutfitFitVisualization : public RefCounted {
	GDCLASS(OutfitFitVisualization, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary build_body_triangle_grid(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, double p_cell_size);
	static PackedColorArray clipping_colors(const PackedVector3Array &p_world_vertices, const Array &p_arrays, const PackedInt32Array &p_component_indices, const Array &p_body_triangles,
			const Dictionary &p_body_grid, double p_cell_size, double p_normal_sign, Dictionary p_clipped_vertices, Dictionary p_debug_vertices, const Variant &p_clipped_triangles = Variant());
	static void apply_body_clipping_colors(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, const Dictionary &p_clipped_vertices, const Dictionary &p_debug_vertices, bool p_filter_to_selection);
	static void apply_body_occlusion(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, const Dictionary &p_occluded);
};

class OutfitFitBodyOcclusion : public RefCounted {
	GDCLASS(OutfitFitBodyOcclusion, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary compute(Node3D *p_outfit_root, const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_grid, double p_cell_size, double p_normal_sign);
	static Dictionary refresh(Object *p_body, const Ref<ArrayMesh> &p_source, Node3D *p_outfit_root, const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_grid,
			double p_cell_size, double p_normal_sign, bool p_visualize_clipping, bool p_force_compute, const Callable &p_rebuild_geometry, const Dictionary &p_existing);
	static TypedArray<Dictionary> encode(const Dictionary &p_occluded);
	static Dictionary decode(const Variant &p_records, int64_t p_body_surface_count);
};

class OutfitFitPresentation : public RefCounted {
	GDCLASS(OutfitFitPresentation, RefCounted)

protected:
	static void _bind_methods();

public:
	static void apply_body_debug_material(MeshInstance3D *p_mesh, bool p_debug_colors, bool p_show_clipping, bool p_has_selection);
	static void apply_outfit_materials(Node3D *p_root, const Ref<Shader> &p_discard_shader, bool p_debug_colors, bool p_show_clipping, const Dictionary &p_selected);
	static Ref<StandardMaterial3D> debug_material(const Color &p_color);
};

} // namespace godot

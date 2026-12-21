#pragma once

// Native ports of ui/outfit_fit/components.gd, layers.gd and solver.gd: the disconnected topology pieces inside imported mesh surfaces and the constraints that keep
// them whole, the authored order of garment layers and how intersections between them are resolved, and the body-contact and garment-layer fitting pipeline.
// The fitting screen (editor.gd) owns preview state and interaction; these mutate the mesh state dictionaries and the automatic offset arrays they are given.

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class OutfitFitComponents : public RefCounted {
	GDCLASS(OutfitFitComponents, RefCounted)

protected:
	static void _bind_methods();

public:
	static TypedArray<Dictionary> clothing_surfaces(const Dictionary &p_mesh_states);
	static TypedArray<Dictionary> surface_components(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface);
	static PackedInt32Array vertex_indices(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface, int64_t p_component);
	static Dictionary vertex_set(const Dictionary &p_surface, int64_t p_component);
	static bool is_clothing_surface(const Ref<Material> &p_material);
	static Ref<StandardMaterial3D> dot_material(const Color &p_color);
	static Dictionary rebuild_preview_mesh(const Ref<Mesh> &p_source, Array p_surfaces, const String &p_mesh_key, const Dictionary &p_clipping_colors, bool p_visualize_clipping,
			const Dictionary &p_isolation, const Callable &p_deform_vertices);
	static int64_t source_surface_index(const Ref<Mesh> &p_mesh, int64_t p_rendered);
	static int64_t synchronize_auto_offset_seams(const Dictionary &p_mesh_states, Dictionary p_offsets, const String &p_filter_mesh = String(), int64_t p_filter_surface = -1);
	static int64_t synchronize_auto_offset_constraints(const Dictionary &p_mesh_states, Dictionary p_offsets, const String &p_filter_mesh = String(), int64_t p_filter_surface = -1);
	static Vector3 center(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface, int64_t p_component);
};

class OutfitFitLayers : public RefCounted {
	GDCLASS(OutfitFitLayers, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary compute_authored_order(const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_body_cell_size, double p_body_normal_sign, double p_search_radius);
	static int64_t resolve_pass(const Dictionary &p_mesh_states, Dictionary p_offsets, const Dictionary &p_authored_order, const Dictionary &p_context, const String &p_filter_mesh = String(),
			int64_t p_filter_surface = -1, int64_t p_filter_component = -1, int64_t p_target_level = -1);
	static TypedArray<Dictionary> surface_components(const Array &p_arrays);
	static TypedArray<Dictionary> surface_layer_components(const Array &p_arrays);
};

class OutfitFitSolver : public RefCounted {
	GDCLASS(OutfitFitSolver, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary run(const Dictionary &p_context, double p_clearance, const String &p_filter_mesh = String(), int64_t p_filter_surface = -1, int64_t p_filter_component = -1);
};

} // namespace godot

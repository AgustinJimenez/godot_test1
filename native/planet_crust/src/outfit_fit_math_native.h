#pragma once

// Native ports of the pure parts of the outfit fitting screen (ui/outfit_fit/geometry.gd, grid_sampler.gd and profile_codec.gd): geometry queries shared by contact
// fitting and penetration visualization, one representative garment vertex per grid cell, and the compact JSON form of the per-vertex fit layer.

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class OutfitFitGeometry : public RefCounted {
	GDCLASS(OutfitFitGeometry, RefCounted)

protected:
	static void _bind_methods();

public:
	static PackedColorArray solid_colors(int64_t p_count, const Color &p_color);
	static PackedStringArray vertex_regions(MeshInstance3D *p_mesh, const Array &p_arrays);
	static String triangle_region(const PackedStringArray &p_regions, const PackedInt32Array &p_indices);
	static bool is_leg_surface(const PackedStringArray &p_regions);
	static double clipping_error(double p_signed_distance, double p_clearance, bool p_intersects, double p_minimum_push);
	static Dictionary closest_body_projection(const Vector3 &p_point, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_search_radius, double p_body_normal_sign, const String &p_required_region = String());
	static Dictionary outer_body_projection(const Vector3 &p_point, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_search_radius, double p_body_normal_sign, const String &p_required_region = String());
	static PackedVector3Array smooth_offsets(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, const PackedVector3Array &p_offsets, int64_t p_iterations, double p_blend);
	static Vector3 closest_point_on_triangle(const Vector3 &p_point, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c);
	static bool triangles_intersect(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Vector3 &p_d, const Vector3 &p_e, const Vector3 &p_f);
	static Dictionary find_intersections(const PackedVector3Array &p_world_vertices, const PackedInt32Array &p_indices, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_body_normal_sign);
	static Vector3i grid_cell(const Vector3 &p_point, double p_size);
	static PackedVector3Array skin_vertices_world(MeshInstance3D *p_mesh, const Array &p_arrays);
};

class OutfitFitGridSampler : public RefCounted {
	GDCLASS(OutfitFitGridSampler, RefCounted)

protected:
	static void _bind_methods();

public:
	static TypedArray<Dictionary> sample(const Dictionary &p_mesh_states, double p_spacing);
};

class OutfitFitProfileCodec : public RefCounted {
	GDCLASS(OutfitFitProfileCodec, RefCounted)

protected:
	static void _bind_methods();

public:
	static String safe_id(const String &p_value);
	static TypedArray<Dictionary> encode_auto_offsets(const Dictionary &p_auto_surface_offsets, const Dictionary &p_mesh_states);
	static int64_t decode_auto_offsets(const Array &p_records, const Dictionary &p_mesh_states, Dictionary p_auto_surface_offsets);
};

} // namespace godot

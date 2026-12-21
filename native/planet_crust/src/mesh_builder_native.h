#pragma once

// Native port of systems/world_gen/mesh_builder.gd: builds low-poly meshes out of flat-shaded triangles with a colour per vertex. Every triangle has its own
// three vertices, so it keeps its own normal and the model shows its facets. `xf` is applied to everything added after it is set.

#include <array>

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class MeshBuilder : public RefCounted {
	GDCLASS(MeshBuilder, RefCounted)

public:
	enum Cap { CAP_TOP = 1, CAP_BOTTOM = 2 };

private:
	Transform3D xf;
	bool leaf_cards = true; // broadleaf crowns as cards of many small leaves in the realistic look
	bool detailed = false; // finer geometry for the realistic look: rounder rings, 4x the blob facets
	bool leafless = false; // a debug look: tree builders leave their leaves out (bare branches and trunk)
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedByteArray custom; // smooth per-vertex colour (CUSTOM0) for the smooth terrain
	PackedByteArray custom1; // what the ground is made of (CUSTOM1)
	PackedByteArray custom2; // where stones lie (CUSTOM2)
	PackedFloat32Array custom3; // metres a vertex moves up to lie on the coarser tile (CUSTOM3)
	PackedVector2Array uvs; // only leaves have them (see add_tri_uv); everything else is (0, 0)
	PackedVector2Array uv2s; // a leaf's own random numbers (its veins), same corners as uvs

	PackedVector3Array smoothed_normals() const;

protected:
	static void _bind_methods();

public:
	int triangle_count() const { return (int)(vertices.size() / 3); }
	void reset();
	void add_tri(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_color_a, const Variant &p_color_b = Variant(), const Variant &p_color_c = Variant());
	void add_tri_uv(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_color_a, const Color &p_color_b, const Color &p_color_c, const Vector2 &p_uv_a, const Vector2 &p_uv_b, const Vector2 &p_uv_c, const Vector2 &p_leaf_dice = Vector2());
	void add_quad(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Vector3 &p_d, const Color &p_color);
	void add_frustum(const Vector3 &p_base, double p_height, double p_r0, double p_r1, int p_sides, const Color &p_color_bottom, const Color &p_color_top, const Ref<RandomNumberGenerator> &p_rng = Ref<RandomNumberGenerator>(), double p_jitter = 0.0, int p_caps = 0);
	void add_blob(const Vector3 &p_center, const Vector3 &p_radius, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng, double p_lumpiness = 0.18);
	void add_rock(const Vector3 &p_center, const Vector3 &p_radius, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng, int p_cuts = 7);
	void add_tri_smooth(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_flat, const Array &p_normals, const Array &p_smooth);
	// The same from plain arrays of three (native callers: no Variant arrays per triangle).
	void add_tri_smooth_n(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_flat, const Vector3 *p_normals, const Color *p_smooth);
	void append_smooth(const PackedVector3Array &p_vertices, const PackedVector3Array &p_normals, const PackedColorArray &p_flat, const PackedByteArray &p_smooth_bytes, const PackedByteArray &p_material_bytes = PackedByteArray(), const PackedByteArray &p_place_bytes = PackedByteArray(), const PackedFloat32Array &p_morph = PackedFloat32Array());
	void append_water(const PackedVector3Array &p_vertices, const PackedVector3Array &p_normals, const PackedColorArray &p_colors, const PackedVector2Array &p_uvs = PackedVector2Array());
	Ref<ArrayMesh> commit();
	void add_leaf_cards(const Vector3 &p_center, const Vector3 &p_radius, int p_count, double p_size, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng);

	Transform3D get_xf() const { return xf; }
	void set_xf(const Transform3D &p_value) { xf = p_value; }
	bool get_leaf_cards() const { return leaf_cards; }
	void set_leaf_cards(bool p_value) { leaf_cards = p_value; }
	bool get_detailed() const { return detailed; }
	void set_detailed(bool p_value) { detailed = p_value; }
	bool get_leafless() const { return leafless; }
	void set_leafless(bool p_value) { leafless = p_value; }
};

} // namespace godot

VARIANT_ENUM_CAST(godot::MeshBuilder::Cap);

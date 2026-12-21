#pragma once

// Native port of characters/cloth_setup.gd: the GPU cloth solver set up from a garment's recipe (docs/superpowers/specs/2026-11-26-garment-recipes-design.md).
// The solver itself is the addon's GDScript (GPUClothSolver): it is configured through its properties, so no header of it is needed.

#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class ClothSetup : public RefCounted {
	GDCLASS(ClothSetup, RefCounted)

protected:
	static void _bind_methods();

public:
	static String garments_dir();
	static String outfits_dir();
	static int covered_tex_width();
	static Variant materials();
	static Dictionary load_recipe(const String &p_garment_name);
	static Dictionary load_outfit(const String &p_outfit_name);
	static bool is_simulated(const Dictionary &p_garment);
	static String shader_path(const Dictionary &p_garment);
	static void apply_covered(const Array &p_garments, const Array &p_meshes, const Array &p_materials);
	static Ref<ImageTexture> bump_texture(const Ref<Mesh> &p_mesh, int p_passes = 60);
	static double footwear_lift(const Array &p_garments);
	static PackedStringArray outfit_names();
	static void configure(Object *p_solver, const Dictionary &p_garment);
	static Array limb_bend(const Vector3 &p_root, const Vector3 &p_middle, const Vector3 &p_end);
	static void connect_peers(const Array &p_solvers);
	static Object *sleeve_solver(const Array &p_solvers);
};

} // namespace godot

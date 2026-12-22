#pragma once

// The leaf shapes and mushroom clumps the plant labs use (were systems/world_gen/flora/plant_leaf_shapes.gd and plant_ground_builders.gd). A leaf lives in
// "leaf space": x across (the leaf is 1 / aspect wide), y along from the stalk (0) to the tip (1).

#include "mesh_builder_native.h"
#include "plant_species_native.h"

#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class PlantLeafShapes : public RefCounted {
	GDCLASS(PlantLeafShapes, RefCounted)

protected:
	static void _bind_methods();

public:
	static PackedVector2Array outline(const Ref<PlantSpecies> &p_species, bool p_detailed);
	static PackedVector2Array outline_for(int p_shape, double p_aspect, int p_lobes, int p_edge, bool p_detailed);
	static void add_leaf_card(const Ref<MeshBuilder> &p_builder, const Vector3 &p_base, const Vector3 &p_axis, const Vector3 &p_normal, double p_length, const Color &p_base_color,
			const Color &p_tip_color, double p_dice, double p_look);
	static void add_leaf(const Ref<MeshBuilder> &p_builder, const PackedVector2Array &p_outline, const Vector3 &p_base, const Vector3 &p_axis, const Vector3 &p_normal, double p_length,
			double p_fold, double p_curl, const Color &p_base_color, const Color &p_tip_color, double p_asym, double p_skew, double p_width, const Vector2 &p_dice);
	static PackedVector2Array smooth_outline(const PackedVector2Array &p_outline, double p_sharp);
	static double card_look(int p_shape, double p_aspect, int p_lobes, int p_edge);
};

class PlantGroundBuilders : public RefCounted {
	GDCLASS(PlantGroundBuilders, RefCounted)

protected:
	static void _bind_methods();

public:
	static TypedArray<Dictionary> mushroom_layout(const Ref<PlantSpecies> &p_species, const Ref<RandomNumberGenerator> &p_rng);
	static void mushroom(const Ref<MeshBuilder> &p_builder, const Ref<PlantSpecies> &p_species, const Ref<RandomNumberGenerator> &p_rng);
};

} // namespace godot

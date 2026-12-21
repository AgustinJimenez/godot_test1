#pragma once

// ItemCollider in native code (it was GDScript): the real surface of an item for the grip: a static body made of the item's own triangles (a concave shape, so a medikit's handle
// stays a hole the fingers can go through), on its own physics layer that nothing else collides with. `distance()` is the distance from a point in the world to that surface, from
// one shape query (or, when ItemSurfaceNative has the same triangles, from its bounding volume tree): the size of the distance only, inside or outside comes from a hull or a stand-in.

#include <godot_cpp/classes/physics_shape_query_parameters3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/variant/transform3d.hpp>

namespace godot {

class ItemCollider : public StaticBody3D {
	GDCLASS(ItemCollider, StaticBody3D)

	Ref<PhysicsShapeQueryParameters3D> _params;
	int layer_bit = LAYER_BIT_VALUE;
	int hull_layer_bit = HULL_LAYER_BIT_VALUE;
	StaticBody3D *hull_body = nullptr; // a convex hull of the whole item, on its own layer, to tell inside from outside (null: not wanted, the item is not convex)
	Ref<RefCounted> native; // the item's triangles in C++ (ItemSurfaceNative); null: the physics bodies answer

protected:
	static void _bind_methods();

public:
	static constexpr int LAYER_BIT_VALUE = 128; // physics layer 8: the grip surfaces of the item in the hand
	static constexpr int WORLD_LAYER_BIT_VALUE = 512; // physics layer 10: the grip surfaces of items lying in the world
	static constexpr int HULL_LAYER_BIT_VALUE = 256; // physics layer 9: the convex hulls the inside / outside test uses (of the item in the hand)
	static constexpr int WORLD_HULL_LAYER_BIT_VALUE = 1024; // physics layer 11: the same for items in the world
	static constexpr double MARGIN_VALUE = 0.08; // m: the farthest the distance is measured; beyond it `distance()` returns this
	static constexpr int RAY_CROSSINGS_VALUE = 16; // the most surfaces `is_inside_mesh` counts
	static constexpr double RAY_LENGTH_VALUE = 1.0; // m: past the largest item

	ItemCollider();

	int get_layer_bit() const { return layer_bit; }
	void set_layer_bit(int p_value) { layer_bit = p_value; }
	int get_hull_layer_bit() const { return hull_layer_bit; }
	void set_hull_layer_bit(int p_value) { hull_layer_bit = p_value; }
	Object *get_hull_body() const { return hull_body; }
	void set_hull_body(Object *p_value) { hull_body = Object::cast_to<StaticBody3D>(p_value); }
	Ref<RefCounted> get_native() const { return native; }
	void set_native(const Ref<RefCounted> &p_value) { native = p_value; }

	// A collider for `model` (a drawn item): its triangles in the model's own frame, cached under `key`. Not in the tree yet.
	static ItemCollider *build(Node3D *p_model, const StringName &p_key, bool p_with_hull = false, bool p_in_world = false);
	bool is_inside(const Vector3 &p_world_point) const;
	bool is_inside_mesh(const Vector3 &p_world_point) const;
	double signed_distance(const Vector3 &p_world_point) const;
	void place(const Transform3D &p_model_transform);
	double distance(const Vector3 &p_world_point) const;
};

} // namespace godot

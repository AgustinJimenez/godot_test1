#pragma once

// ItemSurfaceNative: the real surface of the item in the hand (actors/player/items/item_collider.gd), measured in C++ instead of by physics queries.
//
// The grip closes the hand's fingers until their skin touches the item, and for that asks, for every skin vertex of every finger, every frame, how far it is from the item's triangles and whether it is
// inside the item. Each such question was a physics shape query from GDScript (about ten microseconds, a few thousand a frame). Here the triangles are in a bounding volume tree, so the distance is a
// tree walk, and the whole finger is one call. The numbers are the same ones: the distance to the nearest triangle (exact: the physics query's own answer was good to a few tenths of a millimetre), the
// item's convex hull (built once), and the ray parity through the triangles for hollows the hull fills. The GDScript (`ItemCollider`, `PlayerHandHoldIKModifier._surface`) stays the reference and is used when
// this class is not built; `hand_grab_lab` compares the two (`CLIPCMP=1`).
//
//   var surface := ItemSurfaceNative.new()
//   surface.setup(faces, with_hull)        # the item's triangles in its own frame (3 vertices each)
//   surface.place(transform)               # where the item is in the world, every frame it moves
//   surface.distance(world_point, margin)  # up to `margin`
//   surface.bone_gaps(...)                 # a finger's three bones' nearest signed gaps (negative: inside)

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class ItemSurfaceNative : public RefCounted {
	GDCLASS(ItemSurfaceNative, RefCounted)

	struct Triangle {
		Vector3 a, b, c;
	};
	struct Node {
		Vector3 low, high;
		int left = -1; // child nodes (an inner node)
		int right = -1;
		int first = 0; // the triangles first .. first + count of `order` (a leaf)
		int count = 0;
	};
	struct HullPlane {
		Vector3 normal;
		double offset = 0.0;
	};

	std::vector<Triangle> triangles;
	std::vector<int> order;
	std::vector<Node> nodes;
	std::vector<HullPlane> hull;
	bool has_hull = false;
	int hull_state = 0; // 0 built, 1 too few points, 2 flat, 3 no first plane, 4 not solid, 5 gave up (too many faces)
	Transform3D to_world;
	Transform3D to_local;

	int build_node(int p_from, int p_to);
	void build_hull(const PackedVector3Array &p_points);
	bool ray_closest(const Vector3 &p_origin, const Vector3 &p_direction, double p_length, double &r_t) const;

protected:
	static void _bind_methods();

public:
	void setup(const PackedVector3Array &p_faces, bool p_with_hull);
	void place(const Transform3D &p_transform);
	bool is_ready() const { return !nodes.empty(); }
	bool has_convex_hull() const { return has_hull; }
	int hull_status() const { return hull_state; }
	double distance(const Vector3 &p_world_point, double p_margin) const;
	bool is_inside_hull(const Vector3 &p_world_point) const;
	bool is_inside_mesh(const Vector3 &p_world_point, int p_max_crossings, double p_ray_length) const;
	// `_surface` for a finger's points (skeleton space; `p_to_world` the skeleton's global transform): for each of the finger's three bones the smallest signed gap of its points to the item (the distance, negative
	// where the point is inside: inside the stand-in capsule round the grip area (`p_center` +- `p_half_axis`, `p_grip_radius`), and the hull, and, further than `p_mesh_check` from the surface, an odd number
	// of triangle crossings), infinity where a bone has no point.
	PackedFloat32Array bone_gaps(const Transform3D &p_to_world, const PackedVector3Array &p_points, const PackedInt32Array &p_bones, const Vector3 &p_center, const Vector3 &p_half_axis, double p_grip_radius,
			double p_margin, double p_mesh_check) const;
};

} // namespace godot

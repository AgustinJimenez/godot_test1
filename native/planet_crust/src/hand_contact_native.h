#pragma once

// HandContactNative: the measuring half of the hand's grip (actors/player/climb/hand_hold_ik_modifier.gd), in native code.
//
// The grip closes each finger bone until its real skinned skin touches the item's mesh. For that the modifier needs, every few frames, the position of
// every skin vertex of the hand's fingers in the CURRENT pose (a weighted sum over its bone influences: about 1,600 vertices, a millisecond in GDScript)
// and then, per bone, the nearest of them to the item. The distance to the item (physics queries on the item's collider) stays in GDScript;
// this class does the skinning and the minimum per bone. The GDScript is the reference and is used when this class is not built:
// `hand_grab_lab --native-check` compares the two.
//
//   var contact := HandContactNative.new()
//   contact.setup(vertices, finger_of, joint_of, influence_start, influence_bone, influence_bind, influence_weight)
//   var positions := contact.skinned(finger, poses)       # poses: Array of Transform3D, the skeleton's global poses by bone index
//   var bones := contact.bones(finger)                    # for each position, the bone of the finger it is on (0, 1, 2; the tip counts as 2)
//   var nearest := contact.nearest_per_bone(finger, distances)   # distances: one per position; the smallest per bone (INF where none)

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class HandContactNative : public RefCounted {
	GDCLASS(HandContactNative, RefCounted)

	static constexpr int FINGERS = 5;

	struct Influence {
		int bone = 0;
		Transform3D bind;
		float weight = 0.0f;
	};
	struct Vertex {
		Vector3 rest;
		Vector3 normal; // the vertex's rest normal (zero when setup was not given them)
		int bone_of_finger = 0; // 0..2
		int first = 0; // first influence
		int count = 0;
		float weight_sum = 0.0f;
	};

	std::vector<Vertex> per_finger[FINGERS]; // only the vertices whose weights add up to at least a half
	std::vector<Influence> influences;

protected:
	static void _bind_methods();

public:
	// vertices: the rest position of each skin vertex; finger_of: 0..4 (Index, Middle, Ring, Pinky, Thumb); joint_of: the joint (bone index in its chain) of the vertex's strongest bone;
	// influence_start: size vertices + 1, where each vertex's influences start; influence_bone / influence_bind (12 floats each: the basis' columns then the origin) / influence_weight.
	void setup(const PackedVector3Array &p_vertices, const PackedInt32Array &p_finger_of, const PackedInt32Array &p_joint_of, const PackedInt32Array &p_influence_start,
			const PackedInt32Array &p_influence_bone, const PackedFloat32Array &p_influence_bind, const PackedFloat32Array &p_influence_weight, const PackedVector3Array &p_normals = PackedVector3Array());
	PackedVector3Array skinned(int p_finger, const Array &p_poses) const;
	PackedVector3Array skinned_normals(int p_finger, const Array &p_poses) const; // the normals as the pose skins them (the sum of each influence's bind and pose turn of the rest normal, weighted), unit length
	PackedInt32Array bones(int p_finger) const;
	PackedFloat32Array nearest_per_bone(int p_finger, const PackedFloat32Array &p_distances) const;
	int vertex_count(int p_finger) const;
	// `PlayerHandHoldIKModifier.skin_clipping`'s search, the same line for line: p_parts maps a name ("Thumb", "Index", ..., "Palm") to [positions, normals, joints]; p_pairs is an Array of [a, b] names; for each pair and each
	// direction, how far a's skin is under b's (the nearest b vertex within p_reach, the two surfaces facing each other, not off to the side of that vertex by more than p_sideways). Returns the same Dictionary:
	// "a>b" the deepest in mm, "a>b@" [a's joint, b's joint], "a>b^" the way out, "worst" and "worst_pair".
	// `PlayerHandHoldIKModifier.palm_clipping` for one digit: p_positions / p_bones as `skinned` / `bones` return them, the palm's surface points and normals (palm side only). For every skin point of the finger's
	// middle and end bones, the nearest palm point within 2 cm, and how far below that point's surface (along its normal) the skin is. Returns {"deepest" (m), "over_one" (points deeper than 1 mm), "over_three",
	// "per_bone" (mm, three), "points" (the deeper than 1 mm)}.
	Dictionary palm_depths(const PackedVector3Array &p_positions, const PackedInt32Array &p_bones, const PackedVector3Array &p_surface_points, const PackedVector3Array &p_surface_normals) const;
	// The skeleton's global poses of `p_bones` as the `poses` array the skinning calls take (identity for the other bones): what `PlayerHandHoldIKModifier._contact_poses` collected bone by bone in script.
	Array poses_from(Skeleton3D *p_skeleton, const PackedInt32Array &p_bones) const;
	Dictionary clip_pairs(const Dictionary &p_parts, const Array &p_pairs, double p_reach, double p_sideways) const;
};

} // namespace godot

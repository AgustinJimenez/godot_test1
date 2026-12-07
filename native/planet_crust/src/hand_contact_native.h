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
#include <godot_cpp/variant/array.hpp>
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
			const PackedInt32Array &p_influence_bone, const PackedFloat32Array &p_influence_bind, const PackedFloat32Array &p_influence_weight);
	PackedVector3Array skinned(int p_finger, const Array &p_poses) const;
	PackedInt32Array bones(int p_finger) const;
	PackedFloat32Array nearest_per_bone(int p_finger, const PackedFloat32Array &p_distances) const;
	int vertex_count(int p_finger) const;
};

} // namespace godot

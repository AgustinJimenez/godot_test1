#include "hand_contact_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <limits>

using namespace godot;

void HandContactNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "vertices", "finger_of", "joint_of", "influence_start", "influence_bone", "influence_bind", "influence_weight"), &HandContactNative::setup);
	ClassDB::bind_method(D_METHOD("skinned", "finger", "poses"), &HandContactNative::skinned);
	ClassDB::bind_method(D_METHOD("bones", "finger"), &HandContactNative::bones);
	ClassDB::bind_method(D_METHOD("nearest_per_bone", "finger", "distances"), &HandContactNative::nearest_per_bone);
	ClassDB::bind_method(D_METHOD("vertex_count", "finger"), &HandContactNative::vertex_count);
}

void HandContactNative::setup(const PackedVector3Array &p_vertices, const PackedInt32Array &p_finger_of, const PackedInt32Array &p_joint_of, const PackedInt32Array &p_influence_start,
		const PackedInt32Array &p_influence_bone, const PackedFloat32Array &p_influence_bind, const PackedFloat32Array &p_influence_weight) {
	for (int f = 0; f < FINGERS; f++) {
		per_finger[f].clear();
	}
	influences.clear();
	const int64_t n = p_vertices.size();
	if (p_finger_of.size() != n || p_joint_of.size() != n || p_influence_start.size() != n + 1) {
		ERR_FAIL_MSG("HandContactNative.setup: the arrays do not fit each other");
	}
	const int64_t m = p_influence_bone.size();
	if (p_influence_weight.size() != m || p_influence_bind.size() != m * 12) {
		ERR_FAIL_MSG("HandContactNative.setup: the influence arrays do not fit each other");
	}
	influences.resize(m);
	for (int64_t i = 0; i < m; i++) {
		Influence &in = influences[i];
		in.bone = p_influence_bone[i];
		in.weight = p_influence_weight[i];
		const float *b = p_influence_bind.ptr() + i * 12;
		in.bind.basis = Basis(Vector3(b[0], b[1], b[2]), Vector3(b[3], b[4], b[5]), Vector3(b[6], b[7], b[8])); // (columns)
		in.bind.origin = Vector3(b[9], b[10], b[11]);
	}
	for (int64_t v = 0; v < n; v++) {
		const int finger = p_finger_of[v];
		if (finger < 0 || finger >= FINGERS) {
			continue;
		}
		Vertex vertex;
		vertex.rest = p_vertices[v];
		vertex.bone_of_finger = std::min(std::max(p_joint_of[v], 0), 2);
		vertex.first = p_influence_start[v];
		vertex.count = p_influence_start[v + 1] - p_influence_start[v];
		for (int k = 0; k < vertex.count; k++) {
			vertex.weight_sum += influences[vertex.first + k].weight;
		}
		if (vertex.weight_sum >= 0.5f) { // (the same vertices the script measures: lightly weighted ones are not the finger's)
			per_finger[finger].push_back(vertex);
		}
	}
}

PackedVector3Array HandContactNative::skinned(int p_finger, const Array &p_poses) const {
	PackedVector3Array out;
	ERR_FAIL_INDEX_V(p_finger, FINGERS, out);
	const std::vector<Vertex> &vertices = per_finger[p_finger];
	out.resize(vertices.size());
	const int64_t pose_count = p_poses.size();
	std::vector<Transform3D> poses(pose_count);
	for (int64_t i = 0; i < pose_count; i++) {
		poses[i] = p_poses[i];
	}
	for (size_t v = 0; v < vertices.size(); v++) {
		const Vertex &vertex = vertices[v];
		Vector3 sum;
		for (int k = 0; k < vertex.count; k++) {
			const Influence &in = influences[vertex.first + k];
			if (in.bone < 0 || in.bone >= pose_count) {
				continue;
			}
			sum += poses[in.bone].xform(in.bind.xform(vertex.rest)) * in.weight;
		}
		out.set(v, sum / vertex.weight_sum);
	}
	return out;
}

PackedInt32Array HandContactNative::bones(int p_finger) const {
	PackedInt32Array out;
	ERR_FAIL_INDEX_V(p_finger, FINGERS, out);
	out.resize(per_finger[p_finger].size());
	for (size_t v = 0; v < per_finger[p_finger].size(); v++) {
		out.set(v, per_finger[p_finger][v].bone_of_finger);
	}
	return out;
}

PackedFloat32Array HandContactNative::nearest_per_bone(int p_finger, const PackedFloat32Array &p_distances) const {
	PackedFloat32Array out;
	out.resize(3);
	for (int i = 0; i < 3; i++) {
		out.set(i, std::numeric_limits<float>::infinity());
	}
	ERR_FAIL_INDEX_V(p_finger, FINGERS, out);
	const std::vector<Vertex> &vertices = per_finger[p_finger];
	const int64_t n = std::min<int64_t>(p_distances.size(), vertices.size());
	for (int64_t v = 0; v < n; v++) {
		const int bone = vertices[v].bone_of_finger;
		if (p_distances[v] < out[bone]) {
			out.set(bone, p_distances[v]);
		}
	}
	return out;
}

int HandContactNative::vertex_count(int p_finger) const {
	ERR_FAIL_INDEX_V(p_finger, FINGERS, 0);
	return (int)per_finger[p_finger].size();
}

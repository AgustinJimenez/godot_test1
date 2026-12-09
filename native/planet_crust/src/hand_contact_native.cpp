#include "hand_contact_native.h"

#include <vector>

#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <limits>

using namespace godot;

void HandContactNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "vertices", "finger_of", "joint_of", "influence_start", "influence_bone", "influence_bind", "influence_weight", "normals"), &HandContactNative::setup, DEFVAL(PackedVector3Array()));
	ClassDB::bind_method(D_METHOD("skinned_normals", "finger", "poses"), &HandContactNative::skinned_normals);
	ClassDB::bind_method(D_METHOD("skinned", "finger", "poses"), &HandContactNative::skinned);
	ClassDB::bind_method(D_METHOD("bones", "finger"), &HandContactNative::bones);
	ClassDB::bind_method(D_METHOD("nearest_per_bone", "finger", "distances"), &HandContactNative::nearest_per_bone);
	ClassDB::bind_method(D_METHOD("vertex_count", "finger"), &HandContactNative::vertex_count);
	ClassDB::bind_method(D_METHOD("clip_pairs", "parts", "pairs", "reach", "sideways"), &HandContactNative::clip_pairs);
	ClassDB::bind_method(D_METHOD("poses_from", "skeleton", "bones"), &HandContactNative::poses_from);
	ClassDB::bind_method(D_METHOD("palm_depths", "positions", "bones", "surface_points", "surface_normals"), &HandContactNative::palm_depths);
}

void HandContactNative::setup(const PackedVector3Array &p_vertices, const PackedInt32Array &p_finger_of, const PackedInt32Array &p_joint_of, const PackedInt32Array &p_influence_start,
		const PackedInt32Array &p_influence_bone, const PackedFloat32Array &p_influence_bind, const PackedFloat32Array &p_influence_weight, const PackedVector3Array &p_normals) {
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
		if (p_normals.size() == n) {
			vertex.normal = p_normals[v];
		}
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

PackedVector3Array HandContactNative::skinned_normals(int p_finger, const Array &p_poses) const {
	PackedVector3Array out;
	ERR_FAIL_INDEX_V(p_finger, FINGERS, out);
	const std::vector<Vertex> &vertices = per_finger[p_finger];
	out.resize(vertices.size());
	const int64_t pose_count = p_poses.size();
	std::vector<Basis> poses(pose_count);
	for (int64_t i = 0; i < pose_count; i++) {
		poses[i] = ((Transform3D)p_poses[i]).basis;
	}
	for (size_t v = 0; v < vertices.size(); v++) {
		const Vertex &vertex = vertices[v];
		Vector3 sum;
		for (int k = 0; k < vertex.count; k++) {
			const Influence &in = influences[vertex.first + k];
			if (in.bone < 0 || in.bone >= pose_count) {
				continue;
			}
			sum += poses[in.bone].xform(in.bind.basis.xform(vertex.normal)) * in.weight;
		}
		out.set(v, sum.normalized());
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


Dictionary HandContactNative::clip_pairs(const Dictionary &p_parts, const Array &p_pairs, double p_reach, double p_sideways) const {
	Dictionary result;
	result["worst"] = 0.0;
	result["worst_pair"] = "";
	const double reach_sq = p_reach * p_reach;
	const double sideways_sq = p_sideways * p_sideways;
	for (int pair_index = 0; pair_index < p_pairs.size(); pair_index++) {
		const Array pair = p_pairs[pair_index];
		for (int flip = 0; flip < 2; flip++) {
			const String a_name = pair[flip];
			const String b_name = pair[1 - flip];
			if (a_name == "Palm") {
				continue; // (the palm is the surface the fingers are measured against)
			}
			if (!p_parts.has(a_name) || !p_parts.has(b_name)) {
				continue;
			}
			const Array a = p_parts[a_name];
			const Array b = p_parts[b_name];
			const PackedVector3Array a_pos_arr = a[0];
			const PackedVector3Array a_nrm_arr = a[1];
			const PackedInt32Array a_joint_arr = a[2];
			const PackedVector3Array b_pos_arr = b[0];
			const PackedVector3Array b_nrm_arr = b[1];
			const PackedInt32Array b_joint_arr = b[2];
			const Vector3 *a_pos = a_pos_arr.ptr();
			const Vector3 *a_nrm = a_nrm_arr.ptr();
			const Vector3 *b_pos = b_pos_arr.ptr();
			const Vector3 *b_nrm = b_nrm_arr.ptr();
			const int32_t *a_joint = a_joint_arr.ptr();
			const int32_t *b_joint = b_joint_arr.ptr();
			const bool a_is_thumb = a_name == "Thumb";
			const bool b_keeps_base = b_name == "Thumb" || b_name == "Palm";
			double deepest = 0.0;
			int where_a = -1;
			int where_b = -1;
			Vector3 out;
			const int64_t a_count = a_pos_arr.size();
			const int64_t b_count = b_pos_arr.size();
			if (b_count == 0) {
				result[a_name + String(">") + b_name] = 0.0;
				Array none;
				none.push_back(-1);
				none.push_back(-1);
				result[a_name + String(">") + b_name + String("@")] = none;
				result[a_name + String(">") + b_name + String("^")] = Vector3();
				continue;
			}
			Vector3 b_low = b_pos[0]; // (b's bounds, `reach` wider: a point outside them has no neighbour within `reach`)
			Vector3 b_high = b_pos[0];
			for (int64_t j = 1; j < b_count; j++) {
				b_low = b_low.min(b_pos[j]);
				b_high = b_high.max(b_pos[j]);
			}
			b_low -= Vector3(p_reach, p_reach, p_reach);
			b_high += Vector3(p_reach, p_reach, p_reach);
			const double cell_size = std::max(p_reach, 0.0005); // (a grid of b's points, `reach` wide cells: the nearest point within `reach` is in the 27 cells round a point's)
			const double inv_cell = 1.0 / cell_size;
			const int nx = std::max(1, (int)std::floor((b_high.x - b_low.x) * inv_cell) + 1);
			const int ny = std::max(1, (int)std::floor((b_high.y - b_low.y) * inv_cell) + 1);
			const int nz = std::max(1, (int)std::floor((b_high.z - b_low.z) * inv_cell) + 1);
			std::vector<int32_t> cell_start((size_t)nx * ny * nz + 1, 0);
			std::vector<int32_t> cell_items;
			{
				std::vector<int32_t> cell_of(b_count, -1);
				for (int64_t jj = 0; jj < b_count; jj++) {
					if (b_joint[jj] == 0 && !b_keeps_base) {
						continue;
					}
					const int gx = std::min(nx - 1, std::max(0, (int)std::floor((b_pos[jj].x - b_low.x) * inv_cell)));
					const int gy = std::min(ny - 1, std::max(0, (int)std::floor((b_pos[jj].y - b_low.y) * inv_cell)));
					const int gz = std::min(nz - 1, std::max(0, (int)std::floor((b_pos[jj].z - b_low.z) * inv_cell)));
					cell_of[jj] = (gz * ny + gy) * nx + gx;
					cell_start[cell_of[jj] + 1]++;
				}
				for (size_t c2 = 1; c2 < cell_start.size(); c2++) {
					cell_start[c2] += cell_start[c2 - 1];
				}
				cell_items.resize(cell_start.back());
				std::vector<int32_t> fill(cell_start.begin(), cell_start.end() - 1);
				for (int64_t jj = 0; jj < b_count; jj++) {
					if (cell_of[jj] >= 0) {
						cell_items[fill[cell_of[jj]]++] = (int32_t)jj;
					}
				}
			}
			for (int64_t i = 0; i < a_count; i++) {
				if (a_joint[i] < 1 && !a_is_thumb) {
					continue; // (a finger's base bone lies in the hand and against its neighbours by itself)
				}
				double nearest = reach_sq;
				int64_t at = -1;
				const Vector3 point = a_pos[i];
				if (point.x < b_low.x || point.y < b_low.y || point.z < b_low.z || point.x > b_high.x || point.y > b_high.y || point.z > b_high.z) {
					continue;
				}
				const int cx = (int)std::floor((point.x - b_low.x) * inv_cell);
				const int cy = (int)std::floor((point.y - b_low.y) * inv_cell);
				const int cz = (int)std::floor((point.z - b_low.z) * inv_cell);
				for (int gz = std::max(cz - 1, 0); gz <= std::min(cz + 1, nz - 1); gz++) {
					for (int gy = std::max(cy - 1, 0); gy <= std::min(cy + 1, ny - 1); gy++) {
						for (int gx = std::max(cx - 1, 0); gx <= std::min(cx + 1, nx - 1); gx++) {
							const int cell = (gz * ny + gy) * nx + gx;
							for (int32_t m = cell_start[cell]; m < cell_start[cell + 1]; m++) {
								const int32_t jj = cell_items[m];
								const double d = (double)point.distance_squared_to(b_pos[jj]);
								if (d < nearest || (d == nearest && at >= 0 && jj < at)) { // (ties go to the lower index, as a plain scan does)
									nearest = d;
									at = jj;
								}
							}
						}
					}
				}
				if (at < 0) {
					continue;
				}
				if (a_nrm[i].dot(b_nrm[at]) > -0.2) { // (the two surfaces must face each other: side by side is not inside)
					continue;
				}
				const double height = (double)(point - b_pos[at]).dot(b_nrm[at]);
				if (height < 0.0 && nearest - height * height > sideways_sq) {
					continue; // (off to the side of that vertex rather than under it)
				}
				if (height < 0.0 && -height > deepest) {
					deepest = -height;
					where_a = a_joint[i];
					where_b = b_joint[at];
					out = b_nrm[at]; // (the way out of b for a's skin)
				}
			}
			const String key = a_name + String(">") + b_name;
			result[key] = deepest * 1000.0;
			Array where;
			where.push_back(where_a);
			where.push_back(where_b);
			result[key + String("@")] = where;
			result[key + String("^")] = out;
			if (deepest * 1000.0 > (double)result["worst"]) {
				result["worst"] = deepest * 1000.0;
				result["worst_pair"] = key;
			}
		}
	}
	return result;
}


Dictionary HandContactNative::palm_depths(const PackedVector3Array &p_positions, const PackedInt32Array &p_bones, const PackedVector3Array &p_surface_points, const PackedVector3Array &p_surface_normals) const {
	Dictionary result;
	double deepest = 0.0;
	int over_one = 0;
	int over_three = 0;
	double per_bone[3] = { 0.0, 0.0, 0.0 };
	PackedVector3Array deep_points;
	const Vector3 *positions = p_positions.ptr();
	const int32_t *bones = p_bones.ptr();
	const Vector3 *surface = p_surface_points.ptr();
	const Vector3 *normals = p_surface_normals.ptr();
	const int64_t n = std::min<int64_t>(p_positions.size(), p_bones.size());
	const int64_t m = std::min<int64_t>(p_surface_points.size(), p_surface_normals.size());
	for (int64_t i = 0; i < n; i++) {
		const int bone = bones[i];
		if (bone < 1) {
			continue; // (the base bone lies in the hand by itself)
		}
		const Vector3 point = positions[i];
		double nearest = 1e30;
		int64_t at = -1;
		for (int64_t j = 0; j < m; j++) {
			const double d = (double)point.distance_squared_to(surface[j]);
			if (d < nearest) {
				nearest = d;
				at = j;
			}
		}
		if (at < 0 || nearest > 0.0004) { // (more than 2 cm from the palm: not in it)
			continue;
		}
		const double height = (double)(point - surface[at]).dot(normals[at]);
		if (height < 0.0) {
			deepest = std::max(deepest, -height);
			per_bone[std::min(bone, 2)] = std::max(per_bone[std::min(bone, 2)], -height * 1000.0);
			if (-height > 0.001) {
				over_one++;
				deep_points.push_back(point);
			}
			if (-height > 0.003) {
				over_three++;
			}
		}
	}
	result["deepest"] = deepest;
	result["over_one"] = over_one;
	result["over_three"] = over_three;
	PackedFloat32Array bones_out;
	bones_out.push_back((float)per_bone[0]);
	bones_out.push_back((float)per_bone[1]);
	bones_out.push_back((float)per_bone[2]);
	result["per_bone"] = bones_out;
	result["points"] = deep_points;
	return result;
}


Array HandContactNative::poses_from(Skeleton3D *p_skeleton, const PackedInt32Array &p_bones) const {
	Array poses;
	if (p_skeleton == nullptr) {
		return poses;
	}
	const int count = p_skeleton->get_bone_count();
	poses.resize(count);
	const Transform3D identity;
	for (int i = 0; i < count; i++) {
		poses[i] = identity;
	}
	for (int i = 0; i < p_bones.size(); i++) {
		const int bone = p_bones[i];
		if (bone >= 0 && bone < count) {
			poses[bone] = p_skeleton->get_bone_global_pose(bone);
		}
	}
	return poses;
}

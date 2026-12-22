// GPUClothSolver: colliders made from the body mesh, the per-frame packing of bones, pins and colliders, and the peers.
#include "gpu_cloth_native.h"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

using namespace godot;

namespace {

void encode_point(PackedByteArray &r_data, int64_t p_offset, const Vector3 &p_point) {
	r_data.encode_float(p_offset, p_point.x);
	r_data.encode_float(p_offset + 4, p_point.y);
	r_data.encode_float(p_offset + 8, p_point.z);
}

// The body mesh's skin binds as skeleton bones (the body may use another Skin than the cloth).
PackedInt32Array binds_to_bones(const Ref<Skin> &p_skin, Skeleton3D *p_skeleton) {
	PackedInt32Array out;
	out.resize(p_skin->get_bind_count());
	for (int b = 0; b < p_skin->get_bind_count(); b++) {
		int bone = p_skin->get_bind_bone(b);
		if (bone < 0) {
			bone = p_skeleton->find_bone(String(p_skin->get_bind_name(b)));
		}
		out.set(b, bone);
	}
	return out;
}

// Which of a vertex's four weights is the strictly heaviest (-1: none above 0).
int heaviest(const PackedFloat32Array &p_weights, int64_t p_vertex, double &r_weight) {
	int best = -1;
	r_weight = 0.0;
	for (int k = 0; k < 4; k++) {
		const double w = p_weights[p_vertex * 4 + k];
		if (w > r_weight) {
			r_weight = w;
			best = k;
		}
	}
	return best;
}

} // namespace

void GPUClothSolver::find_colliders(Node *p_node) {
	if (Object::cast_to<GPUClothCollider>(p_node) != nullptr) {
		colliders.push_back(p_node->get_instance_id());
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		find_colliders(p_node->get_child(i));
	}
}

// One capsule per bone with enough weighted body vertices (by auto_collider_lod), along bone -> heaviest child, the radius a percentile of the vertices' distances to
// that axis; optionally a cloud of spheres on every Nth vertex.
void GPUClothSolver::build_auto_colliders() {
	MeshInstance3D *body = Object::cast_to<MeshInstance3D>(get_node_or_null(body_mesh));
	if (body == nullptr || body->get_mesh().is_null()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh path doesn't resolve to a valid MeshInstance3D; auto-collider generation skipped.");
		return;
	}
	const Ref<Skin> body_skin = body->get_skin();
	if (body_skin.is_null()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh has no Skin resource; auto-collider generation skipped.");
		return;
	}
	Skeleton3D *bones = skeleton_node();
	const int64_t binds = body_skin->get_bind_count();
	const PackedInt32Array bind_bones = binds_to_bones(body_skin, bones);
	const Dictionary extracted = extract_mesh_data(body->get_mesh());
	const PackedVector3Array vertices = extracted["vertices"];
	const PackedInt32Array vertex_bones = extracted["bones"];
	const PackedFloat32Array weights = extracted["weights"];
	if (vertex_bones.is_empty() || weights.is_empty()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh has no bone weights — can't auto-fit capsules. Skipping.");
		return;
	}
	// each vertex in its bone's rest space (the bind pose is the inverse bind matrix), claimed only when its weight is dominant enough
	const int64_t bone_count = bones->get_bone_count();
	std::vector<std::vector<Vector3>> bone_vertices(bone_count);
	const int64_t vertex_count = vertices.size();
	int64_t skipped_split = 0;
	for (int64_t v = 0; v < vertex_count; v++) {
		double weight = 0.0;
		const int k = heaviest(weights, v, weight);
		if (k < 0 || weight < auto_collider_dominance_threshold) {
			skipped_split++;
			continue;
		}
		const int64_t bind = vertex_bones[v * 4 + k];
		if (bind < 0 || bind >= binds) {
			continue;
		}
		const int bone = bind_bones[bind];
		if (bone < 0) {
			continue;
		}
		bone_vertices[bone].push_back(body_skin->get_bind_pose(bind).xform(vertices[v]));
	}
	if (skipped_split > 0) {
		UtilityFunctions::print(vformat("[GPUCloth] Skipped %d body verts with split weights (heaviest < %.2f). Lower auto_collider_dominance_threshold if too few bones qualify.", skipped_split,
				auto_collider_dominance_threshold));
	}
	if (body_sphere_lod > 0) {
		const int64_t stride = body_sphere_lod == 1 ? 64 : (body_sphere_lod == 2 ? 16 : (body_sphere_lod == 3 ? 4 : 1));
		int64_t spheres = 0;
		int64_t skipped = 0;
		for (int64_t v = 0; v < vertex_count; v += stride) {
			double weight = 0.0;
			const int k = heaviest(weights, v, weight);
			if (k < 0 || weight < auto_collider_dominance_threshold) {
				skipped++;
				continue;
			}
			const int64_t bind = vertex_bones[v * 4 + k];
			if (bind < 0 || bind >= binds) {
				continue;
			}
			const int bone = bind_bones[bind];
			if (bone < 0) {
				continue;
			}
			auto_spheres.push_back({ bone, body_skin->get_bind_pose(bind).xform(vertices[v]), body_sphere_radius });
			spheres++;
		}
		UtilityFunctions::print(vformat("[GPUCloth] Body sphere cloud: %d spheres at LOD %d (step %d, %d skipped split-weight, radius %.3f m)", spheres, body_sphere_lod, stride, skipped,
				body_sphere_radius));
	}
	const int64_t threshold = auto_collider_lod == 1 ? 50 : (auto_collider_lod == 2 ? 10 : (auto_collider_lod == 3 ? 1 : 999999));
	int64_t built = 0;
	const double TOLERANCE = 0.15; // 15 % slop past each capsule end
	for (int bone = 0; bone < bone_count; bone++) {
		const std::vector<Vector3> &here = bone_vertices[bone];
		if ((int64_t)here.size() < threshold) {
			continue;
		}
		const PackedInt32Array children = bones->get_bone_children(bone);
		int best_child = -1;
		int64_t best_count = -1;
		for (int64_t i = 0; i < children.size(); i++) {
			const int c = children[i];
			const int64_t count = c < bone_count ? (int64_t)bone_vertices[c].size() : 0;
			if (count > best_count) {
				best_count = count;
				best_child = c;
			}
		}
		// the axis, in the bone's rest frame (no child: a sphere)
		const Vector3 axis_a;
		Vector3 axis_b = axis_a;
		if (best_child >= 0) {
			axis_b = bones->get_bone_global_rest(bone).affine_inverse().xform(bones->get_bone_global_rest(best_child).origin);
		}
		const Vector3 ab = axis_b - axis_a;
		const double ab2 = ab.length_squared();
		std::vector<float> distances;
		for (const Vector3 &v : here) {
			Vector3 perpendicular;
			if (ab2 > 1e-10) {
				const double t = (double)(v - axis_a).dot(ab) / ab2;
				if (t < -TOLERANCE || t > 1.0 + TOLERANCE) {
					continue; // (outside this bone's segment: a neighbour's)
				}
				perpendicular = v - (axis_a + ab * (real_t)CLAMP(t, 0.0, 1.0));
			} else {
				perpendicular = v - axis_a;
			}
			distances.push_back(perpendicular.length_squared());
		}
		double radius = 0.01;
		if (!distances.empty()) {
			std::sort(distances.begin(), distances.end());
			Vector2 fit((real_t)auto_collider_radius_percentile, (real_t)auto_collider_radius_scale);
			const String name = bones->get_bone_name(bone);
			if (auto_collider_bone_overrides.has(name)) { // (local patch: a garment can need other fits at the hips and on the legs)
				fit = auto_collider_bone_overrides[name];
			}
			const int64_t size = distances.size();
			const int64_t index = CLAMP((int64_t)std::floor((double)size * (double)fit.x), (int64_t)0, size - 1);
			radius = MAX(std::sqrt((double)distances[index]) * (double)fit.y, 0.01);
		}
		auto_colliders.push_back({ bone, best_child >= 0 ? best_child : bone, radius });
		built++;
		UtilityFunctions::print(vformat("[GPUCloth]   capsule for bone '%s' (idx %d) → '%s': %d verts (%d in-range, percentile %.2f), radius %.4f m", bones->get_bone_name(bone), bone,
				best_child >= 0 ? String(bones->get_bone_name(best_child)) : String("<self>"), (int64_t)here.size(), (int64_t)distances.size(), auto_collider_radius_percentile, radius));
	}
	UtilityFunctions::print(vformat("[GPUCloth] Auto-colliders: built %d capsules (LOD %d, threshold %d verts)", built, auto_collider_lod, threshold));
}

// The body decimated by voxel clustering into triangles whose vertices follow one bone each (or, with the preparer and packer callbacks, the exact surface).
void GPUClothSolver::build_collider_mesh() {
	MeshInstance3D *source = Object::cast_to<MeshInstance3D>(get_node_or_null(body_mesh));
	if (source == nullptr || source->get_mesh().is_null()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh path doesn't resolve to a valid MeshInstance3D; triangle mesh collider skipped.");
		return;
	}
	const Ref<Skin> source_skin = source->get_skin();
	if (source_skin.is_null()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh has no Skin resource; triangle mesh collider skipped.");
		return;
	}
	Skeleton3D *bones = skeleton_node();
	const int64_t binds = source_skin->get_bind_count();
	const PackedInt32Array bind_bones = binds_to_bones(source_skin, bones);
	const Dictionary extracted = extract_mesh_data(source->get_mesh());
	const PackedVector3Array vertices = extracted["vertices"];
	const PackedInt32Array indices = extracted["indices"];
	const PackedInt32Array vertex_bones = extracted["bones"];
	const PackedFloat32Array weights = extracted["weights"];
	if (vertices.is_empty() || indices.size() < 3 || vertex_bones.is_empty()) {
		UtilityFunctions::push_warning("[GPUCloth] body_mesh has no usable triangle / bone data; triangle mesh collider skipped.");
		return;
	}
	if (body_collider_preparer.is_valid() && body_collider_packer.is_valid()) {
		Array bind_poses;
		for (int b = 0; b < binds; b++) {
			bind_poses.append(source_skin->get_bind_pose(b));
		}
		PackedStringArray bone_names;
		for (int i = 0; i < bones->get_bone_count(); i++) {
			bone_names.push_back(bones->get_bone_name(i));
		}
		Array shape_vertices;
		PackedFloat32Array shape_weights;
		const Ref<ArrayMesh> array_mesh = source->get_mesh();
		if (array_mesh.is_valid()) {
			const Array shapes = array_mesh->surface_get_blend_shape_arrays(0);
			for (int i = 0; i < array_mesh->get_blend_shape_count(); i++) {
				shape_vertices.append(((Array)shapes[i])[Mesh::ARRAY_VERTEX]);
				shape_weights.push_back(source->get_blend_shape_value(i));
			}
		}
		Dictionary input;
		input["vertices"] = vertices;
		input["indices"] = indices;
		input["bones"] = vertex_bones;
		input["weights"] = weights;
		input["bind_poses"] = bind_poses;
		input["bind_to_bone"] = bind_bones;
		input["bone_names"] = bone_names;
		input["shape_vertices"] = shape_vertices;
		input["shape_weights"] = shape_weights;
		input["relative_shapes"] = array_mesh.is_valid() && array_mesh->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
		native_collider_data = body_collider_preparer.call(input);
		const PackedInt32Array prepared = native_collider_data.get("indices", PackedInt32Array());
		if (prepared.is_empty() || prepared.size() % 3 != 0) {
			UtilityFunctions::push_error("[GPUCloth] Native body contact preparation returned no usable triangles.");
			return;
		}
		collider_tri_count = prepared.size() / 3;
		UtilityFunctions::print(vformat("[GPUCloth] Native body contact: %d triangles", collider_tri_count));
		return;
	}
	// voxel clustering: vertices in one cell collapse to their centroid, the cell's bone the one with the most summed weight
	const int64_t count = vertices.size();
	std::vector<int64_t> remap(count);
	std::vector<Vector3> merged;
	std::vector<int64_t> merged_bind;
	if (body_collider_voxel_resolution <= 0) {
		for (int64_t i = 0; i < count; i++) {
			remap[i] = i;
			merged.push_back(vertices[i]);
			double weight = 0.0;
			const int k = heaviest(weights, i, weight);
			merged_bind.push_back(k >= 0 ? vertex_bones[i * 4 + k] : -1);
		}
	} else {
		Vector3 low = vertices[0];
		Vector3 high = vertices[0];
		for (int64_t i = 0; i < count; i++) {
			low = low.min(vertices[i]);
			high = high.max(vertices[i]);
		}
		const Vector3 span = high - low;
		const double longest = MAX(MAX((double)span.x, (double)span.y), (double)span.z);
		const double inverse = 1.0 / MAX(longest / (double)body_collider_voxel_resolution, 1e-6);
		std::map<std::tuple<int, int, int>, int64_t> cluster_of;
		std::vector<Vector3> sums;
		std::vector<int64_t> sizes;
		std::vector<std::vector<std::pair<int64_t, double>>> votes; // (bind, summed weight), in the order first seen
		for (int64_t i = 0; i < count; i++) {
			const Vector3 v = vertices[i];
			const std::tuple<int, int, int> cell((int)std::floor(((double)v.x - (double)low.x) * inverse), (int)std::floor(((double)v.y - (double)low.y) * inverse),
					(int)std::floor(((double)v.z - (double)low.z) * inverse));
			const auto found = cluster_of.find(cell);
			int64_t ci;
			if (found != cluster_of.end()) {
				ci = found->second;
				sums[ci] += v;
				sizes[ci] += 1;
			} else {
				ci = sums.size();
				cluster_of.emplace(cell, ci);
				sums.push_back(v);
				sizes.push_back(1);
				votes.push_back({});
			}
			remap[i] = ci;
			for (int k = 0; k < 4; k++) {
				const double w = weights[i * 4 + k];
				if (w < 0.05) {
					continue;
				}
				const int64_t bind = vertex_bones[i * 4 + k];
				bool added = false;
				for (auto &vote : votes[ci]) {
					if (vote.first == bind) {
						vote.second += w;
						added = true;
						break;
					}
				}
				if (!added) {
					votes[ci].push_back({ bind, w });
				}
			}
		}
		for (size_t ci = 0; ci < sums.size(); ci++) {
			merged.push_back(sums[ci] / (real_t)sizes[ci]);
			int64_t best = -1;
			double most = 0.0;
			for (const auto &vote : votes[ci]) {
				if (vote.second > most) {
					most = vote.second;
					best = vote.first;
				}
			}
			merged_bind.push_back(best);
		}
	}
	collider_tri_verts.clear();
	const int64_t source_tris = indices.size() / 3;
	int64_t dropped = 0;
	for (int64_t tri = 0; tri < source_tris; tri++) {
		const int64_t m[3] = { remap[indices[tri * 3]], remap[indices[tri * 3 + 1]], remap[indices[tri * 3 + 2]] };
		if (m[0] == m[1] || m[1] == m[2] || m[0] == m[2]) {
			dropped++;
			continue;
		}
		BoneVertex corners[3];
		bool usable = true;
		for (int c = 0; c < 3; c++) {
			const int64_t bind = merged_bind[m[c]];
			if (bind < 0 || bind >= binds || bind_bones[bind] < 0) {
				usable = false;
				break;
			}
			corners[c] = { bind_bones[bind], source_skin->get_bind_pose(bind).xform(merged[m[c]]) };
		}
		if (!usable) {
			dropped++;
			continue;
		}
		collider_tri_verts.insert(collider_tri_verts.end(), corners, corners + 3);
	}
	collider_tri_count = collider_tri_verts.size() / 3;
	UtilityFunctions::print(vformat("[GPUCloth] Mesh collider: %d source tris → %d after decimation (voxel res %d, %d dropped degenerate)", source_tris, collider_tri_count,
			body_collider_voxel_resolution, dropped));
}

// 48 bytes a bind: a row-major 3x4 of bone_global_pose * bind_pose (mesh-local rest -> skeleton-local now).
PackedByteArray GPUClothSolver::pack_bone_matrices() const {
	PackedByteArray data;
	if (!use_skinning) {
		return data;
	}
	data.resize(bind_count * 48);
	data.fill(0);
	for (int64_t b = 0; b < bind_count; b++) {
		const int bone = bind_to_bone[b];
		if (bone < 0) {
			continue;
		}
		const Transform3D m = bone_pose(bone) * skin->get_bind_pose(b);
		for (int row = 0; row < 3; row++) {
			const int64_t at = b * 48 + row * 16;
			data.encode_float(at, m.basis.rows[row][0]);
			data.encode_float(at + 4, m.basis.rows[row][1]);
			data.encode_float(at + 8, m.basis.rows[row][2]);
			data.encode_float(at + 12, m.origin[row]);
		}
	}
	return data;
}

// 16 bytes a pin: the particle's index (as bits) and the marker's smoothed place.
void GPUClothSolver::pack_pin_overrides(PackedByteArray &r_out) const {
	for (size_t i = 0; i < pin_map.size(); i++) {
		r_out.encode_u32(i * 16, pin_map[i].particle);
		encode_point(r_out, i * 16 + 4, pin_map[i].smoothed);
	}
}

// 64 bytes a collider, in the reference frame: the manual ones, then the bone capsules and the sphere cloud (spheres as capsules of no length).
PackedByteArray GPUClothSolver::pack_colliders() const {
	const int64_t total = colliders.size() + auto_colliders.size() + auto_spheres.size();
	PackedByteArray data;
	data.resize(total == 0 ? 64 : total * 64);
	data.fill(0);
	if (total == 0) {
		return data;
	}
	const Transform3D cloth_inverse = ref_node()->get_global_transform().affine_inverse();
	int64_t write = 0;
	for (const uint64_t id : colliders) {
		const GPUClothCollider *collider = Object::cast_to<GPUClothCollider>(ObjectDB::get_instance(id));
		const PackedFloat32Array floats = collider->pack_collider_data(cloth_inverse);
		for (int j = 0; j < 16; j++) {
			data.encode_float(write * 64 + j * 4, floats[j]);
		}
		write++;
	}
	if (use_skinning) {
		for (const Capsule &capsule : auto_colliders) {
			const int64_t at = write * 64;
			encode_point(data, at, bone_pose(capsule.bone_a).origin);
			data.encode_float(at + 12, capsule.radius);
			encode_point(data, at + 16, bone_pose(capsule.bone_b).origin);
			write++;
		}
		for (const Sphere &sphere : auto_spheres) {
			const Vector3 centre = bone_pose(sphere.bone).xform(sphere.local);
			const int64_t at = write * 64;
			encode_point(data, at, centre);
			data.encode_float(at + 12, sphere.radius);
			encode_point(data, at + 16, centre);
			write++;
		}
	}
	return data;
}

// The collider triangles at the current pose: 3 vec4 each.
PackedByteArray GPUClothSolver::pack_collider_tris() {
	if (collider_tri_count == 0) {
		return PackedByteArray();
	}
	Skeleton3D *bones = skeleton_node();
	if (!native_collider_data.is_empty() && body_collider_packer.is_valid()) {
		Array poses;
		for (int i = 0; i < bones->get_bone_count(); i++) {
			poses.append(bone_pose(i));
		}
		return body_collider_packer.call(native_collider_data, poses);
	}
	std::vector<Transform3D> pose(bones->get_bone_count()); // (each bone's once a frame: many triangles share it)
	std::vector<uint8_t> known(bones->get_bone_count(), 0);
	int64_t write = 0;
	for (const BoneVertex &vertex : collider_tri_verts) {
		if (known[vertex.bone] == 0) {
			pose[vertex.bone] = bone_pose(vertex.bone);
			known[vertex.bone] = 1;
		}
		encode_point(collider_tri_bytes, write, pose[vertex.bone].xform(vertex.local));
		collider_tri_bytes.encode_float(write + 12, 0.0);
		write += 16;
	}
	return collider_tri_bytes;
}

// Render thread, until it works: peers' buffers exist only once their own GPU init has run.
void GPUClothSolver::ensure_peer_uniform_sets() {
	if (peer_cloth_solvers.is_empty() || (int64_t)peers.size() == peer_cloth_solvers.size()) {
		return;
	}
	peers.clear();
	for (int64_t i = 0; i < peer_cloth_solvers.size(); i++) {
		const NodePath path = peer_cloth_solvers[i];
		GPUClothSolver *peer = Object::cast_to<GPUClothSolver>(get_node_or_null(path));
		if (peer == nullptr) {
			UtilityFunctions::push_warning(vformat("[GPUCloth] peer_cloth_solvers entry '%s' did not resolve to a GPUClothSolver — skipping.", path));
			continue;
		}
		if (!peer->gpu_init_done) {
			peers.clear(); // (the whole batch next frame)
			return;
		}
		if (peer->ref_node_id != ref_node_id) {
			UtilityFunctions::push_warning(vformat("[GPUCloth] peer '%s' uses a different reference frame (skeleton) — cross-frame peer collision not yet supported, skipping.", path));
			continue;
		}
		const bool proxy = peer->peer_proxy_tri_count > 0;
		const RID peer_indices = proxy ? peer->peer_proxy_indices_buffer : peer->indices_gpu_buffer;
		const int64_t peer_triangles = proxy ? peer->peer_proxy_tri_count : peer->tri_count;
		Peer made;
		made.uniform_set = uniform_set(peer_collide_shader, { make_uniform(0, positions_buffer), make_uniform(1, predicted_buffer), make_uniform(2, peer->positions_buffer),
				make_uniform(3, peer_indices), make_uniform(5, cloth_weights_buffer) });
		made.sanitize_uniform_set = uniform_set(peer_skin_collide_shader, { make_uniform(0, skinned_targets_buffer), make_uniform(2, peer->positions_buffer), make_uniform(3, peer_indices) });
		PackedByteArray push;
		push.resize(32);
		push.fill(0);
		push.encode_u32(0, particle_count);
		push.encode_u32(4, peer_triangles);
		push.encode_float(8, body_collider_thickness);
		push.encode_float(12, collider_friction);
		double side = 0.0;
		if (peer_layer >= 0 && peer->peer_layer >= 0 && peer_layer != peer->peer_layer) {
			side = peer_layer > peer->peer_layer ? 1.0 : -1.0;
		}
		if (side != 0.0) { // (layered: at least a layer's room apart; the proxies' flat facets cut a few mm inside a curved sleeve)
			push.encode_float(8, MAX(body_collider_thickness, layered_peer_thickness));
		}
		push.encode_float(20, side);
		push.encode_float(24, peer->outward_winding());
		push.encode_float(28, MAX(body_collider_thickness * 6.0, 0.03));
		made.push = push;
		peers.push_back(made);
		UtilityFunctions::print(vformat("[GPUCloth] Peer cloth collider wired: %s (%d tris, %s) — both collide + sanitize", peer->get_name(), peer_triangles, proxy ? "proxy" : "full"));
	}
}

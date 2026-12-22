// GPUClothSolver: the lifecycle and the CPU setup (game thread).
#include "gpu_cloth_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

const char *CLOTH_SHADERS = "res://addons/godot_gpu_cloth/shaders/";

PackedByteArray pack_indices(const PackedInt32Array &p_indices) {
	PackedByteArray bytes;
	bytes.resize(p_indices.size() * 4);
	for (int64_t i = 0; i < p_indices.size(); i++) {
		bytes.encode_u32(i * 4, p_indices[i]);
	}
	return bytes;
}

PackedByteArray sized(int64_t p_size) {
	PackedByteArray bytes;
	bytes.resize(p_size);
	bytes.fill(0);
	return bytes;
}

} // namespace

MeshInstance3D *GPUClothSolver::mesh_node() const {
	return Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(mesh_instance_id));
}

Skeleton3D *GPUClothSolver::skeleton_node() const {
	return Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
}

// The node whose transform defines the simulation's frame: the skeleton when rigged, else the solver.
Node3D *GPUClothSolver::ref_node() const {
	return ref_node_id == 0 ? nullptr : Object::cast_to<Node3D>(ObjectDB::get_instance(ref_node_id));
}

ClothPoseTap *GPUClothSolver::get_pose_tap() const {
	return pose_tap_id == 0 ? nullptr : Object::cast_to<ClothPoseTap>(ObjectDB::get_instance(pose_tap_id));
}

Transform3D GPUClothSolver::bone_pose(int p_bone) const {
	const ClothPoseTap *tap = get_pose_tap();
	if (tap != nullptr && p_bone < (int)tap->poses.size()) {
		return tap->poses[p_bone];
	}
	return skeleton_node()->get_bone_global_pose(p_bone);
}

void GPUClothSolver::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (RenderingServer::get_singleton()->get_rendering_device() == nullptr) {
		UtilityFunctions::push_error("[GPUCloth] Requires Vulkan renderer (Forward+ or Mobile). Aborting.");
		return;
	}
	set_process_priority(100);
	UtilityFunctions::print(String::utf8("[GPUCloth] ── Initializing GPUClothSolver ──────────────────────────"));
	initialize();
}

void GPUClothSolver::_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint() || !gpu_init_done) {
		return;
	}
	RenderingServer *server = RenderingServer::get_singleton();
	if (needs_warm_start) {
		server->call_on_render_thread(Callable(this, "_gpu_do_warm_start"));
		needs_warm_start = false;
		return;
	}
	simulate(p_delta);
	MeshInstance3D *overlay = debug_setup_done ? Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(debug_mesh_id)) : nullptr;
	if (debug_show_particles || debug_show_colliders || debug_show_peer_proxy) {
		ensure_debug_setup();
		overlay = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(debug_mesh_id));
		// skeleton-local positions are drawn at world through the skeleton's transform, set each frame so the markers track the character
		overlay->set_global_transform(ref_node()->get_global_transform());
		if (debug_show_particles || debug_show_peer_proxy) {
			server->call_on_render_thread(Callable(this, "_debug_readback"));
		} else {
			debug_apply(PackedByteArray(), PackedByteArray()); // (colliders only: no readback)
		}
	} else if (overlay != nullptr) {
		const Ref<ImmediateMesh> lines = overlay->get_mesh();
		lines->clear_surfaces();
	}
}

PackedStringArray GPUClothSolver::_get_configuration_warnings() const {
	PackedStringArray warnings;
	if (Object::cast_to<MeshInstance3D>(get_node_or_null(target_mesh)) == nullptr) {
		warnings.push_back("target_mesh must point to a MeshInstance3D.");
		return warnings;
	}
	// (the skeleton is optional: unset, the solver runs unrigged and pin_targets and painted weights are the anchors)
	Node *bones = get_node_or_null(skeleton);
	if (bones != nullptr && Object::cast_to<Skeleton3D>(bones) == nullptr) {
		warnings.push_back("skeleton is set but doesn't point to a Skeleton3D. Falling back to unrigged mode.");
	}
	return warnings;
}

int GPUClothSolver::channel_weight_index() const {
	return cloth_weight_channel >= 1 && cloth_weight_channel <= 3 ? (int)cloth_weight_channel : 0;
}

void GPUClothSolver::initialize() {
	MeshInstance3D *target = Object::cast_to<MeshInstance3D>(get_node_or_null(target_mesh));
	if (target == nullptr) {
		UtilityFunctions::push_error("[GPUCloth] target_mesh is not set or not a MeshInstance3D. Aborting.");
		return;
	}
	mesh_instance_id = target->get_instance_id();
	// skeleton and skin are both optional; without either the simulation runs in solver-local space and pin_targets are the only anchors
	Skeleton3D *bones = Object::cast_to<Skeleton3D>(get_node_or_null(skeleton));
	skeleton_id = bones != nullptr ? (uint64_t)bones->get_instance_id() : 0;
	if (use_final_pose && bones != nullptr && pose_tap_id == 0) {
		ClothPoseTap *tap = memnew(ClothPoseTap);
		tap->set_name(String("ClothPoseTap_") + String(get_name()));
		bones->add_child(tap);
		pose_tap_id = tap->get_instance_id();
	}
	skin = target->get_skin();
	use_skinning = bones != nullptr && skin.is_valid();
	ref_node_id = use_skinning ? (uint64_t)bones->get_instance_id() : (uint64_t)get_instance_id();
	if (use_skinning) {
		bind_count = skin->get_bind_count();
		UtilityFunctions::print(vformat("[GPUCloth] Skeleton: %s  bones: %d  Skin binds: %d", bones->get_name(), bones->get_bone_count(), bind_count));
	} else {
		bind_count = 0;
		const String reason = bones == nullptr && skin.is_null() ? "no skeleton + no skin" : (bones == nullptr ? "no skeleton (skin present but unused)" : "no skin (skeleton present but unused)");
		UtilityFunctions::print(vformat("[GPUCloth] Unrigged mode (%s). Simulation runs in solver-local space; pin_targets are the only anchor source.", reason));
	}

	// ── the mesh: every triangle surface, together ──
	const Ref<Mesh> mesh = target->get_mesh();
	if (mesh.is_null() || mesh->get_surface_count() == 0) {
		UtilityFunctions::push_error("[GPUCloth] target_mesh has no Mesh surfaces.");
		return;
	}
	const Dictionary extracted = extract_mesh_data(mesh);
	const PackedVector3Array raw_vertices = extracted["vertices"];
	const PackedVector2Array raw_uvs = extracted["uvs"];
	const PackedColorArray raw_colors = extracted["colors"];
	const PackedInt32Array raw_indices = extracted["indices"];
	const PackedInt32Array raw_bones = extracted["bones"];
	const PackedFloat32Array raw_weights = extracted["weights"];
	const Array surface_ranges = extracted["surface_ranges"];
	if (raw_vertices.is_empty() || raw_indices.size() < 3) {
		UtilityFunctions::push_error("[GPUCloth] target_mesh has no valid triangle geometry.");
		return;
	}
	if (raw_colors.is_empty()) {
		UtilityFunctions::push_error("[GPUCloth] target_mesh has no vertex color (ARRAY_COLOR). Paint cloth_weight into the R channel in Blender.");
		return;
	}
	if (use_skinning && (raw_bones.is_empty() || raw_weights.is_empty())) {
		UtilityFunctions::push_error("[GPUCloth] target_mesh has no bone data but skeleton + skin are set. Either remove the skeleton/skin or paint bone weights.");
		return;
	}

	// ── cloth surfaces only: those with a free vertex (the others keep their materials and Godot's own skinning) ──
	const int channel = channel_weight_index();
	raw_render_count = raw_vertices.size();
	std::vector<uint8_t> is_cloth(raw_render_count, 0);
	Array cloth_surfaces;
	for (int64_t r = 0; r < surface_ranges.size(); r++) {
		const Dictionary range = surface_ranges[r];
		const int64_t start = range["start"];
		const int64_t end = range["end"];
		bool has_free = false;
		for (int64_t v = start; v < end; v++) {
			const Color c = raw_colors[v];
			if (CLAMP((double)c[channel], 0.0, 1.0) > 0.01) {
				has_free = true;
				break;
			}
		}
		if (has_free) {
			cloth_surfaces.append(range["src_surface"]);
			for (int64_t v = start; v < end; v++) {
				is_cloth[v] = 1;
			}
		}
	}
	if (cloth_surfaces.is_empty()) {
		UtilityFunctions::push_error(vformat("[GPUCloth] No surface has any free vertices (cw > 0.01 in channel %d). Cloth simulation has nothing to simulate. Paint at least some verts with non-zero cloth weight in the selected channel.", cloth_weight_channel));
		return;
	}
	PackedInt32Array raw_to_filtered;
	raw_to_filtered.resize(raw_render_count);
	int64_t filtered = 0;
	for (int64_t i = 0; i < raw_render_count; i++) {
		raw_to_filtered.set(i, is_cloth[i] != 0 ? (int32_t)filtered++ : -1);
	}
	src_vertices.resize(filtered);
	src_uvs.resize(filtered);
	src_colors.resize(filtered);
	const bool has_bone_data = !raw_bones.is_empty() && !raw_weights.is_empty();
	src_bones.resize(has_bone_data ? filtered * 4 : 0);
	src_weights.resize(has_bone_data ? filtered * 4 : 0);
	int64_t next = 0;
	for (int64_t i = 0; i < raw_render_count; i++) {
		if (is_cloth[i] == 0) {
			continue;
		}
		src_vertices.set(next, raw_vertices[i]);
		src_uvs.set(next, raw_uvs[i]);
		src_colors.set(next, raw_colors[i]);
		if (has_bone_data) {
			for (int k = 0; k < 4; k++) {
				src_bones.set(next * 4 + k, raw_bones[i * 4 + k]);
				src_weights.set(next * 4 + k, raw_weights[i * 4 + k]);
			}
		}
		next++;
	}
	src_indices = PackedInt32Array();
	int64_t dropped = 0;
	const int64_t raw_tri_count = raw_indices.size() / 3;
	for (int64_t tri = 0; tri < raw_tri_count; tri++) {
		const int64_t a = raw_indices[tri * 3], b = raw_indices[tri * 3 + 1], c = raw_indices[tri * 3 + 2];
		if (is_cloth[a] != 0 && is_cloth[b] != 0 && is_cloth[c] != 0) {
			src_indices.push_back(raw_to_filtered[a]);
			src_indices.push_back(raw_to_filtered[b]);
			src_indices.push_back(raw_to_filtered[c]);
		} else {
			dropped++;
		}
	}
	render_vert_count = src_vertices.size();
	tri_count = src_indices.size() / 3;
	UtilityFunctions::print(vformat("[GPUCloth] Cloth surface(s) %s contribute %d render verts / %d triangles (from %d raw verts / %d raw triangles, %d cross-seam triangles dropped).",
			UtilityFunctions::str(cloth_surfaces), render_vert_count, tri_count, raw_render_count, raw_tri_count, dropped));
	raw_to_filtered_lookup = raw_to_filtered;

	// ── welding: the simulation runs on unique particles, the render mesh keeps its slots ──
	const Dictionary welded = weld_vertices(src_vertices, weld_epsilon);
	welded_positions = welded["welded_positions"];
	original_to_welded = welded["original_to_welded"];
	particle_count = welded_positions.size();
	UtilityFunctions::print(vformat("[GPUCloth] Welded particles: %d (from %d render verts)", particle_count, render_vert_count));

	// ── skin offset: each particle pushed out along its area-weighted normal, so the offset shape is the equilibrium shape ──
	if (cloth_skin_offset != 0.0) {
		std::vector<Vector3> normals(particle_count);
		for (int64_t tri = 0; tri < src_indices.size() / 3; tri++) {
			const int64_t a = original_to_welded[src_indices[tri * 3]];
			const int64_t b = original_to_welded[src_indices[tri * 3 + 1]];
			const int64_t c = original_to_welded[src_indices[tri * 3 + 2]];
			const Vector3 face = (welded_positions[b] - welded_positions[a]).cross(welded_positions[c] - welded_positions[a]);
			normals[a] += face;
			normals[b] += face;
			normals[c] += face;
		}
		int64_t skipped = 0;
		const double signed_offset = flip_normals ? -cloth_skin_offset : cloth_skin_offset;
		for (int64_t p = 0; p < particle_count; p++) {
			const double length = normals[p].length();
			if (length > 1e-7) {
				welded_positions.set(p, welded_positions[p] + (normals[p] / (real_t)length) * (real_t)signed_offset);
			} else {
				skipped++;
			}
		}
		UtilityFunctions::print(vformat("[GPUCloth] Skin offset %.4f m applied to %d particles (%d had degenerate normals; flip_normals=%s, effective sign=%s).", cloth_skin_offset,
				particle_count - skipped, skipped, flip_normals, flip_normals ? String::utf8("−") : String("+")));
	}

	// the first source vertex of each particle: authoritative for bones, weights and the rest position
	first_sv.resize(particle_count);
	first_sv.fill(-1);
	for (int64_t v = 0; v < render_vert_count; v++) {
		const int64_t w = original_to_welded[v];
		if (first_sv[w] == -1) {
			first_sv.set(w, (int32_t)v);
		}
	}
	bind_to_bone.resize(bind_count);
	if (use_skinning) {
		for (int64_t b = 0; b < bind_count; b++) {
			int bone = skin->get_bind_bone(b);
			if (bone < 0) {
				bone = bones->find_bone(String(skin->get_bind_name(b)));
			}
			bind_to_bone.set(b, bone);
		}
	}

	// ── per-particle data ──
	const Transform3D mesh_to_ref = ref_node()->get_global_transform().affine_inverse() * target->get_global_transform();
	PackedFloat32Array pos_data, rest_data, bone_w_data, cloth_w_data;
	pos_data.resize(particle_count * 4);
	rest_data.resize(particle_count * 4);
	bone_w_data.resize(particle_count * 4);
	cloth_w_data.resize(particle_count * 4);
	bone_w_data.fill(0.0f);
	cloth_w_data.fill(0.0f);
	PackedByteArray bone_idx_bytes = sized(particle_count * 8);
	int64_t anchored = 0, blended = 0, free_count = 0;
	// welded weight: the most pinned sibling wins (UV seams duplicate vertices; a painted pin must not lose to an unpainted twin)
	std::vector<float> cw_min(particle_count, 2.0f), cw_max(particle_count, -1.0f);
	for (int64_t v = 0; v < render_vert_count; v++) {
		const Color colour = src_colors[v];
		const double cw = CLAMP((double)colour[channel], 0.0, 1.0);
		const int64_t w = original_to_welded[v];
		if (cw < cw_min[w]) {
			cw_min[w] = (float)cw;
		}
		if (cw > cw_max[w]) {
			cw_max[w] = (float)cw;
		}
	}
	int64_t cw_disagreements = 0;
	for (int64_t w = 0; w < particle_count; w++) {
		if ((double)cw_max[w] - (double)cw_min[w] > 0.05) {
			cw_disagreements++;
		}
	}
	if (cw_disagreements > 0) {
		UtilityFunctions::push_warning(vformat("[GPUCloth] %d welded particles had source vertices disagreeing on cloth_weight (range > 0.05 in channel %d). Took the most-pinned (min cw) value so painted pins don't get overridden by unpainted siblings — but this means your brush coverage is incomplete; clean up the paint in Blender for crisper anchored regions.", cw_disagreements, cloth_weight_channel));
	}
	for (int64_t w = 0; w < particle_count; w++) {
		const int64_t sv = first_sv[w];
		const Vector3 welded_position = welded_positions[w];
		const Vector3 at = mesh_to_ref.xform(welded_position);
		const double cw = cw_min[w];
		cloth_w_data.set(w * 4, (float)cw);
		if (cw < 0.01) {
			anchored++;
		} else if (cw > 0.99) {
			free_count++;
		} else {
			blended++;
		}
		pos_data.set(w * 4 + 0, at.x);
		pos_data.set(w * 4 + 1, at.y);
		pos_data.set(w * 4 + 2, at.z);
		pos_data.set(w * 4 + 3, cw < 0.01 ? 0.0f : 1.0f); // inverse mass
		rest_data.set(w * 4 + 0, welded_position.x); // (rest in mesh space, for the skin shader's bone matrices)
		rest_data.set(w * 4 + 1, welded_position.y);
		rest_data.set(w * 4 + 2, welded_position.z);
		rest_data.set(w * 4 + 3, 1.0f);
		if (use_skinning) {
			const int64_t b = sv * 4;
			bone_idx_bytes.encode_u32(w * 8, (uint32_t)((src_bones[b] & 0xFFFF) | ((src_bones[b + 1] & 0xFFFF) << 16)));
			bone_idx_bytes.encode_u32(w * 8 + 4, (uint32_t)((src_bones[b + 2] & 0xFFFF) | ((src_bones[b + 3] & 0xFFFF) << 16)));
			for (int k = 0; k < 4; k++) {
				bone_w_data.set(w * 4 + k, src_weights[b + k]);
			}
		}
	}
	if (use_skinning) {
		int64_t disagreements = 0;
		for (int64_t v = 0; v < render_vert_count; v++) {
			const int64_t sv = first_sv[original_to_welded[v]];
			if (sv == v) {
				continue;
			}
			for (int k = 0; k < 4; k++) {
				if (src_bones[v * 4 + k] != src_bones[sv * 4 + k] || std::abs((double)src_weights[v * 4 + k] - (double)src_weights[sv * 4 + k]) > 0.01) {
					disagreements++;
					break;
				}
			}
		}
		if (disagreements > 0) {
			UtilityFunctions::push_warning(vformat("[GPUCloth] %d source vertices disagreed on bone weights with their welded particle's first vertex (took first-vertex weights as authoritative).", disagreements));
		}
	}
	UtilityFunctions::print(vformat("[GPUCloth] Cloth weights → anchored: %d  blend: %d  free: %d", anchored, blended, free_count));
	// per channel statistics: whether the painted weights are in the file at all, and in which channel
	double low[4] = { INFINITY, INFINITY, INFINITY, INFINITY }, high[4] = { -INFINITY, -INFINITY, -INFINITY, -INFINITY }, total[4] = { 0.0, 0.0, 0.0, 0.0 };
	for (int64_t v = 0; v < src_colors.size(); v++) {
		const Color colour = src_colors[v];
		for (int i = 0; i < 4; i++) {
			low[i] = MIN(low[i], (double)colour[i]);
			high[i] = MAX(high[i], (double)colour[i]);
			total[i] += colour[i];
		}
	}
	const double n = (double)MAX(src_colors.size(), (int64_t)1);
	UtilityFunctions::print(vformat("[GPUCloth] Vertex color channels (across %d src verts):", src_colors.size()));
	const char *names[4] = { "R", "G", "B", "A" };
	for (int i = 0; i < 4; i++) {
		UtilityFunctions::print(vformat("           %s  min=%.3f  max=%.3f  mean=%.3f%s", names[i], low[i], high[i], total[i] / n, cloth_weight_channel == i ? String::utf8("  ← active") : String()));
	}
	if (anchored == 0 && pin_targets.is_empty()) {
		UtilityFunctions::push_warning("[GPUCloth] Zero anchored vertices and no pin_targets — cloth will fall freely.");
	}

	// ── Marker3D pins: each pins the particle nearest to it (rigged: searched on the CPU-skinned positions) ──
	std::vector<Vector3> search;
	if (!pin_targets.is_empty()) {
		search.resize(particle_count);
		if (use_skinning) {
			std::vector<Transform3D> matrices(bind_count);
			for (int64_t b = 0; b < bind_count; b++) {
				matrices[b] = bind_to_bone[b] < 0 ? Transform3D() : bone_pose(bind_to_bone[b]) * skin->get_bind_pose(b);
			}
			for (int64_t w = 0; w < particle_count; w++) {
				const int64_t sv = first_sv[w];
				const Vector3 v = welded_positions[w];
				Vector3 skinned;
				double total_weight = 0.0;
				for (int k = 0; k < 4; k++) {
					const double amount = src_weights[sv * 4 + k];
					if (amount <= 0.0001) {
						continue;
					}
					const int64_t b = src_bones[sv * 4 + k];
					if (b < 0 || b >= bind_count) {
						continue;
					}
					skinned += matrices[b].xform(v) * (real_t)amount;
					total_weight += amount;
				}
				search[w] = total_weight > 0.0 ? skinned : mesh_to_ref.xform(v);
			}
		} else {
			for (int64_t w = 0; w < particle_count; w++) {
				search[w] = mesh_to_ref.xform(welded_positions[w]);
			}
		}
	}
	pin_map.clear();
	const Transform3D ref_inverse = ref_node()->get_global_transform().affine_inverse();
	for (int64_t i = 0; i < pin_targets.size(); i++) {
		const NodePath path = pin_targets[i];
		Node3D *marker = Object::cast_to<Node3D>(get_node_or_null(path));
		if (marker == nullptr) {
			UtilityFunctions::push_warning(vformat("[GPUCloth] pin_target '%s' not found.", path));
			continue;
		}
		const Vector3 marker_at = ref_inverse.xform(marker->get_global_position());
		int64_t best = 0;
		double best_distance = INFINITY;
		for (int64_t w = 0; w < particle_count; w++) {
			const double distance = marker_at.distance_squared_to(search[w]);
			if (distance < best_distance) {
				best_distance = distance;
				best = w;
			}
		}
		pos_data.set(best * 4 + 3, 0.0f);
		pin_map.push_back({ (uint64_t)marker->get_instance_id(), best, marker_at });
	}
	has_anchors = enable_fishing_line && !pin_map.empty();
	UtilityFunctions::print(vformat("[GPUCloth] Marker pins: %d  fishing-line enabled: %s", (int64_t)pin_map.size(), has_anchors));

	// ── constraints (rest lengths in the simulation's frame: a scaled mesh must not be "stretched back") ──
	const PackedFloat32Array con_data = build_mesh_constraints(mesh_to_ref);
	constraint_count = con_data.size() / 4;
	UtilityFunctions::print(vformat("[GPUCloth] Constraints: %d in %d groups", constraint_count, (int64_t)constraint_groups.size()));

	// ── colliders ──
	colliders.clear();
	if (!collider_targets.is_empty()) {
		for (int64_t i = 0; i < collider_targets.size(); i++) {
			const NodePath path = collider_targets[i];
			GPUClothCollider *found = Object::cast_to<GPUClothCollider>(get_node_or_null(path));
			if (found != nullptr) {
				colliders.push_back(found->get_instance_id());
			} else {
				UtilityFunctions::push_warning(vformat("[GPUCloth] collider_target '%s' not found or not GPUClothCollider.", path));
			}
		}
	} else {
		find_colliders(use_skinning ? (Node *)bones : (Node *)this); // (the skeleton's tree when rigged, else the solver's)
	}
	auto_colliders.clear();
	auto_spheres.clear();
	collider_tri_verts.clear();
	collider_tri_count = 0;
	native_collider_data.clear();
	if (auto_collider_lod > 0 || body_sphere_lod > 0) {
		if (!use_skinning) {
			UtilityFunctions::push_warning("[GPUCloth] auto_collider_lod / body_sphere_lod is set but the solver is in unrigged mode (no skeleton). Body-derived colliders require a skeleton; ignoring.");
		} else {
			build_auto_colliders();
		}
	}
	if (body_collider_voxel_resolution > 0 && !body_mesh.is_empty()) {
		if (!use_skinning) {
			UtilityFunctions::push_warning("[GPUCloth] body_collider_voxel_resolution > 0 but the solver is in unrigged mode. Triangle mesh collider requires a skeleton; ignoring.");
		} else {
			build_collider_mesh();
		}
	}
	collider_count = colliders.size() + auto_colliders.size() + auto_spheres.size();
	UtilityFunctions::print(vformat("[GPUCloth] Colliders: %d manual + %d auto-capsule + %d body-sphere = %d total, plus %d mesh-collider tris", (int64_t)colliders.size(), (int64_t)auto_colliders.size(),
			(int64_t)auto_spheres.size(), collider_count, collider_tri_count));

	// ── adjacency and indices in welded space ──
	PackedInt32Array adj_counts, adj_offsets, adj_list;
	build_adjacency(adj_counts, adj_offsets, adj_list);
	welded_indices.resize(src_indices.size());
	for (int64_t i = 0; i < src_indices.size(); i++) {
		welded_indices.set(i, original_to_welded[src_indices[i]]);
	}
	peer_proxy_indices = build_peer_proxy_indices(); // (a coarser triangulation of the same particles, for peers to collide with)
	peer_proxy_tri_count = peer_proxy_indices.size() / 3;

	// ── textures: two outputs sized to the particles, a lookup sized to the raw vertices (VERTEX_ID) ──
	tex_w = MIN(particle_count, (int64_t)4096);
	tex_h = (int64_t)std::ceil((double)particle_count / (double)tex_w);
	render_tex_w = MIN(raw_render_count, (int64_t)4096);
	render_tex_h = (int64_t)std::ceil((double)raw_render_count / (double)render_tex_w);
	UtilityFunctions::print(vformat("[GPUCloth] Output texture: %dx%d (welded)  Lookup: %dx%d (raw render)", tex_w, tex_h, render_tex_w, render_tex_h));
	PackedFloat32Array lookup;
	lookup.resize(render_tex_w * render_tex_h * 4); // RGBA, only .r used
	lookup.fill(0.0f);
	for (int64_t i = 0; i < raw_render_count; i++) {
		const int64_t f = raw_to_filtered_lookup[i];
		if (f >= 0) {
			lookup.set(i * 4, (float)original_to_welded[f]);
		}
	}
	positions_tex.instantiate();
	normals_tex.instantiate();
	welded_index_tex.instantiate();
	const PackedFloat32Array binding_data = has_anchors ? build_bindings(pos_data, bindings_per_particle) : PackedFloat32Array();

	// ── the material: a shader with the substrate's vertex hook, duplicated per solver ──
	const String textured = String(CLOTH_SHADERS) + String("cloth_surface_textured.gdshader");
	const String procedural = String(CLOTH_SHADERS) + String("cloth_surface.gdshader");
	Ref<ShaderMaterial> base;
	Ref<StandardMaterial3D> port_source;
	const Ref<ShaderMaterial> assigned = cloth_material;
	if (assigned.is_valid()) {
		const Ref<Shader> shader = assigned->get_shader();
		if (shader.is_valid() && (shader->get_path() == textured || shader->get_path() == procedural || declares_substrate(shader))) {
			base = assigned;
		} else {
			UtilityFunctions::push_warning("[GPUCloth] cloth_material's shader is not v3-compatible; force-replacing with cloth_surface_textured. Use cloth_surface.gdshader or cloth_surface_textured.gdshader to keep your shader_parameter assignments. (Auto-port skipped because cloth_material was explicitly assigned.)");
		}
	} else if (cloth_material.is_null()) {
		const Ref<Material> existing = target->get_active_material(0);
		const Ref<ShaderMaterial> existing_shader = existing;
		const Ref<StandardMaterial3D> existing_standard = existing;
		if (existing_shader.is_valid()) {
			const Ref<Shader> shader = existing_shader->get_shader();
			if (shader.is_valid() && (shader->get_path() == textured || shader->get_path() == procedural)) {
				base = existing_shader;
			}
		} else if (existing_standard.is_valid()) {
			port_source = existing_standard;
		}
	}
	if (base.is_valid()) {
		surf_mat = base->duplicate();
	} else {
		surf_mat.instantiate();
		const Ref<Shader> fallback = ResourceLoader::get_singleton()->load(textured);
		surf_mat->set_shader(fallback);
		if (port_source.is_valid()) {
			port_standard_material(surf_mat, port_source);
		}
	}
	PackedInt32Array native_surfaces;
	for (int64_t r = 0; r < surface_ranges.size(); r++) {
		const int64_t surface = ((Dictionary)surface_ranges[r])["src_surface"];
		if (cloth_surfaces.has(surface)) {
			target->set_surface_override_material(surface, surf_mat);
		} else {
			native_surfaces.push_back((int32_t)surface);
		}
	}
	UtilityFunctions::print(vformat("[GPUCloth] Cloth shader applied to surface(s): %s", UtilityFunctions::str(cloth_surfaces)));
	if (!native_surfaces.is_empty()) {
		UtilityFunctions::print(vformat("[GPUCloth] Surface(s) left with authored materials: %s", UtilityFunctions::str(native_surfaces)));
	}
	surf_mat->set_shader_parameter("tex_width", tex_w);
	surf_mat->set_shader_parameter("render_tex_width", render_tex_w);
	surf_mat->set_shader_parameter("skel_to_mesh_transform", mesh_to_ref.affine_inverse());
	surf_mat->set_shader_parameter("gpu_driven", true);
	surf_mat->set_shader_parameter("positions_tex", positions_tex);
	surf_mat->set_shader_parameter("normals_tex", normals_tex);
	surf_mat->set_shader_parameter("welded_index_tex", welded_index_tex);
	surf_mat->set_shader_parameter("render_offset", cloth_render_offset);
	target->set_extra_cull_margin(10.0);

	// ── push constants ──
	skin_push = sized(64);
	skin_push.encode_u32(0, particle_count);
	skin_push.encode_u32(4, bind_count);
	pbd_push = sized(96); // (the 80 byte layout plus gravity_y, gravity_z and two pads)
	output_push = sized(16);
	output_push.encode_u32(0, particle_count);
	output_push.encode_u32(4, tex_w);
	fishing_push = sized(16);
	fishing_push.encode_u32(0, particle_count);
	fishing_push.encode_u32(4, bindings_per_particle);
	pin_override_push = sized(16);
	pin_override_push.encode_u32(0, pin_map.size());
	skin_collide_push = sized(16);
	skin_collide_push.encode_u32(0, particle_count); // (the collider count is written each frame)
	if (collider_tri_count > 0) {
		collide_tris_push = sized(32);
		collide_tris_push.encode_u32(0, particle_count);
		collide_tris_push.encode_u32(4, collider_tri_count);
		collide_tris_push.encode_float(8, body_collider_thickness);
		collide_tris_push.encode_float(12, collider_friction);
		collide_tris_push.encode_float(16, !native_collider_data.is_empty() ? body_collider_contact_reach : 0.0);
		collider_tri_bytes = sized(collider_tri_count * 48);
	}
	pin_overrides_bytes = sized(MAX((int64_t)pin_map.size(), (int64_t)1) * 16);
	pack_pin_overrides(pin_overrides_bytes);

	// ── hand it all to the render thread ──
	Dictionary data;
	data["pos_bytes"] = pos_data.to_byte_array();
	data["rest_bytes"] = rest_data.to_byte_array();
	data["vel_bytes"] = sized(particle_count * 16);
	data["con_bytes"] = con_data.to_byte_array();
	data["bone_w_bytes"] = bone_w_data.to_byte_array();
	data["cloth_w_bytes"] = cloth_w_data.to_byte_array();
	data["bone_idx_bytes"] = bone_idx_bytes;
	data["bone_mat_bytes"] = pack_bone_matrices();
	data["col_bytes"] = pack_colliders();
	data["idx_bytes"] = pack_indices(welded_indices);
	data["peer_proxy_idx_bytes"] = pack_indices(peer_proxy_indices);
	data["adj_counts_bytes"] = adj_counts.to_byte_array();
	data["adj_offsets_bytes"] = adj_offsets.to_byte_array();
	data["adj_list_bytes"] = adj_list.to_byte_array();
	data["lookup_bytes"] = lookup.to_byte_array();
	data["binding_bytes"] = binding_data.to_byte_array();
	data["pin_override_bytes"] = pin_overrides_bytes.duplicate();
	RenderingServer::get_singleton()->call_on_render_thread(Callable(this, "_gpu_do_init").bind(data));
	UtilityFunctions::print("[GPUCloth] GPU init queued on render thread.");
	prev_skel_world_pos = ref_node()->get_global_position();
	prev_skel_world_basis = ref_node()->get_global_transform().basis;
	debug_cloth_weights.resize(particle_count); // (a CPU copy, for colouring the overlay without a readback)
	for (int64_t w = 0; w < particle_count; w++) {
		debug_cloth_weights.set(w, cloth_w_data[w * 4]);
	}
	UtilityFunctions::print(String::utf8("[GPUCloth] ── CPU initialization complete ───────────────────────────"));
}

// Any shader that declares the substrate's uniforms has its vertex hook, not only the two plugin shaders (local patch: our human_clothes.gdshader).
bool GPUClothSolver::declares_substrate(const Ref<Shader> &p_shader) const {
	Array names;
	const Array uniforms = p_shader->get_shader_uniform_list();
	for (int64_t i = 0; i < uniforms.size(); i++) {
		names.append(String(((Dictionary)uniforms[i]).get("name", "")));
	}
	for (const char *needed : { "gpu_driven", "positions_tex", "normals_tex", "welded_index_tex", "skel_to_mesh_transform" }) {
		if (!names.has(String(needed))) {
			return false;
		}
	}
	return true;
}

// The PBR settings of the mesh's own StandardMaterial3D carried over to the textured cloth material.
void GPUClothSolver::port_standard_material(const Ref<ShaderMaterial> &p_target, const Ref<StandardMaterial3D> &p_source) const {
	PackedStringArray ported;
	const Ref<Texture2D> albedo = p_source->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
	if (albedo.is_valid()) {
		p_target->set_shader_parameter("albedo_texture", albedo);
		ported.push_back("albedo_texture");
	}
	p_target->set_shader_parameter("color_tint", p_source->get_albedo());
	ported.push_back("color_tint");
	// (scalars and maps only when asked: packed workflows hold metallic and roughness at 1 with the variation in the textures)
	if (port_standard_material_pbr_maps) {
		p_target->set_shader_parameter("roughness", p_source->get_roughness());
		p_target->set_shader_parameter("metallic", p_source->get_metallic());
		p_target->set_shader_parameter("specular", p_source->get_specular());
		ported.push_back("roughness");
		ported.push_back("metallic");
		ported.push_back("specular");
		const Ref<Texture2D> metallic = p_source->get_texture(BaseMaterial3D::TEXTURE_METALLIC);
		if (metallic.is_valid()) {
			const int channel = (int)p_source->get_metallic_texture_channel();
			p_target->set_shader_parameter("metallic_texture", metallic);
			p_target->set_shader_parameter("metallic_channel", MIN(channel, 3));
			ported.push_back(vformat("metallic_texture(ch=%d)", channel));
		}
		const Ref<Texture2D> roughness = p_source->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS);
		if (roughness.is_valid()) {
			const int channel = (int)p_source->get_roughness_texture_channel();
			p_target->set_shader_parameter("roughness_texture", roughness);
			p_target->set_shader_parameter("roughness_channel", MIN(channel, 3));
			ported.push_back(vformat("roughness_texture(ch=%d)", channel));
		}
		const Ref<Texture2D> normal = p_source->get_texture(BaseMaterial3D::TEXTURE_NORMAL);
		if (p_source->get_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING) && normal.is_valid()) {
			p_target->set_shader_parameter("normal_texture", normal);
			p_target->set_shader_parameter("normal_scale", p_source->get_normal_scale());
			ported.push_back("normal_texture");
		}
		const Ref<Texture2D> occlusion = p_source->get_texture(BaseMaterial3D::TEXTURE_AMBIENT_OCCLUSION);
		if (p_source->get_feature(BaseMaterial3D::FEATURE_AMBIENT_OCCLUSION) && occlusion.is_valid()) {
			const int channel = (int)p_source->get_ao_texture_channel();
			p_target->set_shader_parameter("ao_texture", occlusion);
			p_target->set_shader_parameter("ao_channel", MIN(channel, 3));
			p_target->set_shader_parameter("ao_light_affect", p_source->get_ao_light_affect());
			ported.push_back(vformat("ao_texture(ch=%d)", channel));
		}
	}
	UtilityFunctions::print(vformat("[GPUCloth] Auto-ported StandardMaterial3D → cloth_surface_textured: %s", String(", ").join(ported)));
}

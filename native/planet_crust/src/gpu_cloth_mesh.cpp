// GPUClothSolver: the mesh - ingestion, welding, constraints and their colouring, fishing-line bindings, adjacency and the peers' coarse triangulation.
#include "gpu_cloth_native.h"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

using namespace godot;

namespace {

typedef std::tuple<int64_t, int64_t, int64_t> Cell;

PackedInt32Array ints(int64_t p_size) {
	PackedInt32Array out;
	out.resize(p_size);
	out.fill(0);
	return out;
}

} // namespace

Dictionary GPUClothSolver::extract_mesh_data(const Ref<Mesh> &p_mesh) {
	PackedVector3Array vertices;
	PackedVector2Array uvs;
	PackedColorArray colors;
	PackedInt32Array indices;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	Array surface_ranges; // {src_surface, start, end}: each surface's vertices in the joined array (skipped surfaces do not appear)
	bool has_any_colors = false;
	bool has_any_bones = false;
	int64_t skipped_surfaces = 0;
	int64_t invalid_triangles = 0;
	const Ref<ArrayMesh> array_mesh = p_mesh;
	for (int surface = 0; surface < p_mesh->get_surface_count(); surface++) {
		if (array_mesh.is_valid() && array_mesh->surface_get_primitive_type(surface) != Mesh::PRIMITIVE_TRIANGLES) {
			skipped_surfaces++;
			continue;
		}
		const Array arrays = p_mesh->surface_get_arrays(surface);
		if (arrays.size() < Mesh::ARRAY_MAX || arrays[Mesh::ARRAY_VERTEX].get_type() == Variant::NIL) {
			skipped_surfaces++;
			continue;
		}
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		if (verts.is_empty()) {
			skipped_surfaces++;
			continue;
		}
		PackedInt32Array surface_indices;
		if (arrays[Mesh::ARRAY_INDEX].get_type() == Variant::NIL) {
			surface_indices.resize(verts.size());
			for (int64_t i = 0; i < verts.size(); i++) {
				surface_indices.set(i, (int32_t)i);
			}
		} else {
			surface_indices = arrays[Mesh::ARRAY_INDEX];
		}
		PackedInt32Array local_indices;
		const int64_t triangles = surface_indices.size() / 3;
		for (int64_t tri = 0; tri < triangles; tri++) {
			const int64_t a = surface_indices[tri * 3], b = surface_indices[tri * 3 + 1], c = surface_indices[tri * 3 + 2];
			if (a < 0 || a >= verts.size() || b < 0 || b >= verts.size() || c < 0 || c >= verts.size()) {
				invalid_triangles++;
				continue;
			}
			local_indices.push_back((int32_t)a);
			local_indices.push_back((int32_t)b);
			local_indices.push_back((int32_t)c);
		}
		if (local_indices.is_empty()) {
			skipped_surfaces++;
			continue;
		}
		const int64_t base = vertices.size();
		vertices.append_array(verts);
		Dictionary range;
		range["src_surface"] = surface;
		range["start"] = base;
		range["end"] = base + verts.size();
		surface_ranges.append(range);

		PackedVector2Array surface_uvs = arrays[Mesh::ARRAY_TEX_UV].get_type() != Variant::NIL ? (PackedVector2Array)arrays[Mesh::ARRAY_TEX_UV] : PackedVector2Array();
		if (surface_uvs.size() != verts.size()) {
			surface_uvs = PackedVector2Array();
			surface_uvs.resize(verts.size());
		}
		uvs.append_array(surface_uvs);

		const PackedColorArray surface_colors = arrays[Mesh::ARRAY_COLOR].get_type() != Variant::NIL ? (PackedColorArray)arrays[Mesh::ARRAY_COLOR] : PackedColorArray();
		PackedColorArray transparent;
		if (arrays[Mesh::ARRAY_COLOR].get_type() != Variant::NIL && surface_colors.size() == verts.size()) {
			if (!has_any_colors) {
				colors.resize(base);
				colors.fill(Color(0, 0, 0, 0));
				has_any_colors = true;
			}
			colors.append_array(surface_colors);
		} else if (has_any_colors) {
			transparent.resize(verts.size());
			transparent.fill(Color(0, 0, 0, 0));
			colors.append_array(transparent);
		}

		bool has_surface_bones = false;
		if (arrays[Mesh::ARRAY_BONES].get_type() != Variant::NIL && arrays[Mesh::ARRAY_WEIGHTS].get_type() != Variant::NIL) {
			const PackedInt32Array surface_bones = arrays[Mesh::ARRAY_BONES];
			const PackedFloat32Array surface_weights = arrays[Mesh::ARRAY_WEIGHTS];
			if (surface_bones.size() / verts.size() == 4 && surface_weights.size() == verts.size() * 4) {
				has_surface_bones = true;
				if (!has_any_bones) {
					bones = ints(base * 4);
					weights.resize(base * 4);
					weights.fill(0.0f);
					has_any_bones = true;
				}
				bones.append_array(surface_bones);
				weights.append_array(surface_weights);
			}
		}
		if (!has_surface_bones && has_any_bones) {
			bones.append_array(ints(verts.size() * 4));
			PackedFloat32Array zero;
			zero.resize(verts.size() * 4);
			zero.fill(0.0f);
			weights.append_array(zero);
		}
		for (int64_t i = 0; i < local_indices.size(); i++) {
			indices.push_back((int32_t)(base + local_indices[i]));
		}
	}
	if (skipped_surfaces > 0) {
		UtilityFunctions::push_warning(vformat("[GPUCloth] Skipped %d surface(s) without triangle data.", skipped_surfaces));
	}
	if (invalid_triangles > 0) {
		UtilityFunctions::push_warning(vformat("[GPUCloth] Skipped %d triangle(s) with invalid indices.", invalid_triangles));
	}
	Dictionary out;
	out["vertices"] = vertices;
	out["uvs"] = uvs;
	out["colors"] = has_any_colors ? colors : PackedColorArray();
	out["indices"] = indices;
	out["bones"] = has_any_bones ? bones : PackedInt32Array();
	out["weights"] = has_any_bones ? weights : PackedFloat32Array();
	out["surface_ranges"] = surface_ranges;
	return out;
}

// Spatial hash with a neighbour cell scan: vertices closer than epsilon become one particle.
Dictionary GPUClothSolver::weld_vertices(const PackedVector3Array &p_vertices, double p_epsilon) {
	const double eps = MAX(p_epsilon, 1e-8);
	const double eps_squared = eps * eps;
	const double inverse = 1.0 / eps;
	std::map<Cell, std::vector<int64_t>> cells;
	PackedVector3Array welded;
	PackedInt32Array remap;
	remap.resize(p_vertices.size());
	for (int64_t i = 0; i < p_vertices.size(); i++) {
		const Vector3 v = p_vertices[i];
		const int64_t x = (int32_t)std::floor((double)v.x * inverse);
		const int64_t y = (int32_t)std::floor((double)v.y * inverse);
		const int64_t z = (int32_t)std::floor((double)v.z * inverse);
		int64_t best = -1;
		double best_distance = eps_squared;
		for (int dx = -1; dx < 2; dx++) {
			for (int dy = -1; dy < 2; dy++) {
				for (int dz = -1; dz < 2; dz++) {
					const auto found = cells.find(Cell(x + dx, y + dy, z + dz));
					if (found == cells.end()) {
						continue;
					}
					for (const int64_t candidate : found->second) {
						const double distance = v.distance_squared_to(welded[candidate]);
						if (distance <= best_distance) {
							best_distance = distance;
							best = candidate;
						}
					}
				}
			}
		}
		if (best >= 0) {
			remap.set(i, (int32_t)best);
		} else {
			const int64_t w = welded.size();
			welded.push_back(v);
			cells[Cell(x, y, z)].push_back(w);
			remap.set(i, (int32_t)w);
		}
	}
	Dictionary out;
	out["welded_positions"] = welded;
	out["original_to_welded"] = remap;
	return out;
}

// Structural constraints from the triangles' edges (once each), bending ones across every edge two faces share; then coloured so no group touches a particle twice.
PackedFloat32Array GPUClothSolver::build_mesh_constraints(const Transform3D &p_mesh_to_ref) {
	std::vector<Vector3> simulated(particle_count);
	for (int64_t i = 0; i < particle_count; i++) {
		simulated[i] = p_mesh_to_ref.xform(welded_positions[i]);
	}
	struct Edge {
		int64_t a, b;
		double rest;
		std::vector<int64_t> faces;
	};
	std::vector<Edge> edges; // in the order first seen
	std::unordered_map<uint64_t, size_t> edge_of;
	std::vector<std::array<int64_t, 3>> faces;
	for (int64_t tri = 0; tri < src_indices.size() / 3; tri++) {
		const int64_t i0 = original_to_welded[src_indices[tri * 3]];
		const int64_t i1 = original_to_welded[src_indices[tri * 3 + 1]];
		const int64_t i2 = original_to_welded[src_indices[tri * 3 + 2]];
		if (i0 == i1 || i1 == i2 || i0 == i2) {
			continue; // (collapsed to a line by the weld)
		}
		const int64_t face = faces.size();
		faces.push_back({ i0, i1, i2 });
		const int64_t pairs[3][2] = { { i0, i1 }, { i1, i2 }, { i2, i0 } };
		for (const auto &pair : pairs) {
			const int64_t a = MIN(pair[0], pair[1]);
			const int64_t b = MAX(pair[0], pair[1]);
			const uint64_t key = ((uint64_t)a << 32) | (uint64_t)b;
			auto found = edge_of.find(key);
			if (found == edge_of.end()) {
				found = edge_of.emplace(key, edges.size()).first;
				edges.push_back({ a, b, (double)simulated[a].distance_to(simulated[b]), {} });
			}
			edges[found->second].faces.push_back(face);
		}
	}
	// XPBD compliance per constraint: (1 - stiffness)^2 * scale
	const double stretch_compliance = std::pow(1.0 - CLAMP(stiffness, 0.0, 1.0), 2.0) * 1.0e-5;
	const double bend_compliance = std::pow(1.0 - CLAMP(bend_stiffness, 0.0, 1.0), 2.0) * 1.0e-4;
	struct Constraint {
		int64_t a, b;
		double rest, compliance;
	};
	std::vector<Constraint> constraints;
	for (const Edge &edge : edges) {
		constraints.push_back({ edge.a, edge.b, edge.rest, stretch_compliance });
	}
	int64_t nonmanifold = 0;
	if (bending_from_topology) {
		for (const Edge &edge : edges) {
			if (edge.faces.size() == 2) {
				int64_t na = -1, nb = -1;
				for (const int64_t v : faces[edge.faces[0]]) {
					if (v != edge.a && v != edge.b) {
						na = v;
						break;
					}
				}
				for (const int64_t v : faces[edge.faces[1]]) {
					if (v != edge.a && v != edge.b) {
						nb = v;
						break;
					}
				}
				if (na >= 0 && nb >= 0 && na != nb) {
					constraints.push_back({ na, nb, (double)simulated[na].distance_to(simulated[nb]), bend_compliance });
				}
			} else if (edge.faces.size() > 2) {
				nonmanifold++;
			}
		}
	}
	if (nonmanifold > 0) {
		UtilityFunctions::push_warning(vformat("[GPUCloth] %d non-manifold edges (3+ faces) skipped for bending.", nonmanifold));
	}
	// greedy colouring: each constraint into the first group that touches neither of its particles
	struct Colour {
		std::vector<size_t> members;
		std::unordered_set<int64_t> used;
	};
	std::vector<Colour> groups;
	for (size_t ci = 0; ci < constraints.size(); ci++) {
		const int64_t a = constraints[ci].a, b = constraints[ci].b;
		bool placed = false;
		for (Colour &group : groups) {
			if (group.used.count(a) == 0 && group.used.count(b) == 0) {
				group.members.push_back(ci);
				group.used.insert(a);
				group.used.insert(b);
				placed = true;
				break;
			}
		}
		if (!placed) {
			groups.push_back({ { ci }, { a, b } });
		}
	}
	PackedFloat32Array data;
	data.resize((int64_t)constraints.size() * 4);
	constraint_groups.clear();
	int64_t write = 0;
	for (const Colour &group : groups) {
		const int64_t start = write;
		for (const size_t ci : group.members) {
			data.set(write * 4, (float)constraints[ci].a);
			data.set(write * 4 + 1, (float)constraints[ci].b);
			data.set(write * 4 + 2, (float)constraints[ci].rest);
			data.set(write * 4 + 3, (float)constraints[ci].compliance);
			write++;
		}
		constraint_groups.push_back({ start, write - start });
	}
	return data;
}

// K fishing-line bindings per particle (anchor, longest distance, weight, pad) to the Marker3D-pinned particles only: binding to skin anchors would weld free
// particles to the rest pose.
PackedFloat32Array GPUClothSolver::build_bindings(const PackedFloat32Array &p_positions, int64_t p_k) const {
	PackedFloat32Array data;
	data.resize(particle_count * p_k * 4);
	data.fill(0.0f);
	std::vector<uint8_t> owned(particle_count, 0);
	for (const Pin &pin : pin_map) {
		owned[pin.particle] = 1;
	}
	std::vector<int64_t> pinned;
	std::vector<Vector3> pinned_at;
	for (int64_t i = 0; i < particle_count; i++) {
		if (owned[i] != 0) {
			pinned.push_back(i);
			pinned_at.push_back(Vector3(p_positions[i * 4], p_positions[i * 4 + 1], p_positions[i * 4 + 2]));
		}
	}
	auto bits = [](int64_t index) { // the index's bits read as a float
		const uint32_t value = (uint32_t)index;
		float out;
		memcpy(&out, &value, 4);
		return out;
	};
	if (pinned.empty()) {
		for (int64_t i = 0; i < particle_count; i++) {
			for (int64_t slot = 0; slot < p_k; slot++) {
				data.set((i * p_k + slot) * 4, bits(i));
			}
		}
		return data;
	}
	const bool use_curve = stretch_curve.is_valid() && stretch_curve->get_point_count() > 0;
	double min_y = welded_positions[0].y, max_y = welded_positions[0].y;
	for (int64_t i = 0; i < welded_positions.size(); i++) {
		min_y = MIN(min_y, (double)welded_positions[i].y);
		max_y = MAX(max_y, (double)welded_positions[i].y);
	}
	const double mesh_height = MAX(max_y - min_y, 1e-6);
	for (int64_t i = 0; i < particle_count; i++) {
		const float self = bits(i);
		if (p_positions[i * 4 + 3] == 0.0f) { // pinned: self sentinels
			for (int64_t slot = 0; slot < p_k; slot++) {
				data.set((i * p_k + slot) * 4, self);
			}
			continue;
		}
		const Vector3 p(p_positions[i * 4], p_positions[i * 4 + 1], p_positions[i * 4 + 2]);
		const double along = CLAMP((max_y - (double)p.y) / mesh_height, 0.0, 1.0);
		double stretch = use_curve ? (double)stretch_curve->sample(along) : fishing_stretch;
		stretch = MAX(stretch, 0.0);
		std::vector<std::pair<double, int64_t>> nearest;
		for (size_t j = 0; j < pinned.size(); j++) {
			nearest.push_back({ (double)p.distance_to(pinned_at[j]), pinned[j] });
		}
		std::stable_sort(nearest.begin(), nearest.end(), [](const std::pair<double, int64_t> &x, const std::pair<double, int64_t> &y) { return x.first < y.first; });
		const int64_t used = MIN(p_k, (int64_t)nearest.size());
		std::vector<double> raw;
		double sum = 0.0;
		for (int64_t slot = 0; slot < used; slot++) {
			const double d = nearest[slot].first;
			const double w = 1.0 / MAX(d * d, 1e-8); // inverse square
			raw.push_back(w);
			sum += w;
		}
		for (int64_t slot = 0; slot < p_k; slot++) {
			const int64_t at = (i * p_k + slot) * 4;
			if (slot < used) {
				data.set(at, bits(nearest[slot].second));
				data.set(at + 1, (float)(nearest[slot].first * stretch));
				data.set(at + 2, (float)(raw[slot] / sum));
			} else {
				data.set(at, self);
			}
		}
	}
	return data;
}

// For each particle the triangles that touch it, in welded space.
void GPUClothSolver::build_adjacency(PackedInt32Array &r_counts, PackedInt32Array &r_offsets, PackedInt32Array &r_list) const {
	std::vector<std::vector<int32_t>> touching(particle_count);
	for (int64_t t = 0; t < src_indices.size() / 3; t++) {
		const int64_t a = original_to_welded[src_indices[t * 3]];
		const int64_t b = original_to_welded[src_indices[t * 3 + 1]];
		const int64_t c = original_to_welded[src_indices[t * 3 + 2]];
		touching[a].push_back((int32_t)t);
		if (b != a) {
			touching[b].push_back((int32_t)t);
		}
		if (c != a && c != b) {
			touching[c].push_back((int32_t)t);
		}
	}
	r_counts.resize(particle_count);
	r_offsets.resize(particle_count);
	r_list.clear();
	int64_t offset = 0;
	for (int64_t v = 0; v < particle_count; v++) {
		r_counts.set(v, (int32_t)touching[v].size());
		r_offsets.set(v, (int32_t)offset);
		for (const int32_t t : touching[v]) {
			r_list.push_back(t);
		}
		offset += touching[v].size();
	}
	UtilityFunctions::print(vformat("[GPUCloth] Adjacency list: %d entries for %d welded particles.", r_list.size(), particle_count));
}

// The peers' proxy: one particle per rest-space voxel, the triangles remapped to those, collapsed and repeated ones dropped. 0 voxels: the full mesh (empty here).
PackedInt32Array GPUClothSolver::build_peer_proxy_indices() const {
	if (welded_positions.is_empty() || welded_indices.size() < 3) {
		return PackedInt32Array();
	}
	if (peer_collider_voxel_resolution <= 0) {
		UtilityFunctions::print(vformat("[GPUCloth] Peer proxy: decimation disabled (voxel_resolution = 0) — peers will bind full %d-tri mesh.", welded_indices.size() / 3));
		return PackedInt32Array();
	}
	const int64_t count = welded_positions.size();
	Vector3 low = welded_positions[0];
	Vector3 high = welded_positions[0];
	for (int64_t i = 0; i < count; i++) {
		low = low.min(welded_positions[i]);
		high = high.max(welded_positions[i]);
	}
	const Vector3 span = high - low;
	const double longest = MAX(MAX((double)span.x, (double)span.y), (double)span.z);
	const double inverse = 1.0 / MAX(longest / (double)peer_collider_voxel_resolution, 1e-6);
	std::map<Cell, int64_t> representative;
	std::vector<int64_t> remap(count);
	for (int64_t i = 0; i < count; i++) {
		const Vector3 p = welded_positions[i];
		const Cell cell((int32_t)std::floor(((double)p.x - (double)low.x) * inverse), (int32_t)std::floor(((double)p.y - (double)low.y) * inverse),
				(int32_t)std::floor(((double)p.z - (double)low.z) * inverse));
		remap[i] = representative.emplace(cell, i).first->second;
	}
	const int64_t source = welded_indices.size() / 3;
	PackedInt32Array kept;
	std::set<Cell> seen;
	int64_t degenerate = 0, duplicate = 0;
	for (int64_t t = 0; t < source; t++) {
		const int64_t a = remap[welded_indices[t * 3]];
		const int64_t b = remap[welded_indices[t * 3 + 1]];
		const int64_t c = remap[welded_indices[t * 3 + 2]];
		if (a == b || b == c || a == c) {
			degenerate++;
			continue;
		}
		const int64_t lo = MIN(MIN(a, b), c);
		const int64_t hi = MAX(MAX(a, b), c);
		if (!seen.insert(Cell(lo, a + b + c - lo - hi, hi)).second) {
			duplicate++;
			continue;
		}
		kept.push_back((int32_t)a);
		kept.push_back((int32_t)b);
		kept.push_back((int32_t)c);
	}
	UtilityFunctions::print(vformat("[GPUCloth] Peer proxy: %d welded verts → %d reps (voxel res %d), %d source tris → %d proxy tris (%d degenerate, %d duplicate)", count,
			(int64_t)representative.size(), peer_collider_voxel_resolution, source, kept.size() / 3, degenerate, duplicate));
	return kept;
}

// +1 if the welded triangles mostly face away from the cloth's middle (out of the garment), -1 if in: layered peers tell this cloth's outside from its inside.
double GPUClothSolver::outward_winding() {
	if (outward_winding_cache != 0.0) {
		return outward_winding_cache;
	}
	if (welded_positions.is_empty() || welded_indices.size() < 3) {
		return 1.0;
	}
	Vector3 middle;
	for (int64_t i = 0; i < welded_positions.size(); i++) {
		middle += welded_positions[i];
	}
	middle /= (real_t)welded_positions.size();
	double score = 0.0;
	for (int64_t t = 0; t < welded_indices.size() / 3; t++) {
		const Vector3 a = welded_positions[welded_indices[t * 3]];
		const Vector3 b = welded_positions[welded_indices[t * 3 + 1]];
		const Vector3 c = welded_positions[welded_indices[t * 3 + 2]];
		score += (b - a).cross(c - a).dot((a + b + c) / 3.0f - middle);
	}
	outward_winding_cache = score >= 0.0 ? 1.0 : -1.0;
	return outward_winding_cache;
}

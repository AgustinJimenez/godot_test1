#include "outfit_fit_solver_native_internal.h"

namespace {

const double THICK_SHAPE_SMOOTH_BLEND = 0.35;
const int THICK_SHAPE_SMOOTH_PASSES = 8;
const double MAXIMUM_RIGID_ATTACHMENT_CORRECTION = 0.03;
const double RIGID_CLEARANCE_SCALE_PERCENTILE = 0.90;
const double MINIMUM_RIGID_COMPONENT_SCALE = 1.0;
const double MAXIMUM_RIGID_COMPONENT_SCALE = 1.12;
const double ORDER_CELL_SIZE = 0.08;

Key3 position_key(const Vector3 &p_position) {
	return { (int64_t)std::llround((double)p_position.x / 0.0001), (int64_t)std::llround((double)p_position.y / 0.0001), (int64_t)std::llround((double)p_position.z / 0.0001) };
}

std::vector<Vector3> to_vector(const PackedVector3Array &p_packed) {
	return std::vector<Vector3>(p_packed.ptr(), p_packed.ptr() + p_packed.size());
}

PackedVector3Array to_packed(const std::vector<Vector3> &p_vector) {
	PackedVector3Array out;
	out.resize((int64_t)p_vector.size());
	Vector3 *write = out.ptrw();
	for (size_t i = 0; i < p_vector.size(); i++) {
		write[i] = p_vector[i];
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Rigid components: a similarity transform per component, attached to one another

double component_height(const Dictionary &p_component, const std::vector<Vector3> &p_vertices, const std::vector<Vector3> &p_baseline) {
	const PackedInt32Array indices = p_component["vertex_indices"];
	double height = 0.0;
	for (int64_t i = 0; i < indices.size(); i++) {
		height += (p_vertices[indices[i]] + p_baseline[indices[i]]).y;
	}
	return height / (double)indices.size();
}

Dictionary closest_anchor(const Dictionary &p_parent, const Dictionary &p_child, const std::vector<Vector3> &p_vertices, const std::vector<Vector3> &p_baseline) {
	int64_t nearest_parent = -1;
	int64_t nearest_child = -1;
	double nearest = INFINITY;
	const PackedInt32Array parent_indices = p_parent["vertex_indices"];
	const PackedInt32Array child_indices = p_child["vertex_indices"];
	const int32_t *children = child_indices.ptr();
	for (int64_t i = 0; i < parent_indices.size(); i++) {
		const int64_t parent = parent_indices[i];
		const Vector3 parent_position = p_vertices[parent] + p_baseline[parent];
		for (int64_t j = 0; j < child_indices.size(); j++) {
			const int64_t child = children[j];
			const double distance = parent_position.distance_squared_to(p_vertices[child] + p_baseline[child]);
			if (distance < nearest) {
				nearest_parent = parent;
				nearest_child = child;
				nearest = distance;
			}
		}
	}
	Dictionary out;
	out["parent_anchor"] = nearest_parent;
	out["child_anchor"] = nearest_child;
	out["distance_squared"] = nearest;
	return out;
}

Array component_links(Dictionary p_surface, const std::vector<Vector3> &p_vertices, const std::vector<Vector3> &p_baseline, const Dictionary &p_transforms) {
	if (p_surface.has("rigid_fit_component_links")) {
		return p_surface["rigid_fit_component_links"];
	}
	const Array components = p_surface["components"];
	const Dictionary sides = p_surface.get("rigid_fit_component_sides", Dictionary());
	Dictionary side_components;
	const Array transformed = p_transforms.keys();
	for (int64_t i = 0; i < transformed.size(); i++) {
		const int64_t index = transformed[i];
		const String side = sides.get(index, String("component_") + String::num_int64(index));
		Array members = side_components.get(side, Array());
		members.append(index);
		side_components[side] = members;
	}
	Array links;
	const Array groups = side_components.values();
	for (int64_t g = 0; g < groups.size(); g++) {
		const Array members = groups[g];
		if (members.size() < 2) {
			continue;
		}
		int64_t root = members[0];
		double root_height = component_height(components[root], p_vertices, p_baseline);
		for (int64_t i = 0; i < members.size(); i++) {
			const int64_t index = members[i];
			const double height = component_height(components[index], p_vertices, p_baseline);
			// Keep the distal shoe / foot correction on the body, then attach the proximal shaft to it. Reversing this exposes the fitted foot.
			if (height < root_height) {
				root = index;
				root_height = height;
			}
		}
		std::vector<int64_t> attached = { root };
		std::unordered_set<int64_t> is_attached = { root };
		while ((int64_t)attached.size() < members.size()) {
			Dictionary nearest;
			double nearest_distance = INFINITY;
			for (const int64_t parent : attached) {
				for (int64_t i = 0; i < members.size(); i++) {
					const int64_t child = members[i];
					if (is_attached.count(child)) {
						continue;
					}
					Dictionary candidate = closest_anchor(components[parent], components[child], p_vertices, p_baseline);
					if ((double)candidate["distance_squared"] < nearest_distance) {
						nearest_distance = candidate["distance_squared"];
						nearest = candidate;
						nearest["parent"] = parent;
						nearest["child"] = child;
					}
				}
			}
			if (nearest.is_empty()) {
				break;
			}
			links.append(nearest);
			const int64_t child = nearest["child"];
			attached.push_back(child);
			is_attached.insert(child);
		}
	}
	p_surface["rigid_fit_component_links"] = links;
	return links;
}

void attach_transforms(const Dictionary &p_surface, const std::vector<Vector3> &p_vertices, const std::vector<Vector3> &p_baseline, Dictionary &p_transforms) {
	const Array links = component_links(p_surface, p_vertices, p_baseline, p_transforms);
	for (int64_t i = 0; i < links.size(); i++) {
		const Dictionary link = links[i];
		const int64_t parent = link["parent"];
		const int64_t child = link["child"];
		if (!p_transforms.has(parent) || !p_transforms.has(child)) {
			continue;
		}
		const Transform3D parent_transform = p_transforms[parent];
		Transform3D child_transform = p_transforms[child];
		const int64_t anchor = link["child_anchor"];
		const Vector3 point = p_vertices[anchor] + p_baseline[anchor];
		Vector3 correction = parent_transform.xform(point) - child_transform.xform(point);
		correction.y = 0.0f;
		if (correction.length() > MAXIMUM_RIGID_ATTACHMENT_CORRECTION) {
			correction = correction.normalized() * (real_t)MAXIMUM_RIGID_ATTACHMENT_CORRECTION;
		}
		child_transform.origin += correction;
		p_transforms[child] = child_transform;
	}
}

Quaternion covariance_rotation(const double *c) {
	const double xx = c[0], xy = c[1], xz = c[2], yx = c[3], yy = c[4], yz = c[5], zx = c[6], zy = c[7], zz = c[8];
	const double trace = xx + yy + zz;
	double q[4] = { 1.0, 0.0, 0.0, 0.0 };
	for (int iteration = 0; iteration < 20; iteration++) {
		double next[4] = {
			trace * q[0] + (yz - zy) * q[1] + (zx - xz) * q[2] + (xy - yx) * q[3],
			(yz - zy) * q[0] + (xx - yy - zz) * q[1] + (xy + yx) * q[2] + (zx + xz) * q[3],
			(zx - xz) * q[0] + (xy + yx) * q[1] + (-xx + yy - zz) * q[2] + (yz + zy) * q[3],
			(xy - yx) * q[0] + (zx + xz) * q[1] + (yz + zy) * q[2] + (-xx - yy + zz) * q[3],
		};
		const double length = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2] + next[3] * next[3]);
		if (length <= 0.00000001) {
			return Quaternion();
		}
		for (int i = 0; i < 4; i++) {
			q[i] = next[i] / length;
		}
	}
	return Quaternion((real_t)q[1], (real_t)q[2], (real_t)q[3], (real_t)q[0]).normalized();
}

Transform3D similarity_transform(const std::vector<Vector3> &p_vertices, const std::vector<Vector3> &p_baseline, const std::vector<Vector3> &p_offsets, const PackedInt32Array &p_indices) {
	Vector3 source_center;
	Vector3 destination_center;
	for (int64_t i = 0; i < p_indices.size(); i++) {
		const int64_t v = p_indices[i];
		source_center += p_vertices[v] + p_baseline[v];
		destination_center += p_vertices[v] + p_offsets[v];
	}
	source_center /= (real_t)p_indices.size();
	destination_center /= (real_t)p_indices.size();
	double covariance[9] = {};
	for (int64_t i = 0; i < p_indices.size(); i++) {
		const int64_t v = p_indices[i];
		const Vector3 s = p_vertices[v] + p_baseline[v] - source_center;
		const Vector3 d = p_vertices[v] + p_offsets[v] - destination_center;
		covariance[0] += (double)s.x * (double)d.x;
		covariance[1] += (double)s.x * (double)d.y;
		covariance[2] += (double)s.x * (double)d.z;
		covariance[3] += (double)s.y * (double)d.x;
		covariance[4] += (double)s.y * (double)d.y;
		covariance[5] += (double)s.y * (double)d.z;
		covariance[6] += (double)s.z * (double)d.x;
		covariance[7] += (double)s.z * (double)d.y;
		covariance[8] += (double)s.z * (double)d.z;
	}
	const Quaternion rotation = covariance_rotation(covariance);
	double rotated_variance = 0.0;
	double source_variance = 0.0;
	std::vector<double> scales;
	for (int64_t i = 0; i < p_indices.size(); i++) {
		const int64_t v = p_indices[i];
		const Vector3 s = p_vertices[v] + p_baseline[v] - source_center;
		const Vector3 d = p_vertices[v] + p_offsets[v] - destination_center;
		const Vector3 rotated = rotation.xform(s);
		const double projected = (double)rotated.length_squared() > 0.00000001 ? (double)d.dot(rotated) / (double)rotated.length_squared() : 1.0;
		if (projected > 0.0) {
			scales.push_back(projected);
		}
		rotated_variance += d.dot(rotated);
		source_variance += s.length_squared();
	}
	std::sort(scales.begin(), scales.end());
	double conservative = 1.0;
	if (!scales.empty()) {
		conservative = scales[(size_t)std::floor((double)(scales.size() - 1) * RIGID_CLEARANCE_SCALE_PERCENTILE)];
	}
	const double scale = CLAMP(std::max(source_variance > 0.00000001 ? rotated_variance / source_variance : 1.0, conservative), MINIMUM_RIGID_COMPONENT_SCALE, MAXIMUM_RIGID_COMPONENT_SCALE);
	const Basis basis = Basis(rotation).scaled(Vector3(1, 1, 1) * (real_t)scale);
	return Transform3D(basis, destination_center - basis.xform(source_center));
}

int64_t synchronize_panels(const Dictionary &p_mesh_states, Dictionary &p_offsets, const String &p_filter_mesh, int64_t p_filter_surface) {
	int64_t synchronized = 0;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		if (!p_filter_mesh.is_empty() && mesh_key != p_filter_mesh) {
			continue;
		}
		const Dictionary state = p_mesh_states[keys[k]];
		const Array surfaces = state["surfaces"];
		Array mesh_offsets = p_offsets[mesh_key];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			if (p_filter_surface >= 0 && s != p_filter_surface) {
				continue;
			}
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			const Dictionary rigid = surface.get("rigid_fit_components", Dictionary());
			if (rigid.is_empty()) {
				continue;
			}
			const std::vector<Vector3> vertices = to_vector(surface["base_vertices"]);
			std::vector<Vector3> offsets = to_vector(mesh_offsets[s]);
			std::vector<Vector3> baseline = to_vector(surface.get("rigid_fit_baseline_offsets", PackedVector3Array()));
			if (baseline.size() != vertices.size()) {
				baseline.assign(vertices.size(), Vector3());
			}
			const Array components = surface["components"];
			Dictionary transforms;
			const Array wanted = rigid.keys();
			for (int64_t i = 0; i < wanted.size(); i++) {
				const int64_t index = wanted[i];
				if (index < 0 || index >= components.size()) {
					continue;
				}
				const PackedInt32Array indices = ((Dictionary)components[index])["vertex_indices"];
				if (indices.size() < 3) {
					continue;
				}
				transforms[index] = similarity_transform(vertices, baseline, offsets, indices);
			}
			attach_transforms(surface, vertices, baseline, transforms);
			const Array transformed = transforms.keys();
			for (int64_t i = 0; i < transformed.size(); i++) {
				const int64_t index = transformed[i];
				const PackedInt32Array indices = ((Dictionary)components[index])["vertex_indices"];
				const Transform3D panel = transforms[index];
				for (int64_t j = 0; j < indices.size(); j++) {
					const int64_t target = indices[j];
					const Vector3 position = vertices[target] + baseline[target];
					const Vector3 shared = panel.xform(position) - vertices[target];
					if (!offsets[target].is_equal_approx(shared)) {
						synchronized++;
					}
					offsets[target] = shared;
				}
			}
			mesh_offsets[s] = to_packed(offsets);
		}
		p_offsets[mesh_key] = mesh_offsets;
	}
	return synchronized;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Thick shapes (two walls facing each other) move as one

int64_t find_root(std::vector<int32_t> &p_parents, int64_t p_vertex) {
	int64_t current = p_vertex;
	while (p_parents[current] != current) {
		p_parents[current] = p_parents[p_parents[current]];
		current = p_parents[current];
	}
	return current;
}

void union_vertices(std::vector<int32_t> &p_parents, int64_t p_first, int64_t p_second) {
	const int64_t first = find_root(p_parents, p_first);
	const int64_t second = find_root(p_parents, p_second);
	if (first != second) {
		p_parents[second] = (int32_t)first;
	}
}

Array thickness_groups(const Dictionary &p_surface, Dictionary p_component) {
	if (p_component.has("thickness_groups")) {
		return p_component["thickness_groups"];
	}
	const PackedVector3Array vertices = p_surface["base_vertices"];
	const PackedInt32Array indices = p_component["indices"];
	const PackedInt32Array component = p_component["vertex_indices"];
	std::vector<Vector3> normals(vertices.size());
	std::vector<float> edges;
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		const int64_t triangle[3] = { indices[start], indices[start + 1], indices[start + 2] };
		const Vector3 face = (vertices[triangle[1]] - vertices[triangle[0]]).cross(vertices[triangle[2]] - vertices[triangle[0]]).normalized();
		for (int corner = 0; corner < 3; corner++) {
			normals[triangle[corner]] += face;
			const double length = vertices[triangle[corner]].distance_to(vertices[triangle[(corner + 1) % 3]]);
			if (length > 0.0001) {
				edges.push_back((float)length);
			}
		}
	}
	if (edges.empty()) {
		p_component["thickness_groups"] = Array();
		return Array();
	}
	std::sort(edges.begin(), edges.end());
	const double radius = (double)edges[edges.size() / 2] * 3.0;
	std::map<Key3, std::vector<int64_t>> cells;
	auto cell_of = [radius](const Vector3 &p) {
		return Key3{ (int64_t)std::floor((double)p.x / radius), (int64_t)std::floor((double)p.y / radius), (int64_t)std::floor((double)p.z / radius) };
	};
	for (int64_t i = 0; i < component.size(); i++) {
		const int64_t v = component[i];
		normals[v] = normals[v].normalized();
		cells[cell_of(vertices[v])].push_back(v);
	}
	std::vector<int32_t> parents(vertices.size(), -1);
	for (int64_t i = 0; i < component.size(); i++) {
		parents[component[i]] = component[i];
	}
	std::map<Key3, std::vector<int64_t>> welded;
	for (int64_t i = 0; i < component.size(); i++) {
		const int64_t v = component[i];
		std::vector<int64_t> &members = welded[position_key(vertices[v])];
		if (!members.empty()) {
			union_vertices(parents, v, members[0]);
		}
		members.push_back(v);
	}
	std::unordered_set<int64_t> paired;
	std::vector<int64_t> paired_order;
	auto pair_up = [&](int64_t v) {
		if (paired.insert(v).second) {
			paired_order.push_back(v);
		}
	};
	for (int64_t i = 0; i < component.size(); i++) {
		const int64_t v = component[i];
		const Vector3 position = vertices[v];
		const Key3 center = cell_of(position);
		int64_t nearest = -1;
		double nearest_distance = radius * radius;
		for (int x = -1; x < 2; x++) {
			for (int y = -1; y < 2; y++) {
				for (int z = -1; z < 2; z++) {
					const auto found = cells.find({ center[0] + x, center[1] + y, center[2] + z });
					if (found == cells.end()) {
						continue;
					}
					for (const int64_t candidate : found->second) {
						const double distance = position.distance_squared_to(vertices[candidate]);
						if (candidate == v || distance <= 0.00000001 || distance >= nearest_distance || normals[v].dot(normals[candidate]) > -0.35) {
							continue;
						}
						nearest = candidate;
						nearest_distance = distance;
					}
				}
			}
		}
		if (nearest >= 0) {
			union_vertices(parents, v, nearest);
			pair_up(v);
			pair_up(nearest);
		}
	}
	const int64_t minimum = std::max((int64_t)8, (int64_t)std::ceil((double)component.size() * 0.8));
	if ((int64_t)paired.size() < minimum) {
		p_component["thickness_groups"] = Array();
		return Array();
	}
	std::unordered_set<int64_t> paired_roots;
	for (const int64_t v : paired_order) {
		paired_roots.insert(find_root(parents, v));
	}
	std::map<int64_t, size_t> group_of;
	std::vector<PackedInt32Array> grouped;
	for (int64_t i = 0; i < component.size(); i++) {
		const int64_t v = component[i];
		const int64_t root = find_root(parents, v);
		if (!paired_roots.count(root)) {
			continue;
		}
		const auto added = group_of.emplace(root, grouped.size());
		if (added.second) {
			grouped.push_back(PackedInt32Array());
		}
		grouped[added.first->second].push_back((int32_t)v);
	}
	Array result;
	for (const PackedInt32Array &group : grouped) {
		if (group.size() > 1) {
			result.append(group);
		}
	}
	p_component["thickness_groups"] = result;
	return result;
}

int64_t average_groups(std::vector<Vector3> &p_offsets, const std::vector<std::vector<int32_t>> &p_groups) {
	int64_t synchronized = 0;
	for (const std::vector<int32_t> &group : p_groups) {
		Vector3 shared;
		for (const int32_t v : group) {
			shared += p_offsets[v];
		}
		shared /= (real_t)group.size();
		for (const int32_t v : group) {
			if (!p_offsets[v].is_equal_approx(shared)) {
				synchronized++;
			}
			p_offsets[v] = shared;
		}
	}
	return synchronized;
}

Dictionary component_neighbors(Dictionary p_component) {
	if (p_component.has("topology_neighbors")) {
		return p_component["topology_neighbors"];
	}
	const PackedInt32Array indices = p_component["indices"];
	std::map<int64_t, size_t> at;
	std::vector<int64_t> order;
	std::vector<std::vector<int32_t>> lists;
	std::vector<std::unordered_set<int64_t>> seen;
	auto entry = [&](int64_t v) {
		const auto added = at.emplace(v, order.size());
		if (added.second) {
			order.push_back(v);
			lists.emplace_back();
			seen.emplace_back();
		}
		return added.first->second;
	};
	auto link = [&](int64_t a, int64_t b) {
		const size_t i = entry(a);
		if (seen[i].insert(b).second) {
			lists[i].push_back((int32_t)b);
		}
	};
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		for (int corner = 0; corner < 3; corner++) {
			const int64_t first = indices[start + corner];
			const int64_t second = indices[start + (corner + 1) % 3];
			entry(first);
			entry(second);
			link(first, second);
			link(second, first);
		}
	}
	Dictionary result;
	for (size_t i = 0; i < order.size(); i++) {
		PackedInt32Array adjacent;
		for (const int32_t v : lists[i]) {
			adjacent.push_back(v);
		}
		result[order[i]] = adjacent;
	}
	p_component["topology_neighbors"] = result;
	return result;
}

int64_t synchronize_thickness(const Dictionary &p_mesh_states, Dictionary &p_offsets, const String &p_filter_mesh, int64_t p_filter_surface) {
	int64_t synchronized = 0;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		if (!p_filter_mesh.is_empty() && mesh_key != p_filter_mesh) {
			continue;
		}
		const Dictionary state = p_mesh_states[keys[k]];
		const Array surfaces = state["surfaces"];
		Array mesh_offsets = p_offsets[mesh_key];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			if (p_filter_surface >= 0 && s != p_filter_surface) {
				continue;
			}
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			std::vector<Vector3> offsets = to_vector(mesh_offsets[s]);
			const Array components = surface["components"];
			for (int64_t c = 0; c < components.size(); c++) {
				const Dictionary component = components[c];
				const Array found = thickness_groups(surface, component);
				if (found.is_empty()) {
					continue;
				}
				std::vector<std::vector<int32_t>> groups;
				for (int64_t g = 0; g < found.size(); g++) {
					const PackedInt32Array group = found[g];
					groups.emplace_back(group.ptr(), group.ptr() + group.size());
				}
				synchronized += average_groups(offsets, groups);
				// smooth over the component, keeping the groups together
				const Dictionary neighbors = component_neighbors(component);
				const PackedInt32Array indices = component["vertex_indices"];
				std::vector<PackedInt32Array> adjacent_of(indices.size());
				for (int64_t i = 0; i < indices.size(); i++) {
					adjacent_of[i] = neighbors.get((int64_t)indices[i], PackedInt32Array());
				}
				for (int pass = 0; pass < THICK_SHAPE_SMOOTH_PASSES; pass++) {
					std::vector<Vector3> next = offsets;
					for (int64_t i = 0; i < indices.size(); i++) {
						const PackedInt32Array &adjacent = adjacent_of[i];
						if (adjacent.size() == 0) {
							continue;
						}
						const int32_t *around = adjacent.ptr();
						Vector3 average;
						for (int64_t n = 0; n < adjacent.size(); n++) {
							average += offsets[around[n]];
						}
						average /= (real_t)adjacent.size();
						next[indices[i]] = offsets[indices[i]].lerp(average, (real_t)THICK_SHAPE_SMOOTH_BLEND);
					}
					offsets.swap(next);
					average_groups(offsets, groups);
				}
				synchronized += average_groups(offsets, groups);
			}
			mesh_offsets[s] = to_packed(offsets);
		}
		p_offsets[mesh_key] = mesh_offsets;
	}
	return synchronized;
}

Dictionary depth_map(const Dictionary &p_descriptor, const Array &p_triangles, const Dictionary &p_grid, double p_cell_size, double p_normal_sign, double p_search_radius) {
	const Dictionary surface = p_descriptor["surface"];
	Array arrays = ((Array)surface["arrays"]).duplicate(true);
	arrays[Mesh::ARRAY_VERTEX] = ((PackedVector3Array)surface["base_vertices"]).duplicate();
	const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh_of(p_descriptor["mesh_instance"]), arrays);
	Dictionary cells;
	double total = 0.0;
	int64_t count = 0;
	const PackedInt32Array indices = p_descriptor["vertex_indices"];
	for (int64_t i = 0; i < indices.size(); i++) {
		const Vector3 point = world[indices[i]];
		const Dictionary projection = OutfitFitGeometry::closest_body_projection(point, p_triangles, p_grid, p_cell_size, p_search_radius, p_normal_sign);
		if (projection.is_empty()) {
			continue;
		}
		const Vector3 normal = projection["normal"];
		const double depth = (point - (Vector3)projection["position"]).dot(normal);
		const Vector3i cell = OutfitFitGeometry::grid_cell(projection["position"], ORDER_CELL_SIZE);
		const Vector2 sample = cells.get(cell, Vector2());
		cells[cell] = sample + Vector2((real_t)depth, 1.0f);
		total += depth;
		count++;
	}
	Dictionary out;
	out["cells"] = cells;
	out["average"] = count > 0 ? total / (double)count : 0.0;
	return out;
}

bool pair_before(const Variant &p_first, const Variant &p_second) {
	const Dictionary first = p_first;
	const Dictionary second = p_second;
	if ((int64_t)first["level"] == (int64_t)second["level"]) {
		return (String)first["outer_id"] < (String)second["outer_id"];
	}
	return (int64_t)first["level"] < (int64_t)second["level"];
}

bool first_vertex_before(const Variant &p_first, const Variant &p_second) {
	return (int64_t)((Dictionary)p_first)["first_vertex"] < (int64_t)((Dictionary)p_second)["first_vertex"];
}

// The disconnected pieces of a surface (optionally welding vertices at the same place), in the order of their first vertex.
TypedArray<Dictionary> split_surface(const Array &p_arrays, bool p_weld) {
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array indices = p_arrays[Mesh::ARRAY_INDEX];
	if (indices.size() == 0) {
		indices.resize(vertices.size());
		for (int64_t v = 0; v < vertices.size(); v++) {
			indices.set(v, (int32_t)v);
		}
	}
	std::vector<int32_t> parents(vertices.size());
	for (int64_t v = 0; v < vertices.size(); v++) {
		parents[v] = (int32_t)v;
	}
	auto root_of = [&parents](int64_t vertex) {
		int64_t root = vertex;
		while (parents[root] != root) {
			root = parents[root];
		}
		int64_t current = vertex;
		while (parents[current] != current) {
			const int64_t next = parents[current];
			parents[current] = (int32_t)root;
			current = next;
		}
		return root;
	};
	auto join = [&](int64_t first, int64_t second) {
		const int64_t a = root_of(first);
		const int64_t b = root_of(second);
		if (a != b) {
			parents[b] = (int32_t)a;
		}
	};
	if (p_weld) {
		std::map<Key3, int64_t> owners;
		for (int64_t v = 0; v < vertices.size(); v++) {
			const auto added = owners.emplace(position_key(vertices[v]), v);
			if (!added.second) {
				join(v, added.first->second);
			}
		}
	}
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		join(indices[start], indices[start + 1]);
		join(indices[start], indices[start + 2]);
	}
	std::map<int64_t, size_t> group_of;
	std::vector<PackedInt32Array> grouped_indices;
	std::vector<std::vector<int64_t>> grouped_vertices;
	std::vector<std::unordered_set<int64_t>> seen;
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		const int64_t root = root_of(indices[start]);
		const auto added = group_of.emplace(root, grouped_indices.size());
		if (added.second) {
			grouped_indices.push_back(PackedInt32Array());
			grouped_vertices.emplace_back();
			seen.emplace_back();
		}
		const size_t group = added.first->second;
		for (int corner = 0; corner < 3; corner++) {
			const int64_t vertex = indices[start + corner];
			grouped_indices[group].push_back((int32_t)vertex);
			if (seen[group].insert(vertex).second) {
				grouped_vertices[group].push_back(vertex);
			}
		}
	}
	Array result;
	for (size_t group = 0; group < grouped_indices.size(); group++) {
		PackedInt32Array own;
		int64_t first = 2147483647;
		for (const int64_t vertex : grouped_vertices[group]) {
			own.push_back((int32_t)vertex);
			first = std::min(first, vertex);
		}
		Dictionary component;
		component["indices"] = grouped_indices[group];
		component["vertex_indices"] = own;
		component["first_vertex"] = first;
		result.append(component);
	}
	result.sort_custom(callable_mp_static(&first_vertex_before));
	TypedArray<Dictionary> typed;
	for (int64_t i = 0; i < result.size(); i++) {
		typed.append(result[i]);
	}
	return typed;
}

} // namespace

int64_t OutfitFitComponents::synchronize_auto_offset_seams(const Dictionary &p_mesh_states, Dictionary p_offsets, const String &p_filter_mesh, int64_t p_filter_surface) {
	int64_t synchronized = 0;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		if (!p_filter_mesh.is_empty() && mesh_key != p_filter_mesh) {
			continue;
		}
		const Dictionary state = p_mesh_states[keys[k]];
		const Array surfaces = state["surfaces"];
		Array mesh_offsets = p_offsets[mesh_key];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			if (p_filter_surface >= 0 && s != p_filter_surface) {
				continue;
			}
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			const PackedVector3Array vertices = surface["base_vertices"];
			std::vector<Vector3> offsets = to_vector(mesh_offsets[s]);
			std::map<Key3, std::vector<int64_t>> groups;
			for (int64_t v = 0; v < vertices.size(); v++) {
				groups[position_key(vertices[v])].push_back(v);
			}
			// (the groups do not share vertices, so their order does not matter)
			for (const auto &group : groups) {
				const std::vector<int64_t> &members = group.second;
				if (members.size() < 2) {
					continue;
				}
				Vector3 average;
				for (const int64_t v : members) {
					average += offsets[v];
				}
				average /= (real_t)members.size();
				for (const int64_t v : members) {
					if (!offsets[v].is_equal_approx(average)) {
						synchronized++;
					}
					offsets[v] = average;
				}
			}
			mesh_offsets[s] = to_packed(offsets);
		}
		p_offsets[mesh_key] = mesh_offsets;
	}
	return synchronized;
}

int64_t OutfitFitComponents::synchronize_auto_offset_constraints(const Dictionary &p_mesh_states, Dictionary p_offsets, const String &p_filter_mesh, int64_t p_filter_surface) {
	int64_t synchronized = synchronize_auto_offset_seams(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	synchronized += synchronize_panels(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	synchronized += synchronize_thickness(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	synchronized += synchronize_panels(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	synchronized += synchronize_auto_offset_seams(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	synchronized += synchronize_panels(p_mesh_states, p_offsets, p_filter_mesh, p_filter_surface);
	return synchronized;
}

Vector3 OutfitFitComponents::center(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	const Dictionary surface = surface_of(p_mesh_states, p_mesh_key, p_surface);
	if (surface.is_empty()) {
		return Vector3();
	}
	const Dictionary state = p_mesh_states[p_mesh_key];
	const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh_of(state["node"]), surface["arrays"]);
	const PackedInt32Array selected = vertex_indices(p_mesh_states, p_mesh_key, p_surface, p_component);
	Vector3 sum;
	int64_t count = 0;
	if (selected.size() == 0) {
		for (int64_t i = 0; i < world.size(); i++) {
			sum += world[i];
			count++;
		}
	} else {
		for (int64_t i = 0; i < selected.size(); i++) {
			sum += world[selected[i]];
			count++;
		}
	}
	return count > 0 ? sum / (real_t)count : Vector3();
}

void OutfitFitLayers::_bind_methods() {
	const StringName cls = "OutfitFitLayers";
	ClassDB::bind_static_method(cls, D_METHOD("compute_authored_order", "mesh_states", "body_triangles", "body_grid", "body_cell_size", "body_normal_sign", "search_radius"), &OutfitFitLayers::compute_authored_order);
	ClassDB::bind_static_method(cls, D_METHOD("resolve_pass", "mesh_states", "auto_surface_offsets", "authored_order", "context", "filter_mesh", "filter_surface", "filter_component", "target_level"), &OutfitFitLayers::resolve_pass, DEFVAL(String()), DEFVAL(-1), DEFVAL(-1), DEFVAL(-1));
	ClassDB::bind_static_method(cls, D_METHOD("surface_components", "arrays"), &OutfitFitLayers::surface_components);
	ClassDB::bind_static_method(cls, D_METHOD("surface_layer_components", "arrays"), &OutfitFitLayers::surface_layer_components);
}

TypedArray<Dictionary> OutfitFitLayers::surface_components(const Array &p_arrays) {
	return split_surface(p_arrays, true);
}

TypedArray<Dictionary> OutfitFitLayers::surface_layer_components(const Array &p_arrays) {
	return split_surface(p_arrays, false);
}

Dictionary OutfitFitLayers::compute_authored_order(const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_body_cell_size, double p_body_normal_sign, double p_search_radius) {
	const TypedArray<Dictionary> surfaces = descriptors_of(p_mesh_states);
	Dictionary depth_maps;
	for (int64_t i = 0; i < surfaces.size(); i++) {
		const Dictionary descriptor = surfaces[i];
		depth_maps[descriptor["id"]] = depth_map(descriptor, p_body_triangles, p_body_grid, p_body_cell_size, p_body_normal_sign, p_search_radius);
	}
	// which of two pieces is authored outside the other, where both project onto the same body cells
	TypedArray<Dictionary> pairs;
	for (int64_t i = 0; i < surfaces.size(); i++) {
		for (int64_t j = i + 1; j < surfaces.size(); j++) {
			const String first = ((Dictionary)surfaces[i])["id"];
			const String second = ((Dictionary)surfaces[j])["id"];
			const Dictionary first_map = depth_maps[first];
			const Dictionary second_map = depth_maps[second];
			const Dictionary first_cells = first_map["cells"];
			const Dictionary second_cells = second_map["cells"];
			double total = 0.0;
			int64_t count = 0;
			const Array cells = first_cells.keys();
			for (int64_t c = 0; c < cells.size(); c++) {
				if (!second_cells.has(cells[c])) {
					continue;
				}
				const Vector2 a = first_cells[cells[c]];
				const Vector2 b = second_cells[cells[c]];
				if (a.y <= 0.0f || b.y <= 0.0f) {
					continue;
				}
				total += (double)a.x / (double)a.y - (double)b.x / (double)b.y;
				count++;
			}
			if (count == 0) {
				continue;
			}
			double difference = total / (double)count;
			if (std::abs(difference) < 0.0001) {
				difference = (double)first_map["average"] - (double)second_map["average"];
			}
			Dictionary pair;
			pair["inner_id"] = difference >= 0.0 ? second : first;
			pair["outer_id"] = difference >= 0.0 ? first : second;
			pair["shared_cells"] = count;
			pairs.append(pair);
		}
	}
	// layer levels: a topological order, cycles broken by average depth
	Dictionary levels;
	Dictionary indegrees;
	Dictionary outgoing;
	for (int64_t i = 0; i < surfaces.size(); i++) {
		const String id = ((Dictionary)surfaces[i])["id"];
		levels[id] = 1;
		indegrees[id] = 0;
		outgoing[id] = Array();
	}
	for (int64_t i = 0; i < pairs.size(); i++) {
		const Dictionary pair = pairs[i];
		const String inner = pair["inner_id"];
		const String outer = pair["outer_id"];
		Array out = outgoing[inner];
		out.append(outer);
		indegrees[outer] = (int64_t)indegrees[outer] + 1;
	}
	std::vector<String> ready;
	const Array ids = indegrees.keys();
	for (int64_t i = 0; i < ids.size(); i++) {
		if ((int64_t)indegrees[ids[i]] == 0) {
			ready.push_back(ids[i]);
		}
	}
	std::sort(ready.begin(), ready.end());
	Dictionary processed;
	while (!ready.empty()) {
		const String inner = ready.front();
		ready.erase(ready.begin());
		processed[inner] = true;
		const Array out = outgoing[inner];
		for (int64_t i = 0; i < out.size(); i++) {
			const String outer = out[i];
			levels[outer] = std::max((int64_t)levels[outer], (int64_t)levels[inner] + 1);
			indegrees[outer] = (int64_t)indegrees[outer] - 1;
			if ((int64_t)indegrees[outer] == 0) {
				ready.push_back(outer);
				std::sort(ready.begin(), ready.end());
			}
		}
	}
	std::vector<std::pair<double, String>> cyclic;
	for (int64_t i = 0; i < ids.size(); i++) {
		if (!processed.has(ids[i])) {
			cyclic.push_back({ (double)((Dictionary)depth_maps[ids[i]])["average"], ids[i] });
		}
	}
	std::stable_sort(cyclic.begin(), cyclic.end(), [](const std::pair<double, String> &a, const std::pair<double, String> &b) { return a.first < b.first; });
	int64_t cycle_level = 2;
	for (const auto &entry : cyclic) {
		levels[entry.second] = cycle_level++;
	}
	int64_t maximum = 0;
	for (int64_t i = 0; i < pairs.size(); i++) {
		Dictionary pair = pairs[i];
		const int64_t level = levels.get(pair["outer_id"], 1);
		pair["level"] = level;
		maximum = std::max(maximum, level);
	}
	pairs.sort_custom(callable_mp_static(&pair_before));
	Dictionary result;
	result["pairs"] = pairs;
	result["levels"] = maximum;
	result["components"] = surfaces.size();
	return result;
}

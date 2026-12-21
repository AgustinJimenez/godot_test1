#include "outfit_fit_solver_native.h"

#include "outfit_fit_math_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_set>
#include <vector>

using namespace godot;

namespace {

const double THICK_SHAPE_SMOOTH_BLEND = 0.35;
const int THICK_SHAPE_SMOOTH_PASSES = 8;
const double MAXIMUM_RIGID_ATTACHMENT_CORRECTION = 0.03;
const double RIGID_CLEARANCE_SCALE_PERCENTILE = 0.90;
const double MINIMUM_RIGID_COMPONENT_SCALE = 1.0;
const double MAXIMUM_RIGID_COMPONENT_SCALE = 1.12;
const double ORDER_CELL_SIZE = 0.08;
const double COMPONENT_DEPTH_CELL_SIZE = 0.03;
const int AUTO_FIT_PASSES = 3;
const double AUTO_MAX_STEP = 0.03;
const int AUTO_SMOOTH_PASSES = 2;
const double AUTO_SMOOTH_BLEND = 0.4;
const double CLOTH_LAYER_STEP = 0.003;
const int CLOTH_LAYER_MAX_PASSES = 12;
const double COLLISION_STEP = 0.002;
const int COLLISION_PASSES = 16;
const double LAYER_CLEARANCE = 0.002;
const double RIGID_CLEARANCE_MARGIN = 0.005;

typedef std::array<int64_t, 3> Key3;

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

MeshInstance3D *mesh_of(const Variant &p_value) {
	return p_value.get_type() == Variant::OBJECT ? Object::cast_to<MeshInstance3D>((Object *)p_value) : nullptr;
}

Dictionary surface_of(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface) {
	const Dictionary state = p_mesh_states.get(p_mesh_key, Dictionary());
	const Array surfaces = state.get("surfaces", Array());
	if (p_surface < 0 || p_surface >= surfaces.size()) {
		return Dictionary();
	}
	return surfaces[p_surface];
}

String display_name(const String &p_node_name, const Dictionary &p_surface, int64_t p_component, const PackedInt32Array &p_indices, int64_t p_accessory) {
	if (p_node_name.contains("Male_Peasant_Body")) {
		const PackedVector3Array vertices = p_surface["base_vertices"];
		AABB bounds;
		bool has_bounds = false;
		for (int64_t i = 0; i < p_indices.size(); i++) {
			const AABB point(vertices[p_indices[i]], Vector3());
			bounds = has_bounds ? bounds.merge(point) : point;
			has_bounds = true;
		}
		if (bounds.size.y > 0.3) {
			return "Shirt";
		}
		if (p_indices.size() > 500) {
			return "Leather belt";
		}
		if (p_indices.size() > 100) {
			return "Metal buckle";
		}
		return String("Accessory ") + String::num_int64(p_accessory);
	}
	return String("Piece ") + String::num_int64(p_component + 1) + String(" (") + String::num_int64(p_indices.size()) + String(" vertices)");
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

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitComponents

void OutfitFitComponents::_bind_methods() {
	const StringName cls = "OutfitFitComponents";
	ClassDB::bind_static_method(cls, D_METHOD("clothing_surfaces", "mesh_states"), &OutfitFitComponents::clothing_surfaces);
	ClassDB::bind_static_method(cls, D_METHOD("surface_components", "mesh_states", "mesh_key", "surface_index"), &OutfitFitComponents::surface_components);
	ClassDB::bind_static_method(cls, D_METHOD("vertex_indices", "mesh_states", "mesh_key", "surface_index", "component_index"), &OutfitFitComponents::vertex_indices);
	ClassDB::bind_static_method(cls, D_METHOD("vertex_set", "surface", "component_index"), &OutfitFitComponents::vertex_set);
	ClassDB::bind_static_method(cls, D_METHOD("is_clothing_surface", "material"), &OutfitFitComponents::is_clothing_surface);
	ClassDB::bind_static_method(cls, D_METHOD("dot_material", "color"), &OutfitFitComponents::dot_material);
	ClassDB::bind_static_method(cls, D_METHOD("rebuild_preview_mesh", "source", "surfaces", "mesh_key", "clipping_colors", "visualize_clipping", "isolation", "deform_vertices"), &OutfitFitComponents::rebuild_preview_mesh);
	ClassDB::bind_static_method(cls, D_METHOD("source_surface_index", "mesh", "rendered_surface_index"), &OutfitFitComponents::source_surface_index);
	ClassDB::bind_static_method(cls, D_METHOD("synchronize_auto_offset_seams", "mesh_states", "auto_surface_offsets", "filter_mesh", "filter_surface"), &OutfitFitComponents::synchronize_auto_offset_seams, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_static_method(cls, D_METHOD("synchronize_auto_offset_constraints", "mesh_states", "auto_surface_offsets", "filter_mesh", "filter_surface"), &OutfitFitComponents::synchronize_auto_offset_constraints, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_static_method(cls, D_METHOD("center", "mesh_states", "mesh_key", "surface_index", "component_index"), &OutfitFitComponents::center);
}

TypedArray<Dictionary> OutfitFitComponents::clothing_surfaces(const Dictionary &p_mesh_states) {
	TypedArray<Dictionary> result;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = mesh_of(state.get("node", Variant()));
		const String node_name = mesh != nullptr ? String(mesh->get_name()).trim_suffix(":Mesh") : String();
		const Array surfaces = state["surfaces"];
		int cloth = 0;
		for (int64_t s = 0; s < surfaces.size(); s++) {
			if ((bool)((Dictionary)surfaces[s]).get("is_clothing", false)) {
				cloth++;
			}
		}
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			if (!(bool)surface.get("is_clothing", false)) {
				continue;
			}
			const Ref<Material> material = surface.get("material", Variant());
			const String material_name = material.is_valid() ? material->get_name() : String();
			const String surface_name = surface.get("name", "");
			String display = !node_name.is_empty() ? node_name : material_name;
			if (display.is_empty()) {
				display = String("Surface ") + String::num_int64(s);
			}
			if (cloth > 1 && !surface_name.is_empty()) {
				display += String(" / ") + surface_name;
			}
			Dictionary entry;
			entry["name"] = display;
			entry["mesh_key"] = mesh_key;
			entry["surface_index"] = s;
			result.append(entry);
		}
	}
	return result;
}

TypedArray<Dictionary> OutfitFitComponents::surface_components(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface) {
	TypedArray<Dictionary> result;
	const Dictionary surface = surface_of(p_mesh_states, p_mesh_key, p_surface);
	if (surface.is_empty()) {
		return result;
	}
	const Dictionary state = p_mesh_states[p_mesh_key];
	MeshInstance3D *mesh = mesh_of(state.get("node", Variant()));
	const String node_name = mesh != nullptr ? String(mesh->get_name()) : String();
	const Array components = surface.get("components", Array());
	int64_t accessory = 1;
	for (int64_t c = 0; c < components.size(); c++) {
		const PackedInt32Array indices = ((Dictionary)components[c])["vertex_indices"];
		const String name = display_name(node_name, surface, c, indices, accessory);
		if (name.begins_with("Accessory")) {
			accessory++;
		}
		Dictionary entry;
		entry["name"] = name;
		entry["component_index"] = c;
		entry["vertex_count"] = indices.size();
		result.append(entry);
	}
	return result;
}

PackedInt32Array OutfitFitComponents::vertex_indices(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	const Dictionary surface = surface_of(p_mesh_states, p_mesh_key, p_surface);
	if (surface.is_empty()) {
		return PackedInt32Array();
	}
	const Array components = surface.get("components", Array());
	if (p_component < 0 || p_component >= components.size()) {
		return PackedInt32Array();
	}
	return ((Dictionary)components[p_component])["vertex_indices"];
}

Dictionary OutfitFitComponents::vertex_set(const Dictionary &p_surface, int64_t p_component) {
	Dictionary result;
	if (p_component < 0) {
		return result;
	}
	const Array components = p_surface.get("components", Array());
	if (p_component >= components.size()) {
		return result;
	}
	const PackedInt32Array indices = ((Dictionary)components[p_component])["vertex_indices"];
	for (int64_t i = 0; i < indices.size(); i++) {
		result[(int64_t)indices[i]] = true;
	}
	return result;
}

bool OutfitFitComponents::is_clothing_surface(const Ref<Material> &p_material) {
	if (p_material.is_null()) {
		return true;
	}
	const String name = p_material->get_name().to_lower();
	return !name.contains("regular_male") && !name.contains("regular_female");
}

Ref<StandardMaterial3D> OutfitFitComponents::dot_material(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_DONT_RECEIVE_SHADOWS, true);
	return material;
}

Dictionary OutfitFitComponents::rebuild_preview_mesh(const Ref<Mesh> &p_source, Array p_surfaces, const String &p_mesh_key, const Dictionary &p_clipping_colors, bool p_visualize_clipping,
		const Dictionary &p_isolation, const Callable &p_deform_vertices) {
	for (int64_t s = 0; s < p_surfaces.size(); s++) {
		Dictionary surface = p_surfaces[s];
		PackedVector3Array base = surface["base_vertices"];
		Variant vertices = base.duplicate();
		if ((bool)surface["is_clothing"]) {
			vertices = p_deform_vertices.call(p_mesh_key, s, base);
		}
		surface["vertices"] = vertices;
		Array arrays = ((Array)surface["arrays"]).duplicate(true);
		arrays[Mesh::ARRAY_VERTEX] = vertices;
		const bool has_clipping = p_visualize_clipping && (bool)surface["is_clothing"] && p_clipping_colors.has(s);
		surface["_has_clipping"] = has_clipping;
		// (rebuilds are cumulative: the imported colours come back after debug rendering)
		arrays[Mesh::ARRAY_COLOR] = has_clipping ? p_clipping_colors[s] : surface["source_colors"];
		surface["arrays"] = arrays;
	}
	const Ref<ArrayMesh> source = p_source;
	Ref<ArrayMesh> rebuilt;
	rebuilt.instantiate();
	if (source.is_valid()) {
		for (int i = 0; i < source->get_blend_shape_count(); i++) {
			rebuilt->add_blend_shape(source->get_blend_shape_name(i));
		}
		rebuilt->set_blend_shape_mode(source->get_blend_shape_mode());
	}
	PackedInt32Array rendered;
	for (int64_t s = 0; s < p_surfaces.size(); s++) {
		if (!p_isolation.is_empty() && ((String)p_isolation["mesh_key"] != p_mesh_key || (int64_t)p_isolation["surface_index"] != s)) {
			continue;
		}
		const Dictionary surface = p_surfaces[s];
		uint64_t format = (uint64_t)(int64_t)surface["format"];
		if ((bool)surface.get("_has_clipping", false)) {
			format |= (uint64_t)Mesh::ARRAY_FORMAT_COLOR;
		}
		Array render = surface["arrays"];
		if (!p_isolation.is_empty()) {
			render = render.duplicate(true);
			const Array components = surface["components"];
			const int64_t component = p_isolation["component_index"];
			if (component < 0 || component >= components.size()) {
				continue;
			}
			render[Mesh::ARRAY_INDEX] = ((Dictionary)components[component])["indices"];
		}
		rebuilt->add_surface_from_arrays((Mesh::PrimitiveType)(int64_t)surface["primitive"], render, surface["blend_shapes"], Dictionary(), BitField<Mesh::ArrayFormat>((int64_t)format));
		const int index = rebuilt->get_surface_count() - 1;
		rebuilt->surface_set_material(index, surface["material"]);
		rebuilt->surface_set_name(index, surface["name"]);
		rendered.push_back((int32_t)s);
	}
	rebuilt->set_meta("source_surface_indices", rendered);
	Dictionary out;
	out["mesh"] = rebuilt;
	out["surface_indices"] = rendered;
	return out;
}

int64_t OutfitFitComponents::source_surface_index(const Ref<Mesh> &p_mesh, int64_t p_rendered) {
	const PackedInt32Array rendered = p_mesh->get_meta("source_surface_indices", PackedInt32Array());
	if (p_rendered < 0 || p_rendered >= rendered.size()) {
		return p_rendered;
	}
	return rendered[p_rendered];
}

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

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitLayers

namespace {

TypedArray<Dictionary> descriptors_of(const Dictionary &p_mesh_states) {
	TypedArray<Dictionary> result;
	const Array keys = p_mesh_states.keys();
	const String separator = String::chr(0x1f);
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = mesh_of(state["node"]);
		const Array surfaces = state["surfaces"];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			const Array components = surface["components"];
			for (int64_t c = 0; c < components.size(); c++) {
				const Dictionary component = components[c];
				Dictionary descriptor;
				descriptor["id"] = mesh_key + separator + String::num_int64(s) + separator + String::num_int64(c);
				descriptor["mesh_key"] = mesh_key;
				descriptor["surface_index"] = s;
				descriptor["component_index"] = c;
				descriptor["mesh_instance"] = mesh;
				descriptor["surface"] = surface;
				descriptor["indices"] = component["indices"];
				descriptor["vertex_indices"] = component["vertex_indices"];
				result.append(descriptor);
			}
		}
	}
	return result;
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

bool nearer_sample(const Variant &p_first, const Variant &p_second) {
	return ((Vector2)p_first).x < ((Vector2)p_second).x;
}

bool first_vertex_before(const Variant &p_first, const Variant &p_second) {
	return (int64_t)((Dictionary)p_first)["first_vertex"] < (int64_t)((Dictionary)p_second)["first_vertex"];
}

Dictionary collision_mesh(const Dictionary &p_descriptor, const Dictionary &p_context) {
	const Dictionary surface = p_descriptor["surface"];
	const PackedVector3Array vertices = OutfitFitGeometry::skin_vertices_world(mesh_of(p_descriptor["mesh_instance"]), surface["arrays"]);
	const PackedInt32Array indices = p_descriptor["indices"];
	AABB bounds;
	bool has_bounds = false;
	TypedArray<Dictionary> triangles;
	Dictionary projections;
	Dictionary depth_samples;
	const PackedInt32Array own = p_descriptor["vertex_indices"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double search_radius = p_context["search_radius"];
	const double normal_sign = p_context["body_normal_sign"];
	for (int64_t i = 0; i < own.size(); i++) {
		const int64_t vertex = own[i];
		const Vector3 point = vertices[vertex];
		const AABB point_bounds(point, Vector3());
		bounds = has_bounds ? bounds.merge(point_bounds) : point_bounds;
		has_bounds = true;
		const Dictionary projection = OutfitFitGeometry::closest_body_projection(point, body_triangles, body_grid, cell_size, search_radius, normal_sign);
		if (projection.is_empty()) {
			continue;
		}
		const Vector3 normal = projection["normal"];
		const double depth = (point - (Vector3)projection["position"]).dot(normal);
		const Vector3i cell = OutfitFitGeometry::grid_cell(projection["position"], COMPONENT_DEPTH_CELL_SIZE);
		Dictionary entry;
		entry["cell"] = cell;
		entry["depth"] = depth;
		entry["normal"] = normal;
		entry["position"] = projection["position"];
		projections[vertex] = entry;
		Array samples = depth_samples.get(cell, Array());
		const Vector3 body = projection["position"];
		samples.append(Vector4(body.x, body.y, body.z, (real_t)depth));
		depth_samples[cell] = samples;
	}
	std::map<Key3, size_t> cell_at;
	std::vector<Vector3i> cells;
	std::vector<PackedInt32Array> buckets;
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		const Vector3 a = vertices[indices[start]];
		const Vector3 b = vertices[indices[start + 1]];
		const Vector3 c = vertices[indices[start + 2]];
		AABB triangle_bounds(a, Vector3());
		triangle_bounds.expand_to(b);
		triangle_bounds.expand_to(c);
		const int64_t stored = triangles.size();
		Dictionary triangle;
		triangle["a"] = a;
		triangle["b"] = b;
		triangle["c"] = c;
		triangle["normal"] = (b - a).cross(c - a).normalized();
		triangles.append(triangle);
		const Vector3i low = OutfitFitGeometry::grid_cell(triangle_bounds.position, cell_size);
		const Vector3i high = OutfitFitGeometry::grid_cell(triangle_bounds.position + triangle_bounds.size, cell_size);
		for (int x = low.x; x <= high.x; x++) {
			for (int y = low.y; y <= high.y; y++) {
				for (int z = low.z; z <= high.z; z++) {
					const auto added = cell_at.emplace(Key3{ x, y, z }, cells.size());
					if (added.second) {
						cells.push_back(Vector3i(x, y, z));
						buckets.push_back(PackedInt32Array());
					}
					buckets[added.first->second].push_back((int32_t)stored);
				}
			}
		}
	}
	Dictionary grid;
	for (size_t i = 0; i < cells.size(); i++) {
		grid[cells[i]] = buckets[i];
	}
	Dictionary out;
	out["mesh_key"] = p_descriptor["mesh_key"];
	out["surface_index"] = p_descriptor["surface_index"];
	out["vertices"] = vertices;
	out["indices"] = indices;
	out["bounds"] = bounds;
	out["triangles"] = triangles;
	out["grid"] = grid;
	out["projections"] = projections;
	out["depth_samples"] = depth_samples;
	return out;
}

bool is_selected(const Dictionary &p_descriptor, const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	return (String)p_descriptor["mesh_key"] == p_mesh_key && (int64_t)p_descriptor["surface_index"] == p_surface && (p_component < 0 || (int64_t)p_descriptor["component_index"] == p_component);
}

Variant neighbor_depth(const Dictionary &p_samples, const Vector3i &p_center, const Vector3 &p_position) {
	Array nearest;
	for (int x = -1; x < 2; x++) {
		for (int y = -1; y < 2; y++) {
			for (int z = -1; z < 2; z++) {
				const Vector3i cell = p_center + Vector3i(x, y, z);
				if (!p_samples.has(cell)) {
					continue;
				}
				const Array samples = p_samples[cell];
				for (int64_t i = 0; i < samples.size(); i++) {
					const Vector4 sample = samples[i];
					const double distance = p_position.distance_to(Vector3(sample.x, sample.y, sample.z));
					if (distance > 0.06) {
						continue;
					}
					nearest.append(Vector2((real_t)distance, sample.w));
				}
			}
		}
	}
	nearest.sort_custom(callable_mp_static(&nearer_sample));
	if (nearest.is_empty()) {
		return Variant();
	}
	double weighted = 0.0;
	double total = 0.0;
	for (int64_t i = 0; i < std::min((int64_t)nearest.size(), (int64_t)4); i++) {
		const Vector2 sample = nearest[i];
		const double weight = 1.0 / std::max((double)sample.x, 0.001);
		weighted += sample.y * weight;
		total += weight;
	}
	return weighted / total;
}

int64_t separate_pair(const Dictionary &p_moving, const Dictionary &p_moving_collision, const Dictionary &p_reference, Dictionary &p_offsets, const Dictionary &p_context, double p_direction) {
	const String mesh_key = p_moving["mesh_key"];
	const int64_t surface = p_moving["surface_index"];
	MeshInstance3D *mesh = mesh_of(p_moving["mesh_instance"]);
	Array mesh_offsets = p_offsets[mesh_key];
	PackedVector3Array offsets = mesh_offsets[surface];
	Vector3 *write = offsets.ptrw();
	const bool same_surface = mesh_key == (String)p_reference["mesh_key"] && surface == (int64_t)p_reference["surface_index"];
	const PackedVector3Array world = p_moving_collision["vertices"];
	const double maximum = p_context["maximum_offset"];
	const double layer_step = p_context["layer_step"];
	const double body_clearance = p_context["body_clearance"];
	int64_t pushed = 0;
	auto push = [&](int64_t vertex, const Vector3 &pushed_world) {
		const Vector3 current = world[vertex];
		const Vector3 delta = mesh->to_local(pushed_world) - mesh->to_local(current);
		write[vertex] = (write[vertex] + delta).limit_length((real_t)maximum);
		pushed++;
	};
	if (same_surface) {
		const Dictionary projections = p_moving_collision["projections"];
		const Dictionary samples = p_reference["depth_samples"];
		const double clearance = p_context["layer_clearance"];
		const PackedInt32Array own = p_moving["vertex_indices"];
		for (int64_t i = 0; i < own.size(); i++) {
			const int64_t vertex = own[i];
			if (!projections.has(vertex)) {
				continue;
			}
			const Dictionary projection = projections[vertex];
			const Variant reference = neighbor_depth(samples, projection["cell"], projection["position"]);
			if (reference.get_type() == Variant::NIL) {
				continue;
			}
			const double depth = projection["depth"];
			double distance = 0.0;
			if (p_direction > 0.0) {
				distance = (double)reference + clearance - depth;
			} else {
				distance = depth - ((double)reference - clearance);
				distance = std::min(distance, depth - body_clearance);
			}
			distance = std::min(distance, layer_step);
			if (distance <= 0.0) {
				continue;
			}
			push(vertex, world[vertex] + (Vector3)projection["normal"] * (real_t)distance * (real_t)p_direction);
		}
	} else {
		const Dictionary intersections = OutfitFitGeometry::find_intersections(world, p_moving_collision["indices"], p_reference["triangles"], p_reference["grid"], p_context["body_cell_size"], 1.0);
		const Array marked = ((Dictionary)intersections["cloth_vertices"]).keys();
		if (marked.is_empty()) {
			return 0;
		}
		const Array body_triangles = p_context["body_triangles"];
		const Dictionary body_grid = p_context["body_grid"];
		for (int64_t i = 0; i < marked.size(); i++) {
			const int64_t vertex = marked[i];
			const Vector3 current = world[vertex];
			const Dictionary projection = OutfitFitGeometry::closest_body_projection(current, body_triangles, body_grid, p_context["body_cell_size"], p_context["search_radius"], p_context["body_normal_sign"]);
			if (projection.is_empty()) {
				continue;
			}
			const Vector3 normal = projection["normal"];
			const double depth = (current - (Vector3)projection["position"]).dot(normal);
			double distance = layer_step;
			if (p_direction < 0.0) {
				distance = std::min(distance, depth - body_clearance);
			}
			if (distance <= 0.0) {
				continue;
			}
			push(vertex, current + normal * (real_t)distance * (real_t)p_direction);
		}
	}
	mesh_offsets[surface] = offsets;
	p_offsets[mesh_key] = mesh_offsets;
	return pushed;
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

int64_t OutfitFitLayers::resolve_pass(const Dictionary &p_mesh_states, Dictionary p_offsets, const Dictionary &p_authored_order, const Dictionary &p_context, const String &p_filter_mesh,
		int64_t p_filter_surface, int64_t p_filter_component, int64_t p_target_level) {
	const TypedArray<Dictionary> descriptors = descriptors_of(p_mesh_states);
	Dictionary by_id;
	for (int64_t i = 0; i < descriptors.size(); i++) {
		by_id[((Dictionary)descriptors[i])["id"]] = descriptors[i];
	}
	Dictionary collision_meshes;
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	int64_t pushed = 0;
	const Array pairs = p_authored_order.get("pairs", Array());
	for (int64_t i = 0; i < pairs.size(); i++) {
		const Dictionary pair = pairs[i];
		if (p_target_level >= 0 && (int64_t)pair["level"] != p_target_level) {
			continue;
		}
		const Dictionary outer = by_id.get(pair["outer_id"], Dictionary());
		const Dictionary inner = by_id.get(pair["inner_id"], Dictionary());
		if (outer.is_empty() || inner.is_empty()) {
			continue;
		}
		Dictionary moving = outer;
		Dictionary reference = inner;
		double direction = 1.0;
		if (filtering) {
			const bool outer_selected = is_selected(outer, p_filter_mesh, p_filter_surface, p_filter_component);
			const bool inner_selected = is_selected(inner, p_filter_mesh, p_filter_surface, p_filter_component);
			if (!outer_selected) {
				if (!inner_selected) {
					continue;
				}
				moving = inner;
				reference = outer;
				direction = -1.0;
			}
		}
		for (const Dictionary &descriptor : { moving, reference }) {
			if (!collision_meshes.has(descriptor["id"])) {
				collision_meshes[descriptor["id"]] = collision_mesh(descriptor, p_context);
			}
		}
		const Dictionary moving_collision = collision_meshes[moving["id"]];
		const Dictionary reference_collision = collision_meshes[reference["id"]];
		if (!((AABB)moving_collision["bounds"]).intersects((AABB)reference_collision["bounds"])) {
			continue;
		}
		pushed += separate_pair(moving, moving_collision, reference_collision, p_offsets, p_context, direction);
	}
	return pushed;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitSolver

namespace {

double contact_error(double p_signed_distance, double p_clearance, bool p_intersects, bool p_enforce_clearance) {
	if (p_enforce_clearance && !p_intersects) {
		return std::max(p_clearance + RIGID_CLEARANCE_MARGIN - p_signed_distance, 0.0);
	}
	return OutfitFitGeometry::clipping_error(p_signed_distance, p_clearance, p_intersects, COLLISION_STEP);
}

int64_t resolve_body_intersections(const Dictionary &p_context, double p_clearance, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	const Dictionary mesh_states = p_context["mesh_states"];
	Dictionary auto_offsets = p_context["auto_offsets"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double normal_sign = p_context["body_normal_sign"];
	const Callable rebuild = p_context["rebuild_geometry"];
	const Callable project = p_context["closest_body_projection"];
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	int64_t remaining = 0;
	for (int pass = 0; pass < COLLISION_PASSES; pass++) {
		int64_t pushed = 0;
		const Array keys = mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			const String mesh_key = keys[k];
			if (filtering && mesh_key != p_filter_mesh) {
				continue;
			}
			const Dictionary state = mesh_states[keys[k]];
			MeshInstance3D *mesh = mesh_of(state["node"]);
			const Array surfaces = state["surfaces"];
			Array mesh_offsets = auto_offsets[mesh_key];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				const Dictionary surface = surfaces[s];
				if (!(bool)surface["is_clothing"]) {
					continue;
				}
				const Dictionary allowed = OutfitFitComponents::vertex_set(surface, filtering ? p_filter_component : -1);
				const Array arrays = surface["arrays"];
				const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
				const Dictionary intersections = OutfitFitGeometry::find_intersections(world, arrays[Mesh::ARRAY_INDEX], body_triangles, body_grid, cell_size, normal_sign);
				const Array marked = ((Dictionary)intersections["cloth_vertices"]).keys();
				const Dictionary normals = intersections["cloth_normals"];
				PackedVector3Array offsets = mesh_offsets[s];
				Vector3 *write = offsets.ptrw();
				for (int64_t i = 0; i < marked.size(); i++) {
					const int64_t vertex = marked[i];
					if (!allowed.is_empty() && !allowed.has(vertex)) {
						continue;
					}
					const Vector3 current = world[vertex];
					Vector3 normal = ((Vector3)normals.get(vertex, Vector3())).normalized();
					if (normal.is_zero_approx()) {
						const Dictionary projection = project.call(current, String());
						if (projection.is_empty()) {
							continue;
						}
						normal = projection["normal"];
					}
					const Vector3 moved = current + normal * (real_t)std::max(COLLISION_STEP, p_clearance * 0.5);
					write[vertex] += mesh->to_local(moved) - mesh->to_local(current);
					pushed++;
				}
				mesh_offsets[s] = offsets;
			}
			auto_offsets[mesh_key] = mesh_offsets;
		}
		OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
		remaining = pushed;
		if (pushed == 0) {
			break;
		}
		rebuild.call();
	}
	return remaining;
}

} // namespace

void OutfitFitSolver::_bind_methods() {
	ClassDB::bind_static_method("OutfitFitSolver", D_METHOD("run", "context", "clearance", "filter_mesh", "filter_surface", "filter_component"), &OutfitFitSolver::run, DEFVAL(String()), DEFVAL(-1), DEFVAL(-1));
}

Dictionary OutfitFitSolver::run(const Dictionary &p_context, double p_clearance, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	const Dictionary mesh_states = p_context["mesh_states"];
	Dictionary auto_offsets = p_context["auto_offsets"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double normal_sign = p_context["body_normal_sign"];
	const double search_radius = p_context["search_radius"];
	const double maximum_offset = p_context["maximum_offset"];
	const Callable rebuild = p_context["rebuild_geometry"];
	const Callable project = p_context["closest_body_projection"];
	const Dictionary minimum_clearance = p_context.get("minimum_clearance_vertices", Dictionary());
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	const Dictionary authored = OutfitFitLayers::compute_authored_order(mesh_states, body_triangles, body_grid, cell_size, normal_sign, search_radius);
	Dictionary layer_context;
	layer_context["body_triangles"] = body_triangles;
	layer_context["body_grid"] = body_grid;
	layer_context["body_cell_size"] = cell_size;
	layer_context["body_normal_sign"] = normal_sign;
	layer_context["search_radius"] = search_radius;
	layer_context["body_clearance"] = p_clearance;
	layer_context["layer_clearance"] = LAYER_CLEARANCE;
	layer_context["layer_step"] = CLOTH_LAYER_STEP;
	layer_context["maximum_offset"] = maximum_offset;
	rebuild.call();
	int64_t adjusted = 0;
	int64_t skipped = 0;
	// Solve every garment vertex, including the cloth between visible controls.
	for (int iteration = 0; iteration < AUTO_FIT_PASSES; iteration++) {
		int64_t corrected = 0;
		const Array keys = mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			const String mesh_key = keys[k];
			if (filtering && mesh_key != p_filter_mesh) {
				continue;
			}
			const Dictionary state = mesh_states[keys[k]];
			MeshInstance3D *mesh = mesh_of(state["node"]);
			const Array surfaces = state["surfaces"];
			Array mesh_offsets = auto_offsets[mesh_key];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				const Dictionary surface = surfaces[s];
				if (!(bool)surface["is_clothing"]) {
					continue;
				}
				const Dictionary allowed = OutfitFitComponents::vertex_set(surface, filtering ? p_filter_component : -1);
				const PackedVector3Array vertices = surface["vertices"];
				const Array arrays = surface["arrays"];
				const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
				const PackedStringArray regions = OutfitFitGeometry::vertex_regions(mesh, arrays);
				const bool smooth = OutfitFitGeometry::is_leg_surface(regions);
				const Dictionary intersections = OutfitFitGeometry::find_intersections(world, arrays[Mesh::ARRAY_INDEX], body_triangles, body_grid, cell_size, normal_sign);
				const Dictionary clipping = intersections["cloth_vertices"];
				PackedVector3Array offsets = mesh_offsets[s];
				PackedVector3Array corrections;
				corrections.resize(vertices.size());
				corrections.fill(Vector3());
				Vector3 *correction = corrections.ptrw();
				const Dictionary mesh_sets = minimum_clearance.get(mesh_key, Dictionary());
				const Dictionary surface_vertices = mesh_sets.get(s, Dictionary());
				for (int64_t v = 0; v < vertices.size(); v++) {
					if (!allowed.is_empty() && !allowed.has(v)) {
						continue;
					}
					const Vector3 current = world[v];
					Dictionary projection = project.call(current, regions[v]);
					if (projection.is_empty()) {
						if (iteration == 0) {
							skipped++;
						}
						continue;
					}
					Vector3 normal = projection["normal"];
					double distance = (current - (Vector3)projection["position"]).dot(normal);
					const bool intersects = clipping.has(v);
					const bool enforce = surface_vertices.has(v);
					double error = contact_error(distance, p_clearance, intersects, enforce);
					if (error <= 0.0) {
						continue;
					}
					if (smooth) {
						projection = OutfitFitGeometry::outer_body_projection(current, body_triangles, body_grid, cell_size, search_radius, normal_sign, regions[v]);
						normal = projection["normal"];
						distance = (current - (Vector3)projection["position"]).dot(normal);
						error = contact_error(distance, p_clearance, intersects, enforce);
						if (error <= 0.0) {
							continue;
						}
					}
					const Vector3 moved = current + normal * (real_t)error;
					const Vector3 local = mesh->to_local(moved) - mesh->to_local(current);
					correction[v] = smooth ? local.limit_length((real_t)AUTO_MAX_STEP) : local;
					corrected++;
					if (iteration == 0) {
						adjusted++;
					}
				}
				if (smooth) {
					corrections = OutfitFitGeometry::smooth_offsets(vertices, arrays[Mesh::ARRAY_INDEX], corrections, AUTO_SMOOTH_PASSES, AUTO_SMOOTH_BLEND);
					if (!allowed.is_empty()) {
						Vector3 *write = corrections.ptrw();
						for (int64_t v = 0; v < corrections.size(); v++) {
							if (!allowed.has(v)) {
								write[v] = Vector3();
							}
						}
					}
				}
				Vector3 *out = offsets.ptrw();
				for (int64_t v = 0; v < offsets.size(); v++) {
					out[v] = (out[v] + corrections[v]).limit_length((real_t)maximum_offset);
				}
				mesh_offsets[s] = offsets;
			}
			auto_offsets[mesh_key] = mesh_offsets;
		}
		OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
		if (corrected == 0) {
			break;
		}
		rebuild.call();
	}
	const int64_t remaining = resolve_body_intersections(p_context, p_clearance, p_filter_mesh, p_filter_surface, p_filter_component);
	// garment layers, inner to outer
	int64_t layer_pushes = 0;
	int64_t remaining_layers = 0;
	const int64_t layer_levels = authored.get("levels", 0);
	for (int pass = 0; pass < CLOTH_LAYER_MAX_PASSES; pass++) {
		int64_t pass_pushes = 0;
		for (int64_t level = 2; level <= layer_levels; level++) {
			const int64_t pushed = OutfitFitLayers::resolve_pass(mesh_states, auto_offsets, authored, layer_context, p_filter_mesh, p_filter_surface, p_filter_component, level);
			pass_pushes += pushed;
			if (pushed > 0) {
				OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
				rebuild.call();
			}
		}
		remaining_layers = pass_pushes;
		if (pass_pushes == 0) {
			break;
		}
		layer_pushes += pass_pushes;
	}
	const String scope = p_filter_component >= 0 ? String(" on selected component") : (filtering ? String(" on selected surface") : String());
	String status = String("Contact-fit ") + String::num_int64(adjusted) + String(" cloth vertices") + scope + String(" at ") + String::num_int64(std::llround(p_clearance * 10000.0) / 10) + String(".") + String::num_int64(std::llround(p_clearance * 10000.0) % 10) + String(" mm");
	if (skipped > 0) {
		status += String(" (") + String::num_int64(skipped) + String(" skipped)");
	}
	if (remaining > 0) {
		status += String(" (") + String::num_int64(remaining) + String(" intersection vertices remain)");
	}
	if (layer_pushes > 0) {
		status += String(" (") + String::num_int64(layer_pushes) + String(" layer pushes") + String(remaining_layers > 0 ? ", limit reached" : "") + String(")");
	}
	if (layer_levels > 0) {
		status += String(" (") + String::num_int64(((Array)authored.get("pairs", Array())).size()) + String(" local layer relations across ") + String::num_int64(layer_levels) + String(" levels)");
	}
	status += String("; inspect, then save or reset");
	Dictionary result;
	result["adjusted"] = adjusted;
	result["status"] = status;
	return result;
}

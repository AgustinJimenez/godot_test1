#include "outfit_fit_math_native.h"

#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_set>
#include <vector>

using namespace godot;

namespace {

const double BOUNDARY_POSITION_EPSILON = 0.0001;

typedef std::array<int64_t, 3> Key3;

Key3 position_key(const Vector3 &p_position) {
	return { (int64_t)std::llround((double)p_position.x / BOUNDARY_POSITION_EPSILON), (int64_t)std::llround((double)p_position.y / BOUNDARY_POSITION_EPSILON),
		(int64_t)std::llround((double)p_position.z / BOUNDARY_POSITION_EPSILON) };
}

String bone_region(const String &p_bone_name) {
	const String name = p_bone_name.to_lower();
	const bool left = name.ends_with("_l") || name.ends_with(".l");
	const bool right = name.ends_with("_r") || name.ends_with(".r");
	for (const char *token : { "thigh", "calf", "foot", "ball", "toe" }) {
		if (name.contains(token)) {
			if (left) {
				return "left_leg";
			}
			if (right) {
				return "right_leg";
			}
		}
	}
	for (const char *token : { "upperarm", "lowerarm", "hand" }) {
		if (name.contains(token)) {
			if (left) {
				return "left_arm";
			}
			if (right) {
				return "right_arm";
			}
		}
	}
	return name.is_empty() ? String() : String("torso");
}

bool region_matches(const String &p_required, const String &p_candidate) {
	return p_required.is_empty() || p_candidate.is_empty() || p_candidate == "mixed" || p_required == p_candidate;
}

// The vertices of the open rims of a surface (edges used by one triangle only, by welded position).
std::unordered_set<int64_t> boundary_vertices(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices) {
	typedef std::pair<Key3, Key3> Edge;
	std::map<Edge, int> counts;
	std::map<Edge, std::vector<int64_t>> members;
	const Vector3 *vertices = p_vertices.ptr();
	const int32_t *indices = p_indices.ptr();
	for (int64_t start = 0; start + 2 < p_indices.size(); start += 3) {
		for (int corner = 0; corner < 3; corner++) {
			const int64_t first = indices[start + corner];
			const int64_t second = indices[start + (corner + 1) % 3];
			const Key3 a = position_key(vertices[first]);
			const Key3 b = position_key(vertices[second]);
			if (a == b) {
				continue;
			}
			const Edge edge = a < b ? Edge(a, b) : Edge(b, a);
			counts[edge]++;
			members[edge].push_back(first);
			members[edge].push_back(second);
		}
	}
	std::unordered_set<int64_t> result;
	for (const auto &entry : counts) {
		if (entry.second == 1) {
			for (const int64_t vertex : members[entry.first]) {
				result.insert(vertex);
			}
		}
	}
	return result;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitGeometry

void OutfitFitGeometry::_bind_methods() {
	const StringName cls = "OutfitFitGeometry";
	ClassDB::bind_static_method(cls, D_METHOD("solid_colors", "count", "color"), &OutfitFitGeometry::solid_colors);
	ClassDB::bind_static_method(cls, D_METHOD("vertex_regions", "mesh_instance", "arrays"), &OutfitFitGeometry::vertex_regions);
	ClassDB::bind_static_method(cls, D_METHOD("triangle_region", "regions", "indices"), &OutfitFitGeometry::triangle_region);
	ClassDB::bind_static_method(cls, D_METHOD("is_leg_surface", "regions"), &OutfitFitGeometry::is_leg_surface);
	ClassDB::bind_static_method(cls, D_METHOD("clipping_error", "signed_distance", "clearance", "intersects", "minimum_push"), &OutfitFitGeometry::clipping_error);
	ClassDB::bind_static_method(cls, D_METHOD("closest_body_projection", "point", "body_triangles", "body_grid", "cell_size", "search_radius", "body_normal_sign", "required_region"), &OutfitFitGeometry::closest_body_projection, DEFVAL(String()));
	ClassDB::bind_static_method(cls, D_METHOD("outer_body_projection", "point", "body_triangles", "body_grid", "cell_size", "search_radius", "body_normal_sign", "required_region"), &OutfitFitGeometry::outer_body_projection, DEFVAL(String()));
	ClassDB::bind_static_method(cls, D_METHOD("smooth_offsets", "vertices", "indices", "offsets", "iterations", "blend"), &OutfitFitGeometry::smooth_offsets);
	ClassDB::bind_static_method(cls, D_METHOD("closest_point_on_triangle", "point", "a", "b", "c"), &OutfitFitGeometry::closest_point_on_triangle);
	ClassDB::bind_static_method(cls, D_METHOD("triangles_intersect", "a", "b", "c", "d", "e", "f"), &OutfitFitGeometry::triangles_intersect);
	ClassDB::bind_static_method(cls, D_METHOD("find_intersections", "world_vertices", "indices", "body_triangles", "body_grid", "cell_size", "body_normal_sign"), &OutfitFitGeometry::find_intersections);
	ClassDB::bind_static_method(cls, D_METHOD("grid_cell", "point", "size"), &OutfitFitGeometry::grid_cell);
	ClassDB::bind_static_method(cls, D_METHOD("skin_vertices_world", "mesh_instance", "arrays"), &OutfitFitGeometry::skin_vertices_world);
}

PackedColorArray OutfitFitGeometry::solid_colors(int64_t p_count, const Color &p_color) {
	PackedColorArray colors;
	colors.resize(p_count);
	colors.fill(p_color);
	return colors;
}

PackedStringArray OutfitFitGeometry::vertex_regions(MeshInstance3D *p_mesh, const Array &p_arrays) {
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array bones = p_arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = p_arrays[Mesh::ARRAY_WEIGHTS];
	PackedStringArray result;
	result.resize(vertices.size());
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_mesh->get_node_or_null(p_mesh->get_skeleton_path()));
	const Ref<Skin> skin = p_mesh->get_skin();
	if (skeleton == nullptr || skin.is_null() || bones.size() == 0 || weights.size() == 0 || vertices.size() == 0) {
		return result;
	}
	const int64_t influences = bones.size() / vertices.size();
	const int32_t *bone = bones.ptr();
	const float *weight = weights.ptr();
	for (int64_t vertex = 0; vertex < vertices.size(); vertex++) {
		double best_weight = -1.0;
		int64_t best_bind = -1;
		for (int64_t influence = 0; influence < influences; influence++) {
			const int64_t at = vertex * influences + influence;
			if (weight[at] > best_weight) {
				best_weight = weight[at];
				best_bind = bone[at];
			}
		}
		if (best_bind < 0 || best_bind >= skin->get_bind_count()) {
			continue;
		}
		const int bone_index = skin->get_bind_bone((int)best_bind);
		String bone_name = skin->get_bind_name((int)best_bind);
		if (bone_index >= 0) {
			bone_name = skeleton->get_bone_name(bone_index);
		}
		result.set(vertex, bone_region(bone_name));
	}
	return result;
}

String OutfitFitGeometry::triangle_region(const PackedStringArray &p_regions, const PackedInt32Array &p_indices) {
	Dictionary counts;
	for (int64_t i = 0; i < p_indices.size(); i++) {
		const int64_t vertex = p_indices[i];
		const String region = vertex < p_regions.size() ? String(p_regions[vertex]) : String();
		if (!region.is_empty()) {
			counts[region] = (int64_t)counts.get(region, 0) + 1;
		}
	}
	String best_region;
	int64_t best_count = 0;
	const Array regions = counts.keys();
	for (int64_t i = 0; i < regions.size(); i++) {
		const int64_t count = counts[regions[i]];
		if (count > best_count) {
			best_region = regions[i];
			best_count = count;
		}
	}
	return best_count >= 2 || counts.size() == 1 ? best_region : String("mixed");
}

bool OutfitFitGeometry::is_leg_surface(const PackedStringArray &p_regions) {
	if (p_regions.size() == 0) {
		return false;
	}
	int64_t legs = 0;
	for (int64_t i = 0; i < p_regions.size(); i++) {
		const String region = p_regions[i];
		if (region == "left_leg" || region == "right_leg") {
			legs++;
		}
	}
	return legs > p_regions.size() / 2;
}

double OutfitFitGeometry::clipping_error(double p_signed_distance, double p_clearance, bool p_intersects, double p_minimum_push) {
	if (p_intersects) {
		return std::max(p_clearance - p_signed_distance, p_minimum_push);
	}
	return p_signed_distance < 0.0 ? p_clearance - p_signed_distance : 0.0;
}

Dictionary OutfitFitGeometry::closest_body_projection(const Vector3 &p_point, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_search_radius, double p_body_normal_sign, const String &p_required_region) {
	const Vector3i center = grid_cell(p_point, p_cell_size);
	const int maximum_ring = (int)std::ceil(p_search_radius / p_cell_size);
	std::unordered_set<int64_t> tested;
	double best = INFINITY;
	Dictionary result;
	int first_occupied_ring = -1;
	for (int ring = 0; ring <= maximum_ring; ring++) {
		for (int x = -ring; x <= ring; x++) {
			for (int y = -ring; y <= ring; y++) {
				for (int z = -ring; z <= ring; z++) {
					if (std::max(std::abs(x), std::max(std::abs(y), std::abs(z))) != ring) {
						continue;
					}
					const PackedInt32Array candidates = p_body_grid.get(center + Vector3i(x, y, z), PackedInt32Array());
					for (int64_t i = 0; i < candidates.size(); i++) {
						const int64_t index = candidates[i];
						if (!tested.insert(index).second) {
							continue;
						}
						const Dictionary triangle = p_body_triangles[index];
						if (!region_matches(p_required_region, triangle.get("region", ""))) {
							continue;
						}
						const Vector3 closest = closest_point_on_triangle(p_point, triangle["a"], triangle["b"], triangle["c"]);
						const double distance = p_point.distance_squared_to(closest);
						const Vector3 normal = triangle["normal"];
						if (distance >= best || normal.is_zero_approx()) {
							continue;
						}
						best = distance;
						result = Dictionary();
						result["position"] = closest;
						result["normal"] = normal * (real_t)p_body_normal_sign;
						result["triangle"] = index;
					}
				}
			}
		}
		if (!result.is_empty() && first_occupied_ring < 0) {
			first_occupied_ring = ring;
		}
		if (first_occupied_ring >= 0 && ring >= first_occupied_ring + 1) {
			break;
		}
	}
	return result;
}

Dictionary OutfitFitGeometry::outer_body_projection(const Vector3 &p_point, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_search_radius, double p_body_normal_sign, const String &p_required_region) {
	const Dictionary nearest = closest_body_projection(p_point, p_body_triangles, p_body_grid, p_cell_size, p_search_radius, p_body_normal_sign, p_required_region);
	if (nearest.is_empty()) {
		return nearest;
	}
	const Vector3 normal = nearest["normal"];
	const Vector3 position = nearest["position"];
	const Vector3 start = position + normal * (real_t)p_search_radius;
	const Vector3 finish = position - normal * (real_t)p_search_radius;
	std::vector<int64_t> order;
	std::unordered_set<int64_t> seen;
	const int steps = std::max(1, (int)std::ceil((double)start.distance_to(finish) / (p_cell_size * 0.5)));
	for (int step = 0; step <= steps; step++) {
		const Vector3i cell = grid_cell(start.lerp(finish, (real_t)((double)step / steps)), p_cell_size);
		const PackedInt32Array candidates = p_body_grid.get(cell, PackedInt32Array());
		for (int64_t i = 0; i < candidates.size(); i++) {
			if (seen.insert(candidates[i]).second) {
				order.push_back(candidates[i]);
			}
		}
	}
	double best = INFINITY;
	Dictionary result;
	for (const int64_t index : order) {
		const Dictionary triangle = p_body_triangles[index];
		if (!region_matches(p_required_region, triangle.get("region", ""))) {
			continue;
		}
		const Variant hit = Geometry3D::get_singleton()->segment_intersects_triangle(start, finish, triangle["a"], triangle["b"], triangle["c"]);
		if (hit.get_type() == Variant::NIL) {
			continue;
		}
		const Vector3 at = hit;
		const double distance = start.distance_squared_to(at);
		if (distance >= best) {
			continue;
		}
		best = distance;
		result = Dictionary();
		result["position"] = at;
		result["normal"] = (Vector3)triangle["normal"] * (real_t)p_body_normal_sign;
		result["triangle"] = index;
	}
	return result.is_empty() ? nearest : result;
}

PackedVector3Array OutfitFitGeometry::smooth_offsets(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, const PackedVector3Array &p_offsets, int64_t p_iterations, double p_blend) {
	const int64_t count = p_vertices.size();
	// neighbours in the order they were first met (the order of the sum matters in float32)
	std::vector<std::vector<int64_t>> neighbors(count);
	std::vector<std::unordered_set<int64_t>> has(count);
	auto link = [&](int64_t a, int64_t b) {
		if (has[a].insert(b).second) {
			neighbors[a].push_back(b);
		}
	};
	const bool indexed = p_indices.size() > 0;
	const int64_t triangles = indexed ? p_indices.size() / 3 : count / 3;
	for (int64_t t = 0; t < triangles; t++) {
		int64_t corner[3];
		for (int c = 0; c < 3; c++) {
			corner[c] = indexed ? (int64_t)p_indices[t * 3 + c] : t * 3 + c;
		}
		for (int c = 0; c < 3; c++) {
			link(corner[c], corner[(c + 1) % 3]);
			link(corner[(c + 1) % 3], corner[c]);
		}
	}
	std::map<Key3, std::vector<int64_t>> welded;
	const Vector3 *vertices = p_vertices.ptr();
	for (int64_t vertex = 0; vertex < count; vertex++) {
		std::vector<int64_t> &members = welded[position_key(vertices[vertex])];
		for (const int64_t member : members) {
			link(vertex, member);
			link(member, vertex);
		}
		members.push_back(vertex);
	}
	std::vector<Vector3> current(p_offsets.ptr(), p_offsets.ptr() + p_offsets.size());
	for (int64_t iteration = 0; iteration < p_iterations; iteration++) {
		std::vector<Vector3> next = current;
		for (size_t vertex = 0; vertex < current.size(); vertex++) {
			if (neighbors[vertex].empty()) {
				continue;
			}
			Vector3 average;
			for (const int64_t neighbor : neighbors[vertex]) {
				average += current[neighbor];
			}
			average /= (real_t)neighbors[vertex].size();
			next[vertex] = current[vertex].lerp(average, (real_t)p_blend);
		}
		current.swap(next);
	}
	PackedVector3Array out;
	out.resize((int64_t)current.size());
	Vector3 *write = out.ptrw();
	for (size_t i = 0; i < current.size(); i++) {
		write[i] = current[i];
	}
	return out;
}

Vector3 OutfitFitGeometry::closest_point_on_triangle(const Vector3 &p_point, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	const Vector3 ab = p_b - p_a;
	const Vector3 ac = p_c - p_a;
	const Vector3 ap = p_point - p_a;
	const double d1 = ab.dot(ap);
	const double d2 = ac.dot(ap);
	const Vector3 bp = p_point - p_b;
	const double d3 = ab.dot(bp);
	const double d4 = ac.dot(bp);
	const double vc = d1 * d4 - d3 * d2;
	const Vector3 cp = p_point - p_c;
	const double d5 = ab.dot(cp);
	const double d6 = ac.dot(cp);
	const double vb = d5 * d2 - d1 * d6;
	const double va = d3 * d6 - d5 * d4;
	if (d1 <= 0.0 && d2 <= 0.0) {
		return p_a;
	}
	if (d3 >= 0.0 && d4 <= d3) {
		return p_b;
	}
	if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
		return p_a + ab * (real_t)(d1 / (d1 - d3));
	}
	if (d6 >= 0.0 && d5 <= d6) {
		return p_c;
	}
	if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
		return p_a + ac * (real_t)(d2 / (d2 - d6));
	}
	if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
		return p_b + (p_c - p_b) * (real_t)((d4 - d3) / ((d4 - d3) + (d5 - d6)));
	}
	const double denominator = 1.0 / (va + vb + vc);
	return p_a + ab * (real_t)(vb * denominator) + ac * (real_t)(vc * denominator);
}

bool OutfitFitGeometry::triangles_intersect(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Vector3 &p_d, const Vector3 &p_e, const Vector3 &p_f) {
	Geometry3D *geometry = Geometry3D::get_singleton();
	auto hits = [geometry](const Vector3 &from, const Vector3 &to, const Vector3 &a, const Vector3 &b, const Vector3 &c) {
		return geometry->segment_intersects_triangle(from, to, a, b, c).get_type() != Variant::NIL;
	};
	return hits(p_a, p_b, p_d, p_e, p_f) || hits(p_b, p_c, p_d, p_e, p_f) || hits(p_c, p_a, p_d, p_e, p_f) || hits(p_d, p_e, p_a, p_b, p_c) || hits(p_e, p_f, p_a, p_b, p_c) || hits(p_f, p_d, p_a, p_b, p_c);
}

Dictionary OutfitFitGeometry::find_intersections(const PackedVector3Array &p_world_vertices, const PackedInt32Array &p_indices, const Array &p_body_triangles, const Dictionary &p_body_grid, double p_cell_size, double p_body_normal_sign) {
	Dictionary cloth_vertices;
	Dictionary cloth_normals;
	Dictionary body_indices;
	const std::unordered_set<int64_t> rim = boundary_vertices(p_world_vertices, p_indices);
	const bool indexed = p_indices.size() > 0;
	const int64_t triangles = indexed ? p_indices.size() / 3 : p_world_vertices.size() / 3;
	const Vector3 *vertices = p_world_vertices.ptr();
	for (int64_t t = 0; t < triangles; t++) {
		int64_t corner[3];
		for (int c = 0; c < 3; c++) {
			corner[c] = indexed ? (int64_t)p_indices[t * 3 + c] : t * 3 + c;
		}
		// A triangle made entirely from a real open rim belongs to an intentional collar / cuff / tear opening. Triangles merely touching that rim still need the check.
		if (rim.count(corner[0]) && rim.count(corner[1]) && rim.count(corner[2])) {
			continue;
		}
		const Vector3 a = vertices[corner[0]];
		const Vector3 b = vertices[corner[1]];
		const Vector3 c = vertices[corner[2]];
		AABB bounds(a, Vector3());
		bounds.expand_to(b);
		bounds.expand_to(c);
		const Vector3i low = grid_cell(bounds.position, p_cell_size);
		const Vector3i high = grid_cell(bounds.position + bounds.size, p_cell_size);
		std::unordered_set<int64_t> tested;
		for (int x = low.x; x <= high.x; x++) {
			for (int y = low.y; y <= high.y; y++) {
				for (int z = low.z; z <= high.z; z++) {
					const PackedInt32Array candidates = p_body_grid.get(Vector3i(x, y, z), PackedInt32Array());
					for (int64_t i = 0; i < candidates.size(); i++) {
						const int64_t index = candidates[i];
						if (!tested.insert(index).second) {
							continue;
						}
						const Dictionary body = p_body_triangles[index];
						if (!triangles_intersect(a, b, c, body["a"], body["b"], body["c"])) {
							continue;
						}
						body_indices[index] = true;
						const Vector3 normal = (Vector3)body["normal"] * (real_t)p_body_normal_sign;
						for (const int64_t vertex : corner) {
							cloth_vertices[vertex] = true;
							cloth_normals[vertex] = (Vector3)cloth_normals.get(vertex, Vector3()) + normal;
						}
					}
				}
			}
		}
	}
	Dictionary out;
	out["cloth_vertices"] = cloth_vertices;
	out["cloth_normals"] = cloth_normals;
	out["body_triangles"] = body_indices;
	return out;
}

Vector3i OutfitFitGeometry::grid_cell(const Vector3 &p_point, double p_size) {
	return Vector3i((int32_t)std::floor((double)p_point.x / p_size), (int32_t)std::floor((double)p_point.y / p_size), (int32_t)std::floor((double)p_point.z / p_size));
}

PackedVector3Array OutfitFitGeometry::skin_vertices_world(MeshInstance3D *p_mesh, const Array &p_arrays) {
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array bones = p_arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = p_arrays[Mesh::ARRAY_WEIGHTS];
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_mesh->get_node_or_null(p_mesh->get_skeleton_path()));
	const Ref<Skin> skin = p_mesh->get_skin();
	PackedVector3Array result;
	result.resize(vertices.size());
	Vector3 *out = result.ptrw();
	const Vector3 *source = vertices.ptr();
	if (skeleton == nullptr || skin.is_null() || bones.size() == 0 || weights.size() == 0 || vertices.size() == 0) {
		for (int64_t i = 0; i < vertices.size(); i++) {
			out[i] = p_mesh->to_global(source[i]);
		}
		return result;
	}
	const int64_t influences = bones.size() / vertices.size();
	std::vector<Transform3D> binds(skin->get_bind_count());
	std::vector<bool> valid(skin->get_bind_count(), false);
	for (int bind = 0; bind < skin->get_bind_count(); bind++) {
		int bone = skin->get_bind_bone(bind);
		if (bone < 0) {
			bone = skeleton->find_bone(skin->get_bind_name(bind));
		}
		if (bone < 0) {
			continue;
		}
		binds[bind] = skeleton->get_global_transform() * skeleton->get_bone_global_pose(bone) * skin->get_bind_pose(bind);
		valid[bind] = true;
	}
	const int32_t *bone = bones.ptr();
	const float *weight = weights.ptr();
	for (int64_t vertex = 0; vertex < vertices.size(); vertex++) {
		Vector3 position;
		double total = 0.0;
		for (int64_t influence = 0; influence < influences; influence++) {
			const int64_t at = vertex * influences + influence;
			const double w = weight[at];
			if (w <= 0.0) {
				continue;
			}
			const int64_t bind = bone[at];
			if (bind < 0 || bind >= (int64_t)binds.size() || !valid[bind]) {
				continue;
			}
			position += binds[bind].xform(source[vertex]) * (real_t)w;
			total += w;
		}
		out[vertex] = total > 0.0 ? position / (real_t)total : p_mesh->to_global(source[vertex]);
	}
	return result;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitGridSampler

void OutfitFitGridSampler::_bind_methods() {
	ClassDB::bind_static_method("OutfitFitGridSampler", D_METHOD("sample", "mesh_states", "spacing"), &OutfitFitGridSampler::sample);
}

TypedArray<Dictionary> OutfitFitGridSampler::sample(const Dictionary &p_mesh_states, double p_spacing) {
	Dictionary grid;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
		const Array surfaces = state["surfaces"];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			const PackedVector3Array vertices = surface["base_vertices"];
			const Array arrays = surface["arrays"];
			const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
			for (int64_t v = 0; v < vertices.size(); v++) {
				const Vector3 world = mesh->to_global(vertices[v]);
				const Vector3i cell = OutfitFitGeometry::grid_cell(world, p_spacing);
				const Vector3 center = (Vector3(cell) + Vector3(0.5f, 0.5f, 0.5f)) * (real_t)p_spacing;
				Vector3 normal;
				if (v < normals.size()) {
					normal = mesh->get_global_basis().xform(normals[v]).normalized();
				}
				Array candidates = grid.get(cell, Array());
				int64_t group = -1;
				for (int64_t c = 0; c < candidates.size(); c++) {
					const Vector3 other = ((Dictionary)candidates[c])["normal"];
					if (normal.is_zero_approx() || other.is_zero_approx() || normal.dot(other) > 0.5) {
						group = c;
						break;
					}
				}
				Dictionary record;
				record["mesh"] = mesh_key;
				record["surface"] = s;
				record["vertex"] = v;
				record["vertex_count"] = vertices.size();
				record["normal"] = normal;
				record["distance_squared"] = (double)world.distance_squared_to(center);
				if (group < 0) {
					candidates.append(record);
				} else if ((double)record["distance_squared"] < (double)((Dictionary)candidates[group])["distance_squared"]) {
					candidates[group] = record;
				}
				grid[cell] = candidates;
			}
		}
	}
	TypedArray<Dictionary> result;
	const Array groups = grid.values();
	for (int64_t g = 0; g < groups.size(); g++) {
		const Array candidates = groups[g];
		for (int64_t c = 0; c < candidates.size(); c++) {
			result.append(candidates[c]);
		}
	}
	return result;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitProfileCodec

void OutfitFitProfileCodec::_bind_methods() {
	const StringName cls = "OutfitFitProfileCodec";
	ClassDB::bind_static_method(cls, D_METHOD("safe_id", "value"), &OutfitFitProfileCodec::safe_id);
	ClassDB::bind_static_method(cls, D_METHOD("encode_auto_offsets", "auto_surface_offsets", "mesh_states"), &OutfitFitProfileCodec::encode_auto_offsets);
	ClassDB::bind_static_method(cls, D_METHOD("decode_auto_offsets", "records", "mesh_states", "auto_surface_offsets"), &OutfitFitProfileCodec::decode_auto_offsets);
}

String OutfitFitProfileCodec::safe_id(const String &p_value) {
	String result;
	for (int64_t i = 0; i < p_value.length(); i++) {
		const String character = p_value.substr(i, 1);
		result += character.is_valid_identifier() || character == "-" ? character : String("_");
	}
	return result;
}

TypedArray<Dictionary> OutfitFitProfileCodec::encode_auto_offsets(const Dictionary &p_auto_surface_offsets, const Dictionary &p_mesh_states) {
	TypedArray<Dictionary> records;
	const Array keys = p_auto_surface_offsets.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Array mesh_offsets = p_auto_surface_offsets[keys[k]];
		const Array surfaces = ((Dictionary)p_mesh_states[mesh_key])["surfaces"];
		for (int64_t s = 0; s < mesh_offsets.size(); s++) {
			const PackedVector3Array offsets = mesh_offsets[s];
			PackedFloat32Array values;
			values.resize(offsets.size() * 3);
			float *out = values.ptrw();
			bool has_offset = false;
			for (int64_t v = 0; v < offsets.size(); v++) {
				const Vector3 offset = offsets[v];
				out[v * 3] = offset.x;
				out[v * 3 + 1] = offset.y;
				out[v * 3 + 2] = offset.z;
				has_offset = has_offset || !offset.is_zero_approx();
			}
			if (has_offset) {
				Dictionary record;
				record["mesh"] = mesh_key;
				record["surface"] = s;
				record["vertex_count"] = ((PackedVector3Array)((Dictionary)surfaces[s])["base_vertices"]).size();
				record["xyz"] = values;
				records.append(record);
			}
		}
	}
	return records;
}

int64_t OutfitFitProfileCodec::decode_auto_offsets(const Array &p_records, const Dictionary &p_mesh_states, Dictionary p_auto_surface_offsets) {
	int64_t loaded = 0;
	for (int64_t r = 0; r < p_records.size(); r++) {
		const Dictionary record = p_records[r];
		const String mesh_key = record.get("mesh", "");
		const int64_t surface = record.get("surface", -1);
		if (!p_mesh_states.has(mesh_key) || !p_auto_surface_offsets.has(mesh_key)) {
			continue;
		}
		Array mesh_offsets = p_auto_surface_offsets[mesh_key];
		if (surface < 0 || surface >= mesh_offsets.size()) {
			continue;
		}
		PackedVector3Array offsets = mesh_offsets[surface];
		const Array values = record.get("xyz", Array());
		if ((int64_t)record.get("vertex_count", -1) != offsets.size() || values.size() != offsets.size() * 3) {
			continue;
		}
		Vector3 *out = offsets.ptrw();
		for (int64_t v = 0; v < offsets.size(); v++) {
			out[v] = Vector3((real_t)(double)values[v * 3], (real_t)(double)values[v * 3 + 1], (real_t)(double)values[v * 3 + 2]);
		}
		mesh_offsets[surface] = offsets;
		p_auto_surface_offsets[mesh_key] = mesh_offsets;
		loaded += offsets.size();
	}
	return loaded;
}

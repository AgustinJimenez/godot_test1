#include "outfit_fit_view_native.h"

#include "outfit_fit_math_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_set>
#include <vector>

using namespace godot;

namespace {

const Color BODY_DEBUG_COLOR(0.9f, 0.04f, 0.04f);
const Color CLOTH_DEBUG_COLOR(0.03f, 0.18f, 0.95f);
const Color CLIP_DEBUG_COLOR(0.05f, 0.95f, 0.15f);
const double CLIP_SEARCH_RADIUS = 0.08;
const int OCCLUSION_GUARD_BAND_PASSES = 1;

// dictionary[key], made an empty dictionary first when it is not there (dictionaries are shared by reference)
Dictionary sub(Dictionary &p_owner, const Variant &p_key) {
	if (!p_owner.has(p_key)) {
		p_owner[p_key] = Dictionary();
	}
	return p_owner[p_key];
}

void mark_debug(int64_t p_triangle, const Array &p_triangles, Dictionary &p_debug) {
	const Dictionary triangle = p_triangles[p_triangle];
	Dictionary marked = sub(p_debug, (int64_t)triangle["surface"]);
	const PackedInt32Array vertices = triangle["vertices"];
	for (int64_t i = 0; i < vertices.size(); i++) {
		marked[(int64_t)vertices[i]] = true;
	}
}

void mark_triangle(int64_t p_index, const Array &p_triangles, Dictionary &p_clipped, Dictionary &p_debug, Dictionary &p_clipped_triangles) {
	mark_debug(p_index, p_triangles, p_debug);
	const Dictionary triangle = p_triangles[p_index];
	const int64_t surface = triangle["surface"];
	Dictionary marked_triangles = sub(p_clipped_triangles, surface);
	marked_triangles[(int64_t)triangle["surface_triangle"]] = true;
	Dictionary marked = sub(p_clipped, surface);
	const PackedInt32Array vertices = triangle["vertices"];
	for (int64_t i = 0; i < vertices.size(); i++) {
		marked[(int64_t)vertices[i]] = true;
	}
}

void mark_near_point(const Vector3 &p_point, const Array &p_triangles, const Dictionary &p_grid, double p_cell_size, double p_normal_sign, Dictionary &p_clipped, Dictionary &p_debug, Dictionary &p_clipped_triangles) {
	const AABB bounds = AABB(p_point, Vector3()).grow((real_t)CLIP_SEARCH_RADIUS);
	const Vector3i low = OutfitFitGeometry::grid_cell(bounds.position, p_cell_size);
	const Vector3i high = OutfitFitGeometry::grid_cell(bounds.position + bounds.size, p_cell_size);
	std::unordered_set<int64_t> tested;
	double best = INFINITY;
	int64_t best_triangle = -1;
	Vector3 best_closest;
	for (int x = low.x; x <= high.x; x++) {
		for (int y = low.y; y <= high.y; y++) {
			for (int z = low.z; z <= high.z; z++) {
				const PackedInt32Array indices = p_grid.get(Vector3i(x, y, z), PackedInt32Array());
				for (int64_t i = 0; i < indices.size(); i++) {
					const int64_t index = indices[i];
					if (!tested.insert(index).second) {
						continue;
					}
					const Dictionary body = p_triangles[index];
					const Vector3 closest = OutfitFitGeometry::closest_point_on_triangle(p_point, body["a"], body["b"], body["c"]);
					const double distance = p_point.distance_squared_to(closest);
					if (distance < best) {
						best = distance;
						best_triangle = index;
						best_closest = closest;
					}
				}
			}
		}
	}
	if (best_triangle < 0) {
		return;
	}
	const Dictionary triangle = p_triangles[best_triangle];
	mark_debug(best_triangle, p_triangles, p_debug);
	const Vector3 outward = (Vector3)triangle["normal"] * (real_t)p_normal_sign;
	if ((p_point - best_closest).dot(outward) < 0.0) {
		mark_triangle(best_triangle, p_triangles, p_clipped, p_debug, p_clipped_triangles);
	}
}

Ref<ArrayMesh> empty_copy(const Ref<ArrayMesh> &p_source) {
	Ref<ArrayMesh> rebuilt;
	rebuilt.instantiate();
	for (int i = 0; i < p_source->get_blend_shape_count(); i++) {
		rebuilt->add_blend_shape(p_source->get_blend_shape_name(i));
	}
	rebuilt->set_blend_shape_mode(p_source->get_blend_shape_mode());
	return rebuilt;
}

bool is_opaque(const Variant &p_material) {
	Object *object = p_material.get_type() == Variant::OBJECT ? (Object *)p_material : nullptr;
	const BaseMaterial3D *base = Object::cast_to<BaseMaterial3D>(object);
	if (base != nullptr) {
		return base->get_transparency() == BaseMaterial3D::TRANSPARENCY_DISABLED;
	}
	return object != nullptr;
}

Dictionary add_guard_band(const Dictionary &p_occluded, const Array &p_triangles, int p_passes) {
	Dictionary result = p_occluded.duplicate(true);
	for (int pass = 0; pass < p_passes; pass++) {
		Dictionary hidden_vertices;
		for (int64_t i = 0; i < p_triangles.size(); i++) {
			const Dictionary triangle = p_triangles[i];
			const int64_t surface = triangle["surface"];
			const Dictionary hidden = result.get(surface, Dictionary());
			if (!hidden.has((int64_t)triangle["surface_triangle"])) {
				continue;
			}
			Dictionary surface_vertices = sub(hidden_vertices, surface);
			const PackedInt32Array vertices = triangle["vertices"];
			for (int64_t v = 0; v < vertices.size(); v++) {
				surface_vertices[(int64_t)vertices[v]] = true;
			}
		}
		Dictionary additions;
		for (int64_t i = 0; i < p_triangles.size(); i++) {
			const Dictionary triangle = p_triangles[i];
			const int64_t surface = triangle["surface"];
			const int64_t surface_triangle = triangle["surface_triangle"];
			const Dictionary hidden = result.get(surface, Dictionary());
			if (hidden.has(surface_triangle)) {
				continue;
			}
			const Dictionary surface_vertices = hidden_vertices.get(surface, Dictionary());
			int shared = 0;
			const PackedInt32Array vertices = triangle["vertices"];
			for (int64_t v = 0; v < vertices.size(); v++) {
				if (surface_vertices.has((int64_t)vertices[v])) {
					shared++;
				}
			}
			if (shared < 2) {
				continue;
			}
			sub(additions, surface)[surface_triangle] = true;
		}
		const Array surfaces = additions.keys();
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const int64_t surface = surfaces[s];
			Dictionary hidden = sub(result, surface);
			const Array added = ((Dictionary)additions[surfaces[s]]).keys();
			for (int64_t t = 0; t < added.size(); t++) {
				hidden[(int64_t)added[t]] = true;
			}
		}
	}
	return result;
}

int64_t source_surface_index(const Ref<Mesh> &p_mesh, int64_t p_rendered) {
	const PackedInt32Array rendered = p_mesh->get_meta("source_surface_indices", PackedInt32Array());
	if (p_rendered < 0 || p_rendered >= rendered.size()) {
		return p_rendered;
	}
	return rendered[p_rendered];
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitVisualization

void OutfitFitVisualization::_bind_methods() {
	const StringName cls = "OutfitFitVisualization";
	ClassDB::bind_static_method(cls, D_METHOD("build_body_triangle_grid", "body_mesh", "body_source_mesh", "cell_size"), &OutfitFitVisualization::build_body_triangle_grid);
	ClassDB::bind_static_method(cls, D_METHOD("clipping_colors", "world_vertices", "arrays", "component_indices", "body_triangles", "body_grid", "cell_size", "normal_sign", "clipped_body_vertices", "debug_body_vertices", "clipped_body_triangles"), &OutfitFitVisualization::clipping_colors, DEFVAL(Variant()));
	ClassDB::bind_static_method(cls, D_METHOD("apply_body_clipping_colors", "body_mesh", "body_source_mesh", "clipped_body_vertices", "debug_body_vertices", "filter_to_selection"), &OutfitFitVisualization::apply_body_clipping_colors);
	ClassDB::bind_static_method(cls, D_METHOD("apply_body_occlusion", "body_mesh", "body_source_mesh", "occluded_body_triangles"), &OutfitFitVisualization::apply_body_occlusion);
}

Dictionary OutfitFitVisualization::build_body_triangle_grid(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, double p_cell_size) {
	TypedArray<Dictionary> triangles;
	std::map<std::array<int, 3>, size_t> cell_index;
	std::vector<Vector3i> cells;
	std::vector<PackedInt32Array> buckets;
	double orientation = 0.0;
	for (int surface = 0; surface < p_source->get_surface_count(); surface++) {
		const Array arrays = p_source->surface_get_arrays(surface);
		const PackedVector3Array vertices = OutfitFitGeometry::skin_vertices_world(p_body, arrays);
		const PackedStringArray regions = OutfitFitGeometry::vertex_regions(p_body, arrays);
		const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
		const bool indexed = indices.size() > 0;
		const int64_t count = indexed ? indices.size() / 3 : vertices.size() / 3;
		for (int64_t t = 0; t < count; t++) {
			PackedInt32Array corner;
			corner.resize(3);
			for (int c = 0; c < 3; c++) {
				corner.set(c, indexed ? indices[t * 3 + c] : (int32_t)(t * 3 + c));
			}
			const Vector3 a = vertices[corner[0]];
			const Vector3 b = vertices[corner[1]];
			const Vector3 c = vertices[corner[2]];
			AABB bounds(a, Vector3());
			bounds.expand_to(b);
			bounds.expand_to(c);
			const Vector3 normal = (b - a).cross(c - a).normalized();
			orientation += a.dot(b.cross(c));
			const int64_t stored = triangles.size();
			Dictionary triangle;
			triangle["a"] = a;
			triangle["b"] = b;
			triangle["c"] = c;
			triangle["normal"] = normal;
			triangle["region"] = OutfitFitGeometry::triangle_region(regions, corner);
			triangle["surface"] = surface;
			triangle["surface_triangle"] = t;
			triangle["vertices"] = corner;
			triangles.append(triangle);
			const Vector3i low = OutfitFitGeometry::grid_cell(bounds.position, p_cell_size);
			const Vector3i high = OutfitFitGeometry::grid_cell(bounds.position + bounds.size, p_cell_size);
			for (int x = low.x; x <= high.x; x++) {
				for (int y = low.y; y <= high.y; y++) {
					for (int z = low.z; z <= high.z; z++) {
						const auto found = cell_index.emplace(std::array<int, 3>{ x, y, z }, cells.size());
						if (found.second) {
							cells.push_back(Vector3i(x, y, z));
							buckets.push_back(PackedInt32Array());
						}
						buckets[found.first->second].push_back((int32_t)stored);
					}
				}
			}
		}
	}
	Dictionary grid;
	for (size_t i = 0; i < cells.size(); i++) {
		grid[cells[i]] = buckets[i];
	}
	Dictionary out;
	out["triangles"] = triangles;
	out["grid"] = grid;
	out["normal_sign"] = orientation >= 0.0 ? 1.0 : -1.0;
	return out;
}

PackedColorArray OutfitFitVisualization::clipping_colors(const PackedVector3Array &p_world_vertices, const Array &p_arrays, const PackedInt32Array &p_component_indices, const Array &p_body_triangles,
		const Dictionary &p_body_grid, double p_cell_size, double p_normal_sign, Dictionary p_clipped_vertices, Dictionary p_debug_vertices, const Variant &p_clipped_triangles) {
	Dictionary clipped_triangles = p_clipped_triangles.get_type() == Variant::DICTIONARY ? (Dictionary)p_clipped_triangles : Dictionary();
	const bool whole = p_component_indices.size() == 0;
	PackedColorArray colors;
	colors.resize(p_world_vertices.size());
	colors.fill(whole ? CLOTH_DEBUG_COLOR : Color(1, 1, 1));
	const PackedInt32Array indices = whole ? (PackedInt32Array)p_arrays[Mesh::ARRAY_INDEX] : p_component_indices;
	for (int64_t i = 0; i < p_component_indices.size(); i++) {
		colors.set(p_component_indices[i], CLOTH_DEBUG_COLOR);
	}
	const Dictionary intersections = OutfitFitGeometry::find_intersections(p_world_vertices, indices, p_body_triangles, p_body_grid, p_cell_size, p_normal_sign);
	const Array hit = ((Dictionary)intersections["body_triangles"]).keys();
	for (int64_t i = 0; i < hit.size(); i++) {
		mark_triangle(hit[i], p_body_triangles, p_clipped_vertices, p_debug_vertices, clipped_triangles);
	}
	// Also catch a garment patch wholly embedded without crossing a body triangle.
	if (whole) {
		for (int64_t i = 0; i < p_world_vertices.size(); i++) {
			mark_near_point(p_world_vertices[i], p_body_triangles, p_body_grid, p_cell_size, p_normal_sign, p_clipped_vertices, p_debug_vertices, clipped_triangles);
		}
	} else {
		std::unordered_set<int64_t> visited;
		for (int64_t i = 0; i < p_component_indices.size(); i++) {
			const int64_t vertex = p_component_indices[i];
			if (!visited.insert(vertex).second) {
				continue;
			}
			mark_near_point(p_world_vertices[vertex], p_body_triangles, p_body_grid, p_cell_size, p_normal_sign, p_clipped_vertices, p_debug_vertices, clipped_triangles);
		}
	}
	return colors;
}

void OutfitFitVisualization::apply_body_clipping_colors(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, const Dictionary &p_clipped_vertices, const Dictionary &p_debug_vertices, bool p_filter_to_selection) {
	const Ref<ArrayMesh> rebuilt = empty_copy(p_source);
	for (int surface = 0; surface < p_source->get_surface_count(); surface++) {
		Array arrays = p_source->surface_get_arrays(surface);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		PackedColorArray colors;
		colors.resize(vertices.size());
		const Dictionary clipped = p_clipped_vertices.get(surface, Dictionary());
		const Dictionary affected = p_debug_vertices.get(surface, Dictionary());
		Color *out = colors.ptrw();
		for (int64_t v = 0; v < vertices.size(); v++) {
			if (clipped.has(v)) {
				out[v] = CLIP_DEBUG_COLOR;
			} else if (!p_filter_to_selection || affected.has(v)) {
				out[v] = BODY_DEBUG_COLOR;
			} else {
				out[v] = Color(1, 1, 1);
			}
		}
		arrays[Mesh::ARRAY_COLOR] = colors;
		const uint64_t format = (uint64_t)p_source->surface_get_format(surface) | (uint64_t)Mesh::ARRAY_FORMAT_COLOR;
		rebuilt->add_surface_from_arrays(p_source->surface_get_primitive_type(surface), arrays, p_source->surface_get_blend_shape_arrays(surface), Dictionary(), BitField<Mesh::ArrayFormat>((int64_t)format));
		Ref<Material> material = p_source->surface_get_material(surface);
		if (p_filter_to_selection && Object::cast_to<BaseMaterial3D>(material.ptr()) != nullptr) {
			material = material->duplicate();
			Object::cast_to<BaseMaterial3D>(material.ptr())->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		}
		rebuilt->surface_set_material(surface, material);
		rebuilt->surface_set_name(surface, p_source->surface_get_name(surface));
	}
	p_body->set_mesh(rebuilt);
}

void OutfitFitVisualization::apply_body_occlusion(MeshInstance3D *p_body, const Ref<ArrayMesh> &p_source, const Dictionary &p_occluded) {
	if (p_occluded.is_empty()) {
		p_body->set_mesh(p_source);
		return;
	}
	const Ref<ArrayMesh> rebuilt = empty_copy(p_source);
	for (int surface = 0; surface < p_source->get_surface_count(); surface++) {
		Array arrays = p_source->surface_get_arrays(surface);
		const PackedInt32Array source = arrays[Mesh::ARRAY_INDEX];
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		const bool indexed = source.size() > 0;
		const int64_t count = indexed ? source.size() / 3 : vertices.size() / 3;
		const Dictionary hidden = p_occluded.get(surface, Dictionary());
		PackedInt32Array visible;
		for (int64_t t = 0; t < count; t++) {
			if (hidden.has(t)) {
				continue;
			}
			for (int c = 0; c < 3; c++) {
				visible.push_back(indexed ? source[t * 3 + c] : (int32_t)(t * 3 + c));
			}
		}
		arrays[Mesh::ARRAY_INDEX] = visible;
		const uint64_t format = (uint64_t)p_source->surface_get_format(surface) | (uint64_t)Mesh::ARRAY_FORMAT_INDEX;
		rebuilt->add_surface_from_arrays(p_source->surface_get_primitive_type(surface), arrays, p_source->surface_get_blend_shape_arrays(surface), Dictionary(), BitField<Mesh::ArrayFormat>((int64_t)format));
		rebuilt->surface_set_material(surface, p_source->surface_get_material(surface));
		rebuilt->surface_set_name(surface, p_source->surface_get_name(surface));
	}
	p_body->set_mesh(rebuilt);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitBodyOcclusion

void OutfitFitBodyOcclusion::_bind_methods() {
	const StringName cls = "OutfitFitBodyOcclusion";
	ClassDB::bind_static_method(cls, D_METHOD("compute", "outfit_root", "mesh_states", "body_triangles", "body_triangle_grid", "body_cell_size", "body_normal_sign"), &OutfitFitBodyOcclusion::compute);
	ClassDB::bind_static_method(cls, D_METHOD("refresh", "body_mesh", "body_source_mesh", "outfit_root", "mesh_states", "body_triangles", "body_triangle_grid", "body_cell_size", "body_normal_sign", "visualize_clipping", "force_compute", "rebuild_geometry", "existing_occlusion"), &OutfitFitBodyOcclusion::refresh);
	ClassDB::bind_static_method(cls, D_METHOD("encode", "occluded_triangles"), &OutfitFitBodyOcclusion::encode);
	ClassDB::bind_static_method(cls, D_METHOD("decode", "records", "body_surface_count"), &OutfitFitBodyOcclusion::decode);
}

Dictionary OutfitFitBodyOcclusion::compute(Node3D *p_outfit_root, const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_grid, double p_cell_size, double p_normal_sign) {
	bool found = false;
	Dictionary occluded;
	Dictionary ignored_clipped;
	Dictionary ignored_debug;
	const TypedArray<Node> skeletons = p_outfit_root->find_children("*", "Skeleton3D", true, false);
	for (int64_t i = 0; i < skeletons.size(); i++) {
		Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)skeletons[i]);
		skeleton->advance(0.0);
	}
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
		const Array surfaces = state["surfaces"];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			const Dictionary rigid = surface.get("rigid_fit_components", Dictionary());
			if (rigid.is_empty() || !is_opaque(surface["material"])) {
				continue;
			}
			found = true;
			const Array arrays = surface["arrays"];
			const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
			const Array components = surface["components"];
			const Array indices = rigid.keys();
			for (int64_t i = 0; i < indices.size(); i++) {
				const int64_t index = indices[i];
				if (index < 0 || index >= components.size()) {
					continue;
				}
				const Dictionary component = components[index];
				OutfitFitVisualization::clipping_colors(world, arrays, component["indices"], p_body_triangles, p_grid, p_cell_size, p_normal_sign, ignored_clipped, ignored_debug, occluded);
			}
		}
	}
	Dictionary out;
	out["found"] = found;
	out["triangles"] = add_guard_band(occluded, p_body_triangles, OCCLUSION_GUARD_BAND_PASSES);
	return out;
}

Dictionary OutfitFitBodyOcclusion::refresh(Object *p_body, const Ref<ArrayMesh> &p_source, Node3D *p_outfit_root, const Dictionary &p_mesh_states, const Array &p_body_triangles, const Dictionary &p_grid,
		double p_cell_size, double p_normal_sign, bool p_visualize_clipping, bool p_force_compute, const Callable &p_rebuild_geometry, const Dictionary &p_existing) {
	MeshInstance3D *body = Object::cast_to<MeshInstance3D>(p_body);
	if (body == nullptr || p_source.is_null() || p_body_triangles.is_empty() || (p_visualize_clipping && !p_force_compute)) {
		return p_existing;
	}
	p_rebuild_geometry.call();
	const Dictionary result = compute(p_outfit_root, p_mesh_states, p_body_triangles, p_grid, p_cell_size, p_normal_sign);
	const Dictionary occlusion = (bool)result["found"] ? (Dictionary)result["triangles"] : p_existing;
	if (!p_visualize_clipping) {
		OutfitFitVisualization::apply_body_occlusion(body, p_source, occlusion);
	}
	return occlusion;
}

TypedArray<Dictionary> OutfitFitBodyOcclusion::encode(const Dictionary &p_occluded) {
	TypedArray<Dictionary> result;
	std::vector<std::pair<int64_t, Variant>> surfaces;
	const Array keys = p_occluded.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		surfaces.push_back({ (int64_t)keys[i], p_occluded[keys[i]] });
	}
	std::sort(surfaces.begin(), surfaces.end(), [](const std::pair<int64_t, Variant> &a, const std::pair<int64_t, Variant> &b) { return a.first < b.first; });
	for (const auto &surface : surfaces) {
		std::vector<int64_t> triangles;
		const Array found = ((Dictionary)surface.second).keys();
		for (int64_t i = 0; i < found.size(); i++) {
			triangles.push_back(found[i]);
		}
		std::sort(triangles.begin(), triangles.end());
		TypedArray<int64_t> sorted;
		for (const int64_t triangle : triangles) {
			sorted.push_back(triangle);
		}
		Dictionary record;
		record["surface"] = surface.first;
		record["triangles"] = sorted;
		result.append(record);
	}
	return result;
}

Dictionary OutfitFitBodyOcclusion::decode(const Variant &p_records, int64_t p_body_surface_count) {
	Dictionary result;
	if (p_records.get_type() != Variant::ARRAY) {
		return result;
	}
	const Array records = p_records;
	for (int64_t r = 0; r < records.size(); r++) {
		if (records[r].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary record = records[r];
		const int64_t surface = record.get("surface", -1);
		if (surface < 0 || surface >= p_body_surface_count) {
			continue;
		}
		Dictionary triangles;
		const Array listed = record.get("triangles", Array());
		for (int64_t i = 0; i < listed.size(); i++) {
			const int64_t triangle = listed[i];
			if (triangle >= 0) {
				triangles[triangle] = true;
			}
		}
		if (!triangles.is_empty()) {
			result[surface] = triangles;
		}
	}
	return result;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitPresentation

void OutfitFitPresentation::_bind_methods() {
	const StringName cls = "OutfitFitPresentation";
	ClassDB::bind_static_method(cls, D_METHOD("apply_body_debug_material", "mesh_instance", "debug_colors", "show_clipping", "has_selection"), &OutfitFitPresentation::apply_body_debug_material);
	ClassDB::bind_static_method(cls, D_METHOD("apply_outfit_materials", "root", "discard_surface_shader", "debug_colors", "show_clipping", "selected"), &OutfitFitPresentation::apply_outfit_materials);
	ClassDB::bind_static_method(cls, D_METHOD("debug_material", "color"), &OutfitFitPresentation::debug_material);
}

void OutfitFitPresentation::apply_body_debug_material(MeshInstance3D *p_mesh, bool p_debug_colors, bool p_show_clipping, bool p_has_selection) {
	// (when clipping is shown for a selection, the rebuilt body mesh keeps its authored material with per-vertex tinting)
	if (!p_debug_colors || (p_show_clipping && p_has_selection)) {
		p_mesh->set_material_override(Ref<Material>());
		return;
	}
	const Ref<StandardMaterial3D> material = debug_material(p_show_clipping ? Color(1, 1, 1) : Color(0.9f, 0.04f, 0.04f));
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, p_show_clipping);
	p_mesh->set_material_override(material);
}

// Outfit meshes include duplicate exposed skin: those surfaces are hidden so the complete base body is the only skin, and only clothing is coloured in diagnostic mode.
void OutfitFitPresentation::apply_outfit_materials(Node3D *p_root, const Ref<Shader> &p_discard_shader, bool p_debug_colors, bool p_show_clipping, const Dictionary &p_selected) {
	Ref<ShaderMaterial> hidden_skin;
	hidden_skin.instantiate();
	hidden_skin->set_shader(p_discard_shader);
	const Ref<StandardMaterial3D> clothes = debug_material(p_show_clipping ? Color(1, 1, 1) : Color(0.03f, 0.18f, 0.95f));
	clothes->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, p_show_clipping);
	const bool filter = p_show_clipping && !p_selected.is_empty();
	const TypedArray<Node> found = p_root->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < found.size(); i++) {
		MeshInstance3D *mesh_instance = Object::cast_to<MeshInstance3D>((Object *)found[i]);
		const String mesh_key = String(p_root->get_path_to(mesh_instance));
		const Ref<Mesh> mesh = mesh_instance->get_mesh();
		for (int surface = 0; surface < mesh->get_surface_count(); surface++) {
			const int64_t source = source_surface_index(mesh, surface);
			const Ref<Material> material = mesh->surface_get_material(surface);
			const String name = material.is_valid() ? material->get_name().to_lower() : String();
			if (name.contains("regular_male") || name.contains("regular_female")) {
				mesh_instance->set_surface_override_material(surface, hidden_skin);
			} else if (p_debug_colors) {
				const bool selected = !filter || ((String)p_selected["mesh_key"] == mesh_key && (int64_t)p_selected["surface_index"] == source);
				mesh_instance->set_surface_override_material(surface, selected ? Ref<Material>(clothes) : Ref<Material>());
			} else {
				mesh_instance->set_surface_override_material(surface, Ref<Material>());
			}
		}
	}
}

Ref<StandardMaterial3D> OutfitFitPresentation::debug_material(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_metallic(0.0);
	material->set_roughness(0.9);
	return material;
}

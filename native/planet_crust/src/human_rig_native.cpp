#include "human_rig_native.h"

#include <tuple>

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <map>
#include <unordered_map>

namespace godot {

namespace {

// "mixamorig:Hips" (Blender) and "mixamorig_Hips" (what the Godot importer makes of it) are the same bone.
int find_bone_named(const Skeleton3D *p_skeleton, const String &p_name) {
	int found = p_skeleton->find_bone(p_name);
	if (found < 0) {
		found = p_skeleton->find_bone(p_name.replace(":", "_"));
	}
	return found;
}

// The mesh again with these bones and weights (blend shapes, material and everything else kept).
Ref<ArrayMesh> with_skin(const Ref<ArrayMesh> &p_mesh, const PackedInt32Array &p_bones, const PackedFloat32Array &p_weights, const PackedVector3Array *p_normals = nullptr) {
	Ref<ArrayMesh> result;
	if (p_mesh.is_null() || p_mesh->get_surface_count() < 1) {
		return result;
	}
	Array arrays = p_mesh->surface_get_arrays(0);
	arrays[Mesh::ARRAY_BONES] = p_bones;
	arrays[Mesh::ARRAY_WEIGHTS] = p_weights;
	if (p_normals != nullptr) {
		arrays[Mesh::ARRAY_NORMAL] = *p_normals;
	}
	Array shapes = p_mesh->surface_get_blend_shape_arrays(0);
	result.instantiate();
	for (int i = 0; i < p_mesh->get_blend_shape_count(); i++) {
		result->add_blend_shape(p_mesh->get_blend_shape_name(i));
	}
	result->set_blend_shape_mode(p_mesh->get_blend_shape_mode());
	// The custom channels keep their format: an array in CUSTOM0 (the hair's guide data, a float RGBA) is refused ("Invalid array format for surface") and the surface is
	// not made at all when the flags say nothing about it (the hair could not be attached to the rig).
	const uint64_t source_format = p_mesh->surface_get_format(0);
	uint64_t flags = 0;
	const uint64_t shifts[4] = { Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM2_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM3_SHIFT };
	for (int c = 0; c < 4; c++) {
		flags |= ((source_format >> shifts[c]) & uint64_t(Mesh::ARRAY_FORMAT_CUSTOM_MASK)) << shifts[c];
	}
	result->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, shapes, Dictionary(), flags);
	if (result->get_surface_count() < 1) {
		return Ref<ArrayMesh>(); // (the callers return false instead of leaving the instance with an empty mesh)
	}
	result->surface_set_material(0, p_mesh->surface_get_material(0));
	// what the hair carries as meta (hair_guides, hair_scalp_weight: the simulation and the scalp darkening read them from the mesh)
	PackedStringArray metas = p_mesh->get_meta_list();
	for (int m = 0; m < metas.size(); m++) {
		result->set_meta(StringName(metas[m]), p_mesh->get_meta(StringName(metas[m])));
	}
	return result;
}

// A garment is cut down the middle of the back (the trousers' centre seam): the two halves meet in rows of vertices a fraction of a millimetre apart, and their normals tilt away
// from each other (about 45 degrees to each side), so the shading has a V-shaped crease there: a thin pale line from the belt into the cleft, visible whatever moves. Every vertex
// within `p_plane` of the middle plane that has a neighbour within `p_radius` whose normal differs by more than 15 degrees takes the average normal of that neighbourhood.
PackedVector3Array soften_seam_normals(const PackedVector3Array &p_vertices, const PackedVector3Array &p_normals, double p_plane, double p_radius) {
	PackedVector3Array result = p_normals;
	const int count = p_vertices.size();
	if (count == 0 || p_normals.size() != count) {
		return result;
	}
	const double cell = std::max(p_radius, 1e-4);
	auto cell_of = [cell](const Vector3 &v) { return std::make_tuple(int(std::floor(v.x / cell)), int(std::floor(v.y / cell)), int(std::floor(v.z / cell))); };
	std::map<std::tuple<int, int, int>, std::vector<int>> grid;
	for (int i = 0; i < count; i++) {
		if (std::abs(p_vertices[i].x) <= p_plane) {
			grid[cell_of(p_vertices[i])].push_back(i);
		}
	}
	for (int i = 0; i < count; i++) {
		if (std::abs(p_vertices[i].x) > p_plane) {
			continue;
		}
		const auto c = cell_of(p_vertices[i]);
		Vector3 sum = p_normals[i];
		bool crease = false;
		for (int dx = -1; dx <= 1; dx++) {
			for (int dy = -1; dy <= 1; dy++) {
				for (int dz = -1; dz <= 1; dz++) {
					auto found = grid.find(std::make_tuple(std::get<0>(c) + dx, std::get<1>(c) + dy, std::get<2>(c) + dz));
					if (found == grid.end()) {
						continue;
					}
					for (int j : found->second) {
						if (j == i || p_vertices[i].distance_to(p_vertices[j]) > p_radius) {
							continue;
						}
						sum += p_normals[j];
						if (p_normals[i].dot(p_normals[j]) < 0.966f) {
							crease = true;
						}
					}
				}
			}
		}
		if (crease && sum.length_squared() > 1e-8) {
			result.ptrw()[i] = sum.normalized();
		}
	}
	return result;
}

// Godot sizes a skinned mesh from its bones and the base vertices, ignoring the blend shapes: at Height +1 the head is drawn 0.42 m above that box and is culled
// when only the tall head is in view (or in a shadow cascade). The box of the base AND of every shape, plus room for the pose, goes on the instance.
AABB shaped_bounds(const Ref<ArrayMesh> &p_mesh, double p_margin) {
	AABB box;
	if (p_mesh.is_null() || p_mesh->get_surface_count() < 1) {
		return box;
	}
	Array arrays = p_mesh->surface_get_arrays(0);
	PackedVector3Array base = arrays[Mesh::ARRAY_VERTEX];
	if (base.is_empty()) {
		return box;
	}
	box = AABB(base[0], Vector3());
	for (int i = 0; i < base.size(); i++) {
		box.expand_to(base[i]);
	}
	const bool normalized = p_mesh->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_NORMALIZED;
	Array shapes = p_mesh->surface_get_blend_shape_arrays(0);
	for (int s = 0; s < shapes.size(); s++) {
		Array shape = shapes[s];
		PackedVector3Array positions = shape[Mesh::ARRAY_VERTEX];
		for (int i = 0; i < positions.size() && i < base.size(); i++) {
			box.expand_to(normalized ? positions[i] : base[i] + positions[i]);
		}
	}
	return box.grow(real_t(p_margin));
}

Ref<ArrayMesh> array_mesh_of(const MeshInstance3D *p_instance) {
	Ref<ArrayMesh> mesh;
	if (p_instance != nullptr) {
		mesh = Ref<ArrayMesh>(Object::cast_to<ArrayMesh>(p_instance->get_mesh().ptr()));
	}
	return mesh;
}

void move_under(Node *p_node, Node *p_parent) {
	if (p_node->get_parent() != nullptr) {
		p_node->get_parent()->remove_child(p_node);
	}
	p_parent->add_child(p_node);
}

Vector3 vector_of(const Variant &p_value) {
	Array a = p_value;
	if (a.size() < 3) {
		return Vector3();
	}
	return Vector3(real_t(double(a[0])), real_t(double(a[1])), real_t(double(a[2])));
}

} // namespace

void HumanRig::_bind_methods() {
	ClassDB::bind_static_method("HumanRig", D_METHOD("prepare_cloth_arms", "data"), &HumanRig::prepare_cloth_arms);
	ClassDB::bind_static_method("HumanRig", D_METHOD("skin_cloth_arms", "data", "poses"), &HumanRig::skin_cloth_arms);
	ClassDB::bind_static_method("HumanRig", D_METHOD("load_data", "path"), &HumanRig::load_data);
	ClassDB::bind_static_method("HumanRig", D_METHOD("shape_weights", "height", "weight", "muscle"), &HumanRig::shape_weights);
	ClassDB::bind_static_method("HumanRig", D_METHOD("skin_to_bone", "mesh"), &HumanRig::skin_to_bone);
	ClassDB::bind_static_method("HumanRig", D_METHOD("transfer_skin", "cloth", "body"), &HumanRig::transfer_skin);
	ClassDB::bind_static_method("HumanRig", D_METHOD("smooth_skin", "mesh", "bones", "passes", "amount"), &HumanRig::smooth_skin);
	ClassDB::bind_static_method("HumanRig", D_METHOD("weld_skin_seams", "mesh"), &HumanRig::weld_skin_seams);
	ClassDB::bind_static_method("HumanRig", D_METHOD("attach_rigid", "mesh", "skeleton", "bone"), &HumanRig::attach_rigid);
	ClassDB::bind_static_method("HumanRig", D_METHOD("attach_skinned", "cloth", "body", "skeleton"), &HumanRig::attach_skinned);
	ClassDB::bind_method(D_METHOD("setup", "skeleton", "meshes", "data"), &HumanRig::setup);
	ClassDB::bind_method(D_METHOD("apply", "weights"), &HumanRig::apply);
	ClassDB::bind_method(D_METHOD("adopt", "mesh"), &HumanRig::adopt);
	ClassDB::bind_method(D_METHOD("get_base_error"), &HumanRig::get_base_error);
	ClassDB::bind_method(D_METHOD("get_bone_count"), &HumanRig::get_bone_count);
	ClassDB::bind_method(D_METHOD("bone_origin", "bone"), &HumanRig::bone_origin);
}

Ref<ArrayMesh> HumanRig::skin_to_bone(const Ref<ArrayMesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() < 1) {
		return Ref<ArrayMesh>();
	}
	Array arrays = p_mesh->surface_get_arrays(0);
	PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array bones;
	PackedFloat32Array weights;
	bones.resize(vertices.size() * 4);
	weights.resize(vertices.size() * 4);
	bones.fill(0);
	weights.fill(0.0f);
	for (int i = 0; i < vertices.size(); i++) {
		weights.ptrw()[i * 4] = 1.0f;
	}
	return with_skin(p_mesh, bones, weights);
}

Ref<ArrayMesh> HumanRig::transfer_skin(const Ref<ArrayMesh> &p_cloth, const Ref<ArrayMesh> &p_body) {
	if (p_cloth.is_null() || p_body.is_null() || p_cloth->get_surface_count() < 1 || p_body->get_surface_count() < 1) {
		return Ref<ArrayMesh>();
	}
	Array cloth_arrays = p_cloth->surface_get_arrays(0);
	Array body_arrays = p_body->surface_get_arrays(0);
	PackedVector3Array cloth_vertices = cloth_arrays[Mesh::ARRAY_VERTEX];
	PackedVector3Array body_vertices = body_arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array body_bones = body_arrays[Mesh::ARRAY_BONES];
	PackedFloat32Array body_weights = body_arrays[Mesh::ARRAY_WEIGHTS];
	const int body_count = body_vertices.size();
	if (body_count == 0 || body_bones.size() % body_count != 0 || body_bones.size() != body_weights.size()) {
		return Ref<ArrayMesh>();
	}
	if (body_bones.size() / body_count != 4) {
		return Ref<ArrayMesh>(); // (a 4-bone mesh: the format flag for 8 bones is not set here)
	}
	// the body's vertices in a grid, to find the nearest one of each vertex of the cloth
	const double cell = 0.03;
	auto key = [](int x, int y, int z) { return (int64_t(x + 4096) << 40) ^ (int64_t(y + 4096) << 20) ^ int64_t(z + 4096); };
	std::unordered_map<int64_t, std::vector<int>> cells;
	for (int i = 0; i < body_count; i++) {
		const Vector3 v = body_vertices[i];
		cells[key(int(std::floor(v.x / cell)), int(std::floor(v.y / cell)), int(std::floor(v.z / cell)))].push_back(i);
	}
	const int cloth_count = cloth_vertices.size();
	PackedInt32Array bones;
	PackedFloat32Array weights;
	bones.resize(cloth_count * 4);
	weights.resize(cloth_count * 4);
	for (int i = 0; i < cloth_count; i++) {
		const Vector3 v = cloth_vertices[i];
		const int cx = int(std::floor(v.x / cell)), cy = int(std::floor(v.y / cell)), cz = int(std::floor(v.z / cell));
		int best = -1;
		double best_distance = 1e18;
		for (int ring = 1; ring <= 6 && best < 0; ring++) { // widen the search until something is found
			for (int x = cx - ring; x <= cx + ring; x++) {
				for (int y = cy - ring; y <= cy + ring; y++) {
					for (int z = cz - ring; z <= cz + ring; z++) {
						auto found = cells.find(key(x, y, z));
						if (found == cells.end()) {
							continue;
						}
						for (int index : found->second) {
							const double d = double(body_vertices[index].distance_squared_to(v));
							if (d < best_distance) {
								best_distance = d;
								best = index;
							}
						}
					}
				}
			}
		}
		if (best < 0) {
			best = 0;
		}
		// the weights of the body vertices around the nearest one, blended by inverse square distance: copying the one nearest vertex made the cloth's weights jump
		// where the body's do (a shirt hem over the buttocks split along the middle as the legs swung, each side taking its own thigh)
		const double radius = std::min(std::max(std::sqrt(best_distance) + 0.012, 0.05), 3.0 * cell);
		const double radius_squared = radius * radius;
		const int span = std::min(int(std::ceil(radius / cell)), 3);
		constexpr int MAX_BONES = 48;
		int ids[MAX_BONES];
		double sums[MAX_BONES];
		int used = 0;
		for (int x = cx - span; x <= cx + span; x++) {
			for (int y = cy - span; y <= cy + span; y++) {
				for (int z = cz - span; z <= cz + span; z++) {
					auto found = cells.find(key(x, y, z));
					if (found == cells.end()) {
						continue;
					}
					for (int index : found->second) {
						const double d = double(body_vertices[index].distance_squared_to(v));
						if (d > radius_squared) {
							continue;
						}
						const double w = 1.0 / (d + 1e-5);
						for (int k = 0; k < 4; k++) {
							const float bw = body_weights[index * 4 + k];
							if (bw <= 0.0f) {
								continue;
							}
							const int id = body_bones[index * 4 + k];
							int slot = 0;
							while (slot < used && ids[slot] != id) {
								slot++;
							}
							if (slot == used) {
								if (used == MAX_BONES) {
									continue;
								}
								ids[used] = id;
								sums[used] = 0.0;
								used++;
							}
							sums[slot] += w * double(bw);
						}
					}
				}
			}
		}
		if (used == 0) { // (nothing inside the radius: the nearest vertex's own)
			for (int k = 0; k < 4; k++) {
				bones.ptrw()[i * 4 + k] = body_bones[best * 4 + k];
				weights.ptrw()[i * 4 + k] = body_weights[best * 4 + k];
			}
			continue;
		}
		int chosen[4] = { 0, 0, 0, 0 };
		double chosen_weight[4] = { 0.0, 0.0, 0.0, 0.0 };
		for (int k = 0; k < 4 && k < used; k++) { // the four heaviest bones
			int top = -1;
			for (int slot = 0; slot < used; slot++) {
				bool taken = false;
				for (int c = 0; c < k; c++) {
					taken = taken || chosen[c] == ids[slot];
				}
				if (!taken && (top < 0 || sums[slot] > sums[top])) {
					top = slot;
				}
			}
			chosen[k] = ids[top];
			chosen_weight[k] = sums[top];
		}
		const double total = chosen_weight[0] + chosen_weight[1] + chosen_weight[2] + chosen_weight[3];
		for (int k = 0; k < 4; k++) {
			bones.ptrw()[i * 4 + k] = chosen[k];
			weights.ptrw()[i * 4 + k] = total > 0.0 ? float(chosen_weight[k] / total) : (k == 0 ? 1.0f : 0.0f);
		}
	}
	PackedVector3Array cloth_normals = cloth_arrays[Mesh::ARRAY_NORMAL];
	if (cloth_normals.size() == cloth_count) {
		cloth_normals = soften_seam_normals(cloth_vertices, cloth_normals, 0.006, 0.0015);
		return with_skin(p_cloth, bones, weights, &cloth_normals);
	}
	return with_skin(p_cloth, bones, weights);
}

bool HumanRig::attach_rigid(MeshInstance3D *p_mesh, Skeleton3D *p_skeleton, const StringName &p_bone) {
	if (p_mesh == nullptr || p_skeleton == nullptr) {
		return false;
	}
	const int bone = find_bone_named(p_skeleton, String(p_bone));
	Ref<ArrayMesh> source = array_mesh_of(p_mesh);
	if (bone < 0 || source.is_null()) {
		return false;
	}
	Ref<ArrayMesh> skinned = skin_to_bone(source);
	if (skinned.is_null()) {
		return false;
	}
	Ref<Skin> skin;
	skin.instantiate();
	skin->add_named_bind(p_skeleton->get_bone_name(bone), p_skeleton->get_bone_global_rest(bone).affine_inverse());
	p_mesh->set_mesh(skinned);
	p_mesh->set_custom_aabb(shaped_bounds(skinned, 0.4));
	p_mesh->set_skin(skin);
	move_under(p_mesh, p_skeleton);
	p_mesh->set_transform(Transform3D());
	p_mesh->set_skeleton_path(NodePath(".."));
	return true;
}

Ref<ArrayMesh> HumanRig::weld_skin_seams(const Ref<ArrayMesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() < 1) {
		return Ref<ArrayMesh>();
	}
	Array arrays = p_mesh->surface_get_arrays(0);
	PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
	PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	const int count = vertices.size();
	if (count == 0 || bones.size() != count * 4 || weights.size() != count * 4) {
		return Ref<ArrayMesh>();
	}
	// vertices at one spot (to 0.1 mm), by position
	std::map<std::tuple<int, int, int>, std::vector<int>> spots;
	for (int i = 0; i < count; i++) {
		const Vector3 p = vertices[i];
		spots[std::make_tuple(int(std::lround(p.x * 10000.0)), int(std::lround(p.y * 10000.0)), int(std::lround(p.z * 10000.0)))].push_back(i);
	}
	bool changed = false;
	for (const auto &spot : spots) {
		const std::vector<int> &group = spot.second;
		if (group.size() < 2) {
			continue;
		}
		bool smooth = true; // a hard edge keeps its copies apart
		for (size_t g = 1; g < group.size(); g++) {
			if (normals.size() == count && normals[group[0]].dot(normals[group[g]]) < 0.98f) {
				smooth = false;
			}
		}
		if (!smooth) {
			continue;
		}
		std::vector<std::pair<int, double>> mixed; // (bone, summed weight)
		bool differ = false;
		for (size_t g = 0; g < group.size(); g++) {
			for (int k = 0; k < 4; k++) {
				const int i = group[g];
				if (g > 0 && (bones[i * 4 + k] != bones[group[0] * 4 + k] || std::abs(weights[i * 4 + k] - weights[group[0] * 4 + k]) > 0.001f)) {
					differ = true;
				}
				if (weights[i * 4 + k] <= 0.0f) {
					continue;
				}
				bool found = false;
				for (auto &entry : mixed) {
					if (entry.first == bones[i * 4 + k]) {
						entry.second += double(weights[i * 4 + k]);
						found = true;
						break;
					}
				}
				if (!found) {
					mixed.push_back({ bones[i * 4 + k], double(weights[i * 4 + k]) });
				}
			}
		}
		if (!differ) {
			continue;
		}
		std::sort(mixed.begin(), mixed.end(), [](const std::pair<int, double> &a, const std::pair<int, double> &b) { return a.second > b.second; });
		double total = 0.0;
		for (size_t k = 0; k < mixed.size() && k < 4; k++) {
			total += mixed[k].second;
		}
		for (const int i : group) {
			for (int k = 0; k < 4; k++) {
				if (size_t(k) < mixed.size() && total > 0.0) {
					bones.ptrw()[i * 4 + k] = mixed[k].first;
					weights.ptrw()[i * 4 + k] = float(mixed[k].second / total);
				} else {
					bones.ptrw()[i * 4 + k] = 0;
					weights.ptrw()[i * 4 + k] = 0.0f;
				}
			}
		}
		changed = true;
	}
	if (!changed) {
		return p_mesh;
	}
	return with_skin(p_mesh, bones, weights);
}

Ref<ArrayMesh> HumanRig::smooth_skin(const Ref<ArrayMesh> &p_mesh, const PackedInt32Array &p_bones, int p_passes, double p_amount) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() < 1) {
		return Ref<ArrayMesh>();
	}
	Array arrays = p_mesh->surface_get_arrays(0);
	PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	const int count = vertices.size();
	if (count == 0 || bones.size() != count * 4 || weights.size() != count * 4) {
		return Ref<ArrayMesh>(); // (a 4-bone mesh: the format flag for 8 bones is not set here)
	}
	std::vector<char> region(count, 0);
	for (int i = 0; i < count; i++) {
		for (int k = 0; k < 4; k++) {
			if (weights[i * 4 + k] > 0.0f && p_bones.has(bones[i * 4 + k])) {
				region[i] = 1;
			}
		}
	}
	std::vector<std::vector<int>> neighbours(count);
	for (int t = 0; t + 2 < indices.size(); t += 3) {
		for (int e = 0; e < 3; e++) {
			const int from = indices[t + e], to = indices[t + (e + 1) % 3];
			if (region[from]) {
				neighbours[from].push_back(to);
			}
			if (region[to]) {
				neighbours[to].push_back(from);
			}
		}
	}
	using Weights = std::vector<std::pair<int, double>>; // (bone, weight), a few entries
	std::vector<Weights> current(count);
	for (int i = 0; i < count; i++) {
		for (int k = 0; k < 4; k++) {
			if (weights[i * 4 + k] > 0.0f) {
				current[i].push_back({ bones[i * 4 + k], double(weights[i * 4 + k]) });
			}
		}
	}
	const double amount = std::min(std::max(p_amount, 0.0), 1.0);
	std::vector<Weights> next;
	for (int pass = 0; pass < p_passes; pass++) {
		next = current;
		for (int i = 0; i < count; i++) {
			if (!region[i] || neighbours[i].empty()) {
				continue;
			}
			Weights mixed;
			auto add = [&mixed](int bone, double weight) {
				for (auto &entry : mixed) {
					if (entry.first == bone) {
						entry.second += weight;
						return;
					}
				}
				mixed.push_back({ bone, weight });
			};
			for (const auto &entry : current[i]) {
				add(entry.first, entry.second * (1.0 - amount));
			}
			const double share = amount / double(neighbours[i].size());
			for (int other : neighbours[i]) {
				for (const auto &entry : current[other]) {
					add(entry.first, entry.second * share);
				}
			}
			next[i] = mixed;
		}
		current.swap(next);
	}
	for (int i = 0; i < count; i++) {
		if (!region[i]) {
			continue;
		}
		Weights &w = current[i];
		std::sort(w.begin(), w.end(), [](const std::pair<int, double> &a, const std::pair<int, double> &b) { return a.second > b.second; });
		double total = 0.0;
		for (size_t k = 0; k < w.size() && k < 4; k++) {
			total += w[k].second;
		}
		for (int k = 0; k < 4; k++) {
			if (size_t(k) < w.size() && total > 0.0) {
				bones.ptrw()[i * 4 + k] = w[k].first;
				weights.ptrw()[i * 4 + k] = float(w[k].second / total);
			} else {
				bones.ptrw()[i * 4 + k] = 0;
				weights.ptrw()[i * 4 + k] = 0.0f;
			}
		}
	}
	return with_skin(p_mesh, bones, weights);
}

bool HumanRig::attach_skinned(MeshInstance3D *p_cloth, MeshInstance3D *p_body, Skeleton3D *p_skeleton) {
	if (p_cloth == nullptr || p_body == nullptr || p_skeleton == nullptr || p_body->get_skin().is_null()) {
		return false;
	}
	// the skinned garment is the same for every avatar that wears this cloth mesh on this body mesh, so it is made once and shared (the skin and the skeleton stay per avatar).
	// The cache holds both source meshes, so their ids cannot be reused while an entry lives.
	struct SkinnedEntry {
		Ref<ArrayMesh> cloth;
		Ref<ArrayMesh> body;
		Ref<ArrayMesh> skinned;
	};
	static std::map<std::pair<uint64_t, uint64_t>, SkinnedEntry> skinned_cache;
	Ref<ArrayMesh> cloth_mesh = array_mesh_of(p_cloth);
	Ref<ArrayMesh> body_mesh = array_mesh_of(p_body);
	Ref<ArrayMesh> skinned;
	if (cloth_mesh.is_valid() && body_mesh.is_valid()) {
		const std::pair<uint64_t, uint64_t> key(cloth_mesh->get_instance_id(), body_mesh->get_instance_id());
		auto found = skinned_cache.find(key);
		if (found != skinned_cache.end()) {
			skinned = found->second.skinned;
		} else {
			skinned = transfer_skin(cloth_mesh, body_mesh);
			if (skinned.is_valid()) {
				skinned_cache[key] = SkinnedEntry{ cloth_mesh, body_mesh, skinned };
			}
		}
	}
	if (skinned.is_null()) {
		return false;
	}
	Ref<Skin> body_skin = p_body->get_skin();
	Ref<Skin> skin;
	skin.instantiate();
	for (int b = 0; b < body_skin->get_bind_count(); b++) {
		skin->add_named_bind(body_skin->get_bind_name(b), body_skin->get_bind_pose(b));
	}
	p_cloth->set_mesh(skinned);
	p_cloth->set_custom_aabb(shaped_bounds(skinned, 0.4));
	p_cloth->set_skin(skin);
	move_under(p_cloth, p_skeleton);
	p_cloth->set_transform(Transform3D());
	p_cloth->set_skeleton_path(NodePath(".."));
	return true;
}

Dictionary HumanRig::shape_weights(double p_height, double p_weight, double p_muscle) {
	// (gain_heavy 1.0: weight_heavy is built heavy in Blender now, tools/blender/heavy_mix.py; it was MakeHuman's mild max-weight pushed to 3.0, which made lumps)
	const double height_range = 0.6, gain_heavy = 1.0, gain_light = 1.25, muscle_high = 2.0, muscle_low = 1.25;
	Dictionary weights;
	weights[StringName("height_tall")] = std::max(p_height, 0.0) * height_range;
	weights[StringName("height_short")] = std::max(-p_height, 0.0) * height_range;
	weights[StringName("weight_heavy")] = std::max(p_weight, 0.0) * gain_heavy;
	weights[StringName("weight_light")] = std::max(-p_weight, 0.0) * gain_light;
	weights[StringName("muscle_high")] = std::max(p_muscle, 0.0) * muscle_high;
	weights[StringName("muscle_low")] = std::max(-p_muscle, 0.0) * muscle_low;
	return weights;
}

Dictionary HumanRig::load_data(const String &p_path) {
	const String text = FileAccess::get_file_as_string(p_path);
	if (text.is_empty()) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(text);
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

bool HumanRig::setup(Skeleton3D *p_skeleton, const Array &p_meshes, const Dictionary &p_data) {
	skeleton_id = ObjectID();
	base_global.clear();
	parent.clear();
	order.clear();
	shape_head.clear();
	skins.clear();
	base_error = 0.0;
	if (p_skeleton == nullptr || !p_data.has("bones") || !p_data.has("head") || !p_data.has("shapes")) {
		return false;
	}
	const int count = p_skeleton->get_bone_count();
	Array names = p_data["bones"];
	Array heads = p_data["head"];
	Dictionary shapes = p_data["shapes"];
	if (names.size() != heads.size() || count == 0) {
		return false;
	}
	// the skeleton as imported: global rests and parents. A skeleton set up before (and moved by apply() since) keeps its imported rests in its meta.
	base_global.resize(count);
	parent.resize(count);
	const StringName base_meta("human_rig_base_rest");
	Array stored = p_skeleton->has_meta(base_meta) ? Array(p_skeleton->get_meta(base_meta)) : Array();
	const bool known = stored.size() == count;
	for (int i = 0; i < count; i++) {
		base_global[i] = known ? Transform3D(stored[i]) : p_skeleton->get_bone_global_rest(i);
		parent[i] = p_skeleton->get_bone_parent(i);
	}
	if (!known) {
		Array to_store;
		for (int i = 0; i < count; i++) {
			to_store.push_back(base_global[i]);
		}
		p_skeleton->set_meta(base_meta, to_store);
	}
	// bones parents first (the importer lists them that way, but do not rely on it)
	std::vector<char> done(count, 0);
	order.reserve(count);
	while (int(order.size()) < count) {
		const size_t before = order.size();
		for (int i = 0; i < count; i++) {
			if (!done[i] && (parent[i] < 0 || done[parent[i]])) {
				order.push_back(i);
				done[i] = 1;
			}
		}
		if (order.size() == before) {
			return false; // a loop in the hierarchy
		}
	}
	// the data's bones by skeleton index
	std::vector<int> index_of(names.size(), -1);
	for (int n = 0; n < names.size(); n++) {
		index_of[n] = find_bone_named(p_skeleton, String(names[n]));
		if (index_of[n] < 0) {
			UtilityFunctions::push_warning("HumanRig: the skeleton has no bone ", String(names[n]));
			return false;
		}
		const Vector3 head = vector_of(heads[n]);
		base_error = std::max(base_error, double((base_global[index_of[n]].origin - head).length()));
	}
	if (base_error > 0.001) {
		UtilityFunctions::push_warning("HumanRig: the skeleton does not match the rig data (largest head difference ", base_error, " m)");
		return false;
	}
	Array shape_names = shapes.keys();
	for (int s = 0; s < shape_names.size(); s++) {
		Dictionary shape = shapes[shape_names[s]];
		Array shape_heads = shape["head"];
		std::vector<Vector3> moves(count);
		for (int n = 0; n < names.size() && n < shape_heads.size(); n++) {
			moves[index_of[n]] = vector_of(shape_heads[n]);
		}
		shape_head[std::string(String(shape_names[s]).utf8().get_data())] = std::move(moves);
	}
	// the skins: this rig's own copy of each, so characters made from the same glb do not share bind poses
	skeleton_id = p_skeleton->get_instance_id();
	for (int m = 0; m < p_meshes.size(); m++) {
		add_skin(p_skeleton, Object::cast_to<MeshInstance3D>(p_meshes[m]));
	}
	refresh_skins(); // (a skeleton moved by an earlier apply(): the binds of these meshes are the inverse of where its bones are now)
	return true;
}

void HumanRig::add_skin(Skeleton3D *p_skeleton, MeshInstance3D *p_mesh) {
	if (p_mesh == nullptr || p_mesh->get_skin().is_null()) {
		return;
	}
	for (const SkinUse &known : skins) {
		if (uint64_t(known.mesh) == p_mesh->get_instance_id()) {
			return;
		}
	}
	Ref<Skin> original = p_mesh->get_skin();
	SkinUse use;
	use.mesh = p_mesh->get_instance_id();
	use.skin.instantiate();
	for (int b = 0; b < original->get_bind_count(); b++) {
		const String name = original->get_bind_name(b);
		const int bone = name.is_empty() ? original->get_bind_bone(b) : find_bone_named(p_skeleton, name);
		use.bone_of_bind.push_back(bone);
		use.skin->add_named_bind(name, original->get_bind_pose(b));
	}
	p_mesh->set_skin(use.skin);
	skins.push_back(use);
}

void HumanRig::refresh_skins() {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (skeleton == nullptr) {
		return;
	}
	const int count = skeleton->get_bone_count();
	for (SkinUse &use : skins) {
		for (int b = 0; b < int(use.bone_of_bind.size()); b++) {
			const int bone = use.bone_of_bind[b];
			if (use.skin.is_valid() && bone >= 0 && bone < count) {
				use.skin->set_bind_pose(b, skeleton->get_bone_global_rest(bone).affine_inverse());
			}
		}
	}
}

bool HumanRig::adopt(MeshInstance3D *p_mesh) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (skeleton == nullptr || p_mesh == nullptr || p_mesh->get_skin().is_null()) {
		return false;
	}
	add_skin(skeleton, p_mesh);
	refresh_skins();
	return true;
}

void HumanRig::apply(const Dictionary &p_weights) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (skeleton == nullptr || base_global.empty()) {
		return;
	}
	const int count = int(base_global.size());
	std::vector<Vector3> move(count);
	Array keys = p_weights.keys();
	for (int k = 0; k < keys.size(); k++) {
		const double weight = double(p_weights[keys[k]]);
		if (weight == 0.0) {
			continue;
		}
		auto found = shape_head.find(std::string(String(keys[k]).utf8().get_data()));
		if (found == shape_head.end()) {
			continue;
		}
		for (int i = 0; i < count; i++) {
			move[i] += found->second[i] * real_t(weight);
		}
	}
	// the new global rests (the base orientation, the moved origin), then the local rests from them, parents first
	std::vector<Transform3D> global(count);
	for (int i = 0; i < count; i++) {
		global[i] = Transform3D(base_global[i].basis, base_global[i].origin + move[i]);
	}
	for (int i : order) {
		const Transform3D local = parent[i] >= 0 ? global[parent[i]].affine_inverse() * global[i] : global[i];
		skeleton->set_bone_rest(i, local);
	}
	skeleton->reset_bone_poses(); // the pose is the rest again (an animation or an IK rewrites it every frame)
	for (SkinUse &use : skins) {
		if (use.skin.is_null()) {
			continue;
		}
		for (int b = 0; b < int(use.bone_of_bind.size()); b++) {
			const int bone = use.bone_of_bind[b];
			if (bone >= 0 && bone < count) {
				use.skin->set_bind_pose(b, global[bone].affine_inverse());
			}
		}
	}
}

Vector3 HumanRig::bone_origin(const StringName &p_bone) const {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (skeleton == nullptr) {
		return Vector3();
	}
	const int bone = find_bone_named(skeleton, String(p_bone));
	return bone >= 0 ? skeleton->get_bone_global_rest(bone).origin : Vector3();
}

} // namespace godot

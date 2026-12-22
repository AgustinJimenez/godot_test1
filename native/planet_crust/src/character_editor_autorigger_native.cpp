// CharacterEditorAutorigger: a humanoid (or hand-placed) skeleton and its vertex weights for a neutral-pose mesh, saved as a scene.
#include "character_editor_autorigger_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/templates/sort_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace godot;

namespace {

const double INFLUENCE_CUTOFF = 0.02;
const int MAX_VERTEX_INFLUENCES = 4;
const int MAX_SMOOTHING_INFLUENCES = 8;
const int WEIGHT_SMOOTHING_PASSES = 2;
const double WEIGHT_SMOOTHING_FACTOR = 0.25;
const double DEFAULT_PELVIS_HEIGHT = 0.515;
const double PELVIS_PROFILE_START = 0.28;
const double PELVIS_PROFILE_END = 0.68;
const double PELVIS_PROFILE_STEP = 0.01;
const char *FINGERS[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };

using Influence = std::pair<int, double>; // bone, weight
using Weights = std::vector<Influence>; // in the order the bones were first seen

struct Segment {
	int bone = 0;
	String name;
	Vector3 start, end;
};

struct Definition {
	String name, parent;
	Vector3 point; // normalized to the mesh bounds
};

struct Source {
	Node3D *root = nullptr;
	std::vector<MeshInstance3D *> meshes;
};

Dictionary failure(const String &p_message) {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_message;
	return out;
}

// (Godot's own sort: ties come out in the same order as the script's)
struct Stronger {
	bool operator()(const Influence &a, const Influence &b) const { return a.second > b.second; }
};

void sort_by_weight(Weights &p_weights) {
	SortArray<Influence, Stronger> sorter;
	if (!p_weights.empty()) {
		sorter.sort(p_weights.data(), (int64_t)p_weights.size());
	}
}

// The strongest few of a sorted list, above the cutoff, normalized to 1.
Weights retain_influences(const Weights &p_scored, int p_maximum) {
	Weights retained;
	if (p_scored.empty()) {
		return retained;
	}
	const double strongest = p_scored[0].second;
	for (const Influence &influence : p_scored) {
		if ((int)retained.size() >= p_maximum || (!retained.empty() && influence.second < strongest * INFLUENCE_CUTOFF)) {
			break;
		}
		retained.push_back(influence);
	}
	double total = 0.0;
	for (const Influence &influence : retained) {
		total += influence.second;
	}
	if (total <= 0.000001) {
		return Weights{ { p_scored[0].first, 1.0 } };
	}
	for (Influence &influence : retained) {
		influence.second /= total;
	}
	return retained;
}

void accumulate(Weights &p_target, const Weights &p_source, double p_factor) {
	for (const Influence &influence : p_source) {
		bool found = false;
		for (Influence &existing : p_target) {
			if (existing.first == influence.first) {
				existing.second += influence.second * p_factor;
				found = true;
				break;
			}
		}
		if (!found) {
			p_target.push_back({ influence.first, 0.0 + influence.second * p_factor });
		}
	}
}

Weights pruned(const Weights &p_weights, int p_maximum) {
	Weights scored = p_weights;
	sort_by_weight(scored);
	return retain_influences(scored, p_maximum);
}

std::vector<std::vector<int>> vertex_adjacency(int p_vertex_count, const Variant &p_indices, int p_primitive) {
	std::vector<std::vector<int>> result(p_vertex_count);
	if (p_primitive != Mesh::PRIMITIVE_TRIANGLES) {
		return result;
	}
	PackedInt32Array indices;
	if (p_indices.get_type() == Variant::PACKED_INT32_ARRAY) {
		indices = p_indices;
	}
	if (indices.is_empty()) {
		indices.resize(p_vertex_count);
		for (int i = 0; i < p_vertex_count; i++) {
			indices.set(i, i);
		}
	}
	std::unordered_set<uint64_t> seen;
	auto add = [&](int a, int b) {
		if (seen.insert(((uint64_t)(uint32_t)a << 32) | (uint32_t)b).second) {
			result[a].push_back(b);
		}
	};
	auto edge = [&](int a, int b) {
		if (a < 0 || b < 0 || a >= p_vertex_count || b >= p_vertex_count) {
			return;
		}
		add(a, b);
		add(b, a);
	};
	for (int64_t start = 0; start < indices.size() - 2; start += 3) {
		const int first = indices[start], second = indices[start + 1], third = indices[start + 2];
		edge(first, second);
		edge(second, third);
		edge(third, first);
	}
	return result;
}

std::vector<Weights> smooth_weights(std::vector<Weights> p_weights, const std::vector<std::vector<int>> &p_adjacency) {
	for (int pass = 0; pass < WEIGHT_SMOOTHING_PASSES; pass++) {
		std::vector<Weights> smoothed(p_weights.size());
		for (size_t vertex = 0; vertex < p_weights.size(); vertex++) {
			const std::vector<int> &neighbors = p_adjacency[vertex];
			if (neighbors.empty()) {
				smoothed[vertex] = p_weights[vertex];
				continue;
			}
			Weights blended;
			accumulate(blended, p_weights[vertex], 1.0 - WEIGHT_SMOOTHING_FACTOR);
			const double factor = WEIGHT_SMOOTHING_FACTOR / (double)neighbors.size();
			for (const int neighbor : neighbors) {
				accumulate(blended, p_weights[neighbor], factor);
			}
			smoothed[vertex] = pruned(blended, MAX_SMOOTHING_INFLUENCES);
		}
		p_weights = std::move(smoothed);
	}
	return p_weights;
}

double distance_to_segment(const Vector3 &p_point, const Vector3 &p_start, const Vector3 &p_end) {
	const Vector3 offset = p_end - p_start;
	const double length_squared = offset.length_squared();
	if (length_squared <= 0.0000001) {
		return p_point.distance_to(p_start);
	}
	const double amount = CLAMP((double)(p_point - p_start).dot(offset) / length_squared, 0.0, 1.0);
	return p_point.distance_to(p_start + offset * (real_t)amount);
}

Influence score(const Vector3 &p_vertex, const Segment &p_segment, double p_floor) {
	const double distance = MAX(distance_to_segment(p_vertex, p_segment.start, p_segment.end), p_floor);
	return { p_segment.bone, 1.0 / (distance * distance) };
}

// Humanoid: the trunk bones plus the vertex's own side.
Weights humanoid_candidates(const Vector3 &p_vertex, const AABB &p_bounds, const std::vector<Segment> &p_segments) {
	PackedStringArray names;
	for (const char *name : { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head" }) {
		names.push_back(name);
	}
	const String side = p_vertex.x >= p_bounds.get_center().x ? "Left" : "Right";
	for (const char *suffix : { "Shoulder", "Arm", "ForeArm", "Hand", "UpLeg", "Leg", "Foot", "ToeBase" }) {
		names.push_back(side + String(suffix));
	}
	const String hand = side + String("Hand");
	for (const Segment &segment : p_segments) {
		if (segment.name.begins_with(hand) && !names.has(segment.name)) {
			names.push_back(segment.name);
		}
	}
	Weights scored;
	const double floor_distance = MAX((double)p_bounds.size.y * 0.002, 0.0001);
	for (int64_t n = 0; n < names.size(); n++) {
		for (const Segment &segment : p_segments) {
			if (segment.name == names[n]) {
				scored.push_back(score(p_vertex, segment, floor_distance));
				break;
			}
		}
	}
	return pruned(scored, MAX_SMOOTHING_INFLUENCES);
}

// A hand-placed skeleton: bone names mean nothing, so every bone is a candidate.
Weights generic_candidates(const Vector3 &p_vertex, const AABB &p_bounds, const std::vector<Segment> &p_segments) {
	Weights scored;
	const double floor_distance = MAX((double)p_bounds.size.y * 0.002, 0.0001);
	for (const Segment &segment : p_segments) {
		scored.push_back(score(p_vertex, segment, floor_distance));
	}
	return pruned(scored, MAX_SMOOTHING_INFLUENCES);
}

typedef Weights (*CandidateFunction)(const Vector3 &, const AABB &, const std::vector<Segment> &);

bool is_finger_bone(const String &p_name) {
	return p_name.contains("Hand") && !p_name.ends_with("Hand");
}

Vector3 segment_end(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_start, const AABB &p_bounds) {
	for (int candidate = 0; candidate < p_skeleton->get_bone_count(); candidate++) {
		if (p_skeleton->get_bone_parent(candidate) == p_bone) {
			return p_skeleton->get_bone_global_rest(candidate).origin;
		}
	}
	const String name = p_skeleton->get_bone_name(p_bone);
	if (name == "Head") {
		return Vector3(p_start.x, p_bounds.get_end().y, p_start.z);
	}
	if (name.ends_with("Hand")) {
		const double side = name.begins_with("Left") ? 1.0 : -1.0;
		return Vector3((real_t)((double)p_bounds.get_center().x + (double)p_bounds.size.x * 0.5 * side), p_start.y, p_start.z);
	}
	if (is_finger_bone(name)) {
		const int parent = p_skeleton->get_bone_parent(p_bone);
		if (parent >= 0) {
			return p_start + (p_start - p_skeleton->get_bone_global_rest(parent).origin) * (real_t)0.65;
		}
	}
	return p_start;
}

std::vector<Segment> influence_segments(Skeleton3D *p_skeleton, const AABB &p_bounds) {
	std::vector<Segment> segments;
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		const Vector3 start = p_skeleton->get_bone_global_rest(bone).origin;
		segments.push_back({ bone, p_skeleton->get_bone_name(bone), start, segment_end(p_skeleton, bone, start, p_bounds) });
	}
	return segments;
}

Ref<Skin> build_skin(Skeleton3D *p_skeleton) {
	Ref<Skin> skin;
	skin.instantiate();
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		skin->add_named_bind(p_skeleton->get_bone_name(bone), p_skeleton->get_bone_global_rest(bone).affine_inverse());
	}
	return skin;
}

Ref<ArrayMesh> weighted_mesh(const Ref<Mesh> &p_source, const Transform3D &p_baked, const AABB &p_bounds, Skeleton3D *p_skeleton, CandidateFunction p_candidates) {
	Ref<ArrayMesh> result;
	result.instantiate();
	const std::vector<Segment> segments = influence_segments(p_skeleton, p_bounds);
	Mesh *source = p_source.ptr();
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		if (vertices.is_empty()) {
			continue;
		}
		PackedVector3Array baked;
		baked.resize(vertices.size());
		PackedInt32Array bones;
		PackedFloat32Array weights;
		bones.resize(vertices.size() * 4);
		weights.resize(vertices.size() * 4);
		bones.fill(0);
		weights.fill(0.0f);
		std::vector<Weights> candidates;
		candidates.reserve(vertices.size());
		for (int64_t v = 0; v < vertices.size(); v++) {
			const Vector3 vertex = p_baked.xform(vertices[v]);
			baked.set(v, vertex);
			candidates.push_back(p_candidates(vertex, p_bounds, segments));
		}
		const int primitive = source->call("surface_get_primitive_type", surface);
		candidates = smooth_weights(std::move(candidates), vertex_adjacency((int)vertices.size(), arrays[Mesh::ARRAY_INDEX], primitive));
		for (int64_t v = 0; v < vertices.size(); v++) {
			const Weights influences = pruned(candidates[v], MAX_VERTEX_INFLUENCES);
			for (size_t i = 0; i < influences.size(); i++) {
				bones.set(v * 4 + i, influences[i].first);
				weights.set(v * 4 + i, (float)influences[i].second);
			}
		}
		arrays[Mesh::ARRAY_VERTEX] = baked;
		arrays[Mesh::ARRAY_BONES] = bones;
		arrays[Mesh::ARRAY_WEIGHTS] = weights;
		if (arrays[Mesh::ARRAY_NORMAL].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
			PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
			for (int64_t n = 0; n < normals.size(); n++) {
				normals.set(n, p_baked.basis.xform(normals[n]).normalized());
			}
			arrays[Mesh::ARRAY_NORMAL] = normals;
		}
		result->add_surface_from_arrays((Mesh::PrimitiveType)primitive, arrays);
		result->surface_set_material(result->get_surface_count() - 1, source->surface_get_material(surface));
		result->surface_set_name(result->get_surface_count() - 1, source->call("surface_get_name", surface));
	}
	return result->get_surface_count() > 0 ? result : Ref<ArrayMesh>();
}

Transform3D transform_relative_to(Node3D *p_node, Node3D *p_ancestor) {
	Transform3D result = p_node->get_transform();
	for (Node *parent = p_node->get_parent(); parent != nullptr && parent != p_ancestor; parent = parent->get_parent()) {
		if (Node3D *spatial = Object::cast_to<Node3D>(parent)) {
			result = spatial->get_transform() * result;
		}
	}
	return result;
}

// The source scene and its meshes; the caller frees the root. An empty Dictionary means success.
Dictionary load_source(const String &p_path, Source &r_source) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	if (scene.is_null()) {
		return failure("Character source is not an imported 3D scene");
	}
	Node *instance = scene->instantiate();
	r_source.root = Object::cast_to<Node3D>(instance);
	if (r_source.root == nullptr) {
		return failure("Character source has no Node3D root");
	}
	const TypedArray<Node> found = r_source.root->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < found.size(); i++) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)found[i]);
		if (mesh->get_mesh().is_valid()) {
			r_source.meshes.push_back(mesh);
		}
	}
	if (r_source.meshes.empty()) {
		memdelete(r_source.root);
		return failure("Character source contains no mesh surfaces");
	}
	return Dictionary();
}

// The meshes' combined bounds in the source root's space, and every vertex.
bool baked_geometry(const Source &p_source, AABB &r_bounds, PackedVector3Array &r_vertices) {
	bool any = false;
	for (MeshInstance3D *instance : p_source.meshes) {
		const Transform3D relative = transform_relative_to(instance, p_source.root);
		const AABB transformed = relative.xform(instance->get_aabb());
		r_bounds = any ? r_bounds.merge(transformed) : transformed;
		any = true;
		const Ref<Mesh> mesh = instance->get_mesh();
		for (int surface = 0; surface < mesh->get_surface_count(); surface++) {
			const Array arrays = mesh->surface_get_arrays(surface);
			const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			for (int64_t i = 0; i < vertices.size(); i++) {
				r_vertices.push_back(relative.xform(vertices[i]));
			}
		}
	}
	return any;
}

struct Limits {
	bool valid = false;
	Vector3 low, high;
};

Limits cross_section(const PackedVector3Array &p_vertices, int p_axis, double p_coordinate, double p_radius, double p_minimum_y, double p_side, double p_center_x, double p_x_limit) {
	Limits out;
	out.low = Vector3(INFINITY, INFINITY, INFINITY);
	out.high = Vector3(-INFINITY, -INFINITY, -INFINITY);
	int count = 0;
	const Vector3 *vertices = p_vertices.ptr();
	for (int64_t i = 0; i < p_vertices.size(); i++) {
		const Vector3 &vertex = vertices[i];
		if (std::abs((double)vertex[p_axis] - p_coordinate) > p_radius || vertex.y < p_minimum_y) {
			continue;
		}
		if (p_side != 0.0 && ((double)vertex.x - p_center_x) * p_side < 0.0) {
			continue;
		}
		if (std::abs((double)vertex.x - p_center_x) > p_x_limit) {
			continue;
		}
		out.low = out.low.min(vertex);
		out.high = out.high.max(vertex);
		count++;
	}
	out.valid = count >= 4;
	return out;
}

Vector3 fit_arm_joint(const Vector3 &p_initial, const AABB &p_bounds, const PackedVector3Array &p_vertices) {
	const double x_radius = MAX((double)p_bounds.size.x * 0.025, (double)p_bounds.size.y * 0.008);
	const double minimum_y = (double)p_bounds.position.y + (double)p_bounds.size.y * 0.55;
	const Limits limits = cross_section(p_vertices, 0, p_initial.x, x_radius, minimum_y, 0.0, 0.0, INFINITY);
	if (!limits.valid) {
		return p_initial;
	}
	return Vector3(p_initial.x, (real_t)(((double)limits.low.y + (double)limits.high.y) * 0.5), (real_t)(((double)limits.low.z + (double)limits.high.z) * 0.5));
}

// A leg joint (p_leg) or a trunk joint: the middle of the slice at its height.
Vector3 fit_level_joint(const Vector3 &p_initial, const AABB &p_bounds, const PackedVector3Array &p_vertices, bool p_leg) {
	const double y_radius = MAX((double)p_bounds.size.y * 0.018, (double)p_bounds.size.x * 0.008);
	const double center_x = p_bounds.get_center().x;
	const double side = p_leg ? (p_initial.x >= p_bounds.get_center().x ? 1.0 : -1.0) : 0.0;
	const double limit = (double)p_bounds.size.x * (p_leg ? 0.28 : 0.14);
	const Limits limits = cross_section(p_vertices, 1, p_initial.y, y_radius, -INFINITY, side, center_x, limit);
	if (!limits.valid) {
		return p_initial;
	}
	return Vector3((real_t)(((double)limits.low.x + (double)limits.high.x) * 0.5), p_initial.y, (real_t)(((double)limits.low.z + (double)limits.high.z) * 0.5));
}

Vector3 fit_joint(const String &p_name, const Vector3 &p_initial, const AABB &p_bounds, const PackedVector3Array &p_vertices) {
	if (p_vertices.is_empty()) {
		return p_initial;
	}
	if (p_name.begins_with("Left") || p_name.begins_with("Right")) {
		if (p_name.contains("Shoulder") || p_name.contains("Arm") || p_name.contains("Hand")) {
			return fit_arm_joint(p_initial, p_bounds, p_vertices);
		}
		return fit_level_joint(p_initial, p_bounds, p_vertices, true);
	}
	return fit_level_joint(p_initial, p_bounds, p_vertices, false);
}

Vector3 fit_finger_joint(const String &p_name, const Vector3 &p_hand, const AABB &p_bounds, const PackedVector3Array &p_vertices) {
	const double side = p_name.begins_with("Left") ? 1.0 : -1.0;
	const double hand_tip_x = (double)p_bounds.get_center().x + (double)p_bounds.size.x * 0.5 * side;
	const double hand_length = std::abs(hand_tip_x - (double)p_hand.x);
	const double reach_y = (double)p_bounds.size.y * 0.075, reach_z = (double)p_bounds.size.z * 0.42;
	Vector3 low(INFINITY, INFINITY, INFINITY), high(-INFINITY, -INFINITY, -INFINITY);
	Vector3 tip_sum;
	int count = 0, tips = 0;
	for (int64_t i = 0; i < p_vertices.size(); i++) {
		const Vector3 vertex = p_vertices[i];
		const double along = ((double)vertex.x - (double)p_hand.x) * side;
		if (along > hand_length * 1.1 || std::abs((double)vertex.y - (double)p_hand.y) > reach_y || std::abs((double)vertex.z - (double)p_hand.z) > reach_z) {
			continue;
		}
		if (along >= -hand_length * 0.08) {
			low = low.min(vertex);
			high = high.max(vertex);
			count++;
		}
		if (along >= hand_length * 0.72) {
			tip_sum += vertex;
			tips++;
		}
	}
	if (count < 12) {
		return p_hand.lerp(Vector3((real_t)hand_tip_x, p_hand.y, p_hand.z), (real_t)0.75);
	}
	const int spread_axis = (double)high.y - (double)low.y > (double)high.z - (double)low.z ? 1 : 2;
	const double spread_center = ((double)low[spread_axis] + (double)high[spread_axis]) * 0.5;
	const double spread_radius = ((double)high[spread_axis] - (double)low[spread_axis]) * 0.42;
	Vector3 tip((real_t)hand_tip_x, (real_t)(((double)low.y + (double)high.y) * 0.5), (real_t)(((double)low.z + (double)high.z) * 0.5));
	if (tips >= 4) {
		const Vector3 detected = tip_sum / (real_t)tips;
		tip.y = detected.y;
		tip.z = detected.z;
	}
	const double lanes[5] = { -0.82, 0.68, 0.23, -0.2, -0.64 };
	const double lengths[5] = { 0.56, 0.9, 1.0, 0.92, 0.76 };
	int finger = -1;
	for (int f = 0; f < 5; f++) {
		if (p_name.contains(FINGERS[f])) {
			finger = f;
			break;
		}
	}
	const double lane = finger < 0 ? 0.0 : lanes[finger];
	const double length_scale = finger < 0 ? 0.85 : lengths[finger];
	const double joint = (double)p_name.right(1).to_int();
	const double along_amount = 0.38 + 0.58 * length_scale * (joint / 4.0);
	Vector3 point = p_hand.lerp(tip, (real_t)along_amount);
	point[spread_axis] = (real_t)(spread_center + lane * spread_radius);
	if (finger == 0) {
		const int thickness_axis = spread_axis == 1 ? 2 : 1;
		point[thickness_axis] = (real_t)Math::lerp((double)low[thickness_axis], (double)high[thickness_axis], 0.25);
	}
	return point;
}

Vector3 fit_toe_joint(const Vector3 &p_foot, double p_side, const AABB &p_bounds, const PackedVector3Array &p_vertices) {
	Vector3 low(INFINITY, INFINITY, INFINITY), high(-INFINITY, -INFINITY, -INFINITY);
	int count = 0;
	for (int64_t i = 0; i < p_vertices.size(); i++) {
		const Vector3 vertex = p_vertices[i];
		if (vertex.y > (double)p_bounds.position.y + (double)p_bounds.size.y * 0.13) {
			continue;
		}
		if (((double)vertex.x - (double)p_bounds.get_center().x) * p_side < 0.0 || std::abs((double)vertex.x - (double)p_foot.x) > (double)p_bounds.size.x * 0.12) {
			continue;
		}
		low = low.min(vertex);
		high = high.max(vertex);
		count++;
	}
	if (count < 8) {
		return Vector3(p_foot.x, (real_t)((double)p_bounds.position.y + (double)p_bounds.size.y * 0.02), (real_t)((double)p_bounds.get_center().z + (double)p_bounds.size.z * 0.36));
	}
	double front = high.z;
	if (std::abs((double)low.z - (double)p_foot.z) > std::abs((double)high.z - (double)p_foot.z)) {
		front = low.z;
	}
	return Vector3((real_t)(((double)low.x + (double)high.x) * 0.5), (real_t)Math::lerp((double)low.y, (double)high.y, 0.35), (real_t)Math::lerp((double)p_foot.z, front, 0.82));
}

struct Slice {
	double height = 0.0, center_gap = 0.0, half_width = 0.0;
};

bool slice_profile(double p_height, const AABB &p_bounds, const PackedVector3Array &p_vertices, Slice &r_slice) {
	const double coordinate = (double)p_bounds.position.y + (double)p_bounds.size.y * p_height;
	const double radius = (double)p_bounds.size.y * 0.015;
	const double center_x = p_bounds.get_center().x;
	std::vector<double> distances;
	for (int64_t i = 0; i < p_vertices.size(); i++) {
		if (std::abs((double)p_vertices[i].y - coordinate) <= radius) {
			distances.push_back(std::abs((double)p_vertices[i].x - center_x));
		}
	}
	if (distances.size() < 16 || p_bounds.size.x <= 0.0001) {
		return false;
	}
	std::sort(distances.begin(), distances.end());
	r_slice.height = p_height;
	r_slice.center_gap = distances[(size_t)(distances.size() * 0.05)] / (double)p_bounds.size.x;
	r_slice.half_width = distances[(size_t)(distances.size() * 0.9)] / (double)p_bounds.size.x;
	return true;
}

// Where the crotch and the waist are, from the silhouette, blended with a humanoid prior.
Dictionary pelvis_landmarks(const AABB &p_bounds, const PackedVector3Array &p_vertices) {
	std::vector<Slice> profiles;
	for (double height = PELVIS_PROFILE_START; height <= PELVIS_PROFILE_END + 0.0001; height += PELVIS_PROFILE_STEP) {
		Slice slice;
		if (slice_profile(height, p_bounds, p_vertices, slice)) {
			profiles.push_back(slice);
		}
	}
	double crotch = -1.0;
	for (const Slice &profile : profiles) {
		if (profile.height > 0.5) {
			break;
		}
		if (profile.center_gap <= 0.005) {
			crotch = profile.height;
			break;
		}
	}
	double waist = -1.0, narrowest = INFINITY;
	const double waist_start = MAX(crotch + 0.08, 0.5);
	for (const Slice &profile : profiles) {
		if (profile.height >= waist_start && profile.half_width < narrowest) {
			narrowest = profile.half_width;
			waist = profile.height;
		}
	}
	const bool valid = crotch >= 0.38 && crotch <= 0.5 && waist >= 0.54 && waist <= 0.68 && waist - crotch >= 0.08 && waist - crotch <= 0.25;
	const double detected = valid ? CLAMP((crotch + waist) * 0.5, 0.48, 0.55) : DEFAULT_PELVIS_HEIGHT;
	Dictionary out;
	out["pelvis_height"] = Math::lerp(DEFAULT_PELVIS_HEIGHT, detected, 0.5);
	out["crotch_height"] = crotch;
	out["waist_height"] = waist;
	out["detection_valid"] = valid;
	out["confidence"] = valid ? "geometry" : "fallback";
	return out;
}

std::vector<Definition> bone_definitions() {
	std::vector<Definition> out = {
		{ "Hips", "", Vector3(0.0, 0.37, 0.0) },
		{ "Spine", "Hips", Vector3(0.0, 0.46, 0.0) },
		{ "Spine1", "Spine", Vector3(0.0, 0.58, 0.0) },
		{ "Spine2", "Spine1", Vector3(0.0, 0.70, 0.0) },
		{ "Neck", "Spine2", Vector3(0.0, 0.80, 0.0) },
		{ "Head", "Neck", Vector3(0.0, 0.92, 0.0) },
		{ "HeadTop", "Head", Vector3(0.0, 0.985, 0.0) },
	};
	for (const char *side_name : { "Left", "Right" }) {
		const String side = side_name;
		const double sign = side == "Left" ? 1.0 : -1.0;
		auto add = [&](const char *p_bone, const String &p_parent, double x, double y, double z) {
			out.push_back({ side + String(p_bone), p_parent, Vector3((real_t)(sign * x), (real_t)y, (real_t)z) });
		};
		add("Shoulder", "Spine2", 0.28, 0.76, 0.0);
		add("Arm", side + String("Shoulder"), 0.36, 0.76, 0.0);
		add("ForeArm", side + String("Arm"), 0.63, 0.73, 0.0);
		add("Hand", side + String("ForeArm"), 0.88, 0.71, 0.0);
		add("UpLeg", "Hips", 0.16, 0.37, 0.0);
		add("Leg", side + String("UpLeg"), 0.16, 0.20, 0.0);
		add("Foot", side + String("Leg"), 0.16, 0.04, 0.0);
		add("ToeBase", side + String("Foot"), 0.16, 0.02, 0.36);
		for (const char *finger : FINGERS) {
			String parent = side + String("Hand");
			for (int joint = 1; joint < 5; joint++) {
				const String role = vformat("%sHand%s%d", side, finger, joint);
				out.push_back({ role, parent, Vector3((real_t)(sign * (0.90 + joint * 0.018)), (real_t)0.71, 0.0) });
				parent = role;
			}
		}
	}
	return out;
}

void build_skeleton(Skeleton3D *p_skeleton, const AABB &p_bounds, const Dictionary &p_saved, const PackedVector3Array &p_vertices, const Dictionary &p_landmarks) {
	const double half_width = (double)p_bounds.size.x * 0.5;
	const double initial_y = (double)p_bounds.position.y + (double)p_bounds.size.y * 0.76;
	const double center_x = p_bounds.get_center().x, center_z = p_bounds.get_center().z;
	const Vector3 left = fit_arm_joint(Vector3((real_t)(center_x + half_width * 0.28), (real_t)initial_y, (real_t)center_z), p_bounds, p_vertices);
	const Vector3 right = fit_arm_joint(Vector3((real_t)(center_x - half_width * 0.28), (real_t)initial_y, (real_t)center_z), p_bounds, p_vertices);
	const double shoulder_height = ((double)left.y + (double)right.y) * 0.5;
	const double pelvis_y = (double)p_bounds.position.y + (double)p_bounds.size.y * (double)p_landmarks.get("pelvis_height", DEFAULT_PELVIS_HEIGHT);
	Dictionary placed; // bone name -> model-space point
	for (const Definition &definition : bone_definitions()) {
		const String name = definition.name;
		Vector3 point((real_t)(center_x + (double)definition.point.x * half_width), (real_t)((double)p_bounds.position.y + (double)definition.point.y * (double)p_bounds.size.y),
				(real_t)(center_z + (double)definition.point.z * (double)p_bounds.size.z));
		if (name == "Hips" || name.ends_with("UpLeg")) {
			point.y = (real_t)pelvis_y;
		} else if (name == "Spine") {
			point.y = (real_t)Math::lerp(pelvis_y, shoulder_height, 0.25);
		} else if (name == "Spine1") {
			point.y = (real_t)Math::lerp(pelvis_y, shoulder_height, 0.58);
		} else if (name == "Spine2") {
			point.y = (real_t)shoulder_height;
		}
		const String side = name.begins_with("Left") ? "Left" : "Right";
		if (is_finger_bone(name)) {
			point = fit_finger_joint(name, placed[side + String("Hand")], p_bounds, p_vertices);
		} else if (name.ends_with("ToeBase")) {
			point = fit_toe_joint(placed[side + String("Foot")], side == "Left" ? 1.0 : -1.0, p_bounds, p_vertices);
		} else {
			point = fit_joint(name, point, p_bounds, p_vertices);
		}
		if (p_saved.has(name)) {
			const Variant saved = p_saved[name];
			if (saved.get_type() == Variant::VECTOR3) {
				point = saved;
			} else {
				const Array values = saved;
				point = Vector3(values[0], values[1], values[2]);
			}
		}
		const int bone = p_skeleton->get_bone_count();
		p_skeleton->add_bone(name);
		if (!definition.parent.is_empty()) {
			p_skeleton->set_bone_parent(bone, p_skeleton->find_bone(definition.parent));
			p_skeleton->set_bone_rest(bone, Transform3D(Basis(), point - (Vector3)placed[definition.parent]));
		} else {
			p_skeleton->set_bone_rest(bone, Transform3D(Basis(), point));
		}
		placed[name] = point;
	}
}

// Weights every source mesh against the skeleton, binds them to one Skin and saves the scene. Frees p_output, not the source.
Dictionary finish_and_save(Node3D *p_output, Skeleton3D *p_skeleton, const Source &p_source, const AABB &p_bounds, const String &p_path, CandidateFunction p_candidates) {
	const Ref<Skin> skin = build_skin(p_skeleton);
	for (MeshInstance3D *source : p_source.meshes) {
		const Transform3D baked = transform_relative_to(source, p_source.root);
		MeshInstance3D *rigged = memnew(MeshInstance3D);
		rigged->set_name(source->get_name());
		const Ref<ArrayMesh> mesh = weighted_mesh(source->get_mesh(), baked, p_bounds, p_skeleton, p_candidates);
		rigged->set_mesh(mesh);
		if (mesh.is_null()) {
			memdelete(rigged);
			memdelete(p_output);
			return failure("A mesh surface could not be converted to a weighted ArrayMesh");
		}
		p_output->add_child(rigged);
		rigged->set_owner(p_output);
		rigged->set_skin(skin);
		rigged->set_skeleton_path(rigged->get_path_to(p_skeleton));
	}
	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	p_output->add_child(player);
	player->set_owner(p_output);
	Ref<PackedScene> packed;
	packed.instantiate();
	const Error pack_error = packed->pack(p_output);
	if (pack_error != OK) {
		memdelete(p_output);
		return failure(vformat("Could not pack generated rig: %s", UtilityFunctions::error_string(pack_error)));
	}
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(p_path.get_base_dir()));
	Dictionary mapping, positions;
	const int bone_count = p_skeleton->get_bone_count();
	for (int bone = 0; bone < bone_count; bone++) {
		const String name = p_skeleton->get_bone_name(bone);
		mapping[name] = name;
		const Vector3 at = p_skeleton->get_bone_global_rest(bone).origin;
		positions[name] = Array::make(at.x, at.y, at.z);
	}
	const Error save_error = ResourceSaver::get_singleton()->save(packed, p_path, ResourceSaver::FLAG_BUNDLE_RESOURCES);
	memdelete(p_output);
	if (save_error != OK) {
		return failure(vformat("Could not save generated rig: %s", UtilityFunctions::error_string(save_error)));
	}
	Dictionary out;
	out["ok"] = true;
	out["path"] = p_path;
	out["humanoid_map"] = mapping;
	out["joint_positions"] = positions;
	out["bone_count"] = bone_count;
	return out;
}

Node3D *output_root(const String &p_source_path) {
	Node3D *root = memnew(Node3D);
	root->set_name(p_source_path.get_file().get_basename().to_pascal_case() + String("Rigged"));
	return root;
}

} // namespace

void CharacterEditorAutorigger::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("generate", "source_path", "output_path", "joint_positions"), &CharacterEditorAutorigger::generate, DEFVAL(Dictionary()));
	ClassDB::bind_static_method(cls, D_METHOD("generate_from_skeleton", "skeleton", "source_path", "output_path"), &CharacterEditorAutorigger::generate_from_skeleton);
	ClassDB::bind_static_method(cls, D_METHOD("default_pelvis_height"), &CharacterEditorAutorigger::default_pelvis_height);
}

double CharacterEditorAutorigger::default_pelvis_height() {
	return DEFAULT_PELVIS_HEIGHT;
}

Dictionary CharacterEditorAutorigger::generate(const String &p_source_path, const String &p_output_path, const Dictionary &p_joint_positions) {
	Source source;
	const Dictionary error = load_source(p_source_path, source);
	if (!error.is_empty()) {
		return error;
	}
	AABB bounds;
	PackedVector3Array vertices;
	if (!baked_geometry(source, bounds, vertices)) {
		memdelete(source.root);
		Dictionary out;
		out["ok"] = false;
		return out;
	}
	if (bounds.size.y <= 0.001 || bounds.size.x <= 0.001) {
		memdelete(source.root);
		return failure("Character bounds are too small to infer a humanoid rig");
	}
	if (bounds.size.x < (double)bounds.size.y * 0.45) {
		memdelete(source.root);
		return failure("Automatic rigging expects a neutral T/A pose with visible arm span");
	}
	Node3D *output = output_root(p_source_path);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skeleton3D");
	output->add_child(skeleton);
	skeleton->set_owner(output);
	const Dictionary landmarks = pelvis_landmarks(bounds, vertices);
	build_skeleton(skeleton, bounds, p_joint_positions, vertices, landmarks);
	Dictionary result = finish_and_save(output, skeleton, source, bounds, p_output_path, humanoid_candidates);
	memdelete(source.root);
	if ((bool)result["ok"]) {
		result["landmarks"] = landmarks;
	}
	return result;
}

// Weights and saves a skeleton the caller built (the Rig tab's manual bones). It is copied, so the live one on screen is not disturbed.
Dictionary CharacterEditorAutorigger::generate_from_skeleton(Skeleton3D *p_skeleton, const String &p_source_path, const String &p_output_path) {
	ERR_FAIL_NULL_V(p_skeleton, failure("No bones have been placed yet"));
	if (p_skeleton->get_bone_count() == 0) {
		return failure("No bones have been placed yet");
	}
	Source source;
	const Dictionary error = load_source(p_source_path, source);
	if (!error.is_empty()) {
		return error;
	}
	AABB bounds;
	PackedVector3Array vertices;
	if (!baked_geometry(source, bounds, vertices)) {
		memdelete(source.root);
		Dictionary out;
		out["ok"] = false;
		return out;
	}
	Node3D *output = output_root(p_source_path);
	Skeleton3D *copy = memnew(Skeleton3D);
	copy->set_name("Skeleton3D");
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		copy->add_bone(p_skeleton->get_bone_name(bone));
		copy->set_bone_rest(bone, p_skeleton->get_bone_rest(bone));
	}
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		copy->set_bone_parent(bone, p_skeleton->get_bone_parent(bone));
	}
	output->add_child(copy);
	copy->set_owner(output);
	const Dictionary result = finish_and_save(output, copy, source, bounds, p_output_path, generic_candidates);
	memdelete(source.root);
	return result;
}

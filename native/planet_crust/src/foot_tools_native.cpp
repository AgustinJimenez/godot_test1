// The foot placement helpers and the body region mask.
#include "foot_tools_native.h"

#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/physics_shape_query_parameters3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <vector>

using namespace godot;

namespace {

const double BOUNDARY_EPSILON_M = 0.000002;
const double PROBE_RADIUS = 0.05;
const double CANDIDATE_TOLERANCE = 0.01;
const double NECK_EXEMPT_WEIGHT = 0.15;

const char *HIDDEN_BONES[] = { "pelvis", "spine_01", "spine_02", "spine_03", "clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "thigh_l", "thigh_r",
	"calf_l", "calf_r", "foot_l", "foot_r", "ball_l", "ball_r" };
const char *HAND_BONES[] = { "RightHand", "LeftHand", "thumb_01_l", "thumb_01_r", "thumb_02_l", "thumb_02_r", "thumb_03_l", "thumb_03_r", "index_01_l", "index_01_r", "index_02_l",
	"index_02_r", "index_03_l", "index_03_r", "mid_01_l", "mid_01_r", "mid_02_l", "mid_02_r", "mid_03_l", "mid_03_r", "ring_01_l", "ring_01_r", "ring_02_l", "ring_02_r", "ring_03_l",
	"ring_03_r", "pinky_01_l", "pinky_01_r", "pinky_02_l", "pinky_02_r", "pinky_03_l", "pinky_03_r" };

template <size_t N>
bool listed(const char *(&p_names)[N], const String &p_name) {
	for (const char *name : p_names) {
		if (p_name == String(name)) {
			return true;
		}
	}
	return false;
}

} // namespace

// ── clearance ──

void FootClearanceResult::_bind_methods() {
#define FIELD(NAME, VT)                                                                   \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &FootClearanceResult::get_##NAME);        \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &FootClearanceResult::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(Variant::VT, #NAME), "set_" #NAME, "get_" #NAME);
	FIELD(available, BOOL)
	FIELD(reason, STRING)
	FIELD(sample_count, INT)
	FIELD(penetrating_points, INT)
	FIELD(outside_footprint_points, INT)
	FIELD(boundary_points, INT)
	FIELD(min_top_clearance_m, FLOAT)
	FIELD(max_penetration_m, FLOAT)
	FIELD(worst_point_index, INT)
	FIELD(surface_normal, VECTOR3)
	FIELD(deepest_point_exit, VECTOR3)
	FIELD(point_depths_m, PACKED_FLOAT32_ARRAY)
	FIELD(point_boundary, PACKED_BYTE_ARRAY)
#undef FIELD
}

void FootClearanceEvaluator::_bind_methods() {
	ClassDB::bind_static_method("FootClearanceEvaluator", D_METHOD("evaluate_box", "points_world", "box_to_world", "box_size", "tolerance_m"), &FootClearanceEvaluator::evaluate_box, DEFVAL(0.001));
}

Ref<FootClearanceResult> FootClearanceEvaluator::evaluate_box(const PackedVector3Array &p_points, const Transform3D &p_box, const Vector3 &p_size, double p_tolerance) {
	Ref<FootClearanceResult> result;
	result.instantiate();
	if (p_points.is_empty()) {
		result->reason = "no_samples";
		return result;
	}
	if (!p_box.is_finite() || !p_size.is_finite() || !std::isfinite(p_tolerance) || p_tolerance < 0.0 || MIN((double)p_size.x, MIN((double)p_size.y, (double)p_size.z)) <= 0.0) {
		result->reason = "invalid_geometry";
		return result;
	}
	Vector3 axes[3] = { p_box.basis.get_column(0), p_box.basis.get_column(1), p_box.basis.get_column(2) };
	Vector3 half = p_size * 0.5f;
	for (int axis = 0; axis < 3; axis++) {
		const double length = axes[axis].length();
		if (length <= 0.000001) {
			result->reason = "degenerate_box";
			return result;
		}
		half[axis] = (real_t)((double)half[axis] * length);
		axes[axis] /= (real_t)length;
	}
	if (std::abs((double)axes[0].dot(axes[1])) > 0.00001 || std::abs((double)axes[0].dot(axes[2])) > 0.00001 || std::abs((double)axes[1].dot(axes[2])) > 0.00001) {
		result->reason = "unsupported_sheared_box";
		return result;
	}
	for (int64_t i = 0; i < p_points.size(); i++) {
		if (!p_points[i].is_finite()) {
			result->reason = "invalid_sample";
			return result;
		}
	}
	result->available = true;
	result->reason = "measured_box";
	result->sample_count = p_points.size();
	result->point_depths_m.resize(p_points.size());
	result->point_depths_m.fill(0.0f);
	result->point_boundary.resize(p_points.size());
	result->point_boundary.fill(0);
	result->surface_normal = axes[1];
	for (int64_t index = 0; index < p_points.size(); index++) {
		const Vector3 relative = p_points[index] - p_box.origin;
		const Vector3 projected(relative.dot(axes[0]), relative.dot(axes[1]), relative.dot(axes[2]));
		const Vector3 face = projected.abs() - half;
		const bool in_footprint = face.x <= 0.0f && face.z <= 0.0f;
		if (!in_footprint) {
			result->outside_footprint_points += 1;
		} else if (projected.y > -half.y) {
			result->min_top_clearance_m = MIN(result->min_top_clearance_m, (double)projected.y - (double)half.y);
		}
		// signed distance to the closed solid, not to its infinite top plane
		const double outside = face.max(Vector3()).length();
		const double inside = MIN(MAX((double)face.x, MAX((double)face.y, (double)face.z)), 0.0);
		const double signed_distance = outside + inside;
		// within a few micrometres the surface side is numerically ambiguous: reported
		if (std::abs(signed_distance) <= BOUNDARY_EPSILON_M || std::abs((double)projected.y - (double)half.y + p_tolerance) <= BOUNDARY_EPSILON_M) {
			result->boundary_points += 1;
			result->point_boundary.set(index, 1);
		}
		// the top face's tolerance; shallow end / side entry still counts, and depth is to the nearest exit
		if (signed_distance >= 0.0 || (double)projected.y - (double)half.y >= -p_tolerance) {
			continue;
		}
		result->penetrating_points += 1;
		result->point_depths_m.set(index, (float)-signed_distance);
		if (-signed_distance > result->max_penetration_m) {
			result->max_penetration_m = -signed_distance;
			result->worst_point_index = index;
			const int exit_axis = face.max_axis_index();
			const double direction = projected[exit_axis] >= 0.0f ? 1.0 : -1.0;
			result->deepest_point_exit = axes[exit_axis] * (real_t)direction * (real_t)-signed_distance;
		}
	}
	return result;
}

// ── skin samples ──

void FootClearanceSkinSamples::_bind_methods() {
	ClassDB::bind_method(D_METHOD("append_surface", "vertices", "bones", "weights", "selected"), &FootClearanceSkinSamples::append_surface);
	ClassDB::bind_method(D_METHOD("sample", "transforms", "fallback"), &FootClearanceSkinSamples::sample);
}

bool FootClearanceSkinSamples::append_surface(const PackedVector3Array &p_vertices, const PackedInt32Array &p_bones, const PackedFloat32Array &p_weights, const PackedInt32Array &p_selected) {
	if (p_vertices.is_empty() || p_bones.size() != p_weights.size() || p_bones.size() % p_vertices.size() != 0) {
		return false;
	}
	for (int64_t i = 0; i < p_selected.size(); i++) {
		if (p_selected[i] < 0 || p_selected[i] >= p_vertices.size()) {
			return false;
		}
	}
	const int64_t stride = p_bones.size() / p_vertices.size();
	for (int64_t i = 0; i < p_selected.size(); i++) {
		const int64_t index = p_selected[i];
		vertices.push_back(p_vertices[index]);
		for (int64_t influence = 0; influence < stride; influence++) {
			const int64_t slot = index * stride + influence;
			if (p_weights[slot] > 0.0f && p_bones[slot] >= 0) {
				binds.push_back(p_bones[slot]);
				weights.push_back(p_weights[slot]);
			}
		}
		offsets.push_back(binds.size());
	}
	return true;
}

PackedVector3Array FootClearanceSkinSamples::sample(const TypedArray<Transform3D> &p_transforms, const Transform3D &p_fallback) const {
	PackedVector3Array points;
	points.resize(vertices.size());
	for (int64_t index = 0; index < vertices.size(); index++) {
		Vector3 point;
		double total = 0.0;
		for (int64_t slot = offsets[index]; slot < offsets[index + 1]; slot++) {
			const int64_t bind = binds[slot];
			if (bind >= p_transforms.size()) {
				continue;
			}
			const double weight = weights[slot];
			point += ((Transform3D)p_transforms[bind]).xform(vertices[index]) * (real_t)weight;
			total += weight;
		}
		points.set(index, total > 0.0 ? point / (real_t)total : p_fallback.xform(vertices[index]));
	}
	return points;
}

// ── live penetration ──

void FootIkLivePenetrationMonitor::_bind_methods() {
	ClassDB::bind_static_method("FootIkLivePenetrationMonitor", D_METHOD("check", "space", "points", "collision_mask"), &FootIkLivePenetrationMonitor::check);
}

Dictionary FootIkLivePenetrationMonitor::check(PhysicsDirectSpaceState3D *p_space, const PackedVector3Array &p_points, int64_t p_mask) {
	Dictionary worst;
	worst["penetrating"] = false;
	worst["depth_m"] = 0.0;
	worst["point"] = Vector3();
	worst["exit"] = Vector3();
	for (int64_t i = 0; i < p_points.size(); i++) {
		const Vector3 point = p_points[i];
		Ref<PhysicsShapeQueryParameters3D> query;
		query.instantiate();
		Ref<SphereShape3D> probe;
		probe.instantiate();
		probe->set_radius(PROBE_RADIUS);
		query->set_shape(probe);
		query->set_transform(Transform3D(Basis(), point));
		query->set_collision_mask(p_mask);
		query->set_collide_with_areas(false);
		const TypedArray<Dictionary> hits = p_space->intersect_shape(query, 4);
		for (int64_t h = 0; h < hits.size(); h++) {
			StaticBody3D *body = Object::cast_to<StaticBody3D>((Object *)((Dictionary)hits[h]).get("collider", Variant()));
			if (body == nullptr) {
				continue;
			}
			for (int c = 0; c < body->get_child_count(); c++) {
				CollisionShape3D *child = Object::cast_to<CollisionShape3D>(body->get_child(c));
				if (child == nullptr) {
					continue;
				}
				const Ref<BoxShape3D> box = child->get_shape();
				if (box.is_null()) {
					continue;
				}
				PackedVector3Array one;
				one.push_back(point);
				const Ref<FootClearanceResult> result = FootClearanceEvaluator::evaluate_box(one, child->get_global_transform(), box->get_size());
				if (result->available && result->max_penetration_m > (double)worst["depth_m"]) {
					worst = Dictionary();
					worst["penetrating"] = true;
					worst["depth_m"] = result->max_penetration_m;
					worst["point"] = point;
					worst["exit"] = result->deepest_point_exit;
				}
			}
		}
	}
	return worst;
}

// ── step arc, target hold, landing confirmation ──

void FootStepArc::_bind_methods() {
	ClassDB::bind_method(D_METHOD("reset"), &FootStepArc::reset);
	ClassDB::bind_method(D_METHOD("reset_side", "side"), &FootStepArc::reset_side);
	ClassDB::bind_method(D_METHOD("lift", "space", "side", "pos", "target", "peak", "collision_mask", "exclude"), &FootStepArc::lift);
}

double FootStepArc::lift(PhysicsDirectSpaceState3D *p_space, const StringName &p_side, const Vector3 &p_position, const Vector3 &p_target, double p_peak, int64_t p_mask, const Array &p_exclude) {
	if (p_peak <= 0.0) {
		return 0.0;
	}
	Dictionary side = state.get(p_side, Dictionary());
	if (!((Vector3)side.get("target", Vector3(INFINITY, INFINITY, INFINITY))).is_equal_approx(p_target)) {
		side = Dictionary();
		side["origin"] = p_position;
		side["target"] = p_target;
		state[p_side] = side;
	}
	const Vector3 origin = side["origin"];
	const double total = Vector2(origin.x, origin.z).distance_to(Vector2(p_target.x, p_target.z));
	if (total < 0.001) {
		return 0.0;
	}
	const double remaining = Vector2(p_position.x, p_position.z).distance_to(Vector2(p_target.x, p_target.z));
	const double t = CLAMP(1.0 - remaining / total, 0.0, 1.0);
	const double raw = std::sin(Math_PI * t) * p_peak;
	if (raw <= 0.0) {
		return 0.0;
	}
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_position, p_position + Vector3(0, 1, 0) * (real_t)raw);
	query->set_collision_mask(p_mask);
	query->set_collide_with_areas(false);
	query->set_exclude(TypedArray<RID>(p_exclude));
	const Dictionary hit = p_space->intersect_ray(query);
	if (hit.is_empty()) {
		return raw;
	}
	return p_position.distance_to(hit["position"]);
}

void FootTargetMotion::_bind_methods() {
	ClassDB::bind_static_method("FootTargetMotion", D_METHOD("hold_short_of_collision", "space", "previous", "intended", "mask", "exclude"), &FootTargetMotion::hold_short_of_collision);
}

Vector3 FootTargetMotion::hold_short_of_collision(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_previous, const Vector3 &p_intended, int64_t p_mask, const Array &p_exclude) {
	const double HOLD_PROBE_UP = 0.05;
	const double HOLD_MARGIN = 0.03;
	const double distance = Vector2(p_previous.x, p_previous.z).distance_to(Vector2(p_intended.x, p_intended.z));
	if (distance < 0.001) {
		return p_intended;
	}
	const double probe_y = MAX((double)p_previous.y, (double)p_intended.y) + HOLD_PROBE_UP;
	const Vector3 from(p_previous.x, (real_t)probe_y, p_previous.z);
	const Vector3 to(p_intended.x, (real_t)probe_y, p_intended.z);
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from, to);
	query->set_collision_mask(p_mask);
	query->set_collide_with_areas(false);
	query->set_exclude(TypedArray<RID>(p_exclude));
	const Dictionary hit = p_space->intersect_ray(query);
	if (hit.is_empty()) {
		return p_intended;
	}
	const double hit_distance = from.distance_to(hit["position"]);
	if (hit_distance >= distance - HOLD_MARGIN) {
		return p_intended;
	}
	const double safe = MAX(0.0, hit_distance - HOLD_MARGIN) / distance;
	return p_previous.lerp(p_intended, (real_t)safe);
}

void LandingUpperConfirmTracker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("reset"), &LandingUpperConfirmTracker::reset);
	ClassDB::bind_method(D_METHOD("reset_side", "side"), &LandingUpperConfirmTracker::reset_side);
	ClassDB::bind_method(D_METHOD("confirm", "side", "raw_surface", "hold_frames"), &LandingUpperConfirmTracker::confirm);
}

void LandingUpperConfirmTracker::reset() {
	frames.clear();
	candidates.clear();
}

void LandingUpperConfirmTracker::reset_side(const StringName &p_side) {
	frames.erase(p_side);
	candidates.erase(p_side);
}

bool LandingUpperConfirmTracker::confirm(const StringName &p_side, const Vector3 &p_surface, int64_t p_hold_frames) {
	int64_t count = frames.get(p_side, 0);
	Vector3 candidate = count == 0 ? p_surface : (Vector3)candidates.get(p_side, p_surface);
	if (p_surface.distance_to(candidate) > CANDIDATE_TOLERANCE) {
		count = 0;
		candidate = p_surface;
	}
	candidates[p_side] = candidate;
	count += 1;
	frames[p_side] = count;
	if (count >= p_hold_frames) {
		reset_side(p_side);
		return true;
	}
	return false;
}

// ── body region mask ──

void BodyRegionMask::_bind_methods() {
	ClassDB::bind_static_method("BodyRegionMask", D_METHOD("apply", "body_mesh", "outfit_root"), &BodyRegionMask::apply);
	ClassDB::bind_static_method("BodyRegionMask", D_METHOD("outfit_supplies_hand_bridge", "outfit_root"), &BodyRegionMask::outfit_supplies_hand_bridge);
}

bool BodyRegionMask::outfit_supplies_hand_bridge(Node3D *p_outfit) {
	const TypedArray<Node> meshes = p_outfit->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < meshes.size(); i++) {
		const Ref<Mesh> mesh = Object::cast_to<MeshInstance3D>((Object *)meshes[i])->get_mesh();
		for (int surface = 0; surface < mesh->get_surface_count(); surface++) {
			const Ref<Material> material = mesh->surface_get_material(surface);
			if (material.is_null()) {
				continue;
			}
			const String name = material->get_name().to_lower();
			if (name.contains("regular_male") || name.contains("regular_female")) {
				return true;
			}
		}
	}
	return false;
}

Ref<ArrayMesh> BodyRegionMask::apply(MeshInstance3D *p_body, Node3D *p_outfit) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_body->get_node_or_null(p_body->get_skeleton_path()));
	const Ref<ArrayMesh> source = p_body->get_mesh();
	if (skeleton == nullptr || p_body->get_skin().is_null() || source.is_null() || source->get_surface_count() == 0) {
		return source;
	}
	Array arrays = source->surface_get_arrays(0);
	if (arrays.is_empty()) {
		return source;
	}
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];

	// hidden: the vertices whose strongest bone the outfit covers
	const bool hide_hands = outfit_supplies_hand_bridge(p_outfit);
	const int64_t count = vertices.size();
	int64_t influences = count > 0 && !bones.is_empty() ? bones.size() / count : 1;
	if (influences == 0) {
		influences = 1;
	}
	std::vector<uint8_t> hidden(count, 0);
	for (int64_t vertex = 0; vertex < count; vertex++) {
		double best = -1.0;
		String name;
		for (int64_t i = 0; i < influences; i++) {
			const int64_t at = vertex * influences + i;
			if (at >= bones.size()) {
				continue;
			}
			const double weight = weights[at];
			if (weight <= best) {
				continue;
			}
			const int64_t bone = bones[at];
			if (bone < 0 || bone >= skeleton->get_bone_count()) {
				continue;
			}
			best = weight;
			name = skeleton->get_bone_name(bone);
		}
		if (name.is_empty()) {
			continue;
		}
		if (name.to_lower() == "neck_01" || name.to_lower() == "head") {
			double exempt = 0.0;
			for (int64_t i = 0; i < influences; i++) {
				const int64_t at = vertex * influences + i;
				if (at >= bones.size() || bones[at] < 0 || bones[at] >= skeleton->get_bone_count()) {
					continue;
				}
				const String bone = skeleton->get_bone_name(bones[at]);
				if (bone == "neck_01" || bone == "Head") {
					exempt += weights[at];
				}
			}
			if (exempt >= NECK_EXEMPT_WEIGHT) {
				continue;
			}
		}
		if (listed(HIDDEN_BONES, name) || (hide_hands && listed(HAND_BONES, name))) {
			hidden[vertex] = 1;
		}
	}
	// a triangle goes only when all three of its vertices are hidden
	PackedInt32Array kept;
	if (indices.is_empty()) {
		kept = indices;
	} else {
		for (int64_t t = 0; t < indices.size() / 3; t++) {
			const int32_t a = indices[t * 3], b = indices[t * 3 + 1], c = indices[t * 3 + 2];
			if (hidden[a] && hidden[b] && hidden[c]) {
				continue;
			}
			kept.push_back(a);
			kept.push_back(b);
			kept.push_back(c);
		}
	}
	const TypedArray<Array> blend_shapes = source->surface_get_blend_shape_arrays(0);
	Ref<ArrayMesh> result;
	result.instantiate();
	for (int i = 0; i < blend_shapes.size(); i++) {
		result->add_blend_shape(source->get_blend_shape_name(i));
	}
	result->set_blend_shape_mode(source->get_blend_shape_mode());
	Array rebuilt = arrays.duplicate(true);
	rebuilt[Mesh::ARRAY_INDEX] = kept;
	result->add_surface_from_arrays(source->surface_get_primitive_type(0), rebuilt, blend_shapes, Dictionary(), source->surface_get_format(0));
	result->surface_set_material(0, source->surface_get_material(0));
	result->surface_set_name(0, source->surface_get_name(0));
	return result;
}

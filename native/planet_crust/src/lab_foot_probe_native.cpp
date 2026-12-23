#include "lab_foot_probe_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <limits>

using namespace godot;

namespace {
const double INF_V = std::numeric_limits<double>::infinity();
const double NAN_V = std::numeric_limits<double>::quiet_NaN();
const double TOE_TIP_MARGIN = 0.06;
const double TIP_CLIP_TOLERANCE = 0.01, TIP_FLOAT_TOLERANCE = 0.06;
const double HEEL_OVERHANG_DROP = 0.07;
const double TOUCH_BELOW = 0.015, TOUCH_ABOVE = 0.022;

StringName side_name(int p_index) {
	return StringName(p_index == 0 ? "left" : "right");
}
} // namespace

void LabFootProbe::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "player", "v2", "trace_path", "max_lines", "run_id", "mode"), &LabFootProbe::setup);
	ClassDB::bind_method(D_METHOD("capture"), &LabFootProbe::capture);
	ClassDB::bind_method(D_METHOD("build_markers"), &LabFootProbe::build_markers);
	ClassDB::bind_method(D_METHOD("has_markers"), &LabFootProbe::has_markers);
	ClassDB::bind_method(D_METHOD("update_markers"), &LabFootProbe::update_markers);
	ClassDB::bind_method(D_METHOD("pub", "bone"), &LabFootProbe::pub);
	ClassDB::bind_method(D_METHOD("surface_above", "point"), &LabFootProbe::surface_above);
	ClassDB::bind_method(D_METHOD("tip_point", "side"), &LabFootProbe::tip_point);
	ClassDB::bind_method(D_METHOD("heel_point", "side"), &LabFootProbe::heel_point);
	ClassDB::bind_method(D_METHOD("heel_clearance", "side"), &LabFootProbe::heel_clearance);
	ClassDB::bind_method(D_METHOD("overhangs", "side", "point_surface"), &LabFootProbe::overhangs);
	ClassDB::bind_method(D_METHOD("tip_state", "side"), &LabFootProbe::tip_state);
	ClassDB::bind_method(D_METHOD("rel", "side", "key", "raw"), &LabFootProbe::rel);
	ClassDB::bind_method(D_METHOD("edge_points", "side"), &LabFootProbe::edge_points);
	ClassDB::bind_method(D_METHOD("edge_clearance", "point"), &LabFootProbe::edge_clearance);
	ClassDB::bind_method(D_METHOD("mesh_clearance", "side"), &LabFootProbe::mesh_clearance);
	ClassDB::bind_method(D_METHOD("mid_ray_distance", "side"), &LabFootProbe::mid_ray_distance);
	ClassDB::bind_method(D_METHOD("set_replaying", "value"), &LabFootProbe::set_replaying);
	ClassDB::bind_method(D_METHOD("get_replaying"), &LabFootProbe::get_replaying);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "replaying"), "set_replaying", "get_replaying");
	ClassDB::bind_method(D_METHOD("set_step_log", "value"), &LabFootProbe::set_step_log);
	ClassDB::bind_method(D_METHOD("get_step_log"), &LabFootProbe::get_step_log);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "step_log"), "set_step_log", "get_step_log");
	ClassDB::bind_method(D_METHOD("get_sole_lines"), &LabFootProbe::get_sole_lines);
	ClassDB::bind_method(D_METHOD("get_sole_line_material"), &LabFootProbe::get_sole_line_material);
	ClassDB::bind_method(D_METHOD("get_tip_material_touch"), &LabFootProbe::get_tip_material_touch);
	ClassDB::bind_method(D_METHOD("get_tip_material_air"), &LabFootProbe::get_tip_material_air);
	ClassDB::bind_method(D_METHOD("get_side_material"), &LabFootProbe::get_side_material);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sole_lines"), "", "get_sole_lines");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sole_line_material"), "", "get_sole_line_material");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tip_material_touch"), "", "get_tip_material_touch");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tip_material_air"), "", "get_tip_material_air");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "side_material"), "", "get_side_material");
}

void LabFootProbe::setup(Object *p_player, Object *p_v2, const String &p_trace_path, int p_max_lines, const String &p_run_id, const String &p_mode) {
	player = Object::cast_to<Node3D>(p_player);
	v2 = p_v2;
	trace_path = p_trace_path;
	max_lines = p_max_lines;
	run_id = p_run_id;
	mode = p_mode;
	lines.clear();
	captured = 0;
}

// ---------------------------------------------------------------------------------------------------------
// reading the player and the IK

Skeleton3D *LabFootProbe::skeleton() const {
	return player == nullptr ? nullptr : Object::cast_to<Skeleton3D>((Object *)player->get("skeleton"));
}

Variant LabFootProbe::dget(const char *p_property, const StringName &p_side, const Variant &p_default) const {
	const Dictionary values = v2->get(p_property);
	return values.get(p_side, p_default);
}

Dictionary LabFootProbe::leg_of(const StringName &p_side) const {
	return v2 == nullptr ? Dictionary() : (Dictionary)dget("_legs", p_side, Dictionary());
}

Object *LabFootProbe::sole_of(const StringName &p_side) const {
	return v2 == nullptr ? nullptr : (Object *)dget("_sole", p_side, Variant());
}

double LabFootProbe::ankle_height() const {
	return v2->get("ankle_height");
}

uint32_t LabFootProbe::ground_mask() const {
	return (uint32_t)(int64_t)v2->get("ground_mask");
}

// A ray against the ground, the player's own body left out. Empty when nothing is hit.
Dictionary LabFootProbe::ray(const Vector3 &p_from, const Vector3 &p_to) const {
	Ref<World3D> world = get_world_3d();
	PhysicsDirectSpaceState3D *space = world.is_valid() ? world->get_direct_space_state() : nullptr;
	CollisionObject3D *body = Object::cast_to<CollisionObject3D>(player);
	if (space == nullptr || body == nullptr) {
		return Dictionary();
	}
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_from, p_to, ground_mask());
	TypedArray<RID> exclude;
	exclude.push_back(body->get_rid());
	query->set_exclude(exclude);
	return space->intersect_ray(query);
}

// World transform of a bone as published by the modifier at the end of its last pass. While the tuning lab shows a recording the skeleton holds the
// recorded pose and the IK's live one is of the last live tick: the skeleton is read then.
Transform3D LabFootProbe::pub(int p_bone) const {
	if (!replaying) {
		const Dictionary final_pose = v2->get("final_pose");
		if (final_pose.has(p_bone)) {
			return final_pose[p_bone];
		}
	}
	Skeleton3D *skel = skeleton();
	return skel->get_global_transform() * skel->get_bone_global_pose(p_bone);
}

double LabFootProbe::surface_above(const Vector3 &p_point) const {
	const Vector3 top(p_point.x, (real_t)(player->get_global_position().y + 1.0), p_point.z);
	const Dictionary hit = ray(top, p_point - Vector3(0, 1, 0));
	return hit.is_empty() ? NAN_V : (double)((Vector3)hit["position"]).y;
}

// ---------------------------------------------------------------------------------------------------------
// the shoe

// The toe tip in world space: toe bone + TOE_TIP_MARGIN forward.
Vector3 LabFootProbe::tip_point(const StringName &p_side) const {
	const Dictionary leg = leg_of(p_side);
	const Transform3D foot = pub((int)leg["foot"]);
	const Transform3D toe = pub((int)leg["toe"]);
	return toe.origin + (toe.origin - foot.origin).normalized() * (real_t)TOE_TIP_MARGIN;
}

// The mesh-measured rearmost sole point, raised so a flat foot has heel and tip spheres level.
Vector3 LabFootProbe::heel_point(const StringName &p_side) const {
	const Dictionary leg = leg_of(p_side);
	return pub((int)leg["foot"]).xform((Vector3)leg["heel_local"]) + Vector3(0, 1, 0) * (real_t)0.015;
}

bool LabFootProbe::overhangs(const StringName &p_side, double p_point_surface) const {
	const Dictionary leg = leg_of(p_side);
	const double foot_surface = surface_above(pub((int)leg["foot"]).origin);
	return !std::isnan(foot_surface) && p_point_surface < foot_surface - HEEL_OVERHANG_DROP;
}

// Heel height above the real surface under it (null when there is none; a heel hanging over an edge is an overhang, not a float).
Variant LabFootProbe::heel_clearance(const StringName &p_side) const {
	const Vector3 heel = heel_point(p_side);
	const double surface = surface_above(heel);
	if (std::isnan(surface) || overhangs(p_side, surface)) {
		return Variant();
	}
	return (double)heel.y - surface;
}

// A foot meant to be down (ankle near the surface); a swing foot's tip is never graded.
bool LabFootProbe::grounded(const StringName &p_side, double p_surface_under_tip) const {
	const Dictionary leg = leg_of(p_side);
	const Transform3D foot = pub((int)leg["foot"]);
	double surface_here = surface_above(foot.origin);
	if (std::isnan(surface_here)) {
		surface_here = p_surface_under_tip;
	}
	const double expected_y = surface_here + ankle_height();
	const Variant animated = dget("debug_animated_ankle", p_side, Vector2());
	const double animated_y = animated.get_type() == Variant::VECTOR3 ? (double)((Vector3)animated).y : (double)((Vector2)animated).y;
	return std::abs((double)foot.origin.y - expected_y) <= 0.05 || std::abs(animated_y - expected_y) <= 0.05;
}

// The tip sphere against the real surface under it: point, clearance, whether meant to be down.
Dictionary LabFootProbe::tip_state(const StringName &p_side) const {
	Dictionary out;
	out["point"] = Vector3();
	out["surface"] = Variant();
	out["clearance"] = Variant();
	out["grounded"] = false;
	out["event"] = String();
	if (leg_of(p_side).is_empty()) {
		return out;
	}
	const Vector3 tip = tip_point(p_side);
	out["point"] = tip;
	const double surface = surface_above(tip);
	if (std::isnan(surface)) {
		return out;
	}
	out["surface"] = surface;
	if (overhangs(p_side, surface)) {
		return out; // the toe hangs over an edge (ramp end, tread edge): not a float
	}
	const double clearance = (double)tip.y - surface;
	out["clearance"] = clearance;
	const bool down = grounded(p_side, surface);
	out["grounded"] = down;
	if (down) {
		if (clearance < -TIP_CLIP_TOLERANCE) {
			out["event"] = "TIP_CLIP";
		} else if (clearance > TIP_FLOAT_TOLERANCE) {
			out["event"] = "TIP_FLOAT";
		}
	}
	return out;
}

// The sole's two side edges around the ball of the foot (between 35% and 85% of the heel-to-tip length): the sole-level mesh vertices farthest to each side.
Array LabFootProbe::edge_points(const StringName &p_side) const {
	const Vector3 tip = tip_point(p_side);
	Array fallback = Array::make(tip, tip);
	Object *sole = sole_of(p_side);
	if (sole == nullptr) {
		return fallback;
	}
	// (the sole's vertices at rest, within 1.2 cm of the lowest, carried by the PUBLISHED foot pose: the same pose the tip and heel spheres use)
	Skeleton3D *skel = skeleton();
	const PackedVector3Array rest_points = sole->call("points", skel, false);
	const int foot_bone = (int)leg_of(p_side)["foot"];
	const Transform3D carry = pub(foot_bone) * skel->get_bone_global_rest(foot_bone).affine_inverse();
	double rest_low = INF_V;
	for (const Vector3 &point : rest_points) {
		rest_low = std::min(rest_low, (double)point.y);
	}
	PackedVector3Array level;
	for (const Vector3 &point : rest_points) {
		if ((double)point.y <= rest_low + 0.012) {
			level.push_back(carry.xform(point));
		}
	}
	const Vector3 heel = heel_point(p_side);
	Vector3 forward = tip - heel;
	forward.y = 0.0;
	const double length = forward.length();
	if (level.is_empty() || length < 0.05) {
		return fallback;
	}
	forward /= (real_t)length;
	const Vector3 lateral = Vector3(0, 1, 0).cross(forward);
	Vector3 best_left = tip, best_right = tip;
	double most_left = INF_V, most_right = -INF_V;
	for (const Vector3 &point : level) {
		const double along = (double)(point - heel).dot(forward) / length;
		if (along < 0.35 || along > 0.85) {
			continue;
		}
		const double across = (point - heel).dot(lateral);
		if (across < most_left) {
			most_left = across;
			best_left = point;
		}
		if (across > most_right) {
			most_right = across;
			best_right = point;
		}
	}
	return Array::make(best_left, best_right);
}

// A side-edge point's height above the real surface under it (NAN when there is none).
double LabFootProbe::edge_clearance(const Vector3 &p_point) const {
	const double surface = surface_above(p_point);
	return std::isnan(surface) ? NAN_V : (double)p_point.y - surface;
}

// The lowest real shoe vertex over the surface under it (NAN without a sole; negative = in the surface). About 400 of the sole's rest vertices, the part
// ahead of the toe bone carried by the PUBLISHED toe pose and the rest by the published foot pose.
double LabFootProbe::mesh_clearance(const StringName &p_side) const {
	Object *sole = sole_of(p_side);
	if (sole == nullptr) {
		return NAN_V;
	}
	Skeleton3D *skel = skeleton();
	const PackedVector3Array rest_points = sole->call("points", skel, false);
	if (rest_points.is_empty()) {
		return NAN_V;
	}
	const Dictionary leg = leg_of(p_side);
	const int foot_bone = (int)leg["foot"], toe_bone = (int)leg["toe"];
	const Transform3D foot_carry = pub(foot_bone) * skel->get_bone_global_rest(foot_bone).affine_inverse();
	const Transform3D toe_carry = pub(toe_bone) * skel->get_bone_global_rest(toe_bone).affine_inverse();
	const Vector3 toe_rest = skel->get_bone_global_rest(toe_bone).origin;
	Vector3 forward = toe_rest - skel->get_bone_global_rest(foot_bone).origin;
	forward.y = 0.0;
	forward = forward.normalized();
	const int64_t stride = std::max<int64_t>(rest_points.size() / 400, 1);
	double lowest = NAN_V;
	for (int64_t index = 0; index < rest_points.size(); index += stride) {
		const Vector3 point = rest_points[index];
		const Vector3 world = ((point - toe_rest).dot(forward) > 0.0 ? toe_carry : foot_carry).xform(point);
		const double surface = surface_above(world);
		if (std::isnan(surface)) {
			continue;
		}
		double clearance = (double)world.y - surface;
		if (clearance < 0.0) {
			// Inside the surface under it. A vertex a millimetre past a riser's plane is under the whole TOP of the step above but only a millimetre into the
			// riser: the depth is the smaller of the way out upwards and the way out backwards.
			const Vector3 behind = world - forward * (real_t)0.15;
			const Dictionary hit = ray(behind, world);
			if (!hit.is_empty()) {
				clearance = std::max(clearance, -(0.15 - (double)behind.distance_to((Vector3)hit["position"])));
			}
		}
		if (std::isnan(lowest) || clearance < lowest) {
			lowest = clearance;
		}
	}
	return lowest;
}

// The lowest vertex of the posed shoe mesh, world space (NAN vector when there is no sole).
Vector3 LabFootProbe::sole_lowest_point(const StringName &p_side) const {
	Object *sole = sole_of(p_side);
	if (sole == nullptr) {
		return Vector3((real_t)NAN_V, (real_t)NAN_V, (real_t)NAN_V);
	}
	Skeleton3D *skel = skeleton();
	const PackedVector3Array rest_points = sole->call("points", skel, false);
	const int foot_bone = (int)leg_of(p_side)["foot"];
	const Transform3D carry = pub(foot_bone) * skel->get_bone_global_rest(foot_bone).affine_inverse();
	const Transform3D to_world = skel->get_global_transform();
	Vector3 lowest(0, (real_t)INF_V, 0);
	for (const Vector3 &point : rest_points) {
		const Vector3 world = to_world.xform(carry.xform(point));
		if (world.y < lowest.y) {
			lowest = world;
		}
	}
	return lowest;
}

// The lowest vertex of the posed shoe (foot AND toe bone, the live skeleton pose) as [y, height over the surface under it]. The height is read on about 400
// of the vertices (every n-th, as mesh_clearance) plus the lowest one: a saved character's sole has ~9000, and a ray for each ran the lab at 20 fps.
Array LabFootProbe::sole_lowest_live(const StringName &p_side) const {
	Object *sole = sole_of(p_side);
	if (sole == nullptr) {
		return Array::make(NAN_V, NAN_V);
	}
	Skeleton3D *skel = skeleton();
	const PackedVector3Array live = sole->call("points", skel, true);
	const Transform3D to_world = skel->get_global_transform();
	Vector3 lowest(0, (real_t)INF_V, 0);
	double clearance = INF_V;
	const auto measure = [&](const Vector3 &p_world) {
		const double surface = surface_above(p_world + Vector3(0, 1, 0) * (real_t)0.05);
		if (!std::isnan(surface)) {
			clearance = std::min(clearance, (double)p_world.y - surface);
		}
	};
	const int64_t stride = std::max<int64_t>(live.size() / 400, 1);
	for (int64_t index = 0; index < live.size(); ++index) {
		const Vector3 world = to_world.xform(live[index]);
		if (world.y < lowest.y) {
			lowest = world;
		}
		if (index % stride == 0) {
			measure(world);
		}
	}
	if (stride > 1 && !live.is_empty()) {
		measure(lowest);
	}
	return Array::make((double)lowest.y, clearance);
}

// Worst clearance along the WHOLE sole line (heel -> tip, 9 samples), ignoring samples over a lower surface.
Variant LabFootProbe::sole_line_min(const StringName &p_side) const {
	if (leg_of(p_side).is_empty()) {
		return Variant();
	}
	const Vector3 heel = heel_point(p_side), tip = tip_point(p_side);
	Variant worst;
	for (int i = 0; i < 9; ++i) {
		const Vector3 p = heel.lerp(tip, (real_t)(i / 8.0));
		const double surface = surface_above(p);
		if (std::isnan(surface) || overhangs(p_side, surface)) {
			continue;
		}
		const double c = (double)p.y - surface;
		if (worst.get_type() == Variant::NIL || c < (double)worst) {
			worst = c;
		}
	}
	return worst;
}

// The share of the sole (9 samples heel to tip) that has a surface within 3.5 cm under it.
double LabFootProbe::sole_supported(const StringName &p_side) const {
	if (leg_of(p_side).is_empty()) {
		return 1.0;
	}
	const Vector3 heel = heel_point(p_side), tip = tip_point(p_side);
	int held = 0;
	for (int i = 0; i < 9; ++i) {
		const Vector3 p = heel.lerp(tip, (real_t)(i / 8.0));
		const double surface = surface_above(p);
		if (!std::isnan(surface) && (double)p.y - surface < 0.035) {
			++held;
		}
	}
	return held / 9.0;
}

// How far the toe tip is inside a WALL (a riser): a horizontal ray from 15 cm behind the tip, 1 cm above the sole, to the tip.
double LabFootProbe::toe_wall_depth(const StringName &p_side) const {
	if (leg_of(p_side).is_empty()) {
		return 0.0;
	}
	const Vector3 tip = tip_point(p_side), heel = heel_point(p_side);
	const Vector3 flat(tip.x - heel.x, 0, tip.z - heel.z);
	if (flat.length_squared() < 0.0001) {
		return 0.0;
	}
	const Vector3 start = tip - flat.normalized() * (real_t)0.15 + Vector3(0, 1, 0) * (real_t)0.01;
	const Vector3 end = tip + Vector3(0, 1, 0) * (real_t)0.01;
	const Dictionary hit = ray(start, end);
	return hit.is_empty() ? 0.0 : (double)end.distance_to((Vector3)hit["position"]);
}

// Free distance from the toe tip to the wall ahead (a horizontal ray 1 cm above the sole, 0.30 m long); 9 when nothing is there.
double LabFootProbe::toe_gap_ahead(const StringName &p_side) const {
	if (leg_of(p_side).is_empty()) {
		return 9.0;
	}
	const Vector3 tip = tip_point(p_side), heel = heel_point(p_side);
	const Vector3 flat(tip.x - heel.x, 0, tip.z - heel.z);
	if (flat.length_squared() < 0.0001) {
		return 9.0;
	}
	const Vector3 start = tip + Vector3(0, 1, 0) * (real_t)0.01;
	const Dictionary hit = ray(start, start + flat.normalized() * (real_t)0.30);
	return hit.is_empty() ? 9.0 : (double)start.distance_to((Vector3)hit["position"]);
}

// Ray from the middle of the sole along the sole's normal (down), as {origin, end, distance, hit}.
Dictionary LabFootProbe::mid_sole_ray(const StringName &p_side, const Vector3 &p_heel, const Vector3 &p_tip) const {
	Vector3 origin = p_heel.lerp(p_tip, 0.5);
	const Array edges = edge_points(p_side);
	const Vector3 along = (p_tip - p_heel).normalized();
	const Vector3 across = (Vector3)edges[1] - (Vector3)edges[0];
	Vector3 normal = along.cross(across);
	if (normal.length_squared() < 0.000001) {
		normal = Vector3(0, 1, 0);
	}
	normal = normal.normalized();
	if (normal.y < 0.0) {
		normal = -normal; // up out of the sole...
	}
	const Vector3 low = sole_lowest_point(p_side);
	if (!std::isnan((double)low.y)) {
		origin.y -= (real_t)std::max(0.0, (double)(origin.y - low.y)); // (the ray starts on the plane of the real sole)
	}
	const Vector3 direction = -normal; // ...so the ray points down through the sole
	Vector3 end = origin + direction * (real_t)0.30;
	double distance = 0.30;
	bool hit = false;
	const Dictionary result = ray(origin + normal * (real_t)0.01, end);
	if (!result.is_empty()) {
		end = result["position"];
		distance = origin.distance_to(end);
		hit = true;
	}
	Dictionary out;
	out["origin"] = origin;
	out["end"] = end;
	out["distance"] = distance;
	out["hit"] = hit;
	return out;
}

double LabFootProbe::mid_ray_distance(const StringName &p_side) const {
	return mid_ray.has(p_side) ? (double)((Dictionary)mid_ray[p_side])["distance"] : 0.3;
}

// ---------------------------------------------------------------------------------------------------------
// the markers

Ref<StandardMaterial3D> LabFootProbe::unshaded(const Color &p_color) const {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	return material;
}

MeshInstance3D *LabFootProbe::marker(const Ref<Mesh> &p_mesh) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_mesh);
	instance->set_as_top_level(true);
	add_child(instance);
	return instance;
}

// A sphere on each toe tip, heel and both sole edges, a heel-to-tip line per foot and a tag above the ankle.
void LabFootProbe::build_markers() {
	Ref<SphereMesh> mesh;
	mesh.instantiate();
	mesh->set_radius(0.0075);
	mesh->set_height(0.015);
	material_touch = unshaded(Color(0.0, 0.9, 0.2));
	material_air = unshaded(Color(1.0, 0.0, 0.0));
	for (int s = 0; s < 2; ++s) {
		const StringName side = side_name(s);
		toe_spheres[side] = marker(mesh);
		heel_spheres[side] = marker(mesh);
		Array edges;
		for (int e = 0; e < 2; ++e) {
			edges.push_back(marker(mesh));
		}
		edge_spheres[side] = edges;
	}
	sole_lines.instantiate();
	sole_line_material = unshaded(Color(1.0, 1.0, 1.0));
	side_material[side_name(0)] = unshaded(Color(0.15, 0.55, 1.0));
	side_material[side_name(1)] = unshaded(Color(1.0, 0.6, 0.05));
	Ref<SphereMesh> tag_mesh;
	tag_mesh.instantiate();
	tag_mesh->set_radius(0.03);
	tag_mesh->set_height(0.06);
	for (int s = 0; s < 2; ++s) {
		const StringName side = side_name(s);
		MeshInstance3D *tag = marker(tag_mesh);
		tag->set_material_override(side_material[side]);
		side_tags[side] = tag;
	}
	MeshInstance3D *lines_node = memnew(MeshInstance3D);
	lines_node->set_mesh(sole_lines);
	add_child(lines_node);
}

// What a marker reads when its foot stands flat on the floor (captured once per foot, while the real shoe bottom is within 3 mm of the surface under it).
void LabFootProbe::capture_marker_base(const StringName &p_side) {
	if (marker_base.has(p_side) || (double)dget("debug_plant_weight", p_side, 1.0) < 0.99 || ((Vector3)player->get("velocity")).length() > 0.25) {
		return;
	}
	const Vector3 low = sole_lowest_point(p_side);
	if (std::isnan((double)low.y)) {
		return;
	}
	const double under = surface_above(low + Vector3(0, 1, 0) * (real_t)0.02);
	if (std::isnan(under) || std::abs((double)low.y - under) > 0.003) {
		return;
	}
	const Vector3 tip = tip_point(p_side);
	const double tip_surface = surface_above(tip);
	const Variant heel = heel_clearance(p_side);
	const Array edges = edge_points(p_side);
	const double e0 = edge_clearance(edges[0]), e1 = edge_clearance(edges[1]);
	if (std::isnan(tip_surface) || heel.get_type() == Variant::NIL || std::isnan(e0) || std::isnan(e1)) {
		return;
	}
	Dictionary base;
	base["tip"] = (double)tip.y - tip_surface;
	base["heel"] = (double)heel;
	base["edge0"] = e0;
	base["edge1"] = e1;
	marker_base[p_side] = base;
}

// A marker's clearance with its standing-flat reference taken off (0 = resting on the surface).
double LabFootProbe::rel(const StringName &p_side, const String &p_key, double p_raw) const {
	const Dictionary base = marker_base.get(p_side, Dictionary());
	return p_raw - (double)base.get(p_key, 0.0);
}

// Green = the marker touches the real surface under it, red = floating above or sunk below it.
void LabFootProbe::update_markers() {
	if (v2 == nullptr) {
		return;
	}
	for (int s = 0; s < 2 && has_markers(); ++s) {
		const StringName side = side_name(s);
		if (leg_of(side).is_empty()) {
			continue;
		}
		capture_marker_base(side);
		MeshInstance3D *sphere = Object::cast_to<MeshInstance3D>((Object *)toe_spheres[side]);
		const Vector3 tip = tip_point(side);
		sphere->set_global_position(tip);
		const double surface = surface_above(tip);
		bool touching = false;
		if (!std::isnan(surface)) {
			const double gap = rel(side, "tip", (double)tip.y - surface);
			touching = overhangs(side, surface) || (gap >= -TOUCH_BELOW && gap <= TOUCH_ABOVE);
		}
		sphere->set_material_override(touching ? material_touch : material_air);
		MeshInstance3D *heel = Object::cast_to<MeshInstance3D>((Object *)heel_spheres[side]);
		heel->set_global_position(heel_point(side));
		const Variant clearance = heel_clearance(side);
		bool heel_touching = clearance.get_type() == Variant::NIL;
		if (!heel_touching) {
			const double gap = rel(side, "heel", clearance);
			heel_touching = gap >= -TOUCH_BELOW && gap <= TOUCH_ABOVE;
		}
		heel->set_material_override(heel_touching ? material_touch : material_air);
		const Array points = edge_points(side);
		const Array edges = edge_spheres[side];
		for (int i = 0; i < 2; ++i) {
			MeshInstance3D *edge = Object::cast_to<MeshInstance3D>((Object *)edges[i]);
			edge->set_global_position(points[i]);
			double gap = edge_clearance(points[i]);
			bool edge_touching = std::isnan(gap);
			if (!edge_touching) {
				gap = rel(side, i == 0 ? "edge0" : "edge1", gap);
				edge_touching = gap >= -TOUCH_BELOW && gap <= TOUCH_ABOVE;
			}
			edge->set_material_override(edge_touching ? material_touch : material_air);
		}
	}
	if (step_log && Engine::get_singleton()->get_physics_frames() % 6 == 0) {
		print_contacts();
	}
	update_sole_lines();
}

// One straight line per foot, heel sphere to tip sphere (a bend between them is a mismatch), and the mid-sole ray.
void LabFootProbe::update_sole_lines() {
	if (sole_lines.is_null()) {
		return;
	}
	sole_lines->clear_surfaces();
	for (int s = 0; s < 2; ++s) {
		const StringName side = side_name(s);
		sole_lines->surface_begin(Mesh::PRIMITIVE_LINES, side_material.get(side, sole_line_material));
		const Vector3 heel = Object::cast_to<Node3D>((Object *)heel_spheres[side])->get_global_position();
		const Vector3 tip = Object::cast_to<Node3D>((Object *)toe_spheres[side])->get_global_position();
		sole_lines->surface_add_vertex(heel);
		sole_lines->surface_add_vertex(tip);
		const Dictionary found = mid_sole_ray(side, heel, tip);
		mid_ray[side] = found;
		sole_lines->surface_end();
		draw_thick_ray(side, found);
		if (Node3D *tag = Object::cast_to<Node3D>((Object *)side_tags.get(side, Variant()))) {
			tag->set_global_position(heel.lerp(tip, 0.5) + Vector3(0, 1, 0) * (real_t)0.22);
		}
	}
}

// The mid-sole ray as a 2 cm thick bar in the foot's colour; hidden when the sole is pressed on the surface.
void LabFootProbe::draw_thick_ray(const StringName &p_side, const Dictionary &p_ray) {
	MeshInstance3D *bar = Object::cast_to<MeshInstance3D>((Object *)ray_bars.get(p_side, Variant()));
	if (bar == nullptr) {
		Ref<CylinderMesh> mesh;
		mesh.instantiate();
		mesh->set_top_radius(0.01);
		mesh->set_bottom_radius(0.01);
		mesh->set_height(1.0);
		mesh->set_radial_segments(8);
		bar = marker(mesh);
		bar->set_material_override(side_material[p_side]);
		ray_bars[p_side] = bar;
	}
	const Vector3 origin = p_ray["origin"], end = p_ray["end"];
	const double length = origin.distance_to(end);
	if (length < 0.005) {
		bar->set_visible(false);
		return;
	}
	bar->set_visible(true);
	const Vector3 up_axis = (end - origin).normalized();
	const Vector3 helper = std::abs((double)up_axis.dot(Vector3(1, 0, 0))) < 0.9 ? Vector3(1, 0, 0) : Vector3(0, 0, -1);
	const Vector3 x_axis = helper.cross(up_axis).normalized();
	const Vector3 z_axis = x_axis.cross(up_axis).normalized();
	bar->set_global_transform(Transform3D(Basis(x_axis, up_axis * (real_t)length, z_axis), origin.lerp(end, 0.5)));
}

// --log-steps: the state of both feet every 6 ticks.
void LabFootProbe::print_contacts() {
	PackedStringArray parts;
	for (int s = 0; s < 2 && has_markers(); ++s) { // (no feet without the markers, as the lab printed before)
		const StringName side = side_name(s);
		const Vector3 tip = tip_point(side);
		const double tip_surface = surface_above(tip);
		const Variant heel = heel_clearance(side);
		const Dictionary align = dget("debug_align", side, Dictionary());
		const Dictionary solve = dget("debug_solve", side, Dictionary());
		parts.push_back(vformat("%s st=%s/%s res=%.3f tip=%s heel=%s sole_off=%.0f/%s pw=%.2f", side, String(dget("debug_state", side, "")),
				String(dget("debug_skip_reason", side, "")), (double)solve.get("residual", -1.0),
				std::isnan(tip_surface) ? String("n/a") : vformat("%+.3f", (double)tip.y - tip_surface),
				heel.get_type() != Variant::NIL ? vformat("%+.3f", (double)heel) : String("n/a"), (double)align.get("after_deg", -1.0),
				String(align.get("reason", "")), (double)dget("debug_plant_weight", side, 1.0)));
	}
	Skeleton3D *skel = skeleton();
	Object *body = player->get("body");
	Object *anim = body->get("anim_player");
	const int hips = skel->find_bone(body->call("resolve_bone_name", StringName("Hips")));
	const double hips_y = skel->get_global_transform().xform(skel->get_bone_global_pose(hips).origin).y - player->get_global_position().y;
	const String clip = String(Object::cast_to<AnimationPlayer>(anim)->get_current_animation()).trim_prefix("moves/");
	UtilityFunctions::print(vformat("CONTACT t=%.2f clip=%s hips_above_root=%.2f root_y=%.2f pd=%.3f lag=%.3f %s",
			(double)Engine::get_singleton()->get_physics_frames() / (double)Engine::get_singleton()->get_physics_ticks_per_second(), clip, hips_y,
			(double)player->get_global_position().y, (double)v2->get("debug_pelvis_drop"), (double)v2->get("debug_body_lag"), String(" | ").join(parts)));
}

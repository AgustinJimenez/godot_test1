#include "climb_probe_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

// the numbers of climb_probe.gd (kept the same)
const double WALL_HEIGHTS[4] = { 2.5, 2.0, 1.5, 1.0 };
const double WALL_REACH = 0.75;
const double MIN_TOP = 1.4;
const double MAX_TOP = 3.2;
const double TOP_INSET = 0.12;
const double FLAT = 0.9;
const double SAME_TOP = 0.12;
const double EDGE_USUAL_REACH = 2.3;
const double NEXT_DEPTH = 0.08;
const double NEXT_HALF_WIDTH = 0.14;
const double NEXT_MIN_DISTANCE = 0.4;
const double NEXT_REACH_UP = 1.65;
const double NEXT_REACH_DOWN = 2.1;
const double NEXT_REACH_SIDE = 2.0;
const double NEXT_MIN_OFFSET = 0.3;
const double NEXT_FAN_ANGLE = 0.85;
const double NEXT_GRID_U = 0.08;
const double NEXT_GRID_V = 0.08;
const double NEXT_HAND_CLEAR = 0.3;

struct Cast {
	PhysicsDirectSpaceState3D *space = nullptr;
	Ref<PhysicsRayQueryParameters3D> query;

	Cast(const Ref<World3D> &p_world, int64_t p_mask, const TypedArray<RID> &p_exclude) {
		if (p_world.is_valid()) {
			space = p_world->get_direct_space_state();
		}
		query.instantiate();
		query->set_collision_mask((uint32_t)p_mask);
		query->set_exclude(p_exclude);
	}

	Dictionary ray(const Vector3 &p_from, const Vector3 &p_to) {
		if (space == nullptr) {
			return Dictionary();
		}
		query->set_from(p_from);
		query->set_to(p_to);
		return space->intersect_ray(query);
	}
};

Vector3 vec(const Dictionary &p_d, const char *p_key) { return (Vector3)p_d[p_key]; }

Dictionary ledge_of(const Vector3 &p_point, const Vector3 &p_normal, double p_top) {
	Dictionary d;
	d["point"] = p_point;
	d["normal"] = p_normal;
	d["top"] = p_top;
	return d;
}

Vector3 horizontal_unit(const Vector3 &p_n, bool &r_ok) {
	Vector3 h(p_n.x, 0.0, p_n.z);
	r_ok = h.length_squared() >= 0.25;
	return r_ok ? h.normalized() : h;
}

Dictionary top_of(Cast &c, const Vector3 &p_wall_at, const Vector3 &p_normal, double p_feet_y) {
	Vector3 above = p_wall_at - p_normal * TOP_INSET;
	above.y = (real_t)(p_feet_y + MAX_TOP + 0.3);
	Dictionary hit = c.ray(above, above - Vector3(0, 1, 0) * (real_t)(MAX_TOP - MIN_TOP + 0.6));
	if (hit.is_empty() || vec(hit, "normal").y < FLAT) {
		return Dictionary();
	}
	double rise = vec(hit, "position").y - p_feet_y;
	return (rise >= MIN_TOP && rise <= MAX_TOP) ? hit : Dictionary();
}

bool flat_at(Cast &c, const Vector3 &p_at, double p_top_y) {
	Vector3 from(p_at.x, (real_t)(p_top_y + 0.2), p_at.z);
	Dictionary hit = c.ray(from, from - Vector3(0, 1, 0) * (real_t)0.4);
	return !hit.is_empty() && vec(hit, "normal").y >= FLAT && std::fabs(vec(hit, "position").y - p_top_y) < 0.04;
}

Dictionary edge_at(Cast &c, const Vector3 &p_normal, const Vector3 &p_right, const Vector3 &p_spot) {
	Vector3 start = Vector3(p_spot.x, (real_t)(p_spot.y - 0.04), p_spot.z) + p_normal * (real_t)0.7;
	Dictionary face = c.ray(start, start - p_normal * (real_t)1.4);
	if (face.is_empty() || std::fabs(vec(face, "normal").y) > 0.3) {
		return Dictionary();
	}
	bool ok = false;
	Vector3 face_n = horizontal_unit(vec(face, "normal"), ok);
	if (!ok) {
		return Dictionary();
	}
	Vector3 at = vec(face, "position");
	Vector3 above = at - face_n * (real_t)0.05 + Vector3(0, 1, 0) * (real_t)0.32;
	Dictionary top = c.ray(above, above - Vector3(0, 1, 0) * (real_t)0.45);
	if (top.is_empty() || vec(top, "normal").y < FLAT) {
		return Dictionary();
	}
	double top_y = vec(top, "position").y;
	if (std::fabs(top_y - p_spot.y) > 0.2) {
		return Dictionary();
	}
	Vector3 lip(at.x, (real_t)top_y, at.z);
	Vector3 deep = lip - face_n * (real_t)NEXT_DEPTH;
	if (!flat_at(c, deep, top_y)) {
		return Dictionary();
	}
	for (int s = 0; s < 2; s++) {
		real_t side = s == 0 ? -1.0 : 1.0;
		Vector3 beside = deep + p_right * side * (real_t)NEXT_HALF_WIDTH;
		if (!flat_at(c, beside, top_y)) {
			return Dictionary();
		}
		Vector3 from = beside + face_n * (real_t)0.5 - Vector3(0, 1, 0) * (real_t)0.05;
		if (c.ray(from, from - face_n * (real_t)0.8).is_empty()) {
			return Dictionary();
		}
	}
	Vector3 hands_from = lip - face_n * (real_t)0.05 + Vector3(0, 1, 0) * (real_t)0.02;
	if (!c.ray(hands_from, hands_from + Vector3(0, 1, 0) * (real_t)NEXT_HAND_CLEAR).is_empty()) {
		return Dictionary();
	}
	return ledge_of(lip, face_n, top_y);
}

Dictionary find_edge(Cast &c, const Vector3 &p_feet, const Vector3 &p_forward) {
	Vector3 flat_forward(p_forward.x, 0.0, p_forward.z);
	if (flat_forward.length_squared() < 0.25) {
		return Dictionary();
	}
	flat_forward = flat_forward.normalized();
	Vector3 normal = -flat_forward;
	Vector3 right = (-normal).cross(Vector3(0, 1, 0)).normalized();
	std::vector<double> heights;
	for (double h = MIN_TOP; h <= MAX_TOP; h += 0.08) {
		heights.push_back(h);
	}
	std::stable_sort(heights.begin(), heights.end(), [](double a, double b) { return std::fabs(a - EDGE_USUAL_REACH) < std::fabs(b - EDGE_USUAL_REACH); });
	for (double height : heights) {
		Vector3 spot = p_feet + flat_forward * (real_t)0.45 + Vector3(0, 1, 0) * (real_t)height;
		Dictionary found = edge_at(c, normal, right, spot);
		if (!found.is_empty() && vec(found, "normal").dot(normal) > 0.7) {
			return found;
		}
	}
	return Dictionary();
}

double next_reach(const Vector2 &p_way, double p_scale) {
	if (p_way.y > 0.35) {
		return NEXT_REACH_UP * p_scale;
	}
	if (p_way.y < -0.35) {
		return NEXT_REACH_DOWN * p_scale;
	}
	return NEXT_REACH_SIDE * p_scale;
}

} // namespace

void ClimbProbeNative::_bind_methods() {
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find", "world", "feet", "forward", "mask", "exclude"), &ClimbProbeNative::find);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("follow", "world", "ledge", "point", "mask", "exclude"), &ClimbProbeNative::follow);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_below", "world", "feet", "forward", "mask", "exclude"), &ClimbProbeNative::find_below);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("ground_within", "world", "at", "distance", "mask", "exclude"), &ClimbProbeNative::ground_within);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_next", "world", "ledge", "direction", "mask", "exclude", "reach_scale"), &ClimbProbeNative::find_next, DEFVAL(1.0));
}

Dictionary ClimbProbeNative::find(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	for (double height : WALL_HEIGHTS) {
		Vector3 from = p_feet + Vector3(0, 1, 0) * (real_t)height;
		Dictionary wall = c.ray(from, from + p_forward * (real_t)WALL_REACH);
		if (wall.is_empty() || std::fabs(vec(wall, "normal").y) > 0.3) {
			continue;
		}
		bool ok = false;
		Vector3 normal = horizontal_unit(vec(wall, "normal"), ok);
		if (!ok) {
			continue;
		}
		Vector3 at = vec(wall, "position");
		Dictionary top = top_of(c, at, normal, p_feet.y);
		if (top.is_empty()) {
			continue;
		}
		double top_y = vec(top, "position").y;
		return ledge_of(Vector3(at.x, (real_t)top_y, at.z), normal, top_y);
	}
	return find_edge(c, p_feet, p_forward);
}

Dictionary ClimbProbeNative::follow(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector3 &p_point, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 normal = vec(p_ledge, "normal");
	double top_y = (double)p_ledge["top"];
	Vector3 from = Vector3(p_point.x, (real_t)(top_y - 0.25), p_point.z) + normal * (real_t)0.5;
	Dictionary wall = c.ray(from, from - normal * (real_t)1.0);
	if (wall.is_empty()) {
		return Dictionary();
	}
	Vector3 at = vec(wall, "position");
	Dictionary top = top_of(c, at, normal, top_y - 2.5);
	if (top.is_empty() || std::fabs(vec(top, "position").y - top_y) > SAME_TOP) {
		return Dictionary();
	}
	double ty = vec(top, "position").y;
	return ledge_of(Vector3(at.x, (real_t)ty, at.z), normal, ty);
}

Dictionary ClimbProbeNative::find_below(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 out = p_feet + p_forward * (real_t)0.8;
	if (!c.ray(out + Vector3(0, 1, 0) * (real_t)0.1, out - Vector3(0, 1, 0) * (real_t)0.4).is_empty()) {
		return Dictionary(); // ground still ahead
	}
	Vector3 from = out - Vector3(0, 1, 0) * (real_t)0.25;
	Dictionary wall = c.ray(from, from - p_forward * (real_t)1.2);
	if (wall.is_empty() || std::fabs(vec(wall, "normal").y) > 0.3) {
		return Dictionary();
	}
	bool ok = false;
	Vector3 normal = horizontal_unit(vec(wall, "normal"), ok);
	if (!ok) {
		return Dictionary();
	}
	Vector3 at = vec(wall, "position");
	return ledge_of(Vector3(at.x, p_feet.y, at.z), normal, p_feet.y);
}

bool ClimbProbeNative::ground_within(const Ref<World3D> &p_world, const Vector3 &p_at, double p_distance, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	return !c.ray(p_at + Vector3(0, 1, 0) * (real_t)0.1, p_at - Vector3(0, 1, 0) * (real_t)p_distance).is_empty();
}

Dictionary ClimbProbeNative::find_next(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_direction, int64_t p_mask, const TypedArray<RID> &p_exclude, double p_reach_scale) {
	if (p_direction.length_squared() < 0.01) {
		return Dictionary();
	}
	Cast c(p_world, p_mask, p_exclude);
	Vector3 normal = vec(p_ledge, "normal");
	Vector3 right = (-normal).cross(Vector3(0, 1, 0)).normalized();
	Vector3 point = vec(p_ledge, "point");
	Vector2 wanted = p_direction.normalized();
	struct Candidate {
		double cost, du, dv;
	};
	std::vector<Candidate> candidates;
	for (double du = -NEXT_REACH_SIDE * p_reach_scale; du <= NEXT_REACH_SIDE * p_reach_scale; du += NEXT_GRID_U) {
		for (double dv = -NEXT_REACH_DOWN * p_reach_scale; dv <= NEXT_REACH_UP * p_reach_scale; dv += NEXT_GRID_V) {
			Vector2 offset((real_t)du, (real_t)dv);
			double distance = offset.length();
			if (distance < NEXT_MIN_DISTANCE) {
				continue;
			}
			Vector2 way = offset / (real_t)distance;
			double angle = std::fabs((double)wanted.angle_to(way));
			if (angle > NEXT_FAN_ANGLE || distance > next_reach(way, p_reach_scale)) {
				continue;
			}
			if ((wanted.y > 0.35 && offset.y < NEXT_MIN_OFFSET) || (wanted.y < -0.35 && offset.y > -NEXT_MIN_OFFSET)) {
				continue;
			}
			if ((wanted.x > 0.35 && offset.x < NEXT_MIN_OFFSET) || (wanted.x < -0.35 && offset.x > -NEXT_MIN_OFFSET)) {
				continue;
			}
			candidates.push_back({ distance + angle * 0.55, du, dv });
		}
	}
	std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) { return a.cost < b.cost; });
	for (const Candidate &cand : candidates) {
		Vector3 spot = point + right * (real_t)cand.du + Vector3(0, 1, 0) * (real_t)cand.dv;
		Dictionary found = edge_at(c, normal, right, spot);
		if (found.is_empty()) {
			continue;
		}
		Vector3 lip = vec(found, "point");
		if (lip.distance_to(point) < NEXT_MIN_DISTANCE * 0.8 || vec(found, "normal").dot(normal) < 0.7) {
			continue;
		}
		return found;
	}
	return Dictionary();
}

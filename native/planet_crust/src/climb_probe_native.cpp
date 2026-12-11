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
const double FLAT = 0.8; // (0.9 until rounded edges: a pipe's top is only flat near its middle)
const double FLAT_TOLERANCE = 0.06; // m the top may fall away over the hand's depth and width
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

double flat_dist(const Vector3 &p_a, const Vector3 &p_b) { return std::hypot((double)p_a.x - (double)p_b.x, (double)p_a.z - (double)p_b.z); }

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
	return !hit.is_empty() && vec(hit, "normal").y >= FLAT && std::fabs(vec(hit, "position").y - p_top_y) < FLAT_TOLERANCE;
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
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_cover", "world", "at", "toward", "mask", "exclude"), &ClimbProbeNative::find_cover);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_pole", "world", "at", "forward", "mask", "exclude"), &ClimbProbeNative::find_pole);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_run_wall", "world", "at", "forward", "mask", "exclude"), &ClimbProbeNative::find_run_wall);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_vault", "world", "feet", "forward", "mask", "exclude"), &ClimbProbeNative::find_vault);
	ClassDB::bind_static_method("ClimbProbeNative", D_METHOD("find_corner", "world", "ledge", "side", "mask", "exclude"), &ClimbProbeNative::find_corner);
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


// The ledge round a corner of the wall, `side` +1 to the right of the one held, -1 to the left: the ledge goes on round an OUTSIDE corner (the face it hangs from ends and a face at a right angle
// takes it on) or ends at an INSIDE corner (a wall at a right angle ahead along the way). {} when the ledge simply goes on straight (that is a shimmy or a hop's business) or there is nothing round.
Dictionary ClimbProbeNative::find_corner(const Ref<World3D> &p_world, const Dictionary &p_ledge, int64_t p_side, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 normal = vec(p_ledge, "normal");
	Vector3 point = vec(p_ledge, "point");
	double top_y = (double)p_ledge["top"];
	real_t side = p_side >= 0 ? 1.0 : -1.0;
	Vector3 dir = (-normal).cross(Vector3(0, 1, 0)).normalized() * side;
	Vector3 up(0, 1, 0);
	// 1. an inside corner: a wall at a right angle ahead along the way, with the ledge top running to it
	{
		Vector3 start = point + normal * (real_t)0.25 - up * (real_t)0.04;
		Dictionary hit = c.ray(start, start + dir * (real_t)1.4);
		if (!hit.is_empty() && std::fabs(vec(hit, "normal").y) < 0.3) {
			bool ok = false;
			Vector3 n2 = horizontal_unit(vec(hit, "normal"), ok);
			Vector3 at = vec(hit, "position");
			double reach = ((at - start).dot(dir));
			if (ok && n2.dot(normal) > -0.3 && n2.dot(normal) < 0.3 && n2.dot(dir) < -0.7 && reach > 0.0) {
				bool running = true; // the top has to run all the way (a gap is for the hop)
				for (double d = 0.1; d < reach - 0.15; d += 0.15) {
					Vector3 p = point + dir * (real_t)d - normal * (real_t)NEXT_DEPTH;
					if (!flat_at(c, p, top_y)) {
						running = false;
						break;
					}
				}
				if (running) {
					Vector3 right2 = (-n2).cross(up).normalized();
					Vector3 spot = Vector3(at.x, (real_t)top_y, at.z) + normal * (real_t)0.3;
					Dictionary found = edge_at(c, n2, right2, spot);
					if (!found.is_empty() && vec(found, "normal").dot(n2) > 0.7) {
						return found;
					}
				}
			}
		}
	}
	// 2. an outside corner: the top and the face run out along the way, a face at a right angle behind them
	Vector3 last = point;
	bool ended = false;
	for (double d = 0.05; d <= 1.5; d += 0.05) {
		Vector3 p = point + dir * (real_t)d;
		Vector3 from = p + normal * (real_t)0.3 - up * (real_t)0.04;
		Dictionary face = c.ray(from, from - normal * (real_t)0.6);
		bool good = !face.is_empty() && flat_at(c, p - normal * (real_t)NEXT_DEPTH, top_y);
		if (good) {
			last = p;
		} else {
			ended = d > 0.05;
			break;
		}
	}
	if (!ended) {
		return Dictionary();
	}
	Vector3 n2 = dir; // the face at a right angle looks the way the travel goes
	Vector3 right2 = (-n2).cross(up).normalized();
	Vector3 spot = Vector3(last.x, (real_t)top_y, last.z) - normal * (real_t)0.15 + dir * (real_t)0.02;
	Dictionary found = edge_at(c, n2, right2, spot);
	if (!found.is_empty() && vec(found, "normal").dot(n2) > 0.7) {
		return found;
	}
	return Dictionary();
}


// An obstacle to vault: running at it (`forward`, horizontal) there is a face ahead whose flat top is 0.45 to 1.3 m over the feet (lower is stepped on, higher is a ledge to hang from), the top at most 1.2 m
// deep, nothing at head height in the way, and ground beyond it (no more than 1.2 m lower) with room to land. {point (the lip on the near face), normal (toward the player), top, depth, land} or {}.
Dictionary ClimbProbeNative::find_vault(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 up(0, 1, 0);
	Vector3 f(p_forward.x, 0.0, p_forward.z);
	if (f.length_squared() < 0.25) {
		return Dictionary();
	}
	f = f.normalized();
	// nothing at head height straight ahead (that would be a wall, not an obstacle)
	for (double h : { 1.5, 1.8 }) {
		Vector3 from = p_feet + up * (real_t)h;
		if (!c.ray(from, from + f * (real_t)0.9).is_empty()) {
			return Dictionary();
		}
	}
	Dictionary face;
	for (double h : { 0.35, 0.7, 1.05 }) {
		Vector3 from = p_feet + up * (real_t)h;
		Dictionary hit = c.ray(from, from + f * (real_t)0.9);
		if (!hit.is_empty() && std::fabs(vec(hit, "normal").y) < 0.3) {
			face = hit;
			break;
		}
	}
	if (face.is_empty()) {
		return Dictionary();
	}
	bool ok = false;
	Vector3 n = horizontal_unit(vec(face, "normal"), ok);
	if (!ok || n.dot(-f) < 0.6) {
		return Dictionary();
	}
	Vector3 at = vec(face, "position");
	Vector3 above = at - n * (real_t)0.12 + up * (real_t)1.5;
	Dictionary top = c.ray(above, above - up * (real_t)1.7);
	if (top.is_empty() || vec(top, "normal").y < FLAT) {
		return Dictionary();
	}
	double top_y = vec(top, "position").y;
	double rise = top_y - p_feet.y;
	if (rise < 0.45 || rise > 1.3) {
		return Dictionary();
	}
	double depth = 0.0;
	for (double k = 0.0; k < 1.7; k += 0.1) {
		Vector3 p = at - n * (real_t)(0.12 + k);
		Vector3 from = Vector3(p.x, (real_t)(top_y + 0.3), p.z);
		Dictionary hit = c.ray(from, from - up * (real_t)0.6);
		if (hit.is_empty() || std::fabs(vec(hit, "position").y - top_y) > 0.08) {
			break;
		}
		depth = k + 0.1;
	}
	if (depth > 1.2 || depth < 0.05) {
		return Dictionary();
	}
	Vector3 land_at = at - n * (real_t)(depth + 0.6);
	Vector3 gfrom(land_at.x, (real_t)(top_y + 0.6), land_at.z);
	Dictionary ground = c.ray(gfrom, gfrom - up * (real_t)2.6);
	if (ground.is_empty() || vec(ground, "normal").y < 0.7) {
		return Dictionary();
	}
	double land_y = vec(ground, "position").y;
	if (land_y < p_feet.y - 1.2) {
		return Dictionary();
	}
	Vector3 head_from(land_at.x, (real_t)(land_y + 0.1), land_at.z);
	if (!c.ray(head_from, head_from + up * (real_t)1.8).is_empty()) {
		return Dictionary();
	}
	Dictionary d = ledge_of(Vector3(at.x, (real_t)top_y, at.z), n, top_y);
	d["depth"] = depth;
	d["land"] = Vector3(land_at.x, (real_t)land_y, land_at.z);
	return d;
}


// A wall to run along: at the body (`at`, the feet) moving along `forward` (horizontal), a near-vertical wall to the right or the left, within 0.75 m, hit at the knee, the chest and the head (a tall
// enough wall), with the way ahead along it clear for 0.9 m. {normal (toward the body), point (on the wall, at the chest), side (+1 right, -1 left), distance, ahead (clear metres)} or {}.
Dictionary ClimbProbeNative::find_run_wall(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 up(0, 1, 0);
	Vector3 f(p_forward.x, 0.0, p_forward.z);
	if (f.length_squared() < 0.25) {
		return Dictionary();
	}
	f = f.normalized();
	Vector3 right = f.cross(up).normalized() * -1.0; // (forward x up points left)
	Dictionary best;
	double best_distance = 1e9;
	for (int s = 0; s < 2; s++) {
		real_t side = s == 0 ? 1.0 : -1.0;
		Vector3 dir = right * side;
		double distance = 0.0;
		bool all = true;
		Dictionary chest;
		for (double h : { 0.4, 1.1, 1.7 }) {
			Vector3 from = p_at + up * (real_t)h;
			Dictionary hit = c.ray(from, from + dir * (real_t)0.75);
			if (hit.is_empty() || std::fabs(vec(hit, "normal").y) > 0.25) {
				all = false;
				break;
			}
			if (h == 1.1) {
				chest = hit;
				distance = (vec(hit, "position") - from).length();
			}
		}
		if (!all || distance >= best_distance) {
			continue;
		}
		bool ok = false;
		Vector3 n = horizontal_unit(vec(chest, "normal"), ok);
		if (!ok || n.dot(-dir) < 0.8) {
			continue;
		}
		Vector3 ahead_from = p_at + up * (real_t)1.0;
		Dictionary ahead = c.ray(ahead_from, ahead_from + f * (real_t)0.9);
		double clear = ahead.is_empty() ? 0.9 : (vec(ahead, "position") - ahead_from).length();
		best = Dictionary();
		best["normal"] = n;
		best["point"] = vec(chest, "position");
		best["side"] = (int)side;
		best["distance"] = distance;
		best["ahead"] = clear;
		best_distance = distance;
	}
	return best;
}


// A pole (or a pipe, a post) to climb: ahead of the body at the chest there is a thin vertical thing, hit straight on within 0.9 m but missed 0.3 m to either side (so it is narrower than 0.6 m), still there 0.7 m
// above and below the chest (it goes up and down). {axis (a point on its middle line at chest height), normal (from the pole toward the body), radius, top (the highest it was seen to go up to 3 m above), bottom} or {}.
Dictionary ClimbProbeNative::find_pole(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 up(0, 1, 0);
	Vector3 f(p_forward.x, 0.0, p_forward.z);
	if (f.length_squared() < 0.25) {
		return Dictionary();
	}
	f = f.normalized();
	Vector3 side = f.cross(up).normalized();
	Vector3 chest = p_at + up * (real_t)1.2;
	Dictionary hit = c.ray(chest, chest + f * (real_t)0.9);
	if (hit.is_empty() || std::fabs(vec(hit, "normal").y) > 0.3) {
		return Dictionary();
	}
	Vector3 at = vec(hit, "position");
	// the width: missed 0.3 m to either side at the same depth
	for (real_t s : { (real_t)-0.3, (real_t)0.3 }) {
		Vector3 from = chest + side * s;
		Dictionary beside = c.ray(from, from + f * (real_t)0.9);
		if (!beside.is_empty() && flat_dist(vec(beside, "position"), at) < 0.35) {
			return Dictionary(); // a wall, not a pole
		}
	}
	// its width from the two rays that just miss it (a narrow scan across it)
	double left = 0.0;
	double right = 0.0;
	for (double d = 0.01; d <= 0.3; d += 0.01) {
		Vector3 from = chest + side * (real_t)d;
		if (c.ray(from, from + f * (real_t)0.9).is_empty() || flat_dist(vec(c.ray(from, from + f * (real_t)0.9), "position"), at) > 0.3) {
			right = d;
			break;
		}
		right = d;
	}
	for (double d = 0.01; d <= 0.3; d += 0.01) {
		Vector3 from = chest - side * (real_t)d;
		if (c.ray(from, from + f * (real_t)0.9).is_empty() || flat_dist(vec(c.ray(from, from + f * (real_t)0.9), "position"), at) > 0.3) {
			left = d;
			break;
		}
		left = d;
	}
	double radius = std::max(0.03, (left + right) * 0.5);
	// it goes up and down
	for (double dy : { -0.7, 0.7 }) {
		Vector3 from = chest + up * (real_t)dy;
		Dictionary v = c.ray(from, from + f * (real_t)0.9);
		if (v.is_empty() || flat_dist(vec(v, "position"), at) > 0.3) {
			return Dictionary();
		}
	}
	Vector3 n = (-f);
	Vector3 axis = at + f * (real_t)radius; // (the surface point pushed in by a radius)
	// how far it goes up and down
	double top = p_at.y + 1.2;
	for (double dy = 0.2; dy <= 4.0; dy += 0.2) {
		Vector3 from = Vector3(chest.x, (real_t)(chest.y + dy), chest.z);
		Dictionary v = c.ray(from, from + f * (real_t)0.9);
		if (v.is_empty() || flat_dist(vec(v, "position"), at) > 0.3) {
			break;
		}
		top = chest.y + dy;
	}
	double bottom = chest.y;
	for (double dy = 0.2; dy <= 3.0; dy += 0.2) {
		Vector3 from = Vector3(chest.x, (real_t)(chest.y - dy), chest.z);
		Dictionary v = c.ray(from, from + f * (real_t)0.9);
		if (v.is_empty() || flat_dist(vec(v, "position"), at) > 0.3) {
			break;
		}
		bottom = chest.y - dy;
	}
	Dictionary d;
	d["axis"] = axis;
	d["normal"] = n;
	d["radius"] = radius;
	d["top"] = top;
	d["bottom"] = bottom;
	return d;
}


// Cover: a low wall (a crate, a barrier, a parapet) to crouch behind: ahead of the body (`toward`, horizontal) within 1.0 m there is a vertical face whose top is 0.6 to 1.5 m over the feet, hit at the knee and at
// the waist, with the way above it free (not a ceiling). {point (on the face at the waist), normal (from the wall toward the body), top, distance} or {}.
Dictionary ClimbProbeNative::find_cover(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_toward, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast c(p_world, p_mask, p_exclude);
	Vector3 up(0, 1, 0);
	Vector3 f(p_toward.x, 0.0, p_toward.z);
	if (f.length_squared() < 0.25) {
		return Dictionary();
	}
	f = f.normalized();
	Vector3 knee = p_at + up * (real_t)0.35;
	Vector3 waist = p_at + up * (real_t)0.8;
	Dictionary a = c.ray(knee, knee + f * (real_t)1.0);
	Dictionary b = c.ray(waist, waist + f * (real_t)1.0);
	if (a.is_empty() || b.is_empty() || std::fabs(vec(a, "normal").y) > 0.3 || std::fabs(vec(b, "normal").y) > 0.3) {
		return Dictionary();
	}
	bool ok = false;
	Vector3 n = horizontal_unit(vec(b, "normal"), ok);
	if (!ok || n.dot(-f) < 0.7) {
		return Dictionary();
	}
	Vector3 at = vec(b, "position");
	Vector3 above = at - n * (real_t)0.1 + up * (real_t)1.9;
	Dictionary top = c.ray(above, above - up * (real_t)2.1);
	if (top.is_empty() || vec(top, "normal").y < FLAT) {
		return Dictionary(); // nothing flat on top: a pillar, a slope
	}
	double rise = vec(top, "position").y - p_at.y;
	if (rise < 0.6 || rise > 1.5) {
		return Dictionary();
	}
	Dictionary d;
	d["point"] = at;
	d["normal"] = n;
	d["top"] = vec(top, "position").y;
	d["distance"] = (at - waist).length();
	return d;
}

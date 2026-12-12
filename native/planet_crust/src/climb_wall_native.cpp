#include "climb_wall_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
constexpr double HAND_REACH = 0.8; // m: the farthest a hand goes from the body's shoulders
constexpr double MAX_SPREAD = 0.9; // m between the two hands
constexpr double MIN_STEP = 0.2; // m a hand has to travel to be worth moving
constexpr double MOVE_TIME = 0.4; // s one hand takes to the next hold
constexpr double REACH_ARC = 0.08; // m the moving hand lifts off the wall on the way
constexpr double BODY_RATE = 9.0; // 1/s the body follows the hands
constexpr double STICK = 0.3; // stick deflection that starts a move
constexpr double GRAB_RADIUS = 1.15; // m around the hands' rest spot a hold may be caught from
constexpr double FOOT_REST_HEIGHT = 0.2; // m above the feet where a foot looks for a hold
constexpr double FOOT_SPREAD = 0.15; // m each foot sits from the middle
constexpr double FOOT_RADIUS = 0.5; // m a foot may reach for a hold
constexpr double FOOT_ANKLE = 0.1; // m the ankle rides above the hold it stands on

Vector3 up(double p_by) {
	return Vector3(0, 1, 0) * (real_t)p_by;
}
Vector3 right_of(const Vector3 &p_normal) {
	return (-p_normal).cross(Vector3(0, 1, 0)).normalized();
}
StringName side_name(int p_side) {
	return StringName(p_side == 0 ? "left" : "right");
}
} // namespace

void ClimbWallNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "shoulder_back", "knee_side", "knee_into"), &ClimbWallNative::setup);
	ClassDB::bind_method(D_METHOD("begin", "player", "nodes"), &ClimbWallNative::begin);
	ClassDB::bind_method(D_METHOD("update", "delta", "input", "player", "hang_drop"), &ClimbWallNative::update);
	ClassDB::bind_method(D_METHOD("at_top", "input", "player", "hang_drop"), &ClimbWallNative::at_top);
	ClassDB::bind_method(D_METHOD("pick_blocked", "input", "player", "hang_drop"), &ClimbWallNative::pick_blocked);
	ClassDB::bind_method(D_METHOD("get_normal"), &ClimbWallNative::get_normal);
	ClassDB::bind_method(D_METHOD("hold_count"), &ClimbWallNative::hold_count);
}

void ClimbWallNative::setup(double p_shoulder_back, double p_knee_side, double p_knee_into) {
	shoulder_back = p_shoulder_back;
	knee_side = p_knee_side;
	knee_into = p_knee_into;
}

Node3D *ClimbWallNative::node(uint64_t p_id) {
	return p_id != 0 ? Object::cast_to<Node3D>(ObjectDB::get_instance((uint64_t)p_id)) : nullptr;
}

Vector3 ClimbWallNative::at(uint64_t p_id) {
	Node3D *n = node(p_id);
	return n != nullptr ? n->get_global_position() : Vector3();
}

Node3D *ClimbWallNative::nearest(const Vector3 &p_point, uint64_t p_skip, double p_radius) const {
	Node3D *best = nullptr;
	double best_distance = p_radius;
	for (uint64_t id : holds) {
		Node3D *n = node(id);
		if (n == nullptr) {
			continue;
		}
		double distance = n->get_global_position().distance_to(p_point);
		if (id != p_skip && distance < best_distance) {
			best_distance = distance;
			best = n;
		}
	}
	return best;
}

bool ClimbWallNative::begin(const Vector3 &p_player, const Array &p_nodes) {
	holds.clear();
	for (int i = 0; i < p_nodes.size(); i++) {
		Node3D *n = Object::cast_to<Node3D>(p_nodes[i]);
		if (n != nullptr) {
			holds.push_back(n->get_instance_id());
		}
	}
	Vector3 rest = p_player + up(1.9);
	Node3D *near_hold = nearest(rest, 0, GRAB_RADIUS);
	if (near_hold == nullptr) {
		return false;
	}
	Vector3 z = near_hold->get_global_transform().basis.get_column(2);
	wall_normal = Vector3(z.x, 0.0, z.z).normalized();
	Vector3 right = right_of(wall_normal);
	Vector3 near_at = near_hold->get_global_position();
	Node3D *other = nearest(near_at + right * (real_t)0.4, near_hold->get_instance_id(), MAX_SPREAD);
	if (other == nullptr) {
		other = nearest(near_at - right * (real_t)0.4, near_hold->get_instance_id(), MAX_SPREAD);
	}
	if (other == nullptr) {
		return false;
	}
	bool near_is_left = (near_at - other->get_global_position()).dot(right) < 0.0;
	hand_hold[0] = near_is_left ? near_hold->get_instance_id() : other->get_instance_id();
	hand_hold[1] = near_is_left ? other->get_instance_id() : near_hold->get_instance_id();
	moving = -1;
	return true;
}

// The hold `p_side`'s hand should go to for the stick direction, none when there is none.
uint64_t ClimbWallNative::pick(const Vector2 &p_input, int p_side, const Vector3 &p_player, double p_hang_drop) const {
	Vector3 right = right_of(wall_normal);
	Vector3 dir = (right * p_input.x + Vector3(0, 1, 0) * -p_input.y).normalized();
	Vector3 here = at(hand_hold[p_side]);
	Vector3 other = at(hand_hold[1 - p_side]);
	Vector3 shoulders = p_player + up(p_hang_drop - 0.1);
	uint64_t best = 0;
	double best_score = 0.0;
	for (uint64_t id : holds) {
		Node3D *n = node(id);
		if (n == nullptr) {
			continue;
		}
		Vector3 here_hold = n->get_global_position();
		Vector3 delta = here_hold - here;
		double along = delta.dot(dir);
		if (along < MIN_STEP * 0.5 || delta.length() < MIN_STEP || here_hold.distance_to(other) > MAX_SPREAD) {
			continue;
		}
		if (here_hold.distance_to(shoulders) > HAND_REACH + 0.25 || here_hold.distance_to(other) < 0.12) {
			continue;
		}
		double score = along - 0.6 * (delta - dir * (real_t)along).length();
		if (score > best_score) {
			best_score = score;
			best = id;
		}
	}
	return best;
}

Vector3 ClimbWallNative::hand_position(int p_side) const {
	if (p_side == moving) {
		Vector3 arc = wall_normal * (real_t)(std::sin(Math_PI * Math::clamp(t / MOVE_TIME, 0.0, 1.0)) * REACH_ARC);
		return from.lerp(at(to_hold), (real_t)Math::smoothstep(0.0, 1.0, t / MOVE_TIME)) + arc;
	}
	return at(hand_hold[p_side]);
}

Vector3 ClimbWallNative::body_anchor(double p_hang_drop) const {
	Vector3 mid = (hand_position(0) + hand_position(1)) * (real_t)0.5;
	return Vector3(mid.x, (real_t)(mid.y - p_hang_drop), mid.z) + wall_normal * (real_t)shoulder_back;
}

void ClimbWallNative::start_move(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) {
	int order[2] = { next_hand, 1 - next_hand };
	for (int side : order) {
		uint64_t target = pick(p_input, side, p_player, p_hang_drop);
		if (target != 0) {
			moving = side;
			from = at(hand_hold[side]);
			to_hold = target;
			t = 0.0;
			next_hand = 1 - side;
			return;
		}
	}
}

Dictionary ClimbWallNative::update(double p_delta, const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) {
	for (int side = 0; side < 2; side++) { // (a hold that was freed under a hand: the hand takes the other hand's hold; with both gone the wall lets go)
		if (node(hand_hold[side]) == nullptr) {
			hand_hold[side] = hand_hold[1 - side];
		}
	}
	if (node(hand_hold[0]) == nullptr || node(hand_hold[1]) == nullptr) {
		Dictionary gone;
		gone["done"] = true;
		gone["position"] = p_player;
		return gone;
	}
	if (moving >= 0 && node(to_hold) == nullptr) {
		moving = -1; // (the hold the hand was going to is gone)
	}
	if (moving >= 0) {
		t += p_delta;
		if (t >= MOVE_TIME) {
			hand_hold[moving] = to_hold;
			moving = -1;
		}
	} else if (p_input.length() > STICK) {
		start_move(p_input, p_player, p_hang_drop);
	}
	Vector3 goal = body_anchor(p_hang_drop);
	Vector3 body = p_player.lerp(goal, (real_t)(1.0 - std::exp(-BODY_RATE * p_delta)));
	Dictionary r;
	r["done"] = false;
	r["position"] = body;
	Dictionary hands;
	hands["left"] = hand_position(0);
	hands["right"] = hand_position(1);
	r["hands"] = hands;
	// each foot on the nearest hold under the hips (none close enough: the leg just hangs)
	Vector3 right = right_of(wall_normal);
	Dictionary feet;
	uint64_t taken = 0;
	for (int side = 0; side < 2; side++) {
		Vector3 rest = body - wall_normal * (real_t)shoulder_back + up(FOOT_REST_HEIGHT) + right * (real_t)(side == 0 ? -FOOT_SPREAD : FOOT_SPREAD);
		Node3D *hold = nearest(rest, taken, FOOT_RADIUS);
		if (hold == nullptr) {
			continue;
		}
		taken = hold->get_instance_id();
		feet[side_name(side)] = hold->get_global_position() + wall_normal * (real_t)0.1 + up(FOOT_ANKLE);
	}
	r["feet"] = feet;
	r["knee_way"] = (-wall_normal * (real_t)0.3 + up(0.3)).normalized();
	Dictionary knee_ways;
	for (int side = 0; side < 2; side++) { // (as on the ledge: the knee bends toward the wall, out to the side and up to clear it)
		knee_ways[side_name(side)] = (right * (real_t)(side == 0 ? -1.0 : 1.0) * (real_t)knee_side - wall_normal * (real_t)knee_into + up(0.5)).normalized();
	}
	r["knee_ways"] = knee_ways;
	r["foot_weight"] = feet.is_empty() ? 0.0 : 1.0;
	return r;
}

// True when the stick asks for UP and no hold is above: the wall is over (a ledge may be near).
bool ClimbWallNative::at_top(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) const {
	return moving < 0 && p_input.y < -STICK && pick(p_input, 0, p_player, p_hang_drop) == 0 && pick(p_input, 1, p_player, p_hang_drop) == 0;
}

// True when the stick asks for a way and neither hand has a hold that way.
bool ClimbWallNative::pick_blocked(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) const {
	return moving < 0 && pick(p_input, 0, p_player, p_hang_drop) == 0 && pick(p_input, 1, p_player, p_hang_drop) == 0;
}

#include "climb_motion_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void ClimbMotionNative::_bind_methods() {
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("leap_launch", "from", "target", "gravity", "arrive_speed", "max_speed", "min_time", "max_up", "grab_speed_y"), &ClimbMotionNative::leap_launch);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("vault_position", "from", "land", "top_y", "clearance", "p"), &ClimbMotionNative::vault_position);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("slide_speed", "speed0", "t", "time"), &ClimbMotionNative::slide_speed);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("wall_run_step", "dir", "speed", "vy", "normal", "distance", "target_distance", "delta"), &ClimbMotionNative::wall_run_step);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("pole_position", "axis", "radius", "offset", "angle", "y"), &ClimbMotionNative::pole_position);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("zip_advance", "speed", "t", "length", "dir_y", "accel", "max_speed", "delta"), &ClimbMotionNative::zip_advance);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("beam_turn", "angle", "max_rate", "walk_from", "walk_to", "delta"), &ClimbMotionNative::beam_turn);
	ClassDB::bind_static_method("ClimbMotionNative", D_METHOD("cover_velocity", "along", "input_x", "speed", "normal", "gap", "distance", "blend"), &ClimbMotionNative::cover_velocity);
}

static double smooth(double a, double b, double x) {
	double t = std::min(std::max((x - a) / (b - a), 0.0), 1.0);
	return t * t * (3.0 - 2.0 * t);
}

Dictionary ClimbMotionNative::leap_launch(const Vector3 &p_from, const Vector3 &p_target, double p_gravity, double p_arrive_speed, double p_max_speed, double p_min_time, double p_max_up, double p_grab_speed_y) {
	Dictionary r;
	double g = std::max(p_gravity, 1.0);
	Vector3 delta = p_target - p_from;
	Vector3 flat(delta.x, 0.0, delta.z);
	double dy = delta.y;
	double t = 0.0;
	if (dy > 0.3) { // up: the arc ends rising slowly, the way a jump catches an edge from below
		double ve = p_arrive_speed;
		t = (-ve + std::sqrt(ve * ve + 2.0 * g * dy)) / g;
	}
	t = std::max(t, (double)flat.length() / p_max_speed);
	t = std::max(t, p_min_time);
	double vy = (dy + 0.5 * g * t * t) / t;
	r["ok"] = true;
	r["time"] = t;
	if (vy - g * t > p_grab_speed_y || vy > p_max_up) {
		r["ok"] = false;
		r["reject"] = vformat("vy %.2f end %.2f t %.2f dy %.2f flat %.2f g %.2f", vy, vy - g * t, t, dy, flat.length(), g);
		r["velocity"] = Vector3();
		return r;
	}
	r["velocity"] = flat / (real_t)t + Vector3(0, 1, 0) * (real_t)vy;
	return r;
}

Vector3 ClimbMotionNative::vault_position(const Vector3 &p_from, const Vector3 &p_land, double p_top_y, double p_clearance, double p_p) {
	double s = smooth(0.0, 1.0, p_p);
	Vector3 pos = p_from.lerp(p_land, (real_t)s);
	double clear = std::max(p_top_y - (double)p_from.y, 0.0) + p_clearance;
	double arc = std::sin(Math_PI * smooth(0.1, 0.9, p_p)) * clear;
	pos.y = (real_t)((double)p_from.y + ((double)p_land.y - (double)p_from.y) * s + arc);
	return pos;
}

double ClimbMotionNative::slide_speed(double p_speed0, double p_t, double p_time) {
	double k = std::min(std::max(p_t / p_time, 0.0), 1.0);
	return p_speed0 * std::pow(1.0 - k, 1.4);
}

Vector3 ClimbMotionNative::wall_run_step(const Vector3 &p_dir, double p_speed, double p_vy, const Vector3 &p_normal, double p_distance, double p_target_distance, double p_delta) {
	Vector3 step = p_dir * (real_t)(p_speed * p_delta) + Vector3(0, 1, 0) * (real_t)(p_vy * p_delta);
	step += (-p_normal) * (real_t)((p_distance - p_target_distance) * std::min(p_delta * 8.0, 1.0));
	return step;
}

Vector3 ClimbMotionNative::pole_position(const Vector3 &p_axis, double p_radius, double p_offset, double p_angle, double p_y) {
	Vector3 out((real_t)std::sin(p_angle), 0.0, (real_t)std::cos(p_angle));
	return Vector3(p_axis.x, (real_t)p_y, p_axis.z) + out * (real_t)(p_radius + p_offset);
}

Vector2 ClimbMotionNative::zip_advance(double p_speed, double p_t, double p_length, double p_dir_y, double p_accel, double p_max_speed, double p_delta) {
	double downhill = std::min(std::max(-p_dir_y, 0.0), 1.0);
	double speed = std::min(p_speed + (p_accel * (0.4 + downhill)) * p_delta, p_max_speed);
	double t = std::min(p_t + speed * p_delta, p_length);
	return Vector2((real_t)speed, (real_t)t);
}

Vector2 ClimbMotionNative::beam_turn(double p_angle, double p_max_rate, double p_walk_from, double p_walk_to, double p_delta) {
	double step_max = p_max_rate * p_delta;
	double step = std::min(std::max(p_angle, -step_max), step_max);
	double share = 1.0 - smooth(p_walk_from, p_walk_to, std::fabs(p_angle));
	return Vector2((real_t)step, (real_t)share);
}

Vector3 ClimbMotionNative::cover_velocity(const Vector3 &p_along, double p_input_x, double p_speed, const Vector3 &p_normal, double p_gap, double p_distance, double p_blend) {
	Vector3 move = p_along * (real_t)(p_input_x * p_speed);
	Vector3 pull = (-p_normal) * (real_t)((p_gap - p_distance) * 6.0 * p_blend);
	return move + pull;
}

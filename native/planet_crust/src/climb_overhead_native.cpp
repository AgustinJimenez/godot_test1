#include "climb_overhead_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
constexpr int FAST_FRAMES = 45; // frames the offset follows the pose quickly (the pose changes at the grab) ...
constexpr double FAST_RATE = 0.3;
constexpr double SLOW_RATE = 0.08; // ... then only the clip's average pose follows (its cyclic shoulder motion is the arm IK's to follow, not the body's to cancel)
constexpr double REACH_SHARE = 0.85; // of the arm: how far under the line the shoulders hang
} // namespace

void ClimbOverheadNative::_bind_methods() {
	ClassDB::bind_static_method("ClimbOverheadNative", D_METHOD("nearest_line", "starts", "ends", "hands", "radius", "max_along"), &ClimbOverheadNative::nearest_line);
	ClassDB::bind_method(D_METHOD("begin", "hang_height"), &ClimbOverheadNative::begin);
	ClassDB::bind_method(D_METHOD("fit_line", "line_point", "body", "has_shoulders", "left", "right", "arm_reach"), &ClimbOverheadNative::fit_line);
	ClassDB::bind_method(D_METHOD("fit_pole", "axis", "out", "radius", "body", "has_shoulders", "left", "right", "arm_reach"), &ClimbOverheadNative::fit_pole);
	ClassDB::bind_static_method("ClimbOverheadNative", D_METHOD("line_wrists", "upper", "lower", "palm_length"), &ClimbOverheadNative::line_wrists);
	ClassDB::bind_static_method("ClimbOverheadNative", D_METHOD("pole_wrists", "axis", "body_y", "out", "radius"), &ClimbOverheadNative::pole_wrists);
}

Dictionary ClimbOverheadNative::nearest_line(const PackedVector3Array &p_starts, const PackedVector3Array &p_ends, const Vector3 &p_hands, double p_radius, double p_max_along) {
	Dictionary r;
	double best = p_radius;
	int count = std::min(p_starts.size(), p_ends.size());
	for (int i = 0; i < count; i++) {
		Vector3 a = p_starts[i];
		Vector3 ab = p_ends[i] - a;
		double length2 = ab.length_squared();
		if (length2 < 1e-9) {
			continue; // a line of no length
		}
		double along = std::min(std::max((double)(p_hands - a).dot(ab) / length2, 0.0), 1.0);
		double d = (a + ab * (real_t)along).distance_to(p_hands);
		if (d < best && (p_max_along >= 1.0 || along < p_max_along)) { // (the zipline's far end is cut off: it is not taken within 5 % of it)
			best = d;
			r["index"] = i;
			r["t"] = along * std::sqrt(length2);
			r["distance"] = d;
		}
	}
	return r;
}

void ClimbOverheadNative::begin(double p_hang_height) {
	known = false;
	age = 0;
	hang_height = p_hang_height;
	offset = Vector3();
	last = Vector3();
}

Vector3 ClimbOverheadNative::fit_line(const Vector3 &p_line_point, const Vector3 &p_body, bool p_has_shoulders, const Vector3 &p_left, const Vector3 &p_right, double p_arm_reach) {
	Vector3 body;
	if (known && p_has_shoulders) {
		Vector3 middle = (p_left + p_right) * (real_t)0.5;
		age += 1;
		offset = offset.lerp(middle - last, (real_t)(age < FAST_FRAMES ? FAST_RATE : SLOW_RATE));
		body = p_line_point - Vector3(0, 1, 0) * (real_t)(REACH_SHARE * p_arm_reach) - offset;
	} else {
		body = Vector3(p_body.x, (real_t)(p_line_point.y - hang_height), p_body.z);
		offset = Vector3(0, (real_t)(hang_height - REACH_SHARE * p_arm_reach), 0);
	}
	last = body;
	known = true;
	return body;
}

Vector3 ClimbOverheadNative::fit_pole(const Vector3 &p_axis, const Vector3 &p_out, double p_radius, const Vector3 &p_body, bool p_has_shoulders, const Vector3 &p_left, const Vector3 &p_right, double p_arm_reach) {
	Vector3 body = p_body;
	if (known && p_has_shoulders) {
		Vector3 middle = (p_left + p_right) * (real_t)0.5;
		age += 1;
		offset = offset.lerp(middle - last, (real_t)(age < FAST_FRAMES ? FAST_RATE : SLOW_RATE));
		Vector3 want = Vector3(p_axis.x, 0.0, p_axis.z) + p_out * (real_t)(p_radius + REACH_SHARE * p_arm_reach);
		Vector3 flat = want - Vector3(offset.x, 0.0, offset.z);
		body = Vector3(flat.x, p_body.y, flat.z);
	}
	last = body;
	known = true;
	return body;
}

Dictionary ClimbOverheadNative::line_wrists(const Vector3 &p_upper, const Vector3 &p_lower, double p_palm_length) {
	Vector3 under = Vector3(0, 1, 0) * (real_t)(p_palm_length * 0.55);
	Dictionary r;
	r["left"] = p_upper - under;
	r["right"] = p_lower - under;
	return r;
}

Dictionary ClimbOverheadNative::pole_wrists(const Vector3 &p_axis, double p_body_y, const Vector3 &p_out, double p_radius) {
	Vector3 base(p_axis.x, (real_t)p_body_y, p_axis.z);
	Vector3 side = p_out.cross(Vector3(0, 1, 0)).normalized();
	double reach = p_radius + 0.06;
	Dictionary r;
	r["left"] = base + Vector3(0, 1, 0) * (real_t)1.55 + p_out * (real_t)reach - side * (real_t)0.08;
	r["right"] = base + Vector3(0, 1, 0) * (real_t)1.3 + p_out * (real_t)reach + side * (real_t)0.08;
	return r;
}

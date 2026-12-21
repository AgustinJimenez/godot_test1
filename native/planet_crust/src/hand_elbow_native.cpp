#include "hand_elbow_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace godot;

namespace {
double sq(double p_value) {
	return p_value * p_value;
}
double deg(double p_radians) {
	return p_radians * 180.0 / Math_PI;
}
} // namespace

void HandElbowNative::_bind_methods() {
	ClassDB::bind_static_method("HandElbowNative", D_METHOD("best_elbow", "root", "wrist", "upper_length", "lower_length", "way", "solver_elbow", "front", "up", "aim_local", "last_direction"), &HandElbowNative::best_elbow);
}

Dictionary HandElbowNative::best_elbow(const Vector3 &p_root, const Vector3 &p_wrist, double p_upper_length, double p_lower_length, const Vector3 &p_way,
		const Vector3 &p_solver_elbow, const Vector3 &p_front, const Vector3 &p_up, const Vector3 &p_aim_local, const Vector3 &p_last_direction) {
	const Vector3 to_wrist = p_wrist - p_root;
	const double distance = std::clamp((double)to_wrist.length(), std::abs(p_upper_length - p_lower_length) + 0.001, p_upper_length + p_lower_length - 0.001);
	const Vector3 u = to_wrist.normalized();
	const double along = (p_upper_length * p_upper_length - p_lower_length * p_lower_length + distance * distance) / (2.0 * distance);
	const double radius = std::sqrt(std::max(p_upper_length * p_upper_length - along * along, 0.0));
	const Vector3 center = p_root + u * (real_t)along;
	Vector3 reference = p_way - u * p_way.dot(u);
	if (reference.length_squared() < 0.0001f) {
		reference = p_solver_elbow - center;
	}
	reference = reference.normalized();
	const Vector3 q = u.cross(reference).normalized();
	const Vector3 front = p_front.normalized();
	const Vector3 up = p_up.normalized();
	const Vector3 right = front.cross(up).normalized();
	const bool has_aim = p_aim_local != Vector3();
	const bool has_last = p_last_direction.length_squared() > 0.5f;
	double best = std::numeric_limits<double>::infinity();
	Vector3 best_direction = reference;
	for (int step = 0; step < 72; step++) {
		const double angle = Math_TAU * (double)step / 72.0;
		const Vector3 direction = reference * (real_t)std::cos(angle) + q * (real_t)std::sin(angle);
		const Vector3 elbow = center + direction * (real_t)radius;
		const Vector3 arm = (elbow - p_root).normalized();
		const double behind = deg(std::asin(std::clamp((double)-arm.dot(front), -1.0, 1.0)));
		const double raised = deg(std::asin(std::clamp((double)arm.dot(up), -1.0, 1.0)));
		const double out = deg(std::asin(std::clamp((double)arm.dot(right), -1.0, 1.0)));
		double cost = 0.0;
		cost += sq(std::max(behind - ARM_BACK_MAX, 0.0));
		cost += sq(std::max(raised - ARM_UP_MAX, 0.0));
		cost += sq(std::max(out - ARM_OUT_MAX, 0.0));
		cost += sq(std::max(-out - ARM_ACROSS_MAX, 0.0));
		if (has_aim) {
			const Vector3 forearm = (p_wrist - elbow).normalized();
			cost += sq(std::max(deg(forearm.angle_to(p_aim_local)) - ARM_WRIST_MAX, 0.0));
		}
		cost += 0.004 * sq(deg(angle <= Math_PI ? std::abs(angle) : Math_TAU - angle)); // (away from the usual pole)
		if (has_last) {
			cost += 0.01 * sq(deg(direction.angle_to(p_last_direction))); // (away from last frame's)
		}
		if (cost < best) {
			best = cost;
			best_direction = direction;
		}
	}
	if (has_last && p_last_direction.dot(best_direction) < 0.9999f) {
		best_direction = p_last_direction.slerp(best_direction, (real_t)ELBOW_FOLLOW).normalized();
	}
	Dictionary result;
	result["elbow"] = center + best_direction * (real_t)radius;
	result["direction"] = best_direction;
	result["cost"] = best;
	return result;
}

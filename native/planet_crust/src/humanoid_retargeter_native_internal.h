#pragma once

// What the parts of humanoid_retargeter_native.cpp share.

#include "humanoid_retargeter_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>

#include <array>
#include <limits>
#include <map>
#include <vector>

#include "player_temp_walk_native.h"

using namespace godot;

namespace humanoid_retargeter_shared {
inline const double PI_D = 3.14159265358979323846;
inline const Vector3 V_UP(0, 1, 0);
inline const Vector3 V_RIGHT(1, 0, 0);
inline const Vector3 V_FORWARD(0, 0, -1);

inline String str(const Variant &p_value) {
	return (String)p_value;
}

inline StringName sn(const Variant &p_value) {
	return StringName((String)p_value);
}

inline Basis swing_between(const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 axis = p_from.cross(p_to);
	const double len = axis.length();
	if (len < 0.0001) {
		if (p_from.dot(p_to) > 0.0) {
			return Basis();
		}
		Vector3 perp = p_from.cross(V_UP);
		if (perp.length() < 0.0001) {
			perp = p_from.cross(V_RIGHT);
		}
		return Basis(perp.normalized(), PI_D);
	}
	return Basis(axis / len, p_from.angle_to(p_to));
}

struct TwoBone {
	Vector3 elbow;
	Vector3 wrist;
};

inline TwoBone solve_two_bone_ik(const Vector3 &p_shoulder, double p_upper_len, double p_lower_len, const Vector3 &p_target, const Vector3 &p_pole) {
	const Vector3 to_target = p_target - p_shoulder;
	const double reach = to_target.length();
	const Vector3 target_dir = reach > 0.0001 ? to_target / reach : V_FORWARD;
	const double clamped_reach = Math::clamp(reach, Math::abs(p_upper_len - p_lower_len) + 0.0001, p_upper_len + p_lower_len - 0.0001);
	const double cos_shoulder = Math::clamp(
			(p_upper_len * p_upper_len + clamped_reach * clamped_reach - p_lower_len * p_lower_len) / (2.0 * p_upper_len * clamped_reach),
			-1.0, 1.0);
	const double shoulder_angle = Math::acos(cos_shoulder);
	Vector3 pole_offset = p_pole - p_shoulder;
	pole_offset -= target_dir * target_dir.dot(pole_offset);
	if (pole_offset.length_squared() < 0.000001) {
		pole_offset = target_dir.cross(V_UP);
		if (pole_offset.length_squared() < 0.000001) {
			pole_offset = target_dir.cross(V_RIGHT);
		}
	}
	Vector3 bend_axis = target_dir.cross(pole_offset.normalized());
	if (bend_axis.length_squared() < 0.000001) {
		bend_axis = V_UP;
	}
	const Vector3 elbow_dir = target_dir.rotated(bend_axis.normalized(), shoulder_angle);
	TwoBone result;
	result.elbow = p_shoulder + elbow_dir * p_upper_len;
	result.wrist = p_shoulder + target_dir * clamped_reach;
	return result;
}

} // namespace humanoid_retargeter_shared

using namespace humanoid_retargeter_shared;

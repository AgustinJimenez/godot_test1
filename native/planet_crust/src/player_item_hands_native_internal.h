#pragma once

// What the parts of player_item_hands_native.cpp share.

#include "player_item_hands_native.h"

#include "hand_hold_ik_native.h"
#include "player_body_native.h"
#include "player_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <cmath>

using namespace godot;

namespace player_item_hands_shared {
inline constexpr double REACH_TIME = 0.5;
inline constexpr double GRAB_PAUSE = 0.1;
inline constexpr double RETURN_TIME = 0.45;
inline constexpr double GRIP_HOLD = 0.3;
inline constexpr double WRIST_BACK = 0.075;

inline double smoothstep(double p_from, double p_to, double p_x) {
	if (p_from == p_to) {
		return p_x < p_from ? 0.0 : 1.0;
	}
	const double t = std::fmax(0.0, std::fmin(1.0, (p_x - p_from) / (p_to - p_from)));
	return t * t * (3.0 - 2.0 * t);
}
inline double move_toward_d(double p_from, double p_to, double p_delta) {
	return std::abs(p_to - p_from) <= p_delta ? p_to : p_from + (p_to > p_from ? p_delta : -p_delta);
}
inline double lerp_d(double a, double b, double t) { return a + (b - a) * t; }
inline double clamp_d(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline Object *live(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	Object *object = p_value;
	return object != nullptr && ObjectDB::get_instance(object->get_instance_id()) != nullptr ? object : nullptr;
}

} // namespace player_item_hands_shared

using namespace player_item_hands_shared;

#pragma once

// What the parts of hand_hold_ik_skin_native.cpp share.

#include "hand_hold_ik_native.h"
#include "hand_hold_ik_util.h"
#include "item_collider_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

#define PHYSICS_FRAMES() (Engine::get_singleton()->get_physics_frames())

namespace hand_hold_ik_skin_shared {

inline double finger_radius(const String &p_finger) {
	return double(PlayerHandHoldIKModifier::FINGER_RADIUS()[p_finger]);
}

} // namespace hand_hold_ik_skin_shared

using namespace hand_hold_ik_skin_shared;

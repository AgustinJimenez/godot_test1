#pragma once

// What the parts of hand_hold_ik_grip_native.cpp share.

#include "hand_hold_ik_native.h"
#include "hand_hold_ik_util.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

#define NOW_US() (Time::get_singleton()->get_ticks_usec())
#define PHYSICS_FRAMES() (Engine::get_singleton()->get_physics_frames())

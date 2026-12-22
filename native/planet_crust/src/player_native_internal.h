#pragma once

// What the parts of player_native.cpp share.

#include "player_native.h"
#include "player_modifiers_native.h"
#include "player_pose_native.h"
#include "player_ragdoll_native.h"
#include "player_item_hands_native.h"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/input_event_pan_gesture.hpp>
#include <godot_cpp/classes/kinematic_collision3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "player_ledge_nudge_native.h"
#include "player_stair_clips_native.h"
#include "player_temp_walk_native.h"

using namespace godot;

namespace player_shared {

inline const double PI_D = 3.14159265358979323846;
inline double dmax(double a, double b) { return a > b ? a : b; }
inline double dmin(double a, double b) { return a < b ? a : b; }
inline double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline Object *as_object(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	// by id: converting a Variant that holds a freed object straight to a pointer crashes
	return ObjectDB::get_instance((uint64_t)p_value.operator ObjectID());
}

inline Array one_exception(Object *p_object) {
	Array a;
	if (CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(p_object)) {
		a.append(collider->get_rid());
	}
	return a;
}

} // namespace player_shared

using namespace player_shared;

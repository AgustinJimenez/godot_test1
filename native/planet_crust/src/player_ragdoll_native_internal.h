#pragma once

// What the parts of player_ragdoll_native.cpp share.

#include "player_ragdoll_native.h"

#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/pin_joint3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace player_ragdoll_shared {

inline double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double dmax(double a, double b) { return a > b ? a : b; }
inline double deg2rad(double d) { return Math::deg_to_rad(d); }

inline const PlayerRagdoll::BoneSpec BONES[] = {
	// bone, child, length, radius, mass, root, flex target, swing target, limits x / y / z, fetal equilibrium x / y / z (deg), spring stiffness
	{ "pelvis", "spine_01", 0.0, 0.12, 12.0, true, nullptr, nullptr, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0, 0 }, 0.0 },
	{ "spine_01", "spine_02", 0.0, 0.11, 8.0, false, "fwd", "side", { -12.0, 25.0 }, { -12.0, 12.0 }, { -14.0, 14.0 }, { 14.0, 0.0, 0.0 }, 3.0 },
	{ "spine_02", "spine_03", 0.0, 0.12, 8.0, false, "fwd", "side", { -12.0, 25.0 }, { -12.0, 12.0 }, { -14.0, 14.0 }, { 14.0, 0.0, 0.0 }, 3.0 },
	{ "spine_03", "neck_01", 0.0, 0.13, 10.0, false, "fwd", "side", { -10.0, 22.0 }, { -14.0, 14.0 }, { -12.0, 12.0 }, { 12.0, 0.0, 0.0 }, 3.0 },
	{ "neck_01", "Head", 0.0, 0.05, 1.5, false, "fwd", "side", { -30.0, 40.0 }, { -45.0, 45.0 }, { -30.0, 30.0 }, { 25.0, 0.0, 0.0 }, 4.0 },
	{ "Head", nullptr, 0.22, 0.10, 5.0, false, "fwd", "side", { -25.0, 30.0 }, { -35.0, 35.0 }, { -25.0, 25.0 }, { 10.0, 0.0, 0.0 }, 3.0 },
	{ "upperarm_l", "lowerarm_l", 0.0, 0.045, 2.0, false, "fwd", "up", { -60.0, 100.0 }, { -70.0, 70.0 }, { -100.0, 70.0 }, { 40.0, 0.0, -80.0 }, 5.0 },
	{ "upperarm_r", "lowerarm_r", 0.0, 0.045, 2.0, false, "fwd", "up", { -60.0, 100.0 }, { -70.0, 70.0 }, { -100.0, 70.0 }, { 40.0, 0.0, -80.0 }, 5.0 },
	{ "lowerarm_l", "hand_l", 0.0, 0.035, 1.2, false, "fwd", "up", { 0.0, 145.0 }, { -60.0, 60.0 }, { -4.0, 4.0 }, { 105.0, 0.0, 0.0 }, 5.0 },
	{ "lowerarm_r", "hand_r", 0.0, 0.035, 1.2, false, "fwd", "up", { 0.0, 145.0 }, { -60.0, 60.0 }, { -4.0, 4.0 }, { 105.0, 0.0, 0.0 }, 5.0 },
	{ "hand_l", nullptr, 0.17, 0.03, 0.5, false, "fwd", "up", { -70.0, 70.0 }, { -8.0, 8.0 }, { -25.0, 30.0 }, { 0.0, 0.0, 0.0 }, 1.0 },
	{ "hand_r", nullptr, 0.17, 0.03, 0.5, false, "fwd", "up", { -70.0, 70.0 }, { -8.0, 8.0 }, { -25.0, 30.0 }, { 0.0, 0.0, 0.0 }, 1.0 },
	{ "thigh_l", "calf_l", 0.0, 0.075, 8.0, false, "fwd", "out", { -25.0, 120.0 }, { -35.0, 35.0 }, { -25.0, 45.0 }, { 95.0, 0.0, -8.0 }, 8.0 },
	{ "thigh_r", "calf_r", 0.0, 0.075, 8.0, false, "fwd", "out", { -25.0, 120.0 }, { -35.0, 35.0 }, { -25.0, 45.0 }, { 95.0, 0.0, -8.0 }, 8.0 },
	{ "calf_l", "foot_l", 0.0, 0.055, 4.0, false, "back", "out", { 0.0, 140.0 }, { -6.0, 6.0 }, { -4.0, 4.0 }, { 120.0, 0.0, 0.0 }, 8.0 },
	{ "calf_r", "foot_r", 0.0, 0.055, 4.0, false, "back", "out", { 0.0, 140.0 }, { -6.0, 6.0 }, { -4.0, 4.0 }, { 120.0, 0.0, 0.0 }, 8.0 },
	{ "foot_l", "ball_l", 0.0, 0.04, 1.0, false, "up", "out", { -35.0, 25.0 }, { -12.0, 12.0 }, { -15.0, 15.0 }, { -10.0, 0.0, 0.0 }, 2.0 },
	{ "foot_r", "ball_r", 0.0, 0.04, 1.0, false, "up", "out", { -35.0, 25.0 }, { -12.0, 12.0 }, { -15.0, 15.0 }, { -10.0, 0.0, 0.0 }, 2.0 },
};
inline constexpr int BONE_COUNT = (int)(sizeof(BONES) / sizeof(BONES[0]));

inline constexpr double LINEAR_DAMP = 0.15;
inline constexpr double ANGULAR_DAMP = 3.0; // a loose limb keeps swinging a body-like moment, not a rag-doll's minutes
inline constexpr double SPRAWL_TIME = 0.35; // s after touching the floor in which the limbs are thrown open before the muscles let go

inline Object *as_obj(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	Object *object = p_value;
	return object != nullptr && ObjectDB::get_instance(object->get_instance_id()) != nullptr ? object : nullptr;
}

inline PhysicalBone3D *body_of(const Dictionary &p_bodies, const String &p_name) {
	return Object::cast_to<PhysicalBone3D>(as_obj(p_bodies.get(p_name, Variant())));
}

} // namespace player_ragdoll_shared

using namespace player_ragdoll_shared;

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

namespace {

double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double dmax(double a, double b) { return a > b ? a : b; }
double dmin(double a, double b) { return a < b ? a : b; }
double dlerp(double a, double b, double t) { return a + (b - a) * t; }
double dwrap(double v, double lo, double hi) {
	const double range = hi - lo;
	if (range == 0.0) {
		return lo;
	}
	return v - range * std::floor((v - lo) / range);
}
double move_toward_d(double from, double to, double delta) { return std::abs(to - from) <= delta ? to : from + (to > from ? delta : -delta); }
double deg2rad(double d) { return Math::deg_to_rad(d); }
double rad2deg(double r) { return Math::rad_to_deg(r); }

constexpr double PI_D = 3.14159265358979323846;

const PlayerRagdoll::BoneSpec BONES[] = {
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
constexpr int BONE_COUNT = (int)(sizeof(BONES) / sizeof(BONES[0]));

constexpr double LINEAR_DAMP = 0.15;
constexpr double ANGULAR_DAMP = 3.0; // a loose limb keeps swinging a body-like moment, not a rag-doll's minutes
constexpr int START_DELAY_FRAMES = 3; // physics frames between posing the skeleton and starting the simulation
constexpr bool REBUILD_AT_START = true; // make the bodies and joints again after the curled pose is set
constexpr bool SOLVER_JOINTS = true; // the joints are 6DOF with the human limits in the solver (Jolt enforces them)
constexpr double JOINT_DAMPING = 0.5;
constexpr double SPRING_DAMPING = 1.5;
constexpr double LIMIT_FREQUENCY = 30.0; // rad/s: how stiff a joint is at the end of its human range (critically damped)
constexpr double JOINT_FRICTION = 3.0; // 1/s: the damping of a joint inside its range when nothing pulls it
constexpr double CURL_DAMPING = 0.9; // damping ratio of the pull towards the curled pose
constexpr double MAX_SPIN_CHANGE = 6.0; // rad/s a joint may add to a body in one frame
constexpr double PELVIS_INERTIA = 0.35;
constexpr double SETTLE_AFTER = 3.0; // s of simulation after which the body is slowly made heavier to move
constexpr double SETTLE_RAMP = 2.0; // s over which the extra damping comes in
constexpr double SETTLE_LINEAR_DAMP = 2.5;
constexpr double SETTLE_ANGULAR_DAMP = 8.0;
constexpr double TONE_HOLD = 0.4; // s
constexpr double TONE_FADE = 1.6; // s
constexpr double TONE_FLOOR = 0.18;
constexpr double LANDED_DROP = 0.7; // m the pelvis has dropped from where the fall began: the body lies
constexpr double LIMP_FLOOR = 0.06; // the share of the muscle pull left once the body lies on the floor
constexpr double LIMP_DROP = 0.4; // m the pelvis has dropped: it is at the floor
constexpr double SPRAWL_TIME = 0.35; // s after touching the floor in which the limbs are thrown open before the muscles let go
constexpr double SPRAWL_CURL = 0.1; // the share of the curled pose the legs and spine keep in the sprawl
constexpr double SPRAWL_FREQUENCY = 9.0; // rad/s
const char *const LIMP_FREE_JOINTS[4] = { "thigh_l", "thigh_r", "upperarm_l", "upperarm_r" }; // joints whose limits are switched off once the body lies limp
constexpr double LIMP_TIME = 0.3; // s over which the muscles let go after touching the floor
constexpr double LANDED_RELEASE = 0.35; // s over which the arm reflex lets go once it lies
constexpr double BREATH_DEGREES = 3.0; // the chest rises and falls (the spine's flex target)
constexpr double BREATH_RATE = 1.9; // rad/s
constexpr double HEAD_TURN_DEGREES = 28.0; // the head turns to one side as the body lies (the neck's twist target)
constexpr double LOOSE_CURL = 0.3; // the share of the curled pose the body unwinds to once it lies
constexpr double LOOSE_FREQUENCY = 3.0; // rad/s: the pull that unwinds it
constexpr double ARM_RELAX_FREQUENCY = 6.0; // rad/s: how firmly the arms go to the relaxed pose
constexpr double ARM_TONE_FLOOR = 0.5; // the arms keep more of the pull than the rest
constexpr double STIR_DEGREES = 5.0;
constexpr double STIR_RATE = 1.3; // rad/s
constexpr double IMPULSE_SPREAD = 0.7; // the share of a start impulse that goes to every body by its mass (the rest hits the chest)
constexpr double GUARD_SECONDS = 1.2;
constexpr double GUARD_FADE = 0.9;
constexpr double REACH_DISTANCE = 1.15; // m from the chest
constexpr double REACH_FORCE = 45.0; // N on each hand
constexpr double GRAB_DISTANCE = 0.16; // m: a hand this close to the wall grabs
constexpr double GRAB_HOLD = 0.9;
constexpr double GRAB_WINDOW = 1.8; // s from the start of the fall in which it reaches
constexpr double LEG_SECONDS = 0.45;
constexpr double LEG_FADE = 0.35;
constexpr double LEG_FREQUENCY = 6.0;
constexpr double LEG_MIN_PELVIS = 0.45;
constexpr double FLOOR_REACH_FORCE = 40.0;
constexpr double FLOOR_CONTACT = 0.14; // m: a hand this close to its floor point is on the floor (the arm braces)
constexpr double BRACE_GAIN = 2.2;
constexpr double IK_STEPS[3] = { 10.0, 4.0, 1.5 }; // deg
constexpr double GUARD_FREQUENCY = 8.0; // rad/s

// the arm of a body that lies: out to the side, the elbow a little bent
const double ARM_LYING_UPPER[3] = { 10.0, 0.0, 55.0 };
const double ARM_LYING_LOWER[3] = { 20.0, 0.0, 0.0 };

struct ArmPose {
	double upper[3];
	double lower[3];
};
// REFLEX: "cover" (the forearms in front of the face, the elbows up), "forward" (a catch), "back" (thrown out and back), "near" (the arm on the side that is falling: down to the ground), "far" (the other arm covers the head)
const ArmPose REFLEX_COVER = { { 90.0, 0.0, 50.0 }, { 125.0, 0.0, 0.0 } };
const ArmPose REFLEX_FORWARD = { { 95.0, 0.0, 5.0 }, { 20.0, 0.0, 0.0 } };
const ArmPose REFLEX_BACK = { { -30.0, 0.0, 60.0 }, { 35.0, 0.0, 0.0 } };
const ArmPose REFLEX_NEAR = { { 30.0, 0.0, 25.0 }, { 15.0, 0.0, 0.0 } };
const ArmPose REFLEX_FAR = { { 90.0, 0.0, 50.0 }, { 125.0, 0.0, 0.0 } };

struct LegPose {
	double thigh[3];
	double calf[3];
};
const LegPose LEG_LEAD_FORWARD = { { 55.0, 0.0, 0.0 }, { 15.0, 0.0, 0.0 } };
const LegPose LEG_TRAIL_FORWARD = { { -5.0, 0.0, 0.0 }, { 60.0, 0.0, 0.0 } };
const LegPose LEG_LEAD_BACK = { { -20.0, 0.0, 0.0 }, { 30.0, 0.0, 0.0 } };
const LegPose LEG_TRAIL_BACK = { { 25.0, 0.0, 0.0 }, { 50.0, 0.0, 0.0 } };
const LegPose LEG_SIDE_NEAR = { { 10.0, 0.0, 35.0 }, { 10.0, 0.0, 0.0 } };
const LegPose LEG_SIDE_FAR = { { 0.0, 0.0, 0.0 }, { 40.0, 0.0, 0.0 } };

struct MixamoName {
	const char *role;
	const char *mixamo;
};
const MixamoName MIXAMO[] = { { "pelvis", "Hips" }, { "spine_01", "Spine" }, { "spine_02", "Spine1" }, { "spine_03", "Spine2" }, { "neck_01", "Neck" }, { "Head", "Head" },
	{ "upperarm_l", "LeftArm" }, { "lowerarm_l", "LeftForeArm" }, { "hand_l", "LeftHand" }, { "thigh_l", "LeftUpLeg" }, { "calf_l", "LeftLeg" }, { "foot_l", "LeftFoot" }, { "ball_l", "LeftToeBase" },
	{ "upperarm_r", "RightArm" }, { "lowerarm_r", "RightForeArm" }, { "hand_r", "RightHand" }, { "thigh_r", "RightUpLeg" }, { "calf_r", "RightLeg" }, { "foot_r", "RightFoot" }, { "ball_r", "RightToeBase" } };

bool is_arm_bone(const String &p_bone) {
	return p_bone == "upperarm_l" || p_bone == "upperarm_r" || p_bone == "lowerarm_l" || p_bone == "lowerarm_r";
}
bool is_leg_bone(const String &p_bone) {
	return p_bone == "thigh_l" || p_bone == "thigh_r" || p_bone == "calf_l" || p_bone == "calf_r";
}

Vector3 pose_vector(const double p_pose[3]) {
	return Vector3((real_t)p_pose[0], (real_t)p_pose[1], (real_t)p_pose[2]);
}

Object *as_obj(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	Object *object = p_value;
	return object != nullptr && ObjectDB::get_instance(object->get_instance_id()) != nullptr ? object : nullptr;
}

PhysicalBone3D *body_of(const Dictionary &p_bodies, const String &p_name) {
	return Object::cast_to<PhysicalBone3D>(as_obj(p_bodies.get(p_name, Variant())));
}

} // namespace

void PlayerRagdoll::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_skeleton"), &PlayerRagdoll::get_skeleton);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "skeleton", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_skeleton");
	ClassDB::bind_method(D_METHOD("get_simulator"), &PlayerRagdoll::get_simulator);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "simulator", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_simulator");
	ClassDB::bind_method(D_METHOD("get_bodies"), &PlayerRagdoll::get_bodies);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "bodies", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_bodies");
	ClassDB::bind_method(D_METHOD("get_rig"), &PlayerRagdoll::get_rig);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "rig", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_rig");
	ClassDB::bind_method(D_METHOD("get_final_pose"), &PlayerRagdoll::get_final_pose);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "final_pose", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_final_pose");
	ClassDB::bind_method(D_METHOD("get_curl_strength"), &PlayerRagdoll::get_curl_strength);
	ClassDB::bind_method(D_METHOD("set_curl_strength", "value"), &PlayerRagdoll::set_curl_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_strength", "get_curl_strength");
	ClassDB::bind_method(D_METHOD("get_curl_pose_strength"), &PlayerRagdoll::get_curl_pose_strength);
	ClassDB::bind_method(D_METHOD("set_curl_pose_strength", "value"), &PlayerRagdoll::set_curl_pose_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_pose_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_pose_strength", "get_curl_pose_strength");
	ClassDB::bind_method(D_METHOD("get_curl_pose_strength_neck"), &PlayerRagdoll::get_curl_pose_strength_neck);
	ClassDB::bind_method(D_METHOD("set_curl_pose_strength_neck", "value"), &PlayerRagdoll::set_curl_pose_strength_neck);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_pose_strength_neck", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_pose_strength_neck", "get_curl_pose_strength_neck");
	ClassDB::bind_method(D_METHOD("get_grabs"), &PlayerRagdoll::get_grabs);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "grabs", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_grabs");
	ClassDB::bind_method(D_METHOD("get_reach_enabled"), &PlayerRagdoll::get_reach_enabled);
	ClassDB::bind_method(D_METHOD("set_reach_enabled", "value"), &PlayerRagdoll::set_reach_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reach_enabled", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_reach_enabled", "get_reach_enabled");
	ClassDB::bind_method(D_METHOD("get_floor_catches"), &PlayerRagdoll::get_floor_catches);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "floor_catches", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_floor_catches");
	ClassDB::bind_method(D_METHOD("get_guard_strength"), &PlayerRagdoll::get_guard_strength);
	ClassDB::bind_method(D_METHOD("set_guard_strength", "value"), &PlayerRagdoll::set_guard_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "guard_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_guard_strength", "get_guard_strength");
	ClassDB::bind_method(D_METHOD("get_limp"), &PlayerRagdoll::get_limp);
	ClassDB::bind_method(D_METHOD("set_limp", "value"), &PlayerRagdoll::set_limp);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "limp", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_limp", "get_limp");

	ClassDB::bind_method(D_METHOD("lying_seconds"), &PlayerRagdoll::lying_seconds);
	ClassDB::bind_method(D_METHOD("ik_check"), &PlayerRagdoll::ik_check);
	ClassDB::bind_method(D_METHOD("is_active"), &PlayerRagdoll::is_active);
	ClassDB::bind_method(D_METHOD("build", "skeleton", "exceptions"), &PlayerRagdoll::build, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("step", "delta"), &PlayerRagdoll::step);
	ClassDB::bind_method(D_METHOD("start", "velocity", "impulse"), &PlayerRagdoll::start, DEFVAL(Vector3()), DEFVAL(Vector3()));
	ClassDB::bind_method(D_METHOD("stop"), &PlayerRagdoll::stop);
	ClassDB::bind_method(D_METHOD("joint_angles"), &PlayerRagdoll::joint_angles);
	ClassDB::bind_method(D_METHOD("_cache_final_pose"), &PlayerRagdoll::_cache_final_pose);
	ClassDB::bind_method(D_METHOD("pose_of", "bone_index"), &PlayerRagdoll::pose_of);
	ClassDB::bind_static_method("PlayerRagdoll", D_METHOD("decompose", "in_joint"), &PlayerRagdoll::decompose);
	ClassDB::bind_method(D_METHOD("dispose"), &PlayerRagdoll::dispose);
}

// ---------------------------------------------------------------------------------------------------------
// the rig table

PlayerRagdoll::RigEntry *PlayerRagdoll::_rig_entry(const String &p_bone) {
	for (RigEntry &entry : rig_entries) {
		if (entry.bone == p_bone) {
			return &entry;
		}
	}
	return nullptr;
}

const PlayerRagdoll::RigEntry *PlayerRagdoll::_rig_entry(const String &p_bone) const {
	for (const RigEntry &entry : rig_entries) {
		if (entry.bone == p_bone) {
			return &entry;
		}
	}
	return nullptr;
}

Dictionary PlayerRagdoll::_spec_dictionary(const BoneSpec &p_spec) const {
	Dictionary spec;
	spec["bone"] = String(p_spec.bone);
	if (p_spec.child != nullptr) {
		spec["child"] = String(p_spec.child);
	} else {
		spec["length"] = p_spec.length;
	}
	spec["radius"] = p_spec.radius;
	spec["mass"] = p_spec.mass;
	if (p_spec.root) {
		spec["root"] = true;
		return spec;
	}
	spec["flex"] = String(p_spec.flex);
	spec["swing"] = String(p_spec.swing);
	Array x, y, z, fetal;
	x.push_back(p_spec.x[0]);
	x.push_back(p_spec.x[1]);
	y.push_back(p_spec.y[0]);
	y.push_back(p_spec.y[1]);
	z.push_back(p_spec.z[0]);
	z.push_back(p_spec.z[1]);
	fetal.push_back(p_spec.fetal[0]);
	fetal.push_back(p_spec.fetal[1]);
	fetal.push_back(p_spec.fetal[2]);
	spec["x"] = x;
	spec["y"] = y;
	spec["z"] = z;
	spec["fetal"] = fetal;
	spec["k"] = p_spec.k;
	return spec;
}

Dictionary PlayerRagdoll::get_rig() const {
	Dictionary out;
	for (const RigEntry &entry : rig_entries) {
		Dictionary item;
		item["joint_basis"] = entry.joint_basis;
		item["spec"] = _spec_dictionary(*entry.spec);
		item["z_sign"] = entry.z_sign;
		item["rest_pose"] = entry.rest_pose;
		item["inertia"] = entry.inertia;
		item["axial"] = entry.axial;
		item["length"] = entry.length;
		item["twist_neutral"] = entry.twist_neutral;
		out[entry.bone] = item;
	}
	return out;
}

// The names the table's roles have on this skeleton (the roles themselves, else the Mixamo names with the prefix the rig uses).
void PlayerRagdoll::_map_names() {
	_names.clear();
	_roles.clear();
	for (const MixamoName &entry : MIXAMO) {
		if (skeleton->find_bone(entry.role) >= 0) {
			continue;
		}
		for (const char *prefix : { "mixamorig_", "mixamorig:", "mixamorig" }) {
			const String candidate = String(prefix) + String(entry.mixamo);
			if (skeleton->find_bone(candidate) >= 0) {
				_names[String(entry.role)] = candidate;
				_roles[candidate] = String(entry.role);
				break;
			}
		}
	}
}

String PlayerRagdoll::_skeleton_name(const String &p_role) const {
	return String(_names.get(p_role, p_role));
}

int PlayerRagdoll::_bone(const String &p_role) const {
	return skeleton->find_bone(_skeleton_name(p_role));
}

String PlayerRagdoll::_role_of_bone(int p_bone_index) const {
	const String name = skeleton->get_bone_name(p_bone_index);
	return String(_roles.get(name, name));
}

// How much of the protective reflex is on now: 1 while the body falls, fading to 0 (earlier when the body is nearly still: a body that has landed stops reaching).
double PlayerRagdoll::_guard_weight() const {
	return guard_strength * dclamp(1.0 - (_time_active - GUARD_SECONDS) / GUARD_FADE, 0.0, 1.0) * _gate * dclamp(1.0 - _landed_for / LANDED_RELEASE, 0.0, 1.0);
}

// Works out the fall: the direction the body goes / leans in the body's frame and the blow's strength, from the bodies' own motion (smoothed).
void PlayerRagdoll::_update_reflex(double p_delta) {
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	PhysicalBone3D *head = body_of(bodies, "Head");
	if (pelvis == nullptr || head == nullptr) {
		return;
	}
	const Vector3 velocity = pelvis->get_linear_velocity();
	if (_time_active > 0.5 && (double)pelvis->get_global_position().y < _start_pelvis_y - LANDED_DROP) { // (the pelvis is down at the floor: the body has landed, the arms let go)
		_landed_for += p_delta;
	}
	if (_time_active > 0.4 && ((double)pelvis->get_global_position().y < _start_pelvis_y - LIMP_DROP || (_time_active > 0.8 && velocity.length() < 0.6f))) { // (it touches the floor, or has come to rest: the muscles let go)
		_limp_for += p_delta;
	}
	if (!_limits_eased && _limp_for > SPRAWL_TIME) { // (the hips' limit windows sit against the pose the body lands in, so a limp leg stays up where it fell: let the hips go free, the knees keep their limits)
		_limits_eased = true;
		for (const char *joint_name : LIMP_FREE_JOINTS) {
			if (PhysicalBone3D *joint = body_of(bodies, joint_name)) {
				for (const char *ax : { "x", "y", "z" }) {
					joint->set(String("joint_constraints/") + ax + "/angular_limit_enabled", false);
				}
			}
		}
	}
	const Vector3 lean = head->get_global_position() - pelvis->get_global_position();
	const Vector3 heading = Vector3(velocity.x, 0.0f, velocity.z) * 0.4f + Vector3(lean.x, 0.0f, lean.z) * 3.0f;
	const double impact = dclamp((double)velocity.length() / 10.0, 0.0, 1.0);
	Vector3 wanted(0.0f, 0.0f, (real_t)impact);
	if (heading.length() > 0.05f) {
		const Vector3 direction = heading.normalized();
		wanted = Vector3(direction.dot(_facing), direction.dot(_facing.cross(Vector3(0, 1, 0))), (real_t)impact);
	}
	_reflex = _reflex.lerp(wanted, 0.25f);
	PhysicalBone3D *foot_l = body_of(bodies, "foot_l");
	PhysicalBone3D *foot_r = body_of(bodies, "foot_r");
	if (foot_l != nullptr && foot_r != nullptr && heading.length() > 0.05f) {
		const Vector3 way = heading.normalized();
		_lead = foot_l->get_global_position().dot(way) >= foot_r->get_global_position().dot(way) ? "l" : "r";
	}
	_gate = _time_active < 0.5 ? 1.0 : dclamp(((double)velocity.length() - 0.4) / 1.0, 0.0, 1.0);
}

void PlayerRagdoll::_free_holds() {
	for (const Hold &hold : _holds) {
		if (Node *joint = Object::cast_to<Node>(ObjectDB::get_instance(hold.joint_id))) {
			joint->queue_free();
		}
	}
	_holds.clear();
}

// The hands reach for a wall in the way of the fall and hold on to it (see REACH_DISTANCE).
void PlayerRagdoll::_update_reach(double p_delta) {
	_ik_clear(); // (the targets are set again below while there is something to reach)
	for (size_t i = 0; i < _holds.size();) {
		_holds[i].left -= p_delta;
		if (_holds[i].left <= 0.0 || _time_active > GRAB_WINDOW + GRAB_HOLD + 1.0) {
			if (Node *joint = Object::cast_to<Node>(ObjectDB::get_instance(_holds[i].joint_id))) {
				joint->queue_free();
			}
			_holds.erase(_holds.begin() + (long)i);
		} else {
			i++;
		}
	}
	PhysicalBone3D *chest = body_of(bodies, "spine_03");
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	if (_time_active > GRAB_WINDOW || !reach_enabled || chest == nullptr || pelvis == nullptr) {
		return;
	}
	const Vector3 velocity = pelvis->get_linear_velocity();
	Vector3 heading(velocity.x, 0.0f, velocity.z);
	const Vector3 lean = body_of(bodies, "Head")->get_global_position() - pelvis->get_global_position();
	heading += Vector3(lean.x, 0.0f, lean.z) * 2.0f;
	const bool falling = velocity.y < -0.8f && _height_above_ground(chest->get_global_position()) > 0.7; // (dropping off an edge: it reaches back for the face it left)
	if ((heading.length() < 0.5f && !falling) || _holds.size() >= 2) {
		return;
	}
	const Vector3 direction = heading.length() >= 0.5f ? heading.normalized() : Vector3();
	TypedArray<RID> excluded;
	const Array body_names = bodies.keys();
	for (int i = 0; i < body_names.size(); i++) {
		excluded.push_back(body_of(bodies, body_names[i])->get_rid());
	}
	for (const uint64_t id : _exceptions) {
		if (CollisionObject3D *exception = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(id))) {
			excluded.push_back(exception->get_rid());
		}
	}
	std::vector<Vector3> candidates;
	if (direction != Vector3()) {
		candidates.push_back(direction);
	}
	if (falling) { // (and the faces to the sides of a straight drop)
		if (direction != Vector3()) {
			candidates.push_back(-direction);
			candidates.push_back((-direction + Vector3(0, -1, 0)).normalized()); // (back and down: the top of the ledge it fell off)
		} else {
			candidates.push_back(Vector3(0, 0, -1));
			candidates.push_back(Vector3(0, 0, 1));
			candidates.push_back(Vector3(-1, 0, 0));
			candidates.push_back(Vector3(1, 0, 0));
		}
	}
	Dictionary found;
	double reach_up = 0.0;
	PhysicsDirectSpaceState3D *space = skeleton->get_world_3d()->get_direct_space_state();
	for (const Vector3 &candidate : candidates) {
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(chest->get_global_position(),
				chest->get_global_position() + candidate * (real_t)(candidate.y < 0.0f ? REACH_DISTANCE * 1.3 : REACH_DISTANCE), 1);
		query->set_exclude(excluded);
		const Dictionary hit = space->intersect_ray(query);
		const bool is_ledge_top = candidate.y < 0.0f && !hit.is_empty() &&
				(double)((Vector3)hit["position"]).y > (double)chest->get_global_position().y - _height_above_ground(chest->get_global_position()) + 0.5; // (a surface well above the ground under the body: a ledge, not the floor)
		if (!hit.is_empty() && (std::abs((double)((Vector3)hit["normal"]).y) <= 0.6 || is_ledge_top)) {
			found = hit;
			reach_up = (candidate != direction && candidate.y >= 0.0f) ? 0.35 : 0.0; // (a face it is falling away from is held above the chest)
			break;
		}
	}
	if (found.is_empty()) {
		if (direction != Vector3()) {
			_reach_floor(chest, direction, excluded, p_delta);
		}
		return;
	}
	_brace = move_toward_d(_brace, 0.0, p_delta * 4.0);
	const Vector3 wall_point = (Vector3)found["position"] + Vector3(0, 1, 0) * (real_t)reach_up;
	const Vector3 wall_normal = found["normal"];
	const Vector3 sideways = wall_normal.cross(Vector3(0, 1, 0)).normalized() * 0.22f;
	for (const char *hand_role : { "hand_l", "hand_r" }) {
		bool already = false;
		for (const Hold &hold : _holds) {
			already = already || hold.hand == String(hand_role);
		}
		PhysicalBone3D *hand = body_of(bodies, hand_role);
		if (already || hand == nullptr) {
			continue;
		}
		const bool left = String(hand_role) == "hand_l";
		const Vector3 target = wall_point + wall_normal * 0.03f + (left ? sideways : -sideways);
		_ik[left ? 0 : 1].has_target = true;
		_ik[left ? 0 : 1].target = target;
		const Vector3 gap = target - hand->get_global_position();
		if (gap.length() < GRAB_DISTANCE) {
			PinJoint3D *joint = memnew(PinJoint3D);
			skeleton->add_child(joint);
			joint->set_global_position(hand->get_global_position());
			joint->set_node_a(joint->get_path_to(hand));
			joint->set_node_b(joint->get_path_to(Object::cast_to<Node>((Object *)found["collider"])));
			Hold hold;
			hold.joint_id = joint->get_instance_id();
			hold.left = GRAB_HOLD;
			hold.hand = hand_role;
			_holds.push_back(hold);
			grabs++;
		} else {
			hand->apply_central_impulse(gap.normalized() * (real_t)(REACH_FORCE * p_delta));
		}
	}
}

// The legs' catch: on for the first LEG_SECONDS while the pelvis is high.
double PlayerRagdoll::_leg_weight() const {
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	if (pelvis == nullptr || _height_above_ground(pelvis->get_global_position()) < LEG_MIN_PELVIS) {
		return 0.0;
	}
	return guard_strength * dclamp(1.0 - (_time_active - LEG_SECONDS) / LEG_FADE, 0.0, 1.0) * _gate;
}

// How far above the ground a point is (a ray down; 99 m when there is none within 30 m).
double PlayerRagdoll::_height_above_ground(const Vector3 &p_point) const {
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_point + Vector3(0, 1, 0) * 0.2f, p_point + Vector3(0, -1, 0) * 30.0f, 1);
	TypedArray<RID> excluded;
	const Array body_names = bodies.keys();
	for (int i = 0; i < body_names.size(); i++) {
		excluded.push_back(body_of(bodies, body_names[i])->get_rid());
	}
	for (const uint64_t id : _exceptions) {
		if (CollisionObject3D *exception = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(id))) {
			excluded.push_back(exception->get_rid());
		}
	}
	query->set_exclude(excluded);
	const Dictionary found = skeleton->get_world_3d()->get_direct_space_state()->intersect_ray(query);
	return !found.is_empty() ? (double)p_point.y - (double)((Vector3)found["position"]).y : 99.0;
}

Vector3 PlayerRagdoll::_reflex_leg_pose(const String &p_bone) const {
	const bool thigh = p_bone.begins_with("thigh");
	const String mine = p_bone.ends_with("_l") ? "l" : "r";
	const bool is_lead = mine == _lead;
	const double forward = dmax((double)_reflex.x, 0.0);
	const double back = dmax(-(double)_reflex.x, 0.0);
	const double sideways = std::abs((double)_reflex.y);
	const double near = ((_reflex.y > 0.0f) == (mine == "r")) ? sideways : 0.0; // (the right leg is on the side of +y)
	const double far = sideways - near;
	const double total = forward + back + sideways;
	const auto pick = [&](const LegPose &p_pose) { return pose_vector(thigh ? p_pose.thigh : p_pose.calf); };
	if (total < 0.05) {
		return pick(LEG_TRAIL_FORWARD);
	}
	Vector3 pose;
	pose += pick(is_lead ? LEG_LEAD_FORWARD : LEG_TRAIL_FORWARD) * (real_t)(forward / total);
	pose += pick(is_lead ? LEG_LEAD_BACK : LEG_TRAIL_BACK) * (real_t)(back / total);
	pose += pick(LEG_SIDE_NEAR) * (real_t)(near / total);
	pose += pick(LEG_SIDE_FAR) * (real_t)(far / total);
	return pose;
}

// The hands go to the floor (nothing is pinned: the arms take the weight like props): each arm whose shoulder is within an arm's length of the floor puts its hand on the floor just
// ahead of the shoulder (the arm IK finds the angles; a little impulse helps it); `_brace` stiffens the arms once a hand is down.
void PlayerRagdoll::_reach_floor(PhysicalBone3D *p_chest, const Vector3 &p_direction, const TypedArray<RID> &p_excluded, double p_delta) {
	const Vector3 sideways = p_direction.cross(Vector3(0, 1, 0)).normalized() * 0.2f;
	double down = 0.0;
	PhysicsDirectSpaceState3D *space = skeleton->get_world_3d()->get_direct_space_state();
	for (const char *hand_role : { "hand_l", "hand_r" }) {
		PhysicalBone3D *hand = body_of(bodies, hand_role);
		if (hand == nullptr) {
			continue;
		}
		const String side = String(hand_role) == "hand_l" ? "l" : "r";
		const String upper_name = "upperarm_" + side;
		const double arm_reach = _rig_entry(upper_name)->length + _rig_entry("lowerarm_" + side)->length;
		const Vector3 shoulder = body_of(bodies, upper_name)->get_global_position();
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(shoulder, shoulder + Vector3(0, -1, 0) * 3.0f, 1);
		query->set_exclude(p_excluded);
		const Dictionary found = space->intersect_ray(query);
		if (found.is_empty() || (double)((Vector3)found["normal"]).y < 0.6 || (double)shoulder.y - (double)((Vector3)found["position"]).y > arm_reach * 1.8) {
			continue;
		}
		const Vector3 target = (Vector3)found["position"] + Vector3(0, 1, 0) * 0.05f + p_direction * 0.2f + (side == "r" ? sideways : -sideways) * 0.5f;
		_ik[side == "l" ? 0 : 1].has_target = true;
		_ik[side == "l" ? 0 : 1].target = target;
		const Vector3 gap = target - hand->get_global_position();
		if (gap.length() < FLOOR_CONTACT) {
			down = 1.0;
			floor_catches++;
		} else {
			hand->apply_central_impulse(gap.normalized() * (real_t)(FLOOR_REACH_FORCE * p_delta));
		}
	}
	_brace = move_toward_d(_brace, down, p_delta * 8.0);
}

// The rotation of a joint for flex `p_flex` and swing `p_swing` (deg), twist 0, as the pose code builds it.
Basis PlayerRagdoll::_joint_rotation(double p_flex, double p_swing, double p_z_sign) {
	const Vector3 vector((real_t)deg2rad(p_flex), 0.0f, (real_t)(deg2rad(p_swing) * p_z_sign));
	return vector.length() > 0.0001f ? Basis(Quaternion(vector.normalized(), vector.length())) : Basis();
}

// Where the hand of `p_side` ("l" / "r") is for these angles, from the chest's present turn (world).
Vector3 PlayerRagdoll::_hand_at(const String &p_side, double p_upper_flex, double p_upper_swing, double p_elbow) const {
	const String upper_name = "upperarm_" + p_side;
	const String lower_name = "lowerarm_" + p_side;
	const Basis skeleton_basis = skeleton->get_global_transform().basis.orthonormalized();
	PhysicalBone3D *chest = body_of(bodies, "spine_03");
	const Basis chest_rest = skeleton_basis * _rig_entry("spine_03")->rest_pose.basis;
	const Basis chest_turn = chest->get_global_transform().basis.orthonormalized() * chest_rest.inverse();
	const RigEntry *upper = _rig_entry(upper_name);
	const RigEntry *lower = _rig_entry(lower_name);
	const Basis upper_joint = skeleton_basis * upper->joint_basis;
	const Basis lower_joint = skeleton_basis * lower->joint_basis;
	const Basis upper_rotation = _joint_rotation(p_upper_flex, p_upper_swing, upper->z_sign);
	const Basis lower_rotation = _joint_rotation(p_elbow, 0.0, lower->z_sign);
	const Vector3 shoulder = body_of(bodies, upper_name)->get_global_position();
	const Vector3 upper_direction = chest_turn.xform(upper_joint.xform(upper_rotation.xform(Vector3(0, 1, 0))));
	const Vector3 elbow = shoulder + upper_direction * (real_t)upper->length;
	const Vector3 lower_direction = chest_turn.xform((upper_joint * upper_rotation * upper_joint.inverse()).xform(lower_joint.xform(lower_rotation.xform(Vector3(0, 1, 0)))));
	return elbow + lower_direction * (real_t)lower->length;
}

void PlayerRagdoll::_ik_clear() {
	for (IkEntry &entry : _ik) {
		entry.has_target = false;
		entry.target = Vector3(INFINITY, INFINITY, INFINITY);
	}
}

// One coordinate-descent pass (three step sizes) for every arm that has a target.
void PlayerRagdoll::_ik_update() {
	if (body_of(bodies, "spine_03") == nullptr) {
		return;
	}
	for (int side_index = 0; side_index < 2; side_index++) {
		IkEntry &entry = _ik[side_index];
		if (!entry.has_target) {
			continue;
		}
		const String side = side_index == 0 ? "l" : "r";
		Vector3 angles = entry.angles;
		double best = (double)(_hand_at(side, angles.x, angles.y, angles.z) - entry.target).length();
		for (const double step : IK_STEPS) {
			for (int axis = 0; axis < 3; axis++) {
				for (const double direction : { -1.0, 1.0 }) {
					Vector3 trial = angles;
					trial[axis] += (real_t)(direction * step);
					const double lo = axis == 0 ? -60.0 : (axis == 1 ? -100.0 : 0.0); // IK_LIMITS: flex, swing, elbow
					const double hi = axis == 0 ? 100.0 : (axis == 1 ? 70.0 : 145.0);
					trial[axis] = (real_t)dclamp(trial[axis], lo, hi);
					const double error = (double)(_hand_at(side, trial.x, trial.y, trial.z) - entry.target).length();
					if (error < best) {
						best = error;
						angles = trial;
					}
				}
			}
		}
		entry.angles = angles;
		entry.error = best;
	}
}

// Debug: the forward kinematics against the real hand (the ragdoll's own joint angles).
String PlayerRagdoll::ik_check() const {
	String out;
	const Dictionary angles = joint_angles();
	for (const char *side : { "l", "r" }) {
		const Vector3 upper = angles.get(String("upperarm_") + side, Vector3());
		const Vector3 lower = angles.get(String("lowerarm_") + side, Vector3());
		const Vector3 predicted = _hand_at(side, upper.x, upper.z, lower.x);
		const Vector3 actual = body_of(bodies, String("hand_") + side)->get_global_position();
		out += String(side) + ": predicted " + String(Variant(predicted)) + " actual " + String(Variant(actual)) + " error " + String::num((double)predicted.distance_to(actual), 3) + "; ";
	}
	return out;
}

Vector3 PlayerRagdoll::_reflex_pose(const String &p_bone) const {
	const bool upper_kind = p_bone.begins_with("upperarm");
	const IkEntry &ik_entry = _ik[p_bone.ends_with("_r") ? 1 : 0];
	if (ik_entry.has_target) { // (a point to reach: the arm's own angles for it)
		return upper_kind ? Vector3(ik_entry.angles.x, 0.0f, ik_entry.angles.y) : Vector3(ik_entry.angles.z, 0.0f, 0.0f);
	}
	const double side = p_bone.ends_with("_r") ? 1.0 : -1.0;
	const double forward = dmax((double)_reflex.x, 0.0);
	const double back = dmax(-(double)_reflex.x, 0.0);
	const double sideways = std::abs((double)_reflex.y);
	const double near = (double)_reflex.y * side > 0.0 ? sideways : 0.0;
	const double far = (double)_reflex.y * side < 0.0 ? sideways : 0.0;
	const double total = forward + back + near + far;
	const auto pick = [&](const ArmPose &p_pose) { return pose_vector(upper_kind ? p_pose.upper : p_pose.lower); };
	const Vector3 cover = pick(REFLEX_COVER);
	if (total < 0.05) {
		return cover;
	}
	Vector3 brace;
	brace += pick(REFLEX_FORWARD) * (real_t)(forward / total);
	brace += pick(REFLEX_BACK) * (real_t)(back / total);
	brace += pick(REFLEX_NEAR) * (real_t)(near / total);
	brace += pick(REFLEX_FAR) * (real_t)(far / total);
	const double hard = dclamp(0.1 + 0.9 * (double)_reflex.z * (double)_reflex.z, 0.0, 1.0); // (a slow fall catches itself; only a hard blow goes all to the head)
	return brace.lerp(cover, (real_t)hard);
}

// Builds the bodies and joints under `p_skeleton`. `p_exceptions` are the bodies the ragdoll must not collide with (the player's own capsule).
bool PlayerRagdoll::build(Skeleton3D *p_skeleton, const Array &p_exceptions) {
	skeleton = p_skeleton;
	_map_names();
	_exceptions.clear();
	for (int i = 0; i < p_exceptions.size(); i++) {
		if (Object *exception = as_obj(p_exceptions[i])) {
			_exceptions.push_back(exception->get_instance_id());
		}
	}
	simulator = memnew(PhysicalBoneSimulator3D);
	simulator->set_name("RagdollSimulator");
	skeleton->add_child(simulator);
	skeleton->connect("skeleton_updated", Callable(this, "_cache_final_pose"));
	const Dictionary frame = _rest_frame();
	if (frame.is_empty()) {
		return false;
	}
	for (int spec_index = 0; spec_index < BONE_COUNT; spec_index++) {
		const BoneSpec &spec = BONES[spec_index];
		const String bone_name = spec.bone;
		const int bone_index = _bone(bone_name);
		if (bone_index < 0) {
			continue;
		}
		PhysicalBone3D *body = memnew(PhysicalBone3D);
		body->set_name(String("Ragdoll_") + bone_name);
		body->set("bone_name", _skeleton_name(bone_name));
		simulator->add_child(body);
		body->set_mass((real_t)spec.mass);
		body->set_friction(1.0f);
		body->set_bounce(0.0f);
		body->set_linear_damp_mode(PhysicalBone3D::DAMP_MODE_REPLACE);
		body->set_linear_damp((real_t)LINEAR_DAMP);
		body->set_angular_damp_mode(PhysicalBone3D::DAMP_MODE_REPLACE);
		body->set_angular_damp((real_t)ANGULAR_DAMP);
		const Transform3D rest = skeleton->get_bone_global_rest(bone_index);
		const Vector3 direction = _bone_direction(bone_name, spec, rest);
		const double length = _bone_length(spec, rest);
		CollisionShape3D *shape = memnew(CollisionShape3D);
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		capsule->set_radius((real_t)spec.radius);
		capsule->set_height((real_t)dmax(length, (double)capsule->get_radius() * 2.0 + 0.01));
		shape->set_shape(capsule);
		const Vector3 local_direction = rest.basis.inverse().xform(direction);
		shape->set_transform(Transform3D(Basis(Quaternion(Vector3(0, 1, 0), local_direction)), local_direction * (real_t)(length * 0.5)));
		if (spec.root) { // the pelvis: a wide body centred a little above the hip joint
			Ref<BoxShape3D> box;
			box.instantiate();
			box->set_size(Vector3(0.34f, 0.2f, 0.22f));
			shape->set_shape(box);
			shape->set_transform(Transform3D(Basis(), rest.basis.inverse().xform(Vector3(0.0f, 0.05f, 0.0f))));
		}
		body->add_child(shape);
		for (const uint64_t id : _exceptions) {
			if (Node *exception = Object::cast_to<Node>(ObjectDB::get_instance(id))) {
				body->add_collision_exception_with(exception);
			}
		}
		if (spec.root) {
			body->set_joint_type(PhysicalBone3D::JOINT_TYPE_NONE);
			bodies[bone_name] = body;
			continue;
		}
		_set_joint(body, spec, rest, direction, frame, bone_name, length);
		bodies[bone_name] = body;
	}
	return true;
}

// Up / forward / left of the rig, from the rest pose (the bones' own orientation does not matter).
Dictionary PlayerRagdoll::_rest_frame() const {
	const int thigh_l = _bone("thigh_l");
	const int thigh_r = _bone("thigh_r");
	const int foot_l = _bone("foot_l");
	const int ball_l = _bone("ball_l");
	if (thigh_l < 0 || thigh_r < 0 || foot_l < 0 || ball_l < 0) {
		return Dictionary();
	}
	Vector3 left = skeleton->get_bone_global_rest(thigh_l).origin - skeleton->get_bone_global_rest(thigh_r).origin;
	left = Vector3(left.x, 0.0f, left.z).normalized();
	Vector3 forward = skeleton->get_bone_global_rest(ball_l).origin - skeleton->get_bone_global_rest(foot_l).origin;
	forward = Vector3(forward.x, 0.0f, forward.z).normalized();
	Dictionary frame;
	frame["up"] = Vector3(0, 1, 0);
	frame["forward"] = forward;
	frame["left"] = left;
	return frame;
}

Vector3 PlayerRagdoll::_bone_direction(const String &p_bone, const BoneSpec &p_spec, const Transform3D &p_rest) const {
	if (p_spec.child != nullptr) {
		const int child = _bone(p_spec.child);
		if (child >= 0) {
			const Vector3 to_child = skeleton->get_bone_global_rest(child).origin - p_rest.origin;
			if (to_child.length() > 0.001f) {
				return to_child.normalized();
			}
		}
	}
	if (p_bone.begins_with("hand")) {
		return p_bone.ends_with("_l") ? Vector3(1, 0, 0) : Vector3(-1, 0, 0);
	}
	return Vector3(0, 1, 0);
}

double PlayerRagdoll::_bone_length(const BoneSpec &p_spec, const Transform3D &p_rest) const {
	if (p_spec.child != nullptr) {
		const int child = _bone(p_spec.child);
		if (child >= 0) {
			return dmax((double)(skeleton->get_bone_global_rest(child).origin - p_rest.origin).length(), 0.05);
		}
	}
	return p_spec.length > 0.0 ? p_spec.length : 0.15;
}

Vector3 PlayerRagdoll::_target(const String &p_name, const Dictionary &p_frame, const String &p_bone) {
	const bool left_side = p_bone.ends_with("_l");
	if (p_name == "fwd") {
		return p_frame["forward"];
	}
	if (p_name == "back") {
		return -(Vector3)p_frame["forward"];
	}
	if (p_name == "up") {
		return Vector3(0, 1, 0);
	}
	if (p_name == "out") {
		return left_side ? (Vector3)p_frame["left"] : -(Vector3)p_frame["left"];
	}
	return p_frame["left"];
}

void PlayerRagdoll::_set_joint(PhysicalBone3D *p_body, const BoneSpec &p_spec, const Transform3D &p_rest, const Vector3 &p_direction, const Dictionary &p_frame, const String &p_bone, double p_length) {
	p_body->set_joint_type(SOLVER_JOINTS ? PhysicalBone3D::JOINT_TYPE_6DOF : PhysicalBone3D::JOINT_TYPE_PIN); // 6DOF: the physics engine holds the limits
	const Vector3 flex_target = _target(p_spec.flex, p_frame, p_bone);
	const Vector3 swing_target = _target(p_spec.swing, p_frame, p_bone);
	Vector3 axis_x = p_direction.cross(flex_target);
	if (axis_x.length() < 0.2f) { // the bone points along its flex target (a foot's toes, an arm held forward): bend about the sideways axis instead
		axis_x = p_direction.cross(Vector3(0, 1, 0));
	}
	axis_x = axis_x.normalized();
	const Vector3 axis_z = axis_x.cross(p_direction).normalized();
	const Basis joint_basis = Basis(axis_x, p_direction, axis_z);
	// positive z turns the bone towards -x: flip when that is away from the swing target, so that "swing" is positive towards it
	const double z_sign = (-axis_x).dot(swing_target) >= 0.0f ? 1.0 : -1.0;
	const double radius = p_spec.radius;
	const double inertia = p_spec.mass * (p_length * p_length / 3.0 + radius * radius * 0.25); // a rod about its end
	const double axial = p_spec.mass * radius * radius * 0.5; // about its own axis (twist): a thin limb has little
	if (SOLVER_JOINTS) {
		p_body->set_joint_offset(Transform3D(p_rest.basis.inverse() * joint_basis, Vector3()));
		for (const char *linear : { "x", "y", "z" }) { // the joints do not pull apart
			const String prefix = String("joint_constraints/") + linear + "/";
			p_body->set(prefix + String("linear_limit_enabled"), true);
			p_body->set(prefix + String("linear_limit_upper"), 0.0);
			p_body->set(prefix + String("linear_limit_lower"), 0.0);
		}
	}
	RigEntry entry;
	entry.bone = p_bone;
	entry.spec = &p_spec;
	entry.joint_basis = joint_basis;
	entry.z_sign = z_sign;
	entry.rest_pose = p_rest;
	entry.inertia = inertia;
	entry.axial = axial;
	entry.length = p_length;
	rig_entries.push_back(entry);
}

String PlayerRagdoll::_body_parent_name(const String &p_bone) const {
	int parent = skeleton->get_bone_parent(_bone(p_bone));
	while (parent >= 0) {
		if (bodies.has(_role_of_bone(parent))) {
			return _role_of_bone(parent);
		}
		parent = skeleton->get_bone_parent(parent);
	}
	return String();
}

void PlayerRagdoll::step(double p_delta) {
	if (_pending_frames > 0) {
		_pending_frames--;
		if (_pending_frames == 0) {
			_begin_simulation();
		}
		return;
	}
	if (!_active) {
		return;
	}
	_time_active += p_delta;
	_update_reflex(p_delta);
	_update_reach(p_delta);
	_ik_update();
	if (_time_active > SETTLE_AFTER) {
		const double settle = dclamp((_time_active - SETTLE_AFTER) / SETTLE_RAMP, 0.0, 1.0);
		const Array settling_names = bodies.keys();
		for (int i = 0; i < settling_names.size(); i++) {
			PhysicalBone3D *settling = body_of(bodies, settling_names[i]);
			settling->set_linear_damp((real_t)dlerp(LINEAR_DAMP, SETTLE_LINEAR_DAMP, settle));
			settling->set_angular_damp((real_t)dlerp(ANGULAR_DAMP, SETTLE_ANGULAR_DAMP, settle));
		}
	}
	const Basis skeleton_basis = skeleton->get_global_transform().basis.orthonormalized();
	for (const RigEntry &entry : rig_entries) {
		const String &bone_name = entry.bone;
		const BoneSpec &spec = *entry.spec;
		PhysicalBone3D *child = body_of(bodies, bone_name);
		const String parent_name = _body_parent_name(bone_name);
		if (parent_name == "" || child == nullptr) {
			continue;
		}
		PhysicalBone3D *parent = body_of(bodies, parent_name);
		if (parent == nullptr) {
			continue;
		}
		const RigEntry *parent_entry = _rig_entry(parent_name);
		const Basis child_rest_world = skeleton_basis * entry.rest_pose.basis;
		const Basis parent_rest_world = parent_entry != nullptr ? skeleton_basis * parent_entry->rest_pose.basis : skeleton_basis * skeleton->get_bone_global_rest(_bone(parent_name)).basis;
		const Basis child_turn = child->get_global_transform().basis.orthonormalized() * child_rest_world.inverse();
		const Basis parent_turn = parent->get_global_transform().basis.orthonormalized() * parent_rest_world.inverse();
		const Basis joint_world = skeleton_basis * entry.joint_basis;
		const Basis in_joint = joint_world.inverse() * (parent_turn.inverse() * child_turn) * joint_world;
		const Vector3 decomposed = decompose(in_joint);
		const double z_sign = entry.z_sign;
		const Vector3 angle(decomposed.x, decomposed.y, (real_t)((double)decomposed.z * z_sign));
		const double lateral_inertia = entry.inertia;
		const Vector3 relative_spin = joint_world.inverse().xform(child->get_angular_velocity() - parent->get_angular_velocity());
		Vector3 change; // rad/s added to the child's spin, in the joint frame (x flex, y twist, z raw swing)
		const double *limits[3] = { spec.x, spec.y, spec.z };
		double fetal[3] = { spec.fetal[0], spec.fetal[1], spec.fetal[2] };
		const bool arm = is_arm_bone(bone_name);
		const double tone_time = dmax(_time_active - TONE_HOLD, _landed_for);
		const double tone = dlerp(1.0, TONE_FLOOR, dclamp(tone_time / TONE_FADE, 0.0, 1.0));
		if (arm) { // the arms do not stay curled across the chest: as the tone fades their target goes to a relaxed arm (hanging at the side, the elbow a little bent)
			const double *relaxed = bone_name.begins_with("upperarm") ? ARM_LYING_UPPER : ARM_LYING_LOWER;
			const double relax = dclamp(tone_time / TONE_FADE, 0.0, 1.0);
			for (int i = 0; i < 3; i++) {
				fetal[i] = dlerp(fetal[i], relaxed[i], relax);
			}
		}
		const double relax_amount = dclamp(tone_time / TONE_FADE, 0.0, 1.0);
		if (!arm) { // the rest of the body unwinds from the tight ball to a loose half-curl (a ball is not how a limp body lies)
			fetal[0] = fetal[0] * dlerp(1.0, LOOSE_CURL, relax_amount);
			fetal[2] = fetal[2] * dlerp(1.0, LOOSE_CURL, relax_amount);
		}
		double curl = spec.k * curl_strength * dmax(tone, arm ? ARM_TONE_FLOOR : 0.0);
		curl = dmax(curl, (arm ? ARM_RELAX_FREQUENCY : LOOSE_FREQUENCY) * relax_amount);
		double stir = dclamp(tone_time / TONE_FADE, 0.0, 1.0) * STIR_DEGREES * std::sin(_time_active * STIR_RATE + (double)(bone_name.hash() % 628) * 0.01);
		double twist_target = 0.0;
		if (bone_name == "spine_02" || bone_name == "spine_03") {
			stir += dclamp(_landed_for / TONE_FADE, 0.0, 1.0) * BREATH_DEGREES * std::sin(_time_active * BREATH_RATE);
		} else if (bone_name == "neck_01") {
			twist_target = dclamp(_landed_for / TONE_FADE, 0.0, 1.0) * HEAD_TURN_DEGREES * ((double)_facing.x + (double)_facing.z >= 0.0 ? 1.0 : -1.0);
		}
		double guard = 0.0;
		double guard_target[3] = { fetal[0], fetal[1], fetal[2] };
		double guard_frequency = GUARD_FREQUENCY;
		if (arm) {
			guard = _guard_weight();
			guard_frequency = GUARD_FREQUENCY * (1.0 + (BRACE_GAIN - 1.0) * _brace);
			if (guard > 0.0) {
				const Vector3 pose = _reflex_pose(bone_name);
				guard_target[0] = pose.x;
				guard_target[1] = pose.y;
				guard_target[2] = pose.z;
			}
		} else if (is_leg_bone(bone_name)) {
			guard = _leg_weight();
			guard_frequency = LEG_FREQUENCY;
			if (guard > 0.0) {
				const Vector3 pose = _reflex_leg_pose(bone_name);
				guard_target[0] = pose.x;
				guard_target[1] = pose.y;
				guard_target[2] = pose.z;
			}
		}
		if (guard > 0.0) {
			curl = dlerp(curl, guard_frequency, guard);
		}
		double sprawl = 0.0; // (the body touches the floor: for a moment the limbs go to an open pose, so they do not lie folded under the body, then everything lets go)
		if (_limp_for > 0.0) {
			sprawl = dclamp(_limp_for / 0.08, 0.0, 1.0) * (1.0 - dclamp((_limp_for - SPRAWL_TIME) / 0.1, 0.0, 1.0));
		}
		if (sprawl > 0.0) {
			double open[3];
			if (arm) {
				const double *lying = bone_name.begins_with("upperarm") ? ARM_LYING_UPPER : ARM_LYING_LOWER;
				open[0] = lying[0];
				open[1] = lying[1];
				open[2] = lying[2];
			} else {
				open[0] = fetal[0] * SPRAWL_CURL;
				open[1] = fetal[1];
				open[2] = fetal[2] * SPRAWL_CURL;
			}
			for (int i = 0; i < 3; i++) {
				fetal[i] = dlerp(fetal[i], open[i], sprawl);
				guard_target[i] = fetal[i];
			}
			curl = dlerp(curl, SPRAWL_FREQUENCY, sprawl);
			if (guard > 0.0) {
				curl = SPRAWL_FREQUENCY;
			}
		}
		curl *= dlerp(1.0, LIMP_FLOOR, dclamp((_limp_for - SPRAWL_TIME) / LIMP_TIME, 0.0, 1.0)); // (once the body touches the floor every muscle lets go: it lies limp and the limbs fall where gravity puts them)
		if (limp) {
			curl = 0.0;
		}
		for (int axis = 0; axis < 3; axis++) {
			const double lower = limits[axis][0];
			const double upper = limits[axis][1];
			const double sign_axis = axis == 2 ? z_sign : 1.0;
			double value = (double)angle[axis] - (axis == 1 ? entry.twist_neutral : 0.0);
			value = axis == 1 ? dwrap(value, -180.0, 180.0) : value;
			const double spin = (double)relative_spin[axis] * sign_axis; // rad/s in the semantic direction
			double error = 0.0;
			double frequency = 0.0;
			double damping_ratio = 1.0;
			if (SOLVER_JOINTS && (value > upper || value < lower)) {
				// the solver holds the limits
			} else if (value > upper) {
				error = deg2rad(upper - value);
				frequency = LIMIT_FREQUENCY;
			} else if (value < lower) {
				error = deg2rad(lower - value);
				frequency = LIMIT_FREQUENCY;
			} else if (curl > 0.0) {
				error = deg2rad(dclamp(dlerp(fetal[axis], guard_target[axis], guard) + (axis == 0 ? stir : (axis == 1 ? twist_target : 0.0)), lower, upper) - value);
				frequency = curl;
				damping_ratio = CURL_DAMPING;
			}
			// an implicit spring-damper (stable at any stiffness): the new spin change for an error and the relative spin
			const double stiffness = frequency * frequency;
			const double damping = frequency > 0.0 ? 2.0 * damping_ratio * frequency : JOINT_FRICTION;
			const double delta = (stiffness * error - damping * spin) * p_delta / (1.0 + damping * p_delta + stiffness * p_delta * p_delta);
			change[axis] = (real_t)(delta * sign_axis);
		}
		const Vector3 world_change = joint_world.xform(change).limit_length((real_t)MAX_SPIN_CHANGE);
		const double parent_inertia = parent_entry != nullptr ? parent_entry->inertia : PELVIS_INERTIA;
		child->set_angular_velocity(child->get_angular_velocity() + world_change);
		parent->set_angular_velocity(parent->get_angular_velocity() - world_change * (real_t)dmin(lateral_inertia / parent_inertia, 1.0)); // (the reaction: what the child gained the heavier parent loses a share of)
	}
}

// Switches the skeleton to the physics: the other modifiers (foot IK, look, grips) are paused, the bodies start from the current animated pose with `p_velocity` (the
// character's velocity) and the impulse `p_impulse` on the chest.
void PlayerRagdoll::start(const Vector3 &p_velocity, const Vector3 &p_impulse) {
	if (_active || _pending_frames > 0 || simulator == nullptr) {
		return;
	}
	const Dictionary start_angles = joint_angles();
	for (RigEntry &entry : rig_entries) {
		entry.twist_neutral = ((Vector3)start_angles.get(entry.bone, Vector3())).y; // (the standing pose is the neutral twist: the rig's rest pose has its own bone roll)
	}
	_held_modifiers.clear();
	const TypedArray<Node> children = skeleton->get_children();
	for (int i = 0; i < children.size(); i++) {
		SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>((Object *)children[i]);
		if (modifier != nullptr && modifier != (Object *)simulator && modifier->is_active() && !modifier->has_method("move_last")) { // (the cloth solvers' pose taps keep reading the final pose: the clothes follow the ragdoll)
			modifier->set_active(false);
			_held_modifiers.push_back(modifier->get_instance_id());
		}
	}
	_start_angles = start_angles;
	if (limp) {
		curl_strength = 0.0;
		curl_pose_strength = 0.0;
		guard_strength = 0.0;
		reach_enabled = false;
	}
	OS *os = OS::get_singleton();
	if (!os->get_environment("RAG_NO_REFLEX").is_empty()) { // (the tests compare a fall with and without the reflexes)
		guard_strength = 0.0;
		reach_enabled = false;
	}
	if (!os->get_environment("RAG_POSE").is_empty()) { // (a sweep of how curled the body starts)
		curl_pose_strength = os->get_environment("RAG_POSE").to_float();
	}
	if (!os->get_environment("RAG_CURL").is_empty()) {
		curl_strength = os->get_environment("RAG_CURL").to_float();
	}
	_facing = _horizontal_facing();
	const Vector3 first_velocity = p_velocity + p_impulse / 78.0f; // (the body's mass: the speed the blow is about to give it)
	const Vector3 first_heading(first_velocity.x, 0.0f, first_velocity.z);
	_reflex = Vector3(0.0f, 0.0f, (real_t)dclamp((double)first_velocity.length() / 10.0, 0.0, 1.0));
	if (first_heading.length() > 0.3f) {
		const Vector3 first_direction = first_heading.normalized();
		_reflex = Vector3(first_direction.dot(_facing), first_direction.dot(_facing.cross(Vector3(0, 1, 0))), _reflex.z);
	}
	_gate = 1.0;
	_landed_for = 0.0;
	_limp_for = 0.0;
	_limits_eased = false;
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	_start_pelvis_y = pelvis != nullptr ? (double)pelvis->get_global_position().y : 1.0;
	_posed = start_angles;
	if (curl_pose_strength > 0.0) {
		_posed = _pose_curled(start_angles);
	}
	_pending_velocity = p_velocity;
	_pending_impulse = p_impulse;
	_pending_frames = START_DELAY_FRAMES; // (the bodies follow the skeleton once the modifiers have run: they have to be at the curled pose when the simulation starts; call step() every physics frame)
}

// The way the character faces, from its feet (a foot points forward): horizontal, in the world.
Vector3 PlayerRagdoll::_horizontal_facing() const {
	const int foot = _bone("foot_l");
	const int ball = _bone("ball_l");
	Vector3 forward = skeleton->get_global_transform().basis.get_column(2);
	if (foot >= 0 && ball >= 0) {
		forward = skeleton->get_global_transform().basis.xform(skeleton->get_bone_global_pose(ball).origin - skeleton->get_bone_global_pose(foot).origin);
	}
	forward.y = 0.0f;
	return forward.length() > 0.001f ? forward.normalized() : Vector3(0.0f, 0.0f, -1.0f);
}

void PlayerRagdoll::_begin_simulation() {
	_time_active = 0.0;
	if (REBUILD_AT_START && !_rebuilt) {
		_rebuilt = true; // the joints are made again NOW, with the skeleton in the curled pose, and the simulation starts a few frames later
		simulator->queue_free();
		bodies.clear();
		final_pose.clear();
		const Dictionary saved = _posed;
		std::vector<std::pair<String, double>> neutrals;
		for (const RigEntry &entry : rig_entries) {
			neutrals.push_back({ entry.bone, entry.twist_neutral });
		}
		if (skeleton->is_connected("skeleton_updated", Callable(this, "_cache_final_pose"))) {
			skeleton->disconnect("skeleton_updated", Callable(this, "_cache_final_pose"));
		}
		rig_entries.clear();
		build(skeleton, [this]() {
			Array exceptions;
			for (const uint64_t id : _exceptions) {
				if (Object *object = ObjectDB::get_instance(id)) {
					exceptions.push_back(object);
				}
			}
			return exceptions;
		}());
		_posed = saved;
		for (RigEntry &entry : rig_entries) {
			for (const auto &neutral : neutrals) {
				if (neutral.first == entry.bone) {
					entry.twist_neutral = neutral.second;
				}
			}
		}
		_pending_frames = START_DELAY_FRAMES;
		return;
	}
	_active = true;
	if (SOLVER_JOINTS) {
		for (const RigEntry &entry : rig_entries) {
			_apply_limits(entry.bone, _posed.get(entry.bone, Vector3()));
		}
	}
	simulator->physical_bones_start_simulation();
	const Array body_names = bodies.keys();
	for (int i = 0; i < body_names.size(); i++) {
		body_of(bodies, body_names[i])->set_linear_velocity(_pending_velocity);
	}
	if (_pending_impulse != Vector3() && body_of(bodies, "spine_03") != nullptr) {
		// a blow moves the whole body, not one segment (all of it on the 10 kg chest whipped the limbs at 3 times the hit's speed): IMPULSE_SPREAD of it is shared by mass
		double total_mass = 0.0;
		for (int i = 0; i < body_names.size(); i++) {
			total_mass += (double)body_of(bodies, body_names[i])->get_mass();
		}
		for (int i = 0; i < body_names.size(); i++) {
			PhysicalBone3D *part = body_of(bodies, body_names[i]);
			part->apply_central_impulse(_pending_impulse * (real_t)(IMPULSE_SPREAD * (double)part->get_mass() / total_mass));
		}
		body_of(bodies, "spine_03")->apply_central_impulse(_pending_impulse * (real_t)(1.0 - IMPULSE_SPREAD));
	}
}

void PlayerRagdoll::stop() {
	if (!_active) {
		return;
	}
	_active = false;
	simulator->physical_bones_stop_simulation();
	for (const uint64_t id : _held_modifiers) {
		if (SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>(ObjectDB::get_instance(id))) {
			modifier->set_active(true);
		}
	}
	_held_modifiers.clear();
}

Dictionary PlayerRagdoll::joint_angles() const {
	Dictionary out;
	for (const RigEntry &entry : rig_entries) {
		const int child_index = _bone(entry.bone);
		const int parent_index = _body_parent(child_index);
		if (parent_index < 0) {
			continue;
		}
		const Basis child_now = pose_of(child_index).basis;
		const Basis parent_now = pose_of(parent_index).basis;
		const Basis child_rest = entry.rest_pose.basis;
		const Basis parent_rest = skeleton->get_bone_global_rest(parent_index).basis;
		const Basis child_turn = child_now * child_rest.inverse();
		const Basis parent_turn = parent_now * parent_rest.inverse();
		const Basis relative = parent_turn.inverse() * child_turn; // skeleton space, since the rest pose
		const Basis in_joint = entry.joint_basis.inverse() * relative * entry.joint_basis;
		const Vector3 parts = decompose(in_joint);
		out[entry.bone] = Vector3(parts.x, parts.y, (real_t)((double)parts.z * entry.z_sign));
		out[entry.bone + String("_limits")] = _spec_dictionary(*entry.spec);
	}
	return out;
}

int PlayerRagdoll::_body_parent(int p_bone_index) const {
	int parent = skeleton->get_bone_parent(p_bone_index);
	while (parent >= 0) {
		if (bodies.has(_role_of_bone(parent))) {
			return parent;
		}
		parent = skeleton->get_bone_parent(parent);
	}
	return -1;
}

void PlayerRagdoll::_cache_final_pose() {
	for (int index = 0; index < skeleton->get_bone_count(); index++) { // every bone: the get-up after a stun needs the whole pose
		final_pose[index] = skeleton->get_bone_global_pose(index);
	}
}

// The pose of a bone as drawn (after the simulation); the animation's before the first frame.
Transform3D PlayerRagdoll::pose_of(int p_bone_index) const {
	if (final_pose.has(p_bone_index)) {
		return final_pose[p_bone_index];
	}
	return skeleton->get_bone_global_pose(p_bone_index);
}

// A rotation in a joint's frame as degrees (flex about x, twist about y, swing about z): the twist about the bone's own axis is split off first (swing-twist), so a half turn about
// the bone does not read as 180 degrees of flex and swing the way Euler angles do.
Vector3 PlayerRagdoll::decompose(const Basis &p_in_joint) {
	Quaternion q = p_in_joint.get_rotation_quaternion();
	if (q.w < 0.0f) {
		q = -q;
	}
	const double twist = 2.0 * std::atan2((double)q.y, (double)q.w);
	const Quaternion twist_q(Vector3(0, 1, 0), (real_t)twist);
	Quaternion swing = q * twist_q.inverse();
	if (swing.w < 0.0f) {
		swing = -swing;
	}
	Vector3 swing_vector;
	const double swing_angle = 2.0 * std::acos(dclamp((double)swing.w, -1.0, 1.0));
	const double sine = std::sqrt(dmax(1.0 - (double)swing.w * (double)swing.w, 0.0));
	if (sine > 0.0001) {
		swing_vector = Vector3(swing.x, swing.y, swing.z) / (real_t)sine * (real_t)swing_angle;
	}
	return Vector3((real_t)rad2deg(swing_vector.x), (real_t)rad2deg(dwrap(twist, -PI_D, PI_D)), (real_t)rad2deg(swing_vector.z));
}

// Solver joints: the limits and the curled rest pose are anatomical (measured from the rig's rest pose), but a joint's limits count from the pose the simulation STARTS in (the
// animation's: arms down, knees a little bent), so every limit and spring target is moved by the joint's angle at that moment; the twist is also measured from the start pose.
void PlayerRagdoll::_apply_limits(const String &p_bone, const Vector3 &p_angle) {
	const RigEntry *entry = _rig_entry(p_bone);
	PhysicalBone3D *body = body_of(bodies, p_bone);
	if (entry == nullptr || body == nullptr) {
		return;
	}
	const BoneSpec &spec = *entry->spec;
	const double stiffness = 0.0; // (Jolt's joint springs did not curl the body: the curl is step()'s)
	const double twist_start = p_angle.y;
	_axis(body, "x", spec.x[0] - p_angle.x, spec.x[1] - p_angle.x, spec.fetal[0] - p_angle.x, stiffness);
	_axis(body, "y", spec.y[0], spec.y[1], spec.fetal[1], stiffness * 0.5, twist_start);
	const double lower_z = spec.z[0] - p_angle.z;
	const double upper_z = spec.z[1] - p_angle.z;
	const double rest_z = spec.fetal[2] - p_angle.z;
	if (entry->z_sign > 0.0) {
		_axis(body, "z", lower_z, upper_z, rest_z, stiffness);
	} else {
		_axis(body, "z", -upper_z, -lower_z, -rest_z, stiffness);
	}
}

void PlayerRagdoll::_axis(PhysicalBone3D *p_body, const char *p_axis, double p_lower, double p_upper, double p_rest, double p_stiffness, double p_shift) {
	const String prefix = String("joint_constraints/") + p_axis + "/";
	p_body->set(prefix + String("angular_limit_enabled"), true);
	p_body->set(prefix + String("angular_limit_lower"), deg2rad(p_lower));
	p_body->set(prefix + String("angular_limit_upper"), deg2rad(p_upper));
	p_body->set(prefix + String("angular_limit_softness"), 0.9);
	p_body->set(prefix + String("angular_damping"), JOINT_DAMPING);
	p_body->set(prefix + String("angular_spring_enabled"), p_stiffness > 0.0);
	p_body->set(prefix + String("angular_spring_stiffness"), p_stiffness);
	p_body->set(prefix + String("angular_spring_damping"), SPRING_DAMPING);
	p_body->set(prefix + String("angular_equilibrium_point"), deg2rad(dclamp(p_rest, p_lower, p_upper)));
}

// Poses the skeleton into the curled (fetal) shape right before the simulation starts: each joint goes `curl_pose_strength` of the way from its animated angles to the table's fetal
// angles (clamped to the human range; the twist is left as it is). A body that is already lying down does not curl by itself (the floor's friction eats the small corrections), so it
// has to START curled; the joint limits and the gravity then keep it so. Returns the joint angles it posed, for the limits.
Dictionary PlayerRagdoll::_pose_curled(const Dictionary &p_start) {
	Dictionary posed;
	for (int spec_index = 0; spec_index < BONE_COUNT; spec_index++) {
		const BoneSpec &spec = BONES[spec_index];
		const String bone_name = spec.bone;
		const RigEntry *entry = _rig_entry(bone_name);
		if (entry == nullptr) {
			continue;
		}
		const Vector3 current = p_start.get(bone_name, Vector3());
		double fetal[3] = { spec.fetal[0], spec.fetal[1], spec.fetal[2] };
		double pose_strength = (bone_name == "neck_01" || bone_name == "Head") ? curl_pose_strength_neck : curl_pose_strength;
		if (is_arm_bone(bone_name) && guard_strength > 0.0) { // (the arms start in the reflex pose for the blow that is coming: they are the part that is reacting)
			const Vector3 reflex = _reflex_pose(bone_name);
			fetal[0] = reflex.x;
			fetal[1] = reflex.y;
			fetal[2] = reflex.z;
			pose_strength = 0.85 * guard_strength;
		}
		const double flex = dclamp(dlerp(current.x, fetal[0], pose_strength), spec.x[0], spec.x[1]);
		const double swing_deg = dclamp(dlerp(current.z, fetal[2], pose_strength), spec.z[0], spec.z[1]);
		const double twist = current.y;
		posed[bone_name] = Vector3((real_t)flex, (real_t)twist, (real_t)swing_deg);
		const double z_sign = entry->z_sign;
		const Vector3 swing_vector((real_t)deg2rad(flex), 0.0f, (real_t)(deg2rad(swing_deg) * z_sign));
		const Quaternion swing_rotation = swing_vector.length() > 0.0001f ? Quaternion(swing_vector.normalized(), swing_vector.length()) : Quaternion();
		const Basis in_joint = Basis(swing_rotation * Quaternion(Vector3(0, 1, 0), (real_t)deg2rad(twist)));
		const Basis turn = entry->joint_basis * in_joint * entry->joint_basis.inverse(); // the joint's rotation from the rest pose, in the skeleton's frame
		const int child_index = _bone(bone_name);
		const int body_parent = _body_parent(child_index);
		Basis parent_turn;
		if (body_parent >= 0) {
			parent_turn = skeleton->get_bone_global_pose(body_parent).basis * skeleton->get_bone_global_rest(body_parent).basis.inverse();
		}
		const Basis wanted_global = parent_turn * turn * entry->rest_pose.basis;
		const int direct_parent = skeleton->get_bone_parent(child_index);
		const Basis parent_global = direct_parent >= 0 ? skeleton->get_bone_global_pose(direct_parent).basis : Basis();
		skeleton->set_bone_pose_rotation(child_index, Quaternion(parent_global.inverse() * wanted_global));
	}
	return posed;
}

// Takes the ragdoll down again (a stun that is over): the simulation stops, the other modifiers come back, the bodies and the simulator are freed. A new PlayerRagdoll is built for
// the next one.
void PlayerRagdoll::dispose() {
	_free_holds();
	stop();
	if (skeleton != nullptr && skeleton->is_connected("skeleton_updated", Callable(this, "_cache_final_pose"))) {
		skeleton->disconnect("skeleton_updated", Callable(this, "_cache_final_pose"));
	}
	if (simulator != nullptr) {
		simulator->queue_free();
		simulator = nullptr;
	}
	bodies.clear();
	rig_entries.clear();
	final_pose.clear();
	_pending_frames = 0;
	_active = false;
}

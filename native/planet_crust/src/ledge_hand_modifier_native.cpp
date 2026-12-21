#include "ledge_hand_modifier_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace godot;

namespace {
const char *FINGERS[5] = { "Index", "Middle", "Ring", "Pinky", "Thumb" };
// PlayerHandHoldIKModifier.FINGER_RADIUS (m: the flesh round each finger).
double finger_radius(const String &p_finger) {
	if (p_finger == "Index" || p_finger == "Middle") {
		return 0.0115;
	}
	if (p_finger == "Ring") {
		return 0.011;
	}
	if (p_finger == "Pinky") {
		return 0.0095;
	}
	return 0.015;
}

int64_t physics_frames() {
	return (int64_t)Engine::get_singleton()->get_physics_frames();
}

// A dictionary keyed by a side: the key was put there as a String or a StringName.
Variant side_get(const Dictionary &p_dict, const StringName &p_side, const Variant &p_default) {
	if (p_dict.has(p_side)) {
		return p_dict[p_side];
	}
	if (p_dict.has(String(p_side))) {
		return p_dict[String(p_side)];
	}
	return p_default;
}

double signf_d(double p_value) {
	return p_value > 0.0 ? 1.0 : (p_value < 0.0 ? -1.0 : 0.0);
}

double move_toward_d(double p_from, double p_to, double p_delta) {
	return std::abs(p_to - p_from) <= p_delta ? p_to : p_from + signf_d(p_to - p_from) * p_delta;
}
} // namespace

#define LHM_PROP(VT, N) \
	ClassDB::bind_method(D_METHOD("get_" #N), &PlayerLedgeHandModifier::get_##N); \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &PlayerLedgeHandModifier::set_##N); \
	ADD_PROPERTY(PropertyInfo(VT, #N, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_" #N, "get_" #N);

void PlayerLedgeHandModifier::_bind_methods() {
	LHM_PROP(Variant::OBJECT, hold)
	LHM_PROP(Variant::OBJECT, player_body)
	LHM_PROP(Variant::FLOAT, amount)
	LHM_PROP(Variant::INT, active_until_frame)
	LHM_PROP(Variant::FLOAT, plane_y)
	LHM_PROP(Variant::VECTOR3, normal)
	LHM_PROP(Variant::VECTOR3, lip)
	LHM_PROP(Variant::DICTIONARY, plane_y_side)
	LHM_PROP(Variant::DICTIONARY, lip_side)
	LHM_PROP(Variant::FLOAT, hook)
	LHM_PROP(Variant::FLOAT, head_yaw)
	LHM_PROP(Variant::FLOAT, head_pitch)
	LHM_PROP(Variant::FLOAT, dangle)
	LHM_PROP(Variant::ARRAY, sides)
	LHM_PROP(Variant::DICTIONARY, debug_gap)
	LHM_PROP(Variant::DICTIONARY, debug_pose)
	LHM_PROP(Variant::DICTIONARY, debug_toe)
	LHM_PROP(Variant::DICTIONARY, debug_palm)
}

PlayerLedgeHandModifier::PlayerLedgeHandModifier() {
	sides.push_back(StringName("left"));
	sides.push_back(StringName("right"));
}

StringName PlayerLedgeHandModifier::bone_name(const StringName &p_role) const {
	return player_body != nullptr ? (StringName)player_body->call("resolve_bone_name", p_role) : p_role;
}

void PlayerLedgeHandModifier::_process_modification_with_delta(double p_delta) {
	if (hold == nullptr || player_body == nullptr) {
		return;
	}
	amount = physics_frames() < active_until_frame ? (double)hold->get("weight") : 0.0;
	if (amount <= 0.001) {
		return;
	}
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr) {
		return;
	}
	stay_last(skel);
	const Dictionary bones = hold->get("_bones");
	for (int i = 0; i < sides.size(); i++) {
		const Variant side = sides[i];
		if (bones.has(side)) {
			hand(skel, side);
		}
		foot(skel, side);
	}
	head(skel);
}

// Modifiers added later (the item hand IK, which relaxes the fingers) would run after this one and undo the fingers: this one moves itself to the end of the list.
void PlayerLedgeHandModifier::stay_last(Skeleton3D *p_skel) {
	const int count = p_skel->get_child_count();
	if (count > 0 && p_skel->get_child(count - 1) != this && Object::cast_to<SkeletonModifier3D>(p_skel->get_child(count - 1)) != nullptr) {
		p_skel->call_deferred("move_child", this, count - 1);
	}
}

// The neck and head turned about the vertical by `head_yaw` (the neck a share, the head the rest) and lifted by `head_pitch`: the look at the hand that reaches.
void PlayerLedgeHandModifier::head(Skeleton3D *p_skel) {
	if (std::abs(head_yaw) < 0.002 && std::abs(head_pitch) < 0.002) {
		return;
	}
	const Vector3 up = p_skel->get_global_transform().basis.inverse().xform(Vector3(0, 1, 0)).normalized();
	const int neck = p_skel->find_bone(bone_name("Neck"));
	const int head_bone = p_skel->find_bone(bone_name("Head"));
	const int bones[2] = { neck, head_bone };
	const double shares[2] = { 0.4, 0.6 };
	for (int e = 0; e < 2; e++) {
		const int bone = bones[e];
		if (bone < 0) {
			continue;
		}
		const double share = shares[e];
		Transform3D pose = p_skel->get_bone_global_pose(bone);
		const Vector3 sideways = up.cross(pose.basis.get_column(1)).normalized(); // (the head's own side axis for the lift: a nod about the way the face points is not wanted here)
		pose.basis = Basis(up, (real_t)(head_yaw * share * amount)) * pose.basis;
		if (sideways.length_squared() > 0.5f) {
			pose.basis = Basis(pose.basis.get_column(0).normalized(), (real_t)(-head_pitch * share * amount)) * pose.basis;
		}
		p_skel->set_bone_global_pose(bone, pose);
	}
}

void PlayerLedgeHandModifier::hand(Skeleton3D *p_skel, const StringName &p_side) {
	const Basis to_skeleton = p_skel->get_global_transform().basis.inverse();
	const Transform3D from_skeleton = p_skel->get_global_transform().affine_inverse();
	const Vector3 up = to_skeleton.xform(Vector3(0, 1, 0)).normalized();
	const Vector3 toward = to_skeleton.xform(normal).normalized(); // (out of the wall, toward the player)
	const Vector3 away = -toward;
	const double plane = (double)from_skeleton.xform(Vector3(0.0f, (real_t)(double)side_get(plane_y_side, p_side, plane_y), 0.0f)).dot(up); // (up . x = plane: the top)
	const double face = (double)from_skeleton.xform((Vector3)side_get(lip_side, p_side, lip)).dot(toward); // (toward . x = face: the wall's face)
	orient_hand(p_skel, p_side, up, away);
	const String prefix = p_side == StringName("right") ? "RightHand" : "LeftHand";
	for (int f = 0; f < 5; f++) {
		const String finger = FINGERS[f];
		std::vector<int> chain;
		for (int joint = 0; joint < 4; joint++) {
			const int bone = p_skel->find_bone(bone_name(StringName(prefix + finger + String::num_int64(joint + 1))));
			if (bone >= 0) {
				chain.push_back(bone);
			}
		}
		if (chain.size() < 3) {
			continue;
		}
		const double radius = finger_radius(finger) + SKIN_GAP;
		const int joints = std::min((int)chain.size() - 1, 3);
		for (int k = 0; k < joints; k++) {
			lay(p_skel, chain[k], chain[k + 1], away, up, plane + radius);
		}
		Array joints_at;
		for (const int bone : chain) {
			joints_at.push_back(p_skel->get_global_transform().xform(p_skel->get_bone_global_pose(bone).origin));
		}
		const String key = String(p_side) + "/" + finger;
		debug_pose[key] = joints_at;
		debug_gap[key] = lowest(p_skel, chain, up, plane, radius - SKIN_GAP, toward, face);
	}
	const Array bone_set = ((Dictionary)hold->get("_bones"))[p_side];
	const Vector3 hand_origin = p_skel->get_bone_global_pose((int)bone_set[2]).origin;
	debug_palm[p_side] = (double)hand_origin.dot(toward) - face - PALM_SKIN;
}

// The hand turned about the wrist by `amount`: hooked (`hook` 1) the fingers point up and the palm faces the wall; flat (0) the fingers point away and the palm faces down; blended between.
void PlayerLedgeHandModifier::orient_hand(Skeleton3D *p_skel, const StringName &p_side, const Vector3 &p_up, const Vector3 &p_away) {
	const Array bone_set = ((Dictionary)hold->get("_bones"))[p_side];
	const int hand_bone = (int)bone_set[2];
	const Vector3 palm = hold->call("_palm_normal", p_skel, p_side);
	const Vector3 fingers = hold->call("_fingers_direction", p_skel, p_side);
	if (palm == Vector3() || fingers == Vector3()) {
		return;
	}
	const Vector3 palm_now = (palm - fingers * palm.dot(fingers)).normalized();
	const Quaternion flat = turn_for(fingers, palm_now, (p_away - p_up * p_away.dot(p_up)).normalized(), -p_up);
	const Quaternion hooked = turn_for(fingers, palm_now, p_up, p_away);
	const Quaternion turn = flat.slerp(hooked, (real_t)std::clamp(hook, 0.0, 1.0));
	Transform3D pose = p_skel->get_bone_global_pose(hand_bone);
	pose.basis = Basis(Quaternion().slerp(turn, (real_t)amount)) * pose.basis;
	const String key = p_side;
	const int64_t now = physics_frames();
	auto last = last_hand_.find(key);
	if (last != last_hand_.end() && now - (int64_t)last->second.second <= 2) { // (it turns on from where it was last pass, not in one jump)
		const Quaternion before = last->second.first.get_rotation_quaternion();
		const Quaternion wanted = pose.basis.get_rotation_quaternion();
		const double angle = before.angle_to(wanted);
		if (angle > MAX_TURN) {
			pose.basis = Basis(before.slerp(wanted, (real_t)(MAX_TURN / angle)));
		}
	}
	last_hand_[key] = std::make_pair(pose.basis, (uint64_t)now);
	p_skel->set_bone_global_pose(hand_bone, pose);
}

// The rotation that takes the hand (fingers along `fingers`, palm facing `palm_now`) to fingers along `aim`, the palm facing `facing`.
Quaternion PlayerLedgeHandModifier::turn_for(const Vector3 &p_fingers, const Vector3 &p_palm_now, const Vector3 &p_aim, const Vector3 &p_facing) {
	const Vector3 palm_wanted = (p_facing - p_aim * p_facing.dot(p_aim)).normalized();
	if (p_palm_now.length_squared() < 0.5f || palm_wanted.length_squared() < 0.5f || p_aim.length_squared() < 0.5f) {
		return Quaternion();
	}
	const Basis turn = Basis(palm_wanted, p_aim, palm_wanted.cross(p_aim)) * Basis(p_palm_now, p_fingers, p_palm_now.cross(p_fingers)).inverse();
	return turn.get_rotation_quaternion();
}

// `bone` turned (the shortest way) so its child lands at height `child_height` (n . x) in front of it along `along` (the direction the finger runs, flattened onto the
// surface); by `amount`. `n` is the surface's normal (out of it).
void PlayerLedgeHandModifier::lay(Skeleton3D *p_skel, int p_bone, int p_child, const Vector3 &p_along, const Vector3 &p_n, double p_child_height) {
	Transform3D pose = p_skel->get_bone_global_pose(p_bone);
	const Vector3 current = p_skel->get_bone_global_pose(p_child).origin - pose.origin;
	const double length = current.length();
	if (length < 0.0001) {
		return;
	}
	const Vector3 flat = p_along - p_n * p_along.dot(p_n);
	if (flat.length_squared() < 0.000001f) {
		return;
	}
	double drop = p_child_height - (double)pose.origin.dot(p_n);
	if (std::abs(drop) >= length * 0.98) { // (cannot reach that height with this bone)
		drop = signf_d(drop) * length * 0.98;
	}
	const Vector3 wanted = flat.normalized() * (real_t)std::sqrt(length * length - drop * drop) + p_n * (real_t)drop;
	const Quaternion turn = Quaternion(current / (real_t)length, wanted.normalized());
	const Basis full = Basis(turn) * pose.basis;
	pose.basis = pose.basis.slerp(full, (real_t)amount);
	const int64_t now = physics_frames();
	auto last = last_bone_.find(p_bone);
	if (last != last_bone_.end() && now - (int64_t)last->second.second <= 2) {
		const Quaternion before = last->second.first.get_rotation_quaternion();
		const Quaternion target_turn = pose.basis.get_rotation_quaternion();
		const double angle = before.angle_to(target_turn);
		if (angle > FINGER_TURN) {
			pose.basis = Basis(before.slerp(target_turn, (real_t)(FINGER_TURN / angle)));
		}
	}
	last_bone_[p_bone] = std::make_pair(pose.basis, (uint64_t)now);
	p_skel->set_bone_global_pose(p_bone, pose);
}

// How far the finger's lowest point (bone joints minus the flesh radius) is off the surface (n . x = plane).
double PlayerLedgeHandModifier::lowest(Skeleton3D *p_skel, const std::vector<int> &p_chain, const Vector3 &p_n, double p_plane, double p_radius, const Vector3 &p_toward, double p_face) {
	double result = std::numeric_limits<double>::infinity();
	for (const int bone : p_chain) {
		const Vector3 at = p_skel->get_bone_global_pose(bone).origin;
		if (p_toward != Vector3() && (double)at.dot(p_toward) > p_face + 0.004) {
			continue; // (a joint in front of the wall's face is below the lip, in the air: only what is over the top is held to its surface)
		}
		result = std::min(result, (double)at.dot(p_n) - p_radius - p_plane);
	}
	return result;
}

// The foot pitched up about the ankle (toes toward the sky) by the least that keeps the toe bones off the wall's face: with the toes pointing at the wall a flat foot has its
// tip a few centimetres in it.
void PlayerLedgeHandModifier::foot(Skeleton3D *p_skel, const StringName &p_side) {
	const String prefix = p_side == StringName("right") ? "Right" : "Left";
	const int foot_bone = p_skel->find_bone(bone_name(StringName(prefix + String("Foot"))));
	const int toe = p_skel->find_bone(bone_name(StringName(prefix + String("ToeBase"))));
	if (foot_bone < 0 || toe < 0) {
		return;
	}
	const Basis to_skeleton = p_skel->get_global_transform().basis.inverse();
	const Transform3D from_skeleton = p_skel->get_global_transform().affine_inverse();
	const Vector3 up = to_skeleton.xform(Vector3(0, 1, 0)).normalized();
	const Vector3 toward = to_skeleton.xform(normal).normalized();
	const double face = (double)from_skeleton.xform(lip).dot(toward);
	const double top = (double)from_skeleton.xform(Vector3(0.0f, (real_t)plane_y, 0.0f)).dot(up);
	Transform3D pose = p_skel->get_bone_global_pose(foot_bone);
	const Vector3 ankle = pose.origin;
	const Vector3 toe_at = p_skel->get_bone_global_pose(toe).origin;
	const int tip_bone = p_skel->find_bone(bone_name(StringName(prefix + String("Toe_End"))));
	const Vector3 tip_at = tip_bone >= 0 ? p_skel->get_bone_global_pose(tip_bone).origin : toe_at + (toe_at - ankle) * 0.4f;
	const String key = p_side;
	double wanted = 0.0;
	const auto pitch_it = foot_pitch_.find(key);
	const double before = pitch_it != foot_pitch_.end() ? pitch_it->second : 0.0;
	if ((double)ankle.dot(up) < top - 0.02) { // (a foot above the lip is on the top, not against the face)
		const Vector3 axis = toward.cross(up).normalized();
		// the least turn, each way about the axis, that keeps the toes off the wall (found exactly: a coarse search moved the toe in 5 mm steps, a shake); the way it already turns is kept
		// unless the other is much smaller (the two crossing made the toe jump 25 mm back and forth)
		const double plus = clear_angle(ankle, toe_at, tip_at, axis, 1.0, toward, face);
		const double minus = clear_angle(ankle, toe_at, tip_at, axis, -1.0, toward, face);
		const double keep_sign = std::abs(before) > 0.01 ? signf_d(before) : 0.0;
		double chosen = 0.0;
		if (dangle > 0.5 && minus >= 0.0) { // (a dangling foot relaxes toes down, it does not lift them to the wall)
			chosen = -minus;
		} else if (plus >= 0.0 && minus >= 0.0) {
			if (keep_sign > 0.0) {
				chosen = plus <= minus * 2.0 ? plus : -minus;
			} else if (keep_sign < 0.0) {
				chosen = minus <= plus * 2.0 ? -minus : plus;
			} else {
				chosen = plus <= minus ? plus : -minus;
			}
		} else if (plus >= 0.0) {
			chosen = plus;
		} else if (minus >= 0.0) {
			chosen = -minus;
		}
		if (chosen <= 0.0) { // (and hangs with a little droop of its own, more the more it dangles, the clearance only adds to it)
			chosen = std::min(chosen, -dangle * FOOT_DROOP);
		}
		wanted = chosen;
		const double step = std::abs(wanted) > std::abs(before) ? PITCH_UP_RATE : PITCH_UP_RATE * 0.5;
		const double moved = move_toward_d(before, wanted * amount, step); // (and smoothed: the solution itself moves a little every frame)
		wanted = before + (moved - before) * PITCH_FOLLOW;
		if (std::abs(wanted) > 0.001) {
			pose.basis = Basis(axis, (real_t)wanted) * pose.basis;
			p_skel->set_bone_global_pose(foot_bone, pose);
		}
	} else {
		wanted = move_toward_d(before, 0.0, PITCH_UP_RATE * 0.5);
	}
	foot_pitch_[key] = wanted;
	const Vector3 after_tip = tip_bone >= 0 ? p_skel->get_bone_global_pose(tip_bone).origin : p_skel->get_bone_global_pose(toe).origin;
	Array toe_info;
	toe_info.push_back(wanted);
	toe_info.push_back((double)after_tip.dot(toward) - face);
	debug_toe[p_side] = toe_info;
}

// The smallest turn (rad, 0 up to 1.5) of the foot about `axis` in the direction `sign` that puts the toe base and tip off the wall's face by their clearances; -1 when
// none does. A coarse search brackets it and a bisection makes it exact.
double PlayerLedgeHandModifier::clear_angle(const Vector3 &p_ankle, const Vector3 &p_toe_at, const Vector3 &p_tip_at, const Vector3 &p_axis, double p_sign, const Vector3 &p_toward, double p_face) {
	if (clear(p_ankle, p_toe_at, p_tip_at, p_axis, 0.0, p_toward, p_face)) {
		return 0.0;
	}
	double low = 0.0;
	double high = 0.05;
	while (high <= 1.5 && !clear(p_ankle, p_toe_at, p_tip_at, p_axis, high * p_sign, p_toward, p_face)) {
		low = high;
		high += 0.05;
	}
	if (high > 1.5) {
		return -1.0;
	}
	for (int i = 0; i < 9; i++) {
		const double mid = (low + high) * 0.5;
		if (clear(p_ankle, p_toe_at, p_tip_at, p_axis, mid * p_sign, p_toward, p_face)) {
			high = mid;
		} else {
			low = mid;
		}
	}
	return high;
}

bool PlayerLedgeHandModifier::clear(const Vector3 &p_ankle, const Vector3 &p_toe_at, const Vector3 &p_tip_at, const Vector3 &p_axis, double p_angle, const Vector3 &p_toward, double p_face) {
	return (double)(p_ankle + (p_tip_at - p_ankle).rotated(p_axis, (real_t)p_angle)).dot(p_toward) - p_face >= TOE_TIP_CLEARANCE &&
			(double)(p_ankle + (p_toe_at - p_ankle).rotated(p_axis, (real_t)p_angle)).dot(p_toward) - p_face >= TOE_BASE_CLEARANCE;
}

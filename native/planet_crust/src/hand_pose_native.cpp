#include "hand_pose_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

double sign(double v) {
	return v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0);
}

double clamp01(double v) {
	return std::min(std::max(v, 0.0), 1.0);
}

double array_number(const Variant &array, int index, double fallback) {
	if (array.get_type() == Variant::NIL) {
		return fallback;
	}
	if (array.get_type() == Variant::PACKED_FLOAT64_ARRAY) {
		const PackedFloat64Array a = array;
		return index < a.size() ? a[index] : fallback;
	}
	const Array a = array;
	return index < a.size() ? (double)a[index] : fallback;
}

double dict_number(const Dictionary &d, const String &key, double fallback) {
	return d.has(key) ? (double)d[key] : fallback;
}

// `_cup_knuckle` of the script
Quaternion cup_knuckle(Skeleton3D *skel, int knuckle, const Vector3 &wrist_rest, const Vector3 &rest_normal, const Vector3 &across, double angle, double amount) {
	const int parent = skel->get_bone_parent(knuckle);
	const Vector3 rest_local = skel->get_bone_rest(knuckle).origin;
	if (parent < 0 || std::abs(angle) < 0.00001) {
		skel->set_bone_pose_position(knuckle, skel->get_bone_pose_position(knuckle).lerp(rest_local, amount));
		return Quaternion();
	}
	const Vector3 knuckle_rest = skel->get_bone_global_rest(knuckle).origin;
	const Vector3 metacarpal = knuckle_rest - wrist_rest;
	const Vector3 pivot = wrist_rest + across * metacarpal.dot(across);
	const Vector3 hinge = (knuckle_rest - pivot).normalized().cross(rest_normal).normalized();
	const Basis parent_basis = skel->get_bone_global_rest(parent).basis.orthonormalized();
	const Quaternion turn((parent_basis.inverse().xform(hinge)).normalized(), angle);
	const Transform3D parent_inverse = skel->get_bone_global_rest(parent).affine_inverse();
	const Vector3 pivot_local = parent_inverse.xform(pivot);
	const Vector3 moved = pivot_local + Basis(turn).xform(rest_local - pivot_local);
	skel->set_bone_pose_position(knuckle, skel->get_bone_pose_position(knuckle).lerp(moved, amount));
	return turn;
}

} // namespace

void HandPoseNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("relax_hand", "skeleton", "input"), &HandPoseNative::relax_hand);
}

Dictionary HandPoseNative::relax_hand(Skeleton3D *skel, const Dictionary &p) const {
	Dictionary debug_meta;
	Dictionary result;
	result["debug_meta"] = debug_meta;
	if (skel == nullptr) {
		return result;
	}
	const int hand = (int)p["hand"];
	const PackedInt32Array base_bones = p["bases"];
	if (base_bones.size() != 4) {
		return result;
	}
	const bool side_right = (bool)p["side_right"];
	const double amount = (double)p["amount"];
	const double close_amount = (double)p["close_amount"];
	const double relax_scale = (double)p["relax_scale"];
	const double reach_open = (double)p["reach_open"];
	const double grip_amount = (double)p["grip_amount"];
	const String only_digit = p["only_digit"];
	const Dictionary held_closures = p["held_closures"];
	const Dictionary chains = p["chains"];
	const Dictionary relax_flexion = p["relax_flexion"];
	const Dictionary empty_fist = p["empty_fist"];
	const Dictionary fist_flexion = p["fist_flexion"];
	const Dictionary relax_spread = p["relax_spread"];
	const Dictionary palm_cup = p["palm_cup"];
	const Dictionary fist_relief = p["fist_relief"];
	const Dictionary fist_spread = p["fist_spread"];
	const Dictionary spread_extra = p["spread_extra"];
	const Dictionary cup_state = p["cup"];
	const Dictionary joint_extras = p["joint_extra"];
	const Dictionary metacarpals = p["metacarpals"];
	const double thumb_reach_open = (double)p["thumb_reach_open"];
	const Array order = p["order"];

	const Transform3D rest_hand = skel->get_bone_global_rest(hand);
	Vector3 bases[4];
	for (int i = 0; i < 4; i++) {
		bases[i] = skel->get_bone_global_rest(base_bones[i]).origin;
	}
	Vector3 rest_normal = (bases[0] - rest_hand.origin).cross(bases[3] - rest_hand.origin).normalized();
	if (rest_normal.dot(Vector3(0, -1, 0)) < 0.0) {
		rest_normal = -rest_normal;
	}
	const Vector3 across = (bases[3] - bases[0]).normalized();
	const bool closing = close_amount >= 0.0;
	const bool holding = !held_closures.is_empty() && !closing;

	for (int f = 0; f < order.size(); f++) {
		const String finger = order[f];
		if (!chains.has(finger)) {
			continue;
		}
		const PackedInt32Array chain = chains[finger];
		if (chain.size() < 3) {
			continue;
		}
		const Vector3 along = (skel->get_bone_global_rest(chain[1]).origin - skel->get_bone_global_rest(chain[0]).origin).normalized();
		const Vector3 hinge = along.cross(rest_normal).normalized();
		const Variant wanted = closing ? empty_fist[finger] : relax_flexion[finger];
		const double wanted_scale = closing ? close_amount : relax_scale * (1.0 - reach_open);
		const Variant fist_wanted = fist_flexion[finger];
		const double held_closure = dict_number(held_closures, finger, 0.0);
		const bool holding_here = holding && (only_digit == String("") || finger == only_digit);
		const Variant joint_extra = joint_extras.has(finger) ? joint_extras[finger] : Variant();
		for (int joint = 0; joint < 3; joint++) {
			const Transform3D bone_rest = skel->get_bone_global_rest(chain[joint]);
			const Vector3 hinge_local = (bone_rest.basis.orthonormalized().inverse().xform(hinge)).normalized();
			double joint_angle = array_number(wanted, joint, 0.0) * wanted_scale;
			if (closing && fist_relief.has(finger)) {
				joint_angle = std::max(joint_angle - array_number(fist_relief[finger], joint, 0.0), 0.0);
			}
			if (finger == String("Thumb") && joint == 0 && !closing) {
				joint_angle -= thumb_reach_open * reach_open;
			}
			if (holding_here && finger != String("Thumb")) {
				const double goal = array_number(fist_wanted, joint, 0.0) * (held_closure + array_number(joint_extra, joint, 0.0));
				joint_angle = joint_angle + (goal - joint_angle) * clamp01(grip_amount);
			}
			Quaternion target = skel->get_bone_rest(chain[joint]).basis.get_rotation_quaternion() * Quaternion(hinge_local, joint_angle);
			if (joint == 0 && relax_spread.has(finger)) {
				const double base_spread = (double)relax_spread[finger];
				double spread = base_spread * (closing ? (1.0 - close_amount) : std::max(relax_scale, reach_open));
				if (closing) {
					spread -= dict_number(fist_spread, finger, 0.0);
				}
				if (holding_here) {
					const double goal = base_spread * (1.0 - held_closure) - dict_number(spread_extra, finger, 0.0);
					spread = spread + (goal - spread) * clamp01(grip_amount);
				}
				const double toward_little = sign(rest_normal.cross(along).dot(across));
				const double away = finger == String("Index") ? -1.0 : 1.0;
				const Transform3D parent_rest = skel->get_bone_global_rest(skel->get_bone_parent(chain[0]));
				const Vector3 normal_parent = (parent_rest.basis.orthonormalized().inverse().xform(rest_normal)).normalized();
				target = Quaternion(normal_parent, spread * toward_little * away) * target;
			}
			if (joint == 0 && palm_cup.has(finger)) {
				const double cup = holding_here ? dict_number(cup_state, finger, 0.0) * clamp01(grip_amount) : 0.0;
				if (side_right && metacarpals.has(finger)) {
					const Dictionary meta = metacarpals[finger];
					const int meta_bone = (int)meta["bone"];
					const Vector3 meta_hinge = meta["hinge"];
					skel->set_bone_pose_rotation(meta_bone, skel->get_bone_pose_rotation(meta_bone).slerp(Quaternion(meta_hinge, cup), amount));
					const Transform3D hand_now = skel->get_bone_global_pose(hand);
					Array info;
					info.push_back(UtilityFunctions::snappedf(skel->get_bone_pose_rotation(meta_bone).get_angle(), 0.001));
					info.push_back(UtilityFunctions::snappedf((hand_now.affine_inverse().xform(skel->get_bone_global_pose(chain[0]).origin) - rest_hand.affine_inverse().xform(skel->get_bone_global_rest(chain[0]).origin)).length() * 1000.0, 0.1));
					info.push_back(UtilityFunctions::snappedf(cup, 0.001));
					info.push_back(UtilityFunctions::snappedf(amount, 0.01));
					debug_meta[finger] = info;
				} else {
					target = cup_knuckle(skel, chain[0], rest_hand.origin, rest_normal, across, cup, amount) * target;
				}
			}
			skel->set_bone_pose_rotation(chain[joint], skel->get_bone_pose_rotation(chain[joint]).slerp(target, amount));
		}
	}
	result["debug_meta"] = debug_meta;
	return result;
}

#include "hand_hold_ik_native.h"
#include "hand_hold_ik_util.h"

#include "foot_ik_modifier_native.h"
#include "hand_elbow_native.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
} // namespace

PlayerHandHoldIKModifier::PlayerHandHoldIKModifier() {
	_shaft_ok = arr({ Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN) });
	_shaft_hi = arr({ Variant(0.013), Variant(0.013), Variant(0.013) });
	_shaft_thin = arr({ Variant(0.0), Variant(0.0), Variant(0.0) });
	_shaft_settled = arr({ Variant(false), Variant(false), Variant(false) });
	_thumb_flex = arr({ Variant(0.0), Variant(0.0) });
	_thumb_blocked = arr({ Variant(false), Variant(false) });
	_no_cup = !OS::get_singleton()->get_environment("NOCUP").is_empty();
	if (DisplayServer::get_singleton() != nullptr) {
		_refine_budget_on = DisplayServer::get_singleton()->get_name() != "headless" && OS::get_singleton()->get_environment("NOBUDGET").is_empty();
	}
	elbow_out = ELBOW_OUT;
	relax_scale = RELAX_SCALE_DEFAULT;
}

// ---------------------------------------------------------------- small helpers

bool PlayerHandHoldIKModifier::has_body() const {
	return player_body.get_type() == Variant::OBJECT && (hh_obj(player_body) != nullptr);
}

int PlayerHandHoldIKModifier::bone_of(Skeleton3D *p_skel, const String &p_role) {
	if (!has_body()) {
		return -1;
	}
	Object *body = player_body;
	StringName resolved = body->call("resolve_bone_name", StringName(p_role));
	return p_skel->find_bone(resolved);
}

int PlayerHandHoldIKModifier::arm_bone(const StringName &p_side, int p_index) {
	Array a = _bones.get(p_side, Array());
	return a.size() > p_index ? int(a[p_index]) : -1;
}

bool PlayerHandHoldIKModifier::has_arm(const StringName &p_side) {
	return _bones.has(p_side);
}

static inline String hand_prefix(const StringName &p_side) {
	return p_side == HAND_RIGHT ? "RightHand" : "LeftHand";
}

// ---------------------------------------------------------------- measures

double PlayerHandHoldIKModifier::palm_length() {
	find_bones();
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr || !_bones.has(HAND_LEFT) || !has_body()) {
		return 0.09;
	}
	Vector3 sum;
	int count = 0;
	const char *fingers[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : fingers) {
		int base_bone = bone_of(skel, String("LeftHand") + finger + "1");
		if (base_bone >= 0) {
			sum += skel->get_bone_global_rest(base_bone).origin;
			count++;
		}
	}
	if (count == 0) {
		return 0.09;
	}
	return (skel->get_global_transform().basis.xform(sum / count - skel->get_bone_global_rest(arm_bone(HAND_LEFT, 2)).origin)).length();
}

double PlayerHandHoldIKModifier::arm_reach() {
	find_bones();
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr || !_bones.has(HAND_LEFT)) {
		return 0.0;
	}
	int a = arm_bone(HAND_LEFT, 0), b = arm_bone(HAND_LEFT, 1), c = arm_bone(HAND_LEFT, 2);
	return skel->get_bone_global_rest(a).origin.distance_to(skel->get_bone_global_rest(b).origin) + skel->get_bone_global_rest(b).origin.distance_to(skel->get_bone_global_rest(c).origin);
}

double PlayerHandHoldIKModifier::shoulder_height() {
	find_bones();
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr || !_bones.has(HAND_LEFT)) {
		return 0.0;
	}
	return skel->get_bone_global_rest(arm_bone(HAND_LEFT, 0)).origin.y;
}

void PlayerHandHoldIKModifier::find_bones() {
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr || !has_body() || !_bones.is_empty()) {
		return;
	}
	const char *arms[2][4] = { { "left", "LeftArm", "LeftForeArm", "LeftHand" }, { "right", "RightArm", "RightForeArm", "RightHand" } };
	const char *legs[2][4] = { { "left", "LeftUpLeg", "LeftLeg", "LeftFoot" }, { "right", "RightUpLeg", "RightLeg", "RightFoot" } };
	for (int pass = 0; pass < 2; pass++) {
		for (int s = 0; s < 2; s++) {
			const char **row = pass == 0 ? arms[s] : legs[s];
			Array found;
			bool missing = false;
			for (int k = 1; k <= 3; k++) {
				int bone = bone_of(skel, row[k]);
				if (bone == -1) {
					missing = true;
				}
				found.push_back(bone);
			}
			if (!missing) {
				(pass == 0 ? _bones : _leg_bones)[StringName(row[0])] = found;
			}
		}
	}
}

// ---------------------------------------------------------------- the pass

void PlayerHandHoldIKModifier::_process_modification_with_delta(double p_delta) {
	int64_t started = Time::get_singleton()->get_ticks_usec();
	_pass_start_us = started;
	phase_now = Dictionary();
	modify(p_delta);
	pass_us = Time::get_singleton()->get_ticks_usec() - started;
	if (pass_us > pass_us_max) {
		pass_us_max = pass_us;
		phase_worst = phase_now;
	}
}

void PlayerHandHoldIKModifier::modify(double delta) {
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr) {
		return;
	}
	Engine *engine = Engine::get_singleton();
	Time *time = Time::get_singleton();
	_grip_amount = hh_lerp(_grip_amount, grip_enabled ? grip_weight * grip_scale : 0.0, 1.0 - Math::exp(-GRIP_RATE * delta));
	if (_grip_amount < 0.003) {
		_grip_amount = 0.0;
	}
	_grip_delta = delta;
	if (_grip_amount <= 0.0) {
		if (!debug_contacts.is_empty()) {
			debug_contacts = Dictionary();
		}
		if (!_closures.is_empty()) {
			_closures = Dictionary();
			_thumb_item_for = StringName();
		}
	}
	if (hide_head && has_body()) {
		int head_bone = bone_of(skel, "Head");
		if (head_bone >= 0) {
			skel->set_bone_pose_scale(head_bone, Vector3(1, 1, 1) * 0.0001);
		}
	}
	find_bones();
	if (!_metacarpals_tried && _bones.has(HAND_RIGHT)) {
		_metacarpals_tried = true;
		call_deferred("_warm_up");
	}
	{
		Array keys = _metacarpals.keys();
		for (int i = 0; i < keys.size(); i++) {
			Dictionary entry = _metacarpals[keys[i]];
			int knuckle = entry["knuckle"];
			skel->set_bone_pose_position(knuckle, skel->get_bone_rest(knuckle).origin);
		}
	}
	_relax_amount = hh_lerp(_relax_amount, relax_weight, 1.0 - Math::exp(-4.0 * delta));
	if (_relax_amount < 0.003) {
		_relax_amount = 0.0;
	}
	const StringName relax_sides[2] = { HAND_RIGHT, HAND_LEFT };
	for (const StringName &relax_side : relax_sides) {
		if (_relax_amount > 0.0 && _bones.has(relax_side) && (_grip_amount < 1.0 || (relax_side == HAND_RIGHT && grip_radius > 0.0 && close_amount < 0.0 && item_closure > 0.0))) {
			int64_t phase_t = time->get_ticks_usec();
			Dictionary closures = (relax_side == HAND_RIGHT && grip_radius > 0.0 && close_amount < 0.0) ? item_closures() : Dictionary();
			phase_now["closures"] = time->get_ticks_usec() - phase_t;
			phase_t = time->get_ticks_usec();
			relax_hand(skel, relax_side, _relax_amount * (grip_radius > 0.0 ? 1.0 : 1.0 - _grip_amount), closures);
			phase_now["relax_hand"] = time->get_ticks_usec() - phase_t;
			if (close_amount > 0.0 && closures.is_empty()) {
				close_thumb(skel, relax_side, hh_clamp((close_amount - FIST_THUMB_START) / (1.0 - FIST_THUMB_START), 0.0, 1.0) * _relax_amount * (1.0 - _grip_amount));
			}
			if (relax_side == HAND_RIGHT && close_amount > 0.0 && closures.is_empty() && engine->get_physics_frames() % FIST_CHECK_EVERY == 0) {
				relieve_fist(skel);
			} else if (relax_side == HAND_RIGHT && close_amount < 0.0) {
				_fist_relief = Dictionary();
				_fist_thumb_off = 0.0;
			}
			if (palm_check_on && relax_side == HAND_RIGHT && engine->get_physics_frames() % 6 == 0 && _grip_amount < 0.5) {
				debug_palm_clip = palm_clipping(skel, default_digits());
			}
		}
	}
	if (_bones.has(HAND_RIGHT)) {
		Transform3D world = skel->get_global_transform();
		anim_shoulder = world.xform(skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 0)).origin);
		anim_elbow = world.xform(skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 1)).origin);
		anim_wrist = world.xform(skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 2)).origin);
		anim_valid = true;
	}
	if (weight <= 0.0 && foot_weight <= 0.0 && lean <= 0.0 && hips_drop <= 0.0 && _grip_amount <= 0.0) {
		head_shift = Vector3();
		if (skin_clip_on && engine->get_physics_frames() % 6 == 1) {
			debug_skin_clip = skin_clipping(skel, 0.012, Array());
		}
		return;
	}
	if (_head_idx == -2 && has_body()) {
		_head_idx = bone_of(skel, "Head");
	}
	Vector3 head_before = _head_idx >= 0 ? skel->get_bone_global_pose(_head_idx).origin : Vector3();
	drop_hips(skel);
	turn_spine(skel);
	lean_spine(skel);
	if (_head_idx >= 0) {
		head_shift = skel->get_global_transform().basis.xform(skel->get_bone_global_pose(_head_idx).origin - head_before);
	}
	Transform3D to_local = skel->get_global_transform().affine_inverse();
	{
		Array sides = targets.keys();
		for (int i = 0; i < sides.size(); i++) {
			StringName side = sides[i];
			if (weight > 0.0 && _bones.has(side)) {
				Vector3 outward(Math::sign(skel->get_bone_global_pose(arm_bone(side, 0)).origin.x), 0.0, 0.0);
				if (Math::is_zero_approx(outward.x)) {
					outward.x = side == HAND_RIGHT ? 1.0 : -1.0;
				}
				shoulders[side] = skel->get_global_transform().xform(skel->get_bone_global_pose(arm_bone(side, 0)).origin);
				Vector3 way = (outward * elbow_out + Vector3(0, -1, 0) * (1.0 - elbow_out) + skel->get_global_transform().basis.inverse().xform(elbow_pull)).normalized();
				Array bones = _bones[side];
				debug_wrist[side] = reach(skel, bones, to_local.xform(Vector3(targets[side])), weight, way, outward + Vector3(0, -1, 0) * 0.2, side == HAND_RIGHT && arm_limits);
				turn_palm_to(skel, side);
			}
		}
	}
	if (_grip_amount > 0.0 && _bones.has(HAND_RIGHT)) {
		int64_t grip_t = time->get_ticks_usec();
		grip_fingers(skel, HAND_RIGHT);
		phase_now["grip_fingers"] = time->get_ticks_usec() - grip_t;
	}
	{
		Array sides = foot_targets.keys();
		for (int i = 0; i < sides.size(); i++) {
			StringName side = sides[i];
			if (foot_weight > 0.0 && _leg_bones.has(side)) {
				Vector3 knee = knee_ways.has(side) ? Vector3(knee_ways[side]) : knee_way;
				Vector3 way = to_local.basis.xform(knee).normalized();
				Array bones = _leg_bones[side];
				debug_ankle[side] = reach(skel, bones, to_local.xform(Vector3(foot_targets[side])), foot_weight, way, way, false);
			}
		}
	}
	if (skin_clip_on && engine->get_physics_frames() % 6 == 1) {
		debug_skin_clip = skin_clipping(skel, 0.012, Array());
	}
	if (record_bones) {
		Array roles = DEBUG_ROLES();
		for (int i = 0; i < roles.size(); i++) {
			int index = bone_of(skel, String(roles[i]));
			if (index >= 0) {
				debug_bones[roles[i]] = skel->get_global_transform().xform(skel->get_bone_global_pose(index).origin);
			}
		}
	}
}

// ---------------------------------------------------------------- the two-bone reach

Vector3 PlayerHandHoldIKModifier::reach(Skeleton3D *p_skel, const Array &p_bones, const Vector3 &p_target, double p_amount, const Vector3 &p_way, const Vector3 &p_rest_pole, bool p_limited) {
	int b0 = p_bones[0], b1 = p_bones[1], b2 = p_bones[2];
	Vector3 root = p_skel->get_bone_global_pose(b0).origin;
	Vector3 mid = p_skel->get_bone_global_pose(b1).origin;
	Vector3 end = p_skel->get_bone_global_pose(b2).origin;
	Dictionary solved = FootIKV2Solver::solve(root, root + p_way, end.lerp(p_target, p_amount), root.distance_to(mid), mid.distance_to(end), p_rest_pole, 0.0, 0.0, Vector3(0, -1, 0), 0.0);
	if (p_limited && body_forward != Vector3()) {
		Vector3 elbow = best_elbow(p_skel, root, end.lerp(p_target, p_amount), root.distance_to(mid), mid.distance_to(end), p_way, solved["knee"]);
		solved["knee"] = elbow;
	}
	Vector3 middle = mid.lerp(Vector3(solved["knee"]), hh_clamp(p_amount, 0.0, 1.0));
	if (elbow_step > 0.0) {
		Array last = _last_middle.get(b1, Array());
		int64_t frames = Engine::get_singleton()->get_physics_frames();
		if (!last.is_empty() && frames - int64_t(last[1]) <= 2) {
			Vector3 offset = middle - root;
			Vector3 before = last[0];
			if (offset.distance_to(before) > elbow_step) {
				middle = root + before + (offset - before).normalized() * elbow_step;
			}
		}
		_last_middle[b1] = arr({ Variant(middle - root), Variant(frames) });
	}
	aim(p_skel, b0, b1, middle);
	limit_turn(p_skel, b0);
	aim(p_skel, b1, b2, solved["ankle"]);
	limit_turn(p_skel, b1);
	return p_skel->get_global_transform().xform(p_skel->get_bone_global_pose(b2).origin);
}

Vector3 PlayerHandHoldIKModifier::best_elbow(Skeleton3D *p_skel, const Vector3 &p_root, const Vector3 &p_wrist, double p_upper, double p_lower, const Vector3 &p_way, const Vector3 &p_solver_elbow) {
	if ((p_wrist - p_root).length() < 0.0001) {
		return p_solver_elbow;
	}
	Basis skeleton_basis = p_skel->get_global_transform().basis.orthonormalized();
	Vector3 forward_rest = skeleton_basis.inverse().xform(Vector3(body_forward.x, 0.0, body_forward.z)).normalized();
	Vector3 up_rest = skeleton_basis.inverse().xform(Vector3(0, 1, 0));
	int chest = has_body() ? bone_of(p_skel, "Spine2") : -1;
	Basis delta;
	if (chest >= 0) {
		delta = p_skel->get_bone_global_pose(chest).basis.orthonormalized() * p_skel->get_bone_global_rest(chest).basis.orthonormalized().inverse();
	}
	Vector3 aim_local = hand_aim != Vector3() ? skeleton_basis.inverse().xform(hand_aim).normalized() : Vector3();
	Dictionary found = HandElbowNative::best_elbow(p_root, p_wrist, p_upper, p_lower, p_way, p_solver_elbow, delta.xform(forward_rest).normalized(), delta.xform(up_rest).normalized(), aim_local, _elbow_direction);
	_elbow_direction = found["direction"];
	debug_arm_cost = double(found["cost"]);
	return found["elbow"];
}

// ---------------------------------------------------------------- the palm

void PlayerHandHoldIKModifier::turn_palm_to(Skeleton3D *p_skel, const StringName &p_side) {
	if (palm_roll <= 0.0 || !has_body()) {
		return;
	}
	double aim_share = hand_aim != Vector3() ? hand_aim_weight : 0.0;
	if (aim_share < 1.0) {
		roll_palm(p_skel, p_side, palm_roll * (1.0 - aim_share));
	}
	if (aim_share > 0.0) {
		aim_palm(p_skel, p_side, palm_roll * aim_share);
	}
}

void PlayerHandHoldIKModifier::aim_palm(Skeleton3D *p_skel, const StringName &p_side, double p_amount) {
	int hand = arm_bone(p_side, 2);
	Vector3 normal = palm_normal(p_skel, p_side);
	Vector3 fingers = fingers_direction(p_skel, p_side);
	if (normal == Vector3() || fingers == Vector3()) {
		return;
	}
	Transform3D pose = p_skel->get_bone_global_pose(hand);
	Basis to_skeleton = p_skel->get_global_transform().basis.inverse();
	Vector3 facing = to_skeleton.xform(palm_facing).normalized();
	Vector3 aim_dir = to_skeleton.xform(hand_aim).normalized();
	Vector3 palm_now = (normal - fingers * normal.dot(fingers)).normalized();
	Vector3 palm_wanted = (facing - aim_dir * facing.dot(aim_dir)).normalized();
	if (palm_now.length_squared() < 0.5 || palm_wanted.length_squared() < 0.5) {
		return;
	}
	Basis turn = Basis(palm_wanted, aim_dir, palm_wanted.cross(aim_dir)) * Basis(palm_now, fingers, palm_now.cross(fingers)).inverse();
	pose.basis = Basis(Quaternion().slerp(turn.get_rotation_quaternion(), p_amount)) * pose.basis;
	p_skel->set_bone_global_pose(hand, pose);
}

void PlayerHandHoldIKModifier::roll_palm(Skeleton3D *p_skel, const StringName &p_side, double p_amount) {
	int hand = arm_bone(p_side, 2);
	Vector3 normal = palm_normal(p_skel, p_side);
	if (normal == Vector3()) {
		return;
	}
	Transform3D pose = p_skel->get_bone_global_pose(hand);
	Basis to_skeleton = p_skel->get_global_transform().basis.inverse();
	Vector3 facing = to_skeleton.xform(palm_facing).normalized();
	Vector3 axis = (pose.origin - p_skel->get_bone_global_pose(arm_bone(p_side, 1)).origin).normalized();
	Vector3 from = (normal - axis * normal.dot(axis)).normalized();
	Vector3 to = (facing - axis * facing.dot(axis)).normalized();
	if (from.length_squared() < 0.5 || to.length_squared() < 0.5) {
		return;
	}
	double roll = from.signed_angle_to(to, axis) * p_amount;
	double forearm_roll = roll * FOREARM_TWIST;
	int forearm = arm_bone(p_side, 1);
	Transform3D forearm_pose = p_skel->get_bone_global_pose(forearm);
	forearm_pose.basis = Basis(axis, forearm_roll) * forearm_pose.basis;
	p_skel->set_bone_global_pose(forearm, forearm_pose);
	pose = p_skel->get_bone_global_pose(hand);
	pose.basis = Basis(axis, roll - forearm_roll) * pose.basis;
	p_skel->set_bone_global_pose(hand, pose);
	if (palm_tilt != 0.0) {
		Vector3 fingers_now = fingers_direction(p_skel, p_side);
		Vector3 normal_now = palm_normal(p_skel, p_side);
		if (fingers_now != Vector3() && normal_now != Vector3()) {
			pose = p_skel->get_bone_global_pose(hand);
			pose.basis = Basis(fingers_now.cross(normal_now).normalized(), palm_tilt * p_amount) * pose.basis;
			p_skel->set_bone_global_pose(hand, pose);
		}
	}
}

Vector3 PlayerHandHoldIKModifier::fingers_direction(Skeleton3D *p_skel, const StringName &p_side) {
	String prefix = hand_prefix(p_side);
	Vector3 sum;
	const char *fingers[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : fingers) {
		int base_bone = bone_of(p_skel, prefix + finger + "1");
		if (base_bone < 0) {
			return Vector3();
		}
		sum += knuckle_at(p_skel, base_bone, arm_bone(p_side, 2));
	}
	return (sum * 0.25 - p_skel->get_bone_global_pose(arm_bone(p_side, 2)).origin).normalized();
}

Vector3 PlayerHandHoldIKModifier::knuckle_at(Skeleton3D *p_skel, int p_knuckle, int p_hand) {
	if (!_knuckle_in_hand.has(p_knuckle)) {
		_knuckle_in_hand[p_knuckle] = p_skel->get_bone_global_rest(p_hand).affine_inverse().xform(p_skel->get_bone_global_rest(p_knuckle).origin);
	}
	return p_skel->get_bone_global_pose(p_hand).xform(Vector3(_knuckle_in_hand[p_knuckle]));
}

Dictionary PlayerHandHoldIKModifier::palm_frame_rest(Skeleton3D *p_skel, Object *p_body) {
	auto find = [&](const String &p_role) -> int {
		StringName resolved = p_body->call("resolve_bone_name", StringName(p_role));
		return p_skel->find_bone(resolved);
	};
	int hand = find("RightHand");
	if (hand < 0) {
		return Dictionary();
	}
	Transform3D rest_hand = p_skel->get_bone_global_rest(hand);
	Vector3 bases[4];
	const char *fingers[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (int i = 0; i < 4; i++) {
		int base_bone = find(String("RightHand") + fingers[i] + "1");
		if (base_bone < 0) {
			return Dictionary();
		}
		bases[i] = p_skel->get_bone_global_rest(base_bone).origin;
	}
	Vector3 wrist = rest_hand.origin;
	Vector3 knuckles = (bases[0] + bases[1] + bases[2] + bases[3]) * 0.25;
	Vector3 normal = (bases[0] - wrist).cross(bases[3] - wrist).normalized();
	if (normal.dot(Vector3(0, -1, 0)) < 0.0) {
		normal = -normal;
	}
	Basis to_local = rest_hand.basis.orthonormalized().inverse();
	Vector3 fingers_dir = to_local.xform(knuckles - wrist).normalized();
	Vector3 normal_local = to_local.xform(normal);
	Dictionary result;
	result["surface"] = rest_hand.affine_inverse().xform((wrist + knuckles) * 0.5 + normal * PALM_SKIN);
	result["normal"] = normal_local;
	result["fingers"] = fingers_dir;
	result["bend"] = fingers_dir.cross(normal_local).normalized();
	return result;
}

Vector3 PlayerHandHoldIKModifier::palm_normal(Skeleton3D *p_skel, const StringName &p_side) {
	String prefix = hand_prefix(p_side);
	int index = bone_of(p_skel, prefix + "Index1");
	int pinky = bone_of(p_skel, prefix + "Pinky1");
	int hand = arm_bone(p_side, 2);
	if (index < 0 || pinky < 0) {
		return Vector3();
	}
	Vector3 rest_origin = p_skel->get_bone_global_rest(hand).origin;
	Vector3 rest_normal = (p_skel->get_bone_global_rest(index).origin - rest_origin).cross(p_skel->get_bone_global_rest(pinky).origin - rest_origin);
	double palm_sign = rest_normal.dot(Vector3(0, -1, 0)) > 0.0 ? 1.0 : -1.0;
	Vector3 origin = p_skel->get_bone_global_pose(hand).origin;
	return (knuckle_at(p_skel, index, hand) - origin).cross(knuckle_at(p_skel, pinky, hand) - origin).normalized() * palm_sign;
}

// ---------------------------------------------------------------- bone helpers

Vector3 PlayerHandHoldIKModifier::virtual_tip(Skeleton3D *p_skel, const HHChain &p_chain) {
	int last = p_chain[p_chain.size() - 1];
	Transform3D rest_last = p_skel->get_bone_global_rest(last);
	Transform3D rest_before = p_skel->get_bone_global_rest(p_chain[p_chain.size() - 2]);
	Vector3 local_offset = rest_last.basis.inverse().xform((rest_last.origin - rest_before.origin) * 0.7);
	Transform3D pose = p_skel->get_bone_global_pose(last);
	return pose.origin + pose.basis.xform(local_offset);
}

Vector3 PlayerHandHoldIKModifier::thumb_tip(Skeleton3D *p_skel, const HHChain &p_chain) {
	if (p_chain.size() == 4) {
		return p_skel->get_bone_global_pose(p_chain[3]).origin;
	}
	return virtual_tip(p_skel, p_chain);
}

void PlayerHandHoldIKModifier::limit_turn(Skeleton3D *p_skel, int p_bone) {
	if (turn_step <= 0.0) {
		return;
	}
	int64_t frames = Engine::get_singleton()->get_physics_frames();
	Transform3D pose = p_skel->get_bone_global_pose(p_bone);
	Array last = _last_basis.get(p_bone, Array());
	if (!last.is_empty() && frames - int64_t(last[1]) <= 2) {
		Quaternion before = Basis(last[0]).get_rotation_quaternion();
		Quaternion wanted = pose.basis.get_rotation_quaternion();
		double angle = before.angle_to(wanted);
		if (angle > turn_step) {
			pose.basis = Basis(before.slerp(wanted, turn_step / angle));
			p_skel->set_bone_global_pose(p_bone, pose);
		}
	}
	_last_basis[p_bone] = arr({ Variant(pose.basis), Variant(frames) });
}

void PlayerHandHoldIKModifier::aim(Skeleton3D *p_skel, int p_bone, int p_child, const Vector3 &p_target) {
	Transform3D pose = p_skel->get_bone_global_pose(p_bone);
	Vector3 from = p_skel->get_bone_global_pose(p_child).origin - pose.origin;
	Vector3 to = p_target - pose.origin;
	if (from.length_squared() < 0.0000001 || to.length_squared() < 0.0000001) {
		return;
	}
	pose.basis = Basis(Quaternion(from.normalized(), to.normalized())) * pose.basis;
	p_skel->set_bone_global_pose(p_bone, pose);
}

void PlayerHandHoldIKModifier::ensure_spine(Skeleton3D *p_skel) {
	if (!_spine.is_empty()) {
		return;
	}
	const char *spine[3] = { "Spine", "Spine1", "Spine2" };
	for (const char *role : spine) {
		int index = bone_of(p_skel, role);
		if (index >= 0) {
			_spine.push_back(index);
		}
	}
	const char *neck[2] = { "Neck", "Head" };
	for (const char *role : neck) {
		int index = bone_of(p_skel, role);
		if (index >= 0) {
			_neck.push_back(index);
		}
	}
}

void PlayerHandHoldIKModifier::turn_spine(Skeleton3D *p_skel) {
	if (Math::abs(torso_turn) < 0.001 || !has_body()) {
		return;
	}
	ensure_spine(p_skel);
	if (_spine.is_empty()) {
		return;
	}
	Vector3 up = p_skel->get_global_transform().basis.orthonormalized().inverse().xform(Vector3(0, 1, 0)).normalized();
	for (int i = 0; i < _spine.size(); i++) {
		int bone = _spine[i];
		int parent = p_skel->get_bone_parent(bone);
		Basis parent_basis = parent >= 0 ? p_skel->get_bone_global_pose(parent).basis.orthonormalized() : Basis();
		Basis current = p_skel->get_bone_global_pose(bone).basis.orthonormalized();
		p_skel->set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(up, torso_turn / double(_spine.size())) * current)).get_rotation_quaternion());
	}
	for (int i = 0; i < _neck.size(); i++) {
		int bone = _neck[i];
		int parent = p_skel->get_bone_parent(bone);
		Basis parent_basis = p_skel->get_bone_global_pose(parent).basis.orthonormalized();
		Basis current = p_skel->get_bone_global_pose(bone).basis.orthonormalized();
		p_skel->set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(up, -torso_turn / double(_neck.size())) * current)).get_rotation_quaternion());
	}
}

void PlayerHandHoldIKModifier::lean_spine(Skeleton3D *p_skel) {
	if (lean <= 0.001 || !has_body()) {
		return;
	}
	ensure_spine(p_skel);
	Basis to_skeleton = p_skel->get_global_transform().basis.orthonormalized().inverse();
	Vector3 direction = to_skeleton.xform(lean_direction).normalized();
	Vector3 axis = Vector3(0, 1, 0).cross(direction);
	if (axis.length() < 0.001 || _spine.is_empty()) {
		return;
	}
	axis = axis.normalized();
	int hips = bone_of(p_skel, "Hips");
	if (hinge && hips >= 0 && !_spine.is_empty()) {
		Vector3 pivot = p_skel->get_bone_global_pose(hips).origin;
		Basis turn(axis, lean);
		int first = _spine[0];
		Transform3D pose = p_skel->get_bone_global_pose(first);
		pose.origin = pivot + turn.xform(pose.origin - pivot);
		pose.basis = (turn * pose.basis).orthonormalized();
		p_skel->set_bone_global_pose(first, pose);
	} else {
		for (int i = 0; i < _spine.size(); i++) {
			int bone = _spine[i];
			int parent = p_skel->get_bone_parent(bone);
			Basis parent_basis = parent >= 0 ? p_skel->get_bone_global_pose(parent).basis.orthonormalized() : Basis();
			Basis current = p_skel->get_bone_global_pose(bone).basis.orthonormalized();
			p_skel->set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(axis, lean / double(_spine.size())) * current)).get_rotation_quaternion());
		}
	}
	for (int i = 0; i < _neck.size(); i++) {
		int bone = _neck[i];
		int parent = p_skel->get_bone_parent(bone);
		Basis parent_basis = p_skel->get_bone_global_pose(parent).basis.orthonormalized();
		Basis current = p_skel->get_bone_global_pose(bone).basis.orthonormalized();
		p_skel->set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(axis, -lean / double(_neck.size())) * current)).get_rotation_quaternion());
	}
}

void PlayerHandHoldIKModifier::drop_hips(Skeleton3D *p_skel) {
	if (hips_drop <= 0.001 || !has_body()) {
		return;
	}
	int hips = bone_of(p_skel, "Hips");
	if (hips < 0) {
		return;
	}
	Transform3D pose = p_skel->get_bone_global_pose(hips);
	pose.origin.y -= hips_drop / Math::max(double(p_skel->get_global_transform().basis.get_scale().y), 0.001);
	p_skel->set_bone_global_pose(hips, pose);
}

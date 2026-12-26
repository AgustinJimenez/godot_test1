#include "lab_move_pose_native.h"

#include "lab_script.h"
#include "lab_walk_bank_native.h"
#include "lab_walk_clips_native.h"
#include "lab_walk_modifier_native.h"

using namespace godot;

namespace {
constexpr double HEEL_BACK = 0.055, SOLE_THICK = 0.007; // m, as in the walk
constexpr double STRAIGHT = 0.996; // of the leg, at the most

const Vector3 X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);

Basis turned(const Vector3 &p_axis, double p_degrees) {
	return Basis(p_axis, Math::deg_to_rad(p_degrees));
}

Basis bent(double p_yaw, double p_pitch, double p_roll) {
	return turned(Y, p_yaw) * turned(Z, p_roll) * turned(X, p_pitch);
}
} // namespace

void MovePose::set_foot(int p_side, const Vector3 &p_at) {
	at[FOOT_X + p_side] = p_at.x;
	at[FOOT_Y + p_side] = p_at.y;
	at[FOOT_Z + p_side] = p_at.z;
}

void MovePose::set_hand(int p_side, const Vector3 &p_at) {
	at[HAND_X + p_side] = p_at.x;
	at[HAND_Y + p_side] = p_at.y;
	at[HAND_Z + p_side] = p_at.z;
}

// --- from one to another ---

void MoveBlend::start(double p_seconds) {
	soon = 4.0 / MAX(0.05, p_seconds); // (as good as over by then)
	fresh = 2;
}

void MoveBlend::hold_foot(int p_side, double p_share) {
	for (int figure : { FOOT_X, FOOT_Y, FOOT_Z }) {
		off[figure + p_side] *= p_share;
		way[figure + p_side] *= p_share;
	}
}

const MovePose &MoveBlend::go(const MovePose &p_pose, double p_delta) {
	if (!begun || p_delta <= 0.0) {
		if (!begun) {
			off = rate = way = MovePose();
			fresh = 0;
			shown = p_pose;
			begun = true;
		}
		raw = p_pose;
		return shown;
	}
	const MovePose before = shown;
	for (int i = 0; i < MOVE_FIGURES; i++) {
		if (fresh == 2) { // (on from where it was, as fast as it went)
			off[i] = shown[i] + rate[i] * p_delta - p_pose[i];
			way[i] = rate[i];
		} else {
			if (fresh == 1) {
				way[i] -= (p_pose[i] - raw[i]) / p_delta;
			}
			way[i] += (-soon * soon * off[i] - 2.0 * soon * way[i]) * p_delta;
			off[i] += way[i] * p_delta;
		}
		for (int side = 0; side < 2; side++) { // (a hand that held nothing comes from nowhere)
			if ((i == HAND_X + side || i == HAND_Y + side || i == HAND_Z + side) && before[HAND_ON + side] <= 0.0005) {
				off[i] = way[i] = 0.0;
			}
		}
		shown[i] = p_pose[i] + off[i];
		rate[i] = (shown[i] - before[i]) / p_delta;
	}
	fresh = MAX(0, fresh - 1);
	raw = p_pose;
	return shown;
}

double godot::move_curve(const MoveKey *p_keys, int p_count, double p_at, double p_loop) {
	const auto key = [&](int p_index) {
		if (p_loop <= 0.0) {
			return p_keys[CLAMP(p_index, 0, p_count - 1)];
		}
		const int round = p_index < 0 ? -1 : p_index / p_count;
		const MoveKey &one = p_keys[p_index - round * p_count];
		return MoveKey{ one.when + round * p_loop, one.value };
	};
	int i = 0;
	while (i < p_count && p_at >= p_keys[i].when) {
		i++;
	}
	i--;
	if (p_loop <= 0.0 && (i < 0 || i >= p_count - 1)) {
		return key(i).value;
	}
	const auto slope = [&](int p_index) { // (none at a turn, so it never goes past a key)
		const MoveKey a = key(p_index - 1), b = key(p_index), c = key(p_index + 1);
		if (c.when <= b.when || b.when <= a.when) {
			return 0.0;
		}
		const double in = (b.value - a.value) / (b.when - a.when), out = (c.value - b.value) / (c.when - b.when);
		return in * out <= 0.0 ? 0.0 : 2.0 * in * out / (in + out);
	};
	const MoveKey a = key(i), b = key(i + 1);
	const double lasts = b.when - a.when, t = (p_at - a.when) / lasts, t2 = t * t, t3 = t2 * t;
	return a.value * (2.0 * t3 - 3.0 * t2 + 1.0) + b.value * (3.0 * t2 - 2.0 * t3) + slope(i) * lasts * (t3 - 2.0 * t2 + t) + slope(i + 1) * lasts * (t3 - t2);
}

double MoveFollow::go(double p_to, double p_speed, double p_delta) {
	rate += (p_speed * p_speed * (p_to - at) - 2.0 * p_speed * rate) * p_delta;
	return at += rate * p_delta;
}

// --- the bones ---

bool MoveRig::prepare(Skeleton3D *p_skeleton, const Vector3 (&p_neutral)[2], const Basis (&p_level)[2]) {
	if (!find(p_skeleton)) {
		return false;
	}
	remember(p_skeleton);
	hips_at = before[bones[HIPS]].origin;
	for (int side = 0; side < 2; side++) {
		Leg &leg = legs[side];
		leg.upper = walk_bone(p_skeleton, WALK_JOINT_NAMES[side * 4 + WALK_HIP]);
		leg.lower = walk_bone(p_skeleton, WALK_JOINT_NAMES[side * 4 + WALK_KNEE]);
		leg.foot = walk_bone(p_skeleton, WALK_JOINT_NAMES[side * 4 + WALK_ANKLE]);
		leg.toe = walk_bone(p_skeleton, WALK_JOINT_NAMES[side * 4 + WALK_TOE]);
		if (leg.upper < 0 || leg.lower < 0 || leg.foot < 0 || leg.toe < 0) {
			return false;
		}
		leg.level = p_level[side];
		leg.ball = leg.level.xform(p_skeleton->get_bone_pose_position(leg.toe));
		leg.hip = before[leg.upper].origin - hips_at;
		leg.thigh = before[leg.upper].origin.distance_to(before[leg.lower].origin);
		leg.shin = before[leg.lower].origin.distance_to(before[leg.foot].origin);
		neutral[side] = p_neutral[side];
		shoulder[side] = before[bones[ARM + side]].origin;
	}
	for (int i = 0; i < 3; i++) {
		back[i] = before[bones[SPINE + i]].origin - before[i == 0 ? bones[HIPS] : bones[SPINE + i - 1]].origin;
	}
	back[3] = Vector3(0.0, shoulder[0].y - before[bones[SPINE2]].origin.y, 0.0);
	upper_arm = before[bones[ARM]].origin.distance_to(before[bones[FOREARM]].origin);
	forearm = before[bones[FOREARM]].origin.distance_to(before[bones[HAND]].origin);
	return true;
}

Vector3 MoveRig::hip(const MovePose &p_pose, int p_side) const {
	return hips_at + Vector3(p_pose[PELVIS_X], p_pose[PELVIS_Y], p_pose[PELVIS_Z]) + bent(p_pose[PELVIS_YAW], p_pose[PELVIS_PITCH], p_pose[PELVIS_ROLL]).xform(legs[p_side].hip);
}

void MoveRig::within(MovePose &r_pose, int p_side, double p_share, double p_gives) const {
	const Vector3 from = r_pose.body().xform(hip(r_pose, p_side)), way = r_pose.foot(p_side) - from;
	const double most = reach(p_side) * p_share, size = way.length(), over = size - (most - p_gives);
	if (over > 0.0) {
		r_pose.set_foot(p_side, from + way * ((most - p_gives * Math::exp(-over / p_gives)) / size));
	}
}

Vector3 MoveRig::shoulder_at(const MovePose &p_pose, int p_side) const {
	const double out = p_side == 0 ? 1.0 : -1.0;
	const auto part = [&](double p_share) { // (as `apply` bends his back)
		return bent(Math::lerp(p_pose[PELVIS_YAW], p_pose[CHEST_YAW], p_share), Math::lerp(p_pose[PELVIS_PITCH], p_pose[CHEST_PITCH], p_share), Math::lerp(p_pose[PELVIS_ROLL], p_pose[CHEST_ROLL], p_share));
	};
	const Basis chest = part(1.0);
	const Vector3 across = shoulder[p_side] - hips_at - back[0] - back[1] - back[2] - back[3];
	return hips_at + Vector3(p_pose[PELVIS_X], p_pose[PELVIS_Y], p_pose[PELVIS_Z]) + part(0.0).xform(back[0]) + part(0.3).xform(back[1]) + part(0.65).xform(back[2]) + chest.xform(back[3] + turned(Z, out * p_pose[SHOULDER_UP + p_side]).xform(across));
}

Vector3 MoveRig::rolled(int p_side, double p_yaw, double p_pitch, double p_heel) const {
	const Vector3 ball = turned(Y, p_yaw).xform(legs[p_side].ball), way = Vector3(ball.x, 0.0, ball.z).normalized();
	const Basis roll(Y.cross(way), -Math::deg_to_rad(p_pitch));
	const auto over = [&](const Vector3 &p_pivot) { return p_pivot - roll.xform(p_pivot); };
	return (over(ball) + Vector3(0.0, SOLE_THICK * CLAMP(-p_pitch / WalkStyle::TOE_PITCH, 0.0, 1.0), 0.0)).lerp(over(way * -HEEL_BACK - Vector3(0.0, neutral[p_side].y, 0.0)), p_heel);
}

void MoveRig::pose_leg(Skeleton3D *p_skeleton, const Transform3D &p_body, const MovePose &p_pose, int p_side) {
	const Leg &leg = legs[p_side];
	const Vector3 joint = p_skeleton->get_bone_global_pose(leg.upper).origin, wanted = p_body.affine_inverse().xform(p_pose.foot(p_side));
	Vector3 ankle = wanted;
	const double most = reach(p_side) * STRAIGHT;
	if (joint.distance_to(ankle) > most) {
		ankle = joint + (ankle - joint).normalized() * most;
	}
	short_by[p_side] = ankle.distance_to(wanted);
	const double yaw = p_pose[FOOT_YAW + p_side], pitch = p_pose[FOOT_PITCH + p_side], out = p_side == 0 ? 1.0 : -1.0;
	const Basis aside = turned(Y, yaw);
	const Vector3 front = (Z.lerp(aside.xform(Z), 0.5) + X * out * Math::tan(Math::deg_to_rad(CLAMP(p_pose[KNEE_OUT + p_side], -60.0, 60.0)))).normalized();
	const WalkTwoBones solved(joint, ankle, leg.thigh, leg.shin, 0.001, [&](const Vector3 &p_way) { return p_way.cross(Y.cross(front)); }); // (ahead under the hip, up with the foot raised in front of it)
	walk_aim(p_skeleton, leg.upper, p_skeleton->get_bone_global_pose(leg.lower).origin, solved.middle);
	walk_aim(p_skeleton, leg.lower, p_skeleton->get_bone_global_pose(leg.foot).origin, solved.end);
	const Vector3 ball = aside.xform(leg.ball), across = Y.cross(Vector3(ball.x, 0.0, ball.z).normalized());
	Transform3D foot = p_skeleton->get_bone_global_pose(leg.foot);
	foot.basis = Basis(across, -Math::deg_to_rad(pitch)) * aside * leg.level;
	p_skeleton->set_bone_global_pose(leg.foot, foot);
	Transform3D toe = p_skeleton->get_bone_global_pose(leg.toe);
	toe.basis = Basis(across, -Math::deg_to_rad(p_pose[TOES + p_side])) * toe.basis;
	p_skeleton->set_bone_global_pose(leg.toe, toe);
}

void MoveRig::pose_arm(Skeleton3D *p_skeleton, const Transform3D &p_body, const MovePose &p_pose, int p_side, const Basis &p_chest) {
	const double out = p_side == 0 ? 1.0 : -1.0, ahead = p_pose[ARM_AHEAD + p_side], held = CLAMP(p_pose[HAND_ON + p_side], 0.0, 1.0);
	turn(p_skeleton, SHOULDER + p_side, p_chest * turned(Z, out * p_pose[SHOULDER_UP + p_side]) * turned(Y, -out * CLAMP(ahead, -60.0, 60.0) * 0.12));
	const Basis upper = turned(Y, p_pose[CHEST_YAW] * 0.5) * turned(Z, p_pose[CHEST_ROLL] * 0.85 + out * p_pose[ARM_OUT + p_side]) * turned((X + Y * out * 0.14).normalized(), -ahead); // (they lean aside with the chest, or the outer one would hang into it)
	turn(p_skeleton, ARM + p_side, upper);
	const Basis fore = upper * turned(Y, -out * p_pose[ARM_IN + p_side]) * turned((X + Y * out * 0.25).normalized(), -p_pose[ELBOW + p_side]);
	turn(p_skeleton, FOREARM + p_side, fore);
	const Vector3 wrist = before[bones[HAND + p_side]].origin, middle = fingers[p_side].empty() ? wrist : (before[knuckles[p_side][0]].origin + before[knuckles[p_side][1]].origin) * 0.5;
	const Quaternion straight = fingers[p_side].empty() ? Quaternion() : Quaternion(lab_turn_to((middle - wrist).normalized(), (wrist - before[bones[FOREARM + p_side]].origin).normalized()));
	loosen(p_skeleton, p_side, p_pose[CURL + p_side], 0.85);
	turn(p_skeleton, HAND + p_side, fore * Basis(Quaternion().slerp(straight, 0.56)) * turned(X, -p_pose[WRIST + p_side]));
	hand_off[p_side] = 0.0;
	if (held <= 0.0005) {
		return;
	}
	const int upper_bone = bones[ARM + p_side], low = bones[FOREARM + p_side], hand = bones[HAND + p_side];
	const Vector3 joint = p_skeleton->get_bone_global_pose(upper_bone).origin, elbow = p_skeleton->get_bone_global_pose(low).origin;
	Transform3D grip = p_skeleton->get_bone_global_pose(hand);
	const Vector3 place = p_body.affine_inverse().xform(p_pose.hand(p_side));
	Vector3 end = grip.origin.lerp(place, held);
	const double most = arm() * 0.995;
	if (joint.distance_to(end) > most) {
		end = joint + (end - joint).normalized() * most;
	}
	hand_off[p_side] = held > 0.995 ? end.distance_to(place) : 0.0;
	const WalkTwoBones solved(joint, end, upper_arm, forearm, 0.001, [&](const Vector3 &p_way) -> Vector3 { // the elbow: down and out, a little of where it was
		const Vector3 way = (elbow - joint).normalized() * 0.35 + X * out * (0.55 + 0.15 * p_pose[ARM_OUT + p_side] * CLAMP((joint.y - end.y) / 0.3, 0.0, 1.0)) - Y * 0.6 - Z * 0.35;
		return way - p_way * p_way.dot(way);
	});
	walk_aim(p_skeleton, upper_bone, elbow, solved.middle);
	walk_aim(p_skeleton, low, p_skeleton->get_bone_global_pose(hand).origin, solved.end);
	grip = p_skeleton->get_bone_global_pose(hand);
	if (!fingers[p_side].empty()) { // the palm on the edge, the fingers over it and ahead
		const Vector3 at = grip.origin, index = p_skeleton->get_bone_global_pose(knuckles[p_side][0]).origin - at, little = p_skeleton->get_bone_global_pose(knuckles[p_side][1]).origin - at;
		const Vector3 along = (index + little).normalized(), palm = index.cross(little).normalized() * -out;
		const Basis has(along, palm, along.cross(palm)), wants = turned(X, -p_pose[WRIST + p_side]) * Basis(Z, -Y, Z.cross(-Y)); // (the wrist bent back: the fingers up from it)
		Quaternion turn_to = (wants * has.transposed()).get_rotation_quaternion();
		if (turn_to.w < 0.0) {
			turn_to = -turn_to;
		}
		if (turn_to.w < 0.35 && turn_to.x > 0.0) {
			turn_to = -turn_to;
		} // (half way round it could go either way, and would flip from one to the other: always as a wrist bends back)
		grip.basis = Basis(Quaternion().slerpni(turn_to, held)) * grip.basis;
		p_skeleton->set_bone_global_pose(hand, grip);
		for (int joint : thumbs[p_side]) { // the thumb lies beside it on the edge, not down into it
			const PackedInt32Array next = joint >= 0 ? p_skeleton->get_bone_children(joint) : PackedInt32Array();
			if (next.is_empty()) {
				continue;
			}
			const Vector3 from = p_skeleton->get_bone_global_pose(joint).origin, to = p_skeleton->get_bone_global_pose(next[0]).origin, way = to - from;
			const Vector3 level = Vector3(way.x * 0.5 - out * 0.02, 0.0, MAX(0.02, (double)way.z)).normalized() * way.length();
			walk_aim(p_skeleton, joint, to, from + way.lerp(level, held));
		}
	}
}

void MoveRig::apply(Skeleton3D *p_skeleton, const MovePose &p_pose) {
	const Transform3D body = p_pose.body();
	remember(p_skeleton);
	Transform3D pelvis = p_skeleton->get_bone_global_pose(bones[HIPS]);
	pelvis.origin = hips_at + Vector3(p_pose[PELVIS_X], p_pose[PELVIS_Y], p_pose[PELVIS_Z]);
	pelvis.basis = bent(p_pose[PELVIS_YAW], p_pose[PELVIS_PITCH], p_pose[PELVIS_ROLL]) * before[bones[HIPS]].basis;
	p_skeleton->set_bone_global_pose(bones[HIPS], pelvis);
	const auto between = [&](int p_from, int p_to, double p_share) {
		return bent(Math::lerp(p_pose[p_from], p_pose[p_to], p_share), Math::lerp(p_pose[p_from + 1], p_pose[p_to + 1], p_share), Math::lerp(p_pose[p_from + 2], p_pose[p_to + 2], p_share));
	};
	turn(p_skeleton, SPINE, between(PELVIS_YAW, CHEST_YAW, 0.3));
	turn(p_skeleton, SPINE1, between(PELVIS_YAW, CHEST_YAW, 0.65));
	const Basis chest = between(PELVIS_YAW, CHEST_YAW, 1.0);
	turn(p_skeleton, SPINE2, chest);
	turn(p_skeleton, NECK, between(CHEST_YAW, HEAD_YAW, 0.45));
	turn(p_skeleton, HEAD, between(CHEST_YAW, HEAD_YAW, 1.0));
	for (int side = 0; side < 2; side++) {
		pose_leg(p_skeleton, body, p_pose, side);
		pose_arm(p_skeleton, body, p_pose, side, chest);
	}
}

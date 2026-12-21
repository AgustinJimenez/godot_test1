#include "arm_clearance_native.h"

#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

Vector3 closest_on_segment(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_point) {
	const Vector3 ab = p_b - p_a;
	const double length2 = ab.length_squared();
	const double t = length2 > 1e-12 ? Math::clamp((p_point - p_a).dot(ab) / length2, 0.0, 1.0) : 0.0;
	return p_a + ab * t;
}

Quaternion shortest(const Quaternion &p_q) {
	return p_q.w < 0.0 ? Quaternion(-p_q.x, -p_q.y, -p_q.z, -p_q.w) : p_q;
}

} // namespace

void ArmClearance::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_body_scale", "value"), &ArmClearance::set_body_scale);
	ClassDB::bind_method(D_METHOD("get_body_scale"), &ArmClearance::get_body_scale);
	ClassDB::bind_method(D_METHOD("set_arm_scale", "value"), &ArmClearance::set_arm_scale);
	ClassDB::bind_method(D_METHOD("get_arm_scale"), &ArmClearance::get_arm_scale);
	ClassDB::bind_method(D_METHOD("set_clearance", "value"), &ArmClearance::set_clearance);
	ClassDB::bind_method(D_METHOD("get_clearance"), &ArmClearance::get_clearance);
	ClassDB::bind_method(D_METHOD("set_thumb_radius", "value"), &ArmClearance::set_thumb_radius);
	ClassDB::bind_method(D_METHOD("get_thumb_radius"), &ArmClearance::get_thumb_radius);
	ClassDB::bind_method(D_METHOD("set_max_thumb_deg", "value"), &ArmClearance::set_max_thumb_deg);
	ClassDB::bind_method(D_METHOD("get_max_thumb_deg"), &ArmClearance::get_max_thumb_deg);
	ClassDB::bind_method(D_METHOD("set_thumb_omega", "value"), &ArmClearance::set_thumb_omega);
	ClassDB::bind_method(D_METHOD("get_thumb_omega"), &ArmClearance::get_thumb_omega);
	ClassDB::bind_method(D_METHOD("set_thumb_attack_rate", "value"), &ArmClearance::set_thumb_attack_rate);
	ClassDB::bind_method(D_METHOD("get_thumb_attack_rate"), &ArmClearance::get_thumb_attack_rate);
	ClassDB::bind_method(D_METHOD("set_thumb_release_rate", "value"), &ArmClearance::set_thumb_release_rate);
	ClassDB::bind_method(D_METHOD("get_thumb_release_rate"), &ArmClearance::get_thumb_release_rate);
	ClassDB::bind_method(D_METHOD("set_attack_rate", "value"), &ArmClearance::set_attack_rate);
	ClassDB::bind_method(D_METHOD("get_attack_rate"), &ArmClearance::get_attack_rate);
	ClassDB::bind_method(D_METHOD("set_release_rate", "value"), &ArmClearance::set_release_rate);
	ClassDB::bind_method(D_METHOD("get_release_rate"), &ArmClearance::get_release_rate);
	ClassDB::bind_method(D_METHOD("set_max_arm_deg", "value"), &ArmClearance::set_max_arm_deg);
	ClassDB::bind_method(D_METHOD("get_max_arm_deg"), &ArmClearance::get_max_arm_deg);
	ClassDB::bind_method(D_METHOD("set_max_fore_deg", "value"), &ArmClearance::set_max_fore_deg);
	ClassDB::bind_method(D_METHOD("get_max_fore_deg"), &ArmClearance::get_max_fore_deg);
	ClassDB::bind_method(D_METHOD("set_max_hand_deg", "value"), &ArmClearance::set_max_hand_deg);
	ClassDB::bind_method(D_METHOD("get_max_hand_deg"), &ArmClearance::get_max_hand_deg);
	ClassDB::bind_method(D_METHOD("get_last_push"), &ArmClearance::get_last_push);
	ClassDB::bind_method(D_METHOD("get_last_correction_deg"), &ArmClearance::get_last_correction_deg);
	ClassDB::bind_method(D_METHOD("get_peak_push"), &ArmClearance::get_peak_push);
	ClassDB::bind_method(D_METHOD("get_peak_correction_deg"), &ArmClearance::get_peak_correction_deg);
	ClassDB::bind_method(D_METHOD("get_peak_residual"), &ArmClearance::get_peak_residual);
	ClassDB::bind_method(D_METHOD("reset_peak"), &ArmClearance::reset_peak);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "body_scale"), "set_body_scale", "get_body_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "arm_scale"), "set_arm_scale", "get_arm_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "clearance"), "set_clearance", "get_clearance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thumb_radius"), "set_thumb_radius", "get_thumb_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_thumb_deg"), "set_max_thumb_deg", "get_max_thumb_deg");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thumb_omega"), "set_thumb_omega", "get_thumb_omega");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thumb_attack_rate"), "set_thumb_attack_rate", "get_thumb_attack_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thumb_release_rate"), "set_thumb_release_rate", "get_thumb_release_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attack_rate"), "set_attack_rate", "get_attack_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "release_rate"), "set_release_rate", "get_release_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_arm_deg"), "set_max_arm_deg", "get_max_arm_deg");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_fore_deg"), "set_max_fore_deg", "get_max_fore_deg");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_hand_deg"), "set_max_hand_deg", "get_max_hand_deg");
}

void ArmClearance::setup(Skeleton3D *p_skeleton) {
	set_up = true;
	usable = false;
	hips = p_skeleton->find_bone("mixamorig_Hips");
	spine = p_skeleton->find_bone("mixamorig_Spine");
	spine1 = p_skeleton->find_bone("mixamorig_Spine1");
	const char *sides[2] = { "Left", "Right" };
	for (int s = 0; s < 2; ++s) {
		const String side = sides[s];
		up_leg[s] = p_skeleton->find_bone("mixamorig_" + side + "UpLeg");
		leg[s] = p_skeleton->find_bone("mixamorig_" + side + "Leg");
		foot[s] = p_skeleton->find_bone("mixamorig_" + side + "Foot");
		arm[s] = p_skeleton->find_bone("mixamorig_" + side + "Arm");
		fore[s] = p_skeleton->find_bone("mixamorig_" + side + "ForeArm");
		hand[s] = p_skeleton->find_bone("mixamorig_" + side + "Hand");
		finger[s] = p_skeleton->find_bone("mixamorig_" + side + "HandMiddle1");
		const char *fingers[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };
		for (int f = 0; f < 5; ++f) {
			tips[s][f] = p_skeleton->find_bone("mixamorig_" + side + "Hand" + fingers[f] + "4");
			if (tips[s][f] < 0) {
				tips[s][f] = p_skeleton->find_bone("mixamorig_" + side + "Hand" + fingers[f] + "3"); // (a rig whose fingers stop at 3 bones)
			}
		}
		for (int j = 0; j < 3; ++j) {
			previous[s][j] = Quaternion();
			thumb_previous[s][j] = Quaternion();
			thumb_state[s][j] = Vector3();
			thumb_velocity[s][j] = Vector3();
			thumb[s][j] = p_skeleton->find_bone("mixamorig_" + side + "HandThumb" + String::num_int64(j + 1));
		}
		if (up_leg[s] < 0 || leg[s] < 0 || foot[s] < 0 || arm[s] < 0 || fore[s] < 0 || hand[s] < 0 || finger[s] < 0) {
			return;
		}
	}
	if (hips < 0 || spine < 0 || spine1 < 0) {
		return;
	}
	const double leg_length = (p_skeleton->get_bone_global_rest(leg[0]).origin - p_skeleton->get_bone_global_rest(up_leg[0]).origin).length() +
			(p_skeleton->get_bone_global_rest(foot[0]).origin - p_skeleton->get_bone_global_rest(leg[0]).origin).length();
	scale = leg_length > 0.05 ? leg_length / 0.86 : 1.0;
	usable = true;
}

// How far (and which way) a point of radius p_radius has to move to be clear of the body: the deepest of the capsules it is inside.
Vector3 ArmClearance::push_of(const Vector3 &p_point, double p_radius, bool p_torso, const Capsule *p_capsules, int p_count, const Vector3 &p_center) const {
	Vector3 best;
	double best_length = 0.0;
	for (int i = 0; i < p_count; ++i) {
		if (!p_torso && i == p_count - 1) { // (the last capsule is the torso)
			continue;
		}
		const Capsule &capsule = p_capsules[i];
		const Vector3 closest = closest_on_segment(capsule.a, capsule.b, p_point);
		Vector3 away = p_point - closest;
		const double distance = away.length();
		const double needed = capsule.radius + p_radius + clearance * scale;
		if (distance >= needed) {
			continue;
		}
		if (distance > 1e-5) {
			away /= distance;
		} else {
			away = p_point - p_center;
			away.y = 0.0;
			away = away.length() > 1e-5 ? away.normalized() : Vector3(1, 0, 0);
		}
		const Vector3 push = away * (needed - distance);
		if (push.length() > best_length) {
			best_length = push.length();
			best = push;
		}
	}
	return best;
}

void ArmClearance::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr) {
		return;
	}
	if (!set_up) {
		setup(skeleton);
	}
	if (!usable) {
		return;
	}
	const double s = scale;
	const double b = s * body_scale; // (body capsule radii)
	const double a = s * arm_scale; // (arm probe radii)
	const Vector3 hip_l = skeleton->get_bone_global_pose(up_leg[0]).origin;
	const Vector3 hip_r = skeleton->get_bone_global_pose(up_leg[1]).origin;
	Capsule capsules[6];
	const Vector3 back = -(hip_l - hip_r).cross(Vector3(0, 1, 0)).normalized() * (0.02 * s); // (the body mesh reaches about 10.7 cm behind the hips bone: the glutes and the lower back)
	capsules[0] = { hip_l + back, hip_r + back, 0.095 * b }; // pelvis
	capsules[1] = { hip_l, skeleton->get_bone_global_pose(leg[0]).origin, 0.088 * b }; // thighs
	capsules[2] = { hip_r, skeleton->get_bone_global_pose(leg[1]).origin, 0.088 * b };
	capsules[3] = { skeleton->get_bone_global_pose(leg[0]).origin, skeleton->get_bone_global_pose(foot[0]).origin, 0.062 * b }; // shins
	capsules[4] = { skeleton->get_bone_global_pose(leg[1]).origin, skeleton->get_bone_global_pose(foot[1]).origin, 0.062 * b };
	capsules[5] = { skeleton->get_bone_global_pose(hips).origin, skeleton->get_bone_global_pose(spine1).origin, 0.115 * b }; // the lower torso (last: only the arm's lower points test it)
	const Vector3 center = skeleton->get_bone_global_pose(hips).origin;
	const double limits[3] = { Math::deg_to_rad(max_arm_deg), Math::deg_to_rad(max_fore_deg), Math::deg_to_rad(max_hand_deg) };
	const double release = 1.0 - std::exp(-release_rate * std::max(0.0, p_delta));
	const double attack = 1.0 - std::exp(-attack_rate * std::max(0.0, p_delta));
	const double thumb_attack = 1.0 - std::exp(-thumb_attack_rate * std::max(0.0, p_delta));
	const double thumb_release = 1.0 - std::exp(-thumb_release_rate * std::max(0.0, p_delta));
	last_push = 0.0;
	last_correction_deg = 0.0;
	last_residual = 0.0;

	for (int side = 0; side < 2; ++side) {
		const int joint_bone[3] = { arm[side], fore[side], hand[side] };
		Quaternion original_local[3];
		for (int j = 0; j < 3; ++j) {
			original_local[j] = skeleton->get_bone_pose_rotation(joint_bone[j]);
		}
		double accumulated[3] = { 0.0, 0.0, 0.0 };
		Quaternion accumulated_q[3];
		for (int iteration = 0; iteration < 5; ++iteration) {
			bool any = false;
			for (int j = 2; j >= 0; --j) { // the hand first, the shoulder last
				const Vector3 shoulder = skeleton->get_bone_global_pose(arm[side]).origin;
				const Vector3 elbow = skeleton->get_bone_global_pose(fore[side]).origin;
				const Vector3 wrist = skeleton->get_bone_global_pose(hand[side]).origin;
				const Vector3 knuckle = skeleton->get_bone_global_pose(finger[side]).origin;
				const Vector3 tip = knuckle + (knuckle - wrist) * 0.9;
				struct Probe {
					Vector3 position;
					double radius;
					bool torso;
				};
				Probe probes[10] = {
					{ (shoulder + elbow) * 0.5, 0.05 * a, false },
					{ elbow, 0.042 * a, true }, // (the pivot of joint 1: only the shoulder moves it)
					{ (elbow + wrist) * 0.5, 0.04 * a, true },
					{ wrist, 0.035 * a, true },
					{ (wrist + knuckle) * 0.5, 0.05 * a, true },
				};
				for (int f = 0; f < 5; ++f) { // the real fingertips, wherever the fingers are curled to
					probes[5 + f] = { tips[side][f] >= 0 ? skeleton->get_bone_global_pose(tips[side][f]).origin : tip, 0.016 * a, true };
				}
				const Vector3 pivot = j == 0 ? shoulder : (j == 1 ? elbow : wrist);
				Vector3 torque;
				double inertia = 0.0;
				for (int p = 0; p < 10; ++p) {
					// which probes move when joint j turns: the shoulder moves every probe, the elbow those from the middle of the forearm on, the wrist the hand's two
					const bool moves = j == 0 ? true : (j == 1 ? (p >= 2) : (p >= 4));
					if (!moves) {
						continue;
					}
					const Vector3 push = push_of(probes[p].position, probes[p].radius, probes[p].torso, capsules, 6, center);
					if (push.length() < 1e-5) {
						continue;
					}
					last_push = std::max(last_push, (double)push.length());
					const Vector3 radius = probes[p].position - pivot;
					torque += radius.cross(push);
					inertia += radius.length_squared();
					any = true;
				}
				if (inertia < 1e-8 || torque.length() < 1e-6) {
					continue;
				}
				Vector3 omega = torque / inertia * 0.85;
				double angle = omega.length();
				if (angle < 1e-6) {
					continue;
				}
				const double room = std::max(0.0, limits[j] - accumulated[j]);
				angle = std::min(angle, std::min(room, 0.5));
				if (angle < 1e-6) {
					continue;
				}
				const Quaternion turn(omega.normalized(), angle);
				Transform3D pose = skeleton->get_bone_global_pose(joint_bone[j]);
				pose.basis = Basis(turn) * pose.basis;
				skeleton->set_bone_global_pose(joint_bone[j], pose);
				accumulated_q[j] = turn * accumulated_q[j];
				accumulated[j] = accumulated_q[j].get_angle();
			}
			if (!any) {
				break;
			}
		}
		// the correction as a rotation in each bone's own frame, then attack at once / release smoothly, then written back from the animated pose
		for (int j = 0; j < 3; ++j) {
			const Quaternion corrected = skeleton->get_bone_pose_rotation(joint_bone[j]);
			Quaternion delta = shortest(original_local[j].inverse() * corrected);
			// always eased, in both directions (it used to attack at once: when the wanted turn grew a little, or changed axis, the whole new correction was applied in one frame
			// and the hand popped by a centimetre); the attack is faster than the release so the arm still gets out of the body in a few frames
			const double new_angle = delta.get_angle();
			const double old_angle = previous[side][j].get_angle();
			delta = shortest(previous[side][j].slerp(delta, new_angle >= old_angle ? attack : release));
			previous[side][j] = delta;
			last_correction_deg = std::max(last_correction_deg, (double)(Math::rad_to_deg(delta.get_angle())));
			skeleton->set_bone_pose_rotation(joint_bone[j], (original_local[j] * delta).normalized());
		}
		// the thumb on its own (the hand hangs by the thigh and the thumb points into it: the arm cannot carry that out, and moving the whole arm for it was the pop): turn its three joints
		// from the tip's push, eased like the arm's correction (a push that is gone fades out, so the thumb never snaps back)
		if (thumb[side][0] >= 0 && thumb[side][1] >= 0 && thumb[side][2] >= 0 && tips[side][0] >= 0) {
			Quaternion thumb_original[3];
			for (int j = 0; j < 3; ++j) {
				thumb_original[j] = skeleton->get_bone_pose_rotation(thumb[side][j]);
			}
			double thumb_accumulated[3] = { 0.0, 0.0, 0.0 };
			Quaternion thumb_turned[3];
			for (int iteration = 0; iteration < 4; ++iteration) {
				const Vector3 tip = skeleton->get_bone_global_pose(tips[side][0]).origin;
				const Vector3 push = push_of(tip, thumb_radius * s, true, capsules, 6, center);
				if (push.length() < 1e-4) {
					break;
				}
				for (int j = 2; j >= 0; --j) {
					const Vector3 pivot = skeleton->get_bone_global_pose(thumb[side][j]).origin;
					const Vector3 tip_now = skeleton->get_bone_global_pose(tips[side][0]).origin;
					const Vector3 radius = tip_now - pivot;
					const double inertia = radius.length_squared();
					if (inertia < 1e-8) {
						continue;
					}
					Vector3 omega = radius.cross(push) / inertia * 0.6;
					double angle = omega.length();
					const double room = std::max(0.0, Math::deg_to_rad(max_thumb_deg) - thumb_accumulated[j]);
					angle = std::min(angle, std::min(room, 0.4));
					if (angle < 1e-6) {
						continue;
					}
					const Quaternion turn(omega.normalized(), angle);
					Transform3D pose = skeleton->get_bone_global_pose(thumb[side][j]);
					pose.basis = Basis(turn) * pose.basis;
					skeleton->set_bone_global_pose(thumb[side][j], pose);
					thumb_turned[j] = turn * thumb_turned[j];
					thumb_accumulated[j] = thumb_turned[j].get_angle();
				}
			}
			for (int j = 0; j < 3; ++j) {
				const Quaternion corrected = skeleton->get_bone_pose_rotation(thumb[side][j]);
				const Quaternion wanted = shortest(thumb_original[j].inverse() * corrected);
				const double wanted_angle = wanted.get_angle();
				const Vector3 target = wanted_angle > 1e-6 ? wanted.get_axis().normalized() * wanted_angle : Vector3();
				// a critically damped spring toward the wanted correction (semi-implicit Euler, substepped so a long frame cannot overshoot)
				const int steps = std::max(1, (int)std::ceil(p_delta / 0.008));
				const double h = p_delta / steps;
				for (int k = 0; k < steps; ++k) {
					thumb_velocity[side][j] += (thumb_omega * thumb_omega * (target - thumb_state[side][j]) - 2.0 * thumb_omega * thumb_velocity[side][j]) * h;
					thumb_state[side][j] += thumb_velocity[side][j] * h;
				}
				const double angle = thumb_state[side][j].length();
				const Quaternion delta = angle > 1e-6 ? Quaternion(thumb_state[side][j] / angle, angle) : Quaternion();
				thumb_previous[side][j] = delta;
				skeleton->set_bone_pose_rotation(thumb[side][j], (thumb_original[j] * delta).normalized());
			}
		}
		// what is still inside the body after the correction (the final pose of this arm)
		{
			const Vector3 shoulder = skeleton->get_bone_global_pose(arm[side]).origin;
			const Vector3 elbow = skeleton->get_bone_global_pose(fore[side]).origin;
			const Vector3 wrist = skeleton->get_bone_global_pose(hand[side]).origin;
			const Vector3 knuckle = skeleton->get_bone_global_pose(finger[side]).origin;
			const Vector3 tip = knuckle + (knuckle - wrist) * 0.9;
			Vector3 pts[10] = { (shoulder + elbow) * 0.5, elbow, (elbow + wrist) * 0.5, wrist, (wrist + knuckle) * 0.5 };
			double radii[10] = { 0.05 * a, 0.042 * a, 0.04 * a, 0.035 * a, 0.05 * a };
			for (int f = 0; f < 5; ++f) {
				pts[5 + f] = tips[side][f] >= 0 ? skeleton->get_bone_global_pose(tips[side][f]).origin : tip;
				radii[5 + f] = 0.016 * a;
			}
			for (int p = 0; p < 10; ++p) {
				last_residual = std::max(last_residual, (double)push_of(pts[p], radii[p], p != 0, capsules, 6, center).length());
			}
		}
	}
	peak_push = std::max(peak_push, last_push);
	peak_residual = std::max(peak_residual, last_residual);
	peak_correction_deg = std::max(peak_correction_deg, last_correction_deg);
}

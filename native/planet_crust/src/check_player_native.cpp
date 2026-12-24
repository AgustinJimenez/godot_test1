#include "check_player_native.h"

#include "foot_ik_modifier_native.h"
#include "foot_ik_native.h"

#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

// --- the eye ---

void PlayerEyeCheck::_ready() {
	shots = lab_argument("--shots");
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(Vector3(400.0, 1.0, 400.0));
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(box);
	StaticBody3D *floor = memnew(StaticBody3D);
	floor->add_child(shape);
	floor->set_position(Vector3(0.0, -0.5, 0.0));
	add_child(floor);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50.0, 30.0, 0.0));
	add_child(sun);
	player = lab_scene<Player>("res://actors/player/player.tscn");
	add_child(player);
	player->set_position(Vector3(0.0, 0.1, 0.0));
}

void PlayerEyeCheck::_process(double) {
	frame++;
	if (frame == 5) {
		attached = memnew(BoneAttachment3D);
		attached->set_bone_name(player->skeleton->get_bone_name(player->_head_bone_idx));
		player->skeleton->add_child(attached);
	}
	if (frame < 30) {
		return;
	}
	if (frame == 40) {
		Input::get_singleton()->action_press("move_forward");
	}
	const double t = frame * 0.02;
	player->_look_pitch = Math::sin(t * 1.3) * Math::deg_to_rad(80.0);
	player->_look_yaw = Math::sin(t * 0.9) * Math::deg_to_rad(55.0);
	if (frame % 5 == 0 && frame >= 60) {
		const Transform3D bone = attached->get_global_transform();
		const Vector3 have = player->head->get_global_position();
		worst_gap = MAX(worst_gap, (double)(bone * player->_eye_socket).origin.distance_to(have));
		nearest = MIN(nearest, (double)have.distance_to(bone.origin));
		farthest = MAX(farthest, (double)have.distance_to(bone.origin));
	}
	if (!shots.is_empty() && (frame == 100 || frame == 160 || frame == 220 || frame == 300 || frame == 380)) {
		get_viewport()->get_texture()->get_image()->save_png(vformat("%s/eye_%d.png", shots, frame));
	}
	if (frame == 600) { // (the head's mesh is about 0.1 m round the bone)
		UtilityFunctions::print(vformat("EYE_CHECK %s worst_gap=%.4f m, eye from the head bone: %.3f .. %.3f m", worst_gap < 0.003 && nearest > 0.12 ? "PASS" : "FAIL", worst_gap, nearest, farthest));
		get_tree()->quit();
	}
}

// --- the torch arm ---

void PlayerPoseProbe::_process_modification_with_delta(double) {
	const Skeleton3D *skeleton = get_skeleton();
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		seen[bone] = skeleton->get_bone_global_pose(bone).basis.orthonormalized().get_rotation_quaternion();
	}
}

namespace {
bool is_arm_track(const NodePath &p_path) {
	const String bone = p_path.get_subname(0);
	return bone.contains("Shoulder") || bone.contains("Arm") || bone.contains("Hand");
}

Quaternion turned(const Vector3 &p_axis, double p_degrees) {
	return Quaternion(p_axis, Math::deg_to_rad(p_degrees));
}

bool within(const Quaternion &p_a, const Quaternion &p_b, double p_degrees) {
	return lab_degrees_between(p_a, p_b) < p_degrees;
}
} // namespace

Quaternion PlayerTorchArmCheck::shown(const char *p_bone) const {
	const auto found = probe->seen.find(skeleton->find_bone(p_bone));
	return found != probe->seen.end() ? found->second : Quaternion();
}

void PlayerTorchArmCheck::say(bool p_ok, const String &p_what) {
	UtilityFunctions::print(p_ok ? "PASS " : "FAIL ", p_what);
	if (!p_ok) {
		failures.push_back(p_what);
	}
}

LabTask PlayerTorchArmCheck::play_frames(int p_count, bool p_wanted, bool p_twisted) {
	for (int i = 0; i < p_count; i++) {
		skeleton->set_bone_pose_rotation(skeleton->find_bone("Spine"), p_twisted ? turned(Vector3(0, 1, 0), 40.0) * turned(Vector3(1, 0, 0), 15.0) : Quaternion());
		skeleton->set_bone_pose_rotation(skeleton->find_bone("Spine2"), p_twisted ? turned(Vector3(0, 1, 0), -25.0) : Quaternion());
		modifier->update(p_wanted, 1.0 / 60.0);
		co_await lab_process_frame(this);
	}
}

LabTask PlayerTorchArmCheck::play() {
	verdict = "TORCH_ARM_CHECK";
	skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skel");
	add_child(skeleton);
	const auto add_bone = [this](const String &p_name, int p_parent, const Vector3 &p_rest) {
		const int bone = skeleton->add_bone(p_name);
		skeleton->set_bone_parent(bone, p_parent);
		skeleton->set_bone_rest(bone, Transform3D(Basis(), p_rest));
		return bone;
	};
	const int chest = add_bone("Spine2", add_bone("Spine", add_bone("Hips", -1, Vector3(0, 1, 0)), Vector3(0, 0.2, 0)), Vector3(0, 0.25, 0));
	for (String side : { "Left", "Right" }) {
		const double out = side == "Left" ? 1.0 : -1.0;
		const int shoulder = add_bone(side + "Shoulder", chest, Vector3(out * 0.08, 0.15, 0));
		const int arm = add_bone(side + "Arm", shoulder, Vector3(out * 0.12, 0, 0));
		add_bone(side + "Hand", add_bone(side + "ForeArm", arm, Vector3(out * 0.28, 0, 0)), Vector3(out * 0.25, 0, 0));
	}
	skeleton->reset_bone_poses();
	// the clips: idle = the rest everywhere; the torch idle = the right arm raised, the left unchanged
	const Quaternion fore_held = turned(Vector3(0, 1, 0), 50.0), hand_held = turned(Vector3(1, 0, 0), 20.0);
	const std::pair<const char *, Quaternion> raised[] = { { "RightShoulder", turned(Vector3(0, 0, 1), 10.0) }, { "RightArm", turned(Vector3(0, 0, 1), 70.0) }, { "RightForeArm", fore_held },
		{ "RightHand", hand_held }, { "LeftShoulder", Quaternion() }, { "LeftArm", Quaternion() }, { "LeftForeArm", Quaternion() }, { "LeftHand", Quaternion() } };
	Ref<Animation> idle, torch;
	idle.instantiate();
	torch.instantiate();
	for (const auto &bone : raised) {
		for (const Ref<Animation> &clip : { idle, torch }) {
			const int track = clip->add_track(Animation::TYPE_ROTATION_3D);
			clip->track_set_path(track, NodePath(String("Skel:") + bone.first));
			clip->rotation_track_insert_key(track, 0.0, clip == idle ? Quaternion() : bone.second);
		}
	}
	modifier = PlayerTorchArmModifier::from_clips(skeleton, idle, torch, callable_mp_static(&is_arm_track));
	say(modifier->get_upper_arm_bone() == StringName("RightArm"), vformat("the holding side is the one that differs (right), upper arm bone = %s", modifier->get_upper_arm_bone()));
	say(modifier->get_rotations().size() == 4, vformat("4 bones held (shoulder, arm, forearm, hand), got %d", modifier->get_rotations().size()));
	skeleton->add_child(modifier);
	probe = memnew(PlayerPoseProbe);
	skeleton->add_child(probe); // (after the modifier: it sees the pose the modifier made)
	co_await lab_process_frames(this, 3);

	co_await play_frames(5, false, false);
	say(within(shown("RightArm"), Quaternion(), 0.5), "not wanted: the arm is left alone");

	co_await play_frames(40, true, false);
	const Quaternion aim = modifier->get_upper_arm_global().get_rotation_quaternion();
	say(modifier->get_influence() > 0.99, vformat("wanted: influence reaches 1 (%.2f)", modifier->get_influence()));
	say(within(shown("RightArm"), aim, 1.0), vformat("wanted: the upper arm is at its torch-idle orientation (%.2f deg off)", lab_degrees_between(shown("RightArm"), aim)));

	co_await play_frames(20, true, true);
	const double drift = lab_degrees_between(shown("RightArm"), aim);
	say(drift < 1.0, vformat("chest twisted and leaned: the upper arm drifted %.2f deg from its torch-idle orientation (limit 1)", drift));
	say(within(shown("RightArm").inverse() * shown("RightForeArm"), fore_held, 0.5), "the forearm keeps its torch-idle rotation relative to the upper arm");
	say(within(shown("RightForeArm").inverse() * shown("RightHand"), hand_held, 0.5), "the hand keeps its torch-idle rotation relative to the forearm");
	say(within(shown("LeftArm"), shown("Spine2"), 0.5), "the left arm is not touched (it follows the chest)");

	co_await play_frames(60, false, false);
	say(modifier->get_influence() < 0.01, vformat("not wanted again: influence back to 0 (%.2f)", modifier->get_influence()));
	say(within(shown("RightArm"), Quaternion(), 0.5), "not wanted again: the animation's pose stands");
	finish();
}

// --- the solver ---

namespace {
constexpr double BONE = 0.45; // both bones
const Vector3 HIP(0.0, 1.0, 0.0);
const Vector3 ANIMATED_KNEE(0.0, 0.55, 0.20);
const Vector3 REST_POLE(0.0, 0.0, 1.0);
const Vector3 DOWN(0.0, -1.0, 0.0);
const Vector3 IN_REACH(0.0, 0.35, 0.22);

struct Leg {
	Vector3 knee, ankle, direction, pole;
	double distance;
};

Leg leg_of(const Dictionary &p_solved) {
	return { p_solved["knee"], p_solved["ankle"], p_solved["direction"], p_solved["pole"], p_solved["distance"] };
}

Leg solve(const Vector3 &p_target, const Vector3 &p_knee = ANIMATED_KNEE, double p_flexion = 0.0, double p_swing = 0.0) {
	return leg_of(FootIKV2Solver::solve(HIP, p_knee, p_target, BONE, BONE, REST_POLE, p_flexion, p_swing, DOWN, 0.0));
}

// Which way the knee bends: from the hip, off the line to the target.
Vector3 bend_of(const Vector3 &p_knee, const Vector3 &p_direction) {
	const Vector3 thigh = p_knee - HIP;
	return (thigh - p_direction * thigh.dot(p_direction)).normalized();
}
} // namespace

void FootIkSolverCheck::show(const char *p_name, bool p_ok, const String &p_detail) {
	UtilityFunctions::print(vformat("  %-32s %-4s %s", p_name, p_ok ? "ok" : "FAIL", p_detail));
	if (!p_ok) {
		failures.push_back(p_name);
	}
}

LabTask FootIkSolverCheck::play() {
	verdict = "FOOT_IK_V2_SOLVER_CHECK";
	constexpr double EPS = 0.0005;
	const Leg reached = solve(IN_REACH);
	const double error = reached.ankle.distance_to(IN_REACH);
	show("reachable_target_lands_on_target", error <= EPS, vformat("error=%.6f", error)); // the whole point of the solve

	double reach = solve(Vector3(0.0, -1.0, 0.0)).ankle.distance_to(HIP); // past the leg's length the ankle stops at full extension
	show("unreachable_target_clamps_to_reach", Math::abs(reach - (BONE + BONE - 0.001)) <= EPS, vformat("reach=%.4f", reach));

	reach = solve(HIP + Vector3(0.0, -0.001, 0.0)).ankle.distance_to(HIP); // tighter than the bones allow: the minimum fold, so the leg never inverts
	show("collapsed_target_clamps_to_minimum", Math::abs(reach - 0.001) <= EPS, vformat("reach=%.4f", reach));

	const double upper = Math::abs(reached.knee.distance_to(HIP) - BONE), lower = Math::abs(reached.ankle.distance_to(reached.knee) - BONE);
	show("knee_keeps_bone_lengths", upper <= EPS && lower <= EPS, vformat("upper_err=%.5f lower_err=%.5f", upper, lower));

	double side = bend_of(reached.knee, reached.direction).dot(bend_of(ANIMATED_KNEE, reached.direction)); // the pose keeps its own style
	show("knee_stays_on_animated_side", side > 0.99, vformat("dot=%.3f", side));

	const Vector3 below(0.0, 0.3, 0.0); // a straight animated leg has no bend of its own: the rest pole decides
	const Leg straight = solve(below, HIP + (below - HIP).normalized() * BONE);
	side = bend_of(straight.knee, straight.direction).dot(REST_POLE);
	show("straight_leg_uses_rest_pole", side > 0.99, vformat("dot=%.3f", side));

	// An animated knee BEHIND the hip-to-target line (the foot moved a long way in, or the hips dropped) must not fold the leg backward. This one is a little
	// forward of the hip in absolute terms but behind the line to a target that leans forward.
	const Leg backward = solve(IN_REACH, Vector3(0.0, 0.55, 0.12));
	side = bend_of(backward.knee, backward.direction).dot(REST_POLE);
	show("knee_never_bends_backward", side > 0.0, vformat("dot=%.3f", side));

	const Leg folded = solve(HIP + Vector3(0.0, -0.10, 0.05), ANIMATED_KNEE, 100.0); // close under the hip: the foot stops short
	const double flexion = 180.0 - Math::rad_to_deg((double)(HIP - folded.knee).angle_to(folded.ankle - folded.knee));
	show("knee_flexion_is_capped", flexion <= 100.5, vformat("flexion=%.1f (cap 100)", flexion));

	const Leg kicked = solve(HIP + Vector3(0.0, -0.05, 0.85), ANIMATED_KNEE, 0.0, 70.0); // far out to the side: the knee is pulled back into the cone
	const double swing = Math::rad_to_deg((double)DOWN.angle_to((kicked.knee - HIP).normalized()));
	show("hip_swing_is_capped", swing <= 70.5, vformat("swing=%.1f (cap 70)", swing));
	finish();
	co_return;
}

// --- the native maths against the reference ---

namespace {
// The two-bone leg written out plainly; FootIKV2Solver must agree with it.
Leg reference(const Vector3 &p_hip, const Vector3 &p_knee, const Vector3 &p_target, double p_upper, double p_lower, const Vector3 &p_rest_pole, double p_max_flexion, double p_max_swing, double p_bend_free) {
	const Vector3 to_target = p_target - p_hip;
	double shortest = Math::abs(p_upper - p_lower) + 0.001;
	if (p_max_flexion > 0.0) {
		const double inside = Math::deg_to_rad(180.0 - p_max_flexion);
		shortest = MAX(shortest, Math::sqrt(MAX(0.0, p_upper * p_upper + p_lower * p_lower - 2.0 * p_upper * p_lower * Math::cos(inside))));
	}
	const double distance = CLAMP((double)to_target.length(), shortest, p_upper + p_lower - 0.001);
	const Vector3 direction = to_target.normalized();
	// A knee never bends BACKWARD: as the animated bend swings against the rest pole it is blended toward the rest pole. A hard switch flipped the knee 90
	// degrees in one frame when an idle loop hovered around it.
	const Vector3 rest = (p_rest_pole - direction * p_rest_pole.dot(direction)).normalized();
	Vector3 pole = p_knee - p_hip;
	pole -= direction * pole.dot(direction);
	if (pole.length_squared() < 0.000001) {
		pole = rest;
	} else {
		pole = pole.normalized();
		// bend_free (0 resting .. 1 walking, eased): walking, only a knee bending BACKWARD is pulled back
		pole = rest.lerp(pole, Math::smoothstep(Math::lerp(-0.3, -0.9, p_bend_free), Math::lerp(0.5, -0.5, p_bend_free), (double)pole.dot(rest))).normalized();
	}
	const double along = (p_upper * p_upper - p_lower * p_lower + distance * distance) / (2.0 * distance);
	Vector3 knee = p_hip + direction * along + pole * Math::sqrt(MAX(0.0, p_upper * p_upper - along * along));
	const Vector3 thigh = (knee - p_hip) / p_upper;
	if (p_max_swing > 0.0 && DOWN.angle_to(thigh) > Math::deg_to_rad(p_max_swing)) {
		const Vector3 axis = DOWN.cross(thigh);
		if (axis.length_squared() > 0.0001) {
			knee = p_hip + DOWN.rotated(axis.normalized(), Math::deg_to_rad(p_max_swing)) * p_upper;
		}
	}
	return { knee, p_hip + direction * distance, direction, pole, distance };
}
} // namespace

LabTask FootIkNativeCheck::play() {
	verdict = "FOOT_IK_V2_NATIVE_CHECK";
	constexpr double TOLERANCE = 0.0001; // metres: single precision in both, so they agree to about 1e-6; room for the acos / cos paths
	Ref<RandomNumberGenerator> dice;
	dice.instantiate();
	dice->set_seed(11);
	const auto roll = [&](double p_from, double p_to) { return (double)dice->randf_range(p_from, p_to); };
	const auto place = [&](double p_x, double p_low, double p_high, double p_z) {
		const double x = roll(-p_x, p_x), y = roll(p_low, p_high), z = roll(-p_z, p_z);
		return Vector3(x, y, z);
	};
	double worst_solve = 0.0;
	for (int trial = 0; trial < 4000; trial++) {
		const Vector3 hip = place(1.0, 0.7, 1.1, 1.0);
		const double knee_x = roll(-0.2, 0.2), knee_z = roll(0.0, 0.3);
		const Vector3 knee = hip + Vector3(knee_x, -0.45, knee_z);
		const Vector3 target = hip + place(0.6, -1.0, -0.3, 0.6);
		const double upper = roll(0.35, 0.5), lower = roll(0.35, 0.5), free = dice->randf();
		const double flexion = trial % 3 == 0 ? 0.0 : 150.0, swing = trial % 2 == 0 ? 0.0 : 100.0;
		const Leg a = reference(hip, knee, target, upper, lower, Vector3(0, 0, -1), flexion, swing, free);
		const Leg b = leg_of(FootIKV2Solver::solve(hip, knee, target, upper, lower, Vector3(0, 0, -1), flexion, swing, DOWN, free));
		for (const double off : { (double)a.knee.distance_to(b.knee), (double)a.ankle.distance_to(b.ankle), (double)a.direction.distance_to(b.direction), (double)a.pole.distance_to(b.pole),
					 Math::abs(a.distance - b.distance) }) {
			worst_solve = MAX(worst_solve, off);
		}
	}
	constexpr int COUNT = 600;
	PackedFloat32Array foot_weight, toe_weight;
	PackedVector3Array foot_local, toe_local;
	for (int i = 0; i < COUNT; i++) {
		const double weight = dice->randf();
		foot_weight.push_back(weight);
		toe_weight.push_back(1.0 - weight);
		const double x = roll(-0.1, 0.1), y = roll(-0.1, 0.05), z = roll(-0.1, 0.2);
		foot_local.push_back(Vector3(x, y, z));
		toe_local.push_back(place(0.1, -0.05, 0.05, 0.1));
	}
	Ref<FootIKV2Native> sole;
	sole.instantiate();
	sole->set_sole(foot_weight, toe_weight, foot_local, toe_local);
	double worst_points = 0.0, worst_level = 0.0, worst_low = 0.0;
	for (int trial = 0; trial < 200; trial++) {
		const Vector3 axis = place(1.0, -1.0, 1.0, 1.0).normalized();
		const double turn = roll(0.0, 1.0);
		const Transform3D foot(Basis(Quaternion(axis, turn)), place(1.0, 0.0, 1.0, 1.0));
		const Transform3D toe(foot.basis * Basis(Vector3(1, 0, 0), roll(-0.5, 0.5)), foot.origin + Vector3(0, -0.05, 0.15));
		const double heading = roll(0.0, Math_TAU);
		const Transform3D to_world(Basis(Vector3(0, 1, 0), heading), place(5.0, 0.0, 0.0, 5.0));
		std::vector<Vector3> expected(COUNT);
		double lowest = INFINITY;
		const PackedVector3Array points = sole->points(foot, toe);
		for (int i = 0; i < COUNT; i++) {
			expected[i] = foot.basis.xform(foot_local[i]) + foot.origin * foot_weight[i] + toe.basis.xform(toe_local[i]) + toe.origin * toe_weight[i];
			worst_points = MAX(worst_points, (double)expected[i].distance_to(points[i]));
			lowest = MIN(lowest, (double)to_world.xform(expected[i]).y);
		}
		std::vector<Vector3> level; // the points within 5 mm of the lowest
		for (const Vector3 &point : expected) {
			if (to_world.xform(point).y <= lowest + 0.005) {
				level.push_back(to_world.xform(point));
			}
		}
		const PackedVector3Array native_level = sole->level_points(foot, toe, to_world, 0.005);
		if ((int64_t)level.size() != native_level.size()) {
			worst_level = MAX(worst_level, 1.0);
		} else {
			for (size_t i = 0; i < level.size(); i++) {
				worst_level = MAX(worst_level, (double)level[i].distance_to(native_level[i]));
			}
		}
		worst_low = MAX(worst_low, Math::abs(lowest - sole->lowest_world_y(foot, toe, to_world)));
	}
	const auto metres = [](double p_value) { return String::num(p_value, 9); };
	UtilityFunctions::print(vformat("worst difference (metres): solve %s  points %s  level_points %s  lowest %s  (limit %s)", metres(worst_solve), metres(worst_points), metres(worst_level), metres(worst_low),
			metres(TOLERANCE)));
	check(worst_solve < TOLERANCE, "solve");
	check(worst_points < TOLERANCE, "points");
	check(worst_level < TOLERANCE, "level_points");
	check(worst_low < TOLERANCE, "lowest_world_y");
	finish();
	co_return;
}

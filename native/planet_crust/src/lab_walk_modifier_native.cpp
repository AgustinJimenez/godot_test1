#include "lab_walk_modifier_native.h"

#include "lab_script.h"
#include "lab_walk_clips_native.h"

#include <godot_cpp/classes/engine.hpp>

#include <algorithm>

using namespace godot;

const char *const godot::WALK_JOINT_NAMES[WALK_JOINTS] = { "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase" };

namespace {
constexpr double STANDING_FLEX = 0.04; // m the hips come down, for both knees to be bent as a foot lands
constexpr double TOE_REACH = 0.24, HEEL_REACH = 0.10; // m of the moving shoe ahead of its ankle and behind it
constexpr double SHOE_GAP = 0.006; // m kept between the shoe and the tread
constexpr double SWING_CLEARANCE = 0.02, GROUND_RATE = 1.5; // m over the ground in a swing; m/s the correction may change (a tread is 0.18 m at once)
constexpr int STEPS_EACH = 3, STEP_COUNT = STEPS_EACH * 2; // planned ahead
constexpr double REACH_LEFT = 0.017; // m short of a straight leg
constexpr double HEEL_BACK = 0.055, TOE_LONG = 0.075; // m of the shoe behind its ankle where it rolls, and ahead of the ball
constexpr double LANDING_REACH = 0.988, STANDING_REACH = 0.996; // of the leg, as the foot lands and as the body goes over it
constexpr double SOLE_THICK = 0.007; // m the ball of the shoe goes down as its heel comes up
constexpr double USUAL_LIFT = 0.13, USUAL_STRIDE = 0.31; // m, that the curves of a step were fitted for
constexpr double SETTLE = 1.0, STRIDE_RATE = 0.12; // a second, on the way to the stairs

const Vector3 AHEAD(0, 0, 1); // the way the model looks, in the skeleton; the world has it along -Z

double eased(double p_t) {
	return p_t * p_t * (3.0 - 2.0 * p_t);
}
} // namespace

bool WalkStepPlan::consume(int p_side) {
	if (first_side() != p_side) {
		return false;
	}
	steps.erase(steps.begin());
	return true;
}

void WalkLabModifier::_ready() {
	const Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr) {
		return;
	}
	hips = walk_bone(skeleton, "Hips");
	spine = walk_bone(skeleton, "Spine");
	for (int i = 0; i < WALK_JOINTS; i++) {
		joint_bones[i] = walk_bone(skeleton, WALK_JOINT_NAMES[i]);
	}
	for (int side = 0; side < 2; side++) {
		Leg &leg = legs[side];
		leg.upper = joint_bones[side * 4 + WALK_HIP];
		leg.lower = joint_bones[side * 4 + WALK_KNEE];
		leg.foot = joint_bones[side * 4 + WALK_ANKLE];
		leg.arm = walk_bone(skeleton, String(WALK_SIDES[side]) + "Arm");
		leg.toe = joint_bones[side * 4 + WALK_TOE];
		ERR_FAIL_COND_MSG(leg.upper < 0 || leg.lower < 0 || leg.foot < 0 || leg.arm < 0, "Procedural walk lab: the leg/arm bones are missing");
	}
	ERR_FAIL_COND_MSG(hips < 0, "Procedural walk lab: Hips bone is missing");
	style.on = style_body.find(skeleton) && style.on;
	for (int side = 0; side < 2; side++) {
		Leg &leg = legs[side];
		if (leg.toe >= 0) {
			leg.ball = level_foot[side].value_or(skeleton->get_bone_global_pose(leg.foot).basis).xform(skeleton->get_bone_pose_position(leg.toe));
		}
	}
	ready = true;
}

void WalkLabModifier::reset_moving_state() {
	steps.reset();
	plan_ready = false;
	level = on_stairs() ? 0.0 : 1.0;
	stride_now = stride_wanted();
	for (Leg &leg : legs) {
		leg.contact_valid = leg.before_valid = leg.planted = leg.swinging = false;
		leg.plant = leg.swing_from = leg.swing_to = Vector3();
	}
}

// --- the stairs ---

double WalkLabModifier::stair_height(double p_z) const {
	if (course != nullptr) {
		return course->support_height(p_z);
	}
	return on_stair ? CLAMP((int)Math::floor((STAIR_START - p_z) / STAIR_DEPTH), 0, STAIR_STEPS) * STAIR_HEIGHT : 0.0;
}

double WalkLabModifier::root_height(double p_z) const {
	if (course != nullptr) {
		return course->root_height(p_z);
	}
	return on_stair ? CLAMP((STAIR_START - p_z) / (STAIR_DEPTH * STAIR_STEPS), 0.0, 1.0) * STAIR_STEPS * STAIR_HEIGHT : 0.0;
}

Vector3 WalkLabModifier::safe_ankle(Vector3 p_target) const {
	if (course != nullptr) {
		return course->safe_ankle(p_target, mode == WALK_UAL || mode == WALK_SPRINT, bank->toe_reach(mode), bank->heel_reach(mode));
	}
	const int step = CLAMP((int)Math::floor((STAIR_START - p_target.z) / STAIR_DEPTH), 0, STAIR_STEPS);
	if (on_stair && step > 0 && step < STAIR_STEPS) {
		const double rear = STAIR_START - step * STAIR_DEPTH;
		p_target.z = CLAMP((double)p_target.z, rear - STAIR_DEPTH + MAX(TOE_REACH, bank != nullptr ? bank->toe_reach(mode) : 0.0), rear - HEEL_REACH);
	}
	return p_target;
}

GroundHeight WalkLabModifier::course_ground() const {
	return [this](double p_z) { return stair_height(p_z); };
}

double WalkLabModifier::clear_ankle(int p_side, double p_ankle_z) const {
	return clear_ankle_at(phase, p_side, p_ankle_z);
}

// --- a frame ---

void WalkLabModifier::_process_modification_with_delta(double p_delta) {
	step_delta = p_delta > 0.0 ? p_delta : step_delta;
	pelvis_drop = 0.0;
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || !ready) {
		return;
	}
	if (bank != nullptr && mode != WALK_ORIGINAL) {
		apply_reference_pose(skeleton);
		if (walk_is_flat(mode)) {
			floor_clearance = bank->floor_clearance(mode, phase); // (the clip as it is, only raised at the hips for its shoes to clear the floor)
			lower_hips(-floor_clearance);
			seen[0].target_error = seen[1].target_error = seen[0].contact = seen[1].contact = 0.0;
			if (moving) {
				update_source_plan();
				if (course != nullptr || mode == WALK_SPRINT) { // (the sprint's stands are too short to go in and out of a hold)
					walk_clip_by_plan(skeleton);
				} else {
					hold_source_feet(skeleton);
				}
			}
			keep_pose(skeleton);
			return;
		}
	}
	if (amount <= 0.001) {
		keep_pose(skeleton);
		return;
	}
	settle(p_delta);
	Transform3D base[2][4]; // all read before anything moves
	for (int side = 0; side < 2; side++) {
		const int chain[4] = { legs[side].upper, legs[side].lower, legs[side].foot, legs[side].arm };
		for (int i = 0; i < 4; i++) {
			base[side][i] = skeleton->get_bone_global_pose(chain[i]);
		}
	}
	const double plain_height = amount * (-STANDING_FLEX + bob * (1.0 - Math::cos(phase * 2.0)) * 0.5);
	if (styled()) {
		style_body.remember(skeleton);
		style_body.pose_pelvis(skeleton, style, phase, walked, amount, level, Math::lerp(plain_height, styled_height(phase) * amount, level));
	} else {
		Transform3D hip_pose = skeleton->get_bone_global_pose(hips);
		hip_pose.origin.y += plain_height;
		skeleton->set_bone_global_pose(hips, hip_pose);
	}
	if (on_stairs() && bank != nullptr && moving) {
		sink_for_plants();
	}
	for (int side = 0; side < 2; side++) {
		solve_side(skeleton, side, base[side]);
	}
	if (styled()) {
		style_body.pose_upper(skeleton, style, phase, walked, amount, level, arm_swing);
	} else if (spine >= 0 && mode == WALK_ORIGINAL) {
		Transform3D pose = skeleton->get_bone_global_pose(spine);
		pose.basis = Basis(Vector3(0, 1, 0), Math::sin(phase) * 0.035 * amount) * pose.basis;
		skeleton->set_bone_global_pose(spine, pose);
	}
	keep_pose(skeleton);
}

void WalkLabModifier::apply_reference_pose(Skeleton3D *p_skeleton) {
	const std::vector<Transform3D> pose = bank->sample_pose(mode, phase);
	if ((int)pose.size() != p_skeleton->get_bone_count()) {
		return;
	}
	for (int bone = 0; bone < (int)pose.size(); bone++) {
		p_skeleton->set_bone_pose_position(bone, pose[bone].origin);
		p_skeleton->set_bone_pose_rotation(bone, pose[bone].basis.get_rotation_quaternion());
		p_skeleton->set_bone_pose_scale(bone, pose[bone].basis.get_scale());
	}
	reference_hips = p_skeleton->get_bone_pose_position(hips).y;
}

void WalkLabModifier::lower_hips(double p_by) {
	Vector3 at = get_skeleton()->get_bone_pose_position(hips);
	at.y -= p_by;
	get_skeleton()->set_bone_pose_position(hips, at);
}

void WalkLabModifier::keep_pose(Skeleton3D *p_skeleton) {
	pose_frame = Engine::get_singleton()->get_physics_frames();
	root = p_skeleton->get_global_position();
	poses = walk_global_poses(p_skeleton);
	for (int i = 0; i < WALK_JOINTS; i++) {
		if (joint_bones[i] >= 0) {
			joints[i] = p_skeleton->get_global_transform().xform(poses[joint_bones[i]].origin);
			joint_rotations[i] = poses[joint_bones[i]].basis.get_rotation_quaternion();
		}
	}
	for (int side = 0; side < 2; side++) {
		const Vector3 *leg = joints + side * 4;
		seen[side].knee_flex = Math::rad_to_deg((leg[WALK_KNEE] - leg[WALK_HIP]).angle_to(leg[WALK_ANKLE] - leg[WALK_KNEE]));
	}
	if (on_pose) {
		on_pose();
	}
}

// --- the walk that is made ---

void WalkLabModifier::settle(double p_delta) {
	level = Math::move_toward(level, on_stairs() ? 0.0 : 1.0, SETTLE * MAX(0.0, p_delta));
	const double wanted = stride_wanted();
	if (stride_now < 0.0 || !moving || !styled()) {
		stride_now = wanted;
	} else if (stride_now != wanted) {
		stride_now = Math::move_toward(stride_now, wanted, STRIDE_RATE * MAX(0.0, p_delta));
		steps.reset(); // (the steps that were planned are of another length)
	}
}

// Lowest with both feet on the ground, as low as the longest reach asks for, and highest over the one that stands.
double WalkLabModifier::styled_height(double p_phase) const {
	const Skeleton3D *skeleton = get_skeleton();
	const Vector3 hip = skeleton->get_bone_global_pose(legs[0].upper).origin;
	const double leg = skeleton->get_bone_pose_position(legs[0].lower).length() + skeleton->get_bone_pose_position(legs[0].foot).length();
	const double reach = leg * LANDING_REACH;
	const Vector3 landing = roll_offset(0, legs[0].ball, WalkStyle::HEEL_PITCH * style.foot_roll, 1.0); // (on its heel the ankle is higher and further back)
	const double across = Math::abs(neutral[0].z - hip.z) + stride_now + landing.z + WalkStyle::HABIT_REACH * Math::abs(style.habit_step()) + 0.4 * WalkStyle::STEP_REACH * style.step_variety, low = neutral[0].y + landing.y + Math::sqrt(MAX(0.01, reach * reach - across * across)) - hip.y, high = neutral[0].y + leg * STANDING_REACH - hip.y;
	return Math::lerp(low, MAX(low, MIN(low + style.bob, high)), WalkStyle::hips_rise(p_phase));
}

Vector3 WalkLabModifier::roll_offset(int p_side, const Vector3 &p_ball, double p_pitch, double p_heel) const {
	const Vector3 way = Vector3(p_ball.x, 0.0, p_ball.z).normalized();
	const Basis roll(Vector3(0, 1, 0).cross(way), -Math::deg_to_rad(p_pitch));
	const auto over = [&](const Vector3 &p_pivot) { return p_pivot - roll.xform(p_pivot); };
	return (over(p_ball) + Vector3(0.0, SOLE_THICK * CLAMP(-p_pitch / WalkStyle::TOE_PITCH, 0.0, 1.0), 0.0)).lerp(over(way * -HEEL_BACK - Vector3(0.0, neutral[p_side].y, 0.0)), p_heel);
}

// In the first 40% of its cycle the foot swings ahead, in the rest it stands while the body goes over it. It comes down with no speed: a cubic ahead, a squared sine up.
void WalkLabModifier::solve_side(Skeleton3D *p_skeleton, int p_side, const Transform3D (&p_base)[4]) {
	Leg &leg = legs[p_side];
	const double side_phase = phase + (p_side == 0 ? 0.0 : Math_PI), at = Math::fposmod(side_phase / Math_TAU, 1.0);
	const bool swing = at < SWING;
	const double t = swing ? at / SWING : (at - SWING) / (1.0 - SWING);
	double ahead = Math::lerp(swing ? -stride_now : stride_now, swing ? stride_now : -stride_now, eased(t)), up = swing ? Math::pow(Math::sin(Math_PI * t), 2.0) * lift : 0.0;
	const int number = (int)Math::round(walked + p_side * 0.5 - at);
	const double along = swing ? Math::lerp(eased(t), WalkStyle::swing_eased(t), styled() ? level : 0.0) : 0.0;
	Basis aside; // the foot, turned out: another way at each step, from one to the next in the air
	if (styled()) {
		const double yaw = swing ? Math::lerp(style.foot_yaw(p_side, number - 1), style.foot_yaw(p_side, number), along) : style.foot_yaw(p_side, number);
		aside = Basis(Vector3(0, 1, 0), Math::deg_to_rad(yaw * (p_side == 0 ? 1.0 : -1.0) * level * amount));
	}
	const Vector3 ball = aside.xform(leg.ball);
	double pitch = 0.0, toes = 0.0; // degrees: of the foot, + on its heel; and of the toes against it
	const Vector3 anchor(foot_x(p_side), neutral[p_side].y, neutral[p_side].z); // (the idle is one still pose)
	leg.anchor_x = anchor.x;
	Vector3 ankle = anchor + Vector3(0.0, up * amount, ahead * amount);
	if (styled()) {
		pitch = style.foot_pitch(p_side, at, number) * level * amount;
		toes = MAX(0.0, -pitch) * (swing ? 1.0 - 0.5 * WalkStyle::swing_eased(MIN(1.0, 2.0 * t)) : 1.0);
		up = swing ? Math::lerp(up, WalkStyle::swing_lift(t) * lift / USUAL_LIFT * style.lift_share(p_side, number), level) : 0.0;
		// (as over the ground: the body goes on at one speed)
		ahead = swing ? -stride_now + (2.0 * stride_now + travel() * SWING) * along - travel() * SWING * t : stride_now * (1.0 - 2.0 * t);
	}
	if (moving) {
		ankle = moving_ankle(p_side, anchor, at, ahead, up, number);
	} else if (styled()) {
		ankle = anchor + Vector3(0.0, up, ahead) * amount;
		ankle += (swing ? style.step_offset(p_side, number - 1).lerp(style.step_offset(p_side, number), along) : style.step_offset(p_side, number)) * amount;
	} else {
		ankle.y = on_ground(p_side, at, ankle); // (moving, the plant is on its tread already)
	}
	if (styled()) {
		// (over the ball as it leaves the ground, over the heel as it lands: from one to the other in the air, not at once)
		ankle += roll_offset(p_side, ball, pitch, swing ? WalkStyle::swing_eased(t) : pitch > 0.0 ? 1.0 : 0.0);
		ankle += swing ? Vector3(0.0, TOE_LONG * Math::sin(Math::deg_to_rad(MAX(0.0, -pitch - toes))), WalkStyle::swing_reach(t) * stride_now / USUAL_STRIDE * level * amount) : Vector3();
	}
	leg.asked = p_skeleton->get_global_transform().xform(ankle);
	// The idle's knee is almost on the line from hip to ankle: a pole read from it flips sides, 50 degrees in a frame. It always bends to the front.
	const WalkTwoBones solved(p_skeleton->get_bone_global_pose(leg.upper).origin, ankle, p_base[0].origin.distance_to(p_base[1].origin), p_base[1].origin.distance_to(p_base[2].origin), 0.001,
			[&](const Vector3 &p_way) {
				const Vector3 front = AHEAD.lerp(aside.xform(AHEAD), 0.5); // (the knee goes half way with the foot)
				return front - p_way * p_way.dot(front);
			});
	walk_aim(p_skeleton, leg.upper, p_skeleton->get_bone_global_pose(leg.lower).origin, solved.middle);
	walk_aim(p_skeleton, leg.lower, p_skeleton->get_bone_global_pose(leg.foot).origin, solved.end);
	Transform3D foot = p_skeleton->get_bone_global_pose(leg.foot);
	foot.basis = mode != WALK_ORIGINAL && bank != nullptr ? bank->foot_basis(mode, phase, p_side) : level_foot[p_side].value_or(p_base[2].basis); // (turned back: the sole stays level)
	if (styled()) {
		const Vector3 across = Vector3(0, 1, 0).cross(Vector3(ball.x, 0.0, ball.z).normalized());
		const Transform3D flat(aside * foot.basis, foot.origin);
		foot.basis = Basis(across, -Math::deg_to_rad(pitch)) * flat.basis;
		p_skeleton->set_bone_global_pose(leg.foot, foot);
		if (leg.toe >= 0) {
			Transform3D toe = p_skeleton->get_bone_global_pose(leg.toe);
			toe.basis = Basis(across, -Math::deg_to_rad(toes)) * toe.basis;
			p_skeleton->set_bone_global_pose(leg.toe, toe);
		}
	}
	p_skeleton->set_bone_global_pose(leg.foot, foot);
	seen[p_side].target_error = foot.origin.distance_to(ankle);
	if (mode == WALK_ORIGINAL && !style.on) {
		Transform3D arm = p_skeleton->get_bone_global_pose(leg.arm);
		arm.basis = Basis(Vector3(1, 0, 0), Math::sin(side_phase) * arm_swing * amount) * p_base[3].basis;
		p_skeleton->set_bone_global_pose(leg.arm, arm);
	}
}

// The height of an ankle over the ground that is under it: on it as it stands, a little over it as it swings.
double WalkLabModifier::on_ground(int p_side, double p_cycle, const Vector3 &p_ankle) {
	Leg &leg = legs[p_side];
	const double surface = stair_height(p_ankle.z) + neutral[p_side].y;
	const double wanted = p_cycle >= SWING ? surface : MAX((double)p_ankle.y, surface + SWING_CLEARANCE * Math::sin(Math_PI * p_cycle / SWING)); // (none as it leaves the ground and as it lands: at once, the shoe hopped)
	if (!leg.ground_known) {
		leg.ground_known = true;
		leg.ground_y = wanted;
	}
	leg.ground_y = Math::move_toward(leg.ground_y, wanted, GROUND_RATE * MAX(step_delta, 0.0001));
	return Math::lerp((double)p_ankle.y, leg.ground_y, contact_ik);
}

Vector3 WalkLabModifier::moving_ankle(int p_side, const Vector3 &p_base, double p_cycle, double p_ahead, double p_up, int p_number) {
	Leg &leg = legs[p_side];
	const Transform3D world = get_skeleton()->get_global_transform();
	const auto on_tread = [&](Vector3 p_at) {
		p_at = safe_ankle(p_at);
		p_at.y = stair_height(p_at.z) + p_base.y;
		return p_at;
	};
	if (p_cycle < SWING) {
		if (!leg.swinging) {
			leg.swing_from = leg.planted ? leg.plant : world.xform(p_base + Vector3(0.0, 0.0, -stride_now * amount));
			// ahead of where the body will be as the foot comes down
			Vector3 proposed = world.xform(p_base + Vector3(0.0, 0.0, stride_now * amount)) + Vector3(0, 0, -1) * (travel() * (SWING - p_cycle));
			const double free_z = proposed.z;
			if (on_stairs()) {
				proposed = within_reach(p_side, on_tread(proposed));
			} else if (styled()) {
				proposed += world.basis.xform(style.step_offset(p_side, p_number)) * amount;
			}
			plan_steps(p_side, proposed, free_z, p_number);
			leg.swing_to = steps.at(0).target;
			leg.planted = false;
			leg.swinging = true;
		}
		if (on_stairs() && bank != nullptr) {
			return world.affine_inverse().xform(made_ankle_now(p_side));
		}
		Vector3 at = leg.swing_from.lerp(leg.swing_to, Math::lerp(eased(p_cycle / SWING), WalkStyle::swing_eased(p_cycle / SWING), styled() ? level : 0.0));
		at.y += p_up * amount * (on_stairs() ? 1.8 : 1.0);
		return world.affine_inverse().xform(clear_stair_shoe(p_side, at));
	}
	if (leg.swinging) {
		leg.plant = leg.swing_to;
		leg.planted = true;
		leg.swinging = false;
		if (steps.consume(p_side)) {
			plan_next();
		}
	} else if (!leg.planted) { // (one leg starts half way through its stand)
		leg.plant = world.xform(p_base + Vector3(0.0, 0.0, p_ahead * amount));
		leg.plant = on_stairs() ? on_tread(leg.plant) : leg.plant;
		leg.swing_from = leg.plant; // (it came from nowhere else)
		leg.planted = true;
	}
	if (on_stairs()) {
		leg.plant.y = stair_height(leg.plant.z) + p_base.y; // (from the tread every frame: from the last frame's own height the shoe would climb)
	}
	if (on_stairs() && bank != nullptr) {
		leg.plant.y = made_ankle_now(p_side).y;
		return world.affine_inverse().xform(leg.plant);
	}
	leg.plant = clear_stair_shoe(p_side, leg.plant);
	return world.affine_inverse().xform(leg.plant);
}

// The clip's toe points down by up to 12 cm under a level ankle: raised for the whole shoe to be over its tread and the next riser. Only ever raised: brought down to the figure, a foot went under the floor.
Vector3 WalkLabModifier::clear_stair_shoe(int p_side, Vector3 p_ankle) const {
	if (!on_stairs() || bank == nullptr) {
		return p_ankle;
	}
	const double least = stair_height((double)p_ankle.z - TOE_REACH + 0.0005) + bank->shoe_drop(mode, phase, p_side) + SHOE_GAP;
	p_ankle.y = MAX((double)p_ankle.y, least);
	return p_ankle;
}

// Never a landing the leg cannot reach: going down, the next tread is ahead of the hip and below it, and the knee locked with the shoe half a metre short.
Vector3 WalkLabModifier::within_reach(int p_side, const Vector3 &p_target) const {
	const Vector3 hip = in_world(legs[p_side].upper), knee = in_world(legs[p_side].lower), ankle = in_world(legs[p_side].foot), way = p_target - hip;
	const double reach = hip.distance_to(knee) + knee.distance_to(ankle) - REACH_LEFT, distance = way.length();
	return distance <= reach || distance <= 0.0001 ? p_target : hip + way / distance * reach;
}

// --- its plan ---

// Kept as it was once made; anew only after a reset, or when the phase was set from outside.
void WalkLabModifier::plan_steps(int p_side, const Vector3 &p_first, double p_free_z, int p_number) {
	if (steps.first_side() == p_side) {
		return;
	}
	steps.reset();
	steps.append(p_first, p_side, p_free_z, p_number);
	while (steps.size() < STEP_COUNT) {
		plan_next();
	}
}

void WalkLabModifier::plan_next() {
	if (steps.size() == 0) {
		return;
	}
	const int side = 1 - steps.last().side;
	Vector3 target = steps.last().target;
	const double free_z = target.z = steps.last().free_z - travel() * 0.5;
	target.x = get_skeleton()->get_global_transform().xform(Vector3(foot_x(side), neutral[side].y, neutral[side].z)).x;
	if (on_stairs()) {
		target = safe_ankle(target);
		target.y = stair_height(target.z) + neutral[side].y;
	}
	const int number = steps.last().number + (side == 1 ? 1 : 0); // (the right foot's first is half a cycle before the left's)
	if (styled() && !on_stairs()) {
		target += get_skeleton()->get_global_transform().basis.xform(style.step_offset(side, number)) * amount;
	}
	steps.append(target, side, free_z, number);
}

// --- a clip whose feet are held ---

void WalkLabModifier::update_source_plan() {
	const double now = cycle();
	if (!plan_ready || steps.size() != STEP_COUNT) {
		seed_source_plan(now);
		for (int side = 0; side < 2; side++) {
			if (bank->contact_weight(mode, side, now) > 0.001) { // (it starts with this foot on the ground)
				Leg &leg = legs[side];
				leg.contact = in_world(leg.foot);
				leg.contact = course != nullptr ? safe_ankle(leg.contact) : leg.contact;
				leg.contact_y = leg.contact.y;
				leg.contact_valid = true;
			} else { // (in the air: from the stand a cycle before the next one)
				for (int i = steps.size() - 1; i >= 0; i--) {
					if (steps.at(i).side == side) {
						legs[side].contact = steps.at(i).target;
						legs[side].contact.z = steps.at(i).free_z + bank->travel(mode);
					}
				}
				legs[side].contact = course != nullptr ? safe_ankle(legs[side].contact) : legs[side].contact;
			}
			legs[side].before_valid = false;
		}
		plan_ready = true;
	} else {
		const int side = steps.first_side();
		const double down = bank->touchdown_phase(mode, side);
		if (now >= plan_phase ? down > plan_phase && down <= now : down > plan_phase || down <= now) {
			legs[side].before = legs[side].contact;
			legs[side].before_valid = true;
			legs[side].contact = steps.at(0).target;
			legs[side].contact_y = legs[side].contact.y;
			legs[side].contact_valid = true;
			complete_source_step(side);
		}
	}
	plan_phase = now;
}

void WalkLabModifier::seed_source_plan(double p_cycle) {
	const Transform3D world = get_skeleton()->get_global_transform();
	steps.reset();
	struct Event {
		double until;
		int side;
	};
	std::vector<Event> events;
	for (int side = 0; side < 2; side++) {
		const double until = Math::fposmod(bank->touchdown_phase(mode, side) - p_cycle, 1.0);
		for (int i = 0; i < STEPS_EACH; i++) {
			events.push_back({ until + i + (until < 0.001 ? 1.0 : 0.0), side });
		}
	}
	std::sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.until < b.until; });
	for (const Event &event : events) {
		Vector3 target = world.xform(bank->touchdown_ankle(mode, event.side));
		target.y += bank->floor_clearance(mode, bank->touchdown_phase(mode, event.side) * Math_TAU); // (raised as the drawn pose is)
		target += Vector3(0, 0, -1) * (bank->travel(mode) * event.until);
		const double free_z = target.z;
		if (course != nullptr) {
			target = safe_ankle(target);
			target.y = target.y - world.origin.y + stair_height(target.z);
		}
		steps.append(target, event.side, free_z);
	}
}

void WalkLabModifier::complete_source_step(int p_side) {
	if (!steps.consume(p_side)) {
		return;
	}
	WalkStepPlan::Step previous = {};
	for (int i = steps.size() - 1; i >= 0; i--) {
		if (steps.at(i).side == p_side) {
			previous = steps.at(i);
			break;
		}
	}
	Vector3 next = previous.target;
	const double free_z = next.z = previous.free_z - bank->travel(mode);
	if (course != nullptr) {
		next = safe_ankle(next);
		next.y += stair_height(next.z) - stair_height(previous.target.z);
	}
	steps.append(next, p_side, free_z);
}

void WalkLabModifier::hold_source_feet(Skeleton3D *p_skeleton) {
	for (int side = 0; side < 2; side++) {
		const Leg &leg = legs[side];
		Side &shown = seen[side];
		shown.source_knee = in_world(leg.lower);
		shown.shoe_corrections = 0;
		const double weight = shown.contact = bank->contact_weight(mode, side, cycle()) * CLAMP(contact_ik, 0.0, 1.0);
		if (!leg.contact_valid || weight <= 0.001) {
			shown.target_error = 0.0;
			continue;
		}
		Vector3 target = leg.contact; // (the shoe still rolls from heel to toe: up and down as much as the clip's ankle goes)
		target.y = (double)target.y + in_world(leg.foot).y - leg.contact_y;
		solve_source_leg(p_skeleton, side, target, weight);
		shown.target_error = in_world(leg.foot).distance_to(target);
	}
}

void WalkLabModifier::solve_source_leg(Skeleton3D *p_skeleton, int p_side, const Vector3 &p_target, double p_weight) {
	const Leg &leg = legs[p_side];
	const Vector3 hip = p_skeleton->get_bone_global_pose(leg.upper).origin, knee = p_skeleton->get_bone_global_pose(leg.lower).origin;
	const Transform3D foot = p_skeleton->get_bone_global_pose(leg.foot);
	const Vector3 ankle = foot.origin.lerp(p_skeleton->get_global_transform().affine_inverse().xform(p_target), p_weight);
	const bool stair_walk = mode == WALK_UAL && (course != nullptr || knees_ahead);
	const WalkTwoBones solved(hip, ankle, hip.distance_to(knee), knee.distance_to(foot.origin), stair_walk ? 0.012 : 0.001, [&](const Vector3 &p_way) -> Vector3 {
		if (mode == WALK_SPRINT || stair_walk) { // (these two get almost straight, where the clip's knee can change sides)
			return p_way.cross(Vector3(1, 0, 0)); // (ahead under the hip; and up, not nowhere, with the foot raised in front of it)
		}
		if (course == nullptr) {
			return knee - hip - p_way * (knee - hip).dot(p_way);
		}
		// Over a tread the ankle is far from the clip's: its knee is turned along with the leg, or it is behind the new line and bends the wrong way. And a little ahead, for when the clip's leg is straight.
		const Vector3 before = (foot.origin - hip).normalized();
		return lab_turn_to(before, p_way).xform(knee - hip - before * (knee - hip).dot(before)) + (AHEAD - p_way * p_way.z) * 0.05;
	});
	walk_aim(p_skeleton, leg.upper, knee, solved.middle);
	walk_aim(p_skeleton, leg.lower, p_skeleton->get_bone_global_pose(leg.foot).origin, solved.end);
	Transform3D pose = p_skeleton->get_bone_global_pose(leg.foot);
	pose.basis = foot.basis;
	p_skeleton->set_bone_global_pose(leg.foot, pose);
}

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
constexpr double STYLED_REACH = 0.997; // of the leg, that the hips leave it
constexpr double SOLE_THICK = 0.007; // m the ball of the shoe goes down as its heel comes up
constexpr double SETTLE = 1.0, STRIDE_RATE = 0.12, AMOUNT_RATE = 0.4; // a second, on the way to the stairs or to what the sliders say
constexpr double HIPS_EARLY = 0.6; // seconds before the feet the hips come down for longer steps
constexpr double FOLLOW = 10.0; // a second

constexpr double SIZE_SOON = 0.18, LEG_SOON = 0.15; // of a cycle: what follows with no jolt is that late
constexpr double SMALL_LIFT = 0.45; // of the foot lift, in the smallest step
constexpr double PUSH = 1.5, PUSH_SOON = 0.15; // of the full speed a cycle, that asks for the whole lean; cycles before
constexpr double OVER_FOOT = 0.03, STILL_SWAY = 0.004; // m aside
constexpr double LOOK_MOST = 50.0, CHEST_SHARE = 0.35; // degrees the head turns away from the way he goes; of it, the chest
constexpr double BREATH = 4.2, STILL_SWAY_TIME = 7.3; // seconds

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
	level = level_way = on_stairs() ? 0.0 : 1.0;
	stride_now = stride_wanted();
	amount_now = amount;
	shown.take(style);
	lift_now.set(lift);
	arm_now.set(arm_swing);
	hips_stride.set(stride_now);
	hips_amount.set(amount_now);
	pace.reset();
	size.set(1.0);
	bend.set(0.0);
	aside.set(0.0);
	turn_to.set(0.0);
	turn_side.set(0.0);
	turn_reach.set(0.0);
	still_time = 0.0;
	for (Leg &leg : legs) {
		leg.size.set(1.0);
		leg.same_step = INT_MIN;
		leg.heading = leg.heading_from = leg.heading_to = 0.0;
		leg.contact_valid = leg.before_valid = leg.planted = leg.swinging = false;
		leg.plant = leg.swing_from = leg.swing_to = Vector3();
		leg.stride = stride_now;
		leg.amount = amount_now;
	}
}

void WalkLabModifier::stand() {
	pace.reset(false);
	size.set(0.0);
	legs[0].size.set(0.0);
	legs[1].size.set(0.0);
}

double WalkLabModifier::advance(double p_cycles, double p_step, double p_delta) {
	bool other = false;
	if (pace.standing() && (pace.wanted || pace.asked_to_turn())) {
		const bool still = MAX(size.at, MAX(legs[0].size.at, legs[1].size.at)) < 0.005; // (sooner, the arms still swing: he goes on with the next foot)
		const int next = WalkPace::next_foot(p_cycles);
		const int first = pace.asked_to_turn() ? (pace.left_to_turn(p_cycles) > 0.0 ? 0 : 1) : style.first_foot(starts++); // (into a turn with the foot on its side: the other would cross it)
		other = first != next && still;
		if (other) { // (the one that was to leave has half a cycle more to stand, which counts as its next step)
			legs[next].same_step = (int)Math::round(p_cycles + 0.5 + next * 0.5 - Math::fposmod(p_cycles + 0.5 + next * 0.5, 1.0));
		}
	}
	return pace.advance(p_cycles, p_step, p_delta, { style.start_steps, style.stop_steps, style.brace, Math::deg_to_rad(style.turn_step), style.turn_slow, other });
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
	settle(p_delta);
	if (amount_now <= 0.001) {
		keep_pose(skeleton);
		return;
	}
	Transform3D base[2][4]; // all read before anything moves
	for (int side = 0; side < 2; side++) {
		const int chain[4] = { legs[side].upper, legs[side].lower, legs[side].foot, legs[side].arm };
		for (int i = 0; i < 4; i++) {
			base[side][i] = skeleton->get_bone_global_pose(chain[i]);
		}
	}
	const double plain_height = amount_now * (-STANDING_FLEX + bob * (1.0 - Math::cos(phase * 2.0)) * 0.5);
	if (styled()) {
		style_body.remember(skeleton);
		style_body.pose_pelvis(skeleton, shown, phase, walked, amount_now * size.at, level, Math::lerp(plain_height, styled_height(phase) * hips_amount.at, level), stride_now, aside.at);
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
		const double still = 1.0 - CLAMP(size.at, 0.0, 1.0);
		style_body.pose_upper(skeleton, shown, phase, walked, amount_now * size.at, level, arm_now.at,
				{ bend.at - still * style.breath * (0.5 - 0.5 * Math::cos(still_time * Math_TAU / BREATH)), turn_to.at * LOOK_MOST * style.turn_look * CHEST_SHARE, turn_to.at * LOOK_MOST * style.turn_look, turn_side.at });
	} else if (spine >= 0 && mode == WALK_ORIGINAL) {
		Transform3D pose = skeleton->get_bone_global_pose(spine);
		pose.basis = Basis(Vector3(0, 1, 0), Math::sin(phase) * 0.035 * amount_now) * pose.basis;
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

void WalkLabModifier::Follower::go(double p_to, double p_delta) {
	const double delta = CLAMP(p_delta, 0.0, 1.0 / 30.0);
	rate += (FOLLOW * FOLLOW * (p_to - at) - 2.0 * FOLLOW * rate) * delta;
	at += rate * delta;
	if (Math::abs(p_to - at) < 1e-6 && Math::abs(rate) < 1e-6) {
		set(p_to);
	}
}

void WalkLabModifier::Follower::go_gently(double p_to, double p_delta) {
	constexpr double ASKED_RATE = 6.0; // a second
	asked = Math::move_toward(asked, p_to, ASKED_RATE * p_delta);
	go(asked, p_delta);
}

void WalkLabModifier::settle(double p_delta) {
	const double delta = MAX(0.0, p_delta), wanted = stride_wanted();
	level_way = Math::move_toward(level_way, on_stairs() ? 0.0 : 1.0, SETTLE * delta);
	level = eased(level_way);
	settle_pace(delta);
	if (delta > 0.0) {
		shown.ease_to(style, delta);
		lift_now.go(lift, delta);
		arm_now.go(arm_swing, delta);
	} else { // (paused: what is changed is seen at once)
		shown.take(style);
		lift_now.set(lift);
		arm_now.set(arm_swing);
	}
	if (stride_now < 0.0 || !moving) {
		stride_now = wanted;
		amount_now = amount;
		hips_stride.set(stride_now);
		hips_amount.set(amount_now);
		return;
	}
	stride_now = Math::move_toward(stride_now, wanted, STRIDE_RATE * delta);
	amount_now = Math::move_toward(amount_now, amount, AMOUNT_RATE * delta);
	hips_stride.go(MAX(MAX(legs[0].stride, legs[1].stride), MIN(MAX(wanted, stride_now), stride_now + STRIDE_RATE * HIPS_EARLY)), delta);
	hips_amount.go(MAX(MAX(legs[0].amount, legs[1].amount), MIN(MAX(amount, amount_now), amount_now + AMOUNT_RATE * HIPS_EARLY)), delta);
	if (travel() != plan_travel || foot_back() != plan_back || pace.changes != plan_changes) { // (another size of steps than the plan was made with)
		plan_travel = travel();
		plan_back = foot_back();
		plan_changes = pace.changes;
		plan_again();
	}
}

// How large the walk is by now, and what he does with his weight as it changes.
void WalkLabModifier::settle_pace(double p_delta) {
	if (!moving || !styled() || pace.steady()) {
		size.set(1.0);
		bend.set(0.0);
		aside.set(0.0);
		turn_to.set(0.0);
		turn_side.set(0.0);
		turn_reach.set(0.0);
		legs[0].size.set(1.0);
		legs[1].size.set(1.0);
		return;
	}
	const double now = pace.share(walked);
	const auto apart = [&](double p_from) { return pace.way(p_from, p_from + WalkPace::HALF_STAND) / WalkPace::HALF_STAND; };
	const double soon = walked + SIZE_SOON; // (as far as the foot that lands then is ahead, or the one that leaves behind: lower than that, he crouched before his first step)
	size.go_gently(CLAMP(MAX(apart(soon), apart(soon - WalkPace::HALF_STAND)), 0.0, 1.0), p_delta);
	bend.go(style.push_lean * CLAMP(pace.push(walked + PUSH_SOON) / PUSH, -1.2, 1.2), p_delta);
	still_time += p_delta;
	turn_to.go_gently(CLAMP(Math::rad_to_deg(pace.left_to_turn(walked)) / LOOK_MOST, -1.0, 1.0), p_delta); // (from the moment he is asked, before the feet can)
	turn_side.go(style.turn_lean * CLAMP(pace.turning(walked + PUSH_SOON) / (0.5 * Math_PI) * now, -1.5, 1.5), p_delta);
	const auto turns = [&](double p_from) { return Math::abs(pace.heading(p_from + WalkPace::HALF_STAND) - pace.heading(p_from)); };
	double further = Math::abs((double)neutral[0].x) * MIN(1.0, MAX(turns(soon), turns(soon - WalkPace::HALF_STAND)));
	const Transform3D here = get_skeleton()->get_global_transform().affine_inverse();
	for (int side = 0; side < 2 && pace.was_turned(); side++) { // (he went another way than the foot was put down for)
		const double at = Math::fposmod(walked + side * 0.5, 1.0), usual = hips_stride.at * CLAMP(size.at, 0.0, 1.0) + foot_back();
		for (int look = 0; legs[side].planted && at >= SWING && look <= 6; look++) {
			const double then = walked + (1.0 - at) * look / 6.0;
			const Vector3 hip = pace.path(walked, then) * travel() + Basis(Vector3(0, 1, 0), pace.heading(then) - pace.heading(walked)).xform(Vector3(neutral[side].x, 0.0, neutral[side].z)), off = here.xform(legs[side].plant) - hip;
			further = MAX(further, Vector2(off.x, off.z).length() - usual);
		}
	}
	turn_reach.go(further, p_delta);
	double over = 0.0; // + the left foot
	for (int side = 0; side < 2; side++) {
		const double at = Math::fposmod(walked + side * 0.5, 1.0), landing = walked - at + SWING + (at > 0.6 ? 1.0 : 0.0);
		const bool comes_down = at > LEG_SOON && at <= 0.6; // (on its heel by the speed he lands with; off the ground by the length of the step)
		legs[side].size.go_gently(CLAMP(comes_down ? apart(landing) : pace.way(landing + WalkPace::HALF_STAND - 1.0, landing + WalkPace::HALF_STAND), 0.0, 1.0), p_delta);
		const bool leaves = at < SWING * 0.6 || (!pace.standing() && at > 0.9); // (over the middle again as it lands)
		over += leaves ? (side == 0 ? -1.0 : 1.0) : 0.0;
	}
	const double still = 1.0 - CLAMP(size.at, 0.0, 1.0);
	aside.go(over * OVER_FOOT * still + (pace.standing() ? STILL_SWAY * Math::sin(still_time * Math_TAU / STILL_SWAY_TIME) : 0.0), p_delta);
}

// m from the middle of a step, in the skeleton: over the ground the body goes on at one speed.
double WalkLabModifier::step_ahead(double p_stride, bool p_swing, double p_t, double p_along) const {
	const double gone = 2.0 * p_stride / (1.0 - SWING) * SWING; // by the body, in a swing
	return p_swing ? -p_stride + (2.0 * p_stride + gone) * p_along - gone * p_t : p_stride * (1.0 - 2.0 * p_t);
}

// What the roll of the foot adds to its ankle: over the ball as it leaves the ground, over the heel as it lands, from one to the other in the air and not at once.
Vector3 WalkLabModifier::rolled(int p_side, const Vector3 &p_ball, double p_pitch, double p_toes, double p_stride, bool p_swing, double p_t) const {
	const Vector3 off = roll_offset(p_side, p_ball, p_pitch, p_swing ? WalkStyle::swing_eased(p_t) : p_pitch > 0.0 ? 1.0 : 0.0);
	return p_swing ? off + Vector3(0.0, TOE_LONG * Math::sin(Math::deg_to_rad(MAX(0.0, -p_pitch - p_toes))), WalkStyle::swing_reach(p_t) * p_stride / WalkStyle::USUAL_STRIDE * MIN(1.0, shown.foot_roll)) : off;
}

// As high as the legs allow at every moment of a cycle, looked for with the very steps they take: no slider can lock a knee.
double WalkLabModifier::styled_height(double p_phase) const {
	constexpr int LOOKS = 48;
	const Skeleton3D *skeleton = get_skeleton();
	const Vector3 centre = skeleton->get_bone_global_pose(hips).origin;
	const double part = CLAMP(size.at, 0.0, 1.0), stride_at = hips_stride.at * part, more = shown.longer_step(walked) * part + turn_reach.at;
	double low = 1.0;
	for (int side = 0; side < 2; side++) {
		const Leg &leg = legs[side];
		const Vector3 joint = skeleton->get_bone_global_pose(leg.upper).origin;
		const double reach = (skeleton->get_bone_pose_position(leg.lower).length() + skeleton->get_bone_pose_position(leg.foot).length()) * STYLED_REACH;
		for (int look = 0; look < LOOKS; look++) {
			const double at = (double)look / LOOKS, body = at * Math_TAU - side * Math_PI;
			const bool swing = at < SWING;
			const double t = swing ? at / SWING : (at - SWING) / (1.0 - SWING), pitch = WalkStyle::roll_curve(at) * shown.foot_roll * part;
			const double toes = MAX(0.0, -pitch) * (swing ? 1.0 - 0.5 * WalkStyle::swing_eased(MIN(1.0, 2.0 * t)) : 1.0);
			Vector3 ankle(neutral[side].x * Math::lerp(1.0, shown.width, part), neutral[side].y + (swing ? shown.swing_lift(t) * lift_now.at / WalkStyle::USUAL_LIFT : 0.0), neutral[side].z - shown.foot_back * MIN(1.0, shown.foot_roll) * part);
			ankle.z += step_ahead(stride_at, swing, t, WalkStyle::swing_eased(t)) + (side == 0 ? 1.0 : -1.0) * WalkStyle::HABIT_REACH * shown.habit_step() * part;
			ankle += rolled(side, leg.ball, pitch, toes, stride_at, swing, t);
			const Vector3 hip = centre + shown.pelvis_move(body, part, stride_at) + shown.pelvis_basis(body, part).xform(joint - centre);
			const double along = Math::abs(ankle.z - hip.z) + more, across = ankle.x - hip.x;
			low = MIN(low, ankle.y + Math::sqrt(MAX(0.01, reach * reach - along * along - across * across)) - hip.y - shown.hips_way(body, stride_at) * part);
		}
	}
	return low + shown.hips_way(p_phase, stride_at) * part;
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
	double ahead = Math::lerp(swing ? -stride_now : stride_now, swing ? stride_now : -stride_now, eased(t)), up = swing ? Math::pow(Math::sin(Math_PI * t), 2.0) * lift_now.at : 0.0;
	const int number = (int)Math::round(walked + p_side * 0.5 - at);
	const double along = swing ? Math::lerp(eased(t), WalkStyle::swing_eased(t), styled() ? level : 0.0) : 0.0;
	double pitch = 0.0, toes = 0.0; // degrees: of the foot, + on its heel; and of the toes against it
	const double share = moving ? share_of(landing_of(p_side, number)) : 1.0;
	const Vector3 anchor(foot_x(p_side, share), neutral[p_side].y, neutral[p_side].z - foot_back() * share); // (the idle is one still pose)
	leg.anchor_x = anchor.x;
	Vector3 ankle = anchor + Vector3(0.0, up * amount_now, ahead * amount_now);
	if (styled()) {
		pitch = shown.foot_pitch(p_side, at, number) * level * amount_now * leg.size.at;
		toes = MAX(0.0, -pitch) * (swing ? 1.0 - 0.5 * WalkStyle::swing_eased(MIN(1.0, 2.0 * t)) : 1.0);
		up = swing ? Math::lerp(up, shown.swing_lift(t) * lift_now.at / WalkStyle::USUAL_LIFT * shown.lift_share(p_side, number, t) * Math::lerp(SMALL_LIFT, 1.0, leg.size.at), level) : 0.0;
		ahead = step_ahead(stride_now, swing, t, along) * leg.size.at;
	}
	if (moving) {
		ankle = moving_ankle(p_side, anchor, at, ahead, up, number);
	} else if (styled()) {
		ankle = anchor + Vector3(0.0, up, ahead) * amount_now;
		ankle += (swing ? shown.step_offset(p_side, number - 1).lerp(shown.step_offset(p_side, number), along) : shown.step_offset(p_side, number)) * amount_now;
	} else {
		ankle.y = on_ground(p_side, at, ankle); // (moving, the plant is on its tread already)
	}
	Basis aside; // the foot, turned out: another way at each step, from one to the next in the air
	if (styled()) {
		const auto out = [&](int p_step) { return shown.foot_yaw(p_side, p_step == leg.same_step && moving ? p_step - 1 : p_step); };
		const double yaw = swing ? Math::lerp(out(number - 1), out(number), along) : out(number);
		const double turned = moving ? (swing ? Math::lerp(leg.heading_from, leg.heading_to, along) : leg.heading) - pace.heading(walked) : 0.0; // (it stays as it stands while the body turns over it)
		aside = Basis(Vector3(0, 1, 0), turned + Math::deg_to_rad(yaw * (p_side == 0 ? 1.0 : -1.0) * level * amount_now));
	}
	const Vector3 ball = aside.xform(leg.ball);
	if (styled()) {
		ankle += rolled(p_side, ball, pitch, toes, stride_now * level * amount_now * leg.size.at, swing, t);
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
		arm.basis = Basis(Vector3(1, 0, 0), Math::sin(side_phase) * arm_swing * amount_now) * p_base[3].basis;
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

Vector3 WalkLabModifier::place(int p_side, int p_number) const {
	const double landing = landing_of(p_side, p_number), middle = landing + WalkPace::HALF_STAND, share = share_of(landing);
	Vector3 foot(foot_x(p_side, share), neutral[p_side].y, neutral[p_side].z - foot_back() * share);
	foot += styled() ? shown.step_offset(p_side, p_number) * (amount_now * share) : Vector3();
	const Transform3D then(Basis(Vector3(0, 1, 0), pace.heading(middle) - pace.heading(walked)), pace.path(walked, middle) * travel());
	return get_skeleton()->get_global_transform().xform(then.xform(foot));
}

// Where a foot in the air is to land, in the world: ahead of where the body will be by then.
Vector3 WalkLabModifier::aimed(int p_side, double p_cycle, int p_number, double &r_free_z) const {
	if (!on_stairs()) {
		const Vector3 at = place(p_side, p_number);
		r_free_z = at.z;
		return at;
	}
	const Transform3D world = get_skeleton()->get_global_transform();
	const double lands = walked + SWING - p_cycle, share = share_of(lands); // (half way through its stand the body is over it)
	Vector3 at = world.xform(Vector3(foot_x(p_side, share), neutral[p_side].y, neutral[p_side].z)) + Vector3(0, 0, -1) * (travel() * pace.way(walked, lands + WalkPace::HALF_STAND));
	r_free_z = at.z;
	at.z += foot_back() * share;
	return at;
}

Vector3 WalkLabModifier::moving_ankle(int p_side, const Vector3 &p_base, double p_cycle, double p_ahead, double p_up, int p_number) {
	Leg &leg = legs[p_side];
	const Transform3D world = get_skeleton()->get_global_transform();
	const auto on_tread = [&](Vector3 p_at) {
		p_at = safe_ankle(p_at);
		p_at.y = stair_height(p_at.z) + p_base.y;
		return p_at;
	};
	const bool by_plan = on_stairs() && bank != nullptr; // the way over treads; from the one on flat ground with `level`
	if (p_cycle < SWING) {
		if (!leg.swinging) {
			leg.swing_from = leg.planted ? leg.plant : world.xform(p_base + Vector3(0.0, 0.0, -stride_now * amount_now));
			double free_z = 0.0;
			Vector3 proposed = aimed(p_side, p_cycle, p_number, free_z);
			proposed = on_stairs() ? within_reach(p_side, on_tread(proposed), SWING - p_cycle) : proposed;
			plan_steps(p_side, proposed, free_z, p_number);
			leg.swing_to = steps.at(0).target;
			leg.heading = leg.planted ? leg.heading : pace.heading(walked);
			leg.planted = false;
			leg.swinging = true;
			leg.heading_from = leg.heading;
			leg.heading_to = pace.heading(landing_of(p_side, p_number) + WalkPace::HALF_STAND);
			leg.stride = stride_now;
			leg.amount = amount_now;
		}
		if (by_plan && level <= 0.0) {
			return world.affine_inverse().xform(made_ankle_now(p_side));
		}
		double along = Math::lerp(eased(p_cycle / SWING), WalkStyle::swing_eased(p_cycle / SWING), styled() ? level : 0.0);
		if (!pace.steady()) { // (a short step into a quick walk: there as late as in a whole one, or the foot waits ahead of a body that is still far)
			const double middle = walked - p_cycle + SWING + WalkPace::HALF_STAND, late = CLAMP(pace.way(middle - WalkPace::HALF_STAND, middle) / WalkPace::HALF_STAND / MAX(0.05, pace.way(middle - 1.0, middle)), 1.0, 4.0);
			along = 1.0 - (1.0 - along) * late / (1.0 + (late - 1.0) * (1.0 - along));
		}
		Vector3 at = leg.swing_from.lerp(leg.swing_to, along);
		at -= Vector3(0, 1, 0).cross(leg.swing_to - leg.swing_from) * (0.5 * (leg.heading_to - leg.heading_from) * along * (1.0 - along)); // (round the turn: straight across, it went through the other foot)
		at.y += p_up * amount_now;
		return world.affine_inverse().xform(by_plan ? made_ankle_now(p_side).lerp(at, level) : clear_stair_shoe(p_side, at));
	}
	if (leg.swinging) {
		leg.plant = leg.swing_to;
		leg.heading = leg.heading_to;
		leg.planted = true;
		leg.swinging = false;
		if (steps.consume(p_side)) {
			plan_next();
		}
	} else if (!leg.planted) { // (one leg starts half way through its stand)
		leg.plant = world.xform(p_base + Vector3(0.0, 0.0, p_ahead * amount_now));
		leg.plant = on_stairs() ? on_tread(leg.plant) : leg.plant;
		leg.heading = pace.heading(walked);
		leg.swing_from = leg.plant; // (it came from nowhere else)
		leg.planted = true;
	}
	if (on_stairs()) {
		leg.plant.y = stair_height(leg.plant.z) + p_base.y; // (from the tread every frame: from the last frame's own height the shoe would climb)
	}
	if (on_stairs() && bank != nullptr) {
		leg.plant.y = Math::lerp((double)made_ankle_now(p_side).y, (double)leg.plant.y, level);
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
// p_cycles from now, when the body has come nearer: from where the hip is as the foot leaves the ground, every long step was cut short and ended in the air.
Vector3 WalkLabModifier::within_reach(int p_side, const Vector3 &p_target, double p_cycles) const {
	const Vector3 now = in_world(legs[p_side].upper), knee = in_world(legs[p_side].lower), ankle = in_world(legs[p_side].foot), hip = now + root_moves(p_cycles);
	const double reach = now.distance_to(knee) + knee.distance_to(ankle) - REACH_LEFT, down = hip.y - p_target.y;
	const Vector3 way(p_target.x - hip.x, 0.0, p_target.z - hip.z);
	const double most = Math::sqrt(MAX(0.01, reach * reach - down * down));
	return way.length() <= most ? p_target : Vector3(hip.x, p_target.y, hip.z) + way.normalized() * most;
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

// The coming steps where the body will be by then, now that it goes faster or slower or the ground is another; the foot in the air as well, but over treads, where it has its own.
void WalkLabModifier::plan_again() {
	steps.reset();
	int side = -1;
	double at = 0.0, until = 2.0; // of the first to land
	for (int one = 0; one < 2; one++) {
		if (!legs[one].planted && !legs[one].swinging) {
			return; // (it has not begun: the plan is made as the first foot leaves the ground)
		}
		const double now = Math::fposmod(phase / Math_TAU + one * 0.5, 1.0), left = legs[one].swinging ? SWING - now : Math::fposmod(SWING - now, 1.0); // (just landed: a little less than none)
		if (left < until) {
			side = one;
			at = now;
			until = left;
		}
	}
	Leg &leg = legs[side];
	const int number = (int)Math::round(walked + side * 0.5 - at) + (!leg.swinging && at >= SWING ? 1 : 0);
	double free_z = 0.0;
	Vector3 target = aimed(side, SWING - until, number, free_z);
	if (on_stairs()) {
		target = safe_ankle(target);
		target.y = stair_height(target.z) + neutral[side].y;
	}
	if (leg.swinging && (on_stairs() || until <= 0.0)) {
		target = leg.swing_to;
	} else if (leg.swinging) {
		leg.swing_to = target;
		leg.heading_to = pace.heading(landing_of(side, number) + WalkPace::HALF_STAND);
	}
	steps.append(target, side, free_z, number);
	while (steps.size() < STEP_COUNT) {
		plan_next();
	}
}

void WalkLabModifier::plan_next() {
	if (steps.size() == 0) {
		return;
	}
	const int side = 1 - steps.last().side;
	if (!on_stairs()) {
		const int next = steps.last().number + (side == 1 ? 1 : 0);
		const Vector3 at = place(side, next);
		steps.append(at, side, at.z, next);
		return;
	}
	Vector3 target = steps.last().target;
	const int number = steps.last().number + (side == 1 ? 1 : 0); // (the right foot's first is half a cycle before the left's)
	const double middle = landing_of(side, number) + WalkPace::HALF_STAND, share = share_of(landing_of(side, number));
	const double free_z = steps.last().free_z - travel() * pace.way(middle - 0.5, middle);
	target.z = free_z + foot_back() * share;
	const Vector3 own = get_skeleton()->get_global_transform().xform(Vector3(foot_x(side, share), neutral[side].y, neutral[side].z));
	target.x = own.x;
	target.y = own.y; // (its own shoe's: with the other foot's it stood 6 mm in the ground)
	target = safe_ankle(target);
	target.y = stair_height(target.z) + neutral[side].y;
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

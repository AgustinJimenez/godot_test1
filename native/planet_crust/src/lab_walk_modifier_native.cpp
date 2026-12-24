#include "lab_walk_modifier_native.h"

#include "lab_script.h"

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
constexpr double STAIR_DROP_RATE = 0.6, STAIR_DROP_MAX = 0.40; // m/s and m the hips come down for a leg to reach the tread below
constexpr double COURSE_DROP_MAX = 0.25;
constexpr double REACH_LEFT = 0.017; // m short of a straight leg

const Vector3 AHEAD(0, 0, 1); // the way the model looks, in the skeleton; the world has it along -Z

double eased(double p_t) {
	return p_t * p_t * (3.0 - 2.0 * p_t);
}

void aim(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_child, const Vector3 &p_target) {
	Transform3D pose = p_skeleton->get_bone_global_pose(p_bone);
	const Vector3 from = p_child - pose.origin, to = p_target - pose.origin;
	if (from.length_squared() >= 0.000001 && to.length_squared() >= 0.000001) {
		pose.basis = Basis(lab_turn_to(from, to)) * pose.basis;
		p_skeleton->set_bone_global_pose(p_bone, pose);
	}
}

// Two bones from p_from to p_to, bent towards p_pole; their lengths, and how far short of straight they stay.
struct TwoBones {
	Vector3 middle, end;
	template <typename Pole>
	TwoBones(const Vector3 &p_from, const Vector3 &p_to, double p_upper, double p_lower, double p_margin, Pole p_pole) {
		const Vector3 way = p_to - p_from, direction = way.normalized();
		const double distance = CLAMP((double)way.length(), Math::abs(p_upper - p_lower) + 0.001, p_upper + p_lower - p_margin);
		const double along = (p_upper * p_upper - p_lower * p_lower + distance * distance) / (2.0 * distance), out = Math::sqrt(MAX(0.0, p_upper * p_upper - along * along));
		Vector3 pole = p_pole(direction);
		if (pole.length_squared() < 0.000001) {
			pole = Vector3(1, 0, 0) - direction * direction.x;
		}
		end = p_from + direction * distance;
		middle = p_from + direction * along + pole.normalized() * out;
	}
};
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
	hips = skeleton->find_bone("Hips");
	spine = skeleton->find_bone("Spine");
	for (int i = 0; i < WALK_JOINTS; i++) {
		joint_bones[i] = skeleton->find_bone(WALK_JOINT_NAMES[i]);
	}
	for (int side = 0; side < 2; side++) {
		Leg &leg = legs[side];
		leg.upper = joint_bones[side * 4 + WALK_HIP];
		leg.lower = joint_bones[side * 4 + WALK_KNEE];
		leg.foot = joint_bones[side * 4 + WALK_ANKLE];
		leg.arm = skeleton->find_bone(String(WALK_SIDES[side]) + "Arm");
		ERR_FAIL_COND_MSG(leg.upper < 0 || leg.lower < 0 || leg.foot < 0 || leg.arm < 0, "Procedural walk lab: MotusMan leg/arm bones are missing");
	}
	ERR_FAIL_COND_MSG(hips < 0, "Procedural walk lab: Hips bone is missing");
	ready = true;
}

void WalkLabModifier::reset_moving_state() {
	steps.reset();
	plan_ready = false;
	stair_drop = 0.0;
	for (Leg &leg : legs) {
		leg.contact_valid = leg.planted = leg.swinging = false;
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
		return course->safe_ankle(p_target, mode == WALK_UAL || mode == WALK_SPRINT);
	}
	const int step = CLAMP((int)Math::floor((STAIR_START - p_target.z) / STAIR_DEPTH), 0, STAIR_STEPS);
	if (on_stair && step > 0 && step < STAIR_STEPS) {
		const double rear = STAIR_START - step * STAIR_DEPTH;
		p_target.z = CLAMP((double)p_target.z, rear - STAIR_DEPTH + TOE_REACH, rear - HEEL_REACH);
	}
	return p_target;
}

GroundHeight WalkLabModifier::course_ground() const {
	const WalkCourse *on = course;
	return [on](double p_z) { return on->support_height(p_z); };
}

double WalkLabModifier::clear_ankle(int p_side, double p_ankle_z) const {
	return bank->shoe_clearance_ankle(mode, phase, p_side, p_ankle_z, course_ground()) + SHOE_GAP;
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
				if (course != nullptr && mode == WALK_UAL) {
					lower_for_course();
				}
				hold_source_feet(skeleton);
			}
			keep_pose(skeleton);
			return;
		}
	}
	if (amount <= 0.001) {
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
	Transform3D hip_pose = skeleton->get_bone_global_pose(hips);
	hip_pose.origin.y += amount * (-STANDING_FLEX + bob * (1.0 - Math::cos(phase * 2.0)) * 0.5);
	skeleton->set_bone_global_pose(hips, hip_pose);
	if (course != nullptr && walk_is_stair(mode)) { // (for the original walk it traded its hover for shoes in the tread)
		lower_for_stairs();
	}
	for (int side = 0; side < 2; side++) {
		solve_side(skeleton, side, base[side]);
	}
	if (spine >= 0 && mode == WALK_ORIGINAL) {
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

// In the first 40% of its cycle the foot swings ahead, in the rest it stands while the body goes over it. It comes down with no speed: a cubic ahead, a squared sine up.
void WalkLabModifier::solve_side(Skeleton3D *p_skeleton, int p_side, const Transform3D (&p_base)[4]) {
	Leg &leg = legs[p_side];
	const double side_phase = phase + (p_side == 0 ? 0.0 : Math_PI), at = Math::fposmod(side_phase / Math_TAU, 1.0);
	const bool swing = at < SWING;
	const double t = swing ? at / SWING : (at - SWING) / (1.0 - SWING);
	const double ahead = Math::lerp(swing ? -stride : stride, swing ? stride : -stride, eased(t)), up = swing ? Math::pow(Math::sin(Math_PI * t), 2.0) * lift : 0.0;
	const Vector3 anchor = mode != WALK_ORIGINAL ? neutral[p_side] : p_base[2].origin;
	leg.anchor_x = anchor.x;
	Vector3 ankle = anchor + Vector3(0.0, up * amount, ahead * amount);
	if (moving) {
		ankle = moving_ankle(p_side, anchor, at, ahead, up);
	} else {
		ankle.y = on_ground(p_side, at, ankle); // (moving, the plant is on its tread already)
	}
	// The idle's knee is almost on the line from hip to ankle: a pole read from it flips sides, 50 degrees in a frame. It always bends to the front.
	const TwoBones solved(p_skeleton->get_bone_global_pose(leg.upper).origin, ankle, p_base[0].origin.distance_to(p_base[1].origin), p_base[1].origin.distance_to(p_base[2].origin), 0.001,
			[](const Vector3 &p_way) { return AHEAD - p_way * p_way.z; });
	aim(p_skeleton, leg.upper, p_skeleton->get_bone_global_pose(leg.lower).origin, solved.middle);
	aim(p_skeleton, leg.lower, p_skeleton->get_bone_global_pose(leg.foot).origin, solved.end);
	Transform3D foot = p_skeleton->get_bone_global_pose(leg.foot);
	foot.basis = mode != WALK_ORIGINAL && bank != nullptr ? bank->foot_basis(mode, phase, p_side) : p_base[2].basis; // (turned back: the sole stays level)
	p_skeleton->set_bone_global_pose(leg.foot, foot);
	seen[p_side].target_error = foot.origin.distance_to(ankle);
	if (mode == WALK_ORIGINAL) {
		Transform3D arm = p_skeleton->get_bone_global_pose(leg.arm);
		arm.basis = Basis(Vector3(1, 0, 0), Math::sin(side_phase) * arm_swing * amount) * p_base[3].basis;
		p_skeleton->set_bone_global_pose(leg.arm, arm);
	}
}

// The height of an ankle over the ground that is under it: on it as it stands, a little over it as it swings.
double WalkLabModifier::on_ground(int p_side, double p_cycle, const Vector3 &p_ankle) {
	Leg &leg = legs[p_side];
	const double surface = stair_height(p_ankle.z) + neutral[p_side].y;
	const double wanted = p_cycle >= SWING ? surface : MAX((double)p_ankle.y, surface + SWING_CLEARANCE);
	if (!leg.ground_known) {
		leg.ground_known = true;
		leg.ground_y = wanted;
	}
	leg.ground_y = Math::move_toward(leg.ground_y, wanted, GROUND_RATE * MAX(step_delta, 0.0001));
	return Math::lerp((double)p_ankle.y, leg.ground_y, contact_ik);
}

Vector3 WalkLabModifier::moving_ankle(int p_side, const Vector3 &p_base, double p_cycle, double p_ahead, double p_up) {
	Leg &leg = legs[p_side];
	const Transform3D world = get_skeleton()->get_global_transform();
	const auto on_tread = [&](Vector3 p_at) {
		p_at = safe_ankle(p_at);
		p_at.y = stair_height(p_at.z) + p_base.y;
		return p_at;
	};
	if (p_cycle < SWING) {
		if (!leg.swinging) {
			leg.swing_from = leg.planted ? leg.plant : world.xform(p_base + Vector3(0.0, 0.0, -stride * amount));
			// ahead of where the body will be as the foot comes down
			Vector3 proposed = world.xform(p_base + Vector3(0.0, 0.0, stride * amount)) + Vector3(0, 0, -1) * (travel() * (SWING - p_cycle));
			if (on_stairs()) {
				proposed = within_reach(p_side, on_tread(proposed));
			}
			plan_steps(p_side, proposed);
			leg.swing_to = steps.at(0).target;
			leg.planted = false;
			leg.swinging = true;
		}
		Vector3 at = leg.swing_from.lerp(leg.swing_to, eased(p_cycle / SWING));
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
		leg.planted = true;
	}
	if (on_stairs()) {
		leg.plant.y = stair_height(leg.plant.z) + p_base.y; // (from the tread every frame: from the last frame's own height the shoe would climb)
	}
	leg.plant = clear_stair_shoe(p_side, leg.plant);
	return world.affine_inverse().xform(leg.plant);
}

// The clip's toe points down by up to 12 cm under a level ankle: raised for the whole shoe to be over its tread and the next riser. Only ever raised: brought down to the figure, a foot went under the floor.
Vector3 WalkLabModifier::clear_stair_shoe(int p_side, Vector3 p_ankle) const {
	if (!on_stairs() || bank == nullptr) {
		return p_ankle;
	}
	const double least = course != nullptr ? clear_ankle(p_side, p_ankle.z) : stair_height((double)p_ankle.z - TOE_REACH + 0.0005) + bank->shoe_drop(mode, phase, p_side) + SHOE_GAP;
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
void WalkLabModifier::plan_steps(int p_side, const Vector3 &p_first) {
	if (steps.first_side() == p_side) {
		return;
	}
	steps.reset();
	steps.append(p_first, p_side);
	while (steps.size() < STEP_COUNT) {
		plan_next();
	}
}

void WalkLabModifier::plan_next() {
	if (steps.size() == 0) {
		return;
	}
	const int side = 1 - steps.last().side;
	Vector3 target = steps.last().target + Vector3(0, 0, -1) * (travel() * 0.5);
	target.x = get_skeleton()->get_global_transform().xform(neutral[side]).x;
	if (on_stairs()) {
		target = safe_ankle(target);
		target.y = stair_height(target.z) + neutral[side].y;
	}
	steps.append(target, side);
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
			}
		}
		plan_ready = true;
	} else {
		const int side = steps.first_side();
		const double down = bank->touchdown_phase(mode, side);
		if (now >= plan_phase ? down > plan_phase && down <= now : down > plan_phase || down <= now) {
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
		if (course != nullptr) {
			target = safe_ankle(target);
			target.y = target.y - world.origin.y + stair_height(target.z);
		}
		steps.append(target, event.side);
	}
}

void WalkLabModifier::complete_source_step(int p_side) {
	if (!steps.consume(p_side)) {
		return;
	}
	Vector3 previous;
	for (int i = steps.size() - 1; i >= 0; i--) {
		if (steps.at(i).side == p_side) {
			previous = steps.at(i).target;
			break;
		}
	}
	Vector3 next = previous + Vector3(0, 0, -1) * bank->travel(mode);
	if (course != nullptr) {
		next = safe_ankle(next);
		next.y += stair_height(next.z) - stair_height(previous.z);
	}
	steps.append(next, p_side);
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
			if (course != nullptr) {
				clear_source_shoe(p_skeleton, side, weight);
			}
			continue;
		}
		Vector3 target = leg.contact; // (the shoe still rolls from heel to toe: up and down as much as the clip's ankle goes)
		target.y = course != nullptr ? clear_ankle(side, target.z) : (double)target.y + in_world(leg.foot).y - leg.contact_y;
		solve_source_leg(p_skeleton, side, target, weight);
		if (course != nullptr) {
			clear_source_shoe(p_skeleton, side, weight);
		}
		shown.target_error = in_world(leg.foot).distance_to(target);
	}
}

double WalkLabModifier::drop_for_reach(int p_side, const Vector3 &p_target) const {
	const Vector3 hip = in_world(legs[p_side].upper), knee = in_world(legs[p_side].lower), ankle = in_world(legs[p_side].foot);
	const double reach = hip.distance_to(knee) + knee.distance_to(ankle) - REACH_LEFT, across = Vector2(hip.x - p_target.x, hip.z - p_target.z).length();
	return across >= reach ? 0.0 : MAX(0.0, hip.y - (p_target.y + Math::sqrt(reach * reach - across * across))); // (too far across: going down does not help)
}

// The hips as far down as the feet on the ground ask for: short of its place on the tread, a shoe lands across the next riser. By the weight each foot is held with, as it is that point the leg goes to.
void WalkLabModifier::lower_for_course() {
	double drop = 0.0;
	for (int side = 0; side < 2; side++) {
		const double weight = bank->contact_weight(mode, side, cycle());
		if (legs[side].contact_valid && weight > 0.001) {
			Vector3 target = legs[side].contact;
			target.y = clear_ankle(side, target.z);
			drop = MAX(drop, drop_for_reach(side, in_world(legs[side].foot).lerp(target, weight)));
		}
	}
	if (drop > 0.0) {
		pelvis_drop = MIN(drop, COURSE_DROP_MAX);
		lower_hips(pelvis_drop);
	}
}

// The same for the stair gait's plants, but slowly: a new plant asks for a whole tread at once, and the upper leg turned 30 degrees in a frame.
void WalkLabModifier::lower_for_stairs() {
	double drop = 0.0;
	for (int side = 0; side < 2; side++) {
		drop = legs[side].planted ? MAX(drop, drop_for_reach(side, legs[side].plant)) : drop;
	}
	stair_drop = Math::move_toward(stair_drop, MIN(drop, STAIR_DROP_MAX), STAIR_DROP_RATE * step_delta);
	if (stair_drop > 0.0001) {
		pelvis_drop = stair_drop;
		lower_hips(stair_drop);
	}
}

void WalkLabModifier::clear_source_shoe(Skeleton3D *p_skeleton, int p_side, double p_weight) {
	for (int attempt = 0; attempt < 10; attempt++) { // (moving the ankle changes what is under the shoe)
		Vector3 ankle = in_world(legs[p_side].foot);
		const double required = seen[p_side].shoe_required = clear_ankle(p_side, ankle.z);
		if ((p_weight < 0.8 && ankle.y >= required - 0.001) || Math::abs(ankle.y - required) < 0.001) {
			break;
		}
		ankle.y = required;
		seen[p_side].shoe_corrections++;
		solve_source_leg(p_skeleton, p_side, ankle, 1.0);
	}
}

void WalkLabModifier::solve_source_leg(Skeleton3D *p_skeleton, int p_side, const Vector3 &p_target, double p_weight) {
	const Leg &leg = legs[p_side];
	const Vector3 hip = p_skeleton->get_bone_global_pose(leg.upper).origin, knee = p_skeleton->get_bone_global_pose(leg.lower).origin;
	const Transform3D foot = p_skeleton->get_bone_global_pose(leg.foot);
	const Vector3 ankle = foot.origin.lerp(p_skeleton->get_global_transform().affine_inverse().xform(p_target), p_weight);
	const bool stair_walk = mode == WALK_UAL && course != nullptr;
	const TwoBones solved(hip, ankle, hip.distance_to(knee), knee.distance_to(foot.origin), stair_walk ? 0.012 : 0.001, [&](const Vector3 &p_way) {
		return mode == WALK_SPRINT || stair_walk ? AHEAD - p_way * p_way.z : knee - hip - p_way * (knee - hip).dot(p_way); // (these two get almost straight, where the clip's knee can change sides)
	});
	aim(p_skeleton, leg.upper, knee, solved.middle);
	aim(p_skeleton, leg.lower, p_skeleton->get_bone_global_pose(leg.foot).origin, solved.end);
	Transform3D pose = p_skeleton->get_bone_global_pose(leg.foot);
	pose.basis = foot.basis;
	p_skeleton->set_bone_global_pose(leg.foot, pose);
}

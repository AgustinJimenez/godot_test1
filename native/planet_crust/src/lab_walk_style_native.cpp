#include "lab_walk_style_native.h"

#include "lab_script.h"
#include "lab_walk_bank_native.h"

#include <iterator>

using namespace godot;

namespace {
constexpr double FEET_LEAD = 0.1 * Math_PI; // the feet are furthest apart a twentieth of a cycle before the half
constexpr double GLANCE_CYCLES = 2.2; // a look aside takes

// What is varied. Those of the arms and the steps take two: a side each.
enum Channel { ARM_SIZE, ARM_CENTRE = 2, ARM_TIME = 4, ARM_ELBOW = 6, CHEST_SIZE = 8, PELVIS_SIZE, DRIFT_LEAN, DRIFT_TURN, DRIFT_TILT, HEAD_PITCH, HEAD_YAW, HEAD_ROLL, STEP_LONG, STEP_WIDE = 18, STEP_LIFT = 20, STEP_ROLL = 22, GLANCE = 24, HAND_CURL = 27, PACE = 29, STEP_YAW = 30,
	HABIT_ARM = 40, HABIT_CENTRE, HABIT_ELBOW, HABIT_TIME, HABIT_OUT, HABIT_SHOULDER, HABIT_CHEST, HABIT_HEAD, HABIT_HIP, HABIT_FOOT, HABIT_STEP, HABIT_PACE, HABIT_ROLL, HABIT_HAND, HABIT_FIRST, FIRST_FOOT };

double random_at(int p_seed, int p_channel, int p_index) { // -1..1
	uint32_t h = (uint32_t)p_seed * 374761393u + (uint32_t)p_channel * 668265263u + (uint32_t)p_index * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h = (h ^ (h >> 16)) * 2654435761u;
	h ^= h >> 15;
	return h / 2147483647.5 - 1.0;
}

Basis turned(const Vector3 &p_axis, double p_degrees) {
	return Basis(p_axis, Math::deg_to_rad(p_degrees));
}

// Of the foot's pitch over a cycle, degrees: a cubic B-spline through none of them, but with no corner anywhere. Flat between a half and 0.7.
constexpr double ROLL[] = { -52.34, -72.67, -52.08, -35.84, -20.90, -12.41, -4.42, 0.65, 10.95, 25.03, 9.94, 1.73, -0.03, 0.0, 0.0, 0.0, 0.0, -1.48, -2.40, -2.25, -1.55, -1.94, -5.27, -13.26, -28.24 };

constexpr double EASE = 8.0, FADE = 1.0; // a second, how soon a figure is where it is asked to be; seconds from one variation to the next

double wander_of(int p_seed, int p_channel, double p_cycles, double p_rate) {
	const double at = p_cycles * p_rate + p_channel * 0.37; // (they do not all turn at the same moment)
	const int cell = (int)Math::floor(at);
	return Math::cubic_interpolate(random_at(p_seed, p_channel, cell), random_at(p_seed, p_channel, cell + 1), random_at(p_seed, p_channel, cell - 1), random_at(p_seed, p_channel, cell + 2), at - cell);
}

double habit_of(int p_seed, int p_channel) {
	const double one = random_at(p_seed, p_channel, 0);
	return (one < 0.0 ? -1.0 : 1.0) * (0.6 + 0.4 * Math::abs(one));
}

double swing_bump(double p_t) {
	return 64.0 * Math::pow(p_t * (1.0 - p_t), 3.0);
}

const Vector3 X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1); // the body's left, up and ahead
} // namespace

void WalkStyle::take(const WalkStyle &p_wanted) {
	*this = p_wanted;
	last_seed = seed;
	last_glance_steps = glance_steps;
	fresh = 1.0;
	rates = {};
}

void WalkStyle::ease_to(const WalkStyle &p_wanted, double p_delta) {
	const double delta = MIN(p_delta, 1.0 / 30.0);
	on = p_wanted.on;
	for (size_t i = 0; i < std::size(EASED); i++) {
		double &value = this->*EASED[i];
		const double off = p_wanted.*EASED[i] - value;
		rates[i] += (EASE * EASE * off - 2.0 * EASE * rates[i]) * delta;
		value += rates[i] * delta;
		if (Math::abs(off) < 1e-5 && Math::abs(rates[i]) < 1e-5) {
			value = p_wanted.*EASED[i];
			rates[i] = 0.0;
		}
	}
	if (fresh >= 1.0 && (seed != p_wanted.seed || glance_steps != p_wanted.glance_steps)) { // (one at a time: a third would cut the second short)
		last_seed = seed;
		last_glance_steps = glance_steps;
		seed = p_wanted.seed;
		glance_steps = p_wanted.glance_steps;
		fresh = 0.0;
	}
	fresh = MIN(1.0, fresh + delta / FADE);
}

double WalkStyle::at_step(int p_channel, int p_step) const {
	return fade(random_at(last_seed, p_channel, p_step), random_at(seed, p_channel, p_step));
}

double WalkStyle::wander(int p_channel, double p_cycles, double p_rate) const {
	return fade(wander_of(last_seed, p_channel, p_cycles, p_rate), wander_of(seed, p_channel, p_cycles, p_rate));
}

double WalkStyle::habit(int p_channel) const {
	return fade(habit_of(last_seed, p_channel), habit_of(seed, p_channel)) * uneven;
}

double WalkStyle::habit_step() const {
	return habit(HABIT_STEP);
}

double WalkStyle::pace_at(double p_cycles) const {
	return 1.0 + 0.12 * pace * wander(PACE, p_cycles, 0.3) + 0.08 * habit(HABIT_PACE) * Math::sin(p_cycles * Math_TAU);
}

double WalkStyle::foot_yaw(int p_side, int p_step) const {
	return toe_out + (p_side == 0 ? 3.0 : -3.0) * habit(HABIT_FOOT) + 4.0 * step_variety * at_step(STEP_YAW + p_side, p_step);
}

int WalkStyle::first_foot(int p_start) const {
	return random_at(seed, FIRST_FOOT, p_start) < 0.35 * habit(HABIT_FIRST) ? 0 : 1;
}

double WalkStyle::glance_at(double p_cycles) const {
	return fade(glance_of(last_seed, last_glance_steps, p_cycles), glance_of(seed, glance_steps, p_cycles)) * glance;
}

double WalkStyle::glance_of(int p_seed, double p_steps, double p_cycles) const {
	const double every = MAX(GLANCE_CYCLES * 1.3, p_steps * 0.5);
	const int cell = (int)Math::floor(p_cycles / every);
	const double since = p_cycles - cell * every - (0.5 + 0.5 * random_at(p_seed, GLANCE, cell)) * (every - GLANCE_CYCLES), t = since / GLANCE_CYCLES;
	const double side = random_at(p_seed, GLANCE + 1, cell) > 0.0 ? 1.0 : -1.0, size = 0.8 + 0.2 * random_at(p_seed, GLANCE + 2, cell);
	return side * size * Math::smoothstep(0.0, 0.3, t) * (1.0 - Math::smoothstep(0.55, 1.0, t));
}

double WalkStyle::pelvis_size(double p_cycles) const {
	return 1.0 + 0.25 * drift * wander(PELVIS_SIZE, p_cycles, 0.7);
}

double WalkStyle::pelvis_yaw(double p_phase) const {
	return 1.5 * habit(HABIT_CHEST) + Math::cos(p_phase + FEET_LEAD) * pelvis_turn; // (the side whose foot is ahead goes with it)
}

double WalkStyle::pelvis_roll(double p_phase) const {
	return 0.8 * habit(HABIT_HIP) - Math::sin(p_phase + 0.25 * Math_PI) * pelvis_tilt;
}

Basis WalkStyle::pelvis_basis(double p_phase, double p_size) const {
	return turned(Y, pelvis_yaw(p_phase) * p_size) * turned(Z, pelvis_roll(p_phase) * p_size);
}

Vector3 WalkStyle::pelvis_move(double p_phase, double p_size, double p_stride) const {
	const double over = Math::sin(p_phase + FEET_LEAD); // (over the foot that stands; it comes down more on one leg)
	return Vector3(-over * sway, 0.0025 * habit(HABIT_HIP) * over, surge * Math::sin(2.0 * p_phase + 0.69) * p_stride / USUAL_STRIDE) * p_size;
}

double WalkStyle::roll_curve(double p_cycle) {
	constexpr int COUNT = (int)std::size(ROLL);
	const double at = Math::fposmod(p_cycle, 1.0) * COUNT;
	const int i = (int)at;
	const double t = at - i, t2 = t * t, t3 = t2 * t;
	const auto key = [&](int k) { return ROLL[(i + k + COUNT) % COUNT]; };
	return ((1.0 - 3.0 * t + 3.0 * t2 - t3) * key(-1) + (3.0 * t3 - 6.0 * t2 + 4.0) * key(0) + (-3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0) * key(1) + t3 * key(2)) / 6.0;
}

double WalkStyle::foot_pitch(int p_side, double p_cycle, int p_step) const {
	return roll_curve(p_cycle) * foot_roll * (1.0 + (p_side == 0 ? 0.05 : -0.05) * habit(HABIT_ROLL)) * (1.0 + 0.25 * step_variety * at_step(STEP_ROLL + p_side, p_cycle > 0.6 ? p_step + 1 : p_step)); // (from one step's size to the next's while the foot is flat)
}

double WalkStyle::swing_eased(double p_t) {
	return p_t * p_t * p_t * (10.0 - 15.0 * p_t + 6.0 * p_t * p_t);
}

double WalkStyle::swing_lift(double p_t) const {
	const double roll = MIN(1.0, foot_roll), way = 2.0 * p_t - 1.0;
	return swing_bump(p_t) * (Math::lerp(0.09, 0.065, roll) - 0.15 * roll * way + 0.28865 * roll * way * way);
}

double WalkStyle::swing_reach(double p_t) {
	return swing_bump(p_t) * (-0.01416 - 0.05666 * (2.0 * p_t - 1.0));
}

double WalkStyle::hips_rise(double p_phase) {
	return 0.5 - 0.5 * Math::cos(2.0 * p_phase + 1.09011) + 0.10708 * Math::cos(4.0 * p_phase) - 0.01319 * Math::sin(4.0 * p_phase);
}

double WalkStyle::hips_way(double p_phase, double p_stride) const {
	constexpr double DEEPEST = 0.53; // of a cycle: the foot is down since 0.4 (sooner, the knee was already bent as it landed)
	const double near = 0.5 + 0.5 * Math::cos(2.0 * (p_phase - DEEPEST * Math_TAU));
	return bob * hips_rise(p_phase) - landing_give * MIN(1.2, p_stride / USUAL_STRIDE) * near * near * near;
}

Vector3 WalkStyle::step_offset(int p_side, int p_step) const {
	return Vector3(at_step(STEP_WIDE + p_side, p_step) * 0.025, 0.0, at_step(STEP_LONG + p_side, p_step) * STEP_REACH) * step_variety + Vector3(0.0, 0.0, (p_side == 0 ? HABIT_REACH : -HABIT_REACH) * habit_step());
}

double WalkStyle::lift_share(int p_side, int p_step, double p_t) const {
	return 1.0 + 0.5 * Math::pow(4.0 * p_t * (1.0 - p_t), 2.0) * step_variety * at_step(STEP_LIFT + p_side, p_step);
}

double WalkStyle::longer_step(double p_cycles) const {
	constexpr double FROM = 0.34, TO = 0.92; // of the half cycle a foot lands in: the legs are stretched
	const auto off = [&](int p_half) { // of the foot that lands in it: the left one in the even ones
		const int side = p_half & 1;
		return at_step(STEP_LONG + side, (p_half + side) / 2) * STEP_REACH * step_variety;
	};
	const auto needed = [&](int p_half) { return MAX(0.0, MAX(off(p_half), -off(p_half - 1))); }; // (one lands far ahead, or the other is left far behind)
	const double at = p_cycles * 2.0 + 1.0 - TO;
	const int half = (int)Math::floor(at) - 1;
	return Math::lerp(needed(half), needed(half + 1), swing_eased(MIN(1.0, (at - half - 1) / (1.0 - TO + FROM)))) + 0.25 * STEP_REACH * step_variety;
}

// --- the body ---

bool WalkStyleBody::find(const Skeleton3D *p_skeleton) {
	const char *const names[BONES] = { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm", "LeftForeArm", "RightForeArm", "LeftHand", "RightHand" };
	bool all = true;
	for (int i = 0; i < BONES; i++) {
		bones[i] = walk_bone(p_skeleton, names[i]);
		all = all && bones[i] >= 0;
	}
	for (int side = 0; side < 2; side++) {
		fingers[side].clear();
		for (const char *finger : { "Index", "Middle", "Ring", "Pinky" }) {
			for (int joint = 1; joint <= 3; joint++) {
				const int bone = walk_bone(p_skeleton, String(WALK_SIDES[side]) + "Hand" + finger + String::num_int64(joint));
				if (bone >= 0) {
					fingers[side].push_back(bone);
				}
			}
		}
		if (fingers[side].size() != 12) {
			fingers[side].clear(); // (a rig with other hands: they stay as they are)
			continue;
		}
		for (int joint = 0; joint < 2; joint++) {
			thumbs[side][joint] = walk_bone(p_skeleton, String(WALK_SIDES[side]) + "HandThumb" + String::num_int64(joint + 1));
		}
		knuckles[side][0] = fingers[side].front();
		knuckles[side][1] = fingers[side][9];
	}
	return all;
}

void WalkStyleBody::remember(const Skeleton3D *p_skeleton) {
	before = walk_global_poses(p_skeleton);
}

void WalkStyleBody::turn(Skeleton3D *p_skeleton, int p_bone, const Basis &p_turn) const {
	Transform3D pose = p_skeleton->get_bone_global_pose(bones[p_bone]);
	pose.basis = p_turn * before[bones[p_bone]].basis;
	p_skeleton->set_bone_global_pose(bones[p_bone], pose);
}

// Each finger turned towards the palm, more at its far joints, and beside the middle one: the idle holds them spread. The thumb comes in to them.
void WalkStyleBody::loosen(Skeleton3D *p_skeleton, int p_side, double p_curl, double p_gather) const {
	if (fingers[p_side].empty()) {
		return;
	}
	const Vector3 wrist = before[bones[HAND + p_side]].origin;
	const Vector3 palm = (before[knuckles[p_side][0]].origin - wrist).cross(before[knuckles[p_side][1]].origin - wrist).normalized() * (p_side == 0 ? -1.0 : 1.0);
	const auto flat_way = [&](int p_from, int p_to) {
		const Vector3 way = before[p_to].origin - before[p_from].origin;
		return (way - palm * way.dot(palm)).normalized();
	};
	const Vector3 middle = flat_way(fingers[p_side][3], fingers[p_side][4]);
	const auto beside = [&](int p_bone, int p_next, double p_share) { // about the palm's own axis, in the bone
		const Vector3 way = flat_way(p_bone, p_next);
		return Quaternion(before[p_bone].basis.orthonormalized().inverse().xform(palm).normalized(), Math::atan2((double)palm.dot(way.cross(middle)), (double)way.dot(middle)) * p_share);
	};
	if (thumbs[p_side][0] >= 0 && thumbs[p_side][1] >= 0) {
		const int bone = thumbs[p_side][0];
		p_skeleton->set_bone_pose_rotation(bone, p_skeleton->get_bone_pose_rotation(bone) * beside(bone, thumbs[p_side][1], 0.45 * p_gather));
	}
	for (int i = 0; i < (int)fingers[p_side].size(); i++) {
		const int bone = fingers[p_side][i], joint = i % 3, near = joint == 2 ? fingers[p_side][i - 1] : bone, far = joint == 2 ? bone : fingers[p_side][i + 1];
		const Vector3 way = (before[far].origin - before[near].origin).normalized(), axis = before[bone].basis.orthonormalized().inverse().xform(way.cross(palm)).normalized();
		p_skeleton->set_bone_pose_rotation(bone, p_skeleton->get_bone_pose_rotation(bone) * (joint == 0 ? beside(bone, far, p_gather) : Quaternion()) * Quaternion(axis, Math::deg_to_rad(p_curl * (0.7 + 0.2 * joint + 0.08 * (i / 3)))));
	}
}

void WalkStyleBody::pose_pelvis(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_height, double p_stride, double p_aside) const {
	const double size = p_amount * p_level * p_style.pelvis_size(p_cycles);
	Transform3D pose = p_skeleton->get_bone_global_pose(bones[HIPS]);
	pose.origin += p_style.pelvis_move(p_phase, size, p_stride) + Vector3(p_aside, p_height, 0.0);
	pose.basis = p_style.pelvis_basis(p_phase, size) * before[bones[HIPS]].basis;
	p_skeleton->set_bone_global_pose(bones[HIPS], pose);
}

void WalkStyleBody::pose_upper(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_arm_swing, const WalkPush &p_push) const {
	const auto drift = [&](int p_channel, double p_rate) { return p_style.drift * p_style.wander(p_channel, p_cycles, p_rate); };
	const double lag = p_style.arm_lag * 0.01 * Math_TAU, chest_ahead = -Math::cos(p_phase + FEET_LEAD - lag * 0.5);
	const double pelvis_size = p_level * p_style.pelvis_size(p_cycles), pelvis_yaw = p_style.pelvis_yaw(p_phase) * pelvis_size, pelvis_roll = p_style.pelvis_roll(p_phase) * pelvis_size;
	// The chest turns against the pelvis, and leans a little to the side that stands; it goes ahead a little as each foot lands.
	const double yaw = chest_ahead * p_style.chest_turn * (1.0 + 0.4 * drift(CHEST_SIZE, 0.8)) + 2.5 * drift(DRIFT_TURN, 0.23) - 4.0 * p_style.habit(HABIT_CHEST);
	const double roll = 0.35 * p_style.pelvis_tilt * Math::sin(p_phase + FEET_LEAD) + 1.4 * drift(DRIFT_TILT, 0.31) + 2.2 * p_style.habit(HABIT_SHOULDER);
	const double pitch = p_style.lean + 0.6 * Math::cos(2.0 * (p_phase + FEET_LEAD)) + 1.5 * drift(DRIFT_LEAN, 0.27);
	const auto spine = [&](double p_share) {
		return turned(Y, Math::lerp(pelvis_yaw, yaw, p_share) * p_amount + p_push.chest * p_share) * turned(Z, Math::lerp(pelvis_roll, roll, p_share) * p_amount - p_push.side * p_share) * turned(X, (pitch * p_amount + p_push.bend) * p_share);
	};
	turn(p_skeleton, SPINE, spine(0.3));
	turn(p_skeleton, SPINE1, spine(0.65));
	turn(p_skeleton, SPINE2, spine(1.0));
	// The head keeps to the way it goes, but for its share of the chest's; it looks about.
	const double loose = 1.0 - p_style.head_steady, glance = p_style.glance_at(p_cycles);
	const double head_yaw = yaw * loose + 3.0 * drift(HEAD_YAW, 0.35) + glance, head_roll = roll * loose + 1.6 * drift(HEAD_ROLL, 0.29) + 2.5 * p_style.habit(HABIT_HEAD) - glance * 0.08;
	const double head_pitch = pitch * loose - 0.8 * p_style.head_steady * Math::cos(2.0 * (p_phase + FEET_LEAD)) + 2.2 * drift(HEAD_PITCH, 0.33) + Math::abs(glance) * 0.1;
	const auto gaze = [&](double p_share) {
		return turned(Y, Math::lerp(yaw, head_yaw, p_share) * p_amount + Math::lerp(p_push.chest, p_push.look, p_share)) * turned(Z, Math::lerp(roll, head_roll, p_share) * p_amount - p_push.side * (1.0 - 0.5 * p_share)) *
				turned(X, Math::lerp(pitch * p_amount + p_push.bend, head_pitch * p_amount + p_push.bend * loose, p_share));
	};
	turn(p_skeleton, NECK, gaze(0.45));
	turn(p_skeleton, HEAD, gaze(1.0));
	// The arms hang from the chest and swing against the legs, the forearm and the hand after the arm.
	for (int side = 0; side < 2; side++) {
		const double out = side == 0 ? 1.0 : -1.0, vary = p_style.arm_variety;
		const double own = p_style.habit(HABIT_ARM) * out; // (+ for the arm that swings more)
		const double late = lag + 0.25 * p_style.habit(HABIT_TIME) * out + 0.12 * vary * p_style.wander(ARM_TIME + side, p_cycles, 0.6);
		const auto ahead = [&](double p_more) { return out * Math::cos(p_phase + FEET_LEAD - late - p_more); }; // 1 as this hand is furthest ahead
		const double swing = Math::rad_to_deg(p_arm_swing) * MAX(0.0, (1.0 + 0.5 * vary * p_style.wander(ARM_SIZE + side, p_cycles, 1.1)) * (1.0 + 0.55 * own));
		const double centre = -2.0 + 5.0 * p_style.habit(HABIT_CENTRE) * out + 5.0 * vary * p_style.wander(ARM_CENTRE + side, p_cycles, 0.4);
		const double arm = centre + swing * ahead(0.0); // degrees ahead
		const double bend = MAX(0.0, p_style.elbow * (0.55 + 0.45 * ahead(0.35)) * (1.0 + 0.6 * p_style.habit(HABIT_ELBOW) * out) * (1.0 + 0.45 * vary * p_style.wander(ARM_ELBOW + side, p_cycles, 0.7)));
		const Basis chest = turned(Y, yaw * 0.5 * p_amount + p_push.chest); // (all of it would pull the hands in)
		turn(p_skeleton, SHOULDER + side, spine(1.0) * turned(Y, -out * ahead(0.0) * 0.12 * swing * p_amount));
		// (what goes ahead also comes in a little)
		const Basis upper = chest * turned(Z, out * (2.0 + 2.5 * p_style.habit(HABIT_OUT) * out) * p_amount) * turned((X + Y * out * 0.14).normalized(), -arm * p_amount);
		turn(p_skeleton, ARM + side, upper);
		const Basis fore = upper * turned((X + Y * out * 0.25).normalized(), -bend * p_amount);
		turn(p_skeleton, FOREARM + side, fore);
		const Vector3 wrist = before[bones[HAND + side]].origin, middle = fingers[side].empty() ? wrist : (before[knuckles[side][0]].origin + before[knuckles[side][1]].origin) * 0.5;
		const Quaternion straight = fingers[side].empty() ? Quaternion() : Quaternion(lab_turn_to((middle - wrist).normalized(), (wrist - before[bones[FOREARM + side]].origin).normalized()));
		loosen(p_skeleton, side, p_amount * p_style.loose_hands * (26.0 + 14.0 * p_style.habit(HABIT_HAND) * out + 8.0 * vary * p_style.wander(HAND_CURL + side, p_cycles, 0.3)), MIN(1.0, 1.2 * p_style.loose_hands) * p_amount);
		turn(p_skeleton, HAND + side, fore * Basis(Quaternion().slerp(straight, 0.8 * p_style.loose_hands * p_amount)) * turned(X, 0.35 * swing * out * Math::sin(p_phase + FEET_LEAD - late - 0.5) * -p_amount));
	}
}

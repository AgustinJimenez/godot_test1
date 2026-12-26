#pragma once

// What makes the walk of the procedural walk lab (lab_walk_modifier_native.h) look like a person's: the pelvis that turns, tilts and goes over the foot that stands, the chest against it, a steady head
// that looks about now and then, loose arms, feet that roll from heel to toe; and all of it a little different from step to step. Everything is a figure of `WalkStyle`.
// The variation is a function of the cycles walked and the seed, with no state: a frame is the same however it is reached.

#include <godot_cpp/classes/skeleton3d.hpp>

#include <array>
#include <vector>

namespace godot {

struct WalkStyle {
	bool on = true; // off: the plain walk, as it was
	int seed = 7;
	// the feet
	static constexpr double TOE_PITCH = 42.0; // degrees, from which the ball of the shoe gives no more
	double foot_roll = 1.0; // of the fitted one, from heel to toe
	double toe_out = 6.0; // degrees
	double foot_back = 0.085; // m the middle of a step is behind the hips: a person pushes off far behind and lands near
	double width = 0.7; // between the feet, of that of the idle
	// the pelvis: degrees, and m
	double pelvis_turn = 5.0, pelvis_tilt = 2.5, sway = 0.022, bob = 0.031, surge = 0.008; // (surge: ahead and back, twice a cycle)
	double landing_give = 0.015; // m the hips sink just after a foot lands: its knee takes the weight
	// the chest and the head: degrees
	double chest_turn = 6.0, lean = 2.5, head_steady = 0.85;
	// the arms: the elbow in degrees; the lag in hundredths of a cycle
	double elbow = 16.0, arm_lag = 3.0, loose_hands = 0.7; // (0: the hands of the idle; 1: in line with the forearm, the fingers well curled)
	// what changes from step to step, 0..1 (1 is a lot)
	double arm_variety = 0.7, step_variety = 0.4, drift = 0.6, pace = 0.4;
	// how far the two sides are from a mirror, 0..1: the habits of this walker (one arm swings less, a shoulder hangs, a foot turns out, a step is quicker), always the same ones for a seed
	double uneven = 0.8;
	// looks aside: degrees, and how many steps apart
	double glance = 14.0, glance_steps = 14.0;
	// setting off and coming to a stand (lab_walk_pace_native.h): steps it takes, seconds the weight goes over one foot before the first, degrees he leans into it; and degrees the chest breathes as he stands
	double start_steps = 2.0, stop_steps = 2.0, brace = 0.3, push_lean = 4.0, breath = 0.8;
	// turning: degrees he turns with each step; how much slower he goes in a sharp turn, and how far his head turns to it before he does, 0..1; degrees he leans into it
	double turn_step = 30.0, turn_slow = 0.5, turn_look = 0.8, turn_lean = 3.0;

	// Of the style that is shown, on its way to the one that is asked for: no figure jumps, and another variation comes in over the last.
	static constexpr double WalkStyle::*EASED[] = { &WalkStyle::foot_roll, &WalkStyle::toe_out, &WalkStyle::foot_back, &WalkStyle::width, &WalkStyle::pelvis_turn, &WalkStyle::pelvis_tilt, &WalkStyle::sway, &WalkStyle::bob, &WalkStyle::surge, &WalkStyle::landing_give,
		&WalkStyle::chest_turn, &WalkStyle::lean, &WalkStyle::head_steady, &WalkStyle::elbow, &WalkStyle::arm_lag, &WalkStyle::loose_hands, &WalkStyle::arm_variety, &WalkStyle::step_variety, &WalkStyle::drift, &WalkStyle::pace, &WalkStyle::uneven, &WalkStyle::glance };
	int last_seed = 7;
	double last_glance_steps = 14.0, fresh = 1.0; // 0: all of the last variation, 1: all of this one
	std::array<double, std::size(EASED)> rates = {};
	void ease_to(const WalkStyle &p_wanted, double p_delta);
	void take(const WalkStyle &p_wanted); // at once

	// From one side to the other and back, smooth, -1..1: one value for each of p_channel, p_rate of them a cycle.
	double wander(int p_channel, double p_cycles, double p_rate) const;
	double at_step(int p_channel, int p_step) const; // -1..1, one for a step
	double habit(int p_channel) const; // -1..1 by `uneven`, never near 0: + is the left side's
	static constexpr double HABIT_REACH = 0.014; // m one foot always lands further ahead, and the other less
	static constexpr double STEP_REACH = 0.045; // m a step is longer or shorter than the last, at the most
	double habit_step() const;
	double pace_at(double p_cycles) const; // of the speed: it drifts, and one step is quicker than the other
	double foot_yaw(int p_side, int p_step) const; // degrees more to the outside than in the idle
	int first_foot(int p_start) const; // the side he sets off with: by chance, a little more often the one he likes
	double glance_at(double p_cycles) const; // degrees, + to the left

	// The pelvis, p_size of it: degrees, and m off its place.
	double pelvis_size(double p_cycles) const;
	double pelvis_yaw(double p_phase) const;
	double pelvis_roll(double p_phase) const;
	Basis pelvis_basis(double p_phase, double p_size) const;
	Vector3 pelvis_move(double p_phase, double p_size, double p_stride) const;

	// Degrees the foot is off flat, + on its heel: p_cycle is 0 as it leaves the ground, 0.4 as it lands; p_step its number.
	static double roll_curve(double p_cycle);
	double foot_pitch(int p_side, double p_cycle, int p_step) const;
	Vector3 step_offset(int p_side, int p_step) const; // m the step is off its place: x, z
	double lift_share(int p_side, int p_step, double p_t) const; // of the foot lift: the same for all steps near the ground
	double longer_step(double p_cycles) const; // m the legs have to reach further than in the usual step, of the two feet that are down or about to be

	// The curves of a step, fitted together (docs/procedural_walk_experiment.md, "The shake"): each has no corner, or the knee shows it.
	static double swing_eased(double p_t); // 0..1, with no speed and no push at either end
	double swing_lift(double p_t) const; // m over what the roll lifts, at the default foot lift; with no roll it only goes up and down
	static double swing_reach(double p_t); // m ahead of the even way, at the default stride
	static double hips_rise(double p_phase); // 0..1 of the bob
	double hips_way(double p_phase, double p_stride) const; // m over their lowest: the bob, less what the landing takes
	static constexpr double USUAL_LIFT = 0.13, USUAL_STRIDE = 0.375; // m, that they were fitted for

private:
	double fade(double p_last, double p_this) const { return p_last + (p_this - p_last) * fresh * fresh * (3.0 - 2.0 * fresh); }
	double glance_of(int p_seed, double p_steps, double p_cycles) const;
};

// What he does with his upper body as he sets off, stops or turns, over the walk: degrees ahead, and the chest, the head (to the left) and a lean to the left.
struct WalkPush {
	double bend = 0.0, chest = 0.0, look = 0.0, side = 0.0;
};

// The bones above the legs, and the pose they had before the walk.
class WalkStyleBody {
protected:
	enum { HIPS, SPINE, SPINE1, SPINE2, NECK, HEAD, SHOULDER, ARM = SHOULDER + 2, FOREARM = ARM + 2, HAND = FOREARM + 2, BONES = HAND + 2 };
	int bones[BONES];
	std::vector<int> fingers[2]; // from the knuckles out
	int thumbs[2][2] = { { -1, -1 }, { -1, -1 } }; // its first two
	int knuckles[2][2] = {}; // of the index and the little finger
	std::vector<Transform3D> before;

	void loosen(Skeleton3D *p_skeleton, int p_side, double p_curl, double p_gather) const;

	void turn(Skeleton3D *p_skeleton, int p_bone, const Basis &p_turn) const; // from the pose before, in the skeleton

public:
	bool find(const Skeleton3D *p_skeleton);
	void remember(const Skeleton3D *p_skeleton);
	// p_phase in radians, the left foot leaves the ground at 0; p_level is 1 on flat ground and 0 on stairs, where the hips only do what the legs ask for.
	void pose_pelvis(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_height, double p_stride, double p_aside) const;
	void pose_upper(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_arm_swing, const WalkPush &p_push) const; // (p_push is whatever the amount)
};

} // namespace godot

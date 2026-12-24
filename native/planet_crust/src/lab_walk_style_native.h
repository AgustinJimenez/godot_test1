#pragma once

// What makes the walk of the procedural walk lab (lab_walk_modifier_native.h) look like a person's: the pelvis that turns, tilts and goes over the foot that stands, the chest against it, a steady head
// that looks about now and then, loose arms, feet that roll from heel to toe; and all of it a little different from step to step. Everything is a figure of `WalkStyle`.
// The variation is a function of the cycles walked and the seed, with no state: a frame is the same however it is reached.

#include <godot_cpp/classes/skeleton3d.hpp>

#include <vector>

namespace godot {

struct WalkStyle {
	bool on = true; // off: the plain walk, as it was
	int seed = 7;
	// the feet
	static constexpr double HEEL_PITCH = 15.0, TOE_PITCH = 42.0; // degrees, as the foot lands and at the most on the toes
	double foot_roll = 1.0; // of these
	double width = 0.7; // between the feet, of that of the idle
	// the pelvis: degrees, and m
	double pelvis_turn = 5.0, pelvis_tilt = 2.5, sway = 0.022, bob = 0.035;
	// the chest and the head: degrees
	double chest_turn = 6.0, lean = 2.5, head_steady = 0.85;
	// the arms: the elbow in degrees; the lag in hundredths of a cycle
	double elbow = 16.0, arm_lag = 3.0, loose_hands = 0.7; // (0: the hands of the idle; 1: in line with the forearm, the fingers well curled)
	// what changes from step to step, 0..1 (1 is a lot)
	double arm_variety = 0.7, step_variety = 0.4, drift = 0.6, pace = 0.4;
	// how far the two sides are from a mirror, 0..1: the habits of this walker (one arm swings less, a shoulder hangs, a foot turns out, a step is quicker), always the same ones for a seed
	double uneven = 0.5;
	// looks aside: degrees, and how many steps apart
	double glance = 14.0, glance_steps = 14.0;

	// From one side to the other and back, smooth, -1..1: one value for each of p_channel, p_rate of them a cycle.
	double wander(int p_channel, double p_cycles, double p_rate) const;
	double at_step(int p_channel, int p_step) const; // -1..1, one for a step
	double habit(int p_channel) const; // -1..1 by `uneven`, never near 0: + is the left side's
	static constexpr double HABIT_REACH = 0.014; // m one foot always lands further ahead, and the other less
	static constexpr double STEP_REACH = 0.045; // m a step is longer or shorter than the last, at the most
	double habit_step() const;
	double pace_at(double p_cycles) const; // of the speed: it drifts, and one step is quicker than the other
	double foot_yaw(int p_side, int p_step) const; // degrees more to the outside than in the idle
	double glance_at(double p_cycles) const; // degrees, + to the left

	// Degrees the foot is off flat, + on its heel: p_cycle is 0 as it leaves the ground, 0.4 as it lands; p_step its number.
	double foot_pitch(int p_side, double p_cycle, int p_step) const;
	Vector3 step_offset(int p_side, int p_step) const; // m the step is off its place: x, z
	double lift_share(int p_side, int p_step) const; // of the foot lift

	// The curves of a step, fitted together (docs/procedural_walk_experiment.md, "The shake"): each has no corner, or the knee shows it.
	static double swing_eased(double p_t); // 0..1, with no speed and no push at either end
	static double swing_lift(double p_t); // m over what the roll lifts, at the default foot lift
	static double swing_reach(double p_t); // m ahead of the even way, at the default stride
	static double hips_rise(double p_phase); // 0..1 of the bob
};

// The bones above the legs, and the pose they had before the walk.
class WalkStyleBody {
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
	void pose_pelvis(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_height) const;
	void pose_upper(Skeleton3D *p_skeleton, const WalkStyle &p_style, double p_phase, double p_cycles, double p_amount, double p_level, double p_arm_swing) const;
};

} // namespace godot

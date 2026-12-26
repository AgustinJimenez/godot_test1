#pragma once

// How he goes about on his feet (lab_moves_native.h): stands, turns on the spot, walks, jogs, sprints, crouches, steps back and aside, and takes stairs. One gait whose figures go with the speed.
// The body has a speed and a heading that follow what is asked with a limited push. Each foot leaves the ground by the clock of the gait and lands where the body will be half way through its next
// stand: from that alone come the short first steps, the last one beside the other foot, the longer way of the outside foot. When both are where he will stand, the clock stops.

#include "lab_move_pose_native.h"

namespace godot {

// The ground: flat, and blocks on it.
struct MoveWorld {
	struct Block {
		Vector3 low, high;
	};
	std::vector<Block> blocks;
	double height(double p_x, double p_z, double p_under) const; // of the highest ground not over p_under
	Vector3 foothold(const Vector3 &p_ankle, const Vector3 &p_ahead, double p_under) const; // the nearest place along p_ahead with the whole shoe on one tread
	bool stepped(const Vector3 &p_from, const Vector3 &p_way, double p_under) const; // is there a step within p_way
	double wall(const Block &p_block, const Vector3 &p_at, Vector3 &r_way) const; // m from there to a block too high to step on, less than 0 inside, and the way to it; INFINITY: he can be over it
	static constexpr double RISE = 0.17, TREAD = 0.30, WALL = 0.8, OVERHEAD = 1.95, BODY = 0.42; // m, of a stair; the height over him of what bars his way; from his middle to what he stands before
};

// What the sliders of the lab change.
struct MoveTuning {
	double walk_speed = 1.05, jog_speed = 3.3, sprint_speed = 6.0, crouch_speed = 0.95; // m/s
	double push = 4.5, turn_rate = 150.0; // m/s2 he speeds up and brakes with; degrees a second on the spot
	double arms = 1.0, loose = 1.0, knees = 1.0, bounce = 1.0, lean = 1.0, twist = 1.0, width = 1.0; // of the usual
	double crouch_depth = 0.34; // m the hips come down
	double idle = 1.0, variety = 1.0, uneven = 0.8; // of the weight he shifts as he stands; of what changes from step to step; of what is not the same left and right
	double jump_height = 0.42, leap_height = 0.38; // m, from a stand and from a run
	double climb_pace = 1.0;
};

class MoveGait {
public:
	struct Asked {
		double ahead = 0.0, left = 0.0; // m/s, from the way he looks
		double heading = 0.0; // radians, + to the left
		bool crouch = false;
	};
	struct Body {
		Vector3 at, speed, push; // of the ground under the hips; in the world
		Vector3 gains; // m/s2, with what a wall takes
		double heading = 0.0, turning = 0.0;
	};

private:
	struct Figures; // of a speed
	struct Foot {
		bool planted = true, skips = false; // (skips: it was to step but stands where it should)
		Vector3 plant, from, to; // the ankle of the flat foot, in the world
		Vector3 left_from; // `from` as it left the ground, in the body
		Vector3 goal, to_way; // where it is to land as he goes now; `to` comes to it by the time it is down
		double yaw_goal = 0.0, yaw_way = 0.0;
		bool chosen = false;
		double yaw = 0.0, yaw_from = 0.0, yaw_to = 0.0; // radians
		double cycle = 0.7; // since it landed, 0..1
		double left_at = 0.6, stood = 1.0; // the part of the cycle it left the ground at, and of its stand it had done by then
		double gave = 0.0; // m the hips came down for it as it last stood
		MoveFollow takes; // m they are to come down for where it lands
		double climb = 0.0; // m of its step, up or down
		int steps = 0;
		bool over_nothing = false; // no ground there: over an edge
		MoveFollow steep; // -1..1: goes down or up a stair
		MoveFollow rolls; // 0 as it stands still, 1 as it steps
		MoveFollow runs; // 0..1: how much its way through the air is that of a run
	};
	Foot feet[2];
	Body body;
	Asked asked;
	double phase = 0.7, cycles = 0.0, time = 0.0; // of the left foot since it landed
	double duty = 0.62, rate = 0.9;
	bool resting = true;
	double ran = 0.0; // 0..1: he runs, or did a moment ago
	MoveFollow crouch, support, slope, on_steps, hurry, lean_ahead, lean_side, look, back, weight;
	int starts = 0;

	static Figures figures(double p_speed);
	void drive(Body &r_body, double p_delta) const;
	Body ahead_of(double p_seconds) const;
	bool should_step(int p_side, bool p_begun) const;
	Vector3 off_walls(const Vector3 &p_ankle, const Vector3 &p_front, double p_free) const;
	Vector3 place(int p_side, const Body &p_then, double p_speed, bool *r_nothing = nullptr) const;
	double through(const Foot &p_foot) const { return CLAMP((p_foot.cycle - p_foot.left_at) / (1.0 - p_foot.left_at), 0.0, 1.0); } // the air, 0..1
	double noise(int p_channel, double p_at) const; // -1..1, smooth
	double by_step(int p_channel, int p_step) const;
	void step_feet(const Figures &p_now, double p_delta);
	void pose_feet(const Figures &p_now, MovePose &r_pose) const;
	void pose_body(const Figures &p_now, MovePose &r_pose) const;
	void fit_feet(MovePose &r_pose) const;
	void fit_hips(const Figures &p_now, double p_delta, MovePose &r_pose);

public:
	const MoveRig *rig = nullptr;
	const MoveWorld *world = nullptr;
	const MoveTuning *tuning = nullptr;

	void stand_at(const Vector3 &p_at, double p_heading, const Vector3 *p_feet = nullptr); // (p_feet: where they are already)
	void land(int p_side, const Vector3 &p_at, double p_heading, const Vector3 &p_speed, const Vector3 (&p_feet)[2]); // out of a leap, on that foot
	void forget() { // all he did so far, for a check that is to be the same each time
		MoveGait anew;
		anew.rig = rig;
		anew.world = world;
		anew.tuning = tuning;
		*this = anew;
	}
	void go(const Asked &p_asked, double p_delta, MovePose &r_pose); // a frame
	const Body &now() const { return body; }
	double speed() const { return Vector2(body.speed.x, body.speed.z).length(); }
	bool is_over_edge() const { return (feet[0].planted && feet[0].over_nothing) || (feet[1].planted && feet[1].over_nothing); }
	bool is_resting() const { return resting; }
	bool is_planted(int p_side) const { return feet[p_side].planted; }
	double cycle(int p_side) const { return feet[p_side].cycle; }
	double stand_share() const { return duty; }
	double crouched() const { return crouch.at; }
	Vector3 plant(int p_side) const { return feet[p_side].plant; }
	double cadence() const { return rate; }
};

} // namespace godot

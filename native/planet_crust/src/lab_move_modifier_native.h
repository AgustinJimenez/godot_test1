#pragma once

// All the moves of the procedural moves lab (lab_moves_native.h) as one: on his feet (lab_move_gait_native.h), in the air, and at an edge. No clip is played: the idle the body stands in is all there is.

#include "lab_move_clear_native.h"
#include "lab_move_gait_native.h"

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>

namespace godot {

// An edge he can hang from: the wall under it is ahead of who looks along `heading`.
struct MoveLedge {
	Vector3 edge; // its middle
	double heading = 0.0, half = 1.0; // radians; m along it
};

class MoveModifier : public SkeletonModifier3D {
	GDCLASS(MoveModifier, SkeletonModifier3D)

public:
	enum State { ON_FEET, GATHERS, LEAPS, IN_AIR, HANGS, CLIMBS, LOWERS };
	static const char *state_name(int p_state);

private:
	MoveBlend blend;
	MovePose pose, seen; // as the movement asks for it, and as it is shown
	int state = ON_FEET;
	double since = 0.0, landed = 10.0, landed_by = 0.0; // seconds in the state and since he came down; m his hips give
	// in the air
	Vector3 flight_from, flight_speed, grab_to;
	double flight_lasts = 0.0;
	int lead = 1; // the foot that goes first in a leap
	bool running = false, grabbing = false;
	int leap_foot = -1;
	// at an edge
	MoveLedge ledge;
	double along = 0.0, shuffle = -1.0, shuffle_from = 0.0, shuffle_by = 0.0, hang_time = 0.0, hold[2] = {}, wall_foot[2] = {}; // m to the left along it, 0..1 of a shift
	int first = 1, hangs = 0, climbs = 0; // the foot that goes over first this time; how many there were
	double done = 0.0; // of the climb, in its own seconds
	double foot_up[2] = {}, foot_from[2] = {}, foot_to[2] = {}, foot_lift[2] = {}, foot_side[2] = {}, foot_part = -1.0, foot_next = 0.0; // m his feet stand off their usual places on the wall, and one that takes another
	int foot_moves = 0, foot_which = 0;
	bool braced = false, presses[2] = {}; // there is a wall under the edge for his feet; and which of them is on it

	void enter(int p_state, double p_blend);
	void on_feet(double p_delta);
	void gather(double p_delta);
	void take_off(bool p_running);
	double grab_hand_up(double p_share) const;
	void fly(double p_delta);
	void come_down();
	void hang(double p_delta);
	bool wall_under(const MoveLedge &p_ledge, double p_along) const;
	double climb_lasts() const { return CLIMB_LASTS + (braced ? BRACE_LONGER : 0.0); }
	double vary(int p_take, int p_channel) const; // -1..1, another one for each hang or climb
	void settle_in(); // how he hangs this time
	void set_out(); // and how he climbs
	double climb_rate(double p_at) const; // how fast he goes through that part of it this time
	void shift_feet(double p_delta);
	double apart(int p_side) const;
	double wall_step(int p_side, double p_at, double &r_up) const; // 0: the foot stands on the wall, r_up m from the edge; to 1 and back as it goes to its next place
	void hold_on(MovePose &r_pose, double p_share = 1.0) const;
	void climb_pose(double p_at, MovePose &r_pose) const; // seconds into the climb: 0 hangs, the end stands on top
	void gathered(double p_share, double p_heels, MovePose &r_pose) const;
	void give(double p_delta);
	Transform3D ledge_frame() const;
	bool find_ledge(MoveLedge &r_ledge) const;

protected:
	static void _bind_methods() {}

public:
	static constexpr double HANG_DEPTH = 1.90, HANG_OFF = 0.34, CLIMB_LASTS = 4.4, BRACE_LONGER = 0.6; // m from the edge down to the ground of the body, and from the wall; seconds
	MoveRig rig;
	MoveBody body; // that the arms stay out of
	bool clears = true;
	MoveGait gait;
	MoveWorld world;
	MoveTuning tuning;
	std::vector<MoveLedge> ledges;
	MoveGait::Asked asked;
	int seed = 1; // of what is not the same from one climb to the next
	double sideways = 0.0; // at an edge: -1..1, + to his left
	std::vector<Transform3D> poses; // of the bones, as it was last shown
	Transform3D drawn; // and where the skeleton was
	bool ready = false;

	bool prepare(Skeleton3D *p_skeleton, const Vector3 (&p_neutral)[2], const Basis (&p_level)[2]);
	void put(const Vector3 &p_at, double p_heading); // he stands there at once
	void advance(double p_delta, Node3D *p_character);
	// What he is told once; false: not from here.
	bool jump(); // up, on from a run, or to an edge over him
	bool climb();
	bool let_go();
	bool lower(); // from the top of an edge, his back to it, to hang from it
	int now() const { return state; }
	const MovePose &shown() const { return seen; }
	const MovePose &wanted() const { return pose; }
	bool foot_down(int p_side) const { return (state == ON_FEET || state == GATHERS) && gait.is_planted(p_side); }
	bool on_wall(int p_side) const { return presses[p_side]; }
	const MoveLedge &at_ledge() const { return ledge; }
	double since_landed() const { return landed; }
	double height_over() const { return pose[ROOT_Y]; }

	void _process_modification_with_delta(double p_delta) override;
};

} // namespace godot

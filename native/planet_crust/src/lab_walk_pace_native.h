#pragma once

// How a walk sets off, turns and comes to a stand: the share of its full speed and its heading over the cycles walked. The feet are planned from it (each lands where the body will be half way through its
// stand, and points the way the body will), so the first steps are short, the last one brings the feet together, and a turn is stepped round. A change is only taken up with both feet on the ground: a foot
// in the air keeps the place it goes to.

#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class WalkPace {
	struct Curve { // from one figure to another with no corner
		double from, lasts, start, push, to; // cycles; the figure there and its change a cycle; the figure after it
		double end() const { return from + lasts; }
		double at(double p_cycles) const;
		double slope(double p_cycles) const;
	};
	struct Part : Curve { // of the speed, before any turn takes from it
		double gone = 0.0; // full cycles' worth of way at its start
	};
	std::vector<Part> parts; // the last few: a step is also measured back
	std::vector<Curve> turns; // of the heading
	double wanted_heading = 0.0; // radians, + to the left of the way it began
	double rest_at = 0.0, brace = 0.0, tempo = 1.0, turn_slow = 0.0;
	bool ending = false, rests = false, told = false; // (told: to turn, once)

	double gone(double p_cycles) const;
	bool turns_in(double p_from, double p_to) const;
	double heading_to() const { return turns.empty() ? 0.0 : turns.back().to; }
	double turned_at() const { return turns.empty() ? 0.0 : turns.back().end(); }
	double rest_for(double p_cycles, double p_done) const;

public:
	struct Asked {
		double start_steps, stop_steps, brace, turn_step, turn_slow; // steps; seconds; radians a step; 0..1
		bool other_foot; // from a stand: half a cycle on
	};
	static constexpr double SWING = 0.4, HALF_STAND = 0.3; // of a cycle
	bool wanted = true; // to walk
	int changes = 0; // of the curves: the steps are planned again

	void reset(bool p_walks = true);
	bool steady() const { return parts.size() == 1 && !told && !ending && !rests; } // straight on at full speed since the start
	void turn(double p_by) { wanted_heading += p_by, told = true; }
	bool was_turned() const { return told; }
	bool standing() const { return rests; }
	bool asked_to_turn() const { return wanted_heading != heading_to(); }
	double share(double p_cycles) const; // of the full speed
	double push(double p_cycles) const; // its change, a cycle
	double way(double p_from, double p_to) const; // in full cycles' worth, along the path
	double heading(double p_cycles) const;
	double left_to_turn(double p_cycles) const { return wanted_heading - heading(p_cycles); }
	double turning(double p_cycles) const; // radians a cycle
	Vector3 path(double p_from, double p_to) const; // the way as seen from where it starts: x to its left, z ahead
	double advance(double p_cycles, double p_step, double p_delta, const Asked &p_asked); // of the step asked for, the cycles it goes on
	static int next_foot(double p_cycles) { return Math::fposmod(p_cycles, 1.0) < 0.5 ? 1 : 0; } // the side that leaves the ground next, with both down
};

} // namespace godot

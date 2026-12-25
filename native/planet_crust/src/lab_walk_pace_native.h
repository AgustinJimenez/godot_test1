#pragma once

// How a walk sets off and comes to a stand: the share of its full speed over the cycles walked. The feet are planned from it (each lands where the body will be half way through its stand), so the first
// steps are short and the last one brings the feet together. A change is only taken up with both feet on the ground: a foot in the air keeps the place it goes to.

#include <godot_cpp/core/math.hpp>

#include <vector>

namespace godot {

class WalkPace {
	struct Part { // from one speed to another
		double from, lasts, gone, share, push, to; // cycles; full cycles' worth of way at its start; the speed there and its change a cycle; the speed after it
	};
	std::vector<Part> parts; // the last few: a step is also measured back
	double rest_at = 0.0, brace = 0.0, tempo = 1.0;
	bool ending = false, rests = false;

	const Part &part_at(double p_cycles) const;
	double gone(double p_cycles) const;
	void turn_to(double p_cycles, double p_lasts, double p_to);

public:
	static constexpr double SWING = 0.4, HALF_STAND = 0.3; // of a cycle
	bool wanted = true; // to walk
	int changes = 0; // of the speed curve: the steps are planned again

	void reset(bool p_walks = true);
	bool steady() const { return parts.size() == 1 && !ending && !rests; } // at full speed since the start
	bool standing() const { return rests; }
	bool bracing() const { return brace > 0.0; } // the weight goes over the foot that stays
	double share(double p_cycles) const; // of the full speed
	double push(double p_cycles) const; // its change, a cycle
	double way(double p_from, double p_to) const; // in full cycles' worth
	double advance(double p_cycles, double p_step, double p_delta, double p_start_steps, double p_stop_steps, double p_brace, bool p_other_foot); // of the step asked for, the cycles it goes on; p_other_foot: from a stand, half a cycle on
	static int next_foot(double p_cycles) { return Math::fposmod(p_cycles, 1.0) < 0.5 ? 1 : 0; } // the side that leaves the ground next, with both down
};

} // namespace godot

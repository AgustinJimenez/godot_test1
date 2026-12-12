#include "climb_shuffle_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
constexpr double STEP = 0.375; // m a cycle moves on average
constexpr double STEP_VARY_LO = 0.8, STEP_VARY_HI = 1.1;
constexpr double BODY_SPEED = 1.3; // of the shimmy speed while the body shifts between two reaches
constexpr double HOP_TIME = 0.45; // s a hand takes to reach, on average
constexpr double HOP_VARY_LO = 0.85, HOP_VARY_HI = 1.2;
constexpr double HESITATE_CHANCE = 0.45;
constexpr double HESITATE_MAX = 0.15;
constexpr double EFFORT_LO = 0.7, EFFORT_HI = 1.15;
constexpr double LIFT = 0.08; // m a hopping hand rises off the ledge
constexpr double IDLE_RETURN = 0.3; // s of standing still before the hands settle back
} // namespace

void ClimbShuffleNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rng", "rng"), &ClimbShuffleNative::set_rng);
	ClassDB::bind_method(D_METHOD("get_rng"), &ClimbShuffleNative::get_rng);
	ClassDB::bind_method(D_METHOD("set_home", "home"), &ClimbShuffleNative::set_home);
	ClassDB::bind_method(D_METHOD("get_home"), &ClimbShuffleNative::get_home);
	ClassDB::bind_method(D_METHOD("set_hops", "hops"), &ClimbShuffleNative::set_hops);
	ClassDB::bind_method(D_METHOD("get_hops"), &ClimbShuffleNative::get_hops);
	ClassDB::bind_method(D_METHOD("set_cycles", "cycles"), &ClimbShuffleNative::set_cycles);
	ClassDB::bind_method(D_METHOD("get_cycles"), &ClimbShuffleNative::get_cycles);
	ClassDB::bind_method(D_METHOD("set_effort", "effort"), &ClimbShuffleNative::set_effort);
	ClassDB::bind_method(D_METHOD("get_effort"), &ClimbShuffleNative::get_effort);
	ClassDB::bind_method(D_METHOD("set_step_now", "step"), &ClimbShuffleNative::set_step_now);
	ClassDB::bind_method(D_METHOD("get_step_now"), &ClimbShuffleNative::get_step_now);
	ClassDB::bind_method(D_METHOD("reset", "body_u"), &ClimbShuffleNative::reset);
	ClassDB::bind_method(D_METHOD("phase"), &ClimbShuffleNative::phase);
	ClassDB::bind_method(D_METHOD("direction"), &ClimbShuffleNative::direction);
	ClassDB::bind_method(D_METHOD("progress", "body_u"), &ClimbShuffleNative::progress);
	ClassDB::bind_method(D_METHOD("body_speed", "want", "body_u"), &ClimbShuffleNative::body_speed);
	ClassDB::bind_method(D_METHOD("update", "body_u", "want", "delta"), &ClimbShuffleNative::update);
	ClassDB::bind_method(D_METHOD("cycling", "want"), &ClimbShuffleNative::cycling);
	ClassDB::bind_method(D_METHOD("hopping"), &ClimbShuffleNative::hopping);
	ClassDB::bind_method(D_METHOD("in_air", "side"), &ClimbShuffleNative::in_air);
	ClassDB::bind_method(D_METHOD("along", "side"), &ClimbShuffleNative::along);
	ClassDB::bind_method(D_METHOD("nudge", "side", "by"), &ClimbShuffleNative::nudge);
	ClassDB::bind_method(D_METHOD("lift", "side"), &ClimbShuffleNative::lift);
}

void ClimbShuffleNative::reset(double p_body_u) {
	u[0] = p_body_u - home;
	u[1] = p_body_u + home;
	hop[0].on = false;
	hop[1].on = false;
	idle = 0.0;
	phase_now = READY;
	pause = 0.0;
	drawn = false;
}

double ClimbShuffleNative::progress(double p_body_u) const {
	switch (phase_now) {
		case REACH:
		case CATCH:
			for (int i = 0; i < 2; i++) {
				if (hop[i].on) {
					return Math::clamp(hop[i].t, 0.0, 1.0);
				}
			}
			return 1.0;
		case SHIFT:
			return Math::clamp((p_body_u - shift_from) * dir / step_now, 0.0, 1.0);
		default:
			return 0.0;
	}
}

double ClimbShuffleNative::body_speed(double p_want, double p_body_u) const {
	if (phase_now != SHIFT || p_want == 0.0 || p_want != dir || hopping()) {
		return 0.0;
	}
	double moved = (p_body_u - shift_from) * dir;
	if (moved >= step_now) {
		return 0.0;
	}
	double p = Math::clamp(moved / step_now, 0.0, 1.0);
	return BODY_SPEED * (0.35 + 0.9 * std::sin(Math_PI * p));
}

void ClimbShuffleNative::update(double p_body_u, double p_want, double p_delta) {
	ERR_FAIL_COND_MSG(rng.is_null(), "ClimbShuffleNative: no RandomNumberGenerator (set_rng).");
	for (int i = 0; i < 2; i++) {
		if (!hop[i].on) {
			continue;
		}
		hop[i].t += p_delta / hop[i].time;
		u[i] = Math::lerp(hop[i].from, hop[i].to, Math::smoothstep(0.0, 1.0, std::min(hop[i].t, 1.0)));
		if (hop[i].t >= 1.0) {
			hop[i].on = false;
		}
	}
	if (hopping()) {
		return;
	}
	if (phase_now == REACH) { // (the reach has landed)
		phase_now = SHIFT;
		shift_from = p_body_u;
	} else if (phase_now == CATCH) { // (the catch has landed)
		phase_now = READY;
	}
	if (p_want != 0.0) {
		idle = 0.0;
		if (phase_now != READY && p_want != dir && phase_now == SHIFT) {
			phase_now = READY; // (it turned round: a new cycle the other way)
		}
		if (phase_now == READY) {
			if (!drawn) {
				roll_cycle();
				drawn = true;
			}
			if (pause > 0.0) {
				pause -= p_delta; // (a hesitation before the reach)
				return;
			}
			drawn = false;
			int lead = p_want > 0.0 ? 1 : 0;
			dir = p_want;
			start(lead, p_body_u + p_want * (home + step_now));
			phase_now = REACH;
		} else if (phase_now == SHIFT && (p_body_u - shift_from) * dir >= step_now * 0.99) {
			int trail = dir > 0.0 ? 0 : 1;
			start(trail, p_body_u - dir * home); // (the body has shifted over the planted hand: the other hand catches up to its place)
			phase_now = CATCH;
		}
		return;
	}
	idle += p_delta;
	if (idle < IDLE_RETURN) {
		return;
	}
	phase_now = READY;
	pause = 0.0;
	drawn = false;
	for (int i = 0; i < 2; i++) {
		double rest = p_body_u + (i == 0 ? -home : home);
		if (std::fabs(u[i] - rest) > 0.03) {
			start(i, rest);
			return;
		}
	}
}

// This cycle's own step, hop time, effort, and now and then a hesitation before it starts. (Each draw its own statement: the order is the chance's order.)
void ClimbShuffleNative::roll_cycle() {
	ERR_FAIL_COND_MSG(rng.is_null(), "ClimbShuffleNative: no RandomNumberGenerator (set_rng).");
	step_now = STEP * rng->randf_range(STEP_VARY_LO, STEP_VARY_HI);
	hop_time = HOP_TIME * rng->randf_range(HOP_VARY_LO, HOP_VARY_HI);
	effort = rng->randf_range(EFFORT_LO, EFFORT_HI);
	cycles += 1;
	if (rng->randf() < HESITATE_CHANCE) {
		pause = rng->randf_range(0.03, HESITATE_MAX);
	} else {
		pause = 0.0;
	}
}

double ClimbShuffleNative::lift(const StringName &p_side) const {
	const Hop &h = hop[side_index(p_side)];
	if (!h.on) {
		return 0.0;
	}
	return LIFT * std::sin(Math_PI * std::min(h.t, 1.0));
}

void ClimbShuffleNative::start(int p_side, double p_to) {
	hop[p_side] = { true, u[p_side], p_to, 0.0, hop_time };
	hops += 1;
}

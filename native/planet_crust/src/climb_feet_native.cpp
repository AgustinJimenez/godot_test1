#include "climb_feet_native.h"
#include "climb_shuffle_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
constexpr double HIGH = 0.62; // m above the capsule's base: the raised foot
constexpr double LOW = 0.36;
constexpr double LATERAL = 0.17;
constexpr double LATERAL_VARY = 0.04;
constexpr double LIMIT_LO = 0.18, LIMIT_HI = 0.34;
constexpr double AHEAD_LO = 0.0, AHEAD_HI = 0.14;
constexpr double REACTION_LO = 0.0, REACTION_HI = 0.22;
constexpr double HEIGHT_VARY = 0.05;
constexpr double FOOT_SPEED_LO = 0.6, FOOT_SPEED_HI = 1.1;
constexpr double MIN_TIME = 0.28;
constexpr double SWING_OUT_LO = 0.05, SWING_OUT_HI = 0.17;
constexpr double SWING_UP_LO = 0.02, SWING_UP_HI = 0.09;
constexpr double FIDGET_PER_SECOND = 0.35;
constexpr double RESEAT_AFTER_LO = 4.5, RESEAT_AFTER_HI = 9.0;
constexpr double RESEAT_SKIP = 0.35;
constexpr double RESEAT_RISE = 0.05;
constexpr double KICK_DECAY = 1.2;
constexpr double KICK_DEPTH = 0.11;
constexpr double KICK_ALONG = 0.06;
constexpr double KICK_RATE = 6.0;
constexpr double SWAY = 0.012;
constexpr double DANGLE_HIGH = 0.20;
constexpr double DANGLE_LOW = 0.08;
constexpr double DANGLE_OUT = 0.10;
constexpr double DANGLE_SWING_X = 0.006, DANGLE_SWING_Y = 0.03, DANGLE_SWING_Z = 0.018;

int side_of(const StringName &p_side) {
	return ClimbShuffleNative::side_index(p_side);
}
} // namespace

void ClimbFeetNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rng", "rng"), &ClimbFeetNative::set_rng);
	ClassDB::bind_method(D_METHOD("get_rng"), &ClimbFeetNative::get_rng);
	ClassDB::bind_method(D_METHOD("set_stance", "stance"), &ClimbFeetNative::set_stance);
	ClassDB::bind_method(D_METHOD("get_stance"), &ClimbFeetNative::get_stance);
	ClassDB::bind_method(D_METHOD("set_steps", "steps"), &ClimbFeetNative::set_steps);
	ClassDB::bind_method(D_METHOD("get_steps"), &ClimbFeetNative::get_steps);
	ClassDB::bind_method(D_METHOD("set_step_lengths", "lengths"), &ClimbFeetNative::set_step_lengths);
	ClassDB::bind_method(D_METHOD("get_step_lengths"), &ClimbFeetNative::get_step_lengths);
	ClassDB::bind_method(D_METHOD("begin_glide", "to_body_u"), &ClimbFeetNative::begin_glide);
	ClassDB::bind_method(D_METHOD("glide", "e"), &ClimbFeetNative::glide);
	ClassDB::bind_method(D_METHOD("reset", "body_u", "rephase"), &ClimbFeetNative::reset, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("kick", "amount"), &ClimbFeetNative::kick);
	ClassDB::bind_method(D_METHOD("update", "body_u", "want", "shifting", "delta"), &ClimbFeetNative::update);
	ClassDB::bind_method(D_METHOD("slow_step", "side", "by", "by_h", "duration"), &ClimbFeetNative::slow_step);
	ClassDB::bind_method(D_METHOD("along", "side"), &ClimbFeetNative::along);
	ClassDB::bind_method(D_METHOD("standing_height", "side"), &ClimbFeetNative::standing_height);
	ClassDB::bind_method(D_METHOD("height", "side"), &ClimbFeetNative::height);
	ClassDB::bind_method(D_METHOD("out", "side"), &ClimbFeetNative::out);
	ClassDB::bind_method(D_METHOD("sway", "side", "time", "amount"), &ClimbFeetNative::sway, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("knee", "side", "time"), &ClimbFeetNative::knee);
	ClassDB::bind_method(D_METHOD("stepping"), &ClimbFeetNative::stepping);
}

// A hop is coming: the feet will be carried to where they stand for the new hold (`glide` moves them as the hop goes), not put there when it ends.
void ClimbFeetNative::begin_glide(double p_to_body_u) {
	for (int s = 0; s < 2; s++) {
		glide_from[s][0] = u[s];
		glide_from[s][1] = h[s];
		glide_to[s][0] = p_to_body_u + (s == 0 ? -LATERAL : LATERAL);
		glide_to[s][1] = height_of(s);
		lat[s] = 0.0;
		hj[s] = 0.0;
		hop[s].on = false;
		wait[s] = -1.0;
	}
	gliding = true;
}

void ClimbFeetNative::glide(double p_e) {
	if (!gliding) {
		return;
	}
	for (int s = 0; s < 2; s++) {
		u[s] = Math::lerp(glide_from[s][0], glide_to[s][0], p_e);
		h[s] = Math::lerp(glide_from[s][1], glide_to[s][1], p_e);
	}
}

void ClimbFeetNative::reset(double p_body_u, bool p_rephase) {
	ERR_FAIL_COND_MSG(rng.is_null(), "ClimbFeetNative: no RandomNumberGenerator (set_rng).");
	u[0] = p_body_u - LATERAL;
	u[1] = p_body_u + LATERAL;
	for (int s = 0; s < 2; s++) {
		lat[s] = 0.0;
		hj[s] = 0.0;
	}
	h[0] = height_of(0);
	h[1] = height_of(1);
	raised_applied = raised;
	reseat_in = rng->randf_range(RESEAT_AFTER_LO, RESEAT_AFTER_HI);
	for (int s = 0; s < 2; s++) {
		wait[s] = -1.0;
		hop[s].on = false;
	}
	idle = 0.0;
	if (!p_rephase) { // (after a hop: the sway carries on, the legs do not jump)
		return;
	}
	for (int s = 0; s < 2; s++) {
		for (int i = 0; i < 3; i++) {
			phases[s][i] = rng->randf() * Math_TAU;
		}
	}
}

// The catch swings the legs like pendulums, the two out of step, dying away.
void ClimbFeetNative::kick(double p_amount) {
	kick_amount = Math::clamp(p_amount, 0.0, 1.0);
	kick_time = 0.0;
}

// `p_shifting`: the body is moving now (a foot waits for it to stop, the hands' cycle is the pace).
void ClimbFeetNative::update(double p_body_u, double p_want, bool p_shifting, double p_delta) {
	ERR_FAIL_COND_MSG(rng.is_null(), "ClimbFeetNative: no RandomNumberGenerator (set_rng).");
	kick_time += p_delta;
	for (int s = 0; s < 2; s++) {
		Hop &p = hop[s];
		if (!p.on) {
			continue;
		}
		p.t += p_delta / p.time;
		double k = Math::smoothstep(0.0, 1.0, std::min(p.t, 1.0));
		u[s] = Math::lerp(p.from, p.to, k);
		h[s] = Math::lerp(p.from_h, p.to_h, k);
		if (p.t >= 1.0) {
			p.on = false;
		}
	}
	if (p_want != 0.0 && raised != (p_want > 0.0 ? 1 : 0)) { // (it turned round: the foot on the side it goes to is the raised one now)
		raised = p_want > 0.0 ? 1 : 0;
	}
	if (stepping() || p_shifting) {
		return;
	}
	idle = p_want != 0.0 ? 0.0 : idle + p_delta;
	// which feet want to step, and the one that goes first (usually the one furthest behind, not always)
	bool due[2] = { false, false };
	for (int s = 0; s < 2; s++) {
		double drift = std::fabs(u[s] - place(s, p_body_u));
		if (drift > limit[s]) {
			due[s] = true;
			if (wait[s] < 0.0) {
				wait[s] = rng->randf_range(REACTION_LO, REACTION_HI); // (it notices, and goes after a moment)
			}
		} else {
			wait[s] = -1.0;
		}
	}
	for (int s = 0; s < 2; s++) {
		if (wait[s] >= 0.0) {
			wait[s] = std::max(wait[s] - p_delta, 0.0);
		}
	}
	int ready[2];
	int ready_count = 0;
	for (int s = 0; s < 2; s++) {
		if (due[s] && wait[s] <= 0.0) {
			ready[ready_count++] = s;
		}
	}
	if (ready_count > 0) {
		int side = ready[0];
		if (ready_count > 1) {
			bool far = std::fabs(u[ready[0]] - place(ready[0], p_body_u)) >= std::fabs(u[ready[1]] - place(ready[1], p_body_u));
			bool keep = rng->randf() < 0.7;
			side = (far == keep) ? ready[0] : ready[1];
		}
		lat[side] = rng->randf_range(-LATERAL_VARY, LATERAL_VARY); // (this step's own spacing from the body)
		limit[side] = rng->randf_range(LIMIT_LO, LIMIT_HI); // (and how far it lets itself fall behind next time)
		double at = place(side, p_body_u);
		double toward = Math::sign(at - u[side]);
		wait[side] = -1.0;
		double ahead = rng->randf_range(AHEAD_LO, AHEAD_HI);
		double rolled = rolled_height(side);
		start(side, at + toward * ahead, height_of(side) + rolled);
		return;
	}
	if (raised != raised_applied) { // (the body turned round: each foot steps to its new height, in place, one after the other)
		for (int s = 0; s < 2; s++) {
			if (std::fabs(h[s] - (height_of(s) + hj[s])) > 0.02) {
				double rolled = rolled_height(s);
				start(s, u[s], height_of(s) + rolled);
				return;
			}
		}
		raised_applied = raised;
	}
	if (p_want != 0.0) {
		if (rng->randf() < FIDGET_PER_SECOND * p_delta) { // (a small adjustment while the hands work)
			int side = rng->randf() < 0.5 ? 0 : 1;
			double by = rng->randf_range(-0.06, 0.06);
			double rolled = rolled_height(side);
			start(side, u[side] + by, height_of(side) + rolled);
		}
		return;
	}
	if (idle >= reseat_in) {
		idle = 0.0;
		reseat_in = rng->randf_range(RESEAT_AFTER_LO, RESEAT_AFTER_HI);
		if (rng->randf() < RESEAT_SKIP) {
			return;
		}
		int side = rng->randf() < 0.5 ? 0 : 1;
		double amount = rng->randf_range(0.6, 1.3);
		double way = rng->randf() < 0.5 ? 1.0 : -1.0;
		double rise = RESEAT_RISE * amount * way;
		double by = rng->randf_range(-0.03, 0.03);
		start(side, u[side] + by, height_of(side) + hj[side] + rise);
	}
}

// One slow step of a foot, in place or a little aside: the body feeling for a better footing while it settles into the hang.
void ClimbFeetNative::slow_step(const StringName &p_side, double p_by, double p_by_h, double p_duration) {
	ERR_FAIL_COND_MSG(rng.is_null(), "ClimbFeetNative: no RandomNumberGenerator (set_rng).");
	int s = side_of(p_side);
	if (hop[s].on) {
		return;
	}
	start(s, u[s] + p_by, h[s] + p_by_h);
	hop[s].time = p_duration;
	hop[s].out = 0.06;
	hop[s].up = 0.04;
}

double ClimbFeetNative::along(const StringName &p_side) const {
	return u[side_of(p_side)];
}

double ClimbFeetNative::standing_height(const StringName &p_side) const {
	return h[side_of(p_side)];
}

// The foot's height above the capsule's base (m), a step's lift on top.
double ClimbFeetNative::height(const StringName &p_side) const {
	int s = side_of(p_side);
	double dangle = s == raised ? (HIGH - DANGLE_HIGH) : (LOW - DANGLE_LOW);
	return h[s] - (1.0 - stance) * dangle + (hop[s].on ? hop[s].up : 0.0) * arc(s);
}

// How far the foot is out from the wall face, on top of its usual distance.
double ClimbFeetNative::out(const StringName &p_side) const {
	int s = side_of(p_side);
	return (hop[s].on ? hop[s].out : 0.0) * arc(s) + (1.0 - stance) * DANGLE_OUT;
}

// The idle sway of the foot: x its height, y its distance from the wall, z along the ledge.
Vector3 ClimbFeetNative::sway(const StringName &p_side, double p_time, double p_amount) const {
	int s = side_of(p_side);
	const double *ph = phases[s];
	double height = std::sin(p_time * 1.7 + ph[0]) + 0.5 * std::sin(p_time * 0.9 + ph[1]);
	double depth = std::sin(p_time * 1.1 + ph[2]) + 0.4 * std::sin(p_time * 2.3 + ph[0]);
	double along_ledge = std::sin(p_time * 0.8 + ph[1] + 1.3);
	Vector3 climbing = Vector3((real_t)height, (real_t)depth, (real_t)(0.3 * along_ledge)) * (real_t)SWAY * (real_t)p_amount;
	Vector3 dangling((real_t)(height * (double)(real_t)DANGLE_SWING_X), (real_t)(std::sin(p_time * 0.9 + ph[2]) * (double)(real_t)DANGLE_SWING_Y), (real_t)(along_ledge * (double)(real_t)DANGLE_SWING_Z));
	double swing = kick_amount * std::exp(-kick_time / KICK_DECAY);
	double sgn = s == 0 ? 1.0 : -1.0;
	Vector3 kicked(0.0, (real_t)(swing * KICK_DEPTH * std::cos(kick_time * KICK_RATE + (sgn > 0.0 ? 0.0 : 0.7))), (real_t)(swing * KICK_ALONG * std::sin(kick_time * KICK_RATE) * sgn));
	return dangling.lerp(climbing, (real_t)stance) + kicked;
}

// How wide this knee points and how much it points up, slowly drifting: the knees are not parallel.
Vector2 ClimbFeetNative::knee(const StringName &p_side, double p_time) const {
	const double *ph = phases[side_of(p_side)];
	double wide = 1.0 + 0.3 * std::sin(p_time * 0.71 + ph[1]);
	double up = 0.5 + 0.25 * std::sin(p_time * 0.53 + ph[2]);
	return Vector2((real_t)Math::lerp(0.3, wide, stance), (real_t)Math::lerp(0.1, up, stance));
}

double ClimbFeetNative::place(int p_side, double p_body_u) const {
	return p_body_u + (p_side == 0 ? -1.0 : 1.0) * LATERAL + lat[p_side];
}

double ClimbFeetNative::height_of(int p_side) const {
	return p_side == raised ? HIGH : LOW;
}

double ClimbFeetNative::rolled_height(int p_side) {
	hj[p_side] = rng->randf_range(-HEIGHT_VARY, HEIGHT_VARY);
	return hj[p_side];
}

double ClimbFeetNative::arc(int p_side) const {
	if (!hop[p_side].on) {
		return 0.0;
	}
	return std::sin(Math_PI * std::min(hop[p_side].t, 1.0));
}

void ClimbFeetNative::start(int p_side, double p_to, double p_to_h) {
	double distance = std::fabs(p_to - u[p_side]);
	double speed = rng->randf_range(FOOT_SPEED_LO, FOOT_SPEED_HI);
	double swing_out = rng->randf_range(SWING_OUT_LO, SWING_OUT_HI);
	double swing_up = rng->randf_range(SWING_UP_LO, SWING_UP_HI);
	hop[p_side] = { true, u[p_side], p_to, h[p_side], p_to_h, 0.0, std::max(MIN_TIME, distance / speed), swing_out, swing_up };
	steps += 1;
	step_lengths.push_back(distance);
}

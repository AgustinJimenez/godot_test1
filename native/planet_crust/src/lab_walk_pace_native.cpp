#include "lab_walk_pace_native.h"

using namespace godot;

namespace {
constexpr double TEMPO_TIME = 0.2; // seconds from the first move to the full pace
constexpr double REST_AFTER = 0.05; // of a cycle after the last landing: both feet are down until 0.1
constexpr double SOON = 0.02; // of a cycle: a landing nearer than this is over
constexpr double SHARP = 1.2; // radians a cycle: a turn that takes half of what it can from the speed
constexpr int KEPT = 6;

template <typename Curves>
auto &curve_at(Curves &p_curves, double p_cycles) {
	size_t i = p_curves.size() - 1;
	while (i > 0 && p_cycles < p_curves[i].from) {
		i--;
	}
	return p_curves[i];
}

template <typename Curve>
void keep(std::vector<Curve> &r_curves, const Curve &p_next) {
	r_curves.push_back(p_next);
	if ((int)r_curves.size() > KEPT) {
		r_curves.erase(r_curves.begin());
	}
}
} // namespace

double WalkPace::Curve::at(double p_cycles) const {
	const double t = lasts > 0.0 ? (p_cycles - from) / lasts : 1.0;
	if (t <= 0.0 || t >= 1.0) {
		return t <= 0.0 ? start : to;
	}
	const double most = t * t * (3.0 - 2.0 * t);
	return start * (1.0 - most) + push * lasts * t * (1.0 - t) * (1.0 - t) + to * most;
}

double WalkPace::Curve::slope(double p_cycles) const {
	const double t = lasts > 0.0 ? (p_cycles - from) / lasts : 1.0;
	return t < 0.0 || t >= 1.0 ? 0.0 : 6.0 * t * (1.0 - t) * (to - start) / lasts + push * (1.0 - t) * (1.0 - 3.0 * t);
}

void WalkPace::reset(bool p_walks) {
	const double share = p_walks ? 1.0 : 0.0;
	parts.assign(1, { { 0.0, 0.0, share, 0.0, share }, 0.0 });
	turns.clear();
	wanted = p_walks;
	wanted_heading = 0.0;
	rests = !p_walks;
	ending = told = false;
	brace = rest_at = 0.0;
	tempo = share;
}

double WalkPace::heading(double p_cycles) const {
	return turns.empty() ? 0.0 : curve_at(turns, p_cycles).at(p_cycles);
}

double WalkPace::turning(double p_cycles) const {
	return turns.empty() ? 0.0 : curve_at(turns, p_cycles).slope(p_cycles);
}

double WalkPace::share(double p_cycles) const {
	const double sharp = turning(p_cycles) / SHARP, slow = turn_slow * sharp * sharp / (1.0 + sharp * sharp);
	return curve_at(parts, p_cycles).at(p_cycles) * (1.0 - slow);
}

double WalkPace::push(double p_cycles) const {
	return curve_at(parts, p_cycles).slope(p_cycles);
}

double WalkPace::gone(double p_cycles) const {
	const Part &part = curve_at(parts, p_cycles);
	const double since = p_cycles - part.from;
	if (since <= 0.0) {
		return part.gone + since * part.start;
	}
	const double t = part.lasts > 0.0 ? MIN(1.0, since / part.lasts) : 1.0, t2 = t * t, most = t2 * t - 0.5 * t2 * t2;
	return part.gone + part.lasts * (part.start * (t - most) + part.push * part.lasts * (0.5 * t2 - 2.0 / 3.0 * t2 * t + 0.25 * t2 * t2) + part.to * most) + MAX(0.0, since - part.lasts) * part.to;
}

bool WalkPace::turns_in(double p_from, double p_to) const {
	for (const Curve &turn : turns) {
		if (p_to > turn.from && p_from < turn.end()) {
			return true;
		}
	}
	return false;
}

double WalkPace::way(double p_from, double p_to) const {
	if (steady()) {
		return p_to - p_from;
	}
	if (!turns_in(p_from, p_to)) {
		return gone(p_to) - gone(p_from);
	}
	const int parts_of = 2 * (int)Math::ceil(1.0 + (p_to - p_from) * 12.0);
	const double each = (p_to - p_from) / parts_of;
	double sum = share(p_from) + share(p_to);
	for (int i = 1; i < parts_of; i++) {
		sum += share(p_from + i * each) * (i % 2 == 1 ? 4.0 : 2.0);
	}
	return sum * each / 3.0;
}

Vector3 WalkPace::path(double p_from, double p_to) const {
	if (!turns_in(p_from, p_to)) {
		return Vector3(0.0, 0.0, way(p_from, p_to));
	}
	const int parts_of = 2 * (int)Math::ceil(1.0 + (p_to - p_from) * 12.0);
	const double each = (p_to - p_from) / parts_of, first = heading(p_from);
	double left = 0.0, ahead = 0.0;
	for (int i = 0; i <= parts_of; i++) {
		const double at = p_from + i * each, off = heading(at) - first, part = share(at) * (i == 0 || i == parts_of ? 1.0 : i % 2 == 1 ? 4.0 : 2.0);
		left += part * Math::sin(off);
		ahead += part * Math::cos(off);
	}
	return Vector3(left, 0.0, ahead) * (each / 3.0);
}

// The last step but one lands where the body will stand, the last beside it.
double WalkPace::rest_for(double p_cycles, double p_done) const {
	const double first = SWING + 0.5 * Math::ceil((MAX(p_done - HALF_STAND, p_cycles + SOON) - SWING) * 2.0 - 1e-6);
	return first + 0.5 + REST_AFTER;
}

double WalkPace::advance(double p_cycles, double p_step, double p_delta, const Asked &p_asked) {
	const auto in_air = [&](double p_side) { return Math::fposmod(p_cycles + p_side, 1.0) < SWING; };
	double skipped = 0.0;
	if ((wanted != (!ending && !rests) || asked_to_turn()) && !in_air(0.0) && !in_air(0.5)) {
		const bool stood = rests, walks = !ending && !rests;
		skipped = stood && p_asked.other_foot ? 0.5 : 0.0; // (he stands: nothing of the cycle is to be seen)
		const double now = p_cycles + skipped;
		const auto to_speed = [&](double p_lasts, double p_to) {
			const Part &last = curve_at(parts, now);
			keep(parts, { { now, p_lasts, last.at(now), last.slope(now), p_to }, gone(now) });
		};
		if (asked_to_turn()) {
			const double start = heading(now), steps = MAX(2.0, Math::round(Math::abs(wanted_heading - start) / MAX(0.05, p_asked.turn_step)));
			turn_slow = turns_in(now - 2.0, now + 4.0) ? turn_slow : p_asked.turn_slow; // (what is gone by keeps its length)
			keep(turns, { now, steps * 0.5, start, turning(now), wanted_heading });
			if (!wanted && !walks) { // (on the spot, or on his last steps)
				rest_at = MAX(ending ? rest_at : 0.0, rest_for(now, turned_at()));
				ending = true;
			}
		}
		if (wanted && !walks) {
			to_speed(p_asked.start_steps * 0.5, 1.0);
			ending = false;
		} else if (!wanted && walks) {
			const double next = rest_for(now, 0.0) - 0.5 - REST_AFTER, last = next + 0.5 * (MAX(2.0, Math::round(p_asked.stop_steps)) - 1.0);
			to_speed(last - 0.5 + HALF_STAND - now, 0.0);
			rest_at = MAX(last + REST_AFTER, turned_at() > now ? rest_for(now, turned_at()) : 0.0);
			ending = true;
		}
		if (stood) {
			brace = p_asked.brace;
			tempo = 0.0;
			rests = false;
		}
		changes++;
	}
	if (rests) {
		return 0.0;
	}
	if (brace > 0.0) {
		brace -= p_delta;
		return skipped;
	}
	tempo = MIN(1.0, tempo + p_delta / TEMPO_TIME);
	double step = p_step * tempo;
	if (ending && p_cycles + step >= rest_at) {
		step = MAX(0.0, rest_at - p_cycles);
		ending = false;
		rests = true;
	}
	return step + skipped;
}

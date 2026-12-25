#include "lab_walk_pace_native.h"

using namespace godot;

namespace {
constexpr double TEMPO_TIME = 0.2; // seconds from the first move to the full pace
constexpr double REST_AFTER = 0.05; // of a cycle after the last landing: both feet are down until 0.1
constexpr double SOON = 0.02; // of a cycle: a landing nearer than this is over
constexpr int KEPT = 6;
} // namespace

void WalkPace::reset(bool p_walks) {
	const double share = p_walks ? 1.0 : 0.0;
	parts.assign(1, { 0.0, 0.0, 0.0, share, 0.0, share });
	wanted = p_walks;
	rests = !p_walks;
	ending = false;
	brace = rest_at = 0.0;
	tempo = share;
}

const WalkPace::Part &WalkPace::part_at(double p_cycles) const {
	size_t i = parts.size() - 1;
	while (i > 0 && p_cycles < parts[i].from) {
		i--;
	}
	return parts[i];
}

double WalkPace::share(double p_cycles) const {
	const Part &part = part_at(p_cycles);
	const double t = part.lasts > 0.0 ? (p_cycles - part.from) / part.lasts : 1.0;
	if (t <= 0.0 || t >= 1.0) {
		return t <= 0.0 ? part.share : part.to;
	}
	const double most = t * t * (3.0 - 2.0 * t);
	return part.share * (1.0 - most) + part.push * part.lasts * t * (1.0 - t) * (1.0 - t) + part.to * most;
}

double WalkPace::push(double p_cycles) const {
	const Part &part = part_at(p_cycles);
	const double t = part.lasts > 0.0 ? (p_cycles - part.from) / part.lasts : 1.0;
	return t < 0.0 || t >= 1.0 ? 0.0 : 6.0 * t * (1.0 - t) * (part.to - part.share) / part.lasts + part.push * (1.0 - t) * (1.0 - 3.0 * t);
}

double WalkPace::gone(double p_cycles) const {
	const Part &part = part_at(p_cycles);
	const double since = p_cycles - part.from;
	if (since <= 0.0) {
		return part.gone + since * part.share;
	}
	const double t = part.lasts > 0.0 ? MIN(1.0, since / part.lasts) : 1.0, t2 = t * t, most = t2 * t - 0.5 * t2 * t2;
	return part.gone + part.lasts * (part.share * (t - most) + part.push * part.lasts * (0.5 * t2 - 2.0 / 3.0 * t2 * t + 0.25 * t2 * t2) + part.to * most) + MAX(0.0, since - part.lasts) * part.to;
}

double WalkPace::way(double p_from, double p_to) const {
	return steady() ? p_to - p_from : gone(p_to) - gone(p_from);
}

void WalkPace::turn_to(double p_cycles, double p_lasts, double p_to) {
	const Part next = { p_cycles, p_lasts, gone(p_cycles), share(p_cycles), push(p_cycles), p_to };
	parts.push_back(next);
	changes++;
	if ((int)parts.size() > KEPT) {
		parts.erase(parts.begin());
	}
}

double WalkPace::advance(double p_cycles, double p_step, double p_delta, double p_start_steps, double p_stop_steps, double p_brace, bool p_other_foot) {
	const auto in_air = [&](double p_side) { return Math::fposmod(p_cycles + p_side, 1.0) < SWING; };
	const bool walks = !ending && !rests;
	double skipped = 0.0;
	if (wanted != walks && !in_air(0.0) && !in_air(0.5)) {
		if (wanted) {
			skipped = rests && p_other_foot ? 0.5 : 0.0; // (he stands: nothing of the cycle is to be seen)
			turn_to(p_cycles + skipped, p_start_steps * 0.5, 1.0);
			brace = rests ? p_brace : 0.0;
			tempo = rests ? 0.0 : tempo;
			ending = rests = false;
		} else { // (the last step but one lands where the body will stand, the last beside it)
			const double next = Math::floor((p_cycles + SOON - SWING) * 2.0) * 0.5 + SWING + 0.5, last = next + 0.5 * (MAX(2.0, Math::round(p_stop_steps)) - 1.0);
			turn_to(p_cycles, last - 0.5 + HALF_STAND - p_cycles, 0.0);
			rest_at = last + REST_AFTER;
			ending = true;
		}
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

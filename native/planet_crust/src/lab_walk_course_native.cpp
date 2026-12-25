// The legs of the procedural walk lab on its course (WalkLabModifier): where a foot is at any moment of its cycle is known from the plan, so the hips and the swinging shoe start for a tread before they are there.

#include "lab_walk_modifier_native.h"

#include "lab_walk_clips_native.h"

using namespace godot;

namespace {
constexpr double SHOE_GAP = 0.006; // m, as the clearance of the bank
constexpr double RISE = 30.0, RISE_WITHIN = 0.16; // m a cycle squared: how the shoe comes up to an edge and leaves it, and how far from it (in cycles) that starts
constexpr double SINK = 3.0, SINK_BEFORE = 0.25, SINK_AHEAD = 0.40, SINK_MAX = 0.40; // the same for the hips; m at most
constexpr double FOOT_GRID = 120.0, HIPS_GRID = 40.0; // looks a cycle. At fixed phases, not at fixed times from now: an edge seen between two looks would come and go
constexpr double SPRINT_KICK = 0.2; // of how high its heels go: over the treads they went past the hips, and the knee turned over
constexpr double STEP_UPRIGHT = 0.17; // of a swing, at both its ends: only up or down, with the toe or the heel next to a riser
constexpr double REACH_LEFT = 0.017; // m short of a straight leg

// The highest of p_height over the moments around now, less for the ones further away.
template <typename Height>
double around(double p_cycle, double p_before, double p_ahead, double p_grid, double p_fall, Height p_height) {
	double most = p_height(0.0);
	for (double look = Math::ceil((p_cycle - p_before) * p_grid); look <= (p_cycle + p_ahead) * p_grid; look += 1.0) {
		const double away = look / p_grid - p_cycle;
		most = MAX(most, p_height(away) - p_fall * away * away);
	}
	return most;
}
} // namespace

double WalkLabModifier::clear_ankle_at(double p_phase, int p_side, double p_ankle_z) const {
	return bank->shoe_clearance_ankle(mode, p_phase, p_side, p_ankle_z, course_ground()) + SHOE_GAP;
}

Vector3 WalkLabModifier::root_moves(double p_cycles) const {
	const double z = get_skeleton()->get_global_position().z, by = walk_is_flat(mode) ? p_cycles * bank->travel(mode) : pace.way(walked, walked + p_cycles) * travel();
	return Vector3(0.0, root_height(z - by) - root_height(z), -by);
}

// The place of a foot's stand: 0 the one it is on or has just left, 1 the next.
Vector3 WalkLabModifier::source_stand(int p_side, int p_which) const {
	if (p_which <= 0) {
		return p_which < 0 && legs[p_side].before_valid ? legs[p_side].before : legs[p_side].contact;
	}
	for (int i = 0; i < steps.size(); i++) {
		if (steps.at(i).side == p_side && --p_which == 0) {
			return steps.at(i).target;
		}
	}
	return legs[p_side].contact;
}

// The ankle of a clip's gait so many cycles from now: still on its tread from touchdown to toe-off, between them as far along as the clip has it.
Vector3 WalkLabModifier::source_ankle(int p_side, double p_cycles, bool &r_stands) const {
	const double down = bank->touchdown_phase(mode, p_side), lasts = Math::fposmod(bank->toe_off_phase(mode, p_side) - down, 1.0);
	const double since = Math::fposmod(cycle() - down, 1.0) + p_cycles, at = phase + p_cycles * Math_TAU;
	const int which = (int)Math::floor(since);
	const double part = since - which;
	const double kick = course != nullptr && mode == WALK_SPRINT ? SPRINT_KICK : 1.0, lift = kick * MAX(0.0, bank->shoe_low(mode, at, p_side) + bank->floor_clearance(mode, at) - SHOE_GAP);
	Vector3 ankle = source_stand(p_side, which);
	r_stands = part <= lasts;
	if (r_stands) {
		ankle.y = clear_ankle_at(at, p_side, ankle.z) + (mode == WALK_SPRINT ? lift : 0.0); // (its feet are in the air for a part of it)
		return ankle;
	}
	const Vector3 to = source_stand(p_side, which + 1), off = bank->toe_off_ankle(mode, p_side), on = bank->touchdown_ankle(mode, p_side), now = bank->ankle(mode, at, p_side);
	const double travel = bank->travel(mode), swing = (part - lasts) / (1.0 - lasts);
	const double way = (travel * (part - lasts) + now.z - off.z) / (travel * (1.0 - lasts) + on.z - off.z);
	const double ground = Math::lerp(stair_height(ankle.z), stair_height(to.z), CLAMP(way, 0.0, 1.0)), ends = mode == WALK_SPRINT ? 1.0 : Math::smoothstep(0.0, 0.15, swing) * Math::smoothstep(0.0, 0.15, 1.0 - swing);
	ankle = ankle.lerp(to, way);
	ankle.x += get_skeleton()->get_global_transform().basis.xform(Vector3(now.x - Math::lerp((double)off.x, (double)on.x, way), 0.0, 0.0)).x;
	ankle.y = MAX(clear_ankle_at(at, p_side, ankle.z), ground + bank->shoe_drop(mode, at, p_side) + SHOE_GAP + lift * ends);
	return ankle;
}

double WalkLabModifier::sink_for(int p_side, const Vector3 &p_hip, const Vector3 &p_ankle) const {
	const double reach = in_world(legs[p_side].upper).distance_to(in_world(legs[p_side].lower)) + in_world(legs[p_side].lower).distance_to(in_world(legs[p_side].foot)) - REACH_LEFT;
	const double across = Vector2(p_hip.x - p_ankle.x, p_hip.z - p_ankle.z).length();
	return across >= reach ? 0.0 : MAX(0.0, p_hip.y - (p_ankle.y + Math::sqrt(reach * reach - across * across))); // (too far across: going down does not help)
}

void WalkLabModifier::walk_clip_by_plan(Skeleton3D *p_skeleton) {
	const Transform3D world = p_skeleton->get_global_transform();
	Vector3 ankles[2];
	double sink = 0.0;
	for (int side = 0; side < 2; side++) {
		bool stands = false;
		ankles[side] = source_ankle(side, 0.0, stands);
		if (course != nullptr) {
			ankles[side].y = around(cycle(), RISE_WITHIN, RISE_WITHIN, FOOT_GRID, RISE, [&](double p_away) { return (double)source_ankle(side, p_away, stands).y; });
		}
		sink = MAX(sink, around(cycle(), SINK_BEFORE, SINK_AHEAD, HIPS_GRID, SINK, [&](double p_away) {
			const double at = phase + p_away * Math_TAU;
			const Vector3 ankle = p_away == 0.0 ? ankles[side] : source_ankle(side, p_away, stands), hip = world.xform(bank->hip(mode, at, side) + Vector3(0.0, bank->floor_clearance(mode, at), 0.0)) + root_moves(p_away);
			// (a sprint's foot leaves its tread when the leg is out: sunk for the rest of its stand, the hips came down to the heel that swings)
			const bool asks = mode == WALK_SPRINT ? stands && bank->contact_weight(mode, side, Math::fposmod(at / Math_TAU, 1.0)) >= 0.5 : p_away == 0.0 || stands;
			return asks ? sink_for(side, hip, ankle) : 0.0;
		}));
	}
	const double held = CLAMP(contact_ik, 0.0, 1.0);
	pelvis_drop = MIN(sink, SINK_MAX) * held;
	lower_hips(pelvis_drop);
	for (int side = 0; side < 2; side++) {
		seen[side].source_knee = in_world(legs[side].lower);
		seen[side].contact = bank->contact_weight(mode, side, cycle()) * held;
		seen[side].shoe_required = clear_ankle(side, ankles[side].z);
		solve_source_leg(p_skeleton, side, ankles[side], held);
		seen[side].target_error = in_world(legs[side].foot).distance_to(ankles[side]);
	}
}

// The stands of the gait that is made, counted from the one its cycle is in (0): it swings first and then stands.
Vector3 WalkLabModifier::made_stand(int p_side, int p_which) const {
	const Leg &leg = legs[p_side];
	if (p_which < 0) {
		return leg.swing_from;
	}
	if (p_which == 0) {
		return leg.swinging ? leg.swing_to : leg.plant;
	}
	p_which -= leg.swinging ? 0 : 1; // (the step it is on its way to is still in the plan)
	Vector3 last = leg.swinging ? leg.swing_to : leg.plant;
	for (int i = 0; i < steps.size(); i++) {
		if (steps.at(i).side == p_side) {
			last = steps.at(i).target;
			if (p_which-- == 0) {
				break;
			}
		}
	}
	return last;
}

Vector3 WalkLabModifier::made_ankle(int p_side, double p_cycles, bool &r_stands) const {
	double since = Math::fposmod(phase / Math_TAU + p_side * 0.5, 1.0);
	since += legs[p_side].planted && since < SWING * 0.5 ? 1.0 : 0.0; // (its stand has just ended, the leg does not know yet)
	since += p_cycles + 1e-7; // (the looks fall on the very moment it lands: by the rounding it stood in one frame and not in the next, and the hips shook)
	const int which = (int)Math::floor(since);
	const double part = since - which;
	Vector3 ankle = made_stand(p_side, which);
	r_stands = part >= SWING;
	if (!r_stands) {
		const double t = part / SWING;
		const Vector3 from = made_stand(p_side, which - 1), to = ankle;
		ankle = from.lerp(to, Math::smoothstep(STEP_UPRIGHT, 1.0 - STEP_UPRIGHT, t));
		const double rise = Math::abs(stair_height(to.z) - stair_height(from.z)) / STAIR_HEIGHT; // (higher only for a tread)
		ankle.y += Math::pow(Math::sin(Math_PI * t), 2.0) * lift_now.at * amount_now * (1.0 + 0.8 * MIN(1.0, rise));
	} else {
		ankle.y = stair_height(ankle.z) + neutral[p_side].y;
	}
	ankle.y = MAX((double)ankle.y, clear_ankle_at(phase + p_cycles * Math_TAU, p_side, ankle.z));
	return ankle;
}

Vector3 WalkLabModifier::made_ankle_now(int p_side) const {
	bool stands = false;
	Vector3 ankle = made_ankle(p_side, 0.0, stands);
	ankle.y = around(cycle(), RISE_WITHIN, RISE_WITHIN, FOOT_GRID, RISE, [&](double p_away) { return (double)made_ankle(p_side, p_away, stands).y; });
	return ankle;
}

// Down as far as its plants, the ones it stands on and the next, will ask for.
void WalkLabModifier::sink_for_plants() {
	double sink = 0.0;
	for (int side = 0; side < 2; side++) {
		if (!legs[side].planted && !legs[side].swinging) {
			continue;
		}
		const Vector3 hip = in_world(legs[side].upper);
		sink = MAX(sink, around(cycle(), SINK_BEFORE, SINK_AHEAD, HIPS_GRID, SINK, [&](double p_away) {
			bool stands = false;
			const Vector3 ankle = made_ankle(side, p_away, stands);
			return stands ? sink_for(side, hip + root_moves(p_away), ankle) : 0.0;
		}));
	}
	pelvis_drop = MIN(sink, SINK_MAX) * (1.0 - level); // (the natural walk keeps its own hips in reach on flat ground)
	lower_hips(pelvis_drop);
}

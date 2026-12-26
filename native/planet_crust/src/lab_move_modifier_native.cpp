#include "lab_move_modifier_native.h"

#include "lab_walk_bank_native.h"

using namespace godot;

namespace {
constexpr double GRAVITY = 9.81;
constexpr double GATHER_TIME = 0.40, DEEPEST = 0.27; // seconds before he leaves the ground, and when he is lowest
constexpr double RUNS = 1.9; // m/s from which a jump is a leap from one foot to the other
constexpr double SHUFFLE_TIME = 0.95, SHUFFLE_BY = 0.22; // seconds, m
constexpr double FINGERS_UP = 9.0; // degrees, or their tips are in the platform
constexpr double HAND_OVER = 0.034; // m of the wrist over the edge
constexpr double HAND_APART = 0.22; // m from the middle
constexpr double FREE_ROOM = 0.006; // m more with no wall, his legs come up closer to the hands
constexpr double ROOM[2] = { 0.092, 0.066 }; // m the hand beside the leg that comes up goes in for it (his shirt is not the same on both sides)

double eased(double p_t) {
	const double t = CLAMP(p_t, 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

double turn_between(double p_from, double p_to) {
	return Math::fposmod(p_to - p_from + Math_PI, Math_TAU) - Math_PI;
}

Basis facing(double p_heading) {
	return Basis(Vector3(0, 1, 0), Math_PI + p_heading);
}

// The climb onto an edge, by its seconds: metres from the edge (up, and ahead into the wall) and degrees. The right foot comes up first; back down it is played the other way round.
// Solved over the edge (1.35 to 3.9 s) within what the joints of a person allow: docs/human_joint_limits.md, tools/climb_path. Do not change one of them alone.
constexpr MoveKey BODY_UP[] = { { 0.0, -1.9 }, { 0.25, -1.96 }, { 0.95, -1.18 }, { 1.35, -0.8 }, { 1.4, -0.78 }, { 1.45, -0.776 }, { 1.55, -0.739 }, { 1.6, -0.708 }, { 1.75, -0.625 }, { 1.8, -0.611 }, { 1.85, -0.608 }, { 2.2, -0.62 }, { 2.4, -0.652 }, { 2.65, -0.591 }, { 2.85, -0.561 }, { 3.0, -0.526 }, { 3.25, -0.54 }, { 3.35, -0.531 }, { 3.45, -0.482 }, { 3.65, -0.29 }, { 3.75, -0.186 }, { 3.9, -0.097 }, { 4.1, -0.03 }, { 4.4, 0.0 } };
constexpr MoveKey BODY_IN[] = { { 0.0, -0.34 }, { 0.25, -0.36 }, { 0.95, -0.4 }, { 1.35, -0.47 }, { 1.45, -0.47 }, { 1.55, -0.489 }, { 1.75, -0.518 }, { 1.95, -0.475 }, { 2.2, -0.405 }, { 2.35, -0.387 }, { 2.45, -0.385 }, { 2.5, -0.378 }, { 2.55, -0.356 }, { 2.75, -0.19 }, { 2.8, -0.149 }, { 3.0, -0.029 }, { 3.1, 0.039 }, { 3.15, 0.069 }, { 3.2, 0.092 }, { 3.3, 0.112 }, { 3.45, 0.095 }, { 3.5, 0.093 }, { 3.55, 0.101 }, { 3.7, 0.176 }, { 3.8, 0.236 }, { 3.85, 0.254 }, { 3.9, 0.258 }, { 4.4, 0.3 } };
constexpr MoveKey PELVIS_LEANS[] = { { 0.0, -3.0 }, { 0.95, 8.0 }, { 1.35, 15.9 }, { 1.4, 15.9 }, { 1.5, 23.6 }, { 1.7, 34.7 }, { 1.85, 36.5 }, { 2.05, 34.6 }, { 2.2, 35.1 }, { 2.4, 40.8 }, { 2.6, 46.4 }, { 2.8, 54.6 }, { 3.15, 60.7 }, { 3.35, 55.7 }, { 3.4, 52.8 }, { 3.55, 41.2 }, { 3.8, 22.5 }, { 3.9, 18.2 }, { 4.4, 0.0 } };
constexpr MoveKey CHEST_LEANS[] = { { 0.0, -5.0 }, { 0.3, -2.0 }, { 0.95, 14.0 }, { 1.35, 55.9 }, { 1.4, 58.1 }, { 1.45, 65.9 }, { 1.5, 74.8 }, { 1.55, 82.9 }, { 1.6, 89.8 }, { 1.75, 103.4 }, { 1.85, 105.9 }, { 2.05, 101.8 }, { 2.15, 100.7 }, { 2.2, 101.2 }, { 2.3, 104.9 }, { 2.45, 110.6 }, { 2.65, 116.1 }, { 2.85, 123.4 }, { 3.15, 126.2 }, { 3.3, 120.0 }, { 3.35, 115.7 }, { 3.4, 109.7 }, { 3.5, 94.0 }, { 3.6, 75.4 }, { 3.7, 57.6 }, { 3.8, 43.2 }, { 3.85, 38.0 }, { 3.9, 34.6 }, { 4.4, 0.5 } };
constexpr MoveKey HEAD_LEANS[] = { { 0.0, -20.0 }, { 0.3, -30.0 }, { 0.95, -6.0 }, { 1.35, 14.0 }, { 1.75, 28.0 }, { 2.15, 16.0 }, { 2.5, 28.0 }, { 3.0, 40.0 }, { 3.3, 36.0 }, { 3.8, 18.0 }, { 4.4, 1.0 } };
constexpr MoveKey CLIMB_ROLL[] = { { 0.0, 0.0 }, { 0.7, 2.0 }, { 1.2, -8.0 }, { 1.35, -0.0 }, { 1.4, -0.0 }, { 1.55, -8.8 }, { 1.65, -16.5 }, { 1.85, -26.2 }, { 2.15, -22.1 }, { 2.45, -23.3 }, { 2.7, -22.9 }, { 3.05, -16.9 }, { 3.3, -13.4 }, { 3.9, -0.0 }, { 4.4, 0.0 } };
constexpr MoveKey CHEST_ROLLS[] = { { 1.35, -0.0 }, { 2.0, -4.5 }, { 2.2, -4.4 }, { 2.4, -2.5 }, { 2.75, -7.5 }, { 3.25, 2.4 }, { 3.5, 3.2 }, { 3.9, -0.0 }, { 4.4, 0.0 } }; // (away from the leg that comes up, or its thigh is in his arm)
constexpr double OVER_FOOT = 0.17; // m beside where he hung, once he stands
constexpr MoveKey OVER[] = { { 1.35, 0.0 }, { 1.65, -0.021 }, { 1.85, -0.044 }, { 2.15, -0.002 }, { 2.25, -0.019 }, { 2.4, -0.078 }, { 2.55, -0.138 }, { 2.7, -0.213 }, { 2.8, -0.259 }, { 2.9, -0.287 }, { 3.0, -0.294 }, { 3.3, -0.221 }, { 3.45, -0.125 }, { 3.65, 0.056 }, { 3.75, 0.131 }, { 3.8, 0.156 }, { 3.85, 0.17 }, { 3.9, 0.17 }, { 4.4, OVER_FOOT } }; // m to the side of the foot that goes first
constexpr MoveKey FIRST_ELBOW[] = { { 1.0, 6.0 }, { 1.35, -0.2 }, { 1.65, 4.3 }, { 2.05, 8.8 }, { 2.45, 5.0 }, { 2.8, -0.4 }, { 3.0, -0.4 }, { 3.3, -1.4 }, { 3.9, -0.2 } };
constexpr MoveKey SECOND_ELBOW[] = { { 1.0, 6.0 }, { 1.35, -0.2 }, { 1.6, 1.7 }, { 1.85, 2.2 }, { 2.5, -3.6 }, { 2.95, 0.1 }, { 3.55, -0.7 }, { 3.9, -0.2 } };
constexpr double HAND_IN[2] = { 0.546, 0.238 }, HAND_WIDE[2] = { 0.525, 0.100 }; // m from the edge and from his middle, on the top
constexpr double HAND_NEXT = 2.82, HAND_NEXT_TAKES = 0.26, NEXT_IN = 0.592, NEXT_WIDE = 0.128; // the hand that went first goes on ahead of him as he comes over it, or its wrist folds shut
constexpr MoveKey HAND_HOLDS[] = { { 3.36, 1.0 }, { 3.76, 0.0 } };
constexpr double HAND_GOES[2] = { 2.50, 2.08 }, HAND_TAKES[2] = { 0.32, 0.3 }; // s: when a hand goes from the edge to a place on the top, first the one beside the leg that is up; both hold there till the other foot is up too
constexpr MoveKey SECOND_OUT[] = { { 1.35, 0.0 }, { 2.3, 0.0 }, { 2.45, -0.04 }, { 2.5, -0.054 }, { 2.6, -0.064 }, { 2.8, -0.042 }, { 2.9, -0.039 }, { 2.95, -0.042 }, { 3.1, -0.079 }, { 3.15, -0.101 }, { 3.3, -0.156 }, { 3.9, -0.157 } }; // (round the outside too: the hips are low)
constexpr MoveKey ARM_SWINGS[] = { { 0.0, 150.0 }, { 0.95, 110.0 }, { 1.5, 60.0 }, { 2.3, 44.0 }, { 3.3, 78.0 }, { 3.62, 74.0 }, { 3.85, 46.0 }, { 4.4, 1.0 } };
constexpr MoveKey ARM_BENDS[] = { { 0.0, 20.0 }, { 0.95, 100.0 }, { 1.5, 40.0 }, { 3.4, 40.0 }, { 3.8, 28.0 }, { 4.4, 11.0 } };
constexpr MoveKey FIRST_UP[] = { { 0.0, -1.85 }, { 0.25, -1.9 }, { 0.85, -1.3 }, { 1.2, -0.93 }, { 1.35, -0.69 }, { 1.4, -0.61 }, { 1.45, -0.552 }, { 1.55, -0.434 }, { 1.6, -0.358 }, { 1.65, -0.264 }, { 1.75, -0.054 }, { 1.8, 0.014 }, { 1.85, 0.039 }, { 1.9, 0.043 }, { 1.95, 0.034 }, { 2.0, 0.005 }, { 2.05, -0.0 }, { 3.9, 0.0 } };
constexpr MoveKey FIRST_IN[] = { { 0.0, -0.25 }, { 0.85, -0.28 }, { 1.25, -0.4 }, { 1.35, -0.393 }, { 1.4, -0.389 }, { 1.45, -0.393 }, { 1.5, -0.405 }, { 1.6, -0.421 }, { 1.7, -0.356 }, { 1.75, -0.286 }, { 1.8, -0.182 }, { 1.85, -0.065 }, { 1.95, 0.114 }, { 2.0, 0.158 }, { 2.2, 0.162 }, { 2.9, 0.177 }, { 3.9, 0.2 } };
constexpr MoveKey FIRST_OUT[] = { { 0.0, 0.0 }, { 0.8, 0.05 }, { 1.2, 0.24 }, { 1.35, 0.3 }, { 1.4, 0.32 }, { 1.55, 0.321 }, { 1.7, 0.345 }, { 1.85, 0.381 }, { 2.0, 0.375 }, { 3.9, 0.37 } }; // (round the outside of the arm that still holds)
constexpr MoveKey FIRST_PITCH[] = { { 0.0, -34.0 }, { 0.85, -30.0 }, { 1.35, -43.9 }, { 1.4, -39.8 }, { 1.45, -35.7 }, { 1.6, -21.1 }, { 1.75, 0.0 }, { 1.85, 0.0 }, { 1.9, -1.6 }, { 1.95, -1.9 }, { 2.05, 0.0 }, { 3.9, 0.0 } };
constexpr MoveKey SECOND_UP[] = { { 0.0, -1.88 }, { 0.25, -1.93 }, { 0.6, -1.6 }, { 0.95, -1.17 }, { 1.35, -0.78 }, { 1.45, -0.762 }, { 1.7, -0.718 }, { 1.8, -0.7 }, { 1.9, -0.709 }, { 2.15, -0.731 }, { 2.25, -0.74 }, { 2.35, -0.722 }, { 2.4, -0.695 }, { 2.5, -0.595 }, { 2.55, -0.517 }, { 2.65, -0.329 }, { 2.7, -0.235 }, { 2.85, -0.009 }, { 2.95, 0.064 }, { 3.05, 0.076 }, { 3.2, 0.056 }, { 3.25, 0.039 }, { 3.3, 0.007 }, { 3.35, 0.001 }, { 3.9, 0.0 } };
constexpr MoveKey SECOND_IN[] = { { 0.0, -0.23 }, { 0.95, -0.3 }, { 1.35, -0.4 }, { 2.25, -0.38 }, { 2.3, -0.396 }, { 2.45, -0.44 }, { 2.5, -0.443 }, { 2.6, -0.419 }, { 2.65, -0.399 }, { 2.75, -0.356 }, { 2.85, -0.295 }, { 3.0, -0.145 }, { 3.1, -0.025 }, { 3.25, 0.128 }, { 3.3, 0.159 }, { 3.9, 0.16 } };
constexpr MoveKey SECOND_PITCH[] = { { 0.0, -36.0 }, { 0.95, -32.0 }, { 1.35, -48.0 }, { 1.6, -50.6 }, { 2.05, -55.3 }, { 2.3, -57.9 }, { 2.35, -56.7 }, { 2.45, -50.3 }, { 2.7, -21.4 }, { 2.8, -9.7 }, { 2.95, 1.8 }, { 3.1, 3.9 }, { 3.4, 0.3 }, { 3.9, 0.0 } };
constexpr MoveKey KNEES_OUT[] = { { 0.0, 10.0 }, { 0.8, 22.0 }, { 1.1, 34.0 }, { 1.35, 35.2 }, { 1.4, 35.5 }, { 1.45, 32.6 }, { 1.6, 22.6 }, { 1.7, 20.3 }, { 1.75, 21.8 }, { 1.9, 37.8 }, { 1.95, 44.7 }, { 2.05, 56.4 }, { 2.1, 60.0 }, { 2.2, 62.6 }, { 2.35, 55.9 }, { 2.45, 45.5 }, { 2.6, 24.3 }, { 2.7, 9.6 }, { 2.75, 3.1 }, { 2.8, -2.6 }, { 2.95, -13.3 }, { 3.1, -15.8 }, { 3.25, -13.5 }, { 3.5, -3.6 }, { 3.65, 3.9 }, { 3.8, 7.8 }, { 3.85, 7.5 }, { 3.9, 6.3 }, { 4.3, 2.0 } };
constexpr MoveKey LOOSE_KNEES_OUT[] = { { 0.0, 8.0 }, { 0.7, 10.0 }, { 1.35, -4.0 }, { 2.3, -4.0 }, { 2.4, -7.1 }, { 2.6, -13.1 }, { 2.8, -8.1 }, { 3.1, 4.6 }, { 3.35, 14.2 }, { 3.5, 14.0 }, { 3.65, 10.6 }, { 3.8, 6.2 }, { 3.9, 4.0 } };

// The same with a wall for his feet: hips back, arms long, one foot over the other, and up by steps on the wall. It takes BRACE_LONGER more, and from OVER_IT on goes over into the one above.
constexpr double OVER_IT = 1.5, OVER_LASTS = 0.4, LEAVES_WALL[2] = { 2.92, 1.5 }, LEAVES_IN[2] = { 0.26, 0.4 }; // (the left foot pushes till the right one is on top)
constexpr MoveKey BRACE_UP[] = { { 0.0, -1.79 }, { 0.3, -1.84 }, { 0.7, -1.52 }, { 1.1, -1.22 }, { 1.5, -1.00 }, { 1.85, -0.84 }, { 2.1, -0.70 } };
constexpr MoveKey BRACE_IN[] = { { 0.0, -0.56 }, { 0.3, -0.58 }, { 0.7, -0.54 }, { 1.1, -0.50 }, { 1.5, -0.48 }, { 1.85, -0.47 } };
constexpr MoveKey BRACE_PELVIS[] = { { 0.0, 8.0 }, { 0.3, 10.0 }, { 0.7, 14.0 }, { 1.1, 22.0 }, { 1.5, 26.0 }, { 1.85, 30.0 } };
constexpr MoveKey BRACE_CHEST[] = { { 0.0, 18.0 }, { 0.3, 21.0 }, { 0.7, 18.0 }, { 1.1, 32.0 }, { 1.5, 42.0 }, { 1.85, 50.0 } };
constexpr MoveKey BRACE_HEAD[] = { { 0.0, -20.0 }, { 0.3, -30.0 }, { 0.7, -20.0 }, { 1.1, -2.0 }, { 1.5, 8.0 }, { 1.85, 14.0 } };
constexpr MoveKey BRACE_ROLL[] = { { 0.0, 1.5 }, { 0.45, 4.0 }, { 0.9, -5.0 }, { 1.45, 3.0 }, { 1.85, -4.0 } };
struct WallStep {
	double from, to, up; // seconds; m from the edge to the sole
};
constexpr double BRACED_AT[2] = { -1.59, -1.31 };
constexpr WallStep WALL_STEPS[2][2] = { { { 0.33, 0.66, -1.04 }, { 1.14, 1.50, -0.58 } }, { { 0.74, 1.08, -0.82 }, { 9.0, 10.0, 0.0 } } };
constexpr double WALL_PITCH = 45.0, WALL_TOES = 34.0, WALL_BALL = 0.135, WALL_SHOE[2] = { 0.039, 0.031 }; // degrees the foot points up it and the toes bend more; m of the ball ahead of the ankle, and of the bent shoe on from there (measured: `off_wall`)


// How fast he goes through the parts of a climb (by the seconds with a wall): sets out, pulls, steps, leans over, brings the leg up, puts it down, rests on it, pushes up with it, stands. And how much that differs.
constexpr double PARTS[] = { 0.1, 0.5, 0.95, 1.45, 2.1, 2.5, 2.78, 3.2, 4.4 };
constexpr double PART_RATES[] = { 1.0, 1.0, 1.0, 0.95, 0.85, 0.72, 0.48, 0.70, 0.90 }, PART_VARIES[] = { 0.35, 0.25, 0.28, 0.28, 0.16, 0.16, 0.50, 0.20, 0.20 };

// Up in the air from both feet: 0 leaves the ground, 1 is back on it.
constexpr MoveKey HOP_ARMS[] = { { 0.0, 70.0 }, { 0.3, 118.0 }, { 0.65, 82.0 }, { 1.0, 40.0 } };
constexpr MoveKey HOP_TUCK[] = { { 0.0, 0.0 }, { 0.5, 0.12 }, { 0.8, 0.06 }, { 1.0, 0.0 } };
constexpr MoveKey HOP_PITCH[] = { { 0.0, -56.0 }, { 0.3, -40.0 }, { 0.75, -22.0 }, { 1.0, -16.0 } };
constexpr MoveKey HOP_CHEST[] = { { 0.0, 2.0 }, { 0.4, 4.0 }, { 1.0, 16.0 } };
constexpr MoveKey HOP_HIPS[] = { { 0.0, 0.0 }, { 0.5, -0.01 }, { 1.0, -0.045 } };
// A leap: the foot ahead and the foot that pushed off.
constexpr MoveKey LEAD_UP[] = { { 0.0, 0.34 }, { 0.3, 0.38 }, { 0.65, 0.22 }, { 0.9, 0.04 }, { 1.0, 0.0 } };
constexpr MoveKey LEAD_PITCH[] = { { 0.0, -24.0 }, { 0.4, -8.0 }, { 0.8, 4.0 }, { 1.0, 3.0 } };
constexpr MoveKey TRAIL_UP[] = { { 0.0, 0.12 }, { 0.3, 0.27 }, { 0.7, 0.42 }, { 1.0, 0.44 } };
constexpr MoveKey TRAIL_BACK[] = { { 0.0, -0.52 }, { 0.3, -0.56 }, { 0.7, -0.44 }, { 1.0, -0.24 } };
constexpr MoveKey TRAIL_PITCH[] = { { 0.0, -62.0 }, { 0.35, -80.0 }, { 1.0, -84.0 } };
} // namespace

const char *MoveModifier::state_name(int p_state) {
	constexpr const char *NAMES[] = { "on his feet", "gathers", "leaps", "in the air", "hangs", "climbs up", "lowers himself" };
	return NAMES[p_state];
}

bool MoveModifier::prepare(Skeleton3D *p_skeleton, const Vector3 (&p_neutral)[2], const Basis (&p_level)[2]) {
	ready = rig.prepare(p_skeleton, p_neutral, p_level);
	gait.rig = &rig;
	gait.world = &world;
	gait.tuning = &tuning;
	return ready;
}

void MoveModifier::put(const Vector3 &p_at, double p_heading) {
	gait.stand_at(p_at, p_heading);
	asked = MoveGait::Asked();
	asked.heading = p_heading;
	state = ON_FEET;
	since = 0.0;
	landed = 10.0;
	leap_foot = -1;
	shuffle = -1.0;
	sideways = 0.0;
	blend.reset();
	seen = pose;
}

void MoveModifier::enter(int p_state, double p_blend) {
	state = p_state;
	since = 0.0;
	if (p_blend > 0.0) {
		blend.start(p_blend);
	}
}

void MoveModifier::advance(double p_delta, Node3D *p_character) {
	if (!ready || p_delta <= 0.0) {
		return;
	}
	since += p_delta;
	landed += p_delta;
	presses[0] = presses[1] = false;
	switch (state) {
		case ON_FEET:
			on_feet(p_delta);
			break;
		case GATHERS:
			gather(p_delta);
			break;
		case LEAPS:
		case IN_AIR:
			fly(p_delta);
			break;
		default:
			hang(p_delta);
	}
	seen = blend.go(pose, p_delta);
	if (state == HANGS || state == CLIMBS || state == LOWERS || (state == IN_AIR && grabbing)) { // (what is left of the blend may not pull him off the edge)
		const Transform3D frame = ledge_frame();
		for (int side = 0; side < 2; side++) {
			const double held = CLAMP(seen[HAND_ON + side], 0.0, 1.0);
			Vector3 at = frame.xform_inv(seen.hand(side));
			if (held > 0.5 && at.z > -0.10) { // (nor the hands or their fingers down into it)
				const double room = CLAMP((at.y - HAND_OVER) / 0.18, 0.0, 0.7); // (as far as it is above it they may hang)
				seen[WRIST + side] = MAX((double)seen[WRIST + side], FINGERS_UP - Math::rad_to_deg(Math::asin(room)));
				at.y = MAX((double)at.y, HAND_OVER);
				seen.set_hand(side, frame.xform(at));
			}
		}
		hold_on(seen, state == IN_AIR ? eased((since / flight_lasts - 0.6) / 0.4) : 1.0);
	}
	for (int side = 0; side < 2; side++) {
		const auto rolls = [&](const MovePose &p_of) { return p_of.body().basis.xform(rig.rolled(side, p_of[FOOT_YAW + side], p_of[FOOT_PITCH + side], p_of[FOOT_PITCH + side] > 0.0 ? 1.0 : 0.0)); };
		if (foot_down(side)) { // (it stands where it was put, however it still rolls)
			blend.hold_foot(side);
			seen.set_foot(side, pose.foot(side) - rolls(pose) + rolls(seen));
		} else {
			if (state == ON_FEET && landed < 0.8) { // (nor may the toes that still come down from what he did before go through the ground)
				Vector3 at = seen.foot(side);
				at.y = MAX((double)at.y, world.height(at.x, at.z, gait.now().at.y + 0.3) + rig.neutral[side].y + rolls(seen).y);
				seen.set_foot(side, at);
			}
			rig.within(seen, side, 0.995, 0.012);
			if (state == ON_FEET && gait.cycle(side) > 0.7) { // (gone by the time it lands)
				blend.hold_foot(side, Math::exp(-18.0 * p_delta));
			}
		}
	}
	p_character->set_global_transform(seen.body());
}

void MoveModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || !ready) {
		return;
	}
	rig.apply(skeleton, seen);
	for (int side = 0; side < 2 && clears; side++) {
		body.keep_out(skeleton, side, 1.0 - Math::pow(CLAMP(seen[HAND_ON + side], 0.0, 1.0), 3.0), seen.body()); // (a hand that holds stays where it holds)
	}
	poses = walk_global_poses(skeleton);
	drawn = seen.body();
}

// --- on his feet ---

void MoveModifier::on_feet(double p_delta) {
	const Vector3 speed = gait.now().speed, at = gait.now().at;
	if (at.y - world.height(at.x, at.z, at.y + 0.1) > 0.45) { // (he went over an edge)
		flight_from = at;
		flight_speed = speed;
		running = grabbing = false;
		enter(IN_AIR, braced ? 0.22 : 0.35); // (bent up on the wall, his legs have to be down in time)
		fly(p_delta);
		return;
	}
	MoveGait::Asked wants = asked;
	if (leap_foot != -1) { // (he does not brake into a jump he is about to take)
		wants.ahead = MAX(wants.ahead, (double)facing(gait.now().heading).xform_inv(speed).z);
	}
	gait.go(wants, p_delta, pose);
	give(p_delta);
	if (leap_foot == -2) { // (asked to leap: from the next foot that lands)
		for (int side = 0; side < 2; side++) {
			if (gait.is_planted(side) && gait.cycle(side) < 0.25 * gait.stand_share()) {
				leap_foot = side;
			}
		}
	} else if (leap_foot >= 0) {
		const double stand = gait.cycle(leap_foot) / gait.stand_share();
		if (gait.is_planted(leap_foot)) {
			const double low = Math::sin(Math_PI * CLAMP(stand, 0.0, 1.0));
			pose[PELVIS_Y] -= 0.035 * low * low;
			pose[CHEST_PITCH] += 4.0 * low;
		} else {
			take_off(true);
			fly(p_delta);
		}
	}
}

// What his hips and chest give as he comes down, and come back.
void MoveModifier::give(double p_delta) {
	constexpr double DOWN = 0.15; // seconds
	if (landed > 1.6) {
		return;
	}
	const double t = landed / DOWN, much = landed_by * t * Math::exp(1.0 - t);
	pose[PELVIS_Y] -= much;
	pose[PELVIS_Z] -= 0.25 * much;
	pose[PELVIS_PITCH] += 75.0 * much;
	pose[CHEST_PITCH] += 130.0 * much;
	pose[HEAD_PITCH] += 40.0 * much;
	for (int side = 0; side < 2; side++) {
		pose[ARM_AHEAD + side] += 110.0 * much * (running ? 0.2 : 1.0);
		pose[ARM_OUT + side] += 60.0 * much;
		pose[ELBOW + side] += 110.0 * much * (running ? 0.0 : 1.0);
		pose[KNEE_OUT + side] += 40.0 * much;
	}
}

bool MoveModifier::jump() {
	if (state != ON_FEET || leap_foot != -1) {
		return false;
	}
	if (gait.speed() > RUNS) {
		leap_foot = -2;
		return true;
	}
	grabbing = find_ledge(ledge);
	enter(GATHERS, 0.0);
	return true;
}

bool MoveModifier::find_ledge(MoveLedge &r_ledge) const {
	const Vector3 at = gait.now().at;
	for (const MoveLedge &one : ledges) {
		const Vector3 off = facing(one.heading).xform_inv(at - one.edge);
		if (Math::abs(turn_between(gait.now().heading, one.heading)) < 0.5 && off.z < -0.1 && off.z > -1.1 && Math::abs((double)off.x) < one.half - 0.35 && off.y < -HANG_DEPTH - 0.15 && off.y > -HANG_DEPTH - 1.0) {
			r_ledge = one;
			return true;
		}
	}
	return false;
}

// Down first, the arms back; then all at once up, and off the toes last.
void MoveModifier::gathered(double p_share, double p_heels, MovePose &r_pose) const {
	const double deep = grabbing ? 1.15 : 1.0;
	r_pose[PELVIS_Y] += -0.215 * p_share * deep + 0.065 * p_heels;
	r_pose[PELVIS_Z] += -0.05 * p_share;
	r_pose[PELVIS_PITCH] += 20.0 * p_share;
	r_pose[CHEST_PITCH] += 34.0 * p_share - 3.0 * p_heels;
	r_pose[HEAD_PITCH] += (grabbing ? -14.0 : 4.0) * p_share - (grabbing ? 24.0 : 6.0) * p_heels;
	for (int side = 0; side < 2; side++) {
		r_pose[ARM_AHEAD + side] += -52.0 * p_share + 62.0 * p_heels;
		r_pose[ARM_OUT + side] += 9.0 * p_share;
		r_pose[ELBOW + side] += 16.0 * p_share + (grabbing ? 92.0 : 34.0) * p_heels; // (the hands go up close to him, not through the wall)
		r_pose[KNEE_OUT + side] += 6.0 * p_share;
		const double pitch = -52.0 * p_heels;
		r_pose.set_foot(side, r_pose.foot(side) + r_pose.body().basis.xform(rig.rolled(side, r_pose[FOOT_YAW + side], pitch, 0.0)));
		r_pose[FOOT_PITCH + side] += pitch;
		r_pose[TOES + side] -= pitch;
	}
}

void MoveModifier::gather(double p_delta) {
	MoveGait::Asked still = asked;
	still.ahead *= 0.5;
	still.left *= 0.5;
	if (gait.speed() < 0.2) {
		still = MoveGait::Asked();
		still.heading = gait.now().heading;
	}
	still.crouch = false;
	gait.go(still, p_delta, pose);
	give(p_delta);
	const double down = since < DEEPEST ? eased(since / DEEPEST) : 1.0 - eased((since - DEEPEST) / (GATHER_TIME - DEEPEST) * 0.92), heels = eased((since - DEEPEST - 0.03) / (GATHER_TIME - DEEPEST));
	gathered(down, heels, pose);
	if (since >= GATHER_TIME) {
		take_off(false);
		fly(p_delta);
	}
}

// --- in the air ---

void MoveModifier::take_off(bool p_running) {
	running = p_running;
	flight_from = gait.now().at;
	flight_speed = gait.now().speed;
	if (grabbing) {
		const Transform3D frame = ledge_frame();
		along = CLAMP((double)frame.xform_inv(flight_from).x, -ledge.half + 0.4, ledge.half - 0.4);
		braced = wall_under(ledge, along);
		settle_in();
		grab_to = frame.xform(Vector3(along, braced ? BRACE_UP[0].value : -HANG_DEPTH, braced ? BRACE_IN[0].value : -HANG_OFF));
		const double up = grab_to.y - flight_from.y + 0.03;
		flight_speed = Vector3(0.0, Math::sqrt(2.0 * GRAVITY * up), 0.0);
		flight_lasts = flight_speed.y / GRAVITY;
		hold[0] = hold[1] = wall_foot[0] = wall_foot[1] = along;
		enter(IN_AIR, 0.22);
		return;
	}
	const double lasts = 2.0 * Math::sqrt(2.0 * (p_running ? tuning.leap_height : tuning.jump_height) / GRAVITY);
	double free = 1.0;
	for (const MoveWorld::Block &block : world.blocks) { // (no further than a wall in his way)
		Vector3 way;
		for (double share = 0.0; share < free; share += 0.02) {
			if (world.wall(block, flight_from + flight_speed * lasts * share, way) < MoveWorld::BODY && flight_speed.dot(way) > 0.0) {
				free = share;
			}
		}
	}
	flight_speed *= free;
	running = p_running && flight_speed.length() > 1.2; // (he has stopped since he meant to: a hop)
	lead = running ? 1 - leap_foot : 1;
	leap_foot = -1;
	flight_speed.y = Math::sqrt(2.0 * GRAVITY * (running ? tuning.leap_height : tuning.jump_height));
	enter(running ? LEAPS : IN_AIR, 0.28);
}

// m of the wrists over the edge as he comes up to it: up before him in reach of his arms, over it, and down on it.
double MoveModifier::grab_hand_up(double p_share) const {
	const double left = flight_lasts * (1.0 - p_share), under = 0.5 * GRAVITY * left * left; // how far he still has to go up
	return HAND_OVER + 0.045 * Math::sin(Math_PI * eased((p_share - 0.45) / 0.55)) - under - 0.34 * (1.0 - eased(p_share / 0.6));
}

void MoveModifier::fly(double p_delta) {
	const double heading = grabbing ? gait.now().heading + turn_between(gait.now().heading, ledge.heading) * eased(since / flight_lasts) : gait.now().heading;
	Vector3 at = flight_from + flight_speed * since - Vector3(0.0, 0.5 * GRAVITY * since * since, 0.0);
	double u = 0.0;
	if (grabbing) {
		u = since / flight_lasts;
		at.x = Math::lerp(flight_from.x, grab_to.x, (real_t)eased(u));
		at.z = Math::lerp(flight_from.z, grab_to.z, (real_t)eased(u));
	} else {
		// When he will be down: looked for along the way.
		const double under = flight_from.y + 0.3;
		flight_lasts = 0.0;
		while (flight_lasts < 3.0) {
			flight_lasts += 1.0 / 240.0;
			const Vector3 there = flight_from + flight_speed * flight_lasts;
			if (there.y - 0.5 * GRAVITY * flight_lasts * flight_lasts <= world.height(there.x, there.z, under) && flight_speed.y < GRAVITY * flight_lasts) {
				break;
			}
		}
		u = MIN(1.0, since / flight_lasts);
	}
	pose[ROOT_X] = at.x;
	pose[ROOT_Y] = at.y;
	pose[ROOT_Z] = at.z;
	pose[ROOT_TURN] = heading;
	const Transform3D body = pose.body();
	for (int i = PELVIS_X; i <= HEAD_ROLL; i++) {
		pose[i] = 0.0;
	}
	const double fall = MAX(0.0, flight_from.y - (double)at.y - 0.4); // m
	for (int side = 0; side < 2; side++) {
		const double out = side == 0 ? 1.0 : -1.0;
		const Vector3 &neutral = rig.neutral[side];
		Vector3 foot;
		double pitch = 0.0;
		if (running) {
			const bool leads = side == lead;
			const double fast = Vector2(flight_speed.x, flight_speed.z).length(), lands = 0.22 + 0.030 * fast;
			const MoveKey ahead[] = { { 0.0, 0.16 }, { 0.3, 0.44 }, { 0.7, 0.50 }, { 1.0, lands } };
			foot = Vector3(neutral.x * 0.35, neutral.y + (leads ? move_curve(LEAD_UP, u) : move_curve(TRAIL_UP, u)), neutral.z + (leads ? move_curve(ahead, u) : move_curve(TRAIL_BACK, u)));
			pitch = leads ? move_curve(LEAD_PITCH, u) : move_curve(TRAIL_PITCH, u);
			pose[ARM_AHEAD + side] = leads ? -38.0 + 14.0 * u : 58.0 - 30.0 * u; // (the arms go the other way than the legs)
			pose[ARM_OUT + side] = 20.0;
			pose[ELBOW + side] = leads ? 62.0 : 78.0;
			pose[ARM_IN + side] = leads ? 0.0 : 20.0;
			pose[SHOULDER_UP + side] = 4.0;
			pose[CURL + side] = 34.0;
		} else {
			const double wave = MIN(1.0, fall / 1.0);
			foot = Vector3(neutral.x * 1.12 + out * 0.03 * wave, neutral.y + move_curve(HOP_TUCK, u) * (grabbing ? 0.3 : 1.0) + (side == 1 ? 0.05 * wave * Math::sin(Math_PI * u) : 0.0), neutral.z + (side == 1 ? -0.05 : 0.02) * Math::sin(Math_PI * u));
			pitch = move_curve(HOP_PITCH, u);
			pose[ARM_AHEAD + side] = grabbing ? Math::lerp(70.0, 164.0, eased(u * 1.15)) : move_curve(HOP_ARMS, u) + (side == 0 ? 5.0 : 0.0);
			pose[ARM_OUT + side] = 10.0 + 24.0 * wave;
			pose[ELBOW + side] = grabbing ? Math::lerp(118.0, 14.0, eased(u * 1.1)) : 42.0;
			pose[ARM_IN + side] = 6.0;
			pose[SHOULDER_UP + side] = grabbing ? 16.0 * eased(u) : 5.0 * Math::sin(Math_PI * u);
			pose[CURL + side] = grabbing ? 8.0 : 22.0;
		}
		pose[WRIST + side] = 0.0;
		Vector3 place = body.xform(foot);
		if (!grabbing && (!running || side == lead)) { // (it is already still over its place as he comes down on it)
			const Vector3 end = flight_from + flight_speed * flight_lasts;
			const Vector3 down = Transform3D(body.basis, Vector3(end.x, at.y, end.z)).xform(foot);
			const double far = 0.05 / MAX(0.1, Vector2(flight_speed.x, flight_speed.z).length() * flight_lasts), begins = running ? 1.0 - MIN(0.5, far) : 0.45; // (no sooner than his leg reaches it)
			place = place.lerp(down, (real_t)eased((u - begins) / (1.0 - begins)));
		}
		pose.set_foot(side, place + body.basis.xform(rig.rolled(side, 0.0, pitch, 0.0)));
		pose[FOOT_PITCH + side] = pitch;
		pose[FOOT_YAW + side] = out * 5.0;
		pose[TOES + side] = 0.0;
		pose[KNEE_OUT + side] = 4.0;
		pose[HAND_ON + side] = grabbing ? 0.96 * eased(u / 0.45) + 0.04 * eased((u - 0.85) / 0.15) : 0.0; // (it reaches for it, and holds only at the end)
		if (grabbing) {
			pose.set_hand(side, ledge_frame().xform(Vector3(hold[side] + out * apart(side), grab_hand_up(u), -0.045 - 0.125 * (1.0 - eased((u - 0.62) / 0.36)))));
			pose[WRIST + side] = Math::lerp(82.0, FINGERS_UP, eased((u - 0.62) / 0.38)); // (the fingers up along the wall till they are over the edge)
		}
	}
	if (running) {
		const double side = lead == 0 ? 1.0 : -1.0, middle = Math::sin(Math_PI * u);
		pose[PELVIS_Y] = -0.055 - 0.075 * eased((u - 0.55) / 0.45); // (he comes down on a knee that is bent already)
		pose[PELVIS_YAW] = -9.0 * side;
		pose[CHEST_YAW] = 13.0 * side;
		pose[PELVIS_PITCH] = 4.0;
		pose[CHEST_PITCH] = 9.0 + 3.0 * u - 3.0 * middle;
		pose[HEAD_PITCH] = 2.0 + 7.0 * u;
	} else {
		pose[PELVIS_Y] = grabbing ? 0.03 : move_curve(HOP_HIPS, u);
		pose[CHEST_PITCH] = grabbing ? -4.0 : move_curve(HOP_CHEST, u);
		pose[PELVIS_PITCH] = grabbing ? -2.0 : 6.0 * u;
		pose[HEAD_PITCH] = grabbing ? -26.0 : 3.0 + 12.0 * u;
	}
	if (grabbing && braced) { // (his feet come up to the wall before him)
		MovePose hangs = pose;
		climb_pose(0.0, hangs);
		const double share = eased((u - 0.25) / 0.75);
		for (int i = PELVIS_X; i <= HEAD_ROLL; i++) {
			pose[i] = Math::lerp((double)pose[i], (double)hangs[i], share);
		}
		for (int side = 0; side < 2; side++) {
			pose.set_foot(side, pose.foot(side).lerp(hangs.foot(side), share));
			for (int figure : { FOOT_PITCH, FOOT_YAW, TOES, KNEE_OUT }) {
				pose[figure + side] = Math::lerp((double)pose[figure + side], (double)hangs[figure + side], share);
			}
		}
	}
	if (since >= flight_lasts) {
		come_down();
		state == ON_FEET ? on_feet(p_delta) : hang(p_delta); // (what comes next is shown at once: the blend goes from there)
	}
}

void MoveModifier::come_down() {
	if (grabbing) {
		grabbing = false;
		hang_time = 0.0;
		shuffle = -1.0;
		enter(HANGS, 0.35);
		return;
	}
	const Vector3 speed(flight_speed.x, 0.0, flight_speed.z), there = flight_from + flight_speed * flight_lasts;
	const Vector3 at(there.x, world.height(there.x, there.z, flight_from.y + 0.3), there.z);
	const double hits = GRAVITY * flight_lasts - flight_speed.y, heading = pose[ROOT_TURN];
	Vector3 feet[2];
	for (int side = 0; side < 2; side++) {
		const Vector3 ankle = pose.foot(side);
		const Vector3 flat = ankle - pose.body().basis.xform(rig.rolled(side, 0.0, pose[FOOT_PITCH + side], 0.0));
		feet[side] = running && side != lead ? ankle : Vector3(flat.x, at.y + rig.neutral[side].y, flat.z);
	}
	const double fast = Vector2(speed.x, speed.z).length();
	if (fast > 0.35) {
		gait.land(running ? lead : 0, at, heading, speed, feet);
	} else {
		gait.stand_at(at, heading, feet);
	}
	landed = 0.0;
	landed_by = running ? 0.045 : MIN(0.40, 0.052 * hits + 0.012 * hits * hits * 0.5);
	enter(ON_FEET, running ? 0.30 : 0.26);
}

// --- at an edge ---

bool MoveModifier::wall_under(const MoveLedge &p_ledge, double p_along) const {
	const Transform3D frame(facing(p_ledge.heading), p_ledge.edge);
	for (double down : { -0.8, -1.2, -1.6 }) {
		const Vector3 at = frame.xform(Vector3(p_along, down, 0.05));
		bool there = false;
		for (const MoveWorld::Block &block : world.blocks) {
			there = there || (at.x > block.low.x && at.x < block.high.x && at.y > block.low.y && at.y < block.high.y && at.z > block.low.z && at.z < block.high.z);
		}
		if (!there) {
			return false;
		}
	}
	return true;
}

double MoveModifier::vary(int p_take, int p_channel) const {
	uint32_t mixed = (uint32_t)(seed * 7919 + p_take * 104729 + p_channel * 1299721);
	mixed = (mixed ^ (mixed >> 16)) * 0x45d9f3bu;
	mixed = (mixed ^ (mixed >> 16)) * 0x45d9f3bu;
	mixed ^= mixed >> 16;
	return ((mixed & 0xffff) / 32767.5 - 1.0) * MIN(tuning.variety, 1.1);
}

void MoveModifier::settle_in() {
	hangs++;
	first = vary(hangs, 0) > 0.25 ? 0 : 1; // (mostly the right foot)
	for (int side = 0; side < 2; side++) {
		foot_up[side] = foot_from[side] = foot_to[side] = 0.05 * vary(hangs, 1 + side);
		foot_side[side] = 0.025 * vary(hangs, 3 + side);
		foot_lift[side] = 0.0;
	}
	foot_part = -1.0;
	foot_next = 1.6 + 0.8 * vary(hangs, 5);
	set_out();
}

void MoveModifier::set_out() {
	climbs++;
}

double MoveModifier::climb_rate(double p_at) const {
	constexpr int COUNT = (int)std::size(PARTS);
	MoveKey keys[COUNT];
	for (int i = 0; i < COUNT; i++) {
		keys[i] = { PARTS[i], PART_RATES[i] * (1.0 + PART_VARIES[i] * vary(climbs, 20 + i)) };
	}
	return CLAMP(move_curve(keys, p_at + (braced ? 0.0 : BRACE_LONGER)) * (1.0 + 0.11 * vary(climbs, 40)), 0.2, 1.15); // (faster than that his knees jerk)
}

// Hanging, now and then one foot looks for a better place.
void MoveModifier::shift_feet(double p_delta) {
	if (foot_part < 0.0) {
		foot_next -= p_delta;
		if (state != HANGS || !braced || shuffle >= 0.0 || foot_next > 0.0) {
			return;
		}
		foot_moves++;
		foot_which = vary(foot_moves, 50) > 0.0 ? 0 : 1;
		foot_from[foot_which] = foot_up[foot_which];
		foot_to[foot_which] = foot_up[foot_which] > 0.0 ? -0.03 + 0.03 * vary(foot_moves, 51) : 0.04 + 0.03 * vary(foot_moves, 51);
		foot_next = 2.6 + 1.4 * vary(foot_moves, 52);
		foot_part = 0.0;
	}
	foot_part = MIN(1.0, foot_part + p_delta / 0.5);
	foot_up[foot_which] = Math::lerp(foot_from[foot_which], foot_to[foot_which], eased(foot_part));
	foot_lift[foot_which] = foot_part >= 1.0 ? 0.0 : 0.6 * Math::sin(Math_PI * foot_part);
	foot_part = foot_part >= 1.0 ? -1.0 : foot_part;
}

double MoveModifier::wall_step(int p_side, double p_at, double &r_up) const {
	const int part = p_side == first ? 1 : 0;
	r_up = BRACED_AT[part] + foot_up[p_side];
	double off = foot_lift[p_side];
	int count = 0;
	for (const WallStep &step : WALL_STEPS[part]) {
		const double share = CLAMP((p_at - step.from) / (step.to - step.from), 0.0, 1.0);
		const double high = step.up > -0.7 ? 0.025 : 0.0; // (not higher, or the thigh comes to the hand)
		r_up = Math::lerp(r_up, step.up - high + (0.035 - 0.4 * high) * vary(climbs, 10 + part * 2 + count++), eased(share));
		off = MAX(off, Math::sin(Math_PI * share));
	}
	return off < 1e-6 ? 0.0 : off;
}

Transform3D MoveModifier::ledge_frame() const {
	return Transform3D(facing(ledge.heading), ledge.edge);
}

bool MoveModifier::climb() {
	if (state != HANGS || shuffle >= 0.0 || hang_time < 0.35) {
		return false;
	}
	set_out();
	done = 0.0;
	enter(CLIMBS, 0.35);
	return true;
}

bool MoveModifier::let_go() {
	if (state != HANGS) {
		return false;
	}
	const Vector3 root = Vector3(pose[ROOT_X], pose[ROOT_Y], pose[ROOT_Z]);
	flight_from = root;
	flight_speed = facing(ledge.heading).xform(Vector3(0.0, 0.0, braced ? -0.85 : -1.15));
	gait.stand_at(root, pose[ROOT_TURN]);
	running = grabbing = false;
	enter(IN_AIR, braced ? 0.22 : 0.35); // (bent up on the wall, his legs have to be down in time)
	return true;
}

bool MoveModifier::lower() {
	if (state != ON_FEET || gait.speed() > 0.3) {
		return false;
	}
	for (const MoveLedge &one : ledges) {
		const Vector3 off = facing(one.heading).xform_inv(gait.now().at - one.edge);
		if (Math::abs(turn_between(gait.now().heading, one.heading)) < 0.35 && Math::abs((double)off.y) < 0.05 && off.z > 0.0 && off.z < 0.75 && Math::abs((double)off.x) < one.half - 0.35 - OVER_FOOT) {
			ledge = one;
			ledge.heading = gait.now().heading + turn_between(gait.now().heading, one.heading);
			settle_in();
			along = off.x + (first == 1 ? OVER_FOOT : -OVER_FOOT);
			hold[0] = hold[1] = wall_foot[0] = wall_foot[1] = along;
			braced = wall_under(ledge, along);
			done = climb_lasts();
			enter(LOWERS, 0.5);
			return true;
		}
	}
	return false;
}

double MoveModifier::apart(int p_side) const { // m a hand holds from his middle
	return !braced && p_side == first ? HAND_APART - ROOM[p_side] - FREE_ROOM : HAND_APART; // (with a wall it goes in as he climbs, his feet hold him then)
}

void MoveModifier::climb_pose(double p_seconds, MovePose &r_pose) const {
	const double p_at = p_seconds - (braced ? BRACE_LONGER : 0.0), over = braced ? eased((p_seconds - OVER_IT) / OVER_LASTS) : 1.0; // (how far it is the way with no wall)
	const auto either = [&](const auto &p_braced, const auto &p_free) { return over >= 1.0 ? move_curve(p_free, p_at) : Math::lerp(move_curve(p_braced, p_seconds), move_curve(p_free, p_at), over); };
	const Transform3D frame = ledge_frame();
	const double lasts = climb_lasts(), way = eased(p_seconds / 0.6) * eased((lasts - p_seconds) / 0.6), mirrored = first == 1 ? 1.0 : -1.0; // (as he hangs and as he stands on top all climbs are the same)
	const double waits = eased((p_at - 1.95) / 0.12) * eased((2.35 - p_at) / 0.15); // the foot is on top, and he has not pushed yet
	const Vector3 root = frame.xform(Vector3(along - mirrored * move_curve(OVER, p_at) + 0.013 * way * vary(climbs, 1), either(BRACE_UP, BODY_UP) - waits * (0.012 + 0.012 * vary(climbs, 2)), either(BRACE_IN, BODY_IN)));
	r_pose[ROOT_X] = root.x;
	r_pose[ROOT_Y] = root.y;
	r_pose[ROOT_Z] = root.z;
	r_pose[ROOT_TURN] = ledge.heading;
	for (int i = PELVIS_X; i <= HEAD_ROLL; i++) {
		r_pose[i] = 0.0;
	}
	r_pose[PELVIS_PITCH] = either(BRACE_PELVIS, PELVIS_LEANS);
	r_pose[CHEST_PITCH] = either(BRACE_CHEST, CHEST_LEANS) + way * 4.0 * vary(climbs, 3) + waits * 1.6 * Math::sin(since * 5.0); // (he breathes)
	r_pose[HEAD_PITCH] = either(BRACE_HEAD, HEAD_LEANS) + way * 5.0 * vary(climbs, 4);
	r_pose[HEAD_YAW] = way * (9.0 * vary(climbs, 5) - mirrored * 10.0 * eased((p_at - 1.3) / 0.3) * eased((2.3 - p_at) / 0.3)); // (he looks where the foot goes)
	r_pose[PELVIS_ROLL] = mirrored * either(BRACE_ROLL, CLIMB_ROLL) * (1.0 + 0.35 * way * vary(climbs, 6));
	r_pose[CHEST_ROLL] = Math::lerp(-0.4 * r_pose[PELVIS_ROLL], mirrored * move_curve(CHEST_ROLLS, p_at), eased((p_at - 1.1) / 0.3) * eased((lasts - p_seconds) / 0.6));
	for (int side = 0; side < 2; side++) {
		const bool leads = side == first;
		const double out = side == 0 ? 1.0 : -1.0, lag = 0.04 * vary(climbs, 7 + side) ;
		r_pose[HAND_ON + side] = p_at < HAND_HOLDS[0].when + lag ? 1.0 : move_curve(HAND_HOLDS, p_at - lag);
		const double makes_room = leads ? CLAMP((p_at - 0.78) / 0.32, 0.0, 1.0) : 0.0; // (that hand goes in a little, for the leg to come up beside it)
		const double ahead = CLAMP((p_at - HAND_GOES[leads]) / HAND_TAKES[leads], 0.0, 1.0), next = leads ? CLAMP((p_at - HAND_NEXT) / HAND_NEXT_TAKES, 0.0, 1.0) : 0.0;
		const double wide = Math::lerp(Math::lerp(apart(side) - (braced ? ROOM[side] * eased(makes_room) : 0.0), HAND_WIDE[leads], eased(ahead)), NEXT_WIDE, eased(next)), up = HAND_OVER + 0.15 * eased((p_at - lag - HAND_HOLDS[0].when) / 0.2) + (braced ? 0.03 * Math::sin(Math_PI * makes_room) : 0.0) + 0.06 * Math::sin(Math_PI * eased(ahead)) + 0.04 * Math::sin(Math_PI * eased(next));
		r_pose.set_hand(side, frame.xform(Vector3(hold[side] + out * wide, up, Math::lerp(Math::lerp(-0.045, HAND_IN[leads], eased(ahead)), NEXT_IN, eased(next)))));
		r_pose[ARM_AHEAD + side] = move_curve(ARM_SWINGS, p_at);
		r_pose[ELBOW + side] = move_curve(ARM_BENDS, p_at);
		r_pose[ARM_OUT + side] = Math::lerp(6.0 + 20.0 * eased((p_at - 3.3) / 0.2) * eased((4.3 - p_at) / 0.5), leads ? move_curve(FIRST_ELBOW, p_at) : move_curve(SECOND_ELBOW, p_at), (double)r_pose[HAND_ON + side]);
		r_pose[ARM_IN + side] = 4.0;
		r_pose[SHOULDER_UP + side] = 17.0 * (1.0 - eased(p_at / 1.1));
		r_pose[WRIST + side] = (FINGERS_UP - 16.0 * Math::sin(Math_PI * next)) * r_pose[HAND_ON + side]; // (it hangs a little in the air)
		r_pose[CURL + side] = Math::lerp(20.0, 4.0, r_pose[HAND_ON + side]);
		const double pitch = leads ? move_curve(FIRST_PITCH, p_at) : move_curve(SECOND_PITCH, p_at), lands = eased((p_at - 1.5) / 0.4) * eased((lasts - p_seconds) / 0.9), aside = leads ? move_curve(FIRST_OUT, p_at) + lands * ((side == 0 ? 0.010 : 0.0) + 0.004 * vary(climbs, 9)) : move_curve(SECOND_OUT, p_at);
		const Vector3 foot(wall_foot[side] + rig.neutral[side].x + out * aside, (leads ? move_curve(FIRST_UP, p_at) : move_curve(SECOND_UP, p_at)) + rig.neutral[side].y, leads ? move_curve(FIRST_IN, p_at) + 0.03 * lands * vary(climbs, 15) : move_curve(SECOND_IN, p_at));
		r_pose.set_foot(side, frame.xform(foot + rig.rolled(side, 0.0, pitch, 0.0) * eased((p_at - 1.3) / 0.4)));
		r_pose[FOOT_PITCH + side] = pitch;
		r_pose[FOOT_YAW + side] = out * (6.0 + (leads ? 40.0 * aside : 0.0));
		r_pose[TOES + side] = -0.5 * pitch * (1.0 - eased((p_at - 1.0) / 0.5));
		r_pose[KNEE_OUT + side] = leads ? move_curve(KNEES_OUT, p_at) : move_curve(LOOSE_KNEES_OUT, p_at);
		const double leaves = braced ? eased((p_seconds - LEAVES_WALL[leads]) / LEAVES_IN[leads]) : 1.0;
		if (leaves < 1.0) { // the ball of the foot on the wall, the toes up it
			double up = 0.0;
			const double off = wall_step(side, p_seconds, up), own = WALL_PITCH - 14.0 * off, tips = WALL_TOES * (1.0 - 0.6 * off), a = Math::deg_to_rad(own), sole = rig.neutral[side].y;
			const Vector3 there(wall_foot[side] + foot_side[side] + rig.neutral[side].x + out * 0.02, up + sole, -(WALL_BALL * Math::cos(a) + sole * Math::sin(a) + WALL_SHOE[side] - 0.001) - 0.10 * off);
			r_pose.set_foot(side, frame.xform(there - Vector3(0.0, 0.0, 0.10 * Math::sin(Math_PI * leaves))).lerp(r_pose.foot(side), leaves));
			r_pose[FOOT_PITCH + side] = Math::lerp(own, (double)r_pose[FOOT_PITCH + side], leaves);
			r_pose[FOOT_YAW + side] = Math::lerp(out * 8.0, (double)r_pose[FOOT_YAW + side], leaves);
			r_pose[TOES + side] = Math::lerp(tips, (double)r_pose[TOES + side], leaves);
			r_pose[KNEE_OUT + side] = Math::lerp(leads ? 18.0 : 14.0, (double)r_pose[KNEE_OUT + side], leaves);
		}
	}
}

void MoveModifier::hang(double p_delta) {
	const double pace = tuning.climb_pace;
	const auto press = [&](double p_seconds) {
		for (int side = 0; side < 2; side++) {
			double up = 0.0;
			presses[side] = braced && p_seconds < LEAVES_WALL[side == first] && wall_step(side, p_seconds, up) <= 0.0;
		}
	};
	shift_feet(p_delta);
	if (state == CLIMBS) {
		done += p_delta * pace * climb_rate(done);
		climb_pose(done, pose);
		press(done);
		hold_on(pose);
		if (done >= climb_lasts()) {
			Vector3 feet[2] = { pose.foot(0), pose.foot(1) };
			gait.stand_at(Vector3(pose[ROOT_X], pose[ROOT_Y], pose[ROOT_Z]), ledge.heading, feet);
			asked.heading = ledge.heading;
			enter(ON_FEET, 0.6);
			on_feet(p_delta);
		}
		return;
	}
	if (state == LOWERS) {
		done = MAX(0.0, done - p_delta * pace * climb_rate(done));
		climb_pose(done, pose);
		press(done);
		hold_on(pose);
		if (done <= 0.0) {
			hang_time = 0.6;
			shuffle = -1.0;
			enter(HANGS, 0.4);
			hang(p_delta);
		}
		return;
	}
	hang_time += p_delta;
	if (shuffle < 0.0 && Math::abs(sideways) > 0.2 && hang_time > 0.5 && Math::abs(along + SHUFFLE_BY * SIGN(sideways)) < ledge.half - 0.36) {
		shuffle = 0.0;
		shuffle_from = along;
		shuffle_by = SHUFFLE_BY * SIGN(sideways);
	}
	double reaches[2] = {}, lifts[2] = {}, moves = 0.0;
	if (shuffle >= 0.0) { // the hand on that side goes first, then the body, and the other hand after it; the feet the other way round
		shuffle = MIN(1.0, shuffle + p_delta * pace / SHUFFLE_TIME);
		const int near_side = shuffle_by > 0.0 ? 0 : 1;
		const auto part = [&](double p_from, double p_to) { return CLAMP((shuffle - p_from) / (p_to - p_from), 0.0, 1.0); };
		const double hands[2] = { part(0.0, 0.42), part(0.52, 0.94) }, steps[2] = { part(0.22, 0.60), part(0.62, 1.0) };
		for (int i = 0; i < 2; i++) {
			const int side = i == 0 ? near_side : 1 - near_side;
			hold[side] = shuffle_from + shuffle_by * eased(hands[i]);
			reaches[side] = Math::sin(Math_PI * hands[i]);
			wall_foot[side] = shuffle_from + shuffle_by * eased(steps[i]);
			lifts[side] = Math::sin(Math_PI * steps[i]);
		}
		along = shuffle_from + shuffle_by * eased(shuffle);
		moves = Math::sin(Math_PI * shuffle) * SIGN(shuffle_by);
		shuffle = shuffle >= 1.0 ? -1.0 : shuffle;
	}
	climb_pose(0.0, pose);
	press(0.0);
	const double free = braced ? 0.35 : 1.0; // (on his feet he swings little)
	const double settles = free * Math::exp(-2.6 * hang_time), swings = settles * Math::sin(hang_time * 6.2) * (braced ? -1.0 : 1.0), breath = Math::sin(hang_time * Math_TAU / 3.4), sway = 0.6 * Math::sin(hang_time * (1.1 + 0.15 * vary(hangs, 60)) + 3.0 * vary(hangs, 61)) + 0.5 * Math::sin(hang_time * (0.63 + 0.1 * vary(hangs, 62)) + 3.0 * vary(hangs, 63));
	const Transform3D frame = ledge_frame();
	const Vector3 off = frame.basis.xform(Vector3(0.010 * sway + 0.02 * moves, -0.075 * Math::abs(swings) - 0.035 * settles + 0.006 * breath - 0.012 * Math::abs(moves), 0.05 * swings));
	pose[ROOT_X] += off.x;
	pose[ROOT_Y] += off.y;
	pose[ROOT_Z] += off.z;
	pose[PELVIS_ROLL] += 2.0 * sway + 5.0 * moves;
	pose[CHEST_ROLL] += -0.8 * sway - 3.0 * moves;
	pose[PELVIS_PITCH] += -9.0 * swings;
	pose[CHEST_PITCH] += -1.0 * breath + 4.0 * swings;
	pose[HEAD_YAW] += 24.0 * CLAMP(sideways + moves, -1.0, 1.0) + 8.0 * Math::sin(hang_time * 0.7 + 3.0 * vary(hangs, 64)) * Math::sin(hang_time * 0.31);
	for (int side = 0; side < 2; side++) {
		pose.set_hand(side, pose.hand(side) + Vector3(0.0, 0.045 * reaches[side], 0.0));
		pose[CURL + side] -= 16.0 * reaches[side];
		const double kick = settles * Math::sin(hang_time * 5.0 + side * 0.8);
		pose.set_foot(side, pose.foot(side) + frame.basis.xform(Vector3(0.0, 0.035 * lifts[side], -0.055 * lifts[side] - (braced ? 0.0 : 0.10 * Math::abs(kick)))));
		presses[side] = presses[side] && lifts[side] <= 1e-6 && hang_time > 0.3;
	}
	hold_on(pose);
}

// The body comes to the hands that hold, or they would slip off the edge.
void MoveModifier::hold_on(MovePose &r_pose, double p_share) const {
	for (int again = 0; again < 3; again++) {
		for (int side = 0; side < 2; side++) {
			const double held = r_pose[HAND_ON + side];
			const Vector3 way = r_pose.hand(side) - r_pose.body().xform(rig.shoulder_at(r_pose, side));
			const double off = (way.length() - rig.arm() * 0.975) * Math::pow(held, 8.0) * p_share; // (a hand that lets go does not hold him down)
			if (off > 0.0) {
				const Vector3 by = way.normalized() * off;
				r_pose[ROOT_X] += by.x;
				r_pose[ROOT_Y] += by.y;
				r_pose[ROOT_Z] += by.z;
			}
		}
	}
}

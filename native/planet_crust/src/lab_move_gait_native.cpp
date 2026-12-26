#include "lab_move_gait_native.h"

#include <iterator>

using namespace godot;

namespace {
constexpr double GRAVITY = 9.81;
constexpr double TOE = 0.258, HEEL = 0.090; // m of the shoe ahead of its ankle and behind it
constexpr double PEELS = 0.10; // of a cycle the heel comes up before the first foot goes
constexpr double STEP_UP = 0.45; // m he takes with a step

double eased(double p_t) {
	const double t = CLAMP(p_t, 0.0, 1.0);
	return t * t * t * (10.0 - 15.0 * t + 6.0 * t * t);
}

double between(double p_low, double p_high, double p_at) {
	const double t = CLAMP((p_at - p_low) / (p_high - p_low), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

double random_at(int p_channel, int p_index) { // -1..1
	uint32_t h = 7u * 374761393u + (uint32_t)p_channel * 668265263u + (uint32_t)p_index * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h = (h ^ (h >> 16)) * 2654435761u;
	h ^= h >> 15;
	return h / 2147483647.5 - 1.0;
}

Basis facing(double p_heading) { // the body looks along its own z, he sets off along -z of the world
	return Basis(Vector3(0, 1, 0), Math_PI + p_heading);
}

double turn_between(double p_from, double p_to) {
	return Math::fposmod(p_to - p_from + Math_PI, Math_TAU) - Math_PI;
}

// The foot of a run, degrees: 0..1 of its stand, then 1..2 of its way through the air.
constexpr MoveKey JOG_PITCH[] = { { 0.0, 5.0 }, { 0.14, 0.0 }, { 0.5, -5.0 }, { 0.75, -21.0 }, { 1.0, -44.0 }, { 1.12, -66.0 }, { 1.27, -78.0 }, { 1.45, -52.0 }, { 1.68, -14.0 }, { 1.88, 6.0 } };
constexpr MoveKey SPRINT_PITCH[] = { { 0.0, -5.0 }, { 0.14, -7.0 }, { 0.5, -15.0 }, { 0.75, -31.0 }, { 1.0, -52.0 }, { 1.13, -78.0 }, { 1.3, -94.0 }, { 1.5, -80.0 }, { 1.7, -22.0 }, { 1.88, -1.0 } };
// The leg of a run through the air, 0 as it leaves the ground, 1 as it lands (a key before and one after, for how fast it comes and goes): the thigh from straight down, + ahead; how far the knee is bent;
// how far the foot points on from the shin. After side photographs of joggers and measured strides: as the other foot lands it is still far behind him with the heel up at the knee, and only then comes through.
constexpr MoveKey JOG_THIGH[] = { { -0.12, 6.0 }, { 0.00, -13.0 }, { 0.12, -23.0 }, { 0.27, -18.0 }, { 0.42, 5.0 }, { 0.56, 26.0 }, { 0.69, 36.0 }, { 0.80, 37.0 }, { 0.90, 34.0 }, { 1.00, 30.0 }, { 1.10, 19.0 } };
constexpr MoveKey JOG_KNEE[] = { { -0.12, 42.0 }, { 0.00, 36.0 }, { 0.12, 52.0 }, { 0.27, 88.0 }, { 0.42, 106.0 }, { 0.56, 95.0 }, { 0.69, 64.0 }, { 0.80, 39.0 }, { 0.90, 28.0 }, { 1.00, 28.0 }, { 1.10, 42.0 } };
constexpr MoveKey SPRINT_THIGH[] = { { -0.12, 10.0 }, { 0.00, -8.0 }, { 0.12, -18.0 }, { 0.27, -11.0 }, { 0.42, 14.0 }, { 0.56, 40.0 }, { 0.69, 55.0 }, { 0.80, 54.0 }, { 0.90, 45.0 }, { 1.00, 34.0 }, { 1.10, 18.0 } };
constexpr MoveKey SPRINT_KNEE[] = { { -0.12, 48.0 }, { 0.00, 42.0 }, { 0.12, 58.0 }, { 0.27, 94.0 }, { 0.42, 120.0 }, { 0.56, 110.0 }, { 0.69, 82.0 }, { 0.80, 56.0 }, { 0.90, 39.0 }, { 1.00, 34.0 }, { 1.10, 44.0 } };
constexpr MoveKey POINTS[] = { { -0.12, -6.0 }, { 0.0, 4.0 }, { 0.13, 18.0 }, { 0.29, 24.0 }, { 0.43, 18.0 }, { 0.6, 6.0 }, { 0.78, -4.0 }, { 1.0, -4.0 }, { 1.1, 0.0 } };
enum Channel { SHIFT, IDLE_YAW, IDLE_HEAD, IDLE_HEAD_PITCH, IDLE_ARM, CHEST_SIZE = 6, LEAN, TURN, HEAD_TURN, HEAD_TILT, ARM_SIZE, ARM_CENTRE = 13, ELBOW_SIZE = 15, HANDS = 17, STEP_LONG = 20, STEP_WIDE = 22, STEP_YAW = 24, STEP_HIGH = 26, BOUNCE = 28, CHEST_TILT, FIRST = 30, ARM_TIME = 70, ARM_WIDE = 72, ARM_CROSS = 74, ARM_LAG = 76, WRIST_LOOSE = 78 };
} // namespace

// --- the ground ---

double MoveWorld::height(double p_x, double p_z, double p_under) const {
	double top = 0.0;
	for (const Block &block : blocks) {
		if (p_x > block.low.x && p_x < block.high.x && p_z > block.low.z && p_z < block.high.z && block.high.y <= p_under) {
			top = MAX(top, (double)block.high.y);
		}
	}
	return top;
}

Vector3 MoveWorld::foothold(const Vector3 &p_ankle, const Vector3 &p_ahead, double p_under) const {
	const auto at = [&](double p_off) {
		const Vector3 there = p_ankle + p_ahead * p_off;
		return height(there.x, there.z, p_under);
	};
	Vector3 best = p_ankle;
	for (int i = 0; i <= 60; i++) {
		for (double way : { 1.0, -1.0 }) {
			const double off = way * i * 0.005, own = at(off);
			if (at(off + TOE + 0.02) <= own && at(off - HEEL - 0.02) <= own && at(off + 0.16) == own && at(off) == own) { // (longer than a tread: it may stick out over the free side, never into the next one)
				best = p_ankle + p_ahead * off;
				best.y = own;
				return best;
			}
		}
	}
	best.y = at(0.0);
	return best;
}

bool MoveWorld::stepped(const Vector3 &p_from, const Vector3 &p_way, double p_under) const {
	const double own = height(p_from.x, p_from.z, p_under);
	for (int i = 1; i <= 6; i++) {
		const Vector3 there = p_from + p_way * (i / 6.0);
		const double off = Math::abs(height(there.x, there.z, p_under) - own);
		if (off > 0.02) {
			return off < STEP_UP;
		}
	}
	return false;
}

double MoveWorld::wall(const Block &p_block, const Vector3 &p_at, Vector3 &r_way) const {
	if (p_block.high.y < p_at.y + WALL || p_block.low.y > p_at.y + OVERHEAD) {
		return INFINITY;
	}
	const Vector3 near(CLAMP(p_at.x, p_block.low.x, p_block.high.x), 0.0, CLAMP(p_at.z, p_block.low.z, p_block.high.z)), off = near - Vector3(p_at.x, 0.0, p_at.z);
	const double size = off.length();
	if (size > 1e-4) {
		r_way = off / size;
		return size;
	}
	double least = INFINITY; // (inside: out by the nearest side)
	const double depth[4] = { p_at.x - p_block.low.x, p_block.high.x - p_at.x, p_at.z - p_block.low.z, p_block.high.z - p_at.z };
	const Vector3 in[4] = { Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 0, -1) };
	for (int i = 0; i < 4; i++) {
		if (depth[i] < least) {
			least = depth[i];
			r_way = in[i];
		}
	}
	return -least;
}

// --- the figures of a speed ---

struct MoveGait::Figures {
	double rate, duty; // cycles a second; of a cycle a foot stands
	double width, back; // of the idle's; m the middle of a step is behind the hips
	double low, bob; // m the hips are lower, and go up and down
	double turn, tilt, sway; // of the pelvis: degrees, m
	double chest, lean; // degrees
	double arm, centre, elbow, elbow_swing, out, in, curl; // degrees; the elbow's swing 0..1
	double lift, kick; // m the foot goes up in a walk and in a run
	double run, stir; // 0..1: how much of a run it is, and how far from standing
};

MoveGait::Figures MoveGait::figures(double p_speed) {
	//                       rate  duty  width  back   low    bob    turn tilt sway   chest lean  arm   cent  elbow swing out  in   curl  lift  kick
	static constexpr double ROWS[][21] = {
		{ /* stands */ 0.00, 0.95, 0.64, 1.00, 0.000, -0.022, 0.000, 0.0, 0.0, 0.000, 0.0, 0.0, 0.0, 1.0, 11.0, 0.30, 3.0, 4.0, 20.0, 0.075, 0.0 },
		{ /* strolls */ 0.50, 0.62, 0.64, 0.85, 0.050, -0.010, 0.018, 3.0, 1.6, 0.024, 3.0, 1.0, 9.0, 0.0, 13.0, 0.40, 3.0, 4.0, 19.0, 0.090, 0.0 },
		{ /* walks */ 1.05, 0.83, 0.60, 0.70, 0.085, 0.004, 0.030, 5.0, 2.5, 0.022, 6.0, 2.5, 17.0, -2.0, 16.0, 0.45, 3.0, 5.0, 19.0, 0.110, 0.0 },
		{ /* hurries */ 1.85, 1.08, 0.56, 0.55, 0.085, 0.022, 0.036, 7.0, 3.0, 0.018, 8.0, 4.0, 25.0, -3.0, 34.0, 0.40, 4.0, 9.0, 26.0, 0.130, 0.04 },
		{ /* jogs */ 3.00, 1.32, 0.31, 0.30, 0.130, 0.005, 0.060, 8.0, 4.0, 0.012, 15.0, 15.0, 36.0, -20.0, 92.0, 0.10, 10.0, 15.0, 52.0, 0.045, 0.20 },
		{ /* runs */ 4.50, 1.50, 0.265, 0.24, 0.108, 0.026, 0.055, 9.0, 4.5, 0.010, 16.0, 17.0, 41.0, -19.0, 93.0, 0.10, 9.0, 15.0, 52.0, 0.050, 0.27 },
		{ /* sprints */ 6.00, 1.74, 0.225, 0.18, 0.090, 0.045, 0.042, 10.0, 5.0, 0.006, 16.0, 20.0, 47.0, -15.0, 94.0, 0.10, 8.0, 14.0, 42.0, 0.050, 0.34 },
		{ /* all out */ 8.00, 2.05, 0.205, 0.14, 0.085, 0.050, 0.034, 11.0, 5.0, 0.005, 18.0, 24.0, 54.0, -5.0, 98.0, 0.22, 8.0, 14.0, 36.0, 0.050, 0.40 },
	};
	constexpr int COUNT = (int)std::size(ROWS);
	MoveKey keys[COUNT];
	double got[20];
	for (int i = 0; i < 20; i++) {
		for (int row = 0; row < COUNT; row++) {
			keys[row] = { ROWS[row][0], ROWS[row][i + 1] };
		}
		got[i] = move_curve(keys, p_speed);
	}
	Figures out;
	out.rate = got[0], out.duty = got[1], out.width = got[2], out.back = got[3], out.low = got[4], out.bob = got[5], out.turn = got[6], out.tilt = got[7], out.sway = got[8], out.chest = got[9], out.lean = got[10];
	out.arm = got[11], out.centre = got[12], out.elbow = got[13], out.elbow_swing = got[14], out.out = got[15], out.in = got[16], out.curl = got[17], out.lift = got[18], out.kick = got[19];
	out.run = between(1.85, 2.9, p_speed);
	out.stir = between(0.0, 0.7, p_speed);
	return out;
}

double MoveGait::noise(int p_channel, double p_at) const {
	const double at = p_at + p_channel * 0.37;
	const int cell = (int)Math::floor(at);
	return Math::cubic_interpolate(random_at(p_channel, cell), random_at(p_channel, cell + 1), random_at(p_channel, cell - 1), random_at(p_channel, cell + 2), at - cell) * tuning->variety;
}

double MoveGait::by_step(int p_channel, int p_step) const {
	return random_at(p_channel, p_step) * tuning->variety;
}

// --- the body's way ---

void MoveGait::drive(Body &r_body, double p_delta) const {
	const double fast = Vector2(r_body.speed.x, r_body.speed.z).length();
	const double most = MIN(Math::deg_to_rad(tuning->turn_rate) * (1.0 + 0.4 * between(0.3, 2.0, fast)), 1.1 * tuning->push / MAX(0.5, fast));
	const double turn = CLAMP(turn_between(r_body.heading, asked.heading) * 4.0, -most, most);
	r_body.turning += (turn - r_body.turning) * MIN(1.0, 9.0 * p_delta);
	r_body.heading += r_body.turning * p_delta;
	r_body.speed = r_body.speed.rotated(Vector3(0, 1, 0), r_body.turning * p_delta * between(0.4, 1.6, fast));
	const double sharp = between(0.6, 2.2, Math::abs(turn_between(r_body.heading, asked.heading))) * between(1.2, 3.0, fast); // (he slows down for it)
	const Vector3 wanted = facing(r_body.heading).xform(Vector3(asked.left, 0.0, asked.ahead * (1.0 - 0.5 * sharp)));
	Vector3 push = (wanted - r_body.speed) * (3.2 + (wanted.length_squared() < 0.01 ? 1.6 * between(1.1, 0.4, fast) : 0.0)); // (the last of it goes sooner)
	const bool brakes = push.dot(r_body.speed) < 0.0;
	push = push.limit_length(tuning->push * (1.0 + 0.25 * between(1.5, 4.0, fast)) * (brakes ? 1.0 - 0.15 * between(1.2, 2.4, fast) : 1.0)); // (from a run it takes him two or three steps)
	r_body.push += (push - r_body.push) * MIN(1.0, 13.0 * p_delta);
	const Vector3 before = r_body.speed;
	r_body.speed += r_body.push * p_delta;
	for (const MoveWorld::Block &block : world->blocks) { // (before a wall he brakes; along it he goes on)
		Vector3 way;
		const double off = world->wall(block, r_body.at, way) - MoveWorld::BODY, over = r_body.speed.dot(way) - (off > 0.0 ? MIN(Math::sqrt(10.0 * off), 6.0 * off) : MAX(-1.5, 6.0 * off));
		if (off < 3.0 && over > 0.0) {
			r_body.speed -= way * over;
			r_body.push -= way * MAX(0.0, (double)r_body.push.dot(way));
		}
	}
	r_body.gains = (r_body.speed - before) / p_delta;
	r_body.at += r_body.speed * p_delta;
}

MoveGait::Body MoveGait::ahead_of(double p_seconds) const {
	Body then = body;
	const int steps = MAX(1, (int)Math::ceil(p_seconds * 60.0 - 1e-6));
	for (int i = 0; i < steps; i++) {
		drive(then, p_seconds / steps);
	}
	return then;
}

// --- the feet ---

// Neither his toes nor the side of his shoe go into a wall.
Vector3 MoveGait::off_walls(const Vector3 &p_ankle, const Vector3 &p_front, double p_free) const {
	Vector3 at = p_ankle;
	for (const MoveWorld::Block &block : world->blocks) {
		Vector3 to;
		const double room = world->wall(block, Vector3(at.x, body.at.y, at.z), to) - 0.046 - p_free - (TOE - 0.046) * MAX(0.0, (double)p_front.dot(to));
		if (room < 0.0) {
			at += to * room;
		}
	}
	return at;
}

Vector3 MoveGait::place(int p_side, const Body &p_then, double p_speed, bool *r_nothing) const {
	const Figures there = figures(p_speed);
	const Basis way = facing(p_then.heading);
	const Vector3 own = way.xform_inv(p_then.speed), push = way.xform_inv(p_then.push);
	const double out = p_side == 0 ? 1.0 : -1.0, low = crouch.at, share = between(0.0, 0.8, Math::abs((double)own.z));
	Vector3 off = rig->neutral[p_side];
	off.x *= (there.width + 0.35 * low) * tuning->width;
	off.x += out * MIN(0.5, 0.22 * Math::abs((double)own.x) * between(0.1, 0.4, Math::abs((double)own.x))); // (aside, or the feet would cross)
	off.z -= there.back * (own.z < 0.0 ? -0.6 : 1.0) * share;
	off.z += (push.z > 0.0 ? -0.045 : -Math::lerp(0.028, 0.055, between(0.6, 2.0, speed()))) * CLAMP((double)push.z, -5.0, 5.0); // (braking, they land further ahead; as he sets off, under him)
	off.z += out * (1.0 - share) * (0.012 + 0.10 * low); // (he stands with one a little ahead)
	const int step = feet[p_side].steps;
	off += Vector3(by_step(STEP_WIDE + p_side, step) * 0.010, 0.0, by_step(STEP_LONG + p_side, step) * 0.018 + out * 0.010 * tuning->uneven) * share;
	Vector3 at = p_then.at + way.xform(Vector3(off.x, 0.0, off.z));
	at = off_walls(at, way.get_column(2), 0.024);
	const double under = body.at.y + STEP_UP;
	const Vector3 ahead = facing(p_then.heading).get_column(2);
	const double height = world->height(at.x, at.z, under);
	at = !world->blocks.empty() ? world->foothold(at, ahead, under) : Vector3(at.x, height, at.z);
	const bool nothing = at.y < body.at.y - STEP_UP; // (over an edge: it goes out at the height he is, and he falls)
	at.y = (nothing ? (double)body.at.y : (double)at.y) + rig->neutral[p_side].y;
	if (r_nothing != nullptr) {
		*r_nothing = nothing;
	}
	return at;
}

bool MoveGait::should_step(int p_side, bool p_begun) const {
	if (Math::abs(asked.ahead) + Math::abs(asked.left) > 0.05 || feet[p_side].over_nothing) {
		return true;
	}
	const Body then = ahead_of(1.2);
	if (Vector2(body.speed.x, body.speed.z).length() > 0.35) {
		return true;
	}
	const Foot &foot = feet[p_side];
	const Vector3 off = place(p_side, then, 0.0) - foot.plant;
	const double apart = Vector2(off.x, off.z).length(), turn = Math::abs(Math::rad_to_deg(turn_between(foot.yaw, asked.heading)));
	return p_begun ? apart > 0.065 || turn > 6.0 : apart > 0.085 || turn > 24.0;
}

void MoveGait::step_feet(const Figures &p_now, double p_delta) {
	duty = p_now.duty;
	const Body soon = ahead_of(0.18);
	const Figures next = figures(MAX(speed(), (double)Vector2(soon.speed.x, soon.speed.z).length()));
	const double aside = Math::abs((double)facing(body.heading).xform_inv(body.speed).x);
	rate = next.rate * (1.0 + 0.95 * between(0.1, 0.6, aside) * (1.0 - p_now.run)) * (1.0 + 0.30 * between(0.1, 0.6, (double)-facing(body.heading).xform_inv(body.speed).z)) * (1.0 + 0.32 * crouch.at * (1.0 - p_now.run)) * (1.0 + 0.05 * noise(LEAN + 40, cycles * 0.3) + 0.025 * tuning->uneven * Math::sin(phase * Math_TAU));
	ran = MAX(p_now.run, ran - p_delta / 1.2);
	const double brakes = between(0.8, 3.0, -body.gains.dot(body.speed) / MAX(0.2, speed())) * between(0.15, 0.6, speed()) * (1.0 - crouch.at) * ran;
	rate = Math::lerp(rate, MAX(rate, 1.55), brakes); // (braking he keeps his steps quick and makes them short, or one foot would be left far behind and pull him down)
	rate = Math::lerp(rate, MAX(0.7, speed() / (2.0 * MoveWorld::TREAD)), CLAMP(on_steps.at, 0.0, 1.0));
	double strain = 0.0;
	for (int side = 0; side < 2; side++) {
		const Vector3 off = feet[side].plant - (body.at + facing(body.heading).xform(rig->neutral[side]));
		strain = MAX(strain, feet[side].planted ? Vector2(off.x, off.z).length() / (0.50 * rig->reach(side)) : 0.0);
	}
	hurry.go(between(0.85, 1.6, strain) * between(0.1, 0.6, soon.speed.length()), 12.0, p_delta); // (a foot left far behind)
	rate *= 1.0 + 2.2 * hurry.at;
	if (resting) {
		int first = -1;
		if (should_step(0, false) || should_step(1, false)) {
			const double turn = turn_between(body.heading, asked.heading);
			first = Math::abs(turn) > 0.3 ? (turn > 0.0 ? 0 : 1) : Math::abs(asked.left) > Math::abs(asked.ahead) ? (asked.left > 0.0 ? 0 : 1) : random_at(FIRST, starts) < 0.2 ? 0 : 1;
			starts++;
		}
		if (first < 0) {
			return;
		}
		resting = false;
		phase = Math::fposmod(duty - PEELS + first * 0.5, 1.0);
		for (int side = 0; side < 2; side++) {
			feet[side].cycle = Math::fposmod(phase - side * 0.5, 1.0);
			feet[side].skips = false;
		}
	}
	phase = Math::fposmod(phase + rate * p_delta, 1.0);
	cycles += rate * p_delta;
	for (int side = 0; side < 2; side++) {
		Foot &foot = feet[side];
		const double before = foot.cycle;
		foot.cycle = Math::fposmod(phase - side * 0.5, 1.0);
		if (foot.cycle < before - 0.5) { // it lands
			foot.skips = false;
			if (!foot.planted) {
				foot.planted = true;
				foot.plant = foot.to;
				foot.yaw = foot.yaw_to;
				foot.steps++;
			}
		}
		const Vector3 behind = facing(body.heading).xform_inv(foot.plant - body.at);
		const bool late = foot.cycle > 0.5 * duty && speed() > 0.3 && (feet[1 - side].planted || (p_now.run > 0.0 && body.gains.dot(body.speed) < 0.0)) && Vector2(behind.x, behind.z).length() > (feet[1 - side].planted ? 0.60 : 0.66) * rig->reach(side); // (he slows down and it is far behind him already; braking from a run he is in the air then)
		if (foot.planted && !foot.skips && (foot.cycle >= duty || late)) {
			if (should_step(side, true)) {
				foot.planted = false;
				foot.chosen = false;
				foot.left_at = foot.cycle >= duty ? MAX(duty, MIN(before, foot.cycle)) : MIN(before, foot.cycle); // (within this frame, or it would halt for one)
				foot.stood = MIN(1.0, foot.left_at / duty);
				foot.runs.set(p_now.run);
				foot.from = foot.plant;
				foot.left_from = Transform3D(facing(body.heading), body.at - body.speed * ((foot.cycle - foot.left_at) / rate)).affine_inverse().xform(foot.plant); // (it left within this frame)
				foot.yaw_from = foot.yaw;
			} else {
				foot.skips = true;
			}
		}
		if (!foot.planted) {
			const double left = (1.0 - foot.cycle) / rate;
			// Where the body will be by then; the last moment it goes where it was going, and on stairs it keeps to the tread it set out for.
			if (!foot.chosen || (left > 0.09 && (on_steps.at < 0.3 || through(foot) < 0.3))) {
				const Body then = ahead_of(left + 0.5 * duty / rate);
				foot.goal = place(side, then, Vector2(then.speed.x, then.speed.z).length(), &foot.over_nothing);
				foot.yaw_goal = foot.yaw + turn_between(foot.yaw, then.heading);
			}
			if (!foot.chosen) {
				foot.chosen = true;
				foot.to = foot.goal;
				foot.yaw_to = foot.yaw_goal;
				foot.to_way = Vector3();
				foot.yaw_way = 0.0;
			}
			const double by = MAX(left, 0.05); // (the smoothest way to be there, at rest, in that time)
			foot.to_way += ((foot.goal - foot.to) * (6.0 / (by * by)) - foot.to_way * (4.0 / by)) * p_delta;
			foot.to += foot.to_way * p_delta;
			foot.yaw_way += ((foot.yaw_goal - foot.yaw_to) * (6.0 / (by * by)) - foot.yaw_way * (4.0 / by)) * p_delta;
			foot.yaw_to += foot.yaw_way * p_delta;
			foot.climb = foot.to.y - foot.from.y;
		}
	}
	for (Foot &foot : feet) {
		foot.steep.go(resting ? 0.0 : CLAMP(foot.climb / MoveWorld::RISE, -1.0, 1.0), 13.0, p_delta);
		foot.rolls.go(resting || foot.skips ? 0.0 : 1.0, 16.0, p_delta);
		foot.runs.go(p_now.run, 8.0, p_delta);
	}
	if (speed() < 0.12 && feet[0].planted && feet[1].planted && !should_step(0, true) && !should_step(1, true)) {
		resting = true;
	}
}

void MoveGait::pose_feet(const Figures &p_now, MovePose &r_pose) const {
	const Vector3 own = facing(body.heading).xform_inv(body.speed);
	const double stir = p_now.stir, along_way = stir * CLAMP(own.z / MAX(0.2, speed()), -1.0, 1.0);
	for (int side = 0; side < 2; side++) {
		const Foot &foot = feet[side];
		const double out = side == 0 ? 1.0 : -1.0, stand = CLAMP(foot.cycle / duty, 0.0, 1.0), t = foot.planted ? 0.0 : through(foot);
		const double rolls = foot.rolls.at;
		const double steep = CLAMP(foot.steep.at, -1.0, 1.0), flat = 1.0 - Math::abs(steep);
		// how far the foot is off flat
		const double low = crouch.at * (1.0 - p_now.run), heel_up = (side == 1 ? 24.0 : 3.0) * low * (1.0 - stir); // (crouched, the foot behind stands on its ball)
		const auto off_flat = [&](double t) {
			const double walks = foot.planted ? 0.4 + 0.6 * stand : Math::fposmod(Math::lerp(0.4 + 0.6 * foot.stood, 1.4, t), 1.0), runs = foot.planted ? stand : Math::lerp(foot.stood, 2.0, t);
			const double walk_pitch = WalkStyle::roll_curve(walks) * MAX(0.0, along_way) + WalkStyle::roll_curve(foot.planted ? 1.0 - 0.6 * stand : 0.4 - 0.4 * t) * 0.6 * MAX(0.0, -along_way);
			const double fast = between(3.0, 6.0, speed());
			const double run_pitch = Math::lerp(move_curve(JOG_PITCH, (int)std::size(JOG_PITCH), runs, 2.0), move_curve(SPRINT_PITCH, (int)std::size(SPRINT_PITCH), runs, 2.0), fast);
			double pitch = Math::lerp(walk_pitch, run_pitch, p_now.run) * Math::lerp(0.45, 1.0, flat);
			{ // (aside or on the spot it only peels off; down a stair it comes on its toes)
				const double peel = foot.planted ? -16.0 * between(0.82, 1.0, stand) : -16.0 * (1.0 - between(0.0, 0.7, t)), plain = 1.0 - Math::abs(along_way);
				pitch += peel * plain;
				const double toes_first = foot.planted ? 1.0 - between(0.0, 0.18, stand) : between(0.35, 1.0, t);
				pitch += -20.0 * MAX(0.0, -steep) * toes_first;
			}
			return pitch * rolls * (1.0 - 0.35 * low) - heel_up;
		};
		double pitch = off_flat(t);
		double toes = MAX(0.0, -pitch) * (foot.planted ? 1.0 : 1.0 - 0.6 * eased(MIN(1.0, 2.0 * t)));
		// where it is
		Vector3 at = foot.plant;
		double yaw = foot.yaw;
		if (!foot.planted) {
			const double gone = duty / (1.0 - duty); // (of a run: from behind the hips to ahead of them, still quick as it lands)
			const double walked = eased(Math::lerp(t, (t - 0.12) / 0.88, MAX(0.0, steep))), ran = CLAMP((t + gone * (3.0 * t * t - 2.0 * t * t * t) - 0.35 * t * (1.0 - t) * (1.0 - t) + 0.78 * t * t * (1.0 - t)) / (1.0 + gone), 0.0, 1.0);
			const double along = Math::lerp(walked, ran, p_now.run);
			at = foot.from.lerp(foot.to, along);
			const double turn = foot.yaw_to - foot.yaw_from;
			at -= Vector3(0, 1, 0).cross(foot.to - foot.from) * (0.5 * turn * along * (1.0 - along));
			yaw = foot.yaw_from + turn * along;
			// up: a little in a walk, the heel to the seat and the knee up in a run; over a riser first up and then ahead, off a tread the other way round
			const double middle = 4.0 * t * (1.0 - t), size = Vector2(foot.to.x - foot.from.x, foot.to.z - foot.from.z).length();
			const double high = between(0.15, 0.28, p_now.kick), rises = Math::lerp(2.7, 2.2, high), falls = Math::lerp(4.8, 2.7, high), top = rises / (rises + falls); // (a jog: the heel comes up behind and is down again as the knee comes ahead)
			const double bump = Math::pow(t, rises) * Math::pow(1.0 - t, falls) / (Math::pow(top, rises) * Math::pow(1.0 - top, falls));
			const double low_lift = p_now.lift * (0.35 + 0.65 * between(0.0, 0.6, size)) * (0.55 + 0.25 * crouch.at) * middle * middle * (1.0 + 0.3 * by_step(STEP_HIGH + side, foot.steps));
			at.y += Math::lerp(low_lift, p_now.lift * middle * middle, p_now.run) * tuning->knees + p_now.kick * bump * tuning->knees * (1.0 + 0.14 * by_step(STEP_HIGH + side, foot.steps)) * (1.0 - 0.6 * Math::abs(steep));
			if (foot.climb != 0.0) {
				const double flat_y = Math::lerp(foot.from.y, foot.to.y, along), sooner = foot.climb > 0.0 ? eased(t / 0.62) : eased((t - 0.25) / 0.75);
				at.y += foot.from.y + foot.climb * sooner - flat_y + (foot.climb > 0.0 ? 0.075 : 0.045) * middle * middle;
			}
		}
		const double toe_out = Math::lerp(7.0 + 2.5 * out * tuning->uneven, 3.0, p_now.run) + 8.0 * low + 3.0 * by_step(STEP_YAW + side, foot.steps) * stir * 0.5;
		const double own_yaw = Math::rad_to_deg(turn_between(body.heading, yaw)) + out * toe_out;
		const double heel = between(-3.0, 3.0, pitch);
		at += facing(body.heading).xform(rig->rolled(side, own_yaw, pitch, heel));
		if (!foot.planted) { // (the toes keep off the ground as the foot goes by)
			at.y += 0.075 * Math::sin(Math::deg_to_rad(MAX(0.0, -pitch - toes)));
		}
		const double as_leg = foot.planted ? 0.0 : CLAMP(foot.runs.at, 0.0, 1.0) * MAX(0.0, along_way) * flat * rolls;
		if (as_leg > 0.0) { // (a run: the thigh and the knee say where the foot is; from where it left the ground, and to where it lands)
			const double fast = between(3.6, 6.0, speed()), size = rig->reach(side), high = 1.0 + 0.05 * by_step(STEP_HIGH + side, foot.steps);
			const Transform3D here(facing(body.heading), body.at);
			const Vector3 hip = rig->hip(r_pose, side);
			const auto leg = [&](double p_at, double &r_pitch) {
				const double thigh = Math::lerp(move_curve(JOG_THIGH, p_at), move_curve(SPRINT_THIGH, p_at), fast), bent = Math::lerp(move_curve(JOG_KNEE, p_at), move_curve(SPRINT_KNEE, p_at), fast);
				const double knee = 30.0 + (bent - 30.0) * (bent > 30.0 ? tuning->knees * high : 1.0), a = Math::deg_to_rad(thigh), b = Math::deg_to_rad(thigh - knee);
				r_pitch = thigh - knee - move_curve(POINTS, p_at);
				return Vector2(hip.z + (Math::sin(a) + Math::sin(b)) * 0.5 * size, hip.y - (Math::cos(a) + Math::cos(b)) * 0.5 * size); // (ahead, up)
			};
			const auto stands = [&](const Vector3 &p_flat, double p_pitch) {
				const Vector3 roll = rig->rolled(side, own_yaw, p_pitch, between(-3.0, 3.0, p_pitch));
				return Vector2(p_flat.z + roll.z, p_flat.y + roll.y);
			};
			const Body then = ahead_of((1.0 - foot.cycle) / rate);
			const double left_pitch = off_flat(0.0), lands_pitch = off_flat(1.0), leaves = 1.0 - eased(t / 0.55), lands = eased((t - 0.4) / 0.6);
			double pitch_now, pitch_first, pitch_last;
			const Vector2 now = leg(t, pitch_now), first = leg(0.0, pitch_first), last = leg(1.0, pitch_last);
			const Vector2 place = now + (stands(foot.left_from, left_pitch) - first) * leaves + (stands(facing(then.heading).xform_inv(foot.to - then.at), lands_pitch) - last) * lands;
			Vector3 own_at = here.affine_inverse().xform(at);
			own_at.z = place.x, own_at.y = place.y;
			at = at.lerp(here.xform(own_at), as_leg);
			pitch = Math::lerp(pitch, pitch_now + (left_pitch - pitch_first) * leaves + (lands_pitch - pitch_last) * lands, as_leg);
			toes = Math::lerp(toes, MAX(0.0, -left_pitch) * (1.0 - eased(t / 0.35)), as_leg);
			const double least = MIN(foot.from.y, foot.to.y) + rig->rolled(side, own_yaw, pitch, between(-3.0, 3.0, pitch)).y + 0.075 * Math::sin(Math::deg_to_rad(CLAMP(-pitch - toes, 0.0, 90.0))), over = at.y - least;
			at.y = over > 0.1 ? (double)at.y : least + 0.006 * Math::log(1.0 + Math::exp(over / 0.006)); // (nor does it go into the ground)
		}
		if (!foot.planted) {
			at = off_walls(at, facing(body.heading + Math::deg_to_rad(own_yaw)).get_column(2), 0.012);
		}
		r_pose.set_foot(side, at);
		r_pose[FOOT_PITCH + side] = pitch;
		r_pose[FOOT_YAW + side] = own_yaw;
		r_pose[TOES + side] = toes;
		r_pose[KNEE_OUT + side] = 14.0 * low + 2.0;
	}
}

// --- the rest of him ---

void MoveGait::pose_body(const Figures &p_now, MovePose &r_pose) const {
	const Vector3 own = facing(body.heading).xform_inv(body.speed);
	const double stir = p_now.stir, still = 1.0 - stir, run = p_now.run, low = crouch.at, vary = stir, fore = CLAMP(own.z / MAX(0.25, speed()), -1.0, 1.0), sideways = 1.0 - Math::abs(fore) * stir;
	// The clock of the arms and the chest: the left foot is furthest ahead just before it lands, and stepping back just as it leaves.
	const double clock = own.z >= 0.0 ? phase + 0.05 + 0.03 * run : 0.55 - phase, swing = Math::cos(clock * Math_TAU), swing_now = swing * Math::abs(fore) * stir;
	const auto over = [&](double p_late) { return Math::sin((clock - p_late) * Math_TAU); }; // + while the left foot stands
	const double twice = phase * 2.0 - duty; // whole as either foot is half way through its stand
	const double give = run * tuning->bounce * Math::cos(twice * Math_TAU - 0.7); // in a run the trunk folds a little over the leg that takes him, and opens as it pushes off
	// the pelvis
	const double shift = weight.at * still * tuning->idle;
	r_pose[PELVIS_X] = p_now.sway * over(0.0) * stir + shift * 0.046 - lean_side.at * 0.010;
	const double bounce = -Math::cos(twice * Math_TAU) * Math::lerp(-1.0, 1.0, run) * 0.5 * p_now.bob * tuning->bounce * (1.0 + 0.22 * run * noise(BOUNCE, cycles * 1.3)); // (a walk is highest over the foot that stands, a run in the air)
	r_pose[PELVIS_Y] = -p_now.low - 0.03 * sideways * stir + bounce * (1.0 - 0.6 * low) - low * (tuning->crouch_depth - 0.09 * stir) - 0.004 * Math::abs(shift);
	r_pose[PELVIS_Z] = -0.055 * low + lean_ahead.at * 0.0045;
	r_pose[PELVIS_YAW] = -swing_now * p_now.turn * tuning->twist + shift * 2.0;
	r_pose[PELVIS_ROLL] = p_now.tilt * over(0.06) * (1.0 - 0.4 * low) + shift * 4.0 + lean_side.at * 0.35;
	r_pose[PELVIS_PITCH] = 0.5 * p_now.lean * run * tuning->lean * CLAMP(fore, -0.35, 1.0) + 1.2 * give + 17.0 * low + lean_ahead.at * 0.25 + 3.0 * MAX(0.0, slope.at);
	// the chest goes against it
	const double breath = Math::sin(time * Math_TAU / Math::lerp(4.2, 2.4, stir)), wide = 1.0 + 0.3 * noise(CHEST_SIZE, cycles * 0.8);
	r_pose[CHEST_YAW] = swing_now * p_now.chest * tuning->twist * wide + vary * 2.0 * noise(TURN, cycles * 0.23) - 1.5 * tuning->uneven + still * 2.2 * noise(IDLE_YAW, time * 0.11) + back.at * 0.35;
	r_pose[CHEST_ROLL] = -Math::lerp(0.4, 0.75, run) * p_now.tilt * over(Math::lerp(0.05, 0.10, run)) + 1.5 * run * noise(CHEST_TILT, cycles * 0.6) - shift * 2.6 + 0.9 * tuning->uneven + lean_side.at;
	r_pose[CHEST_PITCH] = p_now.lean * tuning->lean * CLAMP(fore, -0.35, 1.0) + 0.6 * stir * (1.0 - run) * Math::cos(twice * Math_TAU + 1.0) + 2.6 * give + 30.0 * low + lean_ahead.at + 5.0 * MAX(0.0, slope.at) - 0.5 * breath + vary * (1.0 + 1.2 * run) * noise(LEAN, cycles * 0.27) - 1.5 * MIN(0.0, slope.at);
	// the head keeps to the way he goes
	r_pose[HEAD_YAW] = back.at + r_pose[CHEST_YAW] * 0.12 + vary * 2.5 * noise(HEAD_TURN, cycles * 0.3) + still * tuning->idle * 13.0 * Math::pow(noise(IDLE_HEAD, time * 0.16), 3.0);
	r_pose[HEAD_PITCH] = 0.18 * p_now.lean * tuning->lean + 6.0 * low + lean_ahead.at * 0.2 + 9.0 * Math::abs(slope.at) + vary * 1.5 * noise(HEAD_TILT, cycles * 0.33) + still * tuning->idle * 2.5 * noise(IDLE_HEAD_PITCH, time * 0.13) - 0.7 * stir * Math::cos(twice * Math_TAU + 0.6);
	r_pose[HEAD_ROLL] = r_pose[CHEST_ROLL] * 0.25 + 1.2 * tuning->uneven;
	for (int side = 0; side < 2; side++) {
		const double out = side == 0 ? 1.0 : -1.0, habit = 1.0 - 0.18 * tuning->uneven * out * (1.0 - 0.3 * run);
		const double loose = tuning->loose * stir * Math::lerp(0.5, 1.0, run); // how little he minds his arms: no two swings alike, and the forearm and the hand come after
		const double late = 0.050 * loose * noise(ARM_TIME + side, cycles * 0.7);
		const auto ahead = [&](double p_late) { return -out * Math::cos((clock - 0.03 - late - p_late) * Math_TAU); }; // 1 as this hand is furthest ahead
		const double size = p_now.arm * tuning->arms * habit * (1.0 + 0.22 * noise(ARM_SIZE + side, cycles * 1.1) * (1.0 + 0.9 * loose)) * Math::abs(fore) * (1.0 - 0.45 * low);
		const double centre = p_now.centre + (2.0 * vary + 11.0 * loose) * noise(ARM_CENTRE + side, cycles * 0.8) + still * (1.5 * noise(IDLE_ARM + side, time * 0.17)) + 6.0 * low + lean_ahead.at * 0.5;
		r_pose[ARM_AHEAD + side] = centre + size * (ahead(0.0) + 0.12 * run * Math::cos(2.0 * (clock - 0.10) * Math_TAU)); // (a run throws the elbow back and lets it come)
		r_pose[ARM_OUT + side] = p_now.out + 11.0 * low + 5.0 * sideways * stir + 1.2 * tuning->uneven * (side == 0 ? 1.0 : 0.0) - out * lean_side.at * 0.4 + loose * (8.0 * noise(ARM_WIDE + side, cycles * 0.75) - 2.5 * ahead(0.12)) - 5.0 * run * ahead(0.03); // (an elbow goes back outside the ribs)
		r_pose[ARM_IN + side] = p_now.in + 10.0 * run * ahead(0.05) + 6.0 * low + loose * 17.0 * noise(ARM_CROSS + side, cycles * 0.9);
		r_pose[ELBOW + side] = p_now.elbow * (1.0 + p_now.elbow_swing * ahead(0.06) * stir) * (1.0 + 0.12 * noise(ELBOW_SIZE + side, cycles * 0.9)) + 20.0 * low + 4.0 * sideways * stir + run * loose * ((9.0 + 9.0 * noise(ARM_LAG + side, cycles)) * ahead(0.17) + 15.0 * noise(ARM_LAG + 10 + side, cycles * 0.85) - 7.0 * (1.0 - low) - 3.5 * give);
		const auto most = [&](int p_figure, double p_from, double p_gives) {
			double &one = r_pose[p_figure + side];
			one = one > p_from ? p_from + p_gives * (1.0 - Math::exp((p_from - one) / p_gives)) : one;
		};
		most(ELBOW, 95.0, 17.0); // (they bring the hand before the chest, not into it)
		most(ARM_IN, 24.0, 12.0);
		r_pose[WRIST + side] = 0.3 * size * over(0.12) * out * (1.0 - 0.6 * run) + loose * (7.0 * run * ahead(0.30) + 12.0 * noise(WRIST_LOOSE + side, cycles * 0.8));
		r_pose[SHOULDER_UP + side] = 0.7 * breath - (1.6 + 1.0 * loose) * give - 1.0 * tuning->uneven * (side == 0 ? 1.0 : 0.0);
		r_pose[CURL + side] = p_now.curl - 12.0 * run * loose + 5.0 * noise(HANDS + side, time * 0.2) + 6.0 * low;
		r_pose[HAND_ON + side] = 0.0;
	}
}

// A foot in the air keeps within reach of its leg, the knee a little bent, and under its hip by what a folded leg takes.
void MoveGait::fit_feet(MovePose &r_pose) const {
	for (int side = 0; side < 2; side++) {
		const Foot &foot = feet[side];
		if (!foot.planted) {
			const double t = through(foot), free = MIN(between(0.0, 0.3, t), 1.0 - between(0.6, 1.0, t));
			rig->within(r_pose, side, Math::lerp(1.0, 0.985, free), Math::lerp(0.014, 0.05, free));
			Vector3 ankle = r_pose.foot(side);
			const double most = r_pose.body().xform(rig->hip(r_pose, side)).y - 0.15, over = ankle.y - most;
			ankle.y -= over > 0.3 ? over : 0.05 * Math::log(1.0 + Math::exp(over / 0.05));
			r_pose.set_foot(side, ankle);
		}
	}
}

// No higher than the legs reach; a little before they are straight it already gives. For a foot in the air that is what it will take once it is down, and the hips are on their way there all along.
void MoveGait::fit_hips(const Figures &p_now, double p_delta, MovePose &r_pose) {
	const double gives = Math::lerp(0.004, 0.012, p_now.stir), share = Math::lerp(Math::lerp(0.996, 0.988, p_now.stir), 0.972, p_now.run);
	const auto takes = [&](int p_side, const Body &p_body, const Vector3 &p_ankle) {
		const Vector3 ankle = Transform3D(facing(p_body.heading), Vector3(p_body.at.x, support.at, p_body.at.z)).affine_inverse().xform(p_ankle), hip = rig->hip(r_pose, p_side);
		const double reach = rig->reach(p_side) * share, across = Vector2(ankle.x - hip.x, ankle.z - hip.z).length();
		const double off = hip.y - ankle.y - Math::sqrt(MAX(0.02, reach * reach - across * across));
		return off > 6.0 * gives ? off : gives * Math::log(1.0 + Math::exp(off / gives));
	};
	double over = 0.0;
	for (int side = 0; side < 2; side++) {
		Foot &foot = feet[side];
		double one = 0.0;
		if (foot.planted) {
			one = foot.gave = takes(side, body, r_pose.foot(side));
			foot.takes.set(one);
		} else {
			const double t = through(foot), down = (1.0 - foot.cycle) / rate;
			const double then = takes(side, ahead_of(down), foot.to + facing(foot.yaw_to).xform(rig->rolled(side, 0.0, Math::lerp(15.0, 0.0, p_now.run), 1.0)) * p_now.stir), now = takes(side, body, r_pose.foot(side));
			foot.takes.go(MIN(then, 0.07 + 0.09 * Math::abs(foot.steep.at)), 26.0, p_delta); // (he finds out he will land elsewhere: no jerk)
			one = foot.gave * (1.0 - eased(t / 0.6)) + eased((t - 0.15) / 0.75) * Math::lerp(foot.takes.at, now, between(0.82, 1.0, t));
		}
		over = Math::sqrt(over * over + one * one);
	}
	r_pose[PELVIS_Y] -= over;
}

void MoveGait::go(const Asked &p_asked, double p_delta, MovePose &r_pose) {
	asked = p_asked;
	time += p_delta;
	crouch.go(asked.crouch ? 1.0 : 0.0, 6.5, p_delta);
	// On stairs one tread a step: the speed goes with them.
	const Vector3 way = facing(body.heading).xform(Vector3(asked.left, 0.0, asked.ahead));
	const double under = body.at.y + STEP_UP;
	const bool treads = way.length() > 0.1 && (world->stepped(body.at, way.normalized() * 0.75, under) || world->stepped(body.at, way.normalized() * -0.3, under));
	on_steps.go(treads ? 1.0 : 0.0, 8.0, p_delta);
	if (treads) {
		const double most = 2.0 * MoveWorld::TREAD * 0.90, wants = way.length();
		if (wants > most) {
			asked.ahead *= most / wants;
			asked.left *= most / wants;
		}
	}
	drive(body, p_delta);
	if (resting) { // (what is left of the last push would slide him)
		body.speed *= MAX(0.0, 1.0 - 8.0 * p_delta);
	}
	const Vector3 own = facing(body.heading).xform_inv(body.speed), push = facing(body.heading).xform_inv(body.push);
	lean_ahead.go(CLAMP(Math::rad_to_deg(Math::atan2((double)push.z, GRAVITY)) * (push.z < 0.0 ? 0.55 + 0.35 * between(1.0, 2.5, speed()) : 0.55) * tuning->lean, -18.0, 14.0), 9.0, p_delta);
	lean_side.go(-CLAMP(Math::rad_to_deg(Math::atan2(body.turning * own.z + (double)push.x * 0.4, GRAVITY)) * 0.75 * tuning->lean, -16.0, 16.0), 8.0, p_delta);
	const double turn = Math::rad_to_deg(turn_between(body.heading, asked.heading)), aside = Math::rad_to_deg(Math::atan2(asked.left, Math::abs(asked.ahead) + 0.4)) * 0.25;
	back.go(CLAMP(turn * 0.7 + aside, -48.0, 48.0), 9.0, p_delta);
	const double side_of = Math::fposmod(time / 7.0, 2.0) < 1.0 + 0.25 * random_at(SHIFT, (int)(time / 14.0)) ? 1.0 : -1.0;
	weight.go(resting ? side_of * (0.75 + 0.25 * random_at(SHIFT + 60, (int)(time / 7.0))) : 0.0, 2.6, p_delta);
	const Figures now = figures(speed());
	step_feet(now, p_delta);
	// The ground he is on: of both feet, the more of the one the more it stands.
	double sum = 0.0, height = 0.0, climb = 0.0;
	for (int side = 0; side < 2; side++) {
		const Foot &foot = feet[side];
		const double stand = foot.cycle / duty, down = CLAMP(-foot.steep.at, 0.0, 1.0), bears = resting || foot.skips ? 1.0 : foot.planted ? 0.15 + MAX(1.1 * down * (1.0 - stand), MIN(between(0.0, 0.35, stand), 1.0 - 0.8 * between(0.6, 1.0, stand))) : 0.05 + 1.2 * down * between(0.2, 1.0, through(foot)); // (down a stair the leg he stands on already lets him down)
		sum += bears;
		height += bears * ((foot.planted ? foot.plant.y : foot.to.y) - rig->neutral[side].y);
		climb += foot.climb / MoveWorld::RISE * 0.5;
	}
	support.go(height / sum, 9.0 + 4.0 * CLAMP(on_steps.at, 0.0, 1.0), p_delta);
	slope.go(resting ? 0.0 : CLAMP(climb, -1.0, 1.0), 6.0, p_delta);
	body.at.y = support.at;
	r_pose[ROOT_X] = body.at.x;
	r_pose[ROOT_Y] = body.at.y;
	r_pose[ROOT_Z] = body.at.z;
	r_pose[ROOT_TURN] = body.heading;
	pose_body(now, r_pose);
	pose_feet(now, r_pose);
	fit_hips(now, p_delta, r_pose);
	fit_feet(r_pose);
}

void MoveGait::stand_at(const Vector3 &p_at, double p_heading, const Vector3 *p_feet) {
	body = Body();
	body.at = p_at;
	body.heading = p_heading;
	asked = Asked();
	asked.heading = p_heading;
	support.set(p_at.y);
	for (MoveFollow *one : { &slope, &on_steps, &hurry, &lean_ahead, &lean_side, &back, &weight }) {
		one->set(0.0);
	}
	resting = true;
	ran = 0.0;
	for (int side = 0; side < 2; side++) {
		Foot &foot = feet[side];
		const int steps = foot.steps;
		foot = Foot();
		foot.steps = steps;
		foot.plant = foot.from = foot.to = p_feet != nullptr ? p_feet[side] : place(side, body, 0.0);
		foot.yaw = foot.yaw_from = foot.yaw_to = p_heading;
	}
}

void MoveGait::land(int p_side, const Vector3 &p_at, double p_heading, const Vector3 &p_speed, const Vector3 (&p_feet)[2]) {
	stand_at(p_at, p_heading, p_feet);
	body.speed = p_speed;
	const Figures now = figures(speed());
	duty = now.duty;
	rate = now.rate;
	resting = false;
	phase = p_side * 0.5;
	for (int side = 0; side < 2; side++) {
		feet[side].cycle = side == p_side ? 0.0 : 0.5;
	}
	Foot &other = feet[1 - p_side];
	if (duty < 0.5 || p_feet[1 - p_side].y > p_feet[p_side].y + 0.08) { // (it is in the air: half way of a step that began behind)
		const double left_at = MIN(duty, 0.42);
		other.planted = false;
		const Body then = ahead_of(0.5 / rate + 0.5 * duty / rate);
		other.to = other.goal = place(1 - p_side, then, speed());
		other.yaw_goal = p_heading;
		other.chosen = true;
		other.left_at = left_at;
		const double t = (0.5 - left_at) / (1.0 - left_at), along = eased(t);
		other.from = (p_feet[1 - p_side] - other.to * along) / MAX(0.2, 1.0 - along);
		other.from.y = other.to.y;
		other.left_from = facing(body.heading).xform_inv(other.from - body.at) + Vector3(0.0, 0.0, speed() * (0.5 - left_at) / rate);
	}
}

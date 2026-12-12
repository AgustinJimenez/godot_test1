#include "climb_hang_native.h"
#include "climb_probe_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/basis.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
// settling
constexpr double ADAPT_MIN = 0.5; // s: the shortest the body takes after a catch to be ready to hold and move
constexpr double ADAPT_MAX = 1.6;
constexpr double ADAPT_HARD = 0.7; // up to this much more after a hard catch
constexpr double ADAPT_CALM = 0.45; // the share a calm entry takes
constexpr double REGRIP_LIFT = 0.022; // m a hand lifts to take a better hold
constexpr double REGRIP_SHIFT = 0.035; // m it moves along the ledge as it does
constexpr double SETTLE_RISE = 0.06; // m the body hangs higher at the start of the settling
constexpr double SETTLE_PULLS = 3.0;
constexpr double SETTLE_TWIST = 0.10;
constexpr double SETTLE_LOOK = 0.5;
constexpr double SLIP_LIFT = 3.5; // times the regrip lift, for a hand that slips
constexpr double SLIP_DIP = 0.1;
constexpr double SLIP_TIME = 0.7;
// shimmy
constexpr double SHIMMY_SPEED = 1.0; // m/s
constexpr double SHIMMY_LIFT = 0.2; // m the body hangs higher while it shimmies
constexpr double SHIMMY_LIFT_RATE = 1.0;
constexpr double STANCE_RATE = 2.0;
// the body's movement
constexpr double HEAD_LOOK = 0.6;
constexpr double HEAD_NOD = 0.12;
constexpr double MOTION_TWIST = 0.22;
constexpr double MOTION_ROLL = 0.10;
constexpr double MOTION_BOB_DIP = 0.025;
constexpr double MOTION_BOB_RISE = 0.03;
constexpr double MOTION_YAW = 0.05;
constexpr double MOTION_DEPTH = 0.02;
constexpr double MOTION_FOLLOW = 9.0;
// the look and the hint
constexpr double LOOK_AIM_DEPTH = 0.6;
const Vector2 LOOK_AIM_MAX(0.55, 0.75);
const Vector2 LOOK_AIM_GAIN(0.5, 1.2);
constexpr double LEDGE_HEAD_HEIGHT = 1.55;
constexpr double LOOK_YAW = 0.6;
constexpr double LOOK_UP = 0.32;
constexpr double LOOK_DOWN = 0.22;
const Vector2 LOOK_DELAY(0.04, 0.28);
const Vector2 LOOK_STRENGTH(0.75, 1.2);
constexpr double LOOK_RISE = 5.0;
constexpr double LOOK_BACK = 3.0;
constexpr double HINT_REACH = 0.42;
constexpr double HINT_RISE_RATE = 4.0;
constexpr double HINT_BACK_RATE = 5.0;
constexpr double HINT_CHECK_EVERY = 0.2;
constexpr double HINT_LIFT = 0.02;
// the hop
constexpr double HOP_HAND_LIFT = 0.07;
constexpr double HOP_DIP = 0.05;
constexpr double HOP_RISE = 0.07;
// hands
constexpr double HAND_BACK = 0.07; // m behind the edge, on the top surface
constexpr double HOOK_GAP = 0.003;
constexpr double HOOK_KNUCKLE_UP = 0.012;
constexpr double SLIDE_MAX = 0.45;
constexpr double SIDE_REACH = 0.85;
constexpr double SIDE_OUT = 0.1;
// feet
constexpr double HANG_FOOT_OUT = 0.12;
constexpr double HANG_FOOT_WEIGHT = 0.9;
constexpr double KNEE_SIDE = 0.9;
constexpr double KNEE_INTO = 0.25;
// the pull-up
constexpr double PULL_MAX = 0.2;
constexpr double PULL_FOLLOW = 0.7;
constexpr double PULL_RATE = 1.2;
constexpr double PULL_SLACK = 0.04;
constexpr double PULL_RELAX = 0.4;
constexpr double LEAN_SLACK = 0.92;
constexpr double LEAN_GAIN = 55.0;
constexpr double LEAN_DEAD = 0.004;
constexpr double LEAN_SLACK_BAND = 0.05;
constexpr double LEAN_DOWN_RATE = 1.0;
constexpr double LEAN_MAX = 1.4;
constexpr double LEAN_HIPS_HEIGHT = 0.95;
constexpr double LEAN_CLEARANCE = 0.14;
constexpr double LEAN_OUT_FROM = 0.8, LEAN_OUT_TO = 0.97;
constexpr double SLIDE_FROM = 0.04;
constexpr double SLIDE_GAIN = 20.0;
constexpr double SLIDE_BACK_RATE = 1.5;
constexpr double SIDE_FLOOR_REACH = 0.97;
constexpr double DROP_SPAN = 0.1;
constexpr double DROP_RATE = 4.0;
constexpr double DROP_DEAD = 0.01;
constexpr double DROP_SLACK_BAND = 0.04;
constexpr double DROP_BACK_RATE = 3.0;
constexpr double MANTLE_BULGE = 0.0;

enum Motion { TWIST, ROLL, BOB, YAW, DEPTH, LATERAL_MOVE, HEAD, NOD, MOTION_COUNT };
const char *const MOTION_NAMES[MOTION_COUNT] = { "twist", "roll", "bob", "yaw", "depth", "lateral", "head", "nod" };
const char *const SIDE_NAMES[2] = { "left", "right" };

StringName side_name(int p_side) {
	return StringName(SIDE_NAMES[p_side]);
}
Vector3 up(double p_by) {
	return Vector3(0, 1, 0) * (real_t)p_by;
}
Vector3 right_of(const Vector3 &p_normal) {
	return (-p_normal).cross(Vector3(0, 1, 0)).normalized();
}
} // namespace

void ClimbHangNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "shuffle", "feet"), &ClimbHangNative::setup);
	ClassDB::bind_static_method("ClimbHangNative", D_METHOD("hang_position", "ledge", "hang_drop", "hang_back"), &ClimbHangNative::hang_position);
	ClassDB::bind_static_method("ClimbHangNative", D_METHOD("top_position", "ledge"), &ClimbHangNative::top_position);
	ClassDB::bind_static_method("ClimbHangNative", D_METHOD("lerp_ledge", "a", "b", "e"), &ClimbHangNative::lerp_ledge);
	ClassDB::bind_static_method("ClimbHangNative", D_METHOD("predict_grab", "world", "at", "velocity", "forward", "gravity", "step", "horizon", "grab_speed_y", "mask", "exclude"), &ClimbHangNative::predict_grab);
	ClassDB::bind_method(D_METHOD("begin_adapt", "impact", "scale", "hang_blend"), &ClimbHangNative::begin_adapt);
	ClassDB::bind_method(D_METHOD("adapt_progress", "time", "hang_blend", "hanging"), &ClimbHangNative::adapt_progress);
	ClassDB::bind_method(D_METHOD("ready_for_input", "time", "hang_blend", "hanging"), &ClimbHangNative::ready_for_input);
	ClassDB::bind_method(D_METHOD("settle_offset", "time", "hang_blend", "hanging"), &ClimbHangNative::settle_offset);
	ClassDB::bind_method(D_METHOD("advance_settling", "time"), &ClimbHangNative::advance_settling);
	ClassDB::bind_method(D_METHOD("start_slip", "time"), &ClimbHangNative::start_slip);
	ClassDB::bind_method(D_METHOD("age_slip", "delta"), &ClimbHangNative::age_slip);
	ClassDB::bind_method(D_METHOD("slip_dip"), &ClimbHangNative::slip_dip);
	ClassDB::bind_method(D_METHOD("landing", "time"), &ClimbHangNative::landing);
	ClassDB::bind_method(D_METHOD("get_slip_age"), &ClimbHangNative::get_slip_age);
	ClassDB::bind_method(D_METHOD("get_adapt_len"), &ClimbHangNative::get_adapt_len);
	ClassDB::bind_method(D_METHOD("get_regrip"), &ClimbHangNative::get_regrip);
	ClassDB::bind_method(D_METHOD("shimmy", "world", "ledge", "input", "ready", "delta", "mask", "exclude"), &ClimbHangNative::shimmy);
	ClassDB::bind_method(D_METHOD("set_shimmy_lift", "lift"), &ClimbHangNative::set_shimmy_lift);
	ClassDB::bind_method(D_METHOD("get_shimmy_lift"), &ClimbHangNative::get_shimmy_lift);
	ClassDB::bind_method(D_METHOD("settle_shimmy_lift", "delta"), &ClimbHangNative::settle_shimmy_lift);
	ClassDB::bind_method(D_METHOD("hang_motion", "delta", "want", "right", "ledge_point", "active", "time", "hang_blend", "hanging"), &ClimbHangNative::hang_motion);
	ClassDB::bind_method(D_METHOD("get_motion"), &ClimbHangNative::get_motion);
	ClassDB::bind_method(D_METHOD("clear_motion"), &ClimbHangNative::clear_motion);
	ClassDB::bind_method(D_METHOD("update_hint", "world", "ledge", "input", "ready", "allowed", "jump_held", "body", "mask", "exclude", "delta"), &ClimbHangNative::update_hint);
	ClassDB::bind_method(D_METHOD("hint_hand_ledges", "ledge"), &ClimbHangNative::hint_hand_ledges);
	ClassDB::bind_method(D_METHOD("get_hint_amount"), &ClimbHangNative::get_hint_amount);
	ClassDB::bind_method(D_METHOD("get_hint_side"), &ClimbHangNative::get_hint_side);
	ClassDB::bind_method(D_METHOD("get_look_mult"), &ClimbHangNative::get_look_mult);
	ClassDB::bind_method(D_METHOD("hop_begin", "ledge", "to", "direction", "body"), &ClimbHangNative::hop_begin);
	ClassDB::bind_method(D_METHOD("hop_step", "delta", "hang_drop", "hang_back", "stance_rate"), &ClimbHangNative::hop_step);
	ClassDB::bind_method(D_METHOD("hop_hand_ledges"), &ClimbHangNative::hop_hand_ledges);
	ClassDB::bind_method(D_METHOD("get_hop_to"), &ClimbHangNative::get_hop_to);
	ClassDB::bind_method(D_METHOD("get_hop_dir"), &ClimbHangNative::get_hop_dir);
	ClassDB::bind_method(D_METHOD("get_hop_t"), &ClimbHangNative::get_hop_t);
	ClassDB::bind_method(D_METHOD("hand_lift", "side", "hopping", "hanging", "time"), &ClimbHangNative::hand_lift);
	ClassDB::bind_method(D_METHOD("pull_begin", "reverse"), &ClimbHangNative::pull_begin);
	ClassDB::bind_method(D_METHOD("clear_pull"), &ClimbHangNative::clear_pull);
	ClassDB::bind_method(D_METHOD("pull_update", "delta", "weight", "shoulders", "targets", "hold_targets", "arm_reach", "floor_y", "normal"), &ClimbHangNative::pull_update);
	ClassDB::bind_method(D_METHOD("pull_look", "reverse", "along", "delta"), &ClimbHangNative::pull_look);
	ClassDB::bind_method(D_METHOD("pull_position", "from", "origin", "off", "normal", "top", "time", "at", "length"), &ClimbHangNative::pull_position);
	ClassDB::bind_method(D_METHOD("pull_lean", "reverse", "at", "length", "body_y", "ledge_y", "shoulder_height"), &ClimbHangNative::pull_lean);
	ClassDB::bind_method(D_METHOD("get_slide_asked"), &ClimbHangNative::get_slide_asked);
	ClassDB::bind_method(D_METHOD("get_drop_asked"), &ClimbHangNative::get_drop_asked);
	ClassDB::bind_method(D_METHOD("get_lean_asked"), &ClimbHangNative::get_lean_asked);
	ClassDB::bind_method(D_METHOD("get_mantle_pull"), &ClimbHangNative::get_mantle_pull);
	ClassDB::bind_method(D_METHOD("place", "state", "ledge", "hand_ledges", "shoulders", "hook", "drop", "slide"), &ClimbHangNative::place);
}

void ClimbHangNative::setup(const Ref<ClimbShuffleNative> &p_shuffle, const Ref<ClimbFeetNative> &p_feet) {
	shuffle = p_shuffle;
	feet = p_feet;
}

Vector3 ClimbHangNative::hang_position(const Dictionary &p_ledge, double p_hang_drop, double p_hang_back) {
	Vector3 normal = p_ledge["normal"];
	Vector3 point = p_ledge["point"];
	return Vector3(point.x, (real_t)(point.y - p_hang_drop), point.z) + normal * (real_t)p_hang_back;
}

// Standing on the top, just inside the edge.
Vector3 ClimbHangNative::top_position(const Dictionary &p_ledge) {
	Vector3 normal = p_ledge["normal"];
	Vector3 point = p_ledge["point"];
	return point - normal * (real_t)0.45;
}

Dictionary ClimbHangNative::lerp_ledge(const Dictionary &p_a, const Dictionary &p_b, double p_e) {
	Vector3 normal = Vector3(p_a["normal"]).slerp(Vector3(p_b["normal"]), (real_t)p_e).normalized();
	Dictionary r;
	r["point"] = Vector3(p_a["point"]).lerp(Vector3(p_b["point"]), (real_t)p_e);
	r["normal"] = normal;
	r["top"] = Math::lerp((double)p_a["top"], (double)p_b["top"], p_e);
	return r;
}

// The flight followed ahead as a ballistic arc; at each step after it stops rising fast the ledge probe is asked, as the catch would ask it.
Dictionary ClimbHangNative::predict_grab(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_velocity, const Vector3 &p_forward, const Vector3 &p_gravity, double p_step, double p_horizon, double p_grab_speed_y, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Vector3 at = p_at;
	Vector3 velocity = p_velocity;
	double time = 0.0;
	while (time < p_horizon) {
		at += velocity * (real_t)p_step + p_gravity * (real_t)(0.5) * (real_t)p_step * (real_t)p_step;
		velocity += p_gravity * (real_t)p_step;
		time += p_step;
		if (velocity.y > p_grab_speed_y) {
			continue;
		}
		Dictionary ledge = ClimbProbeNative::find(p_world, at, p_forward, p_mask, p_exclude);
		if (!ledge.is_empty()) {
			Dictionary r;
			r["ledge"] = ledge;
			r["eta"] = time;
			return r;
		}
	}
	return Dictionary();
}

// ---- settling

// The catch has landed: how long the body needs to be ready (drawn, and more for a hard catch), how far the hips dip, how the legs swing, whether a hand takes a better hold.
void ClimbHangNative::begin_adapt(double p_impact, double p_scale, double p_hang_blend) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	Ref<RandomNumberGenerator> rng = shuffle->get_rng();
	double hard = Math::clamp(p_impact / 8.0, 0.0, 1.0);
	bool calm = p_impact <= 0.01;
	double drawn = rng->randf_range(ADAPT_MIN, ADAPT_MAX);
	adapt_len = (drawn * (calm ? ADAPT_CALM : 1.0) + hard * ADAPT_HARD) * p_scale;
	landing_dip = Math::clamp(p_impact * 0.012, 0.0, 0.09);
	feet->kick(hard);
	regrip[0] = Regrip();
	regrip[1] = Regrip();
	foot_settle_count = 0;
	if (p_scale < 0.5) { // (a hop onto the next edge: the body is ready almost at once, no slow settling)
		return;
	}
	double window = std::max(adapt_len, 0.4);
	bool first_left = rng->randf() < 0.5;
	for (int i = 0; i < 2; i++) { // (the hands take their holds one after the other, in a random order)
		int side = i == 0 ? (first_left ? 0 : 1) : (first_left ? 1 : 0);
		if (calm && rng->randf() < 0.4) {
			continue;
		}
		double t_draw = rng->randf_range(0.0, window * 0.08);
		double dur_draw = rng->randf_range(0.28, 0.36);
		double shift_draw = rng->randf_range(-REGRIP_SHIFT, REGRIP_SHIFT);
		regrip[side] = { true, false, p_hang_blend + window * (0.08 + 0.42 * i) + t_draw, window * dur_draw, shift_draw, 1.0 };
	}
	for (int i = 0; i < 2; i++) { // (and a foot or two feel for a better footing, slowly)
		if (rng->randf() < 0.75) {
			int side = rng->randf() < 0.5 ? 0 : 1;
			double by = rng->randf_range(-0.06, 0.06);
			double by_h = rng->randf_range(-0.04, 0.05);
			foot_settle[foot_settle_count++] = { false, p_hang_blend + window * (0.25 + 0.4 * i), by, by_h, window * 0.3, side };
		}
	}
}

double ClimbHangNative::adapt_progress(double p_time, double p_hang_blend, bool p_hanging) const {
	if (!p_hanging || adapt_len <= 0.0) {
		return 1.0;
	}
	return Math::clamp((p_time - p_hang_blend) / adapt_len, 0.0, 1.0);
}

// The body hangs a little high at first, the elbows bent, and relaxes into the hang place over the adaptation, with a few small pulls on the way.
Vector3 ClimbHangNative::settle_offset(double p_time, double p_hang_blend, bool p_hanging) const {
	double a = adapt_progress(p_time, p_hang_blend, p_hanging);
	if (a >= 1.0) {
		return Vector3();
	}
	double s = Math::clamp((1.0 - Math::smoothstep(0.0, 1.0, a)) + 0.07 * std::sin(a * Math_PI * SETTLE_PULLS) * (1.0 - a), 0.0, 1.1);
	return up(SETTLE_RISE * s);
}

// A hand lifts and takes its hold a little aside (the shift is given to the hand for good when it lands), a foot takes one slow step.
void ClimbHangNative::advance_settling(double p_time) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	for (int side = 0; side < 2; side++) {
		Regrip &g = regrip[side];
		if (g.on && !g.done && p_time >= g.t0 + g.dur) {
			g.done = true;
			shuffle->nudge(side_name(side), g.shift);
		}
	}
	for (int i = 0; i < foot_settle_count; i++) {
		FootStep &step = foot_settle[i];
		if (!step.done && p_time >= step.t0) {
			step.done = true;
			feet->slow_step(side_name(step.side), step.by, step.by_h, step.dur);
		}
	}
}

double ClimbHangNative::regrip_lift_of(int p_side, double p_time) const {
	const Regrip &g = regrip[p_side];
	if (!g.on) {
		return 0.0;
	}
	double at = (p_time - g.t0) / g.dur;
	return at >= 0.0 && at <= 1.0 ? REGRIP_LIFT * g.amp * std::sin(Math_PI * at) : 0.0;
}

double ClimbHangNative::regrip_shift_of(int p_side, double p_time) const {
	const Regrip &g = regrip[p_side];
	if (!g.on || g.done) {
		return 0.0;
	}
	double at = (p_time - g.t0) / g.dur;
	return g.shift * Math::smoothstep(0.0, 1.0, Math::clamp(at, 0.0, 1.0));
}

// A hand slips: it lifts off its hold and shakes back onto it, the body drops and swings back, the legs kick.
void ClimbHangNative::start_slip(double p_time) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	Ref<RandomNumberGenerator> rng = shuffle->get_rng();
	int side = rng->randf() < 0.5 ? 0 : 1;
	double shift = rng->randf_range(-0.04, 0.04);
	regrip[side] = { true, false, p_time, SLIP_TIME, shift, SLIP_LIFT };
	slip_age = 0.0;
	feet->kick(0.8);
}

double ClimbHangNative::slip_dip() const {
	if (slip_age >= SLIP_TIME) {
		return 0.0;
	}
	return SLIP_DIP * std::sin(Math_PI * Math::clamp(slip_age / SLIP_TIME, 0.0, 1.0));
}

// The catch jolts the hips down, and they come back with a small overshoot.
double ClimbHangNative::landing(double p_time) const {
	return -landing_dip * std::exp(-p_time * 4.5) * std::cos(p_time * 9.0);
}

Dictionary ClimbHangNative::get_regrip() const {
	Dictionary r;
	for (int i = 0; i < 2; i++) {
		if (regrip[i].on) {
			Dictionary g;
			g["t0"] = regrip[i].t0;
			g["dur"] = regrip[i].dur;
			g["shift"] = regrip[i].shift;
			g["done"] = regrip[i].done;
			r[side_name(i)] = g;
		}
	}
	return r;
}

// ---- shimmy

// The hand first: the body waits for the reaching hand, then shifts over it (along the ledge the probe follows).
Dictionary ClimbHangNative::shimmy(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_input, bool p_ready, double p_delta, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	ERR_FAIL_COND_V_MSG(shuffle.is_null() || feet.is_null(), Dictionary(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	Vector3 right = right_of(p_ledge["normal"]);
	Dictionary ledge = p_ledge;
	// (a direction with an edge there is a hint of the reach, not a shimmy)
	double want = p_ready && !(hint_amount > 0.15 && std::fabs(p_input.y) >= 0.35) ? (double)Math::sign(p_input.x) : 0.0;
	double allowed = shuffle->body_speed(want, Vector3(ledge["point"]).dot(right));
	if (allowed > 0.0) {
		Vector3 next = Vector3(ledge["point"]) + right * p_input.x * (real_t)SHIMMY_SPEED * (real_t)allowed * (real_t)p_delta;
		Dictionary found = ClimbProbeNative::follow(p_world, ledge, next, p_mask, p_exclude);
		if (!found.is_empty()) {
			ledge = found;
		}
	}
	double body_u = Vector3(ledge["point"]).dot(right);
	shuffle->update(body_u, want, p_delta);
	feet->update(body_u, want, allowed > 0.0, p_delta);
	shimmy_lift = Math::move_toward(shimmy_lift, shuffle->cycling(want) ? SHIMMY_LIFT : 0.0, SHIMMY_LIFT_RATE * p_delta);
	feet->set_stance(Math::move_toward(feet->get_stance(), shuffle->cycling(want) ? 1.0 : 0.0, STANCE_RATE * p_delta)); // (the legs dangle while it hangs still)
	Dictionary r;
	r["ledge"] = ledge;
	r["want"] = want;
	return r;
}

void ClimbHangNative::settle_shimmy_lift(double p_delta) {
	shimmy_lift = Math::move_toward(shimmy_lift, 0.0, p_delta * 0.5); // (the feet stay where they were as the body comes down from the shimmy's height)
}

// ---- the body's movement

// With each reach the torso twists and tilts toward the reaching hand and the shoulders lead, the hips dip as the weight goes onto the planted hand and rise as the body shifts; hanging still the
// body sways, breathes and shifts its weight. Smoothed, so nothing steps. `p_active` false lets the values ease out (the pull-up).
Dictionary ClimbHangNative::hang_motion(double p_delta, double p_want, const Vector3 &p_right, const Vector3 &p_ledge_point, bool p_active, double p_time, double p_hang_blend, bool p_hanging) {
	ERR_FAIL_COND_V_MSG(shuffle.is_null() || feet.is_null(), Dictionary(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	if (!motion_phased) {
		Ref<RandomNumberGenerator> rng = shuffle->get_rng();
		for (int i = 0; i < 6; i++) {
			motion_phases[i] = rng->randf() * Math_TAU;
		}
		motion_phased = true;
	}
	double target[MOTION_COUNT] = {};
	if (p_active) {
		double body_u = p_ledge_point.dot(p_right);
		double d = shuffle->direction();
		double e = shuffle->get_effort();
		double p = shuffle->progress(body_u);
		double s = std::sin(Math_PI * p);
		double k = Math::smoothstep(0.0, 1.0, p);
		switch (shuffle->phase()) {
			case ClimbShuffleNative::REACH:
				target[HEAD] = -d * HEAD_LOOK * e * Math::smoothstep(0.0, 0.6, p); // (the head looks at the hand that reaches, a little before the body: it leads)
				target[NOD] = HEAD_NOD * e * Math::smoothstep(0.0, 0.6, p);
				target[TWIST] = -d * MOTION_TWIST * e * k;
				target[ROLL] = MOTION_ROLL * e * k;
				target[BOB] = -MOTION_BOB_DIP * e * s;
				target[YAW] = -d * MOTION_YAW * e * k;
				target[DEPTH] = -MOTION_DEPTH * 0.5 * e * s;
				break;
			case ClimbShuffleNative::SHIFT:
				target[HEAD] = -d * HEAD_LOOK * e * (1.0 - 0.45 * k); // (and keeps looking the way it goes)
				target[NOD] = HEAD_NOD * e * (1.0 - 0.5 * k);
				target[TWIST] = -d * MOTION_TWIST * e * (1.0 - k);
				target[ROLL] = MOTION_ROLL * e * (1.0 - k);
				target[BOB] = MOTION_BOB_RISE * e * s;
				target[YAW] = -d * MOTION_YAW * e * (1.0 - k);
				target[DEPTH] = MOTION_DEPTH * e * s;
				break;
			case ClimbShuffleNative::CATCH:
				target[HEAD] = -d * HEAD_LOOK * 0.55 * e * (1.0 - k); // (the other hand comes up: the look eases back)
				target[NOD] = HEAD_NOD * 0.5 * e * (1.0 - k);
				target[TWIST] = d * MOTION_TWIST * 0.45 * e * s;
				target[BOB] = -MOTION_BOB_DIP * 0.5 * e * s;
				target[YAW] = d * MOTION_YAW * 0.6 * e * s;
				break;
			default:
				break;
		}
		// the idle sway: slow, a few sines with their own phases (always there, a little more when still)
		double calm = p_want == 0.0 && shuffle->phase() == ClimbShuffleNative::READY ? 1.0 : 0.5;
		target[TWIST] = target[TWIST] + calm * (0.035 * std::sin(p_time * 0.62 + motion_phases[0]) + 0.02 * std::sin(p_time * 1.31 + motion_phases[1]));
		target[YAW] = target[YAW] + calm * 0.03 * std::sin(p_time * 0.47 + motion_phases[2]);
		target[BOB] = target[BOB] + calm * 0.007 * std::sin(p_time * 1.15 + motion_phases[3]);
		target[LATERAL_MOVE] = calm * 0.012 * std::sin(p_time * 0.53 + motion_phases[4]);
		target[ROLL] = target[ROLL] + calm * 0.02 * (0.5 + 0.5 * std::sin(p_time * 0.71 + motion_phases[5]));
		double a = adapt_progress(p_time, p_hang_blend, p_hanging);
		if (a < 1.0) { // (settling into the hang: the weight shifts from side to side, the chest eases, the head checks the holds, after a look up at the ledge)
			double fade = 1.0 - a;
			target[TWIST] = target[TWIST] + SETTLE_TWIST * std::sin(a * Math_TAU * 1.5 + motion_phases[0]) * fade;
			target[ROLL] = target[ROLL] + 0.07 * fade * (0.5 + 0.5 * std::sin(a * Math_TAU * 1.5 + motion_phases[1]));
			target[NOD] = target[NOD] + 0.22 * fade;
			double first = regrip[0].on && regrip[0].t0 <= (regrip[1].on ? regrip[1].t0 : 1e9) ? -1.0 : 1.0;
			target[HEAD] = target[HEAD] + SETTLE_LOOK * (first * Math::smoothstep(0.10, 0.25, a) * (1.0 - Math::smoothstep(0.35, 0.5, a)) - first * Math::smoothstep(0.5, 0.62, a) * (1.0 - Math::smoothstep(0.78, 0.9, a)));
		}
		target[HEAD] = target[HEAD] + calm * 0.12 * std::sin(p_time * 0.37 + motion_phases[2] + 1.0) * Math::clamp(std::sin(p_time * 0.21 + motion_phases[4]) * 3.0, 0.0, 1.0); // (a glance now and then while hanging still)
	}
	if (look_amount > 0.01) { // (the head faces the direction held; stronger when there is an edge there, with its own wander)
		double look = Math::smoothstep(0.0, 1.0, look_amount) * look_mult * (hint_amount > 0.3 ? 1.15 : 1.0);
		double wander = std::sin(p_time * 1.3 + motion_phases[3]) * 0.07 + std::sin(p_time * 0.7 + motion_phases[5]) * 0.05;
		if (look_aim_on) { // (an edge it is going to: the head turns to see it)
			target[HEAD] = target[HEAD] - (look_aim.x + wander) * look;
			target[NOD] = target[NOD] + (look_aim.y + wander * 0.5) * look;
		} else {
			target[HEAD] = target[HEAD] - (look_dir.x * LOOK_YAW + wander) * look;
			target[NOD] = target[NOD] + (LOOK_UP * std::max((double)look_dir.y, 0.0) - LOOK_DOWN * std::max((double)-look_dir.y, 0.0) + wander * 0.5) * look;
		}
	}
	double settled = p_hanging ? Math::smoothstep(p_hang_blend, p_hang_blend + 0.5, p_time) : 1.0; // (nothing sways while the grab is still settling)
	double follow = 1.0 - std::exp(-MOTION_FOLLOW * p_delta);
	for (int i = 0; i < MOTION_COUNT; i++) {
		motion[i] = Math::lerp(motion[i], target[i] * settled, follow);
	}
	return get_motion();
}

Dictionary ClimbHangNative::get_motion() const {
	Dictionary r;
	for (int i = 0; i < MOTION_COUNT; i++) {
		r[MOTION_NAMES[i]] = motion[i];
	}
	return r;
}

void ClimbHangNative::clear_motion() {
	for (int i = 0; i < MOTION_COUNT; i++) {
		motion[i] = 0.0;
	}
	look_amount = 0.0;
	look_held = 0.0;
	look_aim_on = false;
	hint_amount = 0.0; // (what the climb carried: the hint, the slip, the lifts: nothing of it survives into the next catch)
	hint_geom = Dictionary();
	hint_wanted = false;
	hint_timer = 0.0;
	hop_hint_k = 0.0;
	slip_age = 99.0;
	lift_at_start[0] = 0.0;
	lift_at_start[1] = 0.0;
}

// ---- the hint and the look

// Where the head turns to see an edge: the angles from the head to it, seen from the wall's face.
Vector2 ClimbHangNative::aim_at(const Vector3 &p_point, const Vector3 &p_normal, const Vector3 &p_body) const {
	Vector3 right = right_of(p_normal);
	Vector3 to = p_point - (p_body + up(LEDGE_HEAD_HEIGHT));
	return Vector2((real_t)Math::clamp(std::atan2((double)to.dot(right), LOOK_AIM_DEPTH) * LOOK_AIM_GAIN.x, (double)-LOOK_AIM_MAX.x, (double)LOOK_AIM_MAX.x),
			(real_t)Math::clamp(std::atan2((double)to.y, LOOK_AIM_DEPTH) * LOOK_AIM_GAIN.y, -LOOK_AIM_MAX.y * 0.7, (double)LOOK_AIM_MAX.y));
}

// The look for an edge in the direction held (up, down, diagonal: not along the wall, that is the shimmy), a few times a second; the arm nearer it stretches while there is one.
void ClimbHangNative::update_hint(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_input, bool p_ready, bool p_allowed, bool p_jump_held, const Vector3 &p_body, int64_t p_mask, const TypedArray<RID> &p_exclude, double p_delta) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	Ref<RandomNumberGenerator> rng = shuffle->get_rng();
	bool holding = p_ready && std::fabs(p_input.y) >= 0.35;
	if (holding) {
		if (look_held <= 0.0) { // (a direction taken up: this time's reaction time and strength)
			look_delay = rng->randf_range(LOOK_DELAY.x, LOOK_DELAY.y);
			look_mult = rng->randf_range(LOOK_STRENGTH.x, LOOK_STRENGTH.y);
		}
		look_held += p_delta;
		look_dir = Vector2(p_input.x, -p_input.y).normalized();
	} else {
		look_held = 0.0;
	}
	bool looking = holding && look_held > look_delay;
	look_amount = Math::move_toward(look_amount, looking ? 1.0 : 0.0, (looking ? LOOK_RISE : LOOK_BACK) * p_delta);
	bool wants = p_allowed && p_ready && std::fabs(p_input.y) >= 0.35 && !p_jump_held;
	hint_timer -= p_delta;
	if (wants && hint_timer <= 0.0) {
		hint_timer = HINT_CHECK_EVERY;
		Dictionary found = ClimbProbeNative::find_next(p_world, p_ledge, Vector2(p_input.x, -p_input.y), p_mask, p_exclude);
		if (found.is_empty()) {
			if (hint_amount <= 0.01) {
				hint_geom = Dictionary();
			}
			hint_wanted = false;
		} else {
			hint_geom = found;
			hint_wanted = true;
			Vector3 right = right_of(p_ledge["normal"]);
			hint_du = (Vector3(found["point"]) - Vector3(p_ledge["point"])).dot(right);
			double left_gap = std::fabs(hint_du - (-shuffle->get_home()));
			double right_gap = std::fabs(hint_du - shuffle->get_home());
			hint_side_now = left_gap < right_gap ? 0 : 1;
		}
	} else if (!wants) {
		hint_wanted = false;
	}
	look_aim_on = false;
	if (!hint_geom.is_empty() && hint_amount > 0.01 && holding) {
		look_aim = aim_at(Vector3(hint_geom["point"]) + up(0.05), p_ledge["normal"], p_body);
		look_aim_on = true;
	}
	bool rising = hint_wanted && wants;
	hint_amount = Math::move_toward(hint_amount, rising ? 1.0 : 0.0, (rising ? HINT_RISE_RATE : HINT_BACK_RATE) * p_delta);
	if (hint_amount <= 0.0) {
		hint_geom = Dictionary();
	}
}

// While the hint is up the nearer hand is a part of the way to the next edge.
Dictionary ClimbHangNative::hint_hand_ledges(const Dictionary &p_ledge) const {
	Dictionary r;
	if (hint_amount <= 0.01 || hint_geom.is_empty()) {
		return r;
	}
	r[side_name(hint_side_now)] = lerp_ledge(p_ledge, hint_geom, HINT_REACH * Math::smoothstep(0.0, 1.0, hint_amount));
	return r;
}

// ---- the hop

void ClimbHangNative::hop_begin(const Dictionary &p_ledge, const Dictionary &p_to, const Vector2 &p_direction, const Vector3 &p_body) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	Ref<RandomNumberGenerator> rng = shuffle->get_rng();
	Dictionary from;
	from["point"] = p_ledge["point"];
	from["normal"] = p_ledge["normal"];
	from["top"] = p_ledge["top"];
	hop_from = from;
	hop_to = p_to;
	hop_dir = p_direction.normalized();
	hop_t = 0.0;
	double distance = Vector3(hop_from["point"]).distance_to(Vector3(p_to["point"]));
	double vary = rng->randf_range(0.88, 1.15);
	hop_len = (0.7 + 0.42 * Math::clamp(distance, 0.4, 2.0)) * vary; // (a hop is a deliberate reach, not a flick)
	hop_start = p_body;
	bool right_leads = p_direction.x > 0.2 || (std::fabs(p_direction.x) <= 0.2 && rng->randf() < 0.5);
	hop_lead = right_leads ? 1 : 0;
	hop_hint_k = HINT_REACH * Math::smoothstep(0.0, 1.0, hint_amount); // (the arm that was stretching carries on from where it was)
	hop_hint_side = hint_side_now;
	hint_amount = 0.0;
	hint_geom = Dictionary();
	feet->begin_glide(Vector3(hop_to["point"]).dot(right_of(hop_to["normal"]))); // (the legs go with the body to the new hold)
}

// Where in the hop (0..1) a hand lets go of the edge it holds and takes the next: the leading hand first. Going up the hands reach in the middle, down they come last.
Vector2 ClimbHangNative::hop_window(int p_side) const {
	bool lead = p_side == hop_lead;
	if (hop_dir.y > 0.35) {
		return lead ? Vector2(0.28, 0.62) : Vector2(0.45, 0.82);
	}
	if (hop_dir.y < -0.35) {
		return lead ? Vector2(0.5, 0.82) : Vector2(0.62, 0.95);
	}
	return lead ? Vector2(0.2, 0.55) : Vector2(0.4, 0.8);
}

double ClimbHangNative::hop_hand_lift(int p_side) const {
	Vector2 w = hop_window(p_side);
	double at = Math::clamp((hop_t - w.x) / (w.y - w.x), 0.0, 1.0);
	return at > 0.0 && at < 1.0 ? HOP_HAND_LIFT * std::sin(Math_PI * at) : 0.0;
}

Dictionary ClimbHangNative::hop_step(double p_delta, double p_hang_drop, double p_hang_back, double p_stance_rate) {
	ERR_FAIL_COND_V_MSG(shuffle.is_null() || feet.is_null(), Dictionary(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	hop_t = std::min(hop_t + p_delta / hop_len, 1.0);
	double p = hop_t;
	double e = Math::smoothstep(0.0, 1.0, p);
	Dictionary ledge = lerp_ledge(hop_from, hop_to, e);
	double arc = 0.0; // (the body crouches and springs on the way up, drops and takes the weight on the way down, a little lift sideways)
	if (hop_dir.y > 0.35) {
		arc = -HOP_DIP * std::sin(Math_PI * Math::clamp(p / 0.3, 0.0, 1.0)) + HOP_RISE * std::sin(Math_PI * Math::clamp((p - 0.35) / 0.55, 0.0, 1.0));
	} else if (hop_dir.y < -0.35) {
		arc = 0.04 * std::sin(Math_PI * Math::clamp(p / 0.4, 0.0, 1.0)) - HOP_DIP * std::sin(Math_PI * Math::clamp((p - 0.7) / 0.3, 0.0, 1.0));
	} else {
		arc = 0.04 * std::sin(Math_PI * p);
	}
	Vector3 held = hang_position(ledge, p_hang_drop, p_hang_back) + up(arc);
	Vector3 position = hop_start.lerp(held, (real_t)Math::smoothstep(0.0, 0.18, p));
	feet->glide(e);
	feet->set_stance(Math::move_toward(feet->get_stance(), 1.0, p_stance_rate * p_delta)); // (the legs go from dangling to the climbing stance over the hop)
	look_aim = aim_at(Vector3(hop_to["point"]) + up(0.05), ledge["normal"], position);
	look_aim_on = true;
	look_dir = hop_dir; // (the head goes where the body goes; it eases back as the hop lands)
	look_amount = Math::move_toward(look_amount, p < 0.8 ? 1.0 : 0.0, (p < 0.8 ? LOOK_RISE : LOOK_BACK) * p_delta);
	Dictionary r;
	r["ledge"] = ledge;
	r["position"] = position;
	r["done"] = hop_t >= 1.0;
	return r;
}

// Each hand is between the edge it left and the one it is going to.
Dictionary ClimbHangNative::hop_hand_ledges() const {
	Dictionary r;
	double p = hop_t;
	for (int side = 0; side < 2; side++) {
		Vector2 w = hop_window(side);
		double share = Math::smoothstep((double)w.x, (double)w.y, p);
		if (side == hop_hint_side) {
			share = std::max(share, hop_hint_k * (1.0 - Math::smoothstep(0.0, 0.3, p)));
		}
		r[side_name(side)] = lerp_ledge(hop_from, hop_to, share);
	}
	return r;
}

// How far the hand is lifted off the ledge: a hop's arc; the pull-up starts from the lift the hand had and eases it out over 0.2 s.
double ClimbHangNative::hand_lift(const StringName &p_side, bool p_hopping, bool p_hanging, double p_time) const {
	ERR_FAIL_COND_V_MSG(shuffle.is_null() || feet.is_null(), 0.0, "ClimbHangNative: setup() was not given the shuffle and the feet.");
	int side = ClimbShuffleNative::side_index(p_side);
	if (p_hopping) {
		return hop_hand_lift(side);
	}
	if (p_hanging) {
		return shuffle->lift(p_side) + regrip_lift_of(side, p_time) + (side == hint_side_now ? HINT_LIFT * Math::smoothstep(0.0, 1.0, hint_amount) : 0.0);
	}
	return lift_at_start[side] * (1.0 - Math::smoothstep(0.0, 0.2, p_time));
}

// ---- the pull-up

void ClimbHangNative::pull_begin(bool p_reverse) {
	ERR_FAIL_COND_MSG(shuffle.is_null() || feet.is_null(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	lift_at_start[0] = p_reverse ? 0.0 : shuffle->lift(side_name(0));
	lift_at_start[1] = p_reverse ? 0.0 : shuffle->lift(side_name(1));
	mantle_pull = 0.0;
}

void ClimbHangNative::clear_pull() {
	lean_asked = 0.0;
	slide_asked = 0.0;
	drop_asked = 0.0;
}

// What the pull-up asks of the body so the planted hands stay on the platform: drawn toward the wall, the chest leaning over the ledge, the palms sliding toward the body and, when the shoulders are
// too high for the arms to reach the floor at all, the hands going to the body's sides. All are integrators with a dead band (set straight from the shortfall they shook).
void ClimbHangNative::pull_update(double p_delta, double p_weight, const Dictionary &p_shoulders, const Dictionary &p_targets, const Dictionary &p_hold_targets, double p_arm_reach, double p_floor_y, const Vector3 &p_normal) {
	double dt = p_delta;
	if (p_weight < 0.3 || p_targets.is_empty()) {
		mantle_pull = Math::move_toward(mantle_pull, 0.0, PULL_RELAX * dt);
		lean_asked = Math::move_toward(lean_asked, 0.0, LEAN_DOWN_RATE * dt);
		drop_asked = Math::move_toward(drop_asked, 0.0, DROP_BACK_RATE * dt);
		slide_asked = Math::move_toward(slide_asked, 0.0, SLIDE_BACK_RATE * dt);
		return;
	}
	double reach = p_arm_reach * 0.97;
	double worst = -1.0, most_excess = -1.0, vertical = -1.0, shortfall = -1.0;
	for (int i = 0; i < 2; i++) {
		StringName side = side_name(i);
		if (!p_shoulders.has(side) || !p_targets.has(side)) {
			continue;
		}
		Vector3 shoulder = p_shoulders[side];
		Vector3 gap = Vector3(p_hold_targets.get(side, p_targets[side])) - shoulder;
		Vector3 flat(gap.x, 0.0, gap.z);
		double excess = gap.length() - reach;
		most_excess = std::max(most_excess, excess);
		shortfall = std::max(shortfall, (double)gap.length() - reach * LEAN_SLACK);
		vertical = std::max(vertical, ((double)shoulder.y - p_floor_y) - reach * SIDE_FLOOR_REACH);
		if (excess > 0.0 && flat.length() > 0.01) {
			worst = std::max(worst, excess * (double)gap.length() / (double)flat.length() * (double)flat.dot(-p_normal) / (double)flat.length());
		}
	}
	if (worst > 0.002) {
		mantle_pull = std::min(mantle_pull + std::min(worst * PULL_FOLLOW, PULL_RATE * dt), PULL_MAX);
	} else if (most_excess < -PULL_SLACK) {
		mantle_pull = Math::move_toward(mantle_pull, 0.0, PULL_RELAX * dt);
	}
	if (shortfall > LEAN_DEAD) {
		lean_asked = std::min(lean_asked + LEAN_GAIN * shortfall * dt, LEAN_MAX);
	} else if (shortfall < -LEAN_SLACK_BAND) {
		lean_asked = Math::move_toward(lean_asked, 0.0, LEAN_DOWN_RATE * dt);
	}
	if (shortfall > SLIDE_FROM) {
		slide_asked = std::min(slide_asked + SLIDE_GAIN * (shortfall - SLIDE_FROM) * dt, 1.0);
	} else if (shortfall < -LEAN_SLACK_BAND) {
		slide_asked = Math::move_toward(slide_asked, 0.0, SLIDE_BACK_RATE * dt);
	}
	if (vertical > DROP_DEAD) {
		drop_asked = Math::move_toward(drop_asked, Math::clamp(vertical / DROP_SPAN, 0.0, 1.0), DROP_RATE * dt);
	} else if (vertical < -DROP_SLACK_BAND) {
		drop_asked = Math::move_toward(drop_asked, 0.0, DROP_BACK_RATE * dt);
	}
}

// The head goes where the body goes: up in the pull-up, down in the lowering, and eases back near the end.
void ClimbHangNative::pull_look(bool p_reverse, double p_along, double p_delta) {
	look_aim_on = false;
	look_dir = Vector2(0.0, p_reverse ? -1.0 : 1.0);
	bool heading = p_along < 0.8;
	look_amount = Math::move_toward(look_amount, heading ? 1.0 : 0.0, (heading ? LOOK_RISE : LOOK_BACK) * p_delta);
}

Vector3 ClimbHangNative::pull_position(const Vector3 &p_from, const Vector3 &p_origin, const Vector3 &p_off, const Vector3 &p_normal, const Vector3 &p_top, double p_time, double p_at, double p_length) const {
	Vector3 held = p_origin + Basis(Vector3(0, 1, 0), std::atan2(p_normal.x, p_normal.z)).xform(p_off);
	held += p_normal * (real_t)MANTLE_BULGE * (real_t)std::sin(Math_PI * p_at / p_length);
	Vector3 pos = p_from.lerp(held, (real_t)Math::smoothstep(0.0, 0.25, p_time));
	pos -= p_normal * (real_t)mantle_pull;
	return pos.lerp(p_top, (real_t)Math::smoothstep(p_length - 0.35, p_length - 0.05, p_at));
}

// The chest hinges about the hips and goes down toward their height: only as far as keeps the shoulders above the ledge top. (The lowering does not lean: it took the wrists into the wall.)
double ClimbHangNative::pull_lean(bool p_reverse, double p_at, double p_length, double p_body_y, double p_ledge_y, double p_shoulder_height) const {
	double upright = 1.0 - Math::smoothstep(LEAN_OUT_FROM, LEAN_OUT_TO, p_at / p_length);
	double hips_y = p_body_y + LEAN_HIPS_HEIGHT;
	double chest = std::max(p_shoulder_height - LEAN_HIPS_HEIGHT, 0.2);
	double room = (p_ledge_y + LEAN_CLEARANCE - hips_y) / chest;
	double allowed = room < 1.0 ? std::acos(Math::clamp(room, -1.0, 1.0)) : 0.0;
	return p_reverse ? 0.0 : std::min(lean_asked * upright, allowed);
}

// ---- hands and feet

// Where the hands hold and where the feet stand this frame. `p_state` carries what the script knows: hanging, hopping, mantling (the pull-up, not the standing reach), stand_grab, time, body (the
// capsule's place), hang_mix, foot_head, palm_length, arm_reach, palm_skin, wants_feet.
Dictionary ClimbHangNative::place(const Dictionary &p_state, const Dictionary &p_ledge, const Dictionary &p_hand_ledges, const Dictionary &p_shoulders, double p_hook, double p_drop, double p_slide) const {
	ERR_FAIL_COND_V_MSG(shuffle.is_null() || feet.is_null(), Dictionary(), "ClimbHangNative: setup() was not given the shuffle and the feet.");
	bool hanging = p_state["hanging"];
	bool hopping = p_state["hopping"];
	bool mantling = p_state["mantling"];
	bool stand_grab = p_state["stand_grab"];
	double time = p_state["time"];
	double palm_length = p_state["palm_length"];
	double arm_reach = p_state["arm_reach"];
	double palm_skin = p_state["palm_skin"];
	double home = shuffle->get_home();

	Vector3 normal = p_ledge["normal"];
	Vector3 point = p_ledge["point"];
	Vector3 right = right_of(normal);
	Vector3 on_top = point - normal * (real_t)HAND_BACK;
	double base = on_top.dot(right);
	Dictionary targets, holds;
	for (int i = 0; i < 2; i++) {
		StringName side = side_name(i);
		bool has_own = p_hand_ledges.has(side);
		Dictionary own = has_own ? Dictionary(p_hand_ledges[side]) : p_ledge;
		Vector3 own_normal = own["normal"];
		Vector3 own_right = right_of(own_normal);
		Vector3 own_top = Vector3(own["point"]) - own_normal * (real_t)HAND_BACK;
		double lateral = shuffle->along(side) - base + (hanging ? regrip_shift_of(i, time) : 0.0); // (how far along the ledge from the body the hand holds)
		if (has_own) {
			lateral = i == 0 ? -home : home;
		}
		if (mantling) { // (a pull-up starts with the hands wherever the shimmy left them: they come to either side of the body in its first half second)
			lateral = Math::lerp(lateral, i == 0 ? -home : home, Math::smoothstep(0.0, 0.5, time));
		}
		Vector3 flat_wrist = (has_own ? own_top : on_top) + (has_own ? own_right : right) * (real_t)lateral + up(palm_skin); // (palm down on the top)
		Vector3 hooked_wrist = flat_wrist + own_normal * (real_t)(HAND_BACK + palm_skin + HOOK_GAP) + up(HOOK_KNUCKLE_UP - palm_skin - palm_length); // (hooked: the palm against the face, the knuckles at the lip)
		Vector3 target = flat_wrist.lerp(hooked_wrist, (real_t)p_hook) + up(hand_lift(side, hopping, hanging, time));
		Vector3 hold = target; // (where the ledge holds the hand: the reach and the lean are worked out against this, not the dropped target)
		if (p_slide > 0.0 && p_shoulders.has(side)) { // (the arms fall short of the hold: the palm slides on the platform toward the body)
			Vector3 shoulder = p_shoulders[side];
			double along = (shoulder - target).dot(-normal);
			target = target - normal * (real_t)Math::clamp(along, 0.0, SLIDE_MAX) * (real_t)p_slide;
		}
		if (p_drop > 0.0 && p_shoulders.has(side)) { // (the arms cannot reach the floor any more: the hands go down to the body's sides)
			Vector3 down = Vector3(p_shoulders[side]) + Vector3(0, -1, 0) * (real_t)arm_reach * (real_t)SIDE_REACH + right * (real_t)(i == 0 ? -1.0 : 1.0) * (real_t)SIDE_OUT;
			target = target.lerp(down, (real_t)Math::smoothstep(0.0, 1.0, p_drop));
		}
		targets[side] = target;
		holds[side] = hold;
	}
	Dictionary r;
	r["targets"] = targets;
	r["hold_targets"] = holds;
	r["feet"] = hanging || hopping || (mantling || stand_grab);
	if (!(bool)r["feet"]) {
		return r;
	}
	// The toes on the wall face: knees bent out, one foot higher; the pull-up keeps the feet on the face until they come up to the top.
	Vector3 body = p_state["body"];
	double hang_mix = p_state["hang_mix"];
	double foot_head = p_state["foot_head"];
	double base_y = body.y;
	bool in_hang = hanging || hopping;
	Dictionary foot_targets, knee_ways;
	for (int i = 0; i < 2; i++) {
		StringName side = side_name(i);
		double hang_lift = feet->height(side); // (the raised foot is the one on the side the body goes)
		double lift = in_hang ? hang_lift : Math::lerp(0.14, hang_lift, hang_mix);
		double stepped = feet->along(side) - point.dot(right); // (the feet stand on the wall: they step, re-seat and sway)
		Vector3 sway = in_hang ? feet->sway(side, time, shuffle->phase() == ClimbShuffleNative::READY ? 1.0 : 2.5) : Vector3();
		double feet_y = base_y - shimmy_lift; // (the feet stay put as the body rises for the shimmy: the knees bend)
		foot_targets[side] = Vector3(point.x, (real_t)(feet_y + lift + sway.x), point.z) + right * (real_t)(stepped + sway.z) + normal * (real_t)(HANG_FOOT_OUT + feet->out(side) + sway.y);
		Vector2 knee = feet->knee(side, time); // (the knees drift, not parallel)
		knee_ways[side] = (right * (real_t)(i == 0 ? -1.0 : 1.0) * (real_t)KNEE_SIDE * knee.x - normal * (real_t)(KNEE_INTO * (1.0 + 2.0 * (1.0 - feet->get_stance()))) + Vector3(0, 1, 0) * knee.y).normalized();
	}
	r["foot_targets"] = foot_targets;
	r["knee_ways"] = knee_ways;
	r["knee_way"] = (-normal * (real_t)0.3 + Vector3(0, 1, 0) * (real_t)0.3).normalized();
	double weight = 0.0;
	if (in_hang) {
		weight = HANG_FOOT_WEIGHT * Math::smoothstep(0.0, 0.3, time + foot_head);
	} else if (stand_grab) { // (the reach: the toes come to the wall as the body springs up it)
		weight = HANG_FOOT_WEIGHT * hang_mix;
	} else { // (pulling up: the feet stay on the wall face until the ankle reaches the top edge)
		double ankle_y = base_y + 0.14;
		weight = HANG_FOOT_WEIGHT * (1.0 - Math::smoothstep((double)point.y - 0.35, (double)point.y + 0.05, ankle_y));
	}
	r["foot_weight"] = weight;
	return r;
}

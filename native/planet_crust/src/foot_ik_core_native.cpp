#include "foot_ik_core_native.h"

#include "foot_ik_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cstdlib>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string>

using namespace godot;

namespace {
// The experiment knobs (formerly environment variables only) can be set while the game runs: FootIKV2CoreNative.set_tunable("TOE_TIP_FWD", 0.07). A set value wins over the environment.
std::map<std::string, std::string> &tunable_values() {
	static std::map<std::string, std::string> values;
	return values;
}
const char *tenv(const char *p_name) {
	const auto &values = tunable_values();
	const auto found = values.find(p_name);
	return found != values.end() ? found->second.c_str() : std::getenv(p_name);
}
// constants of foot_ik_v2_modifier.gd
const double SUPPORT_STEP = 0.02, SUPPORT_RATE = 0.3, SUPPORT_TOLERANCE = 0.03, SUPPORT_MIN_PLANT = 0.9, SINK_MIN = 0.04, SINK_MAX = 0.25;
const double SLOPE_ALIGN_BOOST = 0.6; // how far a part-planted foot is brought to a slope's surface (1 = as fully planted)
const double LEDGE_DROP = 0.25, LEDGE_PROBED = 0.16, BODY_LAG_SNAP = 0.4, MOVING_HOLD_SECONDS = 0.3, LOCK_AFTER_SECONDS = 0.3, CORRECTION_STEP = 0.03, UP_HALF_LIFE = 0.05, TILT_HALF_LIFE = 0.06, PELVIS_ACCEL = 20.0, LANDING_MIN_SPEED = 1.5, LANDING_ABSORB = 0.6, LANDING_MAX_SPEED = 2.0, MAX_LANDING_DIP = 0.10, LANDING_SECONDS = 0.35, LANDING_FAST_SECONDS = 0.6, LANDING_MIN_AIRTIME = 0.1, KNEE_FOLLOWS_FOOT = 0.1;
static double toe_tip_forward() {
	const char *e = tenv("TOE_TIP_FWD"); // (the shoe reaches ~8.5 cm past the toe bone, the toe cap included: the 6 cm of the first version left the front 2.5 cm of the shoe out of every check and it stood in the riser, the user saw it on the stairs walk up; with 3.5 cm the swing toe clipped a riser the traces saw as clear)
	return e != nullptr ? std::atof(e) : 0.085;
}
#define TOE_TIP_FORWARD toe_tip_forward()
static bool look_stance_gate_off() {
	const char *e = tenv("LOOK_STANCE"); // (a foot moving back or still relative to the body is stance whatever its plant weight reads; LOOK_STANCE=0 for the old rule, 1 for the blanket slow-foot rule without the landing exception)
	return !(e != nullptr && e[0] == '0');
}
static double toe_cap_drop() {
	const char *e = tenv("TOE_CAP_DROP");
	return e != nullptr ? std::atof(e) : 0.0;
}
#define TOE_CAP_DROP toe_cap_drop()
const double TOE_CAP_DROP_UNUSED = 0.0; // (8 mm lifted every planted foot a centimetre and it floated more than the toe cap clipped: off)
const double LOOK_CLIP_DOWN = 0.025, LOOK_DOWN_REACH = 0.12;
const double PIVOT_STEP_MAX = 0.32; // (a support foot left on the tread below the body by two steps still pivots on its toe)
const double LOOK_DOWN_PLANT = 0.9, LOOK_DOWN_FALL_RATE = 0.04;
const double ZONE_FADE_FROM = 0.14, ZONE_FADE_TO = 0.20;
const double LEVEL_TOLERANCE = 0.03, SOFT_PELVIS_DROP = 0.10, STANCE_SHIFT_STEP = 0.05, STANCE_RELEASE_SPEED = 0.6, STANCE_ENTER_SPEED = 4.0;
const double RISER_PENETRATION = 0.04, TOE_CLEAR_DEPTH = 0.06, TOE_CLEAR_STEP = 0.08, SOLE_GAP_TOLERANCE = 0.001, RISER_RETREAT_STEP = 0.012, JUMP_SPEED_EPSILON = 0.5;
const double FOLD_START = 0.2, FOLD_FULL = 0.45;
const double CLIP_SWING_FORWARD = 1.5, CLIP_SWING_MIN_BODY_SPEED = 0.3, CLIP_SWING_STEP = 0.04, CLIP_SWING_STEP_MAX = 0.15; // m/s forward of the body (and m of step) from which the animated ankle is the clip's swing
const double PIVOT_RELEASE_DEG = 8.0; // the most the applied toe pitch lets go in one 1/60 s frame
const double PIVOT_TOE_DROP = 0.015; // how far the front of a toe-down foot reaches under the tip point (the real shoe, measured with the lab's mesh clearance: 0 sank the toe 2.5 cm into the tread, 2.5 cm left it 2 cm above)
const double PIVOT_MIN_FLOAT = 0.01, PIVOT_MAX_FLOAT = 0.14, PIVOT_MAX_DEG = 40.0, PIVOT_UP_DEG_PER_S = 360.0, PIVOT_DOWN_DEG_PER_S = 240.0; // a toe floating 1-14 cm above a flat tread is pitched down, at most 40 degrees
const double LOOK_STEP = 0.02, LOOK_MAX = 0.36, LOOK_MAX_RISE = 0.30, LOOK_RISE_ALLOW = 0.6, LOOK_SWING_FORWARD = 0.3, LOOK_TOE_AHEAD = 0.20, LOOK_RISER_JUMP = 0.04, LOOK_LAND_MAX = 0.0, LOOK_RISE_RATE = 0.03, LOOK_FALL_RATE = 0.012; // the swing foot's look-ahead for a riser: probes every 2 cm up to 0.36 m past the toe, a step up to 0.30 m
const double HOLD_STOP_SECONDS = 0.09; // how long the capsule must have been still before the walking pelvis cap and rate are lifted for a leg that cannot reach its ground

const double POLE_TURN_DEG = 14.0; // the most the knee's bend direction turns about the leg line in one frame
const int RELEASE_WINDOW_FRAMES = 4; // frames after a release in which the correction turn is limited
const double CORRECTION_TURN_DEG = 20.0; // the most the IK's correction of a leg bone turns in one frame
const double PIN_MIN_FEET = 0.18, PLANT_FADE_START = 0.03, TOE_TIP_REACH = 0.10, PLANT_FADE_END = 0.14, PLANT_RATE = 8.0, PLANT_RELEASE_BELOW = 0.02;
const double PELVIS_REACH_MARGIN = 0.012, PELVIS_PLANTED_TOLERANCE = 0.05;
const int SOLE_SINK_SAMPLES = 40, SOLE_SINK_ATTEMPTS = 2, RISER_MAX_RETREATS = 4, CLEAR_ATTEMPTS = 12;
const double CLEAR_RISE_RATE = 0.05, HOLD_RELEASE = 0.03, HOLD_STEP = 0.02; // m per 60 Hz frame: the most a toe is lifted out of a riser, the hold given back, m of one hold step

double smoothstep_d(double e0, double e1, double x) {
	const double t = Math::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}
double move_toward_d(double a, double b, double d) {
	return std::abs(b - a) <= d ? b : a + (b > a ? 1.0 : -1.0) * d;
}
inline int frames() {
	return (int)Engine::get_singleton()->get_physics_frames();
}
inline Vector3 up() {
	return Vector3(0, 1, 0);
}
} // namespace

void FootIKV2CoreNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("process", "skeleton", "owner", "delta"), &FootIKV2CoreNative::process);
	ClassDB::bind_method(D_METHOD("reset"), &FootIKV2CoreNative::reset);
	ClassDB::bind_static_method("FootIKV2CoreNative", D_METHOD("set_tunable", "name", "value"), &FootIKV2CoreNative::set_tunable);
	ClassDB::bind_static_method("FootIKV2CoreNative", D_METHOD("clear_tunables"), &FootIKV2CoreNative::clear_tunables);
}

void FootIKV2CoreNative::set_tunable(const String &p_name, double p_value) {
	tunable_values()[std::string(p_name.utf8().get_data())] = std::to_string(p_value);
}

void FootIKV2CoreNative::clear_tunables() {
	tunable_values().clear();
}

void FootIKV2CoreNative::reset() {
	walk_anchor.clear();
	walk_offset.clear();
	walk_frame.clear();
	dicts_ready = false;
	body_bone_indices.clear();
	body_bones_skeleton = nullptr;
	frame_cache = -1;
}

Vector3 FootIKV2CoreNative::get_vec(const Dictionary &p_dict, const StringName &p_side, const Vector3 &p_default) const {
	return p_dict.get(p_side, p_default);
}

int FootIKV2CoreNative::leg_index(const StringName &p_side) const {
	for (size_t i = 0; i < legs.size(); i++) {
		if (legs[i].side == p_side) {
			return (int)i;
		}
	}
	return -1;
}

#define GETD(name, var) P.var = owner->get(name)

void FootIKV2CoreNative::read_settings() {
	GETD("enabled", enabled);
	GETD("foot_lock", foot_lock);
	GETD("max_knee_flexion_deg", max_knee_flexion_deg);
	GETD("max_hip_swing_deg", max_hip_swing_deg);
	GETD("joint_speed_deg", joint_speed_deg);
	GETD("ground_mask", ground_mask);
	GETD("fallback_floor_max_angle_deg", fallback_floor_max_angle_deg);
	GETD("max_surface_drop", max_surface_drop);
	GETD("ray_up", ray_up);
	GETD("ray_down", ray_down);
	GETD("ankle_height", ankle_height);
	GETD("weight", weight);
	GETD("max_pelvis_drop", max_pelvis_drop);
	GETD("moving_pelvis_drop", moving_pelvis_drop);
	GETD("still_speed", still_speed);
	GETD("jump_counts_as_moving", jump_counts_as_moving);
	GETD("body_smooth", body_smooth);
	GETD("body_follow_rate", body_follow_rate);
	GETD("body_max_lag", body_max_lag);
	GETD("support_snap", support_snap);
	GETD("support_search", support_search);
	GETD("pelvis_attack_speed", pelvis_attack_speed);
	GETD("moving_pelvis_rate", moving_pelvis_rate);
	GETD("pelvis_release_speed", pelvis_release_speed);
	GETD("max_stance_shift", max_stance_shift);
	GETD("reach_when_still", reach_when_still);
	GETD("reach_when_moving", reach_when_moving);
	GETD("stretch_when_moving", stretch_when_moving);
	GETD("ramp_recent", ramp_recent);
	GETD("input_held", input_held);
	GETD("turning", turning);
	GETD("sink_on_stretch", sink_on_stretch);
	GETD("plant_fade", plant_fade);
	GETD("reach_clamp_plant_min", reach_clamp_plant_min);
	GETD("ground_filter", ground_filter);
	GETD("max_lift", max_lift);
	player_body = owner->get("player_body");
	ledge = owner->get("ledge");
	host_node = nullptr;
	if (player_body != nullptr) {
		Node *body_node = Object::cast_to<Node>(player_body);
		host_node = body_node != nullptr ? body_node->get_parent() : nullptr;
	}
	delta_physics = owner->get_physics_process_delta_time();
	hips_bone = owner->get("_hips_bone");
	if (dicts_ready) { // the shell never replaces its Dictionaries: they are fetched once
		return;
	}
	dicts_ready = true;
	debug_target = owner->get("debug_target");
	debug_skip_reason = owner->get("debug_skip_reason");
	debug_ground_normal = owner->get("debug_ground_normal");
	debug_animated_ankle = owner->get("debug_animated_ankle");
	debug_ground = owner->get("debug_ground");
	debug_surface = owner->get("debug_surface");
	debug_solve = owner->get("debug_solve");
	debug_reach_check = owner->get("debug_reach_check");
	debug_state = owner->get("debug_state");
	debug_stepping = owner->get("debug_stepping");
	debug_align = owner->get("debug_align");
	debug_support_shift = owner->get("debug_support_shift");
	debug_plant_weight = owner->get("debug_plant_weight");
	debug_stance_shift = owner->get("debug_stance_shift");
	debug_stance_plan = owner->get("debug_stance_plan");
	debug_toe_lift = owner->get("debug_toe_lift");
	debug_look_lift = owner->get("debug_look_lift");
	final_pose = owner->get("final_pose");
	sole_dict = owner->get("_sole");
	base_dict = owner->get("_base");
	hips_bone = owner->get("_hips_bone");
}

void FootIKV2CoreNative::read_legs() {
	legs.clear();
	const Dictionary legs_dict = owner->get("_legs");
	const Array keys = legs_dict.keys();
	for (int i = 0; i < keys.size(); i++) {
		const StringName side = keys[i];
		const Dictionary d = legs_dict[side];
		Leg leg;
		leg.side = side;
		leg.hip = d["hip"];
		leg.knee = d["knee"];
		leg.foot = d["foot"];
		leg.toe = d["toe"];
		leg.toe_depth = d["toe_depth"];
		leg.upper = d["upper"];
		leg.lower = d["lower"];
		leg.rest_pole = d["rest_pole"];
		leg.sole_local = d["sole_local"];
		leg.heel_local = d["heel_local"];
		leg.sole = sole_dict.has(side) ? (Object *)sole_dict[side] : nullptr;
		legs.push_back(leg);
	}
	base.resize(legs.size());
}

void FootIKV2CoreNative::process(Skeleton3D *p_skeleton, Node *p_owner, double p_delta) {
	skel = p_skeleton;
	owner = p_owner;
	if (skel == nullptr || owner == nullptr) {
		return;
	}
	if (hold_release.is_null()) {
		hold_release.instantiate();
		stepper.instantiate();
		lock.instantiate();
		limiter.instantiate();
		smoother.instantiate();
		ground.instantiate();
		knee_hint.instantiate();
	}
	read_settings();
	read_legs();
	if (legs.empty()) {
		return;
	}
	if (P.enabled) {
		owner->set("debug_last_frame", frames());
		owner->set("debug_passes", (int)owner->get("debug_passes") + 1);
		take_snapshot();
		if (pelvis_drop + body_lag > 0.0005 && hips_bone >= 0) {
			skel->set_bone_global_pose(hips_bone, hips_base);
		}
		for (size_t i = 0; i < legs.size(); i++) {
			place_foot((int)i);
		}
		limit_correction_turn();
	}
	publish_final_poses();
	owner->set("_is_moving", is_moving);
	owner->set("debug_pelvis_drop", pelvis_drop);
	(void)p_delta;
}

void FootIKV2CoreNative::publish_final_poses() {
	owner->set("final_frame", frames());
	const Transform3D to_world = skel->get_global_transform();
	owner->set("final_basis", to_world.basis);
	for (const Leg &leg : legs) {
		for (int bone : { leg.hip, leg.knee, leg.foot, leg.toe }) {
			if (bone >= 0) {
				final_pose[bone] = to_world * skel->get_bone_global_pose(bone);
			}
		}
	}
	if (body_bones_skeleton != skel || body_bone_indices.empty()) {
		body_bone_indices.clear();
		body_bones_skeleton = skel;
		const char *roles[] = { "Hips", "Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm" };
		for (const char *role : roles) {
			const StringName bone_name = player_body != nullptr ? (StringName)player_body->call("resolve_bone_name", StringName(role)) : StringName(role);
			body_bone_indices.push_back(skel->find_bone(String(bone_name)));
		}
	}
	for (int bone : body_bone_indices) {
		if (bone >= 0) {
			final_pose[bone] = to_world * skel->get_bone_global_pose(bone);
		}
	}
}

void FootIKV2CoreNative::take_snapshot() {
	const int current = frames();
	if (current == frame_cache) {
		return;
	}
	frame_cache = current;
	base_dict.clear();
	for (size_t i = 0; i < legs.size(); i++) {
		const Leg &leg = legs[i];
		base[i].hip = skel->get_bone_global_pose(leg.hip);
		base[i].knee = skel->get_bone_global_pose(leg.knee);
		base[i].foot = skel->get_bone_global_pose(leg.foot);
		anim_local.resize(legs.size());
		anim_local[i] = { skel->get_bone_pose_rotation(leg.hip), skel->get_bone_pose_rotation(leg.knee), skel->get_bone_pose_rotation(leg.foot) };
	}
	update_pelvis_drop();
	for (size_t i = 0; i < legs.size(); i++) {
		Dictionary d;
		d["hip"] = base[i].hip;
		d["knee"] = base[i].knee;
		d["foot"] = base[i].foot;
		base_dict[legs[i].side] = d;
	}
}

void FootIKV2CoreNative::update_pelvis_drop() {
	CharacterBody3D *host = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
	const double delta = delta_physics;
	bool moving = host != nullptr && Vector2(host->get_velocity().x, host->get_velocity().z).length() > P.still_speed;
	moving_hold = moving ? MOVING_HOLD_SECONDS : std::max(moving_hold - delta, 0.0);
	still_for = (moving || P.input_held) ? 0.0 : still_for + delta;
	const bool ledge_stepping = ledge != nullptr ? (bool)ledge->get("stepping") : false;
	const bool really_moving = moving;
	moving = moving || moving_hold > 0.0 || ledge_stepping; // a stair step stalls the capsule
	const bool hold_only = moving && !really_moving && !ledge_stepping && !P.input_held; // (the capsule has stopped: only the 0.3 s hold keeps `moving` set)
	const bool really_stopped = hold_only && still_for >= HOLD_STOP_SECONDS; // (not paused for a few frames)
	bool jumpish = false;
	if (P.jump_counts_as_moving) {
		if (host != nullptr && (!host->is_on_floor() || std::abs(host->get_velocity().y) > JUMP_SPEED_EPSILON)) {
			moving = true;
			jumpish = true;
		}
		AnimationPlayer *anim = player_body != nullptr ? Object::cast_to<AnimationPlayer>((Object *)player_body->get("anim_player")) : nullptr;
		if (anim != nullptr && String(anim->get_current_animation()).contains("jump")) {
			moving = true;
			jumpish = true;
			if (String(anim->get_current_animation()).contains("land") && host != nullptr &&
					hold_release->rests(host, P.still_speed, debug_solve, debug_state, debug_ground_normal)) {
				moving = false;
				jumpish = false;
			}
		}
	}
	is_moving = moving;
	hold_release->blend_walk(moving, delta);
	update_body_lag(host, jumpish, delta);
	double needed = plan_stance(moving, delta);
	needed = std::max(needed - body_lag, 0.0);
	stretch_hold = moving ? 0.0 : stretch_hold;
	bool stretched = false;
	bool hold_stretch = false;
	for (size_t li = 0; li < legs.size(); li++) {
		const Leg &leg = legs[li];
		const Dictionary solved = debug_solve.get(leg.side, Dictionary());
		const bool stepping_leg = (bool)debug_stepping.get(leg.side, false);
		if (hold_only && !jumpish && (double)plant_weight.get(leg.side, 1.0) >= 0.9 && String(debug_state.get(leg.side, "")) == "stretched") {
			hold_stretch = true;
		}
		// a planted leg that cannot reach its ground while walking (a ramp's trailing foot) lowers the pelvis by the shortfall, as when standing; the
		// open-loop estimate of the drop alone let it come back up under a foot that was still 13 cm short
		if (moving && (P.stretch_when_moving || P.sink_on_stretch) && (double)plant_weight.get(leg.side, 1.0) >= 0.9 && String(debug_state.get(leg.side, "")) == "stretched") {
			stretch_hold = std::max(stretch_hold, pelvis_drop + (double)solved.get("residual", 0.0));
		}
		if (!moving && String(debug_state.get(leg.side, "")) == "stretched") {
			stretched = !stepping_leg || stretched;
			double candidate = pelvis_drop + (double)solved.get("residual", 0.0);
			if (stepping_leg) { // the stepper lags the foot behind its target, so its residual is not the reach: use how far the FINAL target (after the resample and toe clearance) is past the leg
				candidate = pelvis_drop + final_shortfall[li];
			}
			stretch_hold = std::max(stretch_hold, candidate);
		}
	}
	Array leg_solves;
	leg_solves.push_back(debug_solve.get(StringName("left"), Dictionary()));
	leg_solves.push_back(debug_solve.get(StringName("right"), Dictionary()));
	stretch_hold = hold_release->update(stretch_hold, pelvis_drop, leg_solves, stretched || hold_stretch,skel->get_global_transform().basis.get_euler().y, delta);
	needed = std::min(std::max(needed, stretch_hold), P.max_pelvis_drop);
	// A planted leg that cannot reach its ground in the 0.3 s after the capsule stopped (walk -> idle blend on the 45 degree ramp: the foot hung 6.6 cm up for ~67 ms, found by the
	// 120 Hz hop replay, AGENT_TASKS/113) gets the standing pelvis rules, not the walking cap and rate.
	const bool standing_rules = hold_stretch;
	if (moving && !standing_rules) {
		needed = std::min(needed, P.moving_pelvis_drop);
	}
	const bool fast_attack = hold_stretch && really_stopped; // (the faster pelvis rate: a leg that cannot reach its ground right after a stop)
	hold_stretch_left = hold_stretch ? 0.1 : std::max(hold_stretch_left - delta, 0.0);
	if (hold_only && hold_stretch_left > 0.0) {
		needed = std::max(needed, std::min(pelvis_drop, P.max_pelvis_drop)); // (not let go again while the leg is still short: it went down, up and down again)
	}
	// Landing: the capsule stops dead from the fall speed in one frame (3 m/s -> 0 was a visible snap in the lab's jump, AGENT_TASKS/098), so the pelvis keeps
	// going down at a share of that speed and stops at the pelvis acceleration: the knees take the landing. The dip then fades out over LANDING_SECONDS.
	if (host != nullptr) {
		const bool on_floor = host->is_on_floor();
		airborne_for = on_floor ? (was_floor ? 0.0 : airborne_for) : airborne_for + delta;
		if (on_floor && !was_floor && airborne_for >= LANDING_MIN_AIRTIME) {
			landing_fast_left = LANDING_FAST_SECONDS; // any touchdown (a jump onto a stair): the pelvis re-adjusts at the standing speeds, not the 0.25 m/s of walking
		}
		if (on_floor && !was_floor && last_vy < -LANDING_MIN_SPEED) {
			const double v = std::min(-last_vy * LANDING_ABSORB, LANDING_MAX_SPEED);
			landing_kick = v; // applied from the NEXT frame: the capsule's own last fall step is already in this one
			landing_dip = std::min(v * v / (2.0 * PELVIS_ACCEL), MAX_LANDING_DIP);
			landing_left = LANDING_SECONDS;
		}
		was_floor = on_floor;
		last_vy = host->get_velocity().y;
	}
	if (landing_kick > 0.0 && landing_left < LANDING_SECONDS) {
		pelvis_speed = std::max(pelvis_speed, landing_kick);
		landing_kick = 0.0;
	}
	if (landing_left > 0.0) {
		needed = std::min(std::max(needed, landing_dip * landing_left / LANDING_SECONDS), P.max_pelvis_drop);
		landing_left = std::max(landing_left - delta, 0.0);
	}
	const bool landing_fast = landing_fast_left > 0.0;
	landing_fast_left = std::max(landing_fast_left - delta, 0.0);
	const double attack = (moving && !landing_fast && !fast_attack) ? P.moving_pelvis_rate : P.pelvis_attack_speed;
	const double release = (moving && !jumpish && !landing_fast) ? P.moving_pelvis_rate : P.pelvis_release_speed;
	// The speed limits above still hold, but the speed now builds up and dies away at PELVIS_ACCEL instead of starting at once at the full rate
	// (a 20 cm dip on a 30 degree ramp began at 1.5 m/s on one frame: a lurch, AGENT_TASKS/098); the speed is also kept low enough to stop at `needed`.
	const double error = needed - pelvis_drop;
	const double top = error > 0.0 ? attack : release;
	const double wanted_speed = (error > 0.0 ? 1.0 : -1.0) * std::min(top, std::sqrt(2.0 * PELVIS_ACCEL * std::abs(error)));
	pelvis_speed = move_toward_d(pelvis_speed, wanted_speed, PELVIS_ACCEL * delta);
	const double stepped = pelvis_drop + pelvis_speed * delta;
	if ((error > 0.0 && stepped >= needed) || (error < 0.0 && stepped <= needed) || error == 0.0) {
		pelvis_drop = needed;
		pelvis_speed = 0.0;
	} else {
		pelvis_drop = stepped;
	}
	owner->set("debug_pelvis_drop", pelvis_drop);
	if (hips_bone < 0) {
		return;
	}
	hips_base = skel->get_bone_global_pose(hips_bone);
	const double total_drop = pelvis_drop + body_lag;
	if (total_drop <= 0.0005) {
		return;
	}
	const Vector3 shift = -(skel->get_global_transform().basis.inverse().xform(up())).normalized() * (real_t)total_drop;
	hips_base.origin += shift;
	for (size_t i = 0; i < legs.size(); i++) {
		base[i].hip.origin += shift;
		base[i].knee.origin += shift;
		base[i].foot.origin += shift;
	}
}

void FootIKV2CoreNative::update_body_lag(CharacterBody3D *p_host, bool p_jumpish, double p_delta) {
	if (!P.body_smooth || p_host == nullptr) {
		body_lag = 0.0;
		smoothed_y = std::numeric_limits<double>::quiet_NaN();
		owner->set("debug_body_lag", 0.0);
		return;
	}
	const double root_y = p_host->get_global_position().y;
	if (std::isnan(smoothed_y) || p_jumpish || std::abs(root_y - smoothed_y) > BODY_LAG_SNAP) {
		smoothed_y = smoother->reset(root_y);
	} else {
		smoothed_y = smoother->follow(root_y, p_delta, P.body_follow_rate, P.body_max_lag);
	}
	body_lag = root_y - smoothed_y;
	owner->set("debug_body_lag", body_lag);
}

double FootIKV2CoreNative::plan_stance(bool p_moving, double p_delta) {
	const Transform3D to_world = skel->get_global_transform();
	double worst = 0.0;
	for (size_t i = 0; i < legs.size(); i++) {
		const StringName side = legs[i].side;
		double chosen = 0.0;
		double drop = foot_drop(to_world, (int)i, 0.0);
		Array tried;
		Array first;
		first.push_back(0.0);
		first.push_back(drop);
		tried.push_back(first);
		debug_stance_plan[side] = tried;
		const double current = stance_shift.get(side, 0.0);
		if (!p_moving && drop > SOFT_PELVIS_DROP && current > 0.0) {
			const double keep = foot_drop(to_world, (int)i, current);
			if (keep <= SOFT_PELVIS_DROP) {
				chosen = current;
				drop = keep;
			}
		}
		if (!p_moving && drop > SOFT_PELVIS_DROP && P.max_stance_shift > 0.0) {
			double best_drop = drop;
			double shift = STANCE_SHIFT_STEP;
			while (shift <= P.max_stance_shift + 0.0001) {
				const double candidate = foot_drop(to_world, (int)i, shift);
				Array entry;
				entry.push_back(shift);
				entry.push_back(candidate);
				tried.push_back(entry);
				if (candidate < best_drop) {
					best_drop = candidate;
					chosen = shift;
				}
				if (candidate <= SOFT_PELVIS_DROP) {
					break;
				}
				shift += STANCE_SHIFT_STEP;
			}
			drop = best_drop;
		}
		// (a foot that has to step in at a stop on the top of a ramp walks there: the whole 0.22 m in one frame flung the knee sideways)
		if (P.ramp_recent) {
			chosen = std::min(chosen, current + 1.2 * p_delta);
		} else if (chosen > current + STANCE_ENTER_SPEED * p_delta && ((String(debug_state.get(side, "")) == "at_target" && (double)plant_weight.get(side, 1.0) >= SUPPORT_MIN_PLANT) || current > 0.0)) {
			// (only a foot that stands on its target with the leg at full stretch, or one whose shift was already easing out and is asked for the whole step again: those were let go in one frame; a lifted foot must get there at once)
			// (the same everywhere: on the 45 degree ramp the idle's breathing took the foot past the point where the pelvis plan wanted a step in, and the whole 0.2 m came in ONE frame: the left leg
			// turned 60 degrees and the foot moved 0.4 m at 2.62 s of the idle replay, found by video review, AGENT_TASKS/113. The pelvis plan follows the shift the foot really has)
			chosen = current + STANCE_ENTER_SPEED * p_delta;
			drop = foot_drop(to_world, (int)i, chosen);
		}
		const double held = std::max(chosen, current - STANCE_RELEASE_SPEED * p_delta);
		stance_shift[side] = held;
		debug_stance_shift[side] = held;
		worst = std::max(worst, drop);
	}
	return std::min(worst, P.max_pelvis_drop);
}

Vector3 FootIKV2CoreNative::inward(const Vector3 &p_ankle, const Vector3 &p_hip) {
	const Vector3 flat(p_hip.x - p_ankle.x, 0.0f, p_hip.z - p_ankle.z);
	return flat.length_squared() > 0.000001 ? flat.normalized() : Vector3();
}

double FootIKV2CoreNative::foot_drop(const Transform3D &p_to_world, int p_leg, double p_shift) {
	if (P.max_pelvis_drop <= 0.0) {
		return 0.0;
	}
	const Leg &leg = legs[p_leg];
	const Pose3 &b = base[p_leg];
	const Vector3 animated_ankle = p_to_world.xform(b.foot.origin);
	if (animated_ankle.y - p_to_world.origin.y > P.ankle_height + PELVIS_PLANTED_TOLERANCE) {
		return 0.0;
	}
	const Vector3 hip_world = p_to_world.xform(b.hip.origin);
	Vector3 sample = animated_ankle + inward(animated_ankle, hip_world) * (real_t)p_shift;
	sample.y -= (real_t)(pelvis_drop + body_lag);
	const Dictionary hit = ground_hit(sample, hip_world);
	if (hit.is_empty() || !is_walkable(hit["normal"])) {
		return 0.0;
	}
	const Vector3 hit_position = hit["position"];
	const Vector3 hit_normal = hit["normal"];
	Vector3 target = hit_position + hit_normal * (real_t)P.ankle_height;
	const Dictionary again = ground_hit(target, hip_world);
	if (!again.is_empty() && is_walkable(again["normal"])) {
		const Vector3 again_position = again["position"];
		const double moved = (double)again_position.y - (double)hit_position.y;
		if (std::abs(moved) >= 0.005) {
			target = again_position + (Vector3)again["normal"] * (real_t)P.ankle_height;
		}
	}
	// Level flat floor while walking: place_foot keeps the animated ankle and only lifts it as far as the sole needs not to go under the floor (`keeps`). The pelvis must be planned
	// against that same target: planned against "ground + ankle height" it dropped 2 cm on average (5 cm at a toe-off) for a foot that was never going there, and the knees paid for it
	// (Kimodo Walk_A on a flat floor: 152 -> 137 degrees, AGENT_TASKS/098).
	if (is_moving && hit_normal.y >= 0.999 && std::abs((double)hit_position.y - (double)p_to_world.origin.y) < 0.03 && toe_on_flat(p_leg)) { // (the very condition of place_foot's `keeps`: on a tread edge the toe is over the riser and the foot gets the classic target)
		target = animated_ankle + up() * (real_t)std::max(0.0, -lowest_sole_offset(p_leg, p_to_world) - ((double)animated_ankle.y - (double)hit_position.y));
	}
	const Vector3 to_hip = hip_world - animated_ankle.lerp(target, (real_t)P.weight);
	const double reach = leg.upper + leg.lower - PELVIS_REACH_MARGIN;
	const double excess = (double)to_hip.length_squared() - reach * reach;
	if (excess <= 0.0) {
		return 0.0;
	}
	const double discriminant = (double)to_hip.y * (double)to_hip.y - excess;
	return discriminant < 0.0 ? (double)to_hip.y : (double)to_hip.y - std::sqrt(discriminant);
}

bool FootIKV2CoreNative::is_swinging(const Vector3 &p_animated_ankle, double p_ground_y, double p_floor_y) const {
	return (p_animated_ankle.y - p_ground_y > P.max_lift) && (p_animated_ankle.y - p_floor_y > P.ankle_height + PELVIS_PLANTED_TOLERANCE);
}

void FootIKV2CoreNative::note_released(const StringName &p_side) {
	if (is_moving) {
		Dictionary record;
		record["frame"] = frames();
		record["start"] = Vector3();
		record["end"] = Vector3();
		corr_last[p_side] = record;
	}
}

// A foot given up to the animation while moving: the correction it had until now (6-16 cm at a toe-off of a jog or sprint, found by the planet soak,
// AGENT_TASKS/093) eases out at CORRECTION_STEP per 1/60 s instead of vanishing in one frame. False when there is nothing to ease.
bool FootIKV2CoreNative::ease_release(int p_leg, const Vector3 &p_animated_local) {
	const StringName side = legs[p_leg].side;
	Dictionary held = corr_last.get(side, Dictionary());
	if (!is_moving || held.is_empty() || (int)held["frame"] < frames() - 1) {
		return false;
	}
	const Vector3 last = held["end"];
	if (last.length() <= 0.001) {
		return false;
	}
	if ((int)held["frame"] == frames()) { // already eased this frame (a second call must not step again)
		solve(p_leg, p_animated_local + last);
		return true;
	}
	const Vector3 eased = last - last.normalized() * (real_t)std::min((double)last.length(), (CORRECTION_STEP * delta_physics * 60.0));
	held["start"] = last;
	held["end"] = eased;
	held["frame"] = frames();
	corr_last[side] = held;
	solve(p_leg, p_animated_local + eased);
	return true;
}

// A foot the animation holds planted while the body walks a ramp stays where it was put down (x, z): the clip's stance travel never matches the ground speed exactly,
// so the planted foot rode the body forward by 20-50% of its travel and was dragged back at its lift (measured in the lab, AGENT_TASKS/098). It lets go when the
// animation lifts it, when it falls too far from the animation or when the leg would be stretched; the distance to the animation then closes over WALK_RELEASE_SECONDS.
Vector3 FootIKV2CoreNative::walk_held(const StringName &p_side, const Vector3 &p_animated, const Vector3 &p_hip, double p_reach) {
	const double MAX_APART = 0.30, REACH_FRACTION = 0.97, WALK_RELEASE_SECONDS = 0.12;
	CharacterBody3D *host = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
	const bool on_ramp = host != nullptr && host->is_on_floor() && host->get_floor_normal().y < 0.99f; // (the lead-in on the flat, with the ramp clip already playing, keeps the plain animation)
	if (!(P.stretch_when_moving && is_moving && on_ramp)) {
		walk_anchor.erase(p_side);
		walk_offset.erase(p_side);
		return p_animated;
	}
	const bool planted = (double)plant_state.get(p_side, 0.0) >= (walk_anchor.has(p_side) ? 0.9 : 0.2); // (holds from mid-landing, the foot already comes down where it will stay)
	Vector3 offset = walk_offset.get(p_side, Vector3());
	const int frame_now = frames();
	const bool fresh = (int)walk_frame.get(p_side, -1) != frame_now; // (place_foot may run more than once a frame)
	walk_frame[p_side] = frame_now;
	if (planted) {
		if (!walk_anchor.has(p_side)) {
			walk_anchor[p_side] = p_animated + Vector3(offset.x, 0, offset.z); // keeps the foot where it is now
			offset = Vector3();
			walk_offset.erase(p_side);
		}
		const Vector3 a = walk_anchor[p_side];
		const double apart = Vector2(a.x - p_animated.x, a.z - p_animated.z).length();
		const double stretch = p_hip.distance_to(Vector3(a.x, p_animated.y, a.z));
		if (apart <= MAX_APART && stretch <= p_reach * REACH_FRACTION) {
			return Vector3(a.x, p_animated.y, a.z);
		}
		offset = Vector3(a.x - p_animated.x, 0, a.z - p_animated.z);
		walk_anchor.erase(p_side);
	} else if (walk_anchor.has(p_side)) {
		const Vector3 a = walk_anchor[p_side];
		offset = Vector3(a.x - p_animated.x, 0, a.z - p_animated.z);
		walk_anchor.erase(p_side);
	}
	if (fresh) {
		offset *= (real_t)std::exp(-delta_physics / WALK_RELEASE_SECONDS);
	}
	if (offset.length_squared() < 1e-8f) {
		walk_offset.erase(p_side);
		return p_animated;
	}
	walk_offset[p_side] = offset;
	return p_animated + offset;
}

// Where the ankle goes for a ground point and its normal. Along a normal (ground + normal * ankle height) the ankle of a foot on a ramp is also pushed DOWN the slope (7 cm at 45 degrees),
// and the resample pass then pushed it again: the foot landed 14 cm behind the animation, a step back in the 9 frames of each landing (AGENT_TASKS/098, measured per frame).
// While a ramp is walked the ankle keeps the animation's x and z and takes the height that puts its sole on the slope.
Vector3 FootIKV2CoreNative::ankle_target(const Vector3 &p_ground, const Vector3 &p_normal, const Vector3 &p_animated) const {
	if (P.stretch_when_moving && is_moving && p_normal.y < 0.99f && p_normal.y > 0.3f) {
		return Vector3(p_animated.x, p_ground.y + (real_t)(P.ankle_height / p_normal.y), p_animated.z);
	}
	return p_ground + p_normal * (real_t)P.ankle_height;
}

// How far a swinging foot must be raised NOW so that it clears a riser ahead, gradually: the toe may be LOOK_RISE_ALLOW m under the tread ahead per metre it still has to
// travel to it, so the lift grows from 0 (the riser LOOK_MAX away) to the step's full height (the toe at it), at the walking speed instead of in one frame. Before, the toe
// went into the riser and clear_toe lifted the foot by the penetration in a frame or two (a 6-10 cm hop; the video review of the stairs walk, AGENT_TASKS/113).
double FootIKV2CoreNative::swing_look_lift(int p_leg, const Vector3 &p_animated_ankle, const Vector3 &p_hip_world) {
	const StringName p_side = legs[p_leg].side;
	const char *off = tenv("LOOK_LIFT"); // (experiment switch: LOOK_LIFT=0 turns the look-ahead off for a comparison)
	if (!is_moving || (off != nullptr && off[0] == '0')) {
		return 0.0;
	}
	const char *stance_env = tenv("LOOK_STANCE");
	const bool landing_aware = stance_env == nullptr || (stance_env[0] != '0' && stance_env[0] != '1'); // (a slow foot whose clip ankle is still above the tread is LANDING, not stance: with the blanket rule the foot coming down beside a riser got no lift, clipped its toe into it and was snapped onto the next tread the frame after, 7 cm up)
	const bool slow_foot = (double)clip_forward.get(p_side, 0.0) <= LOOK_SWING_FORWARD;
	if (!landing_aware && ((double)plant_state.get(p_side, 1.0) >= LOOK_DOWN_PLANT || look_stance_gate_off()) && slow_foot) {
		return 0.0; // a foot that is down stays down
	}
	if (landing_aware && (double)plant_state.get(p_side, 1.0) >= LOOK_DOWN_PLANT && slow_foot) {
		return 0.0;
	}
	CharacterBody3D *host = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
	if (host == nullptr) {
		return 0.0;
	}
	Vector3 forward = host->get_velocity();
	forward.y = 0.0f;
	if (forward.length() < 0.3f) {
		return 0.0;
	}
	forward = forward.normalized();
	// The toe tip of the clip's own pose (a swing foot is pitched toe-down by up to ~45 degrees: the flat-sole height put the tip 6 cm into the tread in the first try).
	const Leg &leg = legs[p_leg];
	const Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
	const Vector3 sole_dir = foot_pose.basis.xform(leg.sole_local).normalized();
	const Transform3D to_world = skel->get_global_transform();
	const Vector3 toe_world = to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
	Vector3 toe_forward = toe_world - to_world.xform(foot_pose.origin);
	toe_forward.y = 0.0f;
	toe_forward = toe_forward.length_squared() > 0.0001f ? toe_forward.normalized() : forward;
	if (toe_forward.dot(forward) < 0.5f) {
		return 0.0; // (a strafe or a back step: the toe does not travel along the probe, and the side-stair lab showed it as jerk)
	}
	const Vector3 tip = toe_world + to_world.basis.xform(sole_dir) * (real_t)leg.toe_depth + toe_forward * (real_t)TOE_TIP_FORWARD;
	const double sole_y = (double)tip.y;
	double lift = 0.0;
	double previous_h = 0.0;
	bool have_previous = false, riser_seen = false, clip_foot_down = false;
	const char *allow_env = tenv("LOOK_ALLOW");
	const double rise_per_m = allow_env != nullptr ? std::atof(allow_env) : 0.3;
	{
		const Dictionary under = ray(p_animated_ankle, p_hip_world); // the tread under the ankle: a toe already over a higher tread than the ankle's has passed a riser
		if (!under.is_empty()) {
			previous_h = (double)((Vector3)under["position"]).y;
			have_previous = true;
		}
		// A foot that the clip itself has on the ground (its ankle within 2.5 cm of the standing height over the tread under it) is not swinging: lifting it made the plant weight fall (the ankle read as raised),
		// and the foot floated 6-8 cm over the floor a step before the stairs (the user's report on the first frame).
		const char *down_env = tenv("LOOK_DOWN");
		clip_foot_down = !(down_env != nullptr && down_env[0] == '0') && have_previous && (double)p_animated_ankle.y - previous_h - P.ankle_height < LOOK_CLIP_DOWN;
			if (landing_aware && slow_foot && clip_foot_down) {
				return 0.0; // the clip has this slow foot on the ground already: stance
			}
	} // (a riser is a jump of the surface height between two probes: a ramp, even a steep one, rises gradually and is not one)
	for (double d = -0.08; d <= LOOK_MAX + 0.0001; d += LOOK_STEP) {
		const Dictionary hit = ray(tip + forward * (real_t)d, p_hip_world);
		if (hit.is_empty()) {
			have_previous = false;
			continue;
		}
		const double h = (double)((Vector3)hit["position"]).y;
		if (have_previous && h - previous_h > LOOK_RISER_JUMP) {
			if (riser_seen) {
				break; // a second riser: only the first tread ahead is the one this foot must clear (the next step is another swing's)
			}
			riser_seen = true;
		}
		previous_h = h;
		have_previous = true;
		if (d < -0.0001 || !riser_seen || ((Vector3)hit["normal"]).y < 0.9f) {
			continue;
		}
		const char *margin_env = tenv("LOOK_MARGIN");
		if (clip_foot_down && d > LOOK_DOWN_REACH) {
			continue; // (a foot the clip has down only needs the lift for a riser within one stride: 25 cm before it, it would hover)
		}
		const double over = h - sole_y + (margin_env != nullptr ? std::atof(margin_env) : 0.05); // (+ clearance over the tread edge)
		if (over > 0.01 && over < LOOK_MAX_RISE) {
			const char *shape_env = tenv("LOOK_SHAPE");
			if (shape_env != nullptr && shape_env[0] == '0') {
				lift = std::max(lift, over - rise_per_m * d);
			} else {
				// (a quadratic ramp over the whole look-ahead distance: nothing at its far end, the full height at the riser; the straight slope with the clearance margin put 9 cm under the toe while the riser was still 25 cm away, and the foot looked to float off the floor)
				const double ahead = std::max(0.0, 1.0 - std::max(d, 0.0) / LOOK_MAX);
				lift = std::max(lift, over * ahead * ahead);
			}
		}
	}
	return lift;
}

// WHERE a foot comes down on a stair tread. The clip's stride does not know the tread: the foot lands with its toe against (or 7 cm into) the next riser, or with the heel
// hanging over the nosing behind it (partly standing on the edge), and clear_toe then lifts it 9-12 cm in one frame (the user's reports on the stairs walk up; the Astra review).
// The sole (heel point to toe tip, along the walk) is kept inside the tread: ankle shift = clamp(0, back edge + margin - heel, riser - margin - tip). The shift is a continuous
// function of where the foot is, and it comes in with the plant weight, so the foot slides to its place over the landing frames instead of being corrected in one.
double FootIKV2CoreNative::zone_shift(const Vector3 &p_ankle, const Vector3 &p_forward, double p_tip_along, double p_heel_along, const Vector3 &p_hip_world) {
	const double STEP = 0.01, SCAN_FRONT = 0.55, SCAN_BACK = 0.40, EDGE = 0.04, MARGIN_BACK = 0.02;
	const char *mf_env = tenv("LZ_MF");
	const double MARGIN_FRONT = mf_env != nullptr ? std::atof(mf_env) : 0.05;
	const Dictionary here = ray(p_ankle, p_hip_world);
	if (here.is_empty() || ((Vector3)here["normal"]).y < 0.999f) {
		return 0.0;
	}
	const double h0 = (double)((Vector3)here["position"]).y;
	double front = std::numeric_limits<double>::quiet_NaN(), back = std::numeric_limits<double>::quiet_NaN();
	for (double d = STEP; d <= SCAN_FRONT; d += STEP) {
		const Dictionary hit = ray(p_ankle + p_forward * (real_t)d, p_hip_world);
		if (!hit.is_empty() && (double)((Vector3)hit["position"]).y > h0 + EDGE) {
			front = d;
			break;
		}
	}
	for (double d = STEP; d <= SCAN_BACK; d += STEP) {
		const Dictionary hit = ray(p_ankle - p_forward * (real_t)d, p_hip_world);
		if (hit.is_empty() || (double)((Vector3)hit["position"]).y < h0 - EDGE) {
			back = -d;
			break;
		}
	}
	double high = std::numeric_limits<double>::infinity(), low = -std::numeric_limits<double>::infinity();
	if (!std::isnan(front)) {
		high = front - MARGIN_FRONT - p_tip_along; // the tip stays short of the riser
	}
	if (!std::isnan(back)) {
		low = back + MARGIN_BACK - p_heel_along; // the heel stays on the tread
	}
	if (!std::isfinite(high) && !std::isfinite(low)) {
		return 0.0;
	}
	double shift = low > high ? 0.5 * (low + high) : CLAMP(0.0, low, high); // (a tread shorter than the foot: the middle)
	// A foot that would need a big shift is not landing on this tread: its toe is already well over the riser (the swing going to the tread above), and holding it back this far held it for frames
	// and let go in one (29 cm in a frame). The zone fades out between ZONE_FADE_FROM and ZONE_FADE_TO instead of flipping.
	const double fade = 1.0 - smoothstep_d(ZONE_FADE_FROM, ZONE_FADE_TO, std::abs(shift));
	return shift * fade;
}

void FootIKV2CoreNative::landing_zone(int p_leg, Vector3 &r_animated_ankle, Vector3 &r_target, const Vector3 &p_hip_world, double p_plant) {
	const char *off = tenv("LAND_ZONE");
	if (!is_moving || (off != nullptr && off[0] == '0') || p_plant < 0.02) {
		return;
	}
	CharacterBody3D *host = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
	if (host == nullptr) {
		return;
	}
	Vector3 forward = host->get_velocity();
	forward.y = 0.0f;
	if (forward.length() < 0.3f) {
		return;
	}
	forward = forward.normalized();
	const Leg &leg = legs[p_leg];
	const Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
	const Transform3D to_world = skel->get_global_transform();
	const Vector3 ankle_now = to_world.xform(foot_pose.origin);
	const Vector3 sole_dir = foot_pose.basis.xform(leg.sole_local).normalized();
	const Vector3 toe_world = to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
	Vector3 toe_forward = toe_world - ankle_now;
	toe_forward.y = 0.0f;
	toe_forward = toe_forward.length_squared() > 0.0001f ? toe_forward.normalized() : forward;
	if (toe_forward.dot(forward) < 0.7f) {
		return; // (a strafe or a back step: the tread is not walked along the foot)
	}
	const Vector3 tip = toe_world + to_world.basis.xform(sole_dir) * (real_t)leg.toe_depth + toe_forward * (real_t)TOE_TIP_FORWARD;
	const Vector3 heel = (to_world * foot_pose).xform(leg.heel_local);
	const double tip_along = (double)(tip - ankle_now).dot(forward);
	const double heel_along = (double)(heel - ankle_now).dot(forward);
	const char *ramp_env = tenv("LZ_RAMP");
	const double ramp = smoothstep_d(0.0, ramp_env != nullptr ? std::atof(ramp_env) : 0.25, p_plant); // (the shift comes in with the plant weight)
	const double s_anim = zone_shift(r_animated_ankle, forward, tip_along, heel_along, p_hip_world) * ramp;
	const double s_target = zone_shift(r_target, forward, tip_along, heel_along, p_hip_world);
	r_animated_ankle += forward * (real_t)s_anim;
	r_target += forward * (real_t)s_target;
}

void FootIKV2CoreNative::place_foot(int p_leg) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	const Pose3 &b = base[p_leg];
	const Transform3D to_world = skel->get_global_transform();
	const Transform3D to_local = to_world.affine_inverse();
	Vector3 animated_ankle = to_world.xform(b.foot.origin);
	const Vector3 hip_world = to_world.xform(b.hip.origin);
	double look_lift = swing_look_lift(p_leg, animated_ankle, hip_world);
	{
		// One remembered clearance per foot, advanced once per frame: it rises at LOOK_RISE_RATE at most and falls at LOOK_FALL_RATE, so a probe that finds no riser (the toe
		// passed the edge, the foot went down) does not drop the lift in one frame (the video review: a foot that approached smoothly, descended, then rose again).
		const int frame_look = frames();
		double kept = (double)look_state.get(side, 0.0);
		if ((int)look_state_frame.get(side, -1) != frame_look) {
			// (the rise is capped by the ground the toe covers, as the formula itself allows: a swing foot at 15-19 cm a frame met the riser with 3 cm of lift at the fixed rate, and the shoe's toe cap clipped it)
			const CharacterBody3D *rate_host = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
			const double foot_speed = std::max(0.0, (double)clip_forward.get(side, 0.0)) + (rate_host != nullptr ? (double)Vector2(rate_host->get_velocity().x, rate_host->get_velocity().z).length() : 0.0);
			const char *rr_env = tenv("LOOK_RR");
			const double rise_rate = rr_env != nullptr ? std::atof(rr_env) : std::max(LOOK_RISE_RATE, LOOK_RISE_ALLOW * foot_speed * delta_physics);
			kept = look_lift > kept ? std::min(look_lift, kept + rise_rate) : std::max(look_lift, kept - ((double)plant_state.get(side, 1.0) >= LOOK_DOWN_PLANT ? LOOK_DOWN_FALL_RATE : LOOK_FALL_RATE)); // (a foot that is down gives the lift back at once: at the slow rate it hovered 3-5 cm over the tread for ten frames after landing)
			look_state[side] = kept;
			look_state_frame[side] = frame_look;
		}
		look_lift = kept;
	}
	debug_look_lift[side] = look_lift;
	animated_ankle.y += (real_t)look_lift; // the clip's own swing foot rises towards a riser ahead, gradually, before the toe is in it
	bool rests = P.foot_lock && !is_moving && !P.input_held && (still_for >= LOCK_AFTER_SECONDS || P.turning) && (animated_ankle.y - to_world.origin.y - P.ankle_height < PLANT_FADE_START);
	const Vector3 raw_animated = animated_ankle; // (a foot being released eases to the animation itself: the walk hold below is only for a foot that is down)
	if (rests && !ground_flat_around(animated_ankle, hip_world)) {
		rests = false; // a riser or an edge within a foot's turn: the pin would swing the toe off the tread, so the foot follows the body as before
	}
	const Vector3 unlocked = animated_ankle;
	lock->frame_scale = delta_physics * 60.0;
	animated_ankle = lock->held(side, animated_ankle, hip_world, rests);
	const Vector3 lock_offset(animated_ankle.x - unlocked.x, 0.0f, animated_ankle.z - unlocked.z); // (what the pin moved it: the published reference leaves it out, so a re-pin is not a pop in the checks)
	animated_ankle = walk_held(side, animated_ankle, hip_world, leg.upper + leg.lower);
	debug_animated_ankle[side] = animated_ankle - lock_offset - Vector3(0.0f, (real_t)look_lift, 0.0f); // (the published reference is the clip's own ankle)
	const double shift = stance_shift.get(side, 0.0);
	// a pinned foot keeps the direction the stance shift pushed it when it was pinned: the body turning under it must not swing the ground sample (and the foot with it) round the pin
	Vector3 shift_dir = inward(animated_ankle, hip_world);
	Vector3 pinned_offset = shift_dir * (real_t)shift;
	const int pin = lock->pin_serial(side);
	pin_now[side] = rests && pin >= 0;
	if (rests && pin >= 0) {
		if (!held_inward.has(side) || (int)held_serial.get(side, -2) != pin) {
			held_inward[side] = shift_dir * (real_t)shift; // (the whole offset: its size follows the pelvis plan, which must not move a pinned foot either)
			held_serial[side] = pin;
		}
		pinned_offset = held_inward[side];
	} else {
		held_inward.erase(side);
	}
	Vector3 sample = animated_ankle + pinned_offset;
	// a pinned foot never lands closer than PIN_MIN_FEET to where the other foot stands (the stance shifts of the ramp drew both feet together: 4-5 cm apart on the 30 and 45 degree ramps)
	if (rests && pin >= 0 && legs.size() == 2) {
		const StringName other_side = legs[1 - p_leg].side;
		if (debug_ground.has(other_side)) {
			const Vector3 other_ground = debug_ground[other_side];
			Vector2 apart(sample.x - other_ground.x, sample.z - other_ground.z);
			if (apart.length() < PIN_MIN_FEET) {
				apart = apart.length() > 0.0001 ? apart.normalized() : Vector2(1.0, 0.0);
				sample.x = other_ground.x + apart.x * (real_t)PIN_MIN_FEET;
				sample.z = other_ground.z + apart.y * (real_t)PIN_MIN_FEET;
			}
		}
	}
	const Dictionary hit = ground_hit(sample, hip_world);
	if (hit.is_empty()) {
		debug_skip_reason[side] = "no_ground";
		debug_target.erase(side);
		debug_state[side] = "released";
		// a foot that was lifted off the ground by a correction (a swing foot over a ramp) eases back to the animation like an out-of-reach one, not in one frame
		// (found by the per-frame foot step: 0.228 m at the step onto the 45 degree ramp with the stair clip)
		const bool eased = ease_release(p_leg, to_local.xform(raw_animated));
		if (!eased) {
			note_released(side);
		}
		if (ledge != nullptr) {
			ledge->call("over_drop", side, to_world.origin, animated_ankle, hip_world);
		}
		return;
	}
	Vector3 ground_pos = hit["position"];
	const Vector3 normal = hit["normal"];
	// (the drop is measured off the slope under the foot, not straight down: on a 30-45 degree ramp the downhill foot's ground is 25+ cm under the
	// body and read as a void, so the player was walked up the ramp by the ledge nudge: found in the user's live log of the lab's Ramp45, 456 of 646 idle frames)
	const double drop = normal.y > 0.2f ? (double)normal.dot(to_world.origin - ground_pos) : to_world.origin.y - ground_pos.y;
	if (drop > LEDGE_DROP || Vector2(ground_pos.x - sample.x, ground_pos.z - sample.z).length() > LEDGE_PROBED) {
		if (ledge != nullptr) {
			ledge->call("over_drop", side, to_world.origin, animated_ankle, hip_world);
		}
	} else if (ledge != nullptr) {
		ledge->call("on_ground", side);
	}
	ground_pos.y = P.ground_filter ? (real_t)ground->height(side, ground_pos.y) : ground_pos.y;
	debug_ground[side] = ground_pos;
	Node *collider = Object::cast_to<Node>((Object *)hit.get("collider", Variant()));
	debug_surface[side] = collider != nullptr ? String(collider->get_name()) : String("");
	if (!is_walkable(normal)) {
		debug_skip_reason[side] = "not_walkable";
		debug_target.erase(side);
		debug_state[side] = "released";
		note_released(side);
		if (ledge != nullptr) {
			ledge->call("over_drop", side, to_world.origin, animated_ankle, hip_world);
		}
		return;
	}
	Vector3 target = ground_pos + normal * (real_t)P.ankle_height;
	target = ankle_target(ground_pos, normal, animated_ankle);
	const bool keeps = is_moving && normal.y >= 0.999 && std::abs(ground_pos.y - to_world.origin.y) < 0.03 && toe_on_flat(p_leg);
	keep_pitch[side] = keeps;
	keep_rotation[side] = keeps || (!is_moving && normal.y >= 0.999 && std::abs(ground_pos.y - to_world.origin.y) < 0.03 && toe_on_flat(p_leg));
	if (keeps) {
		target = animated_ankle + up() * (real_t)std::max(0.0, -lowest_sole_offset(p_leg, to_world) - ((double)animated_ankle.y - (double)ground_pos.y));
	}
	// The clip's own foot: a stance foot always moves BACK relative to the body, a swing foot forward. is_swinging() only looks at the ankle's height over the ground, and on
	// stairs the tread ahead is as high as a swinging ankle: 11% of the "planted" frames of the live stairs walk were the clip's swing (the ankle 4 m/s forward of the body),
	// the foot was pinned there and popped on its release (AGENT_TASKS/113). Only where the ground is a step off the body's level.
	{
		const int now = frames();
		if ((int)ankle_prev_frame.get(side, -1) != now) {
			double forward = 0.0;
			if ((int)ankle_prev_frame.get(side, -1) == now - 1 && delta_physics > 0.0) {
				Vector3 body_move = to_world.origin - (Vector3)root_prev[side];
				Vector3 ankle_move = animated_ankle - (Vector3)ankle_prev[side];
				body_move.y = 0.0;
				ankle_move.y = 0.0;
				if (body_move.length() / delta_physics > CLIP_SWING_MIN_BODY_SPEED) {
					forward = (double)(ankle_move - body_move).dot(body_move.normalized()) / delta_physics; // m/s along the walk, relative to the body
				}
			}
			clip_forward[side] = forward;
			ankle_prev[side] = animated_ankle;
			root_prev[side] = to_world.origin;
			ankle_prev_frame[side] = now;
		}
	}
	const double step_off = std::abs(ground_pos.y - to_world.origin.y);
	const char *sl = tenv("SWING_LOW"); // (the clip's foot slides forward at ground height, a swing the ankle height does not show, also on the tread the body stands on, step_off ~ 0: SWING_LOW=1 turns it on: it fixed one pop and brought back three others, so off)
	const bool stepped_ground = normal.y >= 0.999 && step_off < CLIP_SWING_STEP_MAX && (step_off > CLIP_SWING_STEP || (sl != nullptr && sl[0] == '1')); // (a flat tread, a low one: a ramp is tilted, and a swing foot let go at a 0.2 m riser went 15 cm through it)
	// (the swing and plant decisions look at the clip's own ankle: the look-ahead lift raised the ankle, the foot counted as lifted, and its plant weight fell: the foot hovered)
	const bool swinging = is_swinging(animated_ankle - Vector3(0.0f, (real_t)look_lift, 0.0f), ground_pos.y, to_world.origin.y) || (is_moving && stepped_ground && (double)clip_forward.get(side, 0.0) > CLIP_SWING_FORWARD);
	const double lift = (double)animated_ankle.y - (double)to_world.origin.y - P.ankle_height;
	double wanted = P.plant_fade ? 1.0 - smoothstep_d(PLANT_FADE_START, PLANT_FADE_END, lift) : 1.0;
	if (swinging) {
		wanted = 0.0;
	}
	double plant = plant_state.get(side, wanted);
	const int frame_now = frames();
	if (P.plant_fade && (int)plant_frame.get(side, -1) != frame_now) {
		plant = move_toward_d(plant, wanted, PLANT_RATE * delta_physics);
		plant_state[side] = plant;
		plant_frame[side] = frame_now;
	}
	plant_weight[side] = plant;
	debug_plant_weight[side] = plant;
	if (swinging && (!P.plant_fade || plant <= PLANT_RELEASE_BELOW)) {
		debug_skip_reason[side] = "mid_swing";
		debug_target.erase(side);
		debug_state[side] = "released";
		if (ease_release(p_leg, to_local.xform(raw_animated))) {
			return;
		}
		if (look_lift > 0.001) {
			solve(p_leg, to_local.xform(raw_animated)); // a released foot follows the animation, raised for the riser ahead (the unsolved pose has no lift: the toe of a swing foot entered the riser)
		}
		note_released(side);
		return;
	}
	{
		const Vector3 animated_before = animated_ankle, target_before = target;
		landing_zone(p_leg, animated_ankle, target, hip_world, plant);
		{
			// The zone's shift may change by ZONE_RATE m a frame at most (each of the two shifts has its own memory): a foot held back by it and let go (the tread under the ankle changed) came in one jump of 30 cm.
			const char *rate_env = tenv("ZONE_RATE");
			const real_t rate = (real_t)((rate_env != nullptr ? std::atof(rate_env) : 0.035) * delta_physics * 60.0);
			Vector3 shift_anim = animated_ankle - animated_before, shift_target = target - target_before;
			const Vector3 last_anim = zone_anim_last.get(side, Vector3()), last_target = zone_target_last.get(side, Vector3());
			if (rate > 0.0f) {
				shift_anim = last_anim + (shift_anim - last_anim).limit_length(rate);
				shift_target = last_target + (shift_target - last_target).limit_length(rate);
			}
			zone_anim_last[side] = shift_anim;
			zone_target_last[side] = shift_target;
			animated_ankle = animated_before + shift_anim;
			target = target_before + shift_target;
		}
		// what the landing zone moved the foot by this frame (the blend of the two shifts): ease_correction must not rate-limit it (it limits the foot's deviation from the raw animation to a few cm a frame,
		// and the animation walks 5 cm a frame towards the riser: the foot crept into the wall at the difference)
		zone_vec[side] = (animated_ankle - animated_before).lerp(target - target_before, (real_t)(P.weight * plant));
		zone_frame[side] = frames();
	}
	const double landing_lift = normal.y >= 0.999 ? std::min(look_lift, LOOK_LAND_MAX) * P.weight * plant : 0.0; // (the look-ahead lift also rides the landing part of the foot, on a flat tread: else the foot lands at the riser and clear_toe lifts it 7-10 cm in one frame)
	Vector3 blended = to_local.xform(animated_ankle.lerp(target, (real_t)(P.weight * plant)) + Vector3(0.0f, (real_t)landing_lift, 0.0f));
	const Vector3 hip_local = b.hip.origin;
	const double reach = leg.upper + leg.lower - 0.001;
	Dictionary reach_check;
	reach_check["hip_to_target"] = hip_local.distance_to(blended);
	reach_check["reach"] = reach;
	debug_reach_check[side] = reach_check;
	bool clamped = false;
	if (hip_local.distance_to(blended) > reach) {
		const bool trailing = plant < P.reach_clamp_plant_min;
		if (trailing || (is_moving && !P.reach_when_moving) || !P.reach_when_still) {
			const Vector3 animated_local = to_local.xform(animated_ankle);
			if (hip_local.distance_to(animated_local) > reach) {
				debug_skip_reason[side] = "out_of_reach";
				debug_target.erase(side);
				debug_state[side] = "released";
				if (ease_release(p_leg, animated_local)) {
					return;
				}
				note_released(side);
				return;
			}
			blended = FootIKV2Native::reachable(hip_local, animated_local, blended, reach);
		} else {
			clamped = true;
		}
	}
	debug_target[side] = target;
	debug_skip_reason[side] = clamped ? "reach_clamped" : "";
	debug_animated_ankle[side] = animated_ankle - lock_offset;
	debug_ground[side] = ground_pos;
	solve(p_leg, blended);
	const Vector3 tilt = smooth_tilt(side, normal);
	align_foot(p_leg, tilt);
	resample_and_correct(p_leg, hip_world);
	flatten_support(p_leg, to_world, hip_world);
	debug_toe_lift[side] = 0.0;
	if (!(bool)keep_pitch.get(side, false)) {
		clear_toe(p_leg, to_world, hip_world);
	}
	limit_step(p_leg);
	ease_correction(p_leg);
	pivot_on_toe(p_leg, to_world, hip_world); // (last: the steps above ease the foot back towards the previous frame's pose)
	const Vector3 landed = skel->get_bone_global_pose(leg.foot).origin;
	const Vector3 final_target = to_local.xform((Vector3)debug_target[side]);
	const double miss = landed.distance_to(final_target);
	Dictionary solved = debug_solve[side];
	solved["residual"] = miss;
	solved["clamped"] = clamped;
	debug_state[side] = miss <= 0.02 ? "at_target" : "stretched";
	debug_ground_normal[side] = tilt;
	final_shortfall[p_leg] = std::max(0.0, (double)hip_local.distance_to(final_target) - reach);
}

// The ground's tilt under a foot, eased: the normal of the single ankle ray turned with a half-life instead of whole (a height-map or voxel
// collider has one normal per triangle, so the foot twitched a few degrees at every triangle edge, AGENT_TASKS/098). Advances once a frame.
Vector3 FootIKV2CoreNative::smooth_tilt(const StringName &p_side, const Vector3 &p_raw) {
	const int frame = frames();
	Dictionary record = tilt_state.get(p_side, Dictionary());
	if (record.is_empty() || (int)record["frame"] < frame - 3) {
		Dictionary fresh;
		fresh["frame"] = frame;
		fresh["start"] = p_raw;
		fresh["out"] = p_raw;
		tilt_state[p_side] = fresh;
		return p_raw;
	}
	if ((int)record["frame"] != frame) {
		record["start"] = record["out"];
		record["frame"] = frame;
	}
	const Vector3 start = record["start"];
	const double follow = 1.0 - std::pow(0.5, delta_physics / TILT_HALF_LIFE);
	Vector3 out = start.lerp(p_raw, (real_t)follow);
	out = out.length() > 0.0001f ? out.normalized() : p_raw;
	record["out"] = out;
	tilt_state[p_side] = record;
	return out;
}

void FootIKV2CoreNative::limit_step(int p_leg) {
	const Leg &leg = legs[p_leg];
	// The stepper works in WORLD space: in the skeleton's own space a planted foot turned with the body, so a 45 degree one-frame turn read as a 0.3 m jump of a foot that had not
	// moved, and the stepper slid it from where the body had carried it back to its pin (found by the video review, AGENT_TASKS/113).
	const Transform3D to_world = skel->get_global_transform();
	const Vector3 here_local = skel->get_bone_global_pose(leg.foot).origin;
	const Vector3 here = to_world.xform(here_local);
	const bool planted = !is_moving && (double)plant_weight.get(leg.side, 1.0) >= SUPPORT_MIN_PLANT;
	stepper->frame_scale = delta_physics * 60.0;
	const Vector3 moved_world = stepper->limit(leg.side, frames(), here, planted);
	debug_stepping[leg.side] = stepper->get_stepping().get(leg.side, false);
	const Vector3 moved = to_world.affine_inverse().xform(moved_world);
	if (!moved_world.is_equal_approx(here)) {
		solve(p_leg, moved);
		align_foot(p_leg, get_vec(debug_ground_normal, leg.side, up()));
	}
}

void FootIKV2CoreNative::align_foot(int p_leg, const Vector3 &p_normal) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	Transform3D pose = skel->get_bone_global_pose(leg.foot);
	const Vector3 sole = pose.basis.xform(leg.sole_local).normalized();
	const Vector3 local_normal = skel->get_global_transform().basis.orthonormalized().inverse().xform(p_normal).normalized();
	const Vector3 want = -local_normal;
	Dictionary record;
	record["before_deg"] = Math::rad_to_deg((double)sole.angle_to(want));
	record["after_deg"] = -1.0;
	record["applied"] = false;
	record["reason"] = "";
	if (p_normal.dot(up()) < 0.5) {
		record["reason"] = "too_steep";
		debug_align[side] = record;
		return;
	}
	if (sole.dot(want) < -0.999) {
		record["reason"] = "opposite";
		debug_align[side] = record;
		return;
	}
	const bool keep_pose = keep_rotation.get(side, false);
	if (keep_pose) {
		record["reason"] = "animated";
	}
	// On a slope a foot that is only part-planted (a heel strike or a toe-off on the ramp) must still lie on it: the animation's flat foot leaves the toe floating
	// ~0.2 m * tan(slope) above a downhill surface (found by the video review: 6.6-9.5 cm on the 15 degree ramp with the walk the player sees, limit 8 cm). The planted
	// share is raised towards 1 with the slope's steepness (none on flat ground), but never for a foot whose own pitch is kept (the clip's heel strike / toe-off).
	const double slope_deg = Math::rad_to_deg(Math::acos(CLAMP((double)p_normal.dot(up()), -1.0, 1.0)));
	const double slope_boost = CLAMP((slope_deg - 4.0) / 8.0, 0.0, 1.0) * SLOPE_ALIGN_BOOST;
	const double plant_share = (double)plant_weight.get(side, 1.0);
	const double align_share = plant_share + (1.0 - plant_share) * slope_boost;
	const Quaternion blended = Quaternion().slerp(Quaternion(sole, want), (real_t)(keep_pose ? 0.0 : P.weight * align_share));
	if (blended.get_angle() >= 0.0001) {
		pose.basis = Basis(blended) * pose.basis;
		skel->set_bone_global_pose(leg.foot, pose);
		record["applied"] = true;
	}
	record["after_deg"] = Math::rad_to_deg((double)pose.basis.xform(leg.sole_local).normalized().angle_to(want));
	debug_align[side] = record;
}

void FootIKV2CoreNative::clear_toe(int p_leg, const Transform3D &p_to_world, const Vector3 &p_hip_world, bool p_from_foot) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	int retreats = 0;
	// STEP-UP, the foot rises first. The clip walks a flat floor: its swing foot does not lift over a riser, it slides forward at ground height, so at the start of a step the toe (3 cm
	// from the riser) is a whole step height inside it and had to come out in one frame (a 10 cm pop of the foot, or the toe in the wall when the lift was rate limited; the user's
	// tick 88 report). Now the lift this frame may exceed last frame's by CLEAR_RATE only (a person's foot rises at 2-3 m/s), and what the lift cannot clear yet is cleared by HOLDING
	// the foot back (the toe stays out of the riser while the foot rises); the hold is given back at HOLD_RELEASE a frame, so the foot catches up with the clip over a few frames
	// instead of in one jump.
	const int now_frame = frames();
	const bool first_call = (int)toe_rise_frame.get(side, -1) != now_frame;
	if (first_call) {
		toe_rise_prev[side] = toe_rise_cur.get(side, 0.0);
		toe_rise_cur[side] = 0.0;
		toe_hold_prev[side] = toe_hold_cur.get(side, 0.0);
		toe_hold_cur[side] = 0.0;
		toe_rise_frame[side] = now_frame;
	}
	const double rise_base = (double)toe_rise_prev.get(side, 0.0);
	const char *rate_env = tenv("CLEAR_RATE");
	const double frame_scale = delta_physics * 60.0;
	const double rise_rate = (rate_env != nullptr ? std::atof(rate_env) : CLEAR_RISE_RATE) * frame_scale;
	const bool limit_rise = rise_rate > 0.0 && is_moving;
	const double hold_release = HOLD_RELEASE * frame_scale;
	if (first_call && limit_rise) {
		const double carried = std::max(0.0, (double)toe_hold_prev.get(side, 0.0) - hold_release);
		if (carried > 0.001) {
			const Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
			const Vector3 toe_world = p_to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
			const Transform3D foot_world = p_to_world * foot_pose;
			Vector3 flat = toe_world - foot_world.origin;
			flat.y = 0.0f;
			if (flat.length_squared() > 0.000001) {
				Vector3 held = (p_from_foot || (double)plant_weight.get(side, 1.0) < 0.999) ? foot_world.origin : (Vector3)debug_target.get(side, foot_world.origin);
				held -= flat.normalized() * (real_t)carried;
				debug_target[side] = held;
				toe_hold_cur[side] = carried;
				solve(p_leg, p_to_world.affine_inverse().xform(held));
				align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
			}
		}
	}
	for (int attempt = 0; attempt < CLEAR_ATTEMPTS; attempt++) {
		toe_rise_cur[side] = std::max((double)toe_rise_cur.get(side, 0.0), (double)debug_toe_lift.get(side, 0.0));
		const Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
		const Vector3 sole = foot_pose.basis.xform(leg.sole_local).normalized();
		const Vector3 toe_world = p_to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
		const Vector3 toe_point = toe_world + sole * (real_t)leg.toe_depth;
		const Transform3D foot_world = p_to_world * foot_pose;
		Vector3 forward = (toe_world - foot_world.origin).normalized();
		{
			// The tip is probed IN THE SOLE'S PLANE: the toe bone points a little below it (a foot flat on the tread has its toe bone 10-15 degrees down), so 6-8.5 cm along the bone put
			// the point 8-15 mm under the sole, clear_toe saw the shoe sunk by that much and lifted the whole planted foot (toe_lift 0.008-0.015 on a flat tread: the 1-2 cm float the user
			// saw under every planted foot on the stairs).
			const Vector3 sole_world = p_to_world.basis.xform(sole).normalized();
			const Vector3 in_plane = forward - sole_world * forward.dot(sole_world);
			if (in_plane.length_squared() > 0.0001f) {
				forward = in_plane.normalized();
			}
		}
		const Vector3 heel_point = foot_world.xform(leg.heel_local);
		const Vector3 tip_point = toe_point + forward * (real_t)TOE_TIP_FORWARD;
		// (two mid-sole points: a tread edge cutting the middle of the shoe, tip and heel both clear, was invisible: video review, frame 53 of the stairs walk up)
		const Vector3 cap_point = tip_point - Vector3(0.0f, (real_t)TOE_CAP_DROP, 0.0f); // (the toe cap's underside reaches a little below the point the toe bone gives: the user saw the front of the sole in the floor by a few mm)
		const Vector3 points[5] = { toe_point, cap_point, heel_point, heel_point.lerp(tip_point, 1.0f / 3.0f), heel_point.lerp(tip_point, 2.0f / 3.0f) };
		double penetration = 0.0;
		Vector3 worst = points[0];
		for (const Vector3 &point : points) {
			const Dictionary hit = ray(point, p_hip_world);
			if (!hit.is_empty()) {
				const double over = (double)((Vector3)hit["position"]).y - (double)point.y;
				if (over > penetration) {
					penetration = over;
					worst = point;
				}
			}
		}
		if (penetration <= 0.002) {
			if (!is_moving) {
				sink_to_true_sole(p_leg, p_to_world, p_hip_world);
			}
			return;
		}
		Vector3 target = debug_target.get(side, toe_point);
		if (attempt == 0 && (p_from_foot || (double)plant_weight.get(side, 1.0) < 0.999)) {
			// a foot still fading onto the ground is only part way to its ground target: lift from where it stands, not from the full ground target
			// (the lift of 17 cm at a heel strike landed on top of the full target while the plant weight was 0.4: floor-walk IK jerk 0.209)
			target = foot_world.origin;
		}
		const double allowed = limit_rise ? std::max(0.0, rise_base + rise_rate - (double)debug_toe_lift.get(side, 0.0)) : penetration;
		if (limit_rise && penetration > allowed + 0.002) {
			// the lift this frame cannot clear it: lift what may be lifted, hold the foot back for the rest (the toe stays out of the riser; the hold is released gradually next frames)
			const Vector3 flat(foot_world.origin.x - worst.x, 0.0f, foot_world.origin.z - worst.z);
			if (allowed > 0.001) {
				target.y += (real_t)allowed;
				debug_toe_lift[side] = (double)debug_toe_lift.get(side, 0.0) + allowed;
				toe_rise_cur[side] = std::max((double)toe_rise_cur.get(side, 0.0), (double)debug_toe_lift[side]);
				debug_target[side] = target;
				solve(p_leg, p_to_world.affine_inverse().xform(target));
				align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
				continue;
			}
			if (flat.length_squared() > 0.000001 && retreats < CLEAR_ATTEMPTS) {
				retreats++;
				target += flat.normalized() * (real_t)HOLD_STEP;
				toe_hold_cur[side] = (double)toe_hold_cur.get(side, 0.0) + HOLD_STEP;
				debug_target[side] = target;
				solve(p_leg, p_to_world.affine_inverse().xform(target));
				align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
				continue;
			}
		}
		if (!limit_rise && penetration > RISER_PENETRATION && retreats < RISER_MAX_RETREATS) {
			retreats++;
			const Vector3 ankle = foot_world.origin;
			const Vector3 flat(ankle.x - worst.x, 0.0f, ankle.z - worst.z);
			if (flat.length_squared() > 0.000001) {
				target += flat.normalized() * (real_t)RISER_RETREAT_STEP;
				debug_target[side] = target;
				solve(p_leg, p_to_world.affine_inverse().xform(target));
				align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
				continue;
			}
		}
		target.y += (real_t)penetration;
		debug_toe_lift[side] = (double)debug_toe_lift.get(side, 0.0) + penetration;
		toe_rise_cur[side] = std::max((double)toe_rise_cur.get(side, 0.0), (double)debug_toe_lift[side]);
		debug_target[side] = target;
		solve(p_leg, p_to_world.affine_inverse().xform(target));
		align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
	}
}

// A support foot whose leg cannot reach its tread (the body has climbed to the next one: "reach_clamped") hung at the end of the leg with the whole sole 6-7 cm off the tread
// while the other foot swung (video review, AGENT_TASKS/113). A person lifts the heel and keeps the toe down: the foot pitches about the ankle until the toe tip is back on
// the tread (the ankle stays where the leg can reach it). The pitch is remembered and moves at a limited rate, so it comes on and goes off over several frames (a one-tick
// switch was a 14 cm pop of the toe, seen in the first video review); it never goes past the angle that puts the toe tip on the surface.
void FootIKV2CoreNative::pivot_on_toe(int p_leg, const Transform3D &p_to_world, const Vector3 &p_hip_world) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	const char *off = tenv("TOE_PIVOT"); // (experiment: TOE_PIVOT=0 switches it off for a comparison)
	const bool enabled = !(off != nullptr && off[0] == '0');
	const double previous = (double)pivot_angle.get(side, 0.0);
	const Vector3 ground_here = get_vec(debug_ground, side, Vector3());
	const double step_off_here = std::abs((double)ground_here.y - (double)p_to_world.origin.y);
	const bool flat_ground = get_vec(debug_ground_normal, side, up()).y >= 0.999f && step_off_here > CLIP_SWING_STEP && step_off_here < PIVOT_STEP_MAX; // (only a foot on a stair tread: on a ramp the sole is tilted on purpose, and on the floor a roll flipped the foot 114 degrees in a frame)
	const bool support = enabled && flat_ground && is_moving && (double)plant_weight.get(side, 1.0) >= SUPPORT_MIN_PLANT;
	const double applied_left = (double)pivot_applied.get(side, 0.0);
	if (!support && previous <= 0.0 && applied_left <= 0.0005) {
		pivot_applied[side] = 0.0;
		return;
	}
	const Transform3D original = skel->get_bone_global_pose(leg.foot);
	// The angle that puts the toe tip on the surface from the unpitched pose (found by trial pitches, then the pose is put back).
	double contact = 0.0;
	bool lift_off = false; // the toe is far above the tread (the toe-off of the step): the pitch is let go at its own rate, not cut
	Vector3 axis_local;
	bool have_axis = false;
	if (support || previous > 0.0 || applied_left > 0.0005) { // (a foot that stops being a support with a pitch left still gets its contact angle: the pitch eases off at its own rate, bounded by the surface, instead of being cut)
		for (int attempt = 0; attempt < 3; attempt++) {
			Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
			const Vector3 sole = foot_pose.basis.xform(leg.sole_local).normalized();
			const Vector3 toe_world = p_to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
			const Transform3D foot_world = p_to_world * foot_pose;
			Vector3 forward = toe_world - foot_world.origin;
			forward.y = 0.0f;
			if (forward.length_squared() < 0.0001f) {
				break;
			}
			forward = forward.normalized();
			const Vector3 axis_world = up().cross(forward).normalized(); // the toe tip goes DOWN about it (right-hand rule)
			axis_local = p_to_world.basis.orthonormalized().inverse().xform(axis_world).normalized();
			have_axis = true;
			const Vector3 tip = toe_world + p_to_world.basis.xform(sole) * (real_t)leg.toe_depth + forward * (real_t)TOE_TIP_FORWARD;
			const Dictionary hit = ray(tip, p_hip_world);
			if (hit.is_empty() || ((Vector3)hit["normal"]).y < 0.9f) {
				contact = 0.0;
				break;
			}
			const double floating = (double)tip.y - PIVOT_TOE_DROP - (double)((Vector3)hit["position"]).y; // (the pivot puts the front of the shoe, which reaches below the tip point once the foot pitches down, on the tread, not the toe-bone point)
			if (floating < PIVOT_MIN_FLOAT || floating > PIVOT_MAX_FLOAT) { // (on the tread already, or over a drop, not a floating toe)
				if (attempt == 0) {
					contact = 0.0;
					lift_off = floating > PIVOT_MAX_FLOAT;
				}
				break;
			}
			const double lever = (double)(tip - foot_world.origin).length();
			if (lever < 0.05) {
				break;
			}
			contact += std::min(std::asin(std::min(floating / lever, 0.9)), Math::deg_to_rad(PIVOT_MAX_DEG));
			contact = std::min(contact, Math::deg_to_rad(PIVOT_MAX_DEG));
			foot_pose.basis = Basis(axis_local, (real_t)std::min(contact, Math::deg_to_rad(PIVOT_MAX_DEG))) * original.basis;
			skel->set_bone_global_pose(leg.foot, foot_pose);
		}
		skel->set_bone_global_pose(leg.foot, original);
	}
	const bool clamped = support && String(debug_skip_reason.get(side, "")) == "reach_clamped";
	double angle = previous;
	const int now = frames();
	if ((int)pivot_frame.get(side, -1) != now) {
		const double target = clamped ? contact : 0.0;
		const double rate = Math::deg_to_rad(target > angle ? PIVOT_UP_DEG_PER_S : PIVOT_DOWN_DEG_PER_S) * delta_physics;
		angle = move_toward_d(angle, target, rate);
		pivot_angle[side] = angle;
		pivot_frame[side] = now;
		pivot_applied_base[side] = pivot_applied.get(side, 0.0);
	}
	if (!lift_off) {
		angle = std::min(angle, contact); // never past the toe tip on the surface
	}
	// The contact angle is read off the unpitched pose, and that pose can drop by several centimetres in one frame (clear_toe gives its lift back, the clip's toe-off): the pitch fell from 17 degrees
	// to 0 in a frame and the toe popped up 9 cm (the user's tick 96 of the stairs walk up). It lets go at PIVOT_RELEASE_DEG per frame at most.
	const double released_floor = (double)pivot_applied_base.get(side, 0.0) - Math::deg_to_rad(PIVOT_RELEASE_DEG) * delta_physics * 60.0;
	angle = std::max(angle, released_floor);
	pivot_applied[side] = std::max(angle, 0.0);
	if (angle <= 0.0005 || !have_axis) {
		return;
	}
	Transform3D foot_pose = original;
	foot_pose.basis = Basis(axis_local, (real_t)angle) * original.basis;
	skel->set_bone_global_pose(leg.foot, foot_pose);
}

void FootIKV2CoreNative::flatten_support(int p_leg,const Transform3D &p_to_world, const Vector3 &p_hip_world) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	debug_support_shift[side] = 0.0;
	if (!P.support_snap || (double)plant_weight.get(side, 1.0) < SUPPORT_MIN_PLANT) {
		return;
	}
	const Transform3D foot_world = p_to_world * skel->get_bone_global_pose(leg.foot);
	const Vector3 toe_world = p_to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
	Vector3 forward(toe_world.x - foot_world.origin.x, 0.0f, toe_world.z - foot_world.origin.z);
	if (forward.length_squared() < 0.0001) {
		return;
	}
	forward = forward.normalized();
	const Vector3 heel = foot_world.xform(leg.heel_local);
	const Vector3 tip = toe_world + forward * (real_t)TOE_TIP_FORWARD;
	PackedVector3Array points;
	points.push_back(heel);
	points.push_back((heel + tip) * (real_t)0.5);
	points.push_back(tip);
	const Vector3 normal = get_vec(debug_ground_normal, side, up());
	const double slope = -((double)normal.x * forward.x + (double)normal.z * forward.z) / std::max((double)normal.y, 0.2);
	double shift = support_last.get(side, 0.0);
	const double wanted = wanted_support_shift(points, foot_world.origin, forward, slope, p_hip_world, shift, ((Vector3)debug_ground.get(side, Vector3())).y);
	if ((int)support_frame.get(side, -1) != frames()) {
		bool glide = !is_moving && wanted != shift;
		if (glide) {
			support_spread(points, foot_world.origin, forward, slope, wanted, p_hip_world);
			const double wanted_level = spread_level;
			const double flat = support_spread(points, foot_world.origin, forward, slope, shift, p_hip_world);
			glide = flat <= SUPPORT_TOLERANCE && std::abs(wanted_level - spread_level) <= SINK_MIN;
		}
		shift = glide ? move_toward_d(shift, wanted, SUPPORT_RATE * delta_physics) : wanted;
			if (is_moving && !glide) {
				// while walking the shift used to jump to the wanted value in one frame: -0.16 m to +0.10 m between two frames at a tread edge (a 26 cm snap into the riser; frame 210
				// of the stairs walk up, AGENT_TASKS/113). It follows at a limited rate now.
				const char *rate_env = tenv("SUPPORT_WALK_RATE");
				const double walk_rate = rate_env != nullptr ? std::atof(rate_env) : 0.03;
				if (walk_rate > 0.0) {
					const double before = support_last.get(side, 0.0);
					shift = move_toward_d(before, wanted, walk_rate * delta_physics * 60.0);
				}
			}
		support_last[side] = shift;
		support_frame[side] = frames();
	}
	// a pinned foot keeps the support shift it had when it was pinned, as a vector in the world: the shift is along the foot's forward, and the body turning
	// under the pin swung that forward (and the foot along its arc) a millimetre or two a frame
	Vector3 shift_vec = forward * (real_t)shift;
	const int pin = lock->pin_serial(side);
	if (pin_now.get(side, false) && pin >= 0) {
		if (!held_support.has(side) || (int)held_support_serial.get(side, -2) != pin) {
			held_support[side] = shift_vec;
			held_support_serial[side] = pin;
		}
		shift_vec = held_support[side];
	} else {
		held_support.erase(side);
	}
	if (shift_vec.length() > 0.0005) {
		Vector3 target = debug_target.get(side, foot_world.origin);
		target += shift_vec;
		debug_target[side] = target;
		debug_support_shift[side] = shift_vec.dot(forward);
		solve(p_leg, p_to_world.affine_inverse().xform(target));
		align_foot(p_leg, normal);
		resample_and_correct(p_leg, p_hip_world);
		for (int index = 0; index < points.size(); index++) {
			points.set(index, points[index] + shift_vec);
		}
	}
	if (!is_moving) {
		sink_to_sole_level(p_leg, p_to_world, points);
	}
}

void FootIKV2CoreNative::sink_to_sole_level(int p_leg, const Transform3D &p_to_world, const PackedVector3Array &p_points) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	Vector3 ground_pos = debug_ground.get(side, Vector3());
	const Vector3 normal = get_vec(debug_ground_normal, side, up());
	const Vector3 hip_world = p_to_world.xform(base[p_leg].hip.origin);
	double lowest = std::numeric_limits<double>::infinity();
	double highest = -std::numeric_limits<double>::infinity();
	for (int i = 0; i < p_points.size(); i++) {
		const Dictionary hit = ray(p_points[i], hip_world);
		if (hit.is_empty()) {
			return;
		}
		const double y = ((Vector3)hit["position"]).y;
		lowest = std::min(lowest, y);
		highest = std::max(highest, y);
	}
	if (highest - lowest > SUPPORT_TOLERANCE || normal.y < 0.95 || ground_pos.y - highest < SINK_MIN || ground_pos.y - highest > SINK_MAX) {
		return;
	}
	ground_pos.y = (real_t)highest;
	debug_ground[side] = ground_pos;
	Dictionary filter_state = ground->get_state();
	filter_state[side] = highest;
	const Vector3 landed = p_to_world.xform(skel->get_bone_global_pose(leg.foot).origin);
	const Vector3 target(landed.x, (real_t)(highest + P.ankle_height), landed.z);
	debug_target[side] = target;
	solve(p_leg, p_to_world.affine_inverse().xform(landed.lerp(target, (real_t)(P.weight * (double)plant_weight.get(side, 1.0)))));
	align_foot(p_leg, normal);
}

double FootIKV2CoreNative::wanted_support_shift(const PackedVector3Array &p_points, const Vector3 &p_ankle, const Vector3 &p_forward, double p_slope, const Vector3 &p_hip_world, double p_previous, double p_aim_y) {
	if (p_previous != 0.0 && support_spread(p_points, p_ankle, p_forward, p_slope, p_previous, p_hip_world) <= SUPPORT_TOLERANCE && std::abs(spread_level - p_aim_y) <= SINK_MIN) {
		return p_previous;
	}
	if (support_spread(p_points, p_ankle, p_forward, p_slope, 0.0, p_hip_world) <= SUPPORT_TOLERANCE) {
		return 0.0;
	}
	double fallback = 0.0;
	const int steps = (int)(P.support_search / SUPPORT_STEP);
	for (int step = 1; step <= steps; step++) {
		for (double direction : { 1.0, -1.0 }) {
			const double shift = direction * (double)step * SUPPORT_STEP;
			if (support_spread(p_points, p_ankle, p_forward, p_slope, shift, p_hip_world) > SUPPORT_TOLERANCE) {
				continue;
			}
			if (std::abs(spread_level - p_aim_y) <= SINK_MIN) {
				return shift;
			}
			fallback = fallback != 0.0 ? fallback : shift;
		}
	}
	return fallback;
}

double FootIKV2CoreNative::support_spread(const PackedVector3Array &p_points, const Vector3 &p_ankle, const Vector3 &p_forward, double p_slope, double p_shift, const Vector3 &p_hip_world) {
	double lowest = std::numeric_limits<double>::infinity();
	double highest = -std::numeric_limits<double>::infinity();
	for (int i = 0; i < p_points.size(); i++) {
		const Vector3 moved = p_points[i] + p_forward * (real_t)p_shift;
		const Dictionary hit = ray(moved, p_hip_world);
		if (hit.is_empty()) {
			return std::numeric_limits<double>::infinity();
		}
		const double along = (double)(moved - p_ankle).dot(p_forward);
		const double deviation = (double)((Vector3)hit["position"]).y - p_slope * along;
		lowest = std::min(lowest, deviation);
		highest = std::max(highest, deviation);
	}
	spread_level = highest;
	return highest - lowest;
}

void FootIKV2CoreNative::resample_and_correct(int p_leg, const Vector3 &p_hip_world) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	const Transform3D to_world = skel->get_global_transform();
	const Vector3 landed_world = to_world.xform(skel->get_bone_global_pose(leg.foot).origin);
	const Dictionary again = ground_hit(landed_world, p_hip_world);
	if (again.is_empty()) {
		return;
	}
	const Vector3 normal = again["normal"];
	if (!is_walkable(normal)) {
		return;
	}
	Vector3 again_position = again["position"];
	again_position.y = P.ground_filter ? (real_t)ground->resample(side, again_position.y) : again_position.y;
	const double moved = (double)again_position.y - (double)((Vector3)debug_ground.get(side, landed_world)).y;
	if (std::abs(moved) < 0.005) {
		return;
	}
	debug_ground[side] = again_position;
	const Vector3 tilt = smooth_tilt(side, normal);
	debug_ground_normal[side] = tilt;
	const Vector3 target = ankle_target(again_position, normal, debug_animated_ankle.get(side, landed_world));
	debug_target[side] = target;
	// (blended from the animated ankle, as place_foot does: from the landed foot the plant fade would be applied twice, and only on the frames the
	// ground under the foot moved 5 mm, which pulled a toeing-off foot 6 cm down and let it go in one frame: found by the planet soak, task 093)
	const Vector3 animated_world = debug_animated_ankle.get(side, landed_world);
	const Vector3 blended = to_world.affine_inverse().xform(animated_world.lerp(target, (real_t)(P.weight * (double)plant_weight.get(side, 1.0))));
	solve(p_leg, blended);
	align_foot(p_leg, tilt);
}

bool FootIKV2CoreNative::is_walkable(const Vector3 &p_normal) const {
	double limit = P.fallback_floor_max_angle_deg;
	CharacterBody3D *body = host_node != nullptr ? Object::cast_to<CharacterBody3D>(host_node) : nullptr;
	if (body != nullptr) {
		limit = Math::rad_to_deg((double)body->get_floor_max_angle());
	}
	return (double)p_normal.dot(up()) >= std::cos(Math::deg_to_rad(limit));
}

bool FootIKV2CoreNative::plausible(const Dictionary &p_hit, const Vector3 &p_anchor) const {
	return !p_hit.is_empty() && (double)p_anchor.y - (double)((Vector3)p_hit["position"]).y <= P.max_surface_drop;
}

Ref<PhysicsRayQueryParameters3D> FootIKV2CoreNative::ray_params(const Vector3 &p_point, const Vector3 &p_hip) {
	if (ray_query.is_null()) {
		ray_query.instantiate();
		ray_query->set_collision_mask(P.ground_mask);
		CollisionObject3D *body = host_node != nullptr ? Object::cast_to<CollisionObject3D>(host_node) : nullptr;
		if (body != nullptr) {
			TypedArray<RID> exclude;
			exclude.push_back(body->get_rid());
			ray_query->set_exclude(exclude);
		}
	}
	ray_query->set_from(Vector3(p_point.x, (real_t)std::max((double)p_hip.y, (double)p_point.y + P.ray_up), p_point.z));
	ray_query->set_to(p_point - up() * (real_t)P.ray_down);
	return ray_query;
}

Dictionary FootIKV2CoreNative::ray(const Vector3 &p_point, const Vector3 &p_hip) {
	Ref<World3D> world = skel->get_world_3d();
	PhysicsDirectSpaceState3D *space = world.is_valid() ? world->get_direct_space_state() : nullptr;
	if (space == nullptr) {
		return Dictionary();
	}
	return space->intersect_ray(ray_params(p_point, p_hip));
}

Dictionary FootIKV2CoreNative::ground_hit(const Vector3 &p_ankle, const Vector3 &p_hip) {
	Vector3 root = p_hip;
	Node3D *host3d = host_node != nullptr ? Object::cast_to<Node3D>(host_node) : nullptr;
	if (host3d != nullptr) {
		root = host3d->get_global_position();
	}
	const Vector3 anchor(p_ankle.x, (real_t)std::max((double)p_ankle.y, (double)root.y + P.ankle_height), p_ankle.z);
	const Dictionary hit = ray(p_ankle, p_hip);
	if (plausible(hit, anchor)) {
		return hit;
	}
	const Vector3 inward_dir = Vector3(root.x - p_ankle.x, 0.0f, root.z - p_ankle.z).normalized();
	for (double step : { 0.04, 0.08, 0.12, 0.18, 0.26 }) {
		const Dictionary candidate = ray(p_ankle + inward_dir * (real_t)step, p_hip);
		if (plausible(candidate, anchor)) {
			const Dictionary deeper = ray(p_ankle + inward_dir * (real_t)(step + 0.10), p_hip);
			const double deeper_y = ((Vector3)deeper.get("position", Vector3(std::numeric_limits<real_t>::infinity(), std::numeric_limits<real_t>::infinity(), std::numeric_limits<real_t>::infinity()))).y;
			const bool same = std::abs(deeper_y - (double)((Vector3)candidate["position"]).y) < 0.03;
			return same ? deeper : candidate;
		}
	}
	return Dictionary();
}

void FootIKV2CoreNative::solve(int p_leg, const Vector3 &p_target) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	const Pose3 &b = base[p_leg];
	skel->set_bone_global_pose(leg.hip, b.hip);
	skel->set_bone_global_pose(leg.knee, b.knee);
	skel->set_bone_global_pose(leg.foot, b.foot);
	const Vector3 hip_pos = b.hip.origin;
	Dictionary record;
	record["reach"] = leg.upper + leg.lower - 0.001;
	record["needed"] = hip_pos.distance_to(p_target);
	record["target_local"] = p_target;
	debug_solve[side] = record;
	const Transform3D skel_global = skel->get_global_transform();
	const Vector3 skel_down = skel_global.basis.orthonormalized().inverse().xform(Vector3(0, -1, 0));
	const Vector3 animated_knee = b.knee.origin;
	const double walk = hold_release->get_walk();
	const Vector3 steady = knee_hint->steady(side, hip_pos, animated_knee, delta_physics, walk);
	const Basis foot_turn = b.foot.basis.orthonormalized() * skel->get_bone_global_rest(leg.foot).basis.orthonormalized().inverse();
	const Vector3 rest_hint = hip_pos + leg.rest_pole.lerp(foot_turn.xform(leg.rest_pole), (real_t)KNEE_FOLLOWS_FOOT);
	bool level = true;
	for (const Leg &other : legs) {
		level = level && std::abs((double)((Vector3)debug_ground.get(other.side, Vector3())).y - (double)skel_global.origin.y) < LEVEL_TOLERANCE;
	}
	// The animated knee as the pole turns the knee's plane with every cm the foot is held away from the animated one (a leg of 0.8 m turns 0.2 m of foot offset into
	// 10-20 cm of sideways knee at a nearly straight leg: the knee flicking out on the held foot of a ramp walk). On a ramp walk the pole keeps the animated knee's
	// bend DIRECTION, taken perpendicular to the new hip-to-target line, at the animated knee's place along it.
	Vector3 animated_pole = animated_knee;
	if (P.stretch_when_moving && is_moving) {
		const Vector3 old_line = b.foot.origin - hip_pos;
		const Vector3 new_line = p_target - hip_pos;
		if (old_line.length_squared() > 1e-6f && new_line.length_squared() > 1e-6f) {
			const Vector3 old_dir = old_line.normalized();
			const Vector3 new_dir = new_line.normalized();
			const Vector3 knee_arm = animated_knee - hip_pos;
			const Vector3 bend = knee_arm - old_dir * knee_arm.dot(old_dir); // perpendicular to the animated leg line
			const Vector3 bend_new = bend - new_dir * bend.dot(new_dir);
			animated_pole = hip_pos + new_dir * (real_t)knee_arm.dot(old_dir) + bend_new;
		}
	}
	Vector3 knee_hint_point = (level ? steady : rest_hint).lerp(animated_pole, (real_t)walk);
	// A leg folded far more than the animation's (a foot stepping up onto the next climb, or pulled under the hip at a stop) takes its knee direction from an animated leg
	// that was nearly straight: the part of the hint across the leg is a few cm and mostly lateral, and the knee swung 20-30 cm out. The more the leg is shortened against
	// the animation's, the more the bend direction goes to the resting one (forward).
	{
		const Vector3 line = p_target - hip_pos;
		const double animated_length = (b.foot.origin - hip_pos).length();
		const double fold = animated_length > 1e-4 ? 1.0 - line.length() / animated_length : 0.0;
		const double turn = std::clamp((fold - FOLD_START) / (FOLD_FULL - FOLD_START), 0.0, 1.0);
		if ((P.stretch_when_moving || P.ramp_recent) && turn > 0.0 && line.length_squared() > 1e-6f) {
			const Vector3 line_dir = line.normalized();
			const Vector3 hint_arm = knee_hint_point - hip_pos;
			const Vector3 hint_across = hint_arm - line_dir * hint_arm.dot(line_dir);
			const Vector3 rest_arm = rest_hint - hip_pos;
			const Vector3 rest_across = rest_arm - line_dir * rest_arm.dot(line_dir);
			if (hint_across.length_squared() > 1e-8f && rest_across.length_squared() > 1e-8f) {
				const Vector3 want = rest_across.normalized();
				const Vector3 have = hint_across.normalized();
				const Vector3 turned = have.slerp(want, (real_t)turn);
				knee_hint_point = hip_pos + line_dir * hint_arm.dot(line_dir) + turned * hint_across.length();
			}
		}
	}
	PackedVector3Array solved = FootIKV2Native::solve(hip_pos, knee_hint_point, p_target, leg.upper, leg.lower, leg.rest_pole, P.max_knee_flexion_deg,
			P.max_hip_swing_deg, skel_down, walk);
	// The knee's bend direction (the knee's side of the hip-to-ankle line) turns at most POLE_TURN_DEG a frame: a hint that points almost along the leg line has a tiny, unstable
	// part across it, and the knee swung sideways for one frame at the crouch walk's start (pole x -0.2 -> 0.82 -> 0.37, thigh 52 / calf 44 / foot 72 degrees, transition_snap_lab).
	// Turning the knee about the hip-to-ankle line keeps both bone lengths.
	{
		const Vector3 ankle_point = solved[1];
		const Vector3 leg_line = ankle_point - hip_pos;
		if (leg_line.length_squared() > 1e-6f) {
			const Vector3 line_dir = leg_line.normalized();
			const Vector3 knee_arm = (Vector3)solved[0] - hip_pos;
			const Vector3 across = knee_arm - line_dir * knee_arm.dot(line_dir);
			if (across.length_squared() > 1e-8f) {
				Vector3 across_dir = across.normalized();
				if ((int)pole_frame.get(side, -1) != frames()) {
					pole_start[side] = pole_prev.get(side, across_dir);
					pole_start_frame[side] = pole_frame.get(side, -100);
					pole_frame[side] = frames();
				}
				Vector3 before = pole_start.get(side, across_dir);
				before -= line_dir * before.dot(line_dir);
				if (frames() - (int)pole_start_frame.get(side, -100) <= (int)std::ceil(3.0 / (delta_physics * 60.0) - 0.001) && before.length_squared() > 1e-8f) {
					before = before.normalized();
					const double angle = (double)before.angle_to(across_dir);
					const double limit = Math::deg_to_rad(POLE_TURN_DEG) * delta_physics * 60.0; // (per frame at 60 Hz, per second otherwise)
					if (angle > limit) {
						across_dir = before.slerp(across_dir, (real_t)(limit / angle)).normalized();
						solved[0] = hip_pos + line_dir * knee_arm.dot(line_dir) + across_dir * across.length();
					}
				}
				pole_prev[side] = across_dir;
			}
		}
	}
	aim(leg.hip, leg.knee, solved[0], b.hip.basis);
	aim(leg.knee, leg.foot, solved[1], b.knee.basis);
	if ((bool)keep_rotation.get(side, false)) {
		Transform3D foot_pose = skel->get_bone_global_pose(leg.foot);
		foot_pose.basis = b.foot.basis;
		skel->set_bone_global_pose(leg.foot, foot_pose);
	}
	record["solved_ankle"] = solved[1];
	record["knee_target"] = solved[0];
	record["landed"] = skel->get_bone_global_pose(leg.foot).origin;
	record["landed_knee"] = skel->get_bone_global_pose(leg.knee).origin;
}

void FootIKV2CoreNative::sink_to_true_sole(int p_leg, const Transform3D &p_to_world, const Vector3 &p_hip_world) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	for (int attempt = 0; attempt < SOLE_SINK_ATTEMPTS; attempt++) {
		if (leg.sole == nullptr) {
			return;
		}
		const PackedVector3Array level = leg.sole->call("level_points", skel, p_to_world, 0.005);
		if (level.is_empty()) {
			return;
		}
		Ref<World3D> world = skel->get_world_3d();
		PhysicsDirectSpaceState3D *space = world.is_valid() ? world->get_direct_space_state() : nullptr;
		const double gap = FootIKV2Native::min_gap(space, ray_params(Vector3(), Vector3()), level, p_hip_world.y, P.ray_up, P.ray_down, SOLE_SINK_SAMPLES, SINK_MAX);
		if (!std::isfinite(gap) || gap <= SOLE_GAP_TOLERANCE) {
			return;
		}
		Vector3 target = debug_target.get(side, level[0]);
		target.y -= (real_t)(gap - SOLE_GAP_TOLERANCE);
		debug_target[side] = target;
		solve(p_leg, p_to_world.affine_inverse().xform(target));
		align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
	}
}

void FootIKV2CoreNative::aim(int p_bone, int p_child, const Vector3 &p_target, const Basis &p_animated) {
	Transform3D pose = skel->get_bone_global_pose(p_bone);
	const Vector3 child_pos = skel->get_bone_global_pose(p_child).origin;
	const Vector3 from = child_pos - pose.origin;
	const Vector3 to = p_target - pose.origin;
	if (from.length_squared() < 0.0000001 || to.length_squared() < 0.0000001) {
		return;
	}
	pose.basis = Basis(Quaternion(from.normalized(), to.normalized())) * pose.basis;
	const Quaternion base_q = p_animated.get_rotation_quaternion();
	const Quaternion correction = limiter->limit(p_bone, frames(), pose.basis.get_rotation_quaternion() * base_q.inverse(), is_moving ? 0.0 : P.joint_speed_deg);
	pose.basis = Basis(correction * base_q);
	skel->set_bone_global_pose(p_bone, pose);
}

bool FootIKV2CoreNative::toe_on_flat(int p_leg) {
	const Leg &leg = legs[p_leg];
	const Transform3D to_world = skel->get_global_transform();
	const Vector3 ankle = to_world.xform(skel->get_bone_global_pose(leg.foot).origin);
	const Vector3 toe = to_world.xform(skel->get_bone_global_pose(leg.toe).origin);
	const Vector3 hip = to_world.xform(skel->get_bone_global_pose(leg.hip).origin);
	const Vector3 ahead = Vector3(toe.x - ankle.x, 0.0f, toe.z - ankle.z).normalized() * (real_t)TOE_TIP_REACH;
	for (const Vector3 &point : { toe, toe + ahead }) {
		const Dictionary hit = ground_hit(point, hip);
		if (hit.is_empty() || ((Vector3)hit["normal"]).y < 0.999 || std::abs((double)((Vector3)hit["position"]).y - (double)to_world.origin.y) >= 0.03) {
			return false;
		}
	}
	return true;
}

double FootIKV2CoreNative::lowest_sole_offset(int p_leg, const Transform3D &p_to_world) {
	const Leg &leg = legs[p_leg];
	const double lowest = leg.sole != nullptr ? (double)leg.sole->call("lowest_world_y", skel, p_to_world) : 0.0;
	return lowest - (double)p_to_world.xform(skel->get_bone_global_pose(leg.foot).origin).y;
}

void FootIKV2CoreNative::ease_correction(int p_leg) {
	const Leg &leg = legs[p_leg];
	const StringName side = leg.side;
	const Pose3 &b = base[p_leg];
	const int frame = frames();
	const Vector3 animated = b.foot.origin;
	const double step = CORRECTION_STEP * delta_physics * 60.0;
	const Vector3 landed = skel->get_bone_global_pose(leg.foot).origin;
	const Vector3 zone_local = (int)zone_frame.get(side, -1) == frame ? skel->get_global_transform().basis.inverse().xform((Vector3)zone_vec.get(side, Vector3())) : Vector3();
	const Vector3 correction = landed - animated - zone_local; // (the landing zone's own shift is not eased: it comes in with the plant weight already)
	Dictionary record = corr_last.get(side, Dictionary());
	if (record.is_empty() || (int)record["frame"] < frame - 1 || !is_moving) {
		Dictionary fresh;
		fresh["frame"] = frame;
		fresh["start"] = correction;
		fresh["end"] = correction;
		corr_last[side] = fresh;
		return;
	}
	if ((int)record["frame"] != frame) {
		record["start"] = record["end"];
		record["frame"] = frame;
	}
	const Vector3 start = record["start"];
	const Vector3 change = correction - start;
	const Vector3 normal = skel->get_global_transform().basis.orthonormalized().inverse().xform(get_vec(debug_ground_normal, side, up()));
	// Away from the ground used to pass whole (a tread edge or ramp foot hopped up in one frame, AGENT_TASKS/098); now it follows with a half-life.
	const double follow = 1.0 - std::pow(0.5, delta_physics / UP_HALF_LIFE);
	const Vector3 away = normal * (real_t)(std::max((double)change.dot(normal), 0.0) * follow);
	Vector3 eased_part = change - away;
	if (eased_part.length() > step) {
		eased_part = eased_part.normalized() * (real_t)step;
	}
	Vector3 eased = start + away + eased_part;
	record["end"] = eased;
	corr_last[side] = record;
	if (!eased.is_equal_approx(correction)) {
		solve(p_leg, animated + eased + zone_local);
		align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
		const Transform3D to_world = skel->get_global_transform();
		clear_toe(p_leg, to_world, to_world.xform(b.hip.origin), false);
		Vector3 extra = skel->get_bone_global_pose(leg.foot).origin - animated - eased - zone_local;
		// the lift that clears a toe out of a riser may be larger than the easing step (a 0.20 m step-up left the toe 18 cm inside the riser for 12 frames at 3 cm a frame)
		// Only a toe deeper than TOE_CLEAR_DEPTH inside the riser is let through fast (TOE_CLEAR_STEP a frame): a toe a few cm inside keeps the 3 cm easing (no hop).
		const double extra_step = (double)extra.length() > TOE_CLEAR_DEPTH ? std::max(step, TOE_CLEAR_STEP * delta_physics * 60.0) : step;
		if (extra.length() > extra_step) {
			eased += extra.normalized() * (real_t)extra_step;
			solve(p_leg, animated + eased + zone_local);
			align_foot(p_leg, get_vec(debug_ground_normal, side, up()));
			extra = Vector3();
		}
		record["end"] = eased + extra;
		Dictionary solved = debug_solve[side];
		solved["eased"] = true;
	}
}

// One flat (or evenly sloped) surface within PIN_DISC of the ankle, probed on the four world axes: a turn under a pinned foot sweeps its toe and heel round that disc.
bool FootIKV2CoreNative::ground_flat_around(const Vector3 &p_ankle, const Vector3 &p_hip) {
	const double PIN_DISC = 0.22, PIN_FLAT = 0.03;
	const Dictionary center = ray(p_ankle, p_hip);
	if (center.is_empty()) {
		return false;
	}
	const Vector3 c = center["position"];
	const Vector3 n = center["normal"];
	if (n.y < 0.2f) {
		return false;
	}
	const Vector3 offsets[4] = { Vector3(PIN_DISC, 0, 0), Vector3(-PIN_DISC, 0, 0), Vector3(0, 0, PIN_DISC), Vector3(0, 0, -PIN_DISC) };
	for (const Vector3 &offset : offsets) {
		const Dictionary hit = ray(p_ankle + offset, p_hip);
		if (hit.is_empty()) {
			return false;
		}
		const double expected = (double)c.y - ((double)n.x * offset.x + (double)n.z * offset.z) / (double)n.y;
		if (std::abs((double)((Vector3)hit["position"]).y - expected) > PIN_FLAT) {
			return false;
		}
	}
	return true;
}

// The foot IK's CORRECTION of a leg bone (the rotation it adds to the animation's own local rotation) may change by at most CORRECTION_TURN_DEG a frame: the animation's own
// motion passes untouched. A leg that is released and re-engaged by the IK within a few frames (the ground ray under a swinging foot missing, a foot out of reach for a frame, the
// pin letting go) used to pop: a calf turned 64 degrees in one frame, sprinting up a 30 degree slope while turning (transition_snap_lab).
void FootIKV2CoreNative::limit_correction_turn() {
	if ((double)owner->get("influence") < 0.999) { // (the skeleton is blending the modifier in or out, a roll: its own blend is the smoothing; the memory starts again afterwards)
		corr_turn_prev.clear();
		return;
	}
	const double max_turn = Math::deg_to_rad(CORRECTION_TURN_DEG) * delta_physics * 60.0; // (per frame at 60 Hz, per second otherwise)
	for (size_t i = 0; i < legs.size() && i < anim_local.size(); i++) {
		const Leg &leg = legs[i];
		const int bones[3] = { leg.hip, leg.knee, leg.foot };
		if (String(debug_state.get(leg.side, "")) == "released") {
			released_at[leg.side] = frames();
		}
		const bool near_release = frames() - (int)released_at.get(leg.side, -100) <= (int)std::ceil(RELEASE_WINDOW_FRAMES / (delta_physics * 60.0) - 0.001); // only a leg the IK just let go of or took back is slowed: a steadily engaged one (the 45 degree strafe) lagged and hung
		for (int k = 0; k < 3; k++) {
			const int bone = bones[k];
			const Quaternion final_local = skel->get_bone_pose_rotation(bone);
			Quaternion correction = (anim_local[i][k].inverse() * final_local).normalized();
			if (correction.w < 0.0f) {
				correction = -correction;
			}
			if (near_release && corr_turn_prev.has(bone) && frames() - (int)corr_turn_frame.get(bone, -100) <= (int)std::ceil(2.0 / (delta_physics * 60.0) - 0.001)) {
				const Quaternion before = corr_turn_prev[bone];
				const Quaternion between = (before.inverse() * correction).normalized();
				const double angle = 2.0 * std::acos(std::min(std::abs((double)between.w), 1.0));
				if (angle > max_turn) {
					correction = before.slerp(correction, (real_t)(max_turn / angle)).normalized();
					skel->set_bone_pose_rotation(bone, (anim_local[i][k] * correction).normalized());
				}
			}
			corr_turn_prev[bone] = correction;
			corr_turn_frame[bone] = frames();
		}
	}
}

// LabGeneralPlayground: the walk over every surface (`--foot-ik-v2-check`) and the scripted replays (ramp / idle check), with their verdicts.

#include "lab_gp_common.h"
#include "player_pose_native.h"
#include "player_slope_clips_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_action.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace godot::gp;

namespace {
bool env(const char *p_name) {
	return !OS::get_singleton()->get_environment(p_name).is_empty();
}
} // namespace

void LabGeneralPlayground::move_to_spot(int64_t p_index) {
	if (env("DBG_STANCE") && p_index == 1) {
		probe_stance();
	}
	const Spot &spot = SPOTS[p_index];
	const Ref<Script> session = script("session");
	if ((bool)session->get("active")) {
		session->set("detail", vformat("surface %d of %d: %s", p_index + 1, SPOT_COUNT, spot.name));
	}
	if (_spot_down && String(spot.kind) == "ramp") { // --spot-down: start near the ramp's top, facing down it
		const double theta = Math::deg_to_rad(RAMP_ANGLES[spot.index]);
		const double start_z = -RAMP_RUN * 0.5 + 0.9;
		const double along = (start_z - 0.2 * Math::sin(theta)) / Math::cos(theta); // distance along the ramp from its centre
		const double ramp_y = RAMP_RUN * 0.5 * Math::sin(theta) - RAMP_LIP * Math::cos(theta) + 0.2 * Math::cos(theta) - along * Math::sin(theta);
		player->set_global_position(Vector3(lane_x(spot.lane), ramp_y + 0.05, start_z));
		player->set_rotation(Vector3(0.0, Math_PI, 0.0)); // forward is now +Z, down the ramp
	} else {
		// The looped view starts standing on the floor: a 0.35 m drop plays the landing clip (knees bent) for over a second of every pass.
		player->set_global_position(Vector3(lane_x(spot.lane), _spot_loop ? 0.02 : 0.35, RAMP_RUN * 0.5 + (_spot_loop ? LOOP_BACKOFF : START_BACKOFF)));
		player->set_rotation(Vector3()); // model forward is -Z, the ramps' climb direction
	}
	player->set("velocity", Vector3());
	_settle = 0;
	_walk = 0;
}

void LabGeneralPlayground::run_check() {
	if (_settle < SETTLE_FRAMES) {
		++_settle;
		return;
	}
	const Spot &spot = SPOTS[_spot];
	_still_frames = (_walk > 100 && flat_speed() < 0.05) ? _still_frames + 1 : 0;
	const bool at_edge = _walk_frames != WALK_FRAMES && _still_frames >= 6; // (a video run stops at the top edge instead of waiting there and falling off it)
	const bool past_top = _walk_frames != WALK_FRAMES && (at_edge || player->get_global_position().z < -RAMP_RUN * 0.5 - 0.4);
	if (_walk < _walk_frames + (_spot_loop ? LOOP_EXTRA_FRAMES : 0) && !past_top) { // the looped view walks longer
		++_walk;
		player->set("movement_input_override", Vector2(0.0, -1.0)); // walk forward, up the surface
		measure(spot.name);
		if (env("DBG_SLIP")) {
			slip_probe(spot.name);
		}
		Object *player_body = body();
		AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)player_body->get("anim_player"));
		if ((_walk % 10 == 0 || (_walk <= 70 && _walk % 3 == 0)) && env("DBG_PACE")) {
			const StringName clip = String(anim->get_current_animation()).trim_prefix("moves/");
			const bool is_slope = PlayerSlopeClips::is_slope_clip(clip);
			UtilityFunctions::print("DBG_PACE ", spot.name, " ", _walk, " ", clip, vformat(" hspeed=%.3f scale=%.3f ref=%.3f floor_deg=%.1f pos=%.3f len=%.3f", flat_speed(), anim->get_speed_scale(),
					is_slope ? PlayerSlopeClips::ref_speed(clip) : -1.0, (double)player_body->get("floor_slope_deg"), anim->get_current_animation_position(), anim->get_current_animation_length()));
		}
		if (env("DBG_SLOPE") && _walk % (OS::get_singleton()->get_environment("DBG_SLOPE") == "2" ? 4 : 20) == 0) {
			UtilityFunctions::print("DBG_SLOPE ", _walk, " anim=", anim->get_current_animation(), vformat(" floor_deg=%.1f ahead=%.1f on_floor=%s speed=%.2f y=%.2f z=%.2f", (double)player_body->get("floor_slope_deg"),
					(double)player_body->get("ahead_slope_deg"), Object::cast_to<CharacterBody3D>(player)->is_on_floor(), flat_speed(), (double)player->get_global_position().y, (double)player->get_global_position().z));
		}
		return;
	}
	if (env("DBG_SLIP")) {
		slip_report(spot.name);
	}
	String top;
	if (String(spot.kind) == "ramp") {
		top = vformat(" (ramp top y=%.2f at z=%.2f)", RAMP_RUN * 0.5 * Math::sin(Math::deg_to_rad(RAMP_ANGLES[spot.index])), -RAMP_RUN * 0.5);
	}
	UtilityFunctions::print("SPOT_END ", spot.name, vformat(" y=%.2f z=%.2f", (double)player->get_global_position().y, (double)player->get_global_position().z), top);
	player->set("movement_input_override", Vector2());
	if (_only_spot >= 0) {
		if (_spot_loop) {
			// The same surface again: the foot IK forgets the ramp's top first (a bare teleport made contact events of its own), and the scene is NOT reloaded.
			_v2->call("reset_state");
			move_to_spot(_spot);
			_settle = -IDLE_SETTLE_FRAMES; // the walk-to-idle blend settles before the next walk starts
			return;
		}
	} else {
		++_spot;
		if (_spot < SPOT_COUNT) {
			move_to_spot(_spot);
			return;
		}
	}
	const bool real_walk = PlayerTempWalk::get_use_in_headless() || DisplayServer::get_singleton()->get_name() != "headless";
	const bool passed = _worst_ankle <= ANKLE_TOLERANCE && _worst_tilt <= TILT_TOLERANCE_DEG && _worst_clip <= (real_walk ? REAL_WALK_CLIP_TOLERANCE : CLIP_TOLERANCE) &&
			_tip_clip_max <= SURFACE_TIP_CLIP_LIMIT && _tip_float_events <= FORWARD_FLOAT_FRAMES && _tip_float_max <= FORWARD_FLOAT_LIMIT && _pose_faults == 0;
	UtilityFunctions::print(vformat("FOOT_IK_V2_CHECK %s surfaces=%d frames=%d ankle_err=%.4f@%s tilt=%.1f@%s ", passed ? "PASS" : "FAIL", SPOT_COUNT, _walk_frames, _worst_ankle,
									_worst_ankle_spot, _worst_tilt, _worst_tilt_spot) +
			vformat("clip=%.4f@%s limits=%.3f/%.1f/%.3f foot_step=%.3f@%s faults=%d %s", _worst_clip, _worst_clip_spot, ANKLE_TOLERANCE, TILT_TOLERANCE_DEG, CLIP_TOLERANCE, _worst_step,
					_worst_step_spot, _pose_faults, tip_summary()));
	_finished = true;
	script("session")->call("finish", get_tree(), passed);
}

// --- user scenario: replay of the live session on the closest ramp ---
void LabGeneralPlayground::place_on_ramp() {
	if (_stairs_walk_lane >= 0) {
		script("stairs_walk")->call("place", player, lane_x(_stairs_walk_lane), _replay[0], STAIR_HEIGHTS[0] * STAIR_STEPS, RAMP_RUN * 0.5, TREAD, STAIR_STEPS);
		_settle = 0;
		_walk = 0;
		return;
	}
	if (_stairs_start) {
		// Fixed tests: 0.6 m drop onto step 3 of the 0.10 m stairs. The fuzz drops it 0.3 m above the tread under (x, z).
		const int tread = Math::clamp((int)Math::round((RAMP_RUN * 0.5 - _stairs_z) / TREAD), 0, STAIR_STEPS - 1);
		const double drop = _fuzz ? STAIR_HEIGHTS[0] * (double)(tread + 1) + 0.3 : 0.6;
		player->set_global_position(Vector3(lane_x(4) + _stairs_x, drop, _stairs_z));
		player->set_rotation(Vector3(0.0, Math::deg_to_rad(13.2), 0.0));
	} else {
		const double angle = Math::deg_to_rad(RAMP_ANGLES[_ramp_index]);
		// Top surface of the tilted 0.4 m slab at this z, plus a small drop so it settles onto it.
		double surface_y = RAMP_RUN * 0.5 * Math::sin(angle) - _start.y * Math::tan(angle) + 0.2 / Math::cos(angle) - RAMP_LIP * Math::cos(angle);
		if (_from_floor) {
			surface_y = 0.0; // start on the floor beside the ramp, as the live session did
		}
		player->set_global_position(Vector3(lane_x(LATERAL_LANE + _ramp_index) + _start.x, surface_y + 0.3, _start.y));
		player->set_rotation(Vector3(0.0, Math::deg_to_rad((double)_start.z), 0.0));
	}
	player->set("velocity", Vector3());
	_settle = 0;
	_walk = 0;
}

void LabGeneralPlayground::run_ramp_check() {
	if (_settle < SETTLE_FRAMES) {
		++_settle;
		return;
	}
	int64_t frames_left = _walk;
	Dictionary step;
	const bool hop = has_arg("--hop-ramp2");
	for (int i = 0; i < _replay.size(); ++i) {
		const Dictionary candidate = _replay[i];
		int64_t length = (int64_t)candidate["frames"];
		if (hop) { // (the video replay's segments are in 60 Hz frames: at 30 Hz the walk covered twice the ground and the character fell off the ramp)
			length = std::max<int64_t>((int64_t)Math::round((double)length * (double)Engine::get_singleton()->get_physics_ticks_per_second() / 60.0), 1);
		}
		if (frames_left < length) {
			step = candidate;
			break;
		}
		frames_left -= length;
	}
	if (step.is_empty()) {
		finish_ramp_check();
		return;
	}
	const String name = step["name"];
	const bool entered = name != _segment;
	Input *input = Input::get_singleton();
	if (entered && step.has("yaw")) {
		Vector3 rotation = player->get_rotation();
		rotation.y = Math::deg_to_rad((double)step["yaw"]);
		player->set_rotation(rotation);
	}
	Vector3 turned = player->get_rotation();
	turned.y += Math::deg_to_rad((double)step.get("yaw_rate", 0.0)); // a smooth turn, per frame
	player->set_rotation(turned);
	if (step.has("mouse_yaw_rate")) {
		player->call("_apply_yaw", Math::deg_to_rad((double)step["mouse_yaw_rate"])); // the mouse: the head leads, then the body (or a turn clip) follows
	}
	if (entered && env("DBG_POS")) {
		UtilityFunctions::print("DBG_POS ", name, " pos=", player->get_global_position(), vformat(" yaw=%.0f", (double)Math::rad_to_deg(player->get_rotation().y)));
	}
	if (entered && step.has("teleport")) { // a video run: put the player on the next ramp instead of walking and jumping to it
		_v2->call("reset_state"); // the held feet, springs and pelvis of the old place are forgotten
		player->set_global_position(step["teleport"]);
		player->set("velocity", Vector3());
	}
	if (entered && (bool)step.get("crouch_press", false)) {
		Ref<InputEventAction> press;
		press.instantiate();
		press->set_action("crouch");
		press->set_pressed(true);
		input->parse_input_event(press);
	}
	if (entered && step.has("action")) {
		Object *player_body = body();
		const StringName action = step["action"];
		const bool clip_ok = player_body->call("play_action_animation", action, 1.0, 0.15);
		const Ref<AnimationLibrary> library = player_body->get("_lib");
		UtilityFunctions::print("TURN_CLIP ", action, " played=", clip_ok, " length=", library->has_animation(action) ? (double)library->get_animation(action)->get_length() : -1.0,
				vformat(" yaw_before=%.1f", (double)Math::rad_to_deg(player->get_rotation().y)));
	}
	if (has_arg("--cam-fixed") && name == "tr_idle" && frames_left == 0) {
		// a camera that does NOT turn with the character: the feet are seen staying put, then stepping
		Camera3D *cam = memnew(Camera3D);
		add_child(cam);
		const Vector3 target = player->get_global_position() + Vector3(0.0, 0.7, 0.0);
		cam->set_global_position(target + Vector3(2.7, 1.4, 2.3));
		cam->look_at(target, Vector3(0, 1, 0));
		cam->set_fov(42.0);
		cam->make_current();
	}
	if ((bool)step.get("sprint", false)) {
		input->action_press("sprint");
	} else {
		input->action_release("sprint");
	}
	if (entered && (bool)step.get("jump", false)) {
		input->action_press("jump");
		_jump_pressed_at = _walk;
	} else if (input->is_action_pressed("jump") && _walk > _jump_pressed_at + 2) {
		input->action_release("jump");
	}
	debug_step(step, frames_left);
	_frames_in_segment = frames_left;
	_pelvis_limit = step.get("pelvis_limit", (double)INFINITY);
	_drift_limit = step.get("max_drift", (double)INFINITY);
	if (frames_left == 0) {
		_segment_start_xz = Vector2(player->get_global_position().x, player->get_global_position().z);
	}
	_grade_now = (bool)step.get("grade", true) && (!_idle_checking || frames_left >= (int64_t)step.get("settle", IDLE_SETTLE_FRAMES));
	player->set("movement_input_override", step["input"]);
	++_walk;
	measure_ramp();
}

void LabGeneralPlayground::finish_ramp_check() {
	save_topdown();
	player->set("movement_input_override", Vector2());
	double look_worst = 0.0;
	const Array looked = _look_stats.keys();
	for (int i = 0; i < looked.size(); ++i) {
		const Array look = _look_stats[looked[i]];
		look_worst = std::max(look_worst, (double)look[0]);
		UtilityFunctions::print(vformat("  planted %-12s clearance_max=%.3f frames_over_%.0fcm=%d of %d", looked[i], look[0], LOOK_PLANTED_LIMIT * 100.0, look[1], look[2]));
	}
	const PackedStringArray args = user_args();
	if (args.has("--sprint-slope")) {
		UtilityFunctions::print(vformat("SPRINT_SLOPE bad_frames=%d (limit 3)", _sprint_slope_bad));
	}
	if (args.has("--crouch-ramp")) {
		UtilityFunctions::print(vformat("CROUCH_RAMP bad_frames=%d (limit 0)", _crouch_bad));
	}
	if (args.has("--turn-ramp") || args.has("--turn-after-stop")) {
		UtilityFunctions::print(vformat("TURN_RAMP slide_frames=%d limit=%d", _turn_slide_frames, TURN_SLIDE_LIMIT));
	}
	if (args.has("--jump-turn")) {
		UtilityFunctions::print(vformat("JUMP_TURN wrong_way_frames=%d limit=%d", _wrong_way_frames, WRONG_WAY_LIMIT));
	}
	const bool jump_happened = _jump_air_frames >= 5 || !args.has("--jump-stairs"); // (the claim of --jump-stairs: the body really leaves the floor)
	if (args.has("--jump-stairs")) {
		UtilityFunctions::print(vformat("JUMP_STAIRS air_frames=%d (needs >= 5)", _jump_air_frames));
	}
	if (_look_sides) {
		const Array lifted = _lift_max.keys();
		for (int i = 0; i < lifted.size(); ++i) {
			UtilityFunctions::print(vformat("  swing lift %-12s max=%.3f", lifted[i], _lift_max[lifted[i]]));
		}
		UtilityFunctions::print(vformat("LOOK_SIDES planted_clearance_max=%.3f limit=%.3f (target %.3f)", look_worst, _look_limit, LOOK_PLANTED_FAIL));
	}
	const bool passed = _tip_clip_max <= TIP_CLIP_LIMIT && _tip_float_max <= _float_limit && _pelvis_excess <= 0.0 && _drift_excess <= 0.0 && _foot_step_max <= _foot_step_limit &&
			look_worst <= _look_limit && _wrong_way_frames <= WRONG_WAY_LIMIT && _sprint_slope_bad <= 3 && _crouch_bad == 0 && _turn_slide_frames <= TURN_SLIDE_LIMIT && jump_happened;
	for (int i = 0; i < _replay.size(); ++i) {
		const Dictionary segment = _replay[i];
		const Array stats = _tip_by_spot.get(String(segment["name"]), Array::make(0.0, 0.0, 0, 0));
		UtilityFunctions::print(vformat("  segment %-10s frames=%3d tip_clip_max=%.3f tip_float_max=%.3f clip_frames=%d float_frames=%d", segment["name"], segment["frames"],
				stats[0], stats[1], stats[2], stats[3]));
	}
	UtilityFunctions::print("LEDGE_PUSH_FRAMES ", _ledge_push_frames);
	UtilityFunctions::print(vformat("FOOT_IK_V2_%s %s frames=%d %s foot_step_max=%.3f limits=clip<=%.3f,float<=%.3f", _idle_checking ? "IDLE_CHECK" : "RAMP_CHECK",
			passed ? "PASS" : "FAIL", _walk, tip_summary(), _foot_step_max, TIP_CLIP_LIMIT, _float_limit));
	_finished = true;
	script("session")->call("finish", get_tree(), passed);
}

// Independent of the modifier: casts its own ray from high above and compares the sole to that.
void LabGeneralPlayground::measure_ramp() {
	debug_measure_ramp();
	const bool turning = _segment == "tr_left" || _segment == "tr_right";
	if (turning && _frames_in_segment > 5) {
		for (int s = 0; s < 2; ++s) {
			const StringName &side = sides()[s];
			const Vector3 foot = pub(leg(side)["foot"]).origin;
			if (_turn_prev_foot.has(side) && !(bool)dbg("debug_stepping", side, false) && !(bool)_turn_prev_stepping.get(side, false)) {
				const double moved = foot.distance_to((Vector3)_turn_prev_foot[side]);
				if (moved > TURN_SLIDE_PER_FRAME && (double)dbg("debug_plant_weight", side, 0.0) >= 0.95) {
					++_turn_slide_frames; // a planted foot that is not stepping moves with the turning body
					if (env("DBG_SLIDE")) {
						UtilityFunctions::print("DBG_SLIDE pf=", (int64_t)Engine::get_singleton()->get_physics_frames(), " ", side, vformat(" d=%.4f", moved), " state=", dbg("debug_state", side), "/",
								dbg("debug_skip_reason", side), vformat(" plant=%.2f", (double)dbg("debug_plant_weight", side, -1)));
					}
				}
			}
			_turn_prev_foot[side] = foot;
			_turn_prev_stepping[side] = dbg("debug_stepping", side, false);
		}
	}
	CharacterBody3D *character = Object::cast_to<CharacterBody3D>(player);
	if (_segment == "jump" && !character->is_on_floor()) {
		++_jump_air_frames;
	}
	if (_segment == "cr_press" && _frames_in_segment >= 20 && (bool)player->get("_crouched") != has_arg("--on-floor")) {
		++_crouch_bad; // crouched on the steep ramp, or not crouched on the floor
	}
	if (_segment == "sl_run" && _frames_in_segment >= SPRINT_SLOPE_SETTLE) {
		if (flat_speed() > SPRINT_SLOPE_MAX_SPEED || (StringName)body()->get("_slope_clip") == StringName()) {
			++_sprint_slope_bad; // still sprinting up the slope: too fast, or not the slope clip
		}
	}
	if (_segment.begins_with("jt_") && character->is_on_floor()) {
		const Vector2 slide(velocity().x, velocity().z);
		if (slide.length() > 1.5) {
			const Vector3 local = Basis(Vector3(0, 1, 0), player->get_rotation().y).inverse().xform(Vector3(slide.x, 0.0, slide.y));
			if (Vector2(local.x, local.z).normalized().dot(((Vector2)body()->get("_anim_input_smoothed")).normalized()) < 0.0) {
				++_wrong_way_frames; // the clip walks one way and the body goes the opposite way
			}
		}
	}
	if (_drift_limit < (double)INFINITY) {
		const double drift = Vector2(player->get_global_position().x, player->get_global_position().z).distance_to(_segment_start_xz);
		_drift_excess = std::max(_drift_excess, drift - _drift_limit);
	}
	const double pelvis_drop = _v2->get("debug_pelvis_drop");
	if (_frames_in_segment >= PELVIS_GRACE_FRAMES && pelvis_drop > _pelvis_limit) {
		_pelvis_excess = std::max(_pelvis_excess, pelvis_drop - _pelvis_limit);
	}
	if (_walk >= MEASURE_AFTER && !((Vector3)_v2->call("ledge_push")).is_zero_approx()) {
		++_ledge_push_frames; // the safe-zone nudge would walk the body this frame
	}
	if (_walk < MEASURE_AFTER) {
		return;
	}
	const Ref<Script> turn = script("turn_check");
	for (int s = 0; s < 2; ++s) {
		const StringName &side = sides()[s];
		const Dictionary bones = leg(side);
		if (bones.is_empty()) {
			continue;
		}
		// the IK's CORRECTION (final foot minus the animated ankle) in the published frame: the body turning, swaying or lagging moves both alike and is not a pop
		const Basis final_basis = _v2->get("final_basis");
		const Vector3 correction = final_basis.inverse().xform(pub(bones["foot"]).origin - (Vector3)dbg("debug_animated_ankle", side, Vector3()));
		_foot_step_max = std::max(_foot_step_max, (double)turn->call("step", _turn_prev, side, correction, _grade_now, dbg("debug_stepping", side, false), pose_fault(side)));
		if (_look_sides) {
			grade_planted(side);
		}
		if (_grade_now && !(bool)dbg("debug_stepping", side, false)) { // a step floats by design
			grade_tip(side, _segment);
			grade_heel(side, _segment);
		}
	}
}

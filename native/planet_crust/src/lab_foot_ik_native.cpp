// The foot IK labs' shared functions and the small nodes; the ledge course, the viewer and the slope sweep are in lab_foot_ik_views_native.cpp.

#include "lab_foot_ik_native.h"

#include "lab_check_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr const char *PLAYGROUND = "res://tests/manual/playground/general_playground.tscn";

Dictionary segment(const String &p_name, const Vector2 &p_input, int p_frames, bool p_grade) {
	Dictionary made;
	made["name"] = p_name;
	made["input"] = p_input;
	made["frames"] = p_frames;
	made["grade"] = p_grade;
	return made;
}

struct WalkMode {
	const char *name;
	Vector2 input;
	int frames;
	double start_x; // from the lane's middle
	int start_tread; // -1 = in front of the stairs
	double yaw; // degrees
};
const WalkMode WALK_MODES[] = {
	{ "diagl", Vector2(-0.707, -0.707), 100, 1.0, -1, 0.0 },
	{ "diagr", Vector2(0.707, -0.707), 100, -1.0, -1, 0.0 },
	{ "sidel", Vector2(-1.0, 0.0), 80, 1.0, 3, 0.0 },
	{ "sider", Vector2(1.0, 0.0), 80, -1.0, 3, 0.0 },
	// the live log: body turned 76 degrees to the stairs, strafe left climbs, strafe right descends
	{ "sideup", Vector2(-1.0, 0.0), 230, 0.0, -1, -76.0 },
	{ "sidedown", Vector2(1.0, 0.0), 120, 0.0, 10, -76.0 },
};

const WalkMode *walk_mode(const String &p_name) {
	for (const WalkMode &mode : WALK_MODES) {
		if (p_name == mode.name) {
			return &mode;
		}
	}
	return nullptr;
}

struct Scenario {
	const char *label;
	int frames; // the limit (0: until the lab reports)
	const char *args;
};
constexpr Scenario SCENARIOS[] = {
	{ "flat floor, ramps 15/30/45, stairs 0.10 and 0.20 (each walked to its far end; the 0.35 m stairs are not walkable)", 0, "--foot-ik-v2-check --check-frames=1000" },
	{ "idle replay at 30 Hz", 0, "--foot-ik-v2-idle-check --ticks=30 --hop-ramp2" },
	{ "idle replay at 120 Hz", 0, "--foot-ik-v2-idle-check --ticks=120 --hop-ramp2" },
	{ "stairs walk up", 600, "--foot-ik-v2-idle-check --stairs-walk=0" },
	{ "stairs walk down", 600, "--foot-ik-v2-idle-check --stairs-walk=0:down" },
	{ "stairs walk backward", 700, "--foot-ik-v2-idle-check --stairs-walk=0:back:0.05" },
	{ "stairs walk sideways left", 900, "--foot-ik-v2-idle-check --stairs-walk=0:sidel" },
	{ "stairs walk sideways right", 900, "--foot-ik-v2-idle-check --stairs-walk=0:sider" },
	{ "stairs walk diagonal left", 900, "--foot-ik-v2-idle-check --stairs-walk=0:diagl" },
	{ "stairs walk diagonal right", 900, "--foot-ik-v2-idle-check --stairs-walk=0:diagr" },
	{ "stairs sideways up", 900, "--foot-ik-v2-idle-check --stairs-walk=0:sideup" },
	{ "stairs sideways down", 900, "--foot-ik-v2-idle-check --stairs-walk=0:sidedown" },
	{ "standing at the ramp side (the drop is seen from in front and above)", 400, "--spawn=ramp-edge --cam-edge" },
	{ "ramp strafe", 1200, "--foot-ik-v2-ramp-check" },
	{ "idle across the ramp slope", 1600, "--foot-ik-v2-idle-check" },
	{ "idle across the 30 degree ramp", 1600, "--foot-ik-v2-idle-check --ramp-index=1" },
	{ "idle across the 45 degree ramp", 1600, "--foot-ik-v2-idle-check --ramp-index=2 --start-on-ramp" },
	{ "idle facing up the 45 degree ramp", 1600, "--foot-ik-v2-idle-check --ramp-index=2 --uphill" },
	{ "idle on stairs, tip against a riser", 900, "--foot-ik-v2-idle-check --stairs" },
	{ "idle on the stairs' edge (one foot over the 0.38 m drop, seen from in front and above)", 900, "--foot-ik-v2-idle-check --stairs-edge --cam-edge-flip" },
	{ "jump on the 45 degree ramp", 900, "--foot-ik-v2-idle-check --jump45" },
	{ "jump turned in the air, landing slide", 400, "--foot-ik-v2-idle-check --jump-turn" },
	{ "sprint up the 30 degree ramp", 400, "--foot-ik-v2-idle-check --sprint-slope" },
	{ "crouch refused on the 45 degree ramp", 300, "--foot-ik-v2-idle-check --crouch-ramp" },
	{ "turn in place on the 30 degree ramp (smooth mouse turn)", 480, "--foot-ik-v2-idle-check --turn-ramp --cam-fixed" },
	{ "turn in place on the 45 degree ramp (smooth mouse turn)", 480, "--foot-ik-v2-idle-check --turn-ramp --ramp-index=2 --cam-fixed" },
	{ "turn in place on the flat floor (smooth mouse turn)", 480, "--foot-ik-v2-idle-check --turn-ramp --on-floor --cam-fixed" },
	{ "fast flick turn in place on the flat floor (360 deg/s)", 450, "--foot-ik-v2-idle-check --turn-ramp --turn-fast --on-floor --cam-fixed" },
	{ "fast flick turn in place on the 30 degree ramp (360 deg/s)", 450, "--foot-ik-v2-idle-check --turn-ramp --turn-fast --cam-fixed" },
	{ "fast flick turn in place on the 45 degree ramp (360 deg/s)", 450, "--foot-ik-v2-idle-check --turn-ramp --turn-fast --ramp-index=2 --cam-fixed" },
	{ "look to the sides, up and down: flat floor", 700, "--foot-ik-v2-idle-check --look-sides --on-floor" },
	{ "look to the sides, up and down: 15 degree ramp", 700, "--foot-ik-v2-idle-check --look-sides --ramp-index=0" },
	{ "look to the sides, up and down: 30 degree ramp", 700, "--foot-ik-v2-idle-check --look-sides --ramp-index=1" },
	{ "look to the sides, up and down: 45 degree ramp", 700, "--foot-ik-v2-idle-check --look-sides --ramp-index=2" },
	{ "turn in place on the stairs, dz 0", 2800, "--foot-ik-v2-idle-check --stairs-turn=0" },
	{ "turn in place on the stairs, dz 0.12", 2800, "--foot-ik-v2-idle-check --stairs-turn=0.12" },
	{ "turn in place on the stairs, dz -0.12", 2800, "--foot-ik-v2-idle-check --stairs-turn=-0.12" },
	{ "turn in place on the stairs, dz -1.41", 2800, "--foot-ik-v2-idle-check --stairs-turn=-1.41:-0.39" },
	{ "idle on stairs (leg pop)", 700, "" },
	{ "jump onto the stairs", 450, "--foot-ik-v2-idle-check --jump-stairs" },
	{ "flat floor turns", 1300, "--spawn=flat-turn" },
	{ "ramp edge turns", 1300, "--spawn=ramp-edge-turn" },
};
constexpr int SCENARIO_COUNT = sizeof(SCENARIOS) / sizeof(SCENARIOS[0]);

} // namespace

// --- the session ---

LabSession &LabSession::get() {
	static LabSession *session = memnew(LabSession); // (never freed: its strings must not outlive godot-cpp's own teardown)
	return *session;
}

PackedStringArray LabSession::user_args() {
	return get().active ? get().args : OS::get_singleton()->get_cmdline_user_args();
}

void LabSession::finish(SceneTree *p_tree, bool p_ok) {
	if (get().active) {
		get().finished = true;
		get().passed = p_ok;
	} else {
		p_tree->quit(p_ok ? 0 : 1);
	}
}

void LabFootIkSession::_ready() {
	from = lab_argument("--from", "1").to_int();
	to = lab_argument("--to", "1000000").to_int(); // stop after scenario N (--from=1 --to=10: the first ten)
	repeat = MAX((int)lab_argument("--repeat", "1").to_int(), 1);
	only = lab_argument("--only");
	loop = lab_flag("--loop");
	tuning = lab_flag("--ik-tune");
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(100);
	label = memnew(Label);
	label->set_position(Vector2(120.0, 8.0)); // (x = 120: the recordings drew it about 80 px too far left, cutting off the start of its text)
	label->set_size(Vector2(1100.0, 80.0));
	label->add_theme_font_size_override("font_size", 22);
	label->add_theme_color_override("font_color", Color(1.0, 0.95, 0.4));
	label->add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0));
	label->add_theme_constant_override("outline_size", 6);
	layer->add_child(label);
	add_child(layer);
	if (tuning) { // (the tuning lab runs in the background: it must neither take the keyboard focus nor capture the user's mouse, which the game does at its start)
		set_process_priority(1000); // (last in every frame: whatever captured the mouse during the frame is undone before the next input)
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	}
	LabSession::get().active = true;
	index = from - 2;
	pass = repeat; // (so the first next() moves on to scenario `from` instead of playing the one before it)
	callable_mp(this, &LabFootIkSession::adopt).call_deferred();
}

// The lab scenes replace the current scene, so this node moves under the root to survive them.
void LabFootIkSession::adopt() {
	SceneTree *tree = get_tree();
	reparent(tree->get_root());
	tree->set_current_scene(nullptr);
	next();
}

void LabFootIkSession::skip_unwanted() {
	while (index < SCENARIO_COUNT && !only.is_empty() && !String(SCENARIOS[index].label).contains(only)) {
		index++;
	}
}

void LabFootIkSession::next() {
	if (index >= 0 && index < SCENARIO_COUNT && pass < repeat) {
		pass++; // the same scenario again
	} else {
		pass = 1;
		index++;
	}
	skip_unwanted();
	if (index >= SCENARIO_COUNT && loop) {
		index = from - 1;
		skip_unwanted();
	}
	if (index >= SCENARIO_COUNT || index >= to) {
		UtilityFunctions::print("SESSION_DONE ", String(" | ").join(results));
		get_tree()->quit(0);
		return;
	}
	const Scenario &scenario = SCENARIOS[index];
	LabSession &session = LabSession::get();
	session.args = String(scenario.args).split(" ", false);
	const PackedStringArray own = OS::get_singleton()->get_cmdline_user_args();
	for (const String &arg : own) { // (recording options: the lab shows the feet from the side; --cam-side-flip: from the other side)
		for (const char *start : { "--cam-side", "--cam-edge", "--cam-feet", "--slowmo", "--dbg", "--joint-log", "--ik-tune", "--walk-frames=" }) {
			if (arg.begins_with(start)) {
				session.args.push_back(arg);
				break;
			}
		}
	}
	session.finished = false;
	session.passed = true;
	session.detail = String();
	Engine::get_singleton()->set_physics_ticks_per_second(60);
	limit = scenario.frames;
	const String ticks = lab_argument("--frames"); // stop the scenario after N game ticks, for a short recording
	if (!ticks.is_empty()) {
		limit = MAX((int)ticks.to_int(), 1);
	}
	// (--slowmo=N: the recording is drawn N times per game tick, --fixed-fps 60*N; a scenario's length counts drawn frames)
	limit *= MAX((int)lab_argument("--slowmo", "1").to_int(), 1);
	frames = 0;
	title = vformat("TEST %d of %d\n%s", index + 1, SCENARIO_COUNT, scenario.label);
	if (repeat > 1) {
		title += vformat("   (pass %d/%d)", pass, repeat);
	}
	label->set_text(title);
	UtilityFunctions::print("SESSION_START ", title.replace("\n", " "));
	get_tree()->change_scene_to_file(PLAYGROUND);
}

void LabFootIkSession::_process(double) {
	const LabSession &session = LabSession::get();
	if (tuning && Input::get_singleton()->get_mouse_mode() != Input::MOUSE_MODE_VISIBLE) {
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	}
	if (!title.is_empty()) {
		label->set_text(session.detail.is_empty() ? title : title + "\n" + session.detail);
	}
	if (tuning) {
		return;
	}
	if (index < 0 || index >= SCENARIO_COUNT || gap > 0) {
		gap = MAX(gap - 1, 0);
		return;
	}
	frames++;
	if (session.finished || (limit > 0 && frames >= limit)) {
		const char *verdict = !session.finished ? "timed" : session.passed ? "PASS" : "FAIL";
		results.push_back(vformat("%s: %s", SCENARIOS[index].label, verdict));
		UtilityFunctions::print("SESSION_END ", SCENARIOS[index].label, " ", verdict);
		gap = 5; // let the old scene settle before the next one loads
		callable_mp(this, &LabFootIkSession::next).call_deferred();
	}
}

// --- the stairs walks ---

Array lab_foot_ik::stairs_walk_replay(const String &p_mode, double p_dz) {
	const WalkMode *side = walk_mode(p_mode);
	const bool back = p_mode == "back";
	const String mode = side != nullptr || back || p_mode == "down" ? p_mode : String();
	Dictionary walk = segment("stairs_walk", side != nullptr ? side->input : Vector2(0.0, back ? 1.0 : -1.0), side != nullptr ? side->frames : back ? 140 : 200, false);
	Dictionary settle = segment("stairs_idle", Vector2(), 40, false); // after the drop at the start
	for (Dictionary *one : { &walk, &settle }) {
		(*one)["mode"] = mode;
		(*one)["dz"] = p_dz;
	}
	return side != nullptr || back ? Array::make(settle, walk) : Array::make(walk);
}

void lab_foot_ik::stairs_walk_place(CharacterBody3D *p_player, double p_lane_x, const Dictionary &p_replay, double p_top_y, double p_edge_z, double p_tread, int p_steps) {
	const String mode = p_replay.get("mode", "");
	const double dz = p_replay.get("dz", 0.0);
	p_player->set_velocity(Vector3());
	if (const WalkMode *side = walk_mode(mode)) {
		const bool in_front = side->start_tread < 0;
		p_player->set_rotation(Vector3(0.0, Math::deg_to_rad(side->yaw), 0.0));
		p_player->set_global_position(Vector3(p_lane_x + side->start_x, in_front ? 0.3 : p_top_y / p_steps * (side->start_tread + 1) + 0.3,
				(in_front ? p_edge_z + 1.5 : p_edge_z - (side->start_tread + 0.5) * p_tread) + dz));
	} else if (mode.is_empty()) {
		p_player->set_rotation(Vector3());
		p_player->set_global_position(Vector3(p_lane_x, 0.3, p_edge_z + 1.5));
	} else {
		const bool back = mode == "back";
		p_player->set_global_position(Vector3(p_lane_x + (back ? 0.71 : 0.0), p_top_y + (back ? 0.05 : 0.3), p_edge_z - (p_steps - 0.5) * p_tread + dz));
		p_player->set_rotation(Vector3(0.0, back ? Math::deg_to_rad(-2.18) : Math_PI, 0.0));
	}
}

// --- the turn in place ---

Array lab_foot_ik::turn_replay(double p_start_yaw, const String &p_mode) {
	constexpr int SETTLE = 2; // the snap frames themselves are not graded
	const auto graded = [](const String &p_name, int p_frames, const char *p_key, double p_value) {
		Dictionary made = segment(p_name, Vector2(), p_frames, true);
		made["settle"] = SETTLE;
		made[p_key] = p_value;
		return made;
	};
	if (p_mode == "hold") { // just stand there: the idle loop's seams show, nothing else moves the legs
		return Array::make(graded("idle_hold", 900, "yaw", p_start_yaw));
	}
	const bool quick = p_mode == "quick";
	Array steps = Array::make(segment("idle_start", Vector2(), 60, false));
	const double fine = quick ? 6.0 : 2.0; // degrees a step
	for (int i = 0; i < (int)(360.0 / fine); i++) {
		steps.push_back(graded(vformat("idle_turn_%03d", i), quick ? 6 : 10, "yaw", p_start_yaw + i * fine));
	}
	// big fast snaps (a quick turn on the spot): the body carries the feet with it. That is NOT a step, and a stepper that treats it as one drags the foot
	// behind the turn (the loop)
	constexpr double SNAP_DEG = 40.0;
	for (int i = 0; i < (int)(360.0 / SNAP_DEG); i++) {
		steps.push_back(graded(vformat("idle_snap_%03d", i), 14, "yaw", p_start_yaw + i * SNAP_DEG));
	}
	if (quick) { // smooth turns (a constant yaw rate, like the mouse) are KNOWN OPEN: only the fuzz runs them, the suite does not
		for (const double rate : { 3.0, -3.0, 8.0, -8.0, 20.0, -20.0 }) {
			steps.push_back(graded(vformat("idle_smooth_%+d", (int)rate), 45, "yaw_rate", rate));
		}
	}
	return steps;
}

double lab_foot_ik::turn_step(Dictionary &r_previous, const StringName &p_side, const Vector3 &p_at, bool p_graded, bool p_stepping, double p_pose_fault) {
	constexpr int STEPPING_RUN_LIMIT = 120; // frames a foot may keep stepping in a row (a smooth turn is 120)
	double moved = 0.0;
	if (p_graded) {
		const String key = "run_" + String(p_side);
		const int run = p_stepping ? (int)r_previous.get(key, 0) + 1 : 0;
		r_previous[key] = run;
		if (r_previous.has(p_side)) {
			moved = p_at.distance_to(r_previous[p_side]);
		}
		String why;
		if (run > STEPPING_RUN_LIMIT) {
			why = vformat("stepping %d frames in a row", run);
		} else if (p_pose_fault > 0.0) {
			why = "impossible leg pose (knee wrong way / past a cap)";
		} else if (moved > TURN_FOOT_STEP_LIMIT) {
			why = vformat("foot moved %.3f m against the body in one frame", moved);
		}
		// the first of each kind, once per run: what to look at when the fuzz reports a fail
		const String kind = "why_" + why.get_slice(" ", 0);
		if (!why.is_empty() && !r_previous.has(kind)) {
			r_previous[kind] = true;
			UtilityFunctions::print(vformat("TURN_FAULT frame=%d side=%s %s", (int64_t)Engine::get_singleton()->get_physics_frames(), p_side, why));
		}
		if (run > STEPPING_RUN_LIMIT || p_pose_fault > 0.0) {
			moved = 9.9;
		}
	}
	r_previous[p_side] = p_at;
	return moved;
}

double lab_foot_ik::pose_fault(const FootIKV2Modifier *p_v2, const StringName &p_side) {
	// m the knee may sit behind the hip-to-foot line: a knee bent the wrong way sits ~0.2 m behind, the ramp strafe measured 3.1-3.6 cm at 66 deg flexion (a
	// knee turned sideways with the strafing foot), and the first step up a 0.20 m stair 4.6-4.7 cm at 25 deg
	constexpr double BEHIND_LIMIT = 0.05;
	const Dictionary leg = p_v2->_legs[p_side], &pose = p_v2->final_pose;
	const int hip_bone = leg["hip"], knee_bone = leg["knee"], foot_bone = leg["foot"];
	if (!pose.has(hip_bone) || !pose.has(knee_bone) || !pose.has(foot_bone)) {
		return 0.0;
	}
	const Vector3 hip = ((Transform3D)pose[hip_bone]).origin, thigh = ((Transform3D)pose[knee_bone]).origin - hip;
	const Vector3 shank = ((Transform3D)pose[foot_bone]).origin - hip - thigh;
	const Vector3 line = (thigh + shank).normalized();
	const Vector3 off = thigh - line * thigh.dot(line);
	const double flexion = 180.0 - Math::rad_to_deg((-thigh).angle_to(shank));
	const double swing = Math::rad_to_deg(Vector3(0, -1, 0).angle_to(thigh.normalized()));
	const Vector3 bend = p_v2->final_basis.xform((Vector3)leg["rest_pole"]);
	const Vector3 promised = bend - line * bend.dot(line); // the bend direction the solver promises: the rest pole put off the hip-to-foot line
	const double behind = promised.length() > 0.001 ? -off.dot(promised.normalized()) : 0.0;
	const double flexion_cap = p_v2->max_knee_flexion_deg, swing_cap = p_v2->max_hip_swing_deg; // (1 degree of tolerance on both)
	const bool bad = behind > BEHIND_LIMIT || (flexion_cap > 0.0 && flexion > flexion_cap + 1.0) || (swing_cap > 0.0 && swing > swing_cap + 1.0);
	if (bad && OS::get_singleton()->get_environment("FOOT_IK_V2_FAULT_LOG") == "1") {
		UtilityFunctions::print(vformat("POSE_FAULT frame=%d side=%s behind=%.3f/%.3f flexion=%.1f/%.1f swing=%.1f/%.1f", (int64_t)Engine::get_singleton()->get_physics_frames(), p_side,
				behind, BEHIND_LIMIT, flexion, flexion_cap, swing, swing_cap));
	}
	return bad ? 9.9 : 0.0;
}

// --- where the player starts ---

void lab_foot_ik::spawn(Node3D *p_player) {
	struct Spot {
		const char *name;
		Vector3 at;
		double yaw; // degrees
		bool turns;
	};
	static const Spot SPOTS[] = {
		{ "flat-turn", Vector3(0.0, 0.3, 0.0), 21.8, true }, // the control: the edge's turns on open floor
		{ "stun", Vector3(62.0, 0.3, 64.0), 0.0, false }, // the start of the stun course: walk forward (-z) into the sliding pillars and the sweeper bar
		{ "hits", Vector3(88.0, 0.3, 20.0), -70.0, false }, // before the hit reactions: boxes, cars and big enemies come from -z towards the dummies, seen from the side
		{ "dummies", Vector3(92.0, 0.3, 82.0), -40.0, false }, // before the dummy drops: they fall towards +z, seen from the +z side
		{ "ramp-edge-turn", Vector3(-4.94, 0.85, 0.13), 21.8, true },
		{ "ramp-edge", Vector3(-4.94, 0.85, 0.13), 21.8, false },
	};
	const PackedStringArray args = LabSession::user_args();
	Spot chosen = { "", Vector3(3.65, 0.45, 1.22), -174.3, false };
	for (const Spot &spot : SPOTS) {
		if (args.has(String("--spawn=") + spot.name)) {
			chosen = spot;
			break;
		}
	}
	if (chosen.turns) {
		LabFootIkEdgeTurn *turn = memnew(LabFootIkEdgeTurn);
		turn->player = p_player;
		p_player->get_parent()->add_child(turn);
	}
	p_player->set_global_position(chosen.at);
	p_player->set_rotation(Vector3(0.0, Math::deg_to_rad(chosen.yaw), 0.0));
}

void LabFootIkEdgeTurn::_physics_process(double) {
	constexpr int SETTLE = 150, SMOOTH_FRAMES = 240, HOLD = 60, SNAP_HOLD = 40, SNAPS = 8;
	constexpr double SMOOTH_DEG_PER_FRAME = 1.5, SNAP_DEG = 45.0;
	const auto turn = [this](double p_degrees) { player->set_rotation(player->get_rotation() + Vector3(0.0, Math::deg_to_rad(p_degrees), 0.0)); };
	int at = ++frame - SETTLE;
	if (at <= 0) {
		return;
	}
	if (at <= SMOOTH_FRAMES) {
		turn(SMOOTH_DEG_PER_FRAME);
		return;
	}
	at -= SMOOTH_FRAMES + HOLD;
	if (at > 0 && at <= SMOOTH_FRAMES) {
		turn(-SMOOTH_DEG_PER_FRAME);
		return;
	}
	at -= SMOOTH_FRAMES + HOLD;
	if (at > 0 && at <= SNAPS * SNAP_HOLD && (at - 1) % SNAP_HOLD == 0) {
		turn(SNAP_DEG);
	}
}

// --- the performance probe ---

void LabFootIkPerfProbe::_ready() {
	set_physics_process(OS::get_singleton()->get_environment("FOOT_IK_V2_PERF_LOG") == "1");
}

void LabFootIkPerfProbe::_physics_process(double) {
	const int64_t frame = Engine::get_singleton()->get_physics_frames();
	if (frame - window_start < 60) {
		return;
	}
	window_start = frame;
	const auto monitor = [](Performance::Monitor p_which) { return Performance::get_singleton()->get_monitor(p_which); };
	UtilityFunctions::print(vformat("[FOOT_IK_V2_ENGINE_PERF] frame=%d fps=%.1f process_ms=%.2f physics_ms=%.2f ", frame, Engine::get_singleton()->get_frames_per_second(),
									monitor(Performance::TIME_PROCESS) * 1000.0, monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0) +
			vformat("objects=%d nodes=%d orphan_nodes=%d static_mem_mb=%.2f draw_calls=%d primitives=%d video_mem_mb=%.2f", (int64_t)monitor(Performance::OBJECT_COUNT),
					(int64_t)monitor(Performance::OBJECT_NODE_COUNT), (int64_t)monitor(Performance::OBJECT_ORPHAN_NODE_COUNT), monitor(Performance::MEMORY_STATIC) / 1048576.0,
					(int64_t)monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME), (int64_t)monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME),
					monitor(Performance::RENDER_VIDEO_MEM_USED) / 1048576.0));
	diff_node_tree();
	if (FootIKV2Debug::is_enabled()) {
		UtilityFunctions::print(FootIKV2Debug::report());
	}
}

void LabFootIkPerfProbe::diff_node_tree() {
	std::set<String> now;
	std::map<std::pair<String, String>, int> added; // parent, class -> count
	int count = 0;
	std::vector<Node *> open = { get_tree()->get_root() };
	while (!open.empty()) {
		Node *node = open.back();
		open.pop_back();
		const String path = String(node->get_path());
		now.insert(path);
		if (!known_paths.empty() && !known_paths.count(path)) {
			count++;
			added[{ node->get_parent() != nullptr ? String(node->get_parent()->get_path()) : String("?"), node->get_class() }]++;
		}
		for (int i = 0; i < node->get_child_count(); i++) {
			open.push_back(node->get_child(i));
		}
	}
	if (count > 0) {
		UtilityFunctions::print(vformat("[FOOT_IK_V2_NODE_SPAWN] +%d nodes this window:", count));
		for (const auto &entry : added) {
			UtilityFunctions::print(vformat("    parent=%s class=%s count=%d", entry.first.first, entry.first.second, entry.second));
		}
	}
	known_paths = std::move(now);
}

// --- the comparison row and the picture ---

void LabFootIkRow::_ready() {
	if (DisplayServer::get_singleton()->get_name() != "headless" && lab_flag("--comparison-row")) {
		show_row();
	}
}

// Not F6 (that toggles the foot IK) and not a player action.
void LabFootIkRow::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
	if (key == nullptr || !key->is_pressed() || key->is_echo() || key->get_keycode() != KEY_F7) {
		return;
	}
	if (Node *shown = Object::cast_to<Node>(ObjectDB::get_instance(row))) {
		shown->queue_free();
		row = ObjectID();
	} else {
		show_row();
	}
}

void LabFootIkRow::show_row() {
	LabFootIkViewer *viewer = memnew(LabFootIkViewer);
	viewer->embedded = true;
	viewer->set_position(Vector3(17.5, 0.0, -12.0));
	row = viewer->get_instance_id();
	get_parent()->call_deferred("add_child", viewer); // the lab is still setting up its own children
}

void LabFootIkCapture::_ready() {
	out = lab_argument("--out", "lab.png");
	next_shot = lab_argument("--after", "30").to_float();
	act_at = lab_argument("--act_at", "25").to_float();
	tap = lab_argument("--tap").split(",", false);
	hold = lab_argument("--hold").split(",", false);
	frames = lab_argument("--frames", "1").to_int();
	const String pitch = lab_argument("--pitch"); // the third-person camera's
	if (!pitch.is_empty()) {
		OS::get_singleton()->set_environment("PLAYER_PITCH", pitch);
	}
	start = Time::get_singleton()->get_ticks_msec();
	add_child(lab_scene(PLAYGROUND));
}

void LabFootIkCapture::_process(double) {
	const double seconds = (Time::get_singleton()->get_ticks_msec() - start) / 1000.0;
	if (seconds >= act_at && !tapped) {
		tapped = true;
		Input *input = Input::get_singleton();
		for (const String &action : tap) {
			input->action_press(action);
			input->action_release(action);
			lab_press(action);
		}
		for (const String &action : hold) {
			input->action_press(action);
		}
	}
	if (seconds >= next_shot && taken < frames) {
		const String path = frames == 1 ? out : out.replace(".png", vformat("_%d.png", taken));
		get_viewport()->get_texture()->get_image()->save_png(path);
		UtilityFunctions::print("LAB_SHOT saved ", path);
		next_shot += 0.25;
		if (++taken >= frames) {
			get_tree()->quit(0);
		}
	}
}

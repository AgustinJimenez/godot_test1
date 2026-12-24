#include "lab_locomotion_native.h"

#include "foot_ik_modifier_native.h"
#include "foot_ik_v2_install_native.h"
#include "player_modifiers_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

// --- a run that changes direction ---

namespace {
struct Leg {
	const char *name;
	Vector2 input; // x right, y back: -1 is forward
	bool sprint;
	int frames;
};
const Leg LEGS[] = { { "start", Vector2(0.0, -1.0), true, 150 }, { "reverse", Vector2(0.0, 1.0), true, 150 }, { "forward again", Vector2(0.0, -1.0), true, 150 }, { "strafe", Vector2(1.0, 0.0), true, 120 },
	{ "diagonal", Vector2(-0.7, -0.7), true, 120 }, { "stop", Vector2(), false, 90 } };
constexpr int LEG_COUNT = 6, REVERSE = 1, STOP = 5;
constexpr double LEAN_REVERSE_MIN = 6.0, LEAN_MAX = 19.0; // deg: the lean in the reversal's braking, at least; any lean, at most
constexpr double SNAP_TURN_MAX = 70.0; // deg a joint may turn in one frame (the clip changes of the run: sprint to walk, back to forward)
constexpr int SNAP_BODY_MAX = 2;

String table(const std::vector<double> &p_values) {
	PackedStringArray out;
	for (size_t i = 0; i < p_values.size(); i++) {
		out.push_back(vformat("%s:%.1f", LEGS[i].name, p_values[i]));
	}
	return String(", ").join(out);
}
} // namespace

void LocomotionDirectionLab::_ready() {
	lean = !lab_flag("--no-lean");
	stop_clip = !lab_flag("--no-stop");
	lab_box(this, Vector3(400.0, 0.4, 400.0), Vector3(0.0, -0.2, 0.0));
	lab_sun(this, Vector3(-50.0, 35.0, 0.0));
	player = lab_player(this);
	FootIKV2InstallNative::install(player->body, player->skeleton);
	player->inertia_lean_enabled = lean;
	player->run_stop_enabled = stop_clip;
	const bool trace = lab_flag("--joint-log=trace");
	joints = memnew(LabJointRecorder)->setup(player->skeleton, "direction", trace, player->body->anim_player);
	joints->print_each = trace || lab_flag("--joint-log");
	add_child(joints);
	if (lab_flag("--shots")) {
		camera = memnew(Camera3D);
		add_child(camera);
	}
	task = play();
}

LabTask LocomotionDirectionLab::play() {
	Input *input = Input::get_singleton();
	std::vector<double> lean_peak(LEG_COUNT, 0.0), speed_peak(LEG_COUNT, 0.0);
	int stop_frames = 0; // the run-stop clip played
	double end_speed = -1.0;
	co_await lab_physics_frames(this, 59); // the player settles
	for (leg = 0; leg < LEG_COUNT; leg++) {
		if (leg > 0) {
			joints->phase = LEGS[leg].name;
			joints->mark(String("leg ") + LEGS[leg].name);
		}
		for (leg_frame = 1; leg_frame <= LEGS[leg].frames; leg_frame++) {
			co_await lab_physics_frame(this);
			input->action_release("sprint");
			player->movement_input_override = LEGS[leg].input;
			if (LEGS[leg].sprint) {
				input->action_press("sprint");
			}
			if (const PlayerInertiaLeanModifier *modifier = Object::cast_to<PlayerInertiaLeanModifier>((Object *)player->_inertia_lean)) {
				lean_peak[leg] = MAX(lean_peak[leg], modifier->get_lean_deg());
			}
			const double speed = Vector2(player->get_velocity().x, player->get_velocity().z).length();
			speed_peak[leg] = MAX(speed_peak[leg], speed);
			if (leg == STOP) {
				stop_frames += player->body->is_action_active() ? 1 : 0;
				end_speed = leg_frame == 60 ? speed : end_speed;
			}
		}
	}
	input->action_release("sprint");
	grade(lean_peak, speed_peak, stop_frames, end_speed);
}

void LocomotionDirectionLab::_process(double) {
	if (camera == nullptr) {
		return;
	}
	camera->make_current(); // (the player's own camera takes over on its first frames)
	const Vector3 at = player->get_global_position();
	camera->look_at_from_position(at + Vector3(3.5, 1.0, 0.0), at + Vector3(0.0, 0.95, 0.0));
	static const int FRAMES[] = { 8, 20, 32, 44, 56, 68, 80, 92, 110 };
	if (leg == REVERSE && std::find(std::begin(FRAMES), std::end(FRAMES), leg_frame) != std::end(FRAMES)) {
		lab_picture(this, vformat("%s/dir_%s_%d.png", lab_argument("--shot-dir", "/tmp"), lean ? "lean" : "nolean", leg_frame));
	}
}

void LocomotionDirectionLab::grade(const std::vector<double> &p_lean, const std::vector<double> &p_speed, int p_stop_frames, double p_end_speed) {
	PackedStringArray failures;
	double worst_turn = 0.0;
	Dictionary body_wide; // leg -> jumps
	for (const LabJointRecorder::Event &event : joints->events) {
		if (event.kind == "turn") {
			worst_turn = MAX(worst_turn, event.value);
		} else if (event.kind == "body") {
			body_wide[event.phase] = (int)body_wide.get(event.phase, 0) + 1;
		}
	}
	if (lean) {
		if (p_lean[REVERSE] < LEAN_REVERSE_MIN) {
			failures.push_back(vformat("the reversal leaned only %.1f deg (wanted %.0f)", p_lean[REVERSE], LEAN_REVERSE_MIN));
		}
		for (int i = 0; i < LEG_COUNT; i++) {
			if (p_lean[i] > LEAN_MAX) {
				failures.push_back(vformat("%s leaned %.1f deg (limit %.0f)", LEGS[i].name, p_lean[i], LEAN_MAX));
			}
		}
	}
	if (stop_clip && p_stop_frames < 20) {
		failures.push_back(vformat("the run stop clip played %d frames (wanted 20+)", p_stop_frames));
	}
	if (p_end_speed > 0.3) {
		failures.push_back(vformat("still moving %.1f m/s 1 s after letting go", p_end_speed));
	}
	if (worst_turn > SNAP_TURN_MAX) {
		failures.push_back(vformat("a joint turned %.0f deg in one frame (limit %.0f)", worst_turn, SNAP_TURN_MAX));
	}
	const Array phases = body_wide.keys();
	for (int64_t i = 0; i < phases.size(); i++) {
		if ((int)body_wide[phases[i]] > SNAP_BODY_MAX) {
			failures.push_back(vformat("%d body-wide jumps in %s", body_wide[phases[i]], phases[i]));
		}
	}
	UtilityFunctions::print(vformat("DIRECTION_CHECK %s stop_frames=%d lean=[%s] speed=[%s] worst_turn=%.0f body_wide=%s %s", failures.is_empty() ? "PASS" : "FAIL", p_stop_frames, table(p_lean), table(p_speed), worst_turn, body_wide,
			String("; ").join(failures)));
	get_tree()->quit(failures.is_empty() ? 0 : 1);
}

// --- transitions ---

namespace {
constexpr double SNAP_LIMIT = 62.0; // deg: the worst so far (a mid-air calf at 58 deg; the clip's own) and a margin, NOT a claim that these are fine (see AGENT_TASKS/099)
constexpr double SNAP_REPORT = 25.0;
constexpr int WARMUP = 45; // frames: the player settles onto the floor

const Vector2 STILL, AHEAD(0.0, -1.0), BACK(0.0, 1.0), LEFT(-1.0, 0.0), RIGHT(1.0, 0.0);

Vector3 bone_at(const Dictionary &p_pose, int p_bone) {
	return Transform3D(p_pose[p_bone]).origin;
}

// The part of the bend a-b-c's middle point that is across the line a-c.
Vector3 across(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	const Vector3 along = (p_c - p_a).normalized();
	return (p_b - p_a) - along * (p_b - p_a).dot(along);
}
} // namespace

void LocomotionSnapLab::_ready() {
	steps = {
		{ "idle", 60, STILL },
		{ "walk", 90, AHEAD },
		{ "sprint", 90, AHEAD, true },
		{ "stop_from_sprint", 60, STILL },
		{ "walk_back", 70, BACK },
		{ "strafe_left", 70, LEFT },
		{ "strafe_right", 70, RIGHT },
		{ "diagonal", 70, Vector2(0.7071, -0.7071) },
		{ "stop", 50, STILL },
		{ "crouch_down", 50, STILL, false, "crouch" },
		{ "crouch_walk", 70, AHEAD },
		{ "stand_up", 50, STILL, false, "crouch" },
		{ "run_into_jump", 40, AHEAD, true },
		{ "jump", 90, AHEAD, true, "jump" },
		{ "after_landing", 60, STILL },
		{ "roll", 90, AHEAD, false, "roll" },
		{ "end", 40, STILL },
	};
	if (lab_flag("--look")) {
		steps = {
			{ "idle", 40, STILL },
			{ "look_slow_right", 120, STILL, false, nullptr, -1.0 },
			{ "look_hold", 40, STILL },
			{ "look_flick_left", 30, STILL, false, nullptr, 8.0 },
			{ "look_settle", 60, STILL },
			{ "walk_turning_right", 120, AHEAD, false, nullptr, -1.5 },
			{ "walk_flick", 20, AHEAD, false, nullptr, 9.0 },
			{ "walk_on", 40, AHEAD },
			{ "sprint_turning", 100, AHEAD, true, nullptr, 2.0 },
			{ "stop_after_sprint", 50, STILL },
			{ "fast_spin", 45, STILL, false, nullptr, 12.0 },
			{ "end", 50, STILL },
		};
	}
	pairs = lab_flag("--pairs");
	if (pairs) { // (the segment of a pair is "A>B")
		const Step states[] = { { "idle", 0, STILL }, { "walk", 0, AHEAD }, { "sprint", 0, AHEAD, true }, { "back", 0, BACK }, { "strafe_l", 0, LEFT }, { "strafe_r", 0, RIGHT }, { "diag_fl", 0, Vector2(-0.7071, -0.7071) },
			{ "diag_br", 0, Vector2(0.7071, 0.7071) } };
		steps.clear();
		for (const Step &from : states) {
			for (const Step &to : states) {
				if (&from != &to) {
					steps.push_back({ "warm", 45, from.input, from.sprint });
					steps.push_back({ vformat("%s>%s", from.name, to.name), 40, to.input, to.sprint });
				}
			}
		}
	}
	report = !lab_env("SNAP_REPORT").is_empty();
	edge = lab_argument("--ramp-edge", "0").to_float();
	ticks = lab_argument("--ticks", "60").to_float();
	Engine::get_singleton()->set_physics_ticks_per_second((int)ticks);
	build();
	task = play();
}

void LocomotionSnapLab::build() {
	const double tilt = lab_argument("--slope", "0").to_float();
	slope = Math::abs(edge != 0.0 ? edge : tilt);
	Node3D *ground = memnew(Node3D); // (the floor's top passes through its origin: it tilts about it)
	add_child(ground);
	if (edge != 0.0) {
		lab_box(ground, Vector3(200.0, 1.0, 100.0), Vector3(0.0, -0.5, 50.0));
		Node3D *ramp = memnew(Node3D);
		add_child(ramp);
		lab_box(ramp, Vector3(200.0, 1.0, 100.0), Vector3(0.0, -0.5, -50.0));
		ramp->set_rotation_degrees(Vector3(edge, 0.0, 0.0));
	} else {
		lab_floor(ground, 200.0);
	}
	ground->set_rotation_degrees(Vector3(tilt, 0.0, 0.0));
	lab_box_mesh(ground, Vector3(200.0, 1.0, 200.0), Vector3(0.0, -0.5, 0.0), lab_paint(Color(0.32, 0.34, 0.37))); // (it and the marker posts are for recordings)
	for (int i = -20; i <= 20; i++) {
		lab_box_mesh(ground, Vector3(0.12, 0.8, 0.12), Vector3(1.5, 0.4, i * 2.0));
	}
	lab_sun(this, Vector3(-50.0, 30.0, 0.0));
	player = lab_player(this, Vector3(0.0, 0.05, edge != 0.0 ? 4.0 : 0.0));
	camera = memnew(Camera3D);
	camera->set_fov(50.0);
	add_child(camera);
	camera->set_current(true);
}

// The camera follows the player from the side and a little behind.
void LocomotionSnapLab::follow(bool p_first) {
	const Vector3 target = player->get_global_position() + Vector3(0.0, 0.9, 0.0), wanted = target + Vector3(3.2, 0.9, 3.4);
	camera->look_at_from_position(p_first ? wanted : camera->get_global_position().lerp(wanted, 0.12), target);
}

LabTask LocomotionSnapLab::play() {
	Input *input = Input::get_singleton();
	double ms = 0.0;
	int moving_frames = 0;
	for (int i = 0; i < WARMUP; i++) {
		co_await lab_physics_frame(this);
		follow(i == 0);
	}
	skeleton = player->skeleton;
	const double scale = lab_argument("--scale", "1").to_float();
	if (scale != 1.0) {
		player->body->set_scale(Vector3(scale, scale, scale)); // (the IK measures its own legs)
	}
	skeleton->connect("skeleton_updated", callable_mp(this, &LocomotionSnapLab::on_pose));
	if (!lab_env("SNAP_NOIK").is_empty()) {
		player->body->_foot_ik->set_active(false);
	}
	for (const Step &step : steps) {
		segment = step.name;
		segment_frame = 0;
		player->movement_input_override = step.input;
		if (step.sprint) {
			input->action_press("sprint");
		}
		if (step.press != nullptr) {
			tap = tap_action(step.press);
		}
		const bool moving = segment == "walk" || segment == "sprint" || segment == "strafe_left" || segment == "diagonal";
		for (int i = 0; i < step.frames; i++) {
			co_await lab_physics_frame(this);
			follow(false);
			segment_frame++;
			if (step.yaw_rate != 0.0) {
				player->_apply_yaw(Math::deg_to_rad(step.yaw_rate)); // the mouse
			}
			print_source();
			print_foot();
			print_knee();
			if (moving) {
				ms += Performance::get_singleton()->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0;
				moving_frames++;
			}
		}
		if (step.sprint) {
			input->action_release("sprint");
		}
	}
	finish(ms, moving_frames);
}

LabTask LocomotionSnapLab::tap_action(StringName p_action) {
	lab_press(p_action, true);
	co_await lab_seconds(this, 0.1);
	lab_press(p_action, false);
}

Quaternion LocomotionSnapLab::local_turn(int p_bone) const {
	return (skeleton->get_bone_global_pose(skeleton->get_bone_parent(p_bone)).basis.inverse() * skeleton->get_bone_global_pose(p_bone).basis).orthonormalized().get_rotation_quaternion();
}

void LocomotionSnapLab::on_pose() {
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		const String name = skeleton->get_bone_name(bone), lower = name.to_lower();
		if (skeleton->get_bone_parent(bone) < 0 || lower.contains("index") || lower.contains("middle") || lower.contains("ring") || lower.contains("pinky") || lower.contains("thumb")) {
			continue;
		}
		const Quaternion local = local_turn(bone);
		const auto last = last_turn.find(bone);
		if (last != last_turn.end()) {
			const double turned = lab_degrees_between(last->second, local) * ticks / 60.0; // (per 60 Hz frame)
			Worst &entry = worst[segment];
			if (turned > entry.turn) {
				entry = { turned, name, segment_frame };
			}
			worst_all = MAX(worst_all, turned);
			if (report && turned >= SNAP_REPORT) {
				events.push_back(vformat("%s f%d %s %.0f deg", segment, segment_frame, name, turned));
			}
		}
		last_turn[bone] = local;
	}
}

void LocomotionSnapLab::finish(double p_ms, int p_frames) {
	if (pairs) {
		std::vector<std::pair<String, Worst>> rows;
		for (const Step &step : steps) {
			if (step.name != "warm" && worst.count(step.name)) {
				rows.push_back({ step.name, worst[step.name] });
			}
		}
		std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.second.turn > b.second.turn; });
		for (size_t i = 0; i < MIN(rows.size(), (size_t)14); i++) {
			UtilityFunctions::print(vformat("SNAP_PAIR %-18s worst %5.1f deg  %s  (frame %d)", rows[i].first, rows[i].second.turn, rows[i].second.bone, rows[i].second.frame));
		}
		UtilityFunctions::print(vformat("SNAP_PAIRS %d transitions, the median worst %.1f deg", (int)rows.size(), rows.empty() ? 0.0 : rows[rows.size() / 2].second.turn));
	} else {
		for (const Step &step : steps) {
			const Worst &entry = worst[step.name];
			UtilityFunctions::print(vformat("SNAP_SEGMENT %-18s worst %5.1f deg  %s  (frame %d)", step.name, entry.turn, entry.bone, entry.frame));
		}
	}
	for (const String &event : events) {
		UtilityFunctions::print("SNAP_EVENT ", event);
	}
	if (p_frames > 0) {
		UtilityFunctions::print(vformat("SNAP_PERF physics process %.3f ms a frame over %d moving frames (headless; foot IK %s)", p_ms / p_frames, p_frames, lab_env("SNAP_NOIK").is_empty() ? "on" : "OFF"));
	}
	const double limit = lab_argument("--limit", String::num(SNAP_LIMIT)).to_float();
	const bool passed = worst_all <= limit;
	UtilityFunctions::print(vformat("SNAP_RESULT %s worst_one_frame_rotation=%.1f deg (limit %.0f) slope=%.0f", passed ? "PASS" : "FAIL", worst_all, limit, slope));
	get_tree()->quit(passed ? 0 : 1);
}

// The animation's own turn of a leg or arm bone in one frame, read before the modifiers have run: tells a snap in the clip from one added by a modifier.
void LocomotionSnapLab::print_source() {
	static const bool wanted = !lab_env("SNAP_SOURCE").is_empty();
	if (!wanted) {
		return;
	}
	for (const char *role : { "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot", "RightArm", "RightForeArm" }) {
		const int bone = skeleton->find_bone(player->body->resolve_bone_name(role));
		if (bone < 0) {
			continue;
		}
		const Quaternion local = local_turn(bone);
		const auto last = last_animated.find(bone);
		const double turned = last != last_animated.end() ? lab_degrees_between(last->second, local) : 0.0;
		if (turned >= SNAP_REPORT) {
			UtilityFunctions::print(vformat("SNAP_SOURCE %s f%d %s pose-before-modifiers turned %.1f", segment, segment_frame, role, turned));
		}
		last_animated[bone] = local;
	}
}

// The left foot's IK state in the crouch segments (or in SNAP_FOOT_SEG, frames 81 to 90).
void LocomotionSnapLab::print_foot() {
	static const bool wanted = !lab_env("SNAP_FOOT").is_empty();
	static const String only = lab_env("SNAP_FOOT_SEG");
	if (!wanted || !(only.is_empty() ? segment == "crouch_down" || segment == "crouch_walk" : only == segment && segment_frame >= 81 && segment_frame <= 90)) {
		return;
	}
	const FootIKV2Modifier *ik = player->body->_foot_ik;
	const StringName side("left");
	const int foot = skeleton->find_bone(player->body->resolve_bone_name("LeftFoot"));
	const Vector3 moved = ik->final_pose.has(foot) ? ik->final_basis.inverse().xform(bone_at(ik->final_pose, foot) - Vector3(ik->debug_animated_ankle.get(side, Vector3()))) : Vector3();
	UtilityFunctions::print("SNAP_FOOT ", segment, " f", segment_frame, " state=", ik->debug_state.get(side, Variant()), "/", ik->debug_skip_reason.get(side, Variant()), vformat(" plant=%.2f", ik->debug_plant_weight.get(side, -1.0)), " step=",
			ik->debug_stepping.get(side, false), vformat(" pelvis_drop=%.3f", ik->debug_pelvis_drop), " rel=", moved.snapped(Vector3(0.001, 0.001, 0.001)), " align=", ik->debug_align.get(side, Dictionary()), " toe_lift=",
			ik->debug_toe_lift.get(side, 0.0), " crouched=", player->_crouched, vformat(" cap_y=%.2f", player->get_global_position().y));
}

// The final left knee against the animated one: how far it moved and how far the direction it bends in turned.
void LocomotionSnapLab::print_knee() {
	static const bool wanted = !lab_env("SNAP_KNEE").is_empty();
	if (!wanted || !(segment_frame == 20 || segment_frame == 40 || (segment == "crouch_walk" && segment_frame <= 7))) {
		return;
	}
	const FootIKV2Modifier *ik = player->body->_foot_ik;
	Vector3 animated[3], final[3]; // hip, knee, foot
	const char *roles[] = { "LeftUpLeg", "LeftLeg", "LeftFoot" };
	for (int i = 0; i < 3; i++) {
		const int bone = skeleton->find_bone(player->body->resolve_bone_name(roles[i]));
		if (!ik->final_pose.has(bone)) {
			return;
		}
		animated[i] = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone).origin);
		final[i] = bone_at(ik->final_pose, bone);
	}
	const Dictionary solve = ik->debug_solve.get(StringName("left"), Dictionary());
	const Vector3 step(0.01, 0.01, 0.01);
	const auto vector = [&](const char *p_name) { return Vector3(solve.get(p_name, Vector3())).snapped(step); };
	UtilityFunctions::print(vformat("SNAP_SOLVE %s f%d across_share=%.2f needed=%.3f clamped=%.3f reach=%.3f", segment, segment_frame, solve.get("across_share", -1.0), solve.get("needed", 0.0), solve.get("clamped_distance", 0.0),
									solve.get("reach", 0.0)),
			" pole=", vector("pole"), " hint_dir=", vector("hint_dir"), " animated_dir=", vector("animated_dir"));
	UtilityFunctions::print(vformat("SNAP_KNEE f%d walk=%.2f level=%s knee_offset=%.3f m bend_dir_turn=%.0f deg foot_offset=%.3f m hip_offset=%.3f", segment_frame, solve.get("walk", -1.0), solve.get("level", "?"),
			final[1].distance_to(animated[1]), Math::rad_to_deg(across(animated[0], animated[1], animated[2]).angle_to(across(final[0], final[1], final[2]))), final[2].distance_to(animated[2]), final[0].distance_to(animated[0])));
}

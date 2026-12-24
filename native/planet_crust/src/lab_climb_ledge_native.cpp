// The ledge lab's script: what the player is made to do, and the grade (lab_climb_native.h). What is measured on the way is in lab_climb_ledge_measure_native.cpp.

#include "lab_bvh_native.h"
#include "lab_climb_native.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "lab_climb_ledge_limits.h"

#include <algorithm>

using namespace godot;

namespace {
const Vector3 START(0.0, 0.05, 3.2);
const Vector3 ON_EDGE(0.0, LEDGE_WALL_TOP, -0.3); // on the wall's top, at its front edge
// standing on the wall top at its back edge and its two side edges (the top is z -1..0)
const Vector3 EDGE_SPOTS[] = { Vector3(0.0, LEDGE_WALL_TOP, -0.85), Vector3(-2.85, LEDGE_WALL_TOP, -0.5), Vector3(2.85, LEDGE_WALL_TOP, -0.5) };
constexpr int EDGES = 3;
constexpr double LOW_WALL_TOP = 2.1; // the wall the standing grab reaches (x +4..+8)
constexpr int DEMO_HANG_FRAMES = 420; // the demo hangs this long (7 s) after being lowered over the edge
} // namespace

bool ClimbLedgeLab::in(std::initializer_list<const char *> p_phases) const {
	for (const char *one : p_phases) {
		if (phase == one) {
			return true;
		}
	}
	return false;
}

void ClimbLedgeLab::build() {
	demo = lab_flag("--demo"); // (a scripted run for a video: grab, shimmy right / left / right, pull up, lower from the edge, let go)
	checking = lab_flag("--climb-check") || demo;
	debug = lab_flag("--ledge-debug");
	shot_dir = lab_argument("--shot-dir", "/tmp");
	light();
	std::vector<StaticBody3D *> boxes = { box(Vector3(0.0, -0.2, 0.0), Vector3(40.0, 0.4, 40.0)), box(Vector3(0.0, LEDGE_WALL_TOP * 0.5, -0.5), Vector3(LEDGE_WALL_HALF_WIDTH * 2.0, LEDGE_WALL_TOP, 1.0)),
		box(Vector3(6.0, LOW_WALL_TOP * 0.5, -0.5), Vector3(4.0, LOW_WALL_TOP, 1.0)) };
	if (lab_flag("--hand-cam")) { // (a section: the wall translucent, so the hand on its lip can be seen from the side)
		Ref<StandardMaterial3D> glass;
		glass.instantiate();
		glass->set_albedo(Color(0.6, 0.7, 0.9, 0.25));
		glass->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
		for (StaticBody3D *one : boxes) {
			Object::cast_to<MeshInstance3D>(one->get_child(1))->set_material_override(glass);
		}
	}
	if (lab_flag("--first-person")) {
		player->third_person_start = false;
	}
	add_player(START);
	player->set_floor_max_angle(Math::deg_to_rad(60.0));
	climb->motion_enabled = !lab_flag("--no-motion");
	if (lab_flag("--grab-key") || lab_flag("--grab-key-no-hold")) { // (the catch needs the jump key held: --grab-key holds it through the jump, --grab-key-no-hold taps it, so the ledge is never caught)
		climb->grab_mode = PlayerClimb::KEY;
	}
	shuffle()->set_seed(7); // (the shimmy varies cycle to cycle: the lab draws the same ones every run)
	hands()->set_record_bones(true);
	const bool trace = lab_flag("--joint-log=trace");
	if (checking || trace || lab_flag("--joint-log")) { // (the check grades the snaps of the final pose by phase; --joint-log prints each, =trace writes user://skeleton_joints.jsonl)
		joints = memnew(LabJointRecorder)->setup(player->skeleton, "climb_lab", trace, player->body->anim_player);
		joints->print_each = trace || lab_flag("--joint-log");
		add_child(joints);
	}
	if (lab_flag("--gals-ledge")) { // the reverse-engineered game's hang / grab / pull-up clips
		gals_apply_ledge_clips(player, true);
	}
	if (lab_flag("--dump-chest")) {
		gals_dump_facing(player);
		gals_dump_rest(player);
		gals_dump_handedness(player);
		gals_dump_chest(player);
		get_tree()->quit();
	}
	player->skeleton->connect("skeleton_updated", callable_mp(this, &ClimbLedgeLab::on_final_pose));
	shots = lab_flag("--climb-shots");
	if (shots) { // PNGs of the hang and the pull-up, from the side or three quarters
		add_camera();
		const bool side = lab_flag("--shot-side");
		camera->look_at_from_position(side ? Vector3(lab_flag("--shot-left") ? -5.0 : 5.0, 1.9, 0.3) : Vector3(2.6, 1.9, 2.4), Vector3(0.0, 1.9, side ? 0.3 : 0.0));
	}
	follow = lab_flag("--video"); // (a camera that follows the body from a three-quarter angle, for --write-movie; the base class makes it)
}

void ClimbLedgeLab::start(const char *p_phase) {
	phase = p_phase;
	phase_frame = 0;
	if (joints != nullptr) {
		joints->phase = phase;
		joints->mark(String("phase ") + phase);
	}
}

LabTask ClimbLedgeLab::next_frame() {
	co_await lab_physics_frame(this);
	phase_frame++;
	if (key_held && !(lab_flag("--grab-key") && phase == "jump")) {
		release("jump");
		key_held = false;
	}
	for (const StringName &action : pressed) {
		Input::get_singleton()->action_release(action);
	}
	pressed.clear();
	const Vector3 now = player->get_global_position();
	if (climb->state != PlayerClimb::FREE && last_place != Vector3()) {
		step_worst[phase] = MAX((double)step_worst.get(phase, 0.0), (double)now.distance_to(last_place));
	}
	last_place = now;
}

LabTask ClimbLedgeLab::hold(double p_x, double p_y, int p_frames) {
	for (int i = 0; i < p_frames; i++) {
		co_await next_frame();
		move(p_x, p_y);
	}
}

void ClimbLedgeLab::tap_key(const StringName &p_action) {
	Input::get_singleton()->action_press(p_action);
	pressed.push_back(p_action);
}

// The lab puts the player somewhere: the pose history of the snap log starts again (a teleport is not a snap of the game's).
void ClimbLedgeLab::put(const Vector3 &p_at, double p_facing_z) {
	player->set_global_position(p_at);
	player->set_velocity(Vector3());
	if (joints != nullptr) {
		joints->forget();
	}
	if (p_facing_z != 0.0) {
		climb->face(Vector3(0.0, 0.0, p_facing_z), 1.0);
	}
}

LabTask ClimbLedgeLab::play() {
	if (!checking) {
		while (true) { // (played by hand: the measures still count its frames)
			co_await next_frame();
		}
	}
	co_await jump_and_hang();
	if (failures.is_empty()) {
		if (demo) {
			co_await demo_moves();
		} else {
			co_await check_moves();
		}
	}
	done();
}

LabTask ClimbLedgeLab::jump_and_hang() {
	co_await hold(0.0, 0.0, 61);
	start("open_jump"); // a jump into open air, far from any wall: no catch is predicted, the arms do not rise
	while (phase_frame < 110) {
		co_await next_frame();
		if (phase_frame == 1) {
			put(Vector3(-14.0, 0.05, 3.2));
		} else if (phase_frame == 4) {
			tap_key("jump");
		}
		open_jump_predicted += climb->anticipating || climb->predicted_eta >= 0.0 ? 1 : 0;
	}
	put(START);
	start("run");
	do {
		co_await next_frame();
		move(0.0, -1.0);
	} while (player->get_global_position().z >= 1.9);
	press("jump");
	key_held = true;
	start("jump");
	while (!hanging()) {
		co_await next_frame();
		if (!hanging() && phase_frame > 120) {
			expect(false, vformat("never caught the ledge (state %d, z %.2f, y %.2f)", climb->state, player->get_global_position().z, player->get_global_position().y));
			co_return;
		}
	}
	grab_snap = climb->_from.distance_to(climb->_hang_position());
	release("jump");
	key_held = false;
	reach_frames = climb->anticipated_frames;
	reach_weight = climb->weight_at_catch;
	start("hang");
	do {
		co_await next_frame();
		move(0.0, 0.0);
		if (phase_frame == 1) {
			adapt_time = climb->get__adapt_len();
		}
	} while (phase_frame < (demo ? 45 : 30) || !climb->ready_for_input());
	hang_error = hand_error;
}

// At the edge facing off it: crouch lowers into a hang (the lowering clip takes a couple of seconds).
LabTask ClimbLedgeLab::lower_from_edge(const char *p_failure) {
	while (phase_frame <= 20 || !hanging()) {
		co_await next_frame();
		if (phase_frame == 1) {
			put(ON_EDGE, 1.0);
		} else if (phase_frame == 10) {
			tap_key("crouch");
		} else if (phase_frame > 300 && !hanging()) {
			expect(false, vformat("%s (state %d)", p_failure, climb->state));
			co_return;
		}
	}
}

LabTask ClimbLedgeLab::demo_moves() {
	start("demo_right");
	co_await hold(1.0, 0.0, 200);
	start("demo_left");
	co_await hold(-1.0, 0.0, 400);
	start("demo_right2");
	co_await hold(1.0, 0.0, 180);
	start("demo_pause");
	co_await hold(0.0, 0.0, 50);
	start("demo_up");
	do {
		co_await hold(0.0, -1.0, 1);
	} while (climb->state != PlayerClimb::FREE || phase_frame <= 20);
	start("demo_stand");
	co_await hold(0.0, 0.0, 61);
	start("demo_edge");
	co_await lower_from_edge("the demo's lowering did not hang");
	if (!failures.is_empty()) {
		co_return;
	}
	start("demo_hang"); // hanging from the edge it was lowered over: a long idle (the feet should stay put for seconds), then let go
	while (phase_frame <= DEMO_HANG_FRAMES + 120) {
		co_await next_frame();
		if (debug && phase_frame % 60 == 1) {
			UtilityFunctions::print("DEMO_HANG f", phase_frame, " feet steps ", feet()->get_steps(), " toe pitch/gap ", ledge_hands()->debug_toe);
		}
		if (phase_frame == DEMO_HANG_FRAMES) {
			tap_key("crouch");
		}
	}
}

LabTask ClimbLedgeLab::check_moves() {
	const double from = player->get_global_position().x;
	start("shimmy");
	co_await hold(1.0, 0.0, SHIMMY_FRAMES);
	shimmied = player->get_global_position().x - from;
	hops = shuffle()->get_hops();
	start("mantle");
	do {
		co_await hold(0.0, -1.0, 1);
	} while (climb->state != PlayerClimb::FREE || phase_frame <= 20);
	start("stand");
	co_await hold(0.0, 0.0, 61);
	expect(Math::abs(player->get_global_position().y - LEDGE_WALL_TOP) <= 0.1 && player->is_on_floor(), vformat("not standing on top (y %.2f)", player->get_global_position().y));
	start("edge");
	co_await lower_from_edge("crouch at the edge did not hang");
	if (!hanging()) {
		co_return;
	}
	hung_from_top = player->get_global_position().y;

	start("leap"); // jump from the hang: up, then the ledge is caught again
	do {
		co_await next_frame();
	} while (phase_frame < 30 || !climb->ready_for_input()); // (the body has adapted to the hang: the leap is accepted)
	const int leapt = phase_frame;
	move(0.0, 1.0); // (the action key alone now pulls up: a leap needs a direction, back off the wall)
	if (lab_flag("--grab-key")) {
		press("jump"); // (the key mode catches only while the key is held: the leap keeps it down)
	} else {
		tap_key("jump");
	}
	while (!regrabbed && phase_frame <= 200) {
		co_await next_frame();
		if (phase_frame == leapt + 2) {
			leap_speed = player->get_velocity().y;
			move(0.0, 0.0);
		} else if (phase_frame > leapt + 2 && hanging()) {
			release("jump");
			regrabbed = true;
		}
	}

	start("drop"); // crouch lets go and the body falls to the ground
	while (phase_frame <= 150) {
		co_await next_frame();
		if (phase_frame == 30 && hanging()) {
			tap_key("crouch");
		}
	}
	end_y = player->get_global_position().y;

	start("edges"); // E on the back and both side edges of the wall hangs from each
	for (const Vector3 &spot : EDGE_SPOTS) {
		phase_frame = 0;
		while (phase_frame < 236) { // (the let-go fades out over a few frames: the next spot is taken after it)
			co_await next_frame();
			if (phase_frame == 1) {
				put(spot);
			} else if (phase_frame == 38) {
				tap_key("interact");
			} else if (phase_frame == 220) {
				edges_hung += hanging() ? 1 : 0;
				climb->release();
			}
		}
	}

	start("edge_e"); // on the edge facing AWAY from it: E turns round and hangs
	while (phase_frame < 270) {
		co_await next_frame();
		if (phase_frame == 1) {
			put(ON_EDGE, -1.0);
		} else if (phase_frame == 40) {
			tap_key("interact");
		} else if (phase_frame == 240) {
			e_hang = hanging();
			climb->release();
		}
	}
	put(ON_EDGE, 1.0);
	start("walk_off"); // holding forward into the 2.5 m drop commits to the fall
	co_await hold(0.0, -1.0, 201);
	walk_off_y = player->get_global_position().y;

	start("stand_grab"); // standing at the wall, the jump key: crouch, spring, hang (no run-up)
	while (stand_frames < 0) {
		co_await next_frame();
		move(0.0, 0.0);
		if (phase_frame == 1) {
			put(Vector3(0.0, 0.05, 0.5), -1.0);
		} else if (phase_frame == 40) {
			tap_key("jump");
		} else if (phase_frame > 40 && hanging()) {
			stand_frames = phase_frame - 40;
		} else if (phase_frame > 300) {
			expect(false, vformat("the standing jump at a 2.1 m wall never hung (state %d, y %.2f)", climb->state, player->get_global_position().y));
			co_return;
		}
	}
	start("stand_hang");
	co_await hold(0.0, 0.0, 60);
	stand_error = hand_error;
}

void ClimbLedgeLab::_process(double p_delta) {
	if (lab_flag("--no-item-ik") && player->skeleton->has_node(NodePath("ItemHandIK"))) {
		Object::cast_to<SkeletonModifier3D>(player->skeleton->get_node_or_null(NodePath("ItemHandIK")))->set_active(false);
	}
	const Dictionary wrists = hands()->get_debug_wrist();
	if (shots && lab_flag("--hand-cam") && wrists.has(StringName("right"))) { // close on the right hand: from the side, above, along the wall, below
		static const Vector3 VIEWS[] = { Vector3(0.45, 0.0, 0.5), Vector3(0.0, 0.4, 0.35), Vector3(0.55, 0.0, -0.05), Vector3(0.2, -0.35, 0.5) };
		const Vector3 wrist = at(wrists, StringName("right"));
		camera->look_at_from_position(wrist + VIEWS[CLAMP(lab_argument("--hand-view").to_int(), (int64_t)0, (int64_t)3)], wrist + Vector3(0.0, 0.0, -0.12));
	}
	if (camera != nullptr && !camera->is_current()) {
		camera->make_current(); // the player's own camera takes over on its first frames
	}
	if (follow && camera != nullptr) {
		const Vector3 focus = player->get_global_position() + Vector3(0.0, 1.2, 0.0);
		follow_focus = follow_focus == Vector3() ? focus : follow_focus.lerp(focus, CLAMP(p_delta * 4.0, 0.0, 1.0));
		camera->look_at_from_position(follow_focus + (demo ? Vector3(1.1, 0.2, 1.1) : Vector3(3.0, 0.4, 1.9)), follow_focus);
	}
	const double left = hold_error("left"), right = hold_error("right"); // the skeleton is posed by now (the physics tick runs before it)
	hand_error = left < 0.0 || right < 0.0 ? INFINITY : MAX(left, right);
	measure_eye();
	measure_fingers();
	measure_knees();
	measure_clipping();
	if (debug) {
		debug_lines();
	}
	if (!shots) {
		return;
	}
	static const std::map<String, std::vector<int>> PICTURES = { { "hang", { 2, 5, 8, 11, 15, 20, 25, 35 } }, { "shimmy", { 8, 16, 24, 32 } }, { "edge", { 12, 25, 40, 60, 90 } }, { "leap", { 12, 25, 40, 60, 90 } },
		{ "drop", { 12, 25, 40, 60, 90 } }, { "jump", { 36, 40, 44, 46 } }, { "stand_grab", { 42, 52, 62, 72, 82, 92, 102, 112 } }, { "stand_hang", { 10, 30 } }, { "mantle", { 10, 35, 60, 85, 110 } } };
	const auto found = PICTURES.find(phase);
	if (found != PICTURES.end() && std::find(found->second.begin(), found->second.end(), phase_frame) != found->second.end()) {
		get_viewport()->get_texture()->get_image()->save_png(vformat("%s/climb_%s_%d.png", shot_dir, phase, phase_frame));
	}
}

// The snaps of the final pose by phase: {phase: [body-wide jumps, worst turn deg, worst move cm]}.
Dictionary ClimbLedgeLab::snaps() const {
	Dictionary summary;
	for (const LabJointRecorder::Event &event : joints->events) {
		Array entry = summary.get(event.phase, Array::make(0, 0.0, 0.0));
		if (event.kind == "body") {
			entry[0] = (int)entry[0] + 1;
		} else {
			const int slot = event.kind == "turn" ? 1 : 2;
			entry[slot] = MAX((double)entry[slot], Math::snapped(event.value, 0.1));
		}
		summary[event.phase] = entry;
	}
	return summary;
}

void ClimbLedgeLab::grade() {
	expect(hang_error <= HAND_TOLERANCE, vformat("hands %.3f m from the ledge (limit %.2f)", hang_error, HAND_TOLERANCE));
	expect(shimmied >= 0.35, vformat("shimmied only %.2f m", shimmied)); // (a hand takes 0.3 s to hop and the body slows to a third while it does)
	expect(edges_hung >= EDGES && hops >= 2, vformat("E hung from %d of %d edges, %d hand hops", edges_hung, EDGES, hops));
	expect(e_hang && walk_off_y <= 0.2, vformat("E at the edge hung %s, walking off ended at y %.2f", e_hang, walk_off_y));
	expect(hung_from_top >= 0.0 && leap_speed >= 4.0 && end_y <= 0.2, vformat("drop-to-hang %.2f, leap speed %.1f, regrab %s, end y %.2f", hung_from_top, leap_speed, regrabbed, end_y));
	expect(stand_frames >= 0 && stand_error <= HAND_TOLERANCE, vformat("standing grab: hung after %d frames, hands %.3f m from the ledge (limit %.2f)", stand_frames, stand_error, HAND_TOLERANCE));
	const Dictionary snapped = snaps();
	const Array phases = snapped.keys();
	for (int64_t i = 0; i < phases.size(); i++) {
		const String name = phases[i];
		const Array entry = snapped[name];
		const int body_wide = name == "edges" ? 7 : (name == "edge_e" ? 4 : 2); // (body-wide jumps, 8 joints or more over what they ever did, a phase may have)
		expect((int)entry[0] <= body_wide && (double)entry[1] <= SNAP_TURN_MAX && (double)entry[2] <= SNAP_MOVE_MAX,
				vformat("snaps in %s: %d body-wide jumps, worst turn %.0f deg, worst move %.0f cm", name, entry[0], entry[1], entry[2]));
	}
	expect(eye_inside == 0, vformat("the first-person eye was inside the wall for %d frames", eye_inside));
	expect(finger_low >= FINGER_GAP_MIN && finger_high <= FINGER_GAP_MAX, vformat("the fingers on the ledge: %.3f..%.3f m from its top (limits %.3f..%.3f)", finger_low, finger_high, FINGER_GAP_MIN, FINGER_GAP_MAX));
	expect(twist_peak >= TWIST_MIN && bob_high - bob_low >= BOB_MIN, vformat("the shimmy is a rail: torso twist %.3f rad (wanted %.2f), hip bounce %.3f m (wanted %.2f)", twist_peak, TWIST_MIN, bob_high - bob_low, BOB_MIN));
	const Array lengths = feet()->get_step_lengths();
	const double shortest = lengths.is_empty() ? 0.0 : (double)lengths.min(), longest = lengths.is_empty() ? 0.0 : (double)lengths.max();
	expect(lengths.size() >= FOOT_STEPS_MIN && longest - shortest >= FOOT_SPREAD_MIN,
			vformat("the feet step like clockwork: %d steps, lengths %.2f..%.2f m (wanted %d+ steps, a spread of %.2f m)", lengths.size(), shortest, longest, FOOT_STEPS_MIN, FOOT_SPREAD_MIN));
	expect(reach_frames >= ANTIC_FRAMES_MIN && reach_weight >= ANTIC_WEIGHT_MIN,
			vformat("the jump did not prepare for the catch: %d frames of reach, hands at %.2f at the catch (wanted %d+, %.2f+)", reach_frames, reach_weight, ANTIC_FRAMES_MIN, ANTIC_WEIGHT_MIN));
	expect(open_jump_predicted == 0, vformat("a catch was predicted %d frames in a jump into open air", open_jump_predicted));
	const bool third = !player->camera->is_current();
	expect(!third || head_peak >= HEAD_MIN, vformat("the head never turned toward the reaching hand in third person (%.3f rad, wanted %.2f)", head_peak, HEAD_MIN));
	expect(third || head_peak <= 0.001, vformat("the head turned in first person (%.3f rad)", head_peak));
	expect(adapt_time >= ADAPT_TIME_MIN && adapt_time <= ADAPT_TIME_MAX, vformat("the catch's adaptation time was %.2f s (it should be %.2f-%.2f)", adapt_time, ADAPT_TIME_MIN, ADAPT_TIME_MAX));
	const double hands_moved = adapt_path["LeftHand"] + adapt_path["RightHand"], feet_moved = adapt_path["LeftFoot"] + adapt_path["RightFoot"], body_moved = adapt_high - adapt_low;
	expect(hands_moved >= ADAPT_HAND_PATH * 2.0 && feet_moved >= ADAPT_FOOT_PATH && body_moved >= ADAPT_BODY_RANGE,
			vformat("the catch stood still while adapting: hands travelled %.3f m, feet %.3f m, body %.3f m high (wanted %.2f, %.2f, %.2f)", hands_moved, feet_moved, body_moved, ADAPT_HAND_PATH * 2.0, ADAPT_FOOT_PATH, ADAPT_BODY_RANGE));
	const Array flipped = flips.keys();
	for (int64_t i = 0; i < flipped.size(); i++) {
		expect((int)flips[flipped[i]] <= FLIPS_MAX, vformat("the pull-up's %s value reversed direction %d times (the shake; limit %d)", flipped[i], flips[flipped[i]], FLIPS_MAX));
	}
	expect(palm_float <= PALM_FLOAT_MAX, vformat("the palms floated %.3f m over the platform in the pull-up (limit %.2f)", palm_float, PALM_FLOAT_MAX));
	expect(toe_frames <= TOE_IN_FRAMES, vformat("the toes were in the wall %d frames (worst %.3f m)", toe_frames, toe_worst));
	expect(knee_back <= KNEE_BACK_MAX, vformat("a knee bent backwards (away from the wall) by %.3f m (limit %.2f)", knee_back, KNEE_BACK_MAX));
	expect(clip_frames <= CLIP_FRAMES_MAX && clip_worst <= CLIP_DEPTH_MAX, vformat("body inside the wall: %d frames, worst %.3f m", clip_frames, clip_worst));
}

void ClimbLedgeLab::done() {
	grade();
	const Array lengths = feet()->get_step_lengths();
	const double spread = lengths.is_empty() ? 0.0 : (double)lengths.max() - (double)lengths.min();
	String line = vformat("hand_error=%.3f shimmy=%.2f hang_y=%.2f leap=%.1f regrab=%s e=%s edges=%d hops=%d off_y=%.2f end_y=%.2f clip_frames=%d worst=%.3f cam_step=%.3f cam_jerk=%.3f eye_inside=%d", hang_error, shimmied, hung_from_top,
			leap_speed, regrabbed, e_hang, edges_hung, hops, walk_off_y, end_y, clip_frames, clip_worst, eye_step_max, eye_jerk_max, eye_inside);
	line += vformat(" grab_snap=%.2f finger_gap=%.3f..%.3f antic=%d/%.2f open_jump_predicted=%d foot_steps=%d/%.2f adapt=%.2f moved=h%.3f/f%.3f/b%.3f head=%.3f twist=%.3f bounce=%.3f", grab_snap, finger_low, finger_high, reach_frames,
			reach_weight, open_jump_predicted, feet()->get_steps(), spread, adapt_time, adapt_path["LeftHand"] + adapt_path["RightHand"], adapt_path["LeftFoot"] + adapt_path["RightFoot"], adapt_high - adapt_low, head_peak, twist_peak,
			bob_high - bob_low);
	line += vformat(" flips=%s palm_float=%.3f toe_in=%.3f knee_back=%.3f stand_grab=%d/%.3f steps=%s snaps=%s bones=%s", flips, palm_float, toe_worst, knee_back, stand_frames, stand_error, step_worst, snaps(), clip_bones);
	finish("CLIMB_CHECK", line);
}

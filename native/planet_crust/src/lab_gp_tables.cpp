// The general playground's replays: the input of each segment of a scripted walk.

#include "lab_gp_common.h"

using namespace godot;

namespace {
const Vector2 STILL(0.0, 0.0), FORWARD(0.0, -1.0), LEFT(1.0, 0.0), RIGHT(-1.0, 0.0);

Dictionary step(const char *p_name, const Vector2 &p_input, int p_frames, bool p_grade) {
	Dictionary made = gp::replay_step(p_name, p_input, p_frames);
	made["grade"] = p_grade;
	return made;
}

Dictionary with(Dictionary p_step, const char *p_key, const Variant &p_value) {
	p_step[p_key] = p_value;
	return p_step;
}

Array turn_replay(bool p_crouch, int p_turn_frames, int p_hold_frames, double p_rate, int p_end_frames) {
	Array out;
	out.append(with(step("tr_idle", STILL, 40, false), "yaw", 0.0));
	if (p_crouch) {
		out.append(with(step("tr_press", STILL, 60, false), "crouch_press", true));
	}
	out.append(with(step("tr_left", STILL, p_turn_frames, false), "mouse_yaw_rate", p_rate));
	out.append(step("tr_hold", STILL, p_hold_frames, false));
	out.append(with(step("tr_right", STILL, p_turn_frames, false), "mouse_yaw_rate", -p_rate));
	out.append(step("tr_end", STILL, p_end_frames, false));
	return out;
}
} // namespace

namespace godot {
namespace gp {

Dictionary replay_step(const String &p_name, const Vector2 &p_input, int p_frames) {
	Dictionary made;
	made["name"] = p_name;
	made["input"] = p_input;
	made["frames"] = p_frames;
	return made;
}

// The regression replay; `p_hop` is the same history for the session videos (`--hop-ramp2`): the walk after the fall is stopped by the side of the next ramp,
// so the player is teleported onto the second and the third ramp, and walks across each.
Array idle_replay(bool p_hop) {
	Array out;
	out.append(step("approach", FORWARD, 12, false));
	out.append(with(step("jump", FORWARD, 50, false), "jump", true));
	out.append(step("land_walk", FORWARD, 16, false));
	out.append(step("idle_a", STILL, 10, true));
	if (!p_hop) {
		out.append(step("walk_a", FORWARD, 31, false));
		out.append(step("idle_b", STILL, 85, true));
		out.append(with(step("walk_b", FORWARD, 34, false), "yaw", 95.1));
		out.append(step("idle_end", STILL, 450, true));
		return out;
	}
	out.append(step("walk_a", FORWARD, 10, false));
	out.append(with(step("tp_ramp2", STILL, 30, false), "teleport", Vector3(-13.6, 1.19, 0.0)));
	out.append(step("idle_b", STILL, 85, true));
	out.append(with(step("walk_b", FORWARD, 34, false), "yaw", 95.1));
	out.append(step("walk_off2", FORWARD, 70, false));
	out.append(with(step("tp_ramp3", STILL, 30, false), "teleport", Vector3(-21.6, 1.7, 0.0)));
	out.append(with(step("walk_ramp3", FORWARD, 60, false), "yaw", 95.1));
	out.append(step("idle_end", STILL, 450, true));
	return out;
}

// Walking up and down while looking to the sides (`--look-sides`): yaw +-90 deg, strafing along the slope both ways, with a stop between.
Array look_sides_replay() {
	Array out;
	out.append(with(step("idle_start", STILL, 30, true), "yaw", 90.0));
	out.append(with(step("left_up", LEFT, 2 * LOOK_FRAMES, true), "settle", 10));
	out.append(step("left_stop_a", STILL, 30, true));
	out.append(with(step("left_down", RIGHT, LOOK_FRAMES * 3 / 5, true), "settle", 10));
	out.append(step("left_stop_b", STILL, 30, true));
	out.append(with(with(step("right_up", RIGHT, 2 * LOOK_FRAMES, true), "yaw", -90.0), "settle", 10));
	out.append(step("right_stop_a", STILL, 30, true));
	out.append(with(step("right_down", LEFT, LOOK_FRAMES * 3 / 5, true), "settle", 10));
	out.append(step("idle_end", STILL, 90, true));
	return out;
}

// Run, jump, turn in the air (`--jump-turn`): on landing the feet must not stand fixed while the body slides.
Array jump_turn_replay() {
	Array out;
	out.append(step("jt_idle", STILL, 20, false));
	out.append(step("jt_run", FORWARD, 50, false));
	out.append(with(with(step("jt_air", FORWARD, 40, false), "jump", true), "yaw_rate", 5.8));
	out.append(step("jt_land", FORWARD, 60, false));
	out.append(step("jt_stop", STILL, 60, false));
	return out;
}

// Sprinting up a slope (`--sprint-slope`): the sprint ends, the pace falls to the climb's and the slope clip plays.
Array sprint_slope_replay() {
	Array out;
	out.append(with(step("sl_idle", STILL, 20, false), "yaw", 0.0));
	out.append(with(step("sl_run", FORWARD, 70, false), "sprint", true));
	out.append(step("sl_stop", STILL, 40, false));
	return out;
}

// Pressing crouch (`--crouch-ramp`): refused on the steep ramp, taken on the floor.
Array crouch_replay() {
	Array out;
	out.append(step("cr_idle", STILL, 25, false));
	out.append(with(step("cr_press", STILL, 40, false), "crouch_press", true));
	return out;
}

// Turning in place with the mouse (`--turn-ramp`): the planted feet stay where they are until a twist limit, then step; they must not slide.
Array turn_ramp_replay() {
	return turn_replay(false, 150, 40, 1.5, 40);
}

// Turn in place crouched (`--turn-crouch`): the same slow mouse turn, after the crouch key.
Array turn_crouch_replay() {
	return turn_replay(true, 150, 40, 1.5, 40);
}

// A fast flick (`--turn-fast`): 360 deg/s for a full circle each way.
Array turn_fast_replay() {
	return turn_replay(false, 60, 60, 6.0, 60);
}

// The Action Adventure pack's turn clips on the character (`--turn-clips`). Preview.
Array turn_clips_replay() {
	Array out;
	out.append(with(step("tc_idle", STILL, 50, false), "yaw", 0.0));
	out.append(with(step("tc_left", STILL, 120, false), "action", "unarmed_turn_left"));
	out.append(step("tc_pause", STILL, 40, false));
	out.append(with(step("tc_right", STILL, 120, false), "action", "unarmed_turn_right"));
	out.append(step("tc_end", STILL, 50, false));
	return out;
}

// A mouse turn started right after a run stops (`--turn-after-stop`): the feet are not pinned yet for the first 0.3 s.
Array turn_after_stop_replay() {
	Array out;
	out.append(with(step("tr_idle", STILL, 20, false), "yaw", 0.0));
	out.append(step("tr_run", FORWARD, 40, false));
	out.append(with(step("tr_left", STILL, 60, false), "mouse_yaw_rate", 4.0));
	out.append(step("tr_end", STILL, 40, false));
	return out;
}

Array jump_replay() {
	Array out;
	out.append(step("idle_settle", STILL, 30, false));
	out.append(with(with(with(step("jump", STILL, 90, false), "jump", true), "pelvis_limit", 0.10), "max_drift", 0.10));
	out.append(step("idle_after", STILL, 60, false));
	return out;
}

Array ramp_replay() {
	Array out;
	out.append(replay_step("downhill1", RIGHT, 75));
	out.append(replay_step("pause1", STILL, 5));
	out.append(replay_step("uphill1", LEFT, 100));
	out.append(replay_step("pause2", STILL, 5));
	out.append(replay_step("downhill2", RIGHT, 112));
	out.append(replay_step("pause3", STILL, 5));
	out.append(replay_step("uphill2", LEFT, 111));
	out.append(replay_step("end_idle", STILL, 60));
	return out;
}

} // namespace gp
} // namespace godot

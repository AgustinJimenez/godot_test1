#pragma once

// The foot IK labs of tests/manual/foot_ik_v2 (the general playground runs most of them): the shared session, the stairs walks, the turn-in-place check, the
// pose fault test, where the player is put, and the nodes: the session runner, the edge turn, the performance probe, the comparison row and its viewer, the
// ledge course, the picture taker and the slope sweep.

#include "foot_ik_modifier_native.h"
#include "player_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

#include <array>
#include <map>
#include <set>
#include <vector>

namespace godot {

// Lets several lab runs share ONE Godot process (one window, one movie): the lab asks `user_args()` instead of the command line, and `finish()` instead of
// quitting. Outside a session both behave as they would alone. See LabFootIkSession.
struct LabSession {
	bool active = false;
	bool finished = false;
	bool passed = true;
	PackedStringArray args;
	String detail; // what the running lab says it is doing now (shown under the scenario's title in a recording)

	static LabSession &get();
	static PackedStringArray user_args();
	static void finish(SceneTree *p_tree, bool p_ok);
};

namespace lab_foot_ik {

// The continuous stairs walks (`--stairs-walk=N[:mode[:dz]]`, N = staircase 0/1/2). "" walks up from the bottom; "down" walks down from the top tread facing
// down; "back" is a live log of a leg shake (stand on the top tread, then walk BACKWARD down while the speed builds); "diagl"/"diagr" climb at 45 degrees
// (forward + left/right), "sidel"/"sider" strafe along a tread, "sideup"/"sidedown" turn the body 76 degrees to the stairs and strafe up / down them (the
// worst live log). `p_dz` shifts the start along the treads.
Array stairs_walk_replay(const String &p_mode, double p_dz);
void stairs_walk_place(CharacterBody3D *p_player, double p_lane_x, const Dictionary &p_replay, double p_top_y, double p_edge_z, double p_tread, int p_steps);

// Turn-in-place regression: stand still on the stairs and step the body's yaw 2 degrees at a time through a full circle. Every step swings the animated feet
// to new spots against the treads and risers, which exposed a foot lifted 10 cm onto the next riser. Graded like the other idle replays plus a limit on how
// far a foot may move in ONE frame once a turn has settled. `--stairs-turn=dz:x:yaw[:quick|:hold]` puts the riser under the foot anywhere.
constexpr double TURN_START_YAW_DEG = 87.4;
constexpr double TURN_FOOT_STEP_LIMIT = 0.07; // m in one frame after the settle (a step is 2.5 cm a frame plus its lift arc; was 0.28 m unstepped)
Array turn_replay(double p_start_yaw, const String &p_mode);
// The largest one-frame move of `p_at` for `p_side` since the last call (0 when not graded). Two guards fold into it as a failing 9.9: a foot walking a step
// is skipped by the tip / heel grading, so it must not stay in one too long (the limiter once never finished and vibrated the foot); and `p_pose_fault`.
double turn_step(Dictionary &r_previous, const StringName &p_side, const Vector3 &p_at, bool p_graded, bool p_stepping, double p_pose_fault);

// An anatomically impossible leg pose, as a failing 9.9 (0.0 = fine): the knee bent the WRONG WAY (behind the hip-to-foot line along the leg's own rest bend
// direction: not the body's facing, which a foot turned to the side legitimately differs from), past the flexion cap, or the thigh past the swing cone.
double pose_fault(const FootIKV2Modifier *p_v2, const StringName &p_side);

// Where the lab's live spawn puts the player. Default: the stair edge where the feet used to flip. `--spawn=ramp-edge`: the side of the 15 degree ramp where
// the right foot hovered 65 cm over the floor while standing: the character must slide in until both feet have ground. `--spawn=ramp-edge-turn` then turns.
void spawn(Node3D *p_player);

} // namespace lab_foot_ik

// Turn in place at the side of the 15 degree ramp (`--spawn=ramp-edge-turn`): settle (the character slides in off the edge), then two smooth full circles
// (like the mouse) and eight 45 degree snaps. `scripts/check_foot_ik_v2.sh` grades the trace with `scripts/edge_turn_report.sh`.
class LabFootIkEdgeTurn : public Node {
	GDCLASS(LabFootIkEdgeTurn, Node)

	int frame = 0;

protected:
	static void _bind_methods() {}

public:
	Node3D *player = nullptr;
	void _physics_process(double p_delta) override;
};

// Engine-wide performance probe, on with FOOT_IK_V2_PERF_LOG=1: prints the engine's counters once a second and which nodes came, so a drop in FPS can be put
// down to rendering, physics or a growing scene.
class LabFootIkPerfProbe : public Node {
	GDCLASS(LabFootIkPerfProbe, Node)

	int64_t window_start = 0;
	std::set<String> known_paths; // from the last window
	void diff_node_tree();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
};

// Runs the lab scenarios of scripts/check_foot_ik_v2.sh one after the other in ONE process (so a recording opens one window, once, and is one video). Each is
// the playground with the arguments the suite passes, ended when the lab reports its result or after a number of frames.
//   godot --path . [--write-movie X.avi] res://tests/manual/foot_ik_v2/foot_ik_v2_session.tscn [-- --only=text --from=N --to=N --repeat=N --loop --frames=N]
class LabFootIkSession : public Node {
	GDCLASS(LabFootIkSession, Node)

	int index = -1;
	int frames = 0;
	int limit = 0;
	int gap = 0;
	int from = 1;
	int to = 1000000;
	int repeat = 1; // each scenario plays this many times in a row before the next one
	int pass = 0;
	bool loop = false; // start again after the last scenario
	bool tuning = false; // --ik-tune: the scenario never ends by itself, and the mouse stays the user's
	Label *label = nullptr;
	String title, only;
	PackedStringArray results;

	void adopt();
	void next();
	void skip_unwanted();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// A/B row: per animation one character with the foot IK OFF (the raw animation) next to one with it ON, on a flat pad, so any difference between the pair is
// the IK's. Keys: A/D pan, W/S closer/farther, Q/E height, Shift faster. A label over each ON character shows the live difference (green in step, red a joint
// that is off, which a red sphere marks). Headless: 240 frames, then per animation the IK passes and the worst difference per bone.
class LabFootIkViewer : public Node3D {
	GDCLASS(LabFootIkViewer, Node3D)

	struct Pair {
		CharacterBody3D *hosts[2] = {}; // off, on
		FootIKV2Modifier *off = nullptr; // a disabled twin: it publishes the raw animation
		FootIKV2Modifier *on = nullptr;
		Label3D *label = nullptr;
		std::map<String, MeshInstance3D *> markers; // "left_knee" -> a red sphere on a joint that is off
		double worst = 0.0;
		String worst_bone;
		Dictionary by_bone; // bone name -> its worst difference
		// how far the feet are turned from the animation, and the ankles and balls raised or sunk
		double degrees_now = 0.0, degrees_sum = 0.0, degrees_max = 0.0, ankle_now = 0.0, ankle_max = 0.0, ball_max = 0.0, drop_max = 0.0;
		int samples = 0;
	};

	Camera3D *camera = nullptr;
	int frames = 0;
	std::vector<Pair> pairs;

	void build_stage(double p_width);
	void build_character(int p_index, int p_count);
	void measure(Pair &r_pair);
	void measure_feet(Pair &r_pair, double p_root_dy);
	PackedStringArray joint_errors(Pair &r_pair, const Vector3 &p_on_root, const Vector3 &p_off_root);

protected:
	static void _bind_methods() {}

public:
	bool embedded = false; // set before it enters the tree: part of the playground, so no stage, camera or keys of its own
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
};

// The comparison row inside the playground, behind the stairs (clear of every ramp and staircase): `--comparison-row` builds it at the start, F7 shows and
// hides it. Never built headless, so the regression suite is not touched.
class LabFootIkRow : public Node {
	GDCLASS(LabFootIkRow, Node)

	ObjectID row;
	void show_row();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// The ledge course inside the playground's climb area (z 19..44, south of the stations): a 2.5 m ledge (jump to grab it, shimmy, W climbs, crouch drops), a
// 4 m tower beside it (leap across with jump), a 6 m wall of holds, and a 0.3 m beam on a 1 m platform. Not built headless. It also switches climbing on.
// F9 swaps the hang, grab and pull-up between the reverse-engineered game's clips (needs its folder) and the Mixamo ones (`--mixamo-ledge` starts on those).
// `--climb-demo=DIR` drops the player at the ledge, hangs and saves pictures (`--demo-hold`: stays for a whole idle cycle; `--demo-own-cam`: the player's view).
class LabFootIkLedges : public Node {
	GDCLASS(LabFootIkLedges, Node)

	bool gals = false;
	bool demo_hold = false;
	bool demo_own_camera = false;
	bool headless = false;
	String demo_dir;
	int demo_frame = 0;
	int live_frame = 0;
	int live_idle = 0;

	Player *player() const;
	void use_gals_clips(bool p_on);
	void log_live(Player *p_player);
	void demo(Player *p_player);
	void shot() const;
	double past_wall(Player *p_player, const String &p_role, Vector3 &r_at) const; // how far a bone is past the wall's face (NAN: no such bone)

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// A picture of the playground some seconds in, with actions pressed first:
//   ... res://tests/manual/foot_ik_v2/foot_ik_v2_capture.tscn -- --out=PNG [--after=SECONDS] [--tap=flashlight] [--hold=move_forward,sprint]
//   [--act_at=SECONDS] [--pitch=DEG] [--frames=N]
// --tap: pressed and released once at --act_at; --hold: held from --act_at on; the pictures (0.25 s apart) are taken from --after on.
class LabFootIkCapture : public Node {
	GDCLASS(LabFootIkCapture, Node)

	String out;
	double act_at = 25.0;
	double next_shot = 30.0;
	PackedStringArray tap, hold;
	int frames = 1;
	int taken = 0;
	uint64_t start = 0;
	bool tapped = false;

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// The player stands on a ramp of every angle from 5 to 70 degrees, facing several ways, with no input. On ground it can stand on (up to floor_max_angle) it
// must STAY STILL; on a steeper slope it must SLIDE, only downhill and without walking. Never both: no creeping up the slope, no feet that keep re-stepping,
// no safe-zone nudge walking the body. Prints a line per case and FOOT_IK_V2_SLOPE_SWEEP PASS / FAIL. `--angles=a,b,c` and `--yaws=a,b,c` narrow the sweep.
class LabFootIkSlopeSweep : public Node3D {
	GDCLASS(LabFootIkSlopeSweep, Node3D)

	PackedFloat64Array angles, yaws; // yaw 0 = facing uphill (the ramp climbs toward -Z)
	int at = 0; // the case that runs
	int frame = 0;
	StaticBody3D *ramp = nullptr;
	Player *player = nullptr;
	Vector3 start, uphill;
	std::array<Vector3, 2> last_feet;
	bool have_feet = false;
	int foot_moves = 0, push_frames = 0, walk_frames = 0, floor_frames = 0, failures = 0;
	double max_uphill = 0.0;

	int cases() const { return angles.size() * yaws.size(); }
	double angle() const { return angles[at / yaws.size()]; }
	double yaw() const { return yaws[at % yaws.size()]; }
	void begin_case();
	void watch();
	void judge();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
};

} // namespace godot

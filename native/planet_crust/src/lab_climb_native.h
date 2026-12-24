#pragma once

// The climbing labs of tests/manual/climb: a scripted player at one traversal each, graded in one line. Without its check flag a lab is played by hand.

#include "climb_faces_native.h"
#include "climb_rope_swing_native.h"
#include "foot_ik_modifier_native.h"
#include "hand_hold_ik_native.h"
#include "lab_joint_recorder_native.h"
#include "lab_script.h"
#include "ledge_hand_modifier_native.h"
#include "player_balance_native.h"
#include "player_climb_native.h"
#include "player_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/shape3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

#include <functional>
#include <map>
#include <vector>

namespace godot {

// What they share: the boxes, the player with the climb installed, and a script that counts physics frames.
class LabClimb : public Node3D {
	GDCLASS(LabClimb, Node3D)

protected:
	Player *player = nullptr;
	Ref<PlayerClimb> climb;
	Camera3D *camera = nullptr;
	PackedStringArray failures;
	LabTask task;
	int frame = 0; // physics frames since the script (or its present part) started; `until` counts it

	static void _bind_methods() {}

	StaticBody3D *solid(const Ref<Shape3D> &p_shape, const Ref<Mesh> &p_mesh, const Vector3 &p_at, Node *p_parent = nullptr);
	StaticBody3D *box(const Vector3 &p_at, const Vector3 &p_size, Node *p_parent = nullptr);
	StaticBody3D *round_bar(const Vector3 &p_at, double p_radius, double p_height); // upright
	void light(bool p_angled = true);
	void add_player(const Vector3 &p_at); // with the foot IK and the climb
	void add_camera(); // (--video: _process places it)

	PlayerHandHoldIKModifier *hands() const { return Object::cast_to<PlayerHandHoldIKModifier>(climb->get_hands()); }
	PlayerLedgeHandModifier *ledge_hands() const { return Object::cast_to<PlayerLedgeHandModifier>(climb->get_ledge_hands()); }
	ClimbHandShuffle *shuffle() const { return Object::cast_to<ClimbHandShuffle>((Object *)climb->shuffle); }
	ClimbFootSteps *feet() const { return Object::cast_to<ClimbFootSteps>((Object *)climb->feet); }
	Dictionary next_edge(const Dictionary &p_ledge, const Vector2 &p_direction) const; // the climb's own edge search, from the player
	bool hanging() const { return climb->state == PlayerClimb::HANG; }
	bool ready() { return hanging() && climb->ready_for_input(); }
	double hold_error(const StringName &p_side) const; // m from the wrist to its hold; -1 when it has none
	static Vector3 at(const Dictionary &p_points, const Variant &p_key) { return p_points.get(p_key, Vector3()); }

	void move(double p_x, double p_y) { player->movement_input_override = Vector2(p_x, p_y); } // the keys held (y -1: forward)
	void free_keys() { player->movement_input_override = Variant(); }
	void place(const Vector3 &p_at, double p_yaw = 0.0);
	double flat_speed() const { return Vector2(player->get_velocity().x, player->get_velocity().z).length(); }
	static void press(const char *p_action) { Input::get_singleton()->action_press(p_action); }
	static void release(const char *p_action) { Input::get_singleton()->action_release(p_action); }

	// Waits until `frame` is p_frame, calling p_each every frame on the way (that one included).
	LabTask until(int p_frame, std::function<void()> p_each = {});
	LabTask tap(const char *p_action, int p_frames = 2); // the key down now, up p_frames later
	void expect(bool p_ok, const String &p_failure);
	void finish(const char *p_check, const String &p_numbers); // `<check> PASS|FAIL <numbers> <failures>`, and quits

	virtual void build() {}
	virtual LabTask play() { co_return; }
	virtual Vector3 camera_offset() const { return Vector3(0.0, 0.6, 3.6); }

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// Wall running: thrown along a wall in the air at a run, on the right and on the left, the body runs along it for about a second (several metres, and it comes
// off it still moving). A kick-off with the action key leaves it away from the wall. `-- --wallrun-check [--video]`: WALLRUN_CHECK.
class ClimbWallRunLab : public LabClimb {
	GDCLASS(ClimbWallRunLab, LabClimb)

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;
	Vector3 camera_offset() const override { return Vector3(-0.2, 0.6, 3.2); }
};

// A 6 m wall studded with holds (a brick grid) topped by a ledge, or `--ladder`. `-- --wall-check`: a scripted player jumps onto the lowest holds, climbs up,
// sideways, diagonally and back down, then over the top: WALL_CHECK. `--wall-shots`: pictures to /tmp.
class ClimbWallLab : public LabClimb {
	GDCLASS(ClimbWallLab, LabClimb)

	bool ladder = false, shots = false;
	int step = -1, step_frame = 0;

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;

public:
	void _process(double p_delta) override;
};

// A wide start platform, a 0.3 m beam 1 m above the floor, a wide end platform. `-- --balance-check`: the player walks the whole way (BALANCE_CHECK: slow on the
// beam, arms out, never fell, full speed again at the end). With `--beam-turn` the keys turn round in the middle and the body has to pivot on the spot and walk
// back (BEAM_TURN_CHECK; --balance-trace). With `--beam-push [--short]` the keys push it off the beam sideways for 1.5 s (0.3 s): the ledge safety holds it back
// for half a second before it commits to the fall, and the body fights for its balance (the arms flail): BEAM_PUSH_CHECK wants that, a fall for the held push
// and none for the short one. `--balance-shots`: pictures to /tmp.
class ClimbBalanceLab : public LabClimb {
	GDCLASS(ClimbBalanceLab, LabClimb)

	bool shots = false;
	PlayerBalance *balance() const;
	LabTask walk();
	LabTask turn();
	LabTask push();

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;

public:
	void _process(double p_delta) override;
};

// A ledge that goes round a pillar (outside corners) or round the inside of a room (`--corner=in`), hopped along with the action key and a direction held.
// `-- --corner-check [--video] [--hard-catch] [--seed=N]`: CORNER_CHECK. The same hang serves `--grip-check` (a fast drain: a hand slips, both let go, the grip
// comes back on the ground), `--variant-check` (an idle hang clip plays and the hands stay on the ledge: VARIANT_CHECK) and `--pipe-check` (a round pipe found
// from below as an edge and hopped along: PIPE_CHECK).
class ClimbCornerLab : public LabClimb {
	GDCLASS(ClimbCornerLab, LabClimb)

	bool pipe = false, inside = false;
	int corners_seen = 0;
	double slip_error = 0.0;
	Dictionary last_ledge;
	Dictionary start_ledge() const;
	LabTask next_frame();
	LabTask corners();
	LabTask grip();
	LabTask variant();
	LabTask pipe_walk();

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;
	Vector3 camera_offset() const override { return Vector3(0.0, 1.0, 5.5); }
};

// Vaulting: the player runs at obstacles of several heights and depths. The vaultable ones (0.5-1.2 m high, up to 1.2 m deep) are gone over; a deep one and a tall
// one are not: `-- --vault-check [--video]`: VAULT_CHECK. The same floor has the other moves, one flag each: --land-check (drops: a hard one rolls), --slide-check,
// --pole-check, --rope-check, --zip-check, --ledge-check (a 0.7 m ledge along a wall; --ledge-trace), --bar-check (monkey bars), --cover-check, --swing-check
// (a rope: pumped, let go at the bottom of a forward swing; --rope-length=M --rope-ground) and --swing-climb (up and down the rope).
class ClimbVaultLab : public LabClimb {
	GDCLASS(ClimbVaultLab, LabClimb)

	String mode; // the flag without its dashes and "-check"
	ClimbZipline *line = nullptr;
	ClimbRopeSwing *rope = nullptr;

	double from_rope(const Vector3 &p_point) const;
	double rope_to_body() const;
	LabTask vaults();
	LabTask lands();
	LabTask slide();
	LabTask pole();
	LabTask zip();
	LabTask ledge();
	LabTask bars();
	LabTask cover();
	LabTask swing();
	LabTask swing_climb();

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;
	Vector3 camera_offset() const override;
};

// Prints what the hang clips do (length, where the hips travel, the hands' tracks, how far their ends are from the idle): -- [--file=idle_to_braced_hang] [--list]
class ClimbClipInfo : public LabClimb {
	GDCLASS(ClimbClipInfo, LabClimb)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// The ledge: a wall with a 2.5 m ledge and a lower one. `-- --climb-check` grades the whole life of a hang (a jump into open air first, the reach before the
// catch, the catch, the shimmy, the pull-up, lowering over the edge, the leap, the drop, E at every edge, walking off, the standing grab) and the final pose all
// along: hands on the ledge, fingers on its top, toes and body out of the wall, knees, feet, head, snaps: CLIMB_CHECK. `--demo`: a run for a video.
// More: --first-person --no-motion --grab-key --grab-key-no-hold --joint-log[=trace] --gals-ledge --dump-chest --climb-shots [--shot-left --shot-side
// --shot-dir=PATH --hand-cam --hand-view=N] --video --foot-log=CSV --jitter --ledge-debug --no-item-ik
class ClimbLedgeLab : public LabClimb {
	GDCLASS(ClimbLedgeLab, LabClimb)

	bool demo = false, shots = false, follow = false, checking = false, debug = false, key_held = false;
	String shot_dir = "/tmp";
	Vector3 follow_focus;
	String phase = "settle";
	int phase_frame = 0;
	std::vector<StringName> pressed; // let go at the next frame
	LabJointRecorder *joints = nullptr;
	Ref<FileAccess> foot_log;
	int foot_log_frames = 0;
	std::map<String, Vector3> final_bones; // role -> world place after every modifier ran (the skeleton read back later is the animation again)

	// what is measured
	double hand_error = 0.0, hang_error = 0.0, stand_error = INFINITY;
	double shimmied = 0.0, hung_from_top = -1.0, leap_speed = 0.0, walk_off_y = -1.0, end_y = -1.0, grab_snap = -1.0;
	int hops = 0, edges_hung = 0, stand_frames = -1, open_jump_predicted = 0, reach_frames = -1;
	double reach_weight = -1.0, adapt_time = -1.0;
	bool regrabbed = false, e_hang = false;
	Vector3 last_place, eye_last, eye_step;
	double eye_step_max = 0.0, eye_jerk_max = 0.0;
	int eye_inside = 0, clip_frames = 0, toe_frames = 0;
	double clip_worst = 0.0, toe_worst = -1.0, knee_back = 0.0, palm_float = -1.0;
	double finger_low = 1.0, finger_high = -1.0, head_peak = 0.0, twist_peak = 0.0, bob_low = 0.0, bob_high = 0.0;
	bool adapting = false, adapted = false;
	std::map<String, Vector3> adapt_last;
	std::map<String, double> adapt_path;
	double adapt_low = 1000.0, adapt_high = -1000.0;
	std::map<String, PackedFloat64Array> flip_last;
	Dictionary flips, clip_bones, step_worst;

	bool in(std::initializer_list<const char *> p_phases) const;
	bool pulling_up() const { return phase == "mantle" || phase == "demo_up"; }
	void start(const char *p_phase);
	LabTask next_frame();
	LabTask hold(double p_x, double p_y, int p_frames);
	void tap_key(const StringName &p_action);
	void put(const Vector3 &p_at, double p_facing_z = 0.0);
	LabTask jump_and_hang();
	LabTask check_moves();
	LabTask demo_moves();
	LabTask lower_from_edge(const char *p_failure);
	void done();
	Dictionary snaps() const;
	void grade();

	void measure_eye();
	void measure_fingers();
	void measure_knees();
	void measure_clipping();
	void debug_lines(); // --ledge-debug
	void on_final_pose();
	void adapt_motion();
	void toe_depth();
	void control_flips();
	void palm_report();
	void write_foot_log();

protected:
	static void _bind_methods() {}
	void build() override;
	LabTask play() override;

public:
	void _process(double p_delta) override;
};

// Free climbing on a tall wall of small ledges: 14 m with tiles (0.55 m wide, 0.14 high, 0.22 deep) scattered over its face, none marked as a hold: the climb
// finds each edge by ray casts alone. `-- --tall-check` climbs to the top with the action key and "up", lowers itself, hops sideways and diagonally, climbs back
// down and drops: TALL_CHECK. Variants: --yaw=DEG (the wall faces another way) --junk (tiles of every size) --gaps (a sparse wall: it has to leap)
// --real-input (the input actions) --keys (key events from the project's bindings) --human (a player who looks at the wall and picks a tile, never the climb's
// own search) --joint-log[=trace] --probe-debug; --video: the camera follows, for --write-movie.
class ClimbTallWallLab : public LabClimb {
	GDCLASS(ClimbTallWallLab, LabClimb)

	struct Target {
		bool found = false;
		Vector3 tile;
		double across = 0.0, up = 0.0;
	};

	bool real_input = false, keys = false, human = false, junk = false, gaps = false, checking = false;
	double yaw = 0.0;
	Node3D *world = nullptr; // the wall and its tiles hang under it
	std::vector<Vector3> tiles; // the middle of each tile's lip
	LabJointRecorder *joints = nullptr;
	Vector3 focus;

	String phase = "settle";
	int phase_frame = 0;
	bool ended = false;
	std::vector<StringName> pressed;
	std::map<StringName, bool> held_keys;

	bool hop_pending = false, mantled = false;
	Vector2 held; // the direction held while a detour's hop begins
	int hops_up = 0, hops_down = 0, hops_side = 0, hops_diagonal = 0, detours = 0, sideways_done = 0, diagonal = 0, pull_up_frames = 0, hang_frames = 0;
	bool diagonal_waiting = false;
	double highest = 0.0, hand_error = 0.0;
	int64_t up_from = 0, up_to = 0, down_from = 0, down_to = 0; // physics frames
	double up_y = 0.0, down_y = 0.0, down_y_end = 0.0;
	bool in_hop = false;
	double feet_last[5] = {};
	double feet_jump = 0.0, hop_head_up = 0.0;
	int hint_stage = 0, hint_frames = 0;
	double hint_peak = 0.0, hint_rise = -1000.0, hint_after = 1.0, look_up = 0.0, look_right = 0.0, look_a = 0.0, look_b = 0.0;
	int hold_frames = 0, hold_hops_from = 0, hold_hops = 0;
	double hold_y = 0.0, hold_rise = 0.0;
	bool human_waiting = false, human_landing = false;
	int human_waited = 0, human_hops = 0, human_misses = 0, human_wrong = 0;
	Vector3 human_from;
	Vector2 human_keys;

	void start(const char *p_phase);
	void fail(const String &p_reason);
	void set_move(const Vector2 &p_direction);
	void key(const StringName &p_action, bool p_down);
	void tap_key(const StringName &p_action);
	void hold_key(const StringName &p_action, bool p_down);
	void measure();
	void phase_step();
	void hint();
	void keep_hopping();
	void lower();
	void climb_step(bool p_up, int p_limit = -1, const char *p_next = "");
	void human_step(bool p_up, int p_limit = -1, const char *p_next = "");
	void human_landed();
	void sideways(double p_side);
	void diagonals();
	Vector3 wall_normal() const;
	std::vector<Vector3> perceive(const Vector3 &p_from) const;
	Target visible_target(const Vector3 &p_from, bool p_up) const;
	void done();

protected:
	static void _bind_methods() {}
	void build() override;

public:
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
};

} // namespace godot

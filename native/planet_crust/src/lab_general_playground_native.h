#pragma once

// The general playground, the lab scene where the foot IK is tuned and checked (it was general_playground.gd). Its .cpp files:
// lab_gp_setup (ready, terrain, stations), lab_gp_view (cameras, overlay, markers), lab_gp_grade (grading), lab_gp_check (the flat/ramp/stair walk),
// lab_gp_replay (the replay check), lab_gp_tables (the replays), lab_gp_debug (DBG_* probes).

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class LabFootProbe;
class LabStunCourse;

class LabGeneralPlayground : public Node3D {
	GDCLASS(LabGeneralPlayground, Node3D)

	Node3D *player = nullptr;
	Object *_v2 = nullptr;
	LabFootProbe *_probe = nullptr;
	Label *_label = nullptr;
	LabStunCourse *_stun_course = nullptr;
	String _run_id, _mode = "live", _segment, _worst_ankle_spot, _worst_tilt_spot, _worst_clip_spot, _worst_step_spot;
	Dictionary _tip_by_spot, _turn_prev_foot, _turn_prev_stepping, _tl_prev, _look_stats, _turn_prev, _lift_max, _tip_events_printed, _step_planted, _prev_foot;
	Dictionary _slip_prev, _slip_log, _slip_ep, _slip_prev_body;
	Array _topdown, _replay, _ragdoll_stations, _pending_stations;
	bool _grade_now = true, _from_floor = false, _stairs_start = false, _fuzz = false, _look_sides = false, _ramp_index_given = false;
	bool _checking = false, _ramp_checking = false, _idle_checking = false, _finished = false, _spot_loop = false, _spot_down = false, _step_log = false;
	bool _restore_profile_character = false;
	int64_t _walk_frames = 90, _pose_faults = 0, _wrong_way_frames = 0, _jump_air_frames = 0, _sprint_slope_bad = 0, _crouch_bad = 0, _turn_slide_frames = 0;
	int64_t _stairs_walk_lane = -1, _frames_in_segment = 0, _ramp_index = 0, _jump_pressed_at = -100, _ledge_push_frames = 0, _still_frames = 0;
	int64_t _tip_clip_events = 0, _tip_float_events = 0, _spot = 0, _only_spot = -1, _step_last_frame = -1, _step_count = 0, _settle = 0, _walk = 0;
	double _stairs_x = 0.5, _stairs_z = 1.36, _foot_step_limit = 9.0, _foot_step_max = 0.0, _look_limit, _pelvis_limit, _drift_limit, _drift_excess = 0.0;
	double _pelvis_excess = 0.0, _tip_clip_max = 0.0, _tip_float_max = 0.0, _float_limit, _worst_ankle = 0.0, _worst_tilt = 0.0, _worst_clip = 0.0, _worst_step = 0.0;
	double _overlay_prev_y = 0.0, _side_cam_y = 0.0;
	Vector2 _segment_start_xz;
	Vector3 _start, _side_cam_offset, _follow_pos;
	bool _has_follow_pos = false;
	Camera3D *_side_cam = nullptr;
	Node3D *_lab_player = nullptr;
	String _profile_character_before;

	// --- shared helpers (lab_gp_setup) ---
	bool has_arg(const char *p_flag) const;
	PackedStringArray user_args() const;
	Ref<Script> script(const char *p_name) const; // a script of tests/manual/foot_ik_v2 (their static functions)
	Skeleton3D *skeleton() const;
	Object *body() const;
	Node *profile() const;
	Vector3 velocity() const;
	double flat_speed() const;
	int find_bone(const char *p_role) const;
	Dictionary leg(const StringName &p_side) const;
	Variant dbg(const char *p_property, const StringName &p_side, const Variant &p_default = Variant()) const; // _v2.<property>.get(side, default)

	// --- setup ---
	void use_parametric_human();
	void add_station(Node3D *p_station);
	void update_station_activity();
	void add_teleport_pads();
	void add_tune_panel();
	void setup_stations(const String &p_character);
	void read_flags();
	void setup_replay();
	void start_modifier();
	void build_terrain();
	StaticBody3D *add_box(const Vector3 &p_position, const Vector3 &p_size);
	void start_third_person();
	void update_label();
	double lane_x(int64_t p_lane) const;

	// --- view ---
	String foot_overlay_line(const StringName &p_side);

	// --- grading ---
	void grade_tip(const StringName &p_side, const String &p_spot);
	void grade_heel(const StringName &p_side, const String &p_spot);
	void grade_lift(const StringName &p_side);
	void grade_planted(const StringName &p_side);
	String tip_summary() const;
	void track_foot_step(const StringName &p_side, const String &p_spot, const Vector3 &p_foot);
	void measure(const String &p_name);
	bool pitch_animated(const StringName &p_side) const;
	double pose_fault(const StringName &p_side) const;
	double ground_height_under(const Vector3 &p_point) const;

	// --- checks ---
	void move_to_spot(int64_t p_index);
	void run_check();
	void place_on_ramp();
	void run_ramp_check();
	void finish_ramp_check();
	void measure_ramp();

	// --- debug probes ---
	void log_steps();
	void slip_probe(const String &p_name);
	void slip_sample(const String &p_name);
	void slip_report(const String &p_name);
	void probe_stance();
	void sample_topdown();
	void save_topdown();
	void debug_step(const Dictionary &p_step, int64_t p_frames_left);
	void debug_measure_ramp();

protected:
	static void _bind_methods();

public:
	LabGeneralPlayground();

	void _enter_tree() override;
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;

	// (what the tuning panel, the overlay and other scripts read or call, under the script's names)
	Node3D *get_player() const { return player; }
	Object *get_v2() const { return _v2; }
	bool get_finished() const { return _finished; }
	Ref<Resource> get_sole_lines() const;
	Ref<Resource> get_sole_line_material() const;
	Ref<Resource> get_tip_material_touch() const;
	Ref<Resource> get_tip_material_air() const;
	Dictionary get_side_material() const;
	Transform3D pub(int64_t p_bone);
	void update_side_cam();
	void build_toe_spheres();
	void update_toe_spheres();
	double rel(const StringName &p_side, const String &p_key, double p_raw) const;
	Array edge_points(const StringName &p_side) const;
	double edge_clearance(const Vector3 &p_point) const;
	double mesh_clearance(const StringName &p_side) const;
	Variant heel_clearance(const StringName &p_side) const;
	Dictionary tip_state(const StringName &p_side) const;
};

} // namespace godot

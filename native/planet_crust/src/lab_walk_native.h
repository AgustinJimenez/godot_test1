#pragma once

// The procedural walk lab (tests/manual/procedural_walk/procedural_walk_lab.tscn): a walk made from an idle pose, or taken from a source clip with its feet held where they land, on flat ground, on a stair or over a course
// of stairs. It opens walking; the panel has the source, the parameters and the frame. docs/procedural_walk_experiment.md has what was tried and measured.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --lab-check
// The body is the general playground's: the saved human. A check takes the default male, whose the limits are (--saved-character: with the saved one).
// Checks (one a run; they quit with 0 or 1): --lab-check --moving-check --reference-check --profile-check --pose-match-check --flat-mesh-check --infinite-check --stair-check --toe-check --clip-check --natural-check
//   --course-check [--course-walk-only | --course-original-only | --course-only=NAME]; and reports: --stair-source-report --contact-report --source-report

#include "foot_ik_trace_writer_native.h"
#include "lab_script.h"
#include "lab_walk_modifier_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/container.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

#include <memory>

namespace godot {

// The marks on the ground of the planned steps (3 a foot), and whether the plan only ever moves up by one: a mark never jumps.
class WalkStepMarks : public Node3D {
	GDCLASS(WalkStepMarks, Node3D)

	static constexpr int MARKS = 6;
	MeshInstance3D *marks[MARKS] = {};
	std::vector<WalkStepPlan::Step> previous;
	bool stable = true;
	int shifts = 0;

	void watch(const WalkStepPlan &p_plan);

protected:
	static void _bind_methods() {}

public:
	const WalkLabModifier *walk = nullptr;
	bool shown = true;

	void _ready() override;
	void _process(double p_delta) override;
	void show_marks(bool p_shown);
	void reset();
	bool is_stable() const { return stable && shifts > 0; }
};

// The source clip on its own Mixamo body, with no retargeting: beside the other two it tells which limb a retarget gets wrong. (The stair FBX has no body of its own: it plays on the project's Y Bot, the same rig.)
class WalkRawActor {
	Node3D *root = nullptr;
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	double length = 0.0, lift = 0.0;
	std::vector<std::pair<StringName, int>> roles; // and their bones
	int built = WALK_ORIGINAL;

	void build(Node3D *p_parent, int p_mode);
	void clear();
	Ref<Animation> load_clip(const String &p_path) const;

public:
	bool shown = false;

	bool has_clip() const { return root != nullptr; }
	bool is_visible() const { return root != nullptr && root->is_visible(); }
	bool update(Node3D *p_parent, int p_mode, const Vector3 &p_at, const WalkLabModifier *p_walk, double p_delta); // true when the mode was another one
	void show() const;
	String summary(const Skeleton3D *p_reference, const Skeleton3D *p_made, const WalkLabModifier *p_walk) const;
	void label(const Skeleton3D *p_reference, const Skeleton3D *p_made) const; // a name over each of the three
	std::map<StringName, double> compare(const Skeleton3D *p_target) const; // degrees each role is off, both from their own rest
	static double foot_lift(const Skeleton3D *p_rig, const WalkLabModifier *p_walk); // m a rig that only plays its clip must go up for its toes to be on the treads
};

// The first 240 frames of a mode against the source, joint by joint: user://procedural_walk_metrics_<mode>.jsonl
class WalkMetrics {
	Ref<FileAccess> file;
	int mode = WALK_ORIGINAL, written = 0;
	int64_t last_tick = -1;
	std::vector<Transform3D> previous_made, previous_source;

public:
	struct Worst {
		double degrees = 0.0;
		String joint;
	};
	bool any = false;
	Worst pose, step;
	double source_step = 0.0;

	void start(int p_mode);
	void close();
	void observe(int p_frame, bool p_moving, double p_root_z, const WalkLabModifier *p_walk, const Skeleton3D *p_made, const Skeleton3D *p_source);
};

// Every frame of a walk over the course, in user://procedural_walk_course.jsonl. scripts/procedural_walk_trace.py reads it.
class WalkTrace {
	std::unique_ptr<FootIkTraceWriter> writer;
	int64_t last_tick = -1;
	int frame = 0;
	bool finished = false;
	struct State {
		Vector3 root;
		Quaternion rotations[WALK_JOINTS];
		std::optional<Vector3> targets[2];
		bool contacts[2] = {};
		String section;
	};
	State last, next;
	Dictionary pending; // (kept one frame: the skeleton may be updated more than once in it)

public:
	void begin(); // a new course
	void flush();
	void capture(const Node3D *p_character, const WalkLabModifier *p_walk);
};

// How the legs went for a while (lab_walk_natural_check_native.cpp).
struct WalkLegs {
	static constexpr int MOMENTS = 6;
	static constexpr double MOMENT[MOMENTS] = { 0.41, 0.65, 0.90, 0.45, 0.50, 0.55 }; // of a cycle: the landing, half way through the stand, the other foot's landing; and as the knee takes the weight
	double jolt = 0.0, jolt_at = 0.0, ankle_jolt = 0.0, error = 0.0, straight = 180.0, behind = 0.0;
	double knee[MOMENTS] = {}, pitch[MOMENTS] = {};
	int count[MOMENTS] = {}, turns = 0;
};

class WalkLab : public Node3D {
	GDCLASS(WalkLab, Node3D)

	static constexpr int FRAMES = 120; // two cycles, at 60 a second
	static constexpr double LANE = 1.4; // m between the bodies
	static constexpr double USUAL_PACE = 0.82, PLAIN_PACE = 1.0; // cycles/s: with the natural motion, and without

	struct Parameter {
		HSlider *slider;
		double initial;
		double *value;
		double plain; // of the walk with no style; the same as `initial` for what it does not have
		Label *name;
		String title;
	};

	Node3D *character = nullptr, *reference = nullptr, *floor = nullptr, *stairs = nullptr;
	Skeleton3D *skeleton = nullptr, *reference_skeleton = nullptr;
	AnimationPlayer *reference_player = nullptr;
	WalkLabModifier *walk = nullptr;
	WalkStepMarks *marks = nullptr;
	WalkBody body;
	WalkBank bank;
	std::unique_ptr<WalkCourse> course;
	WalkRawActor raw;
	WalkMetrics metrics;
	WalkTrace trace;
	LabTask task;

	int mode = WALK_ORIGINAL;
	bool playing = true, moving = false, dragging = false, show_reference = false, show_joints = true;
	double speed = USUAL_PACE, walking_speed = 0.0, frame = 0.0, laps = 0.0, travelled = 0.0, reference_lift = 0.0, turn_angle = 90.0; // cycles/s, m/s, frames, cycles, m, degrees
	double yaw = Math_PI * 0.5, pitch = 0.12, distance = 3.7;

	Camera3D *camera = nullptr;
	PanelContainer *panel = nullptr, *style_panel = nullptr;
	CheckBox *style_box = nullptr;
	Label *info = nullptr, *joint_label = nullptr, *metric_label = nullptr;
	HSlider *frame_slider = nullptr, *speed_slider = nullptr, *walking_slider = nullptr;
	CheckBox *moving_box = nullptr, *raw_box = nullptr;
	Button *back_button = nullptr, *go_button = nullptr, *turn_buttons[2] = {};
	std::vector<Parameter> parameters;
	Ref<ImmediateMesh> joint_lines;
	Ref<StandardMaterial3D> side_paint[2];
	MeshInstance3D *joint_marks[WALK_JOINTS] = {};

	void build_stage();
	void build_character();
	void stand_level();
	void build_reference();
	void build_joints();
	void build_ui();
	void build_style_ui(CanvasLayer *p_layer);
	HSlider *add_parameter(Container *p_list, const String &p_title, double p_low, double p_high, double *p_value, double p_step = 0.01);
	HSlider *slider_of(const double *p_value) const;
	void name_parameter(const Parameter &p_parameter);
	double speed_now(double p_cycles) const { return speed * (mode == WALK_ORIGINAL && walk->style.on ? walk->shown.pace_at(p_cycles) : 1.0); }
	void set_speed(double p_natural, double p_plain); // and its slider's defaults
	void walk_at(double p_speed); // m/s: with the steps, the pace, the arms and the hips of a person at it
	void show_walking_speed();

	double travel_per_cycle() const;
	void set_frame(double p_frame);
	void advance_moving(double p_delta);
	void step_frame(int p_direction);
	void place_reference();
	void pose_reference();
	void follow_floor();
	void update_camera();
	void update_info();
	void update_joints();
	void update_metric_text();

	void on_play();
	void on_scrub(double p_value);
	void on_show_reference(bool p_on);
	void on_show_raw(bool p_on);
	void on_show_marks(bool p_on) { marks->show_marks(p_on); }
	void on_show_joints(bool p_on) { show_joints = p_on; }
	void on_parameter(double p_value, int p_index);
	void on_style(bool p_on);
	void on_new_variation();
	bool can_stop() const { return moving && mode == WALK_ORIGINAL && walk->style.on && !course; }
	void on_stop_go();
	void on_turn(int p_way); // 1 to the left, -1 to the right
	void show_stop_go();
	void on_reset_parameters();
	void reset_walk() { set_moving(moving); }
	void spawn_course();
	void set_moving(bool p_moving);
	void select_mode(int p_mode);

	// The checks (lab_walk_checks_native.cpp, lab_walk_stair_checks_native.cpp).
	using Check = LabValue<bool> (WalkLab::*)();
	bool begin_check();
	LabTask run_check(Check p_check);
	LabValue<bool> lab_check();
	LabValue<bool> moving_check();
	LabValue<bool> reference_check();
	LabValue<bool> profile_check();
	LabValue<bool> pose_match_check();
	LabValue<bool> contact_off_check();
	LabValue<bool> flat_mesh_check();
	LabValue<bool> infinite_check();
	LabValue<bool> toe_check();
	LabValue<bool> clip_check();
	LabValue<bool> natural_check();
	LabValue<bool> natural_sliders();
	LabValue<bool> natural_changes();
	LabValue<bool> natural_scrub();
	LabValue<bool> natural_stops();
	LabValue<bool> natural_turns();
	LabValue<WalkLegs> watch_legs(int p_from, int p_frames);
	LabValue<bool> stair_check();
	LabValue<bool> course_check();
	LabValue<bool> stair_source_report();
	LabValue<bool> contact_report();
	LabValue<bool> source_report();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _exit_tree() override;
};

} // namespace godot

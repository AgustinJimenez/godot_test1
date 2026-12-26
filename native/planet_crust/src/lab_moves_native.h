#pragma once

// The procedural moves lab (tests/manual/procedural_moves/procedural_moves_lab.tscn): one body that stands, turns, walks, jogs, sprints, crouches, jumps, takes stairs and hangs from an edge with no
// clip at all (lab_move_modifier_native.h). Started, it shows every move in turn; any key or button takes over. `--moves-check` measures them all; `--show=NAME` shows one.

#include "lab_move_modifier_native.h"
#include "lab_script.h"
#include "lab_walk_body_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>

namespace godot {

class MovesLab : public Node3D {
	GDCLASS(MovesLab, Node3D)

	struct Slider {
		String title;
		double *value;
		double usual;
		HSlider *slider;
		Label *name;
	};
	struct Worst {
		double value = 0.0;
		String where;
		void see(double p_value, const String &p_where) {
			if (p_value > value) {
				value = p_value;
				where = p_where;
			}
		}
	};
	struct Measured { // of one move
		Worst slide, short_by, knee, hard, // (hard: of a knee as he runs or lands)
				 turn, jolt, hand, clip, aside, walled, gap, alone, // (joints of a leg, degrees past what a person can do:)
				 flexed, opened, twisted, folded, split, hams, wrist; // (alone: frames in a row that fewer than two of his hands and feet hold him on a climb)  (clip: m of an arm in the trunk or a leg; aside: degrees a shoulder was turned to keep it out)
		double low = INFINITY;
		String low_where;
	};

	WalkBody body;
	Node3D *character = nullptr;
	Skeleton3D *skeleton = nullptr;
	MoveModifier *move = nullptr;
	std::vector<Transform3D> final_poses; // after every modifier: as he is drawn
	Camera3D *camera = nullptr;
	Label *info = nullptr;
	std::vector<MoveWorld::Block> blocks;
	std::vector<Slider> sliders;
	LabTask task, show_task;
	String showing;
	double yaw = 0.7, pitch = 0.16, distance = 3.6; // of the camera
	Vector3 looks_at;
	bool dragging = false, by_hand = false, crouched = false, paused = false;
	int pace = 0; // walks, jogs, sprints

	void build_stage();
	void build_character();
	void build_ui();
	void add_slider(Container *p_list, const String &p_title, double p_low, double p_high, double *p_value, double p_step = 0.01);
	void name_slider(const Slider &p_slider);
	void update_camera(double p_delta);
	void read_keys();
	void take_over(); // from the show
	void on_slider(double p_value, int p_index);
	void on_usual();
	void on_show(int p_index); // -1: all
	void on_crouch();
	void on_jump();
	void on_edge(bool p_up);
	void on_pace(int p_pace);

	// The moves, each from its own place.
	using Show = LabValue<void> (MovesLab::*)();
	struct Shown {
		const char *name, *title;
		Show show;
	};
	static const Shown SHOWS[];
	static int show_count();
	void begin(const Vector3 &p_at, double p_degrees = 0.0);
	void go(double p_ahead, double p_left = 0.0);
	void face(double p_degrees); // from the way he is asked to look
	LabValue<void> wait(double p_seconds);
	LabValue<void> stands();
	LabValue<void> walks();
	LabValue<void> turns();
	LabValue<void> jogs();
	LabValue<void> sprints();
	LabValue<void> steps_aside();
	LabValue<void> crouches();
	LabValue<void> jumps();
	LabValue<void> leaps();
	LabValue<void> stairs();
	LabValue<void> stairs_down();
	LabValue<void> edge();
	LabValue<void> free_edge();
	LabValue<void> climbed();
	LabValue<void> drops();
	LabValue<void> mixes();
	LabValue<void> walls();
	LabTask show_all(int p_only);

	void on_posed();
	LabTask check_moves();
	LabTask measure(Measured *r_worst);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot

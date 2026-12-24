#pragma once

// Where the DG locomotion port (lab_dg_locomotion_native.h) is played, looked at and checked: tests/manual/dg_game_sample_locomotion.

#include "lab_check_native.h"
#include "lab_dg_locomotion_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>

namespace godot {

// dg_game_sample_locomotion_lab.tscn: a small course (two ramps, stairs, a low tunnel, pillars) with a third-person camera and the live state.
// WASD move, Shift sprint, Ctrl crouch, Space jump, mouse look, F3 the text, Escape lets go of the mouse.
//   -- --demo-walk   walks forward by itself (for films)      -- --ybot   the Y Bot instead of the game's rig
class DGLocomotionLab : public Node3D {
	GDCLASS(DGLocomotionLab, Node3D)

	Node3D *pivot = nullptr;
	double camera_yaw = 0.0, camera_pitch = -0.18;
	bool demo_walk = false;

	void build_course();
	void add_block(const Vector3 &p_size, const Vector3 &p_at, const Color &p_color, double p_lean = 0.0);
	String text() const;

protected:
	static void _bind_methods() {}

public:
	DGLocomotionBody *body = nullptr;
	DGLocomotionVisual *visual = nullptr;
	Camera3D *camera = nullptr;
	Label *hud = nullptr;

	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

// _player_viewer.tscn: the game's rig playing one clip in a fixed view (`-- clip=NAME`, idle), to judge a bake by eye.
class DGPlayerViewer : public Node3D {
	GDCLASS(DGPlayerViewer, Node3D)

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// tests/automated/dg_game_sample_locomotion/dg_game_sample_locomotion_test.tscn, headless with --fixed-fps 60: the state machine by itself, then the body on a floor, ramps and steps, and the Y Bot layer.
//   -- probe=visual   the game's rig: its clips and the states of a walk and a jump     probe=slope   the same up a ramp and down two steps     probe=snap   the frames round a 0.35 m step down
//      probe=lab      the lab for two seconds: what the body does, the text, which side the camera is on     probe=turns   whether the Y Bot's turn clips turn the hips
class DGLocomotionCheck : public LabCheck {
	GDCLASS(DGLocomotionCheck, LabCheck)

	std::vector<StaticBody3D *> ground;
	int checks = 0;

	void report(const String &p_label, bool p_ok, const String &p_detail);
	void block(const Vector3 &p_size, const Vector3 &p_at, double p_lean = 0.0);
	void ramp(double p_degrees, double p_length);
	void clear(); // all the ground but a new floor
	DGLocomotionBody *spawn(const Vector3 &p_at = Vector3(0.0, 0.05, 0.0));
	DGLocomotionVisual *dress(DGLocomotionBody *p_body, bool p_ybot);
	LabTask walk(DGLocomotionBody *p_body, int p_frames, Vector3 p_way = Vector3(0, 0, -1), DGLocomotionVisual *p_visual = nullptr);

	void check_machine();
	LabTask check_moves();
	LabTask check_ground();
	LabTask check_ybot();

	LabTask probe_visual();
	LabTask probe_slope();
	LabTask probe_states(DGLocomotionBody *p_body, DGLocomotionVisual *p_visual, int p_frames, String p_title);
	LabTask probe_snap();
	LabTask probe_lab();
	void probe_turns();

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

} // namespace godot

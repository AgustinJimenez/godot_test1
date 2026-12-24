#pragma once

// Locomotion by pose search on the human avatar (tests/manual/animation): MotionMatchPlay is played with the keys, PoseSearchLab is driven by a script and prints numbers.

#include "gvhmr_pack_native.h"
#include "lab_script.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <vector>

namespace godot {

// The avatar on a grey stage with posts to read the speed from, a camera that orbits it and a line of text.
struct MatchStage {
	Node3D *body = nullptr;
	Skeleton3D *skeleton = nullptr;
	Dictionary roles;
	Camera3D *camera = nullptr;
	Label *label = nullptr;
	double yaw = 25.0; // the camera's, in degrees
	double distance = 6.0;

	void build(Node *p_lab, int p_font_size);
	void look();
};

// motion_matching_play.tscn [-- demo=1] [yaw=25] [dist=6]: MotionMatchingController on a small course, a low wall to vault and a ledge to hang from.
// W A S D move (from the camera), Shift sprint, Alt walk, C crouch (toggle), Space jump (a running jump when moving fast), F vault, R roll, X slide, E grab the ledge / pull up, Q let go,
// Z / V shimmy while hanging. `demo=1` plays a script through all of it, for --write-movie (--fixed-fps 30 --quit-after 2160).
class MotionMatchPlay : public Node3D {
	GDCLASS(MotionMatchPlay, Node3D)

	Ref<MotionMatchingController> match;
	MatchStage stage;
	bool demo = false;
	double clock = 0.0;
	double view_yaw = 25.0; // where the camera goes back to
	bool crouch = false;
	bool ledge = false; // the wall is there
	// the clips on the ledge keep the hips still, so this lifts the body to hang by its hands, then onto the top
	double height = 0.0, ground = 0.0; // of the body now, and where it stands (the wall's top after a pull up)
	double hang_height = 1.6;
	bool hang_measured = false;
	double hang_time = 0.0;
	int cue = 0; // of the demo
	int cue_done = 0; // the last one whose action was given
	String last_action;

	Dictionary keys();
	Dictionary demo_input();
	void place_ledge();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

// pose_search_lab.tscn -- [db=manifest.json] [scenario=locomotion|directions|crouch|actions|parkour|all] [fast=1] [dist=5.5] [yaw=25] [spin=0]
// PoseSearchDatabase and MotionMatcher followed by a scripted stick: a wanted speed, direction and turn over time. `fast=1` runs it all at 60 steps a second without drawing (--headless
// works), prints the table and quits. Also: start=clip, interval= blend= margin= bias= (MotionMatcher), vhl= yhl= (the halflives of the predicted path), w_pose= w_pose_velocity=
// w_velocity= w_trajectory= w_heading= (the weights of the search), debug=4,5 (prints each search of these steps). Every line that starts with PSLAB is for a tool to read.
class PoseSearchLab : public Node3D {
	GDCLASS(PoseSearchLab, Node3D)

public:
	struct Step {
		const char *name;
		double seconds;
		double speed; // m/s
		double direction; // of the move from the facing, in degrees: positive to the body's left
		double turn; // degrees a second
		const char *tag; // of the clips to choose from
		double drive = 0.0; // m/s the lab moves the body with, for an action whose clip stays in place
	};

private:
	struct Sample {
		double time, speed;
		String clip;
	};
	struct Contact {
		double height, speed;
	};
	LabOptions options;
	MatchStage stage;
	Ref<PoseSearchDatabase> database;
	Ref<MotionMatcher> matcher;
	std::vector<Step> steps;
	size_t step = 0;
	double step_time = 0.0, time = 0.0, sampled = 0.0;
	Vector2 position, velocity; // x, z in the world
	double yaw = 0.0;
	double heading = 0.0; // the facing the stick asks for
	double velocity_halflife = 0.08, yaw_halflife = 0.2;
	double spin = 0.0;
	bool fast = false;
	int feet[2] = { -1, -1 };
	Vector3 feet_before[2];
	std::vector<Contact> contacts;
	std::vector<Sample> samples;

	bool build_database();
	void begin_step(size_t p_step);
	void advance(double p_delta);
	void report() const;

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
};

} // namespace godot

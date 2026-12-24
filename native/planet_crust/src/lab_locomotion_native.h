#pragma once

// The locomotion labs of tests/manual/locomotion: the player driven through a fixed run on a flat floor, and its FINAL pose (after every modifier) read frame by frame.

#include "lab_check_native.h"
#include "lab_joint_recorder_native.h"
#include "lab_stage_native.h"

#include <map>
#include <vector>

namespace godot {

// A run that changes direction: the chest's lean (PlayerInertiaLeanModifier) and the snaps of the pose. The player sprints forward, reverses, strafes, turns
// diagonally and stops.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/locomotion/direction_change_lab.tscn -- [--no-lean] [--no-stop] [--joint-log]
//   windowed: --shots --shot-dir=DIR pictures of the reversal
class LocomotionDirectionLab : public Node3D {
	GDCLASS(LocomotionDirectionLab, Node3D)

	Player *player = nullptr;
	LabJointRecorder *joints = nullptr;
	Camera3D *camera = nullptr; // (--shots)
	LabTask task;
	bool lean = true, stop_clip = true;
	int leg = 0, leg_frame = 0;

	LabTask play();
	void grade(const std::vector<double> &p_lean, const std::vector<double> &p_speed, int p_stop_frames, double p_end_speed);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// Transitions: idle, walk, sprint, stop, backward, strafes, a diagonal, crouch, jump, roll. The largest turn any joint (fingers left out) makes in ONE frame is
// a snap. It prints the worst joint of each segment; the run PASSes when no frame goes over the limit. The limit is the measured worst plus a margin: it only
// catches a regression; the printed table is what to read to find the snaps.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/locomotion/transition_snap_lab.tscn -- [arguments]
//   --pairs every ordered pair of states (A held, then B)   --look the mouse instead of the keys   --limit=DEG   --scale=S the character's size
//   --ticks=HZ the physics rate (the turns are given per 60 Hz frame)   --slope=DEG a tilted floor (positive: uphill)   --ramp-edge=DEG flat, then a slope from z 0 on
//   environment: SNAP_REPORT=1 every frame over 25 deg, SNAP_NOIK=1 without the foot IK, SNAP_SOURCE=1 the animation's own snaps (before the modifiers),
//   SNAP_FOOT=1 [SNAP_FOOT_SEG=segment] and SNAP_KNEE=1 the left foot's and knee's IK state
class LocomotionSnapLab : public Node3D {
	GDCLASS(LocomotionSnapLab, Node3D)

	struct Step {
		String name;
		int frames;
		Vector2 input; // x right, y back
		bool sprint = false;
		const char *press = nullptr; // an action tapped at its start
		double yaw_rate = 0.0; // deg a frame turned with the mouse (the head leads to its limit, the body follows)
	};
	struct Worst {
		double turn = 0.0;
		String bone = "-";
		int frame = 0;
	};

	Player *player = nullptr;
	Skeleton3D *skeleton = nullptr;
	Camera3D *camera = nullptr;
	LabTask task, tap;
	std::vector<Step> steps;
	std::map<int, Quaternion> last_turn, last_animated; // bone -> its local rotation, in the final pose and before the modifiers
	std::map<String, Worst> worst;
	PackedStringArray events;
	String segment = "setup";
	int segment_frame = 0;
	bool pairs = false, report = false;
	double worst_all = 0.0, slope = 0.0, ticks = 60.0, edge = 0.0;

	void build();
	void follow(bool p_first);
	LabTask play();
	LabTask tap_action(StringName p_action);
	void on_pose();
	Quaternion local_turn(int p_bone) const;
	void print_source();
	void print_foot();
	void print_knee();
	void finish(double p_ms, int p_frames);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

} // namespace godot

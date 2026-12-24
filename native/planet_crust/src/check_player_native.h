#pragma once

// Checks of the player and its foot IK maths (tests/manual/player, tests/manual/foot_ik_v2).

#include "lab_check_native.h"

#include "player_modifiers_native.h"
#include "player_native.h"

#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>

#include <map>

namespace godot {

// The first-person camera rides the head: a player on a floor walks while the look sweeps up, down and round, and every few frames the camera's pivot is
// compared with the head bone as the skeleton really draws it (a BoneAttachment3D, the way the hair is attached).
//   godot --path . res://tests/manual/player/eye_check.tscn [-- --shots=DIR]
// Prints EYE_CHECK PASS/FAIL, the biggest gap to the bone's frame (m) and the nearest and farthest the eye gets from the head bone's origin.
class PlayerEyeCheck : public Node3D {
	GDCLASS(PlayerEyeCheck, Node3D)

	Player *player = nullptr;
	BoneAttachment3D *attached = nullptr;
	int frame = 0;
	double worst_gap = 0.0;
	double nearest = 1.0e9;
	double farthest = 0.0;
	String shots;

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// PlayerTorchArmModifier on a small rig, no game needed: not wanted leaves the pose alone; wanted brings the arm in; the upper arm stays where it points in
// the torch idle in the CHARACTER's frame while the chest twists and leans (what a run does); the forearm and the hand keep their rotations from the upper
// arm on; the other arm is never touched; not wanted again lets it go.
class PlayerTorchArmCheck : public LabCheck {
	GDCLASS(PlayerTorchArmCheck, LabCheck)

	Skeleton3D *skeleton = nullptr;
	PlayerTorchArmModifier *modifier = nullptr;
	class PlayerPoseProbe *probe = nullptr;

	Quaternion shown(const char *p_bone) const; // the bone's global rotation as the modifier left it
	void say(bool p_ok, const String &p_what);
	LabTask play_frames(int p_count, bool p_wanted, bool p_twisted);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// Runs after the modifier under test and writes down the global poses it left: the skeleton puts the local poses back after the whole pass, so nothing else
// can read the result.
class PlayerPoseProbe : public SkeletonModifier3D {
	GDCLASS(PlayerPoseProbe, SkeletonModifier3D)

protected:
	static void _bind_methods() {}

public:
	std::map<int, Quaternion> seen;
	void _process_modification_with_delta(double p_delta) override;
};

// The two-bone solver's behaviour (FootIKV2Solver), pure: a reachable target is reached, limits hold, the knee keeps its side and never folds backward.
class FootIkSolverCheck : public LabCheck {
	GDCLASS(FootIkSolverCheck, LabCheck)

	void show(const char *p_name, bool p_ok, const String &p_detail);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// The foot IK's maths (FootIKV2Solver and the skinned sole of FootIKV2Native) against a plain reference written from the definitions, on random legs and a
// random sole.
class FootIkNativeCheck : public LabCheck {
	GDCLASS(FootIkNativeCheck, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

} // namespace godot

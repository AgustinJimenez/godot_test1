#pragma once

// animation_joint_check.tscn: every clip of the player's `moves` library is sampled straight from its tracks (no modifier, no IK), the joints are put through forward kinematics, and each
// joint's turn and move in a frame is compared with its largest over the rest of the clip: one that stands out is a snap. Also the seam of a looping clip, bones that stretch, and rotations
// that are not finite or not of unit length.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/animation/animation_joint_check.tscn -- [flags]
//   --clips=a,b   only these clips      --step=60  samples a second      --top=25  how many of the worst snaps to list      --all  every flagged frame, not the worst of each joint and clip
//   --trace       also every frame's joints (place in the skeleton, own rotation) to user://animation_joints.jsonl      --bones=a,b  with --trace: only these bones
// Prints ANIM_JOINT_CHECK PASS or FAIL (a hard snap, or a joint that is not finite or not of unit length).

#include "lab_check_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <map>
#include <vector>

namespace godot {

class AnimJointCheck : public LabCheck {
	GDCLASS(AnimJointCheck, LabCheck)

	struct Bone {
		String name;
		int parent = -1;
		Transform3D rest;
		int turn_track = -1, place_track = -1, scale_track = -1; // of the clip being checked
	};
	struct Joint {
		Transform3D global;
		Quaternion turn;
		Vector3 place; // in its parent
	};
	struct Snap {
		String clip, bone, kind;
		int frame = 0;
		double time = 0.0, value = 0.0, others = 0.0;
		double ratio() const { return value / MAX(others, 0.001); }
	};
	using Pose = std::vector<Joint>;

	std::vector<Bone> bones;
	std::vector<Snap> snaps;
	PackedStringArray insane, notes;
	PackedStringArray traced; // the bones of the trace; empty: all
	Ref<FileAccess> trace;
	double rate = 60.0;
	bool list_all = false;
	int samples_done = 0;

	Pose pose_at(const Ref<Animation> &p_clip, double p_time) const;
	void check_clip(const String &p_name, const Ref<Animation> &p_clip);
	void trace_frame(const String &p_clip, int p_frame, double p_time, const Pose &p_pose);
	void report(int p_clips, int p_top);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

} // namespace godot

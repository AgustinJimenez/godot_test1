#pragma once

// Live whole-skeleton joint log: every time the skeleton's FINAL pose is published (after the animation, the foot IK, the hand and arm modifiers: what is
// drawn) each joint's local turn (against its parent) and its skeleton-space move since the last frame are measured, and a joint whose turn (or move) is
// more than MARGIN times the largest of its own last WINDOW frames (and over a floor) is a snap: the rule of the foot IK lab's LabJointFlash, over every
// bone of the body, not only the legs. A frame over the reference is only a SNAP when the motion does not go on: the next frame's turn (or move) is under
// half of it (a spike that comes back or stops). A joint that goes on moving that fast is a fast motion starting (a swing, a roll, a fall) and is counted
// apart (`fast_count`). When BODY_WIDE joints or more are over their reference in one frame it is one body-wide jump (a teleport, a clip switch, the camera
// rig), not that many joint snaps. It prints each snap as it happens and a summary when it leaves the tree.
// Labs attach it with `--joint-log`; `--joint-log=trace` also writes every frame's joints to user://skeleton_joints.jsonl.

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <deque>
#include <map>
#include <vector>

namespace godot {

class LabJointRecorder : public Node {
	GDCLASS(LabJointRecorder, Node)

public:
	struct Event { // a snap or a body-wide jump
		String phase;
		int64_t frame = 0;
		String kind; // turn / move / body
		String bone;
		double value = 0.0; // deg / cm / joints
		double window = 0.0;
	};

private:
	struct Joint {
		String name;
		int parent = -1;
		Quaternion last_turn;
		Vector3 last_place;
		std::deque<double> turns; // the last WINDOW frames, degrees
		std::deque<double> moves; // metres
	};
	struct Candidate {
		int bone;
		bool turn;
		double value;
		double window;
		int64_t frame;
	};
	struct Worst {
		double value, ratio, window;
		int64_t frame;
	};

	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *anim_player = nullptr;
	StringName last_clip;
	String label;
	std::vector<Joint> joints;
	std::vector<Candidate> pending; // candidates of the last frame
	std::vector<std::pair<String, Worst>> worst; // "bone kind", in the order they first came
	Vector3 last_origin;
	int64_t last_frame = -1;
	bool have_last = false;
	Ref<FileAccess> trace_file;

	void on_updated();
	void look_at_joint(int p_bone, int64_t p_frame, double p_turn, double p_move, std::vector<Candidate> &r_candidates);
	void snap(const Candidate &p_candidate);
	String head(int64_t p_frame) const;

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	int snap_count = 0;
	int fast_count = 0;
	int body_wide_count = 0;
	int frame_count = 0;
	bool print_each = true;
	String phase; // what the lab is doing: the events carry it
	std::vector<Event> events;

	LabJointRecorder *setup(Skeleton3D *p_skeleton, const String &p_label = String(), bool p_trace = false, AnimationPlayer *p_anim_player = nullptr);
	void forget(); // the history starts again (the lab put the skeleton somewhere else: the next frame is not a snap of what came before)
	void mark(const String &p_text); // a line with its frame, so a snap can be read against what the lab was doing
	void report(int p_top = 20);

	// Adds one to `p_parent` when the command line has --joint-log or --joint-log=trace (else null).
	static LabJointRecorder *from_arguments(Node *p_parent, const PackedStringArray &p_args, Skeleton3D *p_skeleton, const String &p_label, AnimationPlayer *p_anim_player);
};

} // namespace godot

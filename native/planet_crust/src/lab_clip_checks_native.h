#pragma once

// The checks of the clip viewer's layers and of the generated walk (tests/manual/animation): each scene drives a viewer of its own.

#include "lab_check_native.h"
#include "lab_clip_viewer_native.h"

namespace godot {

// hy_procedural_walk_check.tscn: the walk generated from a profile alone against the retargeted clip it was fitted to (HY_PROCEDURAL_WALK PASS|FAIL).
class ClipWalkCheck : public LabCheck {
	GDCLASS(ClipWalkCheck, LabCheck)

	using Poses = std::vector<std::vector<Transform3D>>; // per phase, per bone
	struct Foot {
		ClipSkin skin;
		std::vector<int> sole[2]; // the vertices of each foot's sole
	};
	struct Stance {
		double lowest = 1e9, hover = 0.0, drift = 0.0;
	};
	ClipViewer *viewer = nullptr;
	Skeleton3D *skeleton = nullptr;
	Dictionary roles;
	AnimationPlayer *player = nullptr;
	Dictionary profile;

	Dictionary measured(const Dictionary &p_params) const; // the profile of a walk generated with these parameters
	double time_of(int p_phase, bool p_made) const;
	Poses poses(bool p_made);
	void contacts_and_parameters();
	void loop_seam();
	void against_reference();
	void knees(const Poses &p_poses, bool p_made);
	void soles();
	std::vector<Foot> shoes() const;
	void long_legs();

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// hy_walk_knee_check.tscn: the two walks with the knee alignment on and off, the seam of the loop too (HY_WALK_KNEES PASS|FAIL).
class ClipKneeCheck : public LabCheck {
	GDCLASS(ClipKneeCheck, LabCheck)

	void compare(ClipViewer *p_viewer, const String &p_clip);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// hy_procedural_arms_check.tscn [-- walk]: how deep the sleeves go into the torso over the stride, for the source clip and the generated jog (or walk) at some arm clearances. Numbers only.
class ClipArmsCheck : public LabCheck {
	GDCLASS(ClipArmsCheck, LabCheck)

	struct Piece {
		ClipSkin skin;
		std::vector<int> arms, torso;
	};
	ClipViewer *viewer = nullptr;
	std::vector<Piece> pieces;

	void collect();
	String measure(const String &p_clip, double p_start, double p_length);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// hy_procedural_walk_capture.tscn -- dir=OUT [cycles=2] [per=6] [dist=2.7] [gait=0 the walk, 1 the first crouch, ... as in ClipGaitPanel::gaits()]
// Contact sheets by stride phase, from the front, the back and the side: the source clip, the generated one, and the same with the traits as fitted.
class ClipWalkCapture : public LabCheck {
	GDCLASS(ClipWalkCapture, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// hy_pose_trace.tscn -- prefix=Climb_Ledge trace=file.csv
// The source skeleton and the avatar sampled at the same times, both ends of the loop too, as a csv.
class ClipPoseTrace : public LabCheck {
	GDCLASS(ClipPoseTrace, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// idle_variation_check.tscn: the breaths IdleVariationNative chooses for a fixed seed, and how far its baked variants turn the clip (IDLE_VARIATION_CHECK PASS|FAIL).
class ClipIdleCheck : public LabCheck {
	GDCLASS(ClipIdleCheck, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

} // namespace godot

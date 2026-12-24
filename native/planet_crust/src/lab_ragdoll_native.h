#pragma once

// The ragdoll labs and checks of tests/manual/ragdoll: the player is knocked down on a flat floor.

#include "lab_check_native.h"
#include "lab_stage_native.h"
#include "player_ragdoll_native.h"

#include <functional>
#include <vector>

namespace godot {

// What they share: the player, its ragdoll and the bodies of it.
class RagdollCheck : public LabCheck {
	GDCLASS(RagdollCheck, LabCheck)

protected:
	Player *player = nullptr;
	Skeleton3D *skeleton = nullptr;

	static void _bind_methods() {}

	PlayerRagdoll *ragdoll() const { return Object::cast_to<PlayerRagdoll>((Object *)player->_ragdoll); } // null: none was started
	PhysicalBone3D *body(const char *p_name) const; // null: the player is not a ragdoll now
	LabValue<bool> until(std::function<bool()> p_done, int p_limit, String p_what); // false (and a failure) when it never comes
};

// How a body lies: a stunned one (blown over from behind, the front, the side) judged just before it gets up, and a dead one 100 frames after it lies. A body that
// lies relaxed has its knees low (not standing on the feet with the knees up), its hands away from the chest (not folded) and is at rest. While a stunned one
// gets up no bone may go under the floor.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/limp_check.tscn   -> LIMP_RESULT
class RagdollLimpCheck : public RagdollCheck {
	GDCLASS(RagdollLimpCheck, RagdollCheck)

	bool watching = false, up = false; // the get-up plays; it is over
	double lowest = 0.0; // the lowest bone of the final pose while it plays (world y)
	String lowest_bone;
	int64_t low_frames = 0, last_low_frame = -1;

	void judge(const String &p_name, bool p_dead);
	void on_pose();
	void on_got_up();

protected:
	static void _bind_methods() {}
	LabTask play() override;

public:
	RagdollLimpCheck() { verdict = "LIMP_RESULT"; }
};

// The player is knocked down and must go limp like a person: no explosion, no joint outside the human range, no limb through the floor, at rest in a while, and
// curled up instead of lying in a T.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/ragdoll_lab.tscn -- [--scenario=NAME] [--real] [--no-fetal] [--wall]
//   NAME: fall push pushback pushside jump die; with --real (the game's own path, Player.stun / hit) also fast getup ledge wall stagger1 stagger2 stagger3 stagger_side
//   environment: RAG_SHOT=DIR pictures (windowed) at RAG_SHOT_FRAMES=6,14,...   RAG_IMPULSE=scale   RAG_CURL, RAG_POSE the curl's strengths   DBG_RAG=1, DBG_IK=1
class RagdollLab : public RagdollCheck {
	GDCLASS(RagdollLab, RagdollCheck)

	Ref<PlayerRagdoll> doll; // the lab's own, or the player's
	Camera3D *camera = nullptr;
	String scenario;
	bool real = false;
	int since = 0; // frames since the blow
	double worst_speed = 0.0, worst_excess = 0.0, lowest = INFINITY, head_impact = 0.0, head_lowest = INFINITY;
	String worst_joint;
	bool nan = false;
	struct End { // the body as last seen simulating (the game's own path takes the ragdoll down when the character gets up, before the lab's time is over)
		bool seen = false;
		double fastest = 0.0, knee = 0.0, hip = 0.0, pelvis = 0.0;
	} end;

	void build();
	bool strike(); // false: it could not start (and the run ends)
	void measure();
	void look();
	void debug();
	void dump() const;
	void grade();

protected:
	static void _bind_methods() {}
	LabTask play() override;

public:
	RagdollLab() { verdict = "RAGDOLL_RESULT"; }
};

// A second blow on a character that is already down, and one while it is getting up. Both must react, and the second fall must start from the pose that was on
// screen, not from standing. Then the stun course's real cylinders: the sweeper must hit again while the character has not yet stood up.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/rehit_check.tscn   -> REHIT_RESULT
class RagdollRehitCheck : public RagdollCheck {
	GDCLASS(RagdollRehitCheck, RagdollCheck)

	double shown = 0.0; // the pelvis height of the pose drawn last (after every modifier)
	int hits = 0, hits_down = 0; // by the course; those before it had stood up from the one before
	bool stood = true;

	void on_pose();
	void on_stunned(const Vector3 &p_impulse);
	void on_got_up();
	bool on_feet() const { return !player->is_stunned(); }
	LabTask hit_while_down();
	LabTask hit_while_getting_up();
	LabTask under_the_sweeper();

protected:
	static void _bind_methods() {}
	LabTask play() override;

public:
	RagdollRehitCheck() { verdict = "REHIT_RESULT"; }
};

// Player.hit with blows of growing strength on a standing character: a small one (1.2 m/s) must only stagger, a medium one (3.2 m/s) must try and then fall, a
// hard one (6 m/s) must fall at once.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/stagger_check.tscn   -> STAGGER_RESULT
class RagdollStaggerCheck : public RagdollCheck {
	GDCLASS(RagdollStaggerCheck, RagdollCheck)

	int frame = 0, stunned_at = -1, staggered_at = -1;

	void on_stunned(const Vector3 &) { stunned_at = frame; }
	void on_staggered(const Vector3 &) { staggered_at = frame; }

protected:
	static void _bind_methods() {}
	LabTask play() override;

public:
	RagdollStaggerCheck() { verdict = "STAGGER_RESULT"; }
};

// Prints what a 6DOF PhysicalBone3D exposes and the player skeleton's bones.
class RagdollProbe : public RagdollCheck {
	GDCLASS(RagdollProbe, RagdollCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// Do Jolt's PhysicalBone3D joints enforce limits when set from code? A chain of two bones (b hangs 0.5 above a) is dropped on a floor; the angle between the two
// capsules after it settles shows what the joint allowed. One case per run (the bodies of several would collide):
//   godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/ragdoll_joint_probe.tscn -- hinge90|hinge_free|cone|pin|sixdof|open_x|open_y|open_z
class RagdollJointProbe : public LabCheck {
	GDCLASS(RagdollJointProbe, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

} // namespace godot

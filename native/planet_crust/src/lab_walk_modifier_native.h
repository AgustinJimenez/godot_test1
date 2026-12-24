#pragma once

// The gait of the procedural walk lab (lab_walk_native.h): a walk made from an idle pose, or from a source clip whose feet are held where they land. It has nothing of the game's foot IK.

#include "lab_walk_bank_native.h"

#include <godot_cpp/classes/skeleton_modifier3d.hpp>

#include <functional>
#include <optional>
#include <unordered_map>

namespace godot {

// The places the next steps will take, in the world: the legs, the marks on the ground and the checks all read this one queue.
class WalkStepPlan {
public:
	struct Step {
		Vector3 target;
		int side;
	};

private:
	std::vector<Step> steps;

public:
	void reset() { steps.clear(); }
	int size() const { return (int)steps.size(); }
	const Step &at(int p_index) const { return steps[p_index]; }
	const Step &last() const { return steps.back(); }
	int first_side() const { return steps.empty() ? -1 : steps[0].side; }
	void append(const Vector3 &p_target, int p_side) { steps.push_back({ p_target, p_side }); }
	bool consume(int p_side); // the first, if it is that foot's
};

constexpr int WALK_JOINTS = 8; // of both legs
extern const char *const WALK_JOINT_NAMES[WALK_JOINTS]; // for each side its UpLeg, Leg, Foot, ToeBase: joint = side * 4 + 0..3
enum WalkJoint { WALK_HIP, WALK_KNEE, WALK_ANKLE, WALK_TOE };

class WalkLabModifier : public SkeletonModifier3D {
	GDCLASS(WalkLabModifier, SkeletonModifier3D)

public:
	static constexpr double SWING = 0.4; // of a cycle a foot is in the air
	static constexpr double STAIR_START = 1.0, STAIR_DEPTH = 0.35, STAIR_HEIGHT = 0.18; // m
	static constexpr int STAIR_STEPS = 12; // (long enough for the walk to start again before the top)

	double phase = 0.0, amount = 1.0, stride = 0.20, lift = 0.13, bob = 0.025, arm_swing = 0.22;
	double contact_ik = 1.0; // 0 the feet as they are made, 1 on the ground under them
	bool moving = false;
	bool on_stair = false; // the plain stair up (the course is another thing)
	const WalkCourse *course = nullptr;
	const WalkBank *bank = nullptr;
	int mode = WALK_ORIGINAL;
	Vector3 neutral[2]; // the ankles of the idle

	// What it did in the last frame.
	struct Side {
		Vector3 source_knee; // before its foot was held
		double knee_flex = 0.0, target_error = 0.0, contact = 0.0, shoe_required = 0.0;
		int shoe_corrections = 0;
	};
	Side seen[2];
	Vector3 joints[WALK_JOINTS]; // in the world
	Quaternion joint_rotations[WALK_JOINTS]; // in the skeleton
	std::vector<Transform3D> poses; // of all bones, in the skeleton
	Vector3 root;
	int64_t pose_frame = -1;
	double reference_hips = 0.0, floor_clearance = 0.0, pelvis_drop = 0.0;
	std::function<void()> on_pose; // when the pose is done

private:
	struct Leg {
		int upper = -1, lower = -1, foot = -1, arm = -1;
		// the gait that is made:
		double anchor_x = 0.0, ground_y = 0.0;
		bool ground_known = false, planted = false, swinging = false;
		Vector3 plant, swing_from, swing_to;
		// the one from a clip:
		Vector3 contact;
		double contact_y = 0.0;
		bool contact_valid = false;
	};
	Leg legs[2];
	int hips = -1, spine = -1, joint_bones[WALK_JOINTS] = {};
	bool ready = false;
	double step_delta = 1.0 / 60.0, stair_drop = 0.0;
	WalkStepPlan steps;
	bool plan_ready = false;
	double plan_phase = 0.0;

	double cycle() const { return Math::fposmod(phase / Math_TAU, 1.0); }
	bool on_stairs() const { return on_stair || course != nullptr; }
	GroundHeight course_ground() const;
	double clear_ankle(int p_side, double p_ankle_z) const; // the height the shoe asks for on the course
	Vector3 in_world(int p_bone) const { return get_skeleton()->get_global_transform().xform(get_skeleton()->get_bone_global_pose(p_bone).origin); }
	void lower_hips(double p_by);
	double drop_for_reach(int p_side, const Vector3 &p_target) const; // m the hips must come down for the leg to get there

	void apply_reference_pose(Skeleton3D *p_skeleton);
	void solve_side(Skeleton3D *p_skeleton, int p_side, const Transform3D (&p_base)[4]);
	double on_ground(int p_side, double p_cycle, const Vector3 &p_ankle);
	Vector3 moving_ankle(int p_side, const Vector3 &p_base, double p_cycle, double p_ahead, double p_up);
	Vector3 clear_stair_shoe(int p_side, Vector3 p_ankle) const;
	Vector3 within_reach(int p_side, const Vector3 &p_target) const;
	void plan_steps(int p_side, const Vector3 &p_first);
	void plan_next();
	void update_source_plan();
	void seed_source_plan(double p_cycle);
	void complete_source_step(int p_side);
	void hold_source_feet(Skeleton3D *p_skeleton);
	void lower_for_course();
	void lower_for_stairs();
	void clear_source_shoe(Skeleton3D *p_skeleton, int p_side, double p_weight);
	void solve_source_leg(Skeleton3D *p_skeleton, int p_side, const Vector3 &p_target, double p_weight);
	void keep_pose(Skeleton3D *p_skeleton);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process_modification_with_delta(double p_delta) override;

	void reset_moving_state();
	bool has_plant(int p_side) const { return legs[p_side].planted; }
	Vector3 plant(int p_side) const { return legs[p_side].plant; }
	std::optional<Vector3> source_contact(int p_side) const { return legs[p_side].contact_valid ? std::optional<Vector3>(legs[p_side].contact) : std::nullopt; }
	const Vector3 &source_target(int p_side) const { return legs[p_side].contact; }
	const WalkStepPlan &plan() const { return steps; }
	double stair_height(double p_z) const; // of the tread under a world z
	double root_height(double p_z) const;
	Vector3 safe_ankle(Vector3 p_target) const;
	static double stair_top() { return STAIR_START - STAIR_STEPS * STAIR_DEPTH; }
	double travel() const { return 2.0 * stride * amount / (1.0 - SWING); } // m a cycle of the gait that is made
};

} // namespace godot

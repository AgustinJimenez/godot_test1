#pragma once

// The gait of the procedural walk lab (lab_walk_native.h): a walk made from an idle pose, or from a source clip whose feet are held where they land. It has nothing of the game's foot IK.

#include "lab_walk_bank_native.h"
#include "lab_walk_pace_native.h"
#include "lab_walk_style_native.h"

#include <godot_cpp/classes/skeleton_modifier3d.hpp>

#include <climits>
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
		int number; // of the steps of this foot
		double free_z; // where it was before it was moved along its tread: the next step is counted from here, or the moves add up (half a metre at the foot of the stairs)
	};

private:
	std::vector<Step> steps;

public:
	void reset() { steps.clear(); }
	int size() const { return (int)steps.size(); }
	const Step &at(int p_index) const { return steps[p_index]; }
	const Step &last() const { return steps.back(); }
	int first_side() const { return steps.empty() ? -1 : steps[0].side; }
	void append(const Vector3 &p_target, int p_side, double p_free_z, int p_number = 0) { steps.push_back({ p_target, p_side, p_number, p_free_z }); }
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

	double phase = 0.0, amount = 1.0, stride = WalkStyle::USUAL_STRIDE, lift = WalkStyle::USUAL_LIFT, bob = 0.025, arm_swing = 0.30;
	static constexpr double PLAIN_STRIDE = 0.20, PLAIN_ARM_SWING = 0.22; // of the walk with no style, and the stride of any on stairs
	WalkPace pace; // it sets off and stops, when it moves on flat ground with its style
	WalkStyle style, shown; // of the walk that is made: as it is asked for, and as it is by now
	double walked = 0.0; // cycles, that never start again as the phase does
	double contact_ik = 1.0; // 0 the feet as they are made, 1 on the ground under them
	bool moving = false;
	bool on_stair = false; // the plain stair up (the course is another thing)
	const WalkCourse *course = nullptr;
	const WalkBank *bank = nullptr;
	int mode = WALK_ORIGINAL;
	Vector3 neutral[2]; // the ankles of the idle
	std::optional<Basis> level_foot[2]; // of a foot flat on the ground, when the idle's own feet are not used
	bool knees_ahead = false; // in the walk of the clip as well: this body's leg gets straight in it, and then has no side of its own to bend to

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
	struct Follower { // gets there with no jolt
		double at = 0.0, rate = 0.0, asked = 0.0;
		void set(double p_at) { at = asked = p_at, rate = 0.0; }
		void go(double p_to, double p_delta);
		void go_gently(double p_to, double p_delta); // and starts with none, when it is asked for a lot at once
	};
	struct Leg {
		int upper = -1, lower = -1, foot = -1, arm = -1;
		// the gait that is made:
		double anchor_x = 0.0, ground_y = 0.0;
		bool ground_known = false, planted = false, swinging = false;
		Vector3 plant, swing_from, swing_to;
		double stride = 0.0, amount = 0.0; // its last step was made with
		double heading = 0.0, heading_from = 0.0, heading_to = 0.0; // radians, of the foot in the world: where it stands, and in the air from and to
		int same_step = INT_MIN; // its place is still that of the step before it: he set off with the other foot
		Follower size; // of the step it makes or gets ready for, 0..1: the first and the last are smaller
		// the one from a clip:
		Vector3 contact, before; // where it stands or last stood, and before that
		double contact_y = 0.0;
		bool contact_valid = false, before_valid = false;
		Vector3 asked; // where the ankle was to be, in the world
		int toe = -1;
		Vector3 ball; // from the ankle to the joint of the toes, with the foot flat
	};
	Leg legs[2];
	int hips = -1, spine = -1, joint_bones[WALK_JOINTS] = {};
	bool ready = false;
	double step_delta = 1.0 / 60.0;
	WalkStyleBody style_body;
	double level_way = 1.0, level = 1.0; // 0 on stairs; `level` without a corner at its ends
	double stride_now = -1.0, amount_now = 1.0; // it has got to, on the way to what is asked for (a shorter one for stairs)
	Follower lift_now, arm_now, hips_stride, hips_amount; // the hips wait for the feet that were put down with the longer steps
	Follower turn_to, turn_side, turn_reach; // -1..1 the way there is still to turn; degrees he leans into it; m a leg reaches further for it
	Follower size, bend, aside; // of the whole walk, 0 as he stands; degrees he leans into a start or a stop; m the hips are over the foot that stays
	double still_time = 0.0; // seconds
	int starts = 0;
	double plan_travel = 0.0, plan_back = 0.0;
	int plan_changes = 0;
	WalkStepPlan steps;
	bool plan_ready = false;
	double plan_phase = 0.0;

	double cycle() const { return Math::fposmod(phase / Math_TAU, 1.0); }
	bool on_stairs() const { return on_stair || course != nullptr; }
	GroundHeight course_ground() const;
	double clear_ankle(int p_side, double p_ankle_z) const; // the height the shoe asks for on the course
	Vector3 in_world(int p_bone) const { return get_skeleton()->get_global_transform().xform(get_skeleton()->get_bone_global_pose(p_bone).origin); }
	void lower_hips(double p_by);

	void apply_reference_pose(Skeleton3D *p_skeleton);
	void solve_side(Skeleton3D *p_skeleton, int p_side, const Transform3D (&p_base)[4]);
	double on_ground(int p_side, double p_cycle, const Vector3 &p_ankle);
	Vector3 moving_ankle(int p_side, const Vector3 &p_base, double p_cycle, double p_ahead, double p_up, int p_number);
	Vector3 clear_stair_shoe(int p_side, Vector3 p_ankle) const;
	Vector3 within_reach(int p_side, const Vector3 &p_target, double p_cycles) const;
	void plan_steps(int p_side, const Vector3 &p_first, double p_free_z, int p_number);
	bool styled() const { return style.on && mode == WALK_ORIGINAL; }
	double stride_wanted() const { return on_stairs() ? MIN(stride, PLAIN_STRIDE) : stride; }
	void settle(double p_delta);
	double foot_back() const { return styled() ? shown.foot_back * MIN(1.0, shown.foot_roll) * level : 0.0; }
	double step_ahead(double p_stride, bool p_swing, double p_t, double p_along) const;
	Vector3 rolled(int p_side, const Vector3 &p_ball, double p_pitch, double p_toes, double p_stride, bool p_swing, double p_t) const;
	Vector3 aimed(int p_side, double p_cycle, int p_number, double &r_free_z) const;
	double foot_x(int p_side, double p_share) const { return neutral[p_side].x * (styled() ? Math::lerp(1.0, shown.width, level * p_share) : 1.0); }
	static double landing_of(int p_side, int p_number) { return p_number - p_side * 0.5 + SWING; } // cycles
	double share_of(double p_landing) const { return CLAMP(pace.share(p_landing + WalkPace::HALF_STAND), 0.0, 1.0); } // of the full speed, half way through its stand
	Vector3 place(int p_side, int p_number) const; // of a step on flat ground, in the world: under the body half way through its stand
	void settle_pace(double p_delta);
	double styled_height(double p_phase) const; // m the hips are off those of the idle
	Vector3 roll_offset(int p_side, const Vector3 &p_ball, double p_pitch, double p_heel) const; // of the ankle, from the foot flat on the same place: over the ball, or 1 over the heel
	void plan_next();
	void plan_again();
	void update_source_plan();
	void seed_source_plan(double p_cycle);
	void complete_source_step(int p_side);
	void hold_source_feet(Skeleton3D *p_skeleton);
	void solve_source_leg(Skeleton3D *p_skeleton, int p_side, const Vector3 &p_target, double p_weight);
	void keep_pose(Skeleton3D *p_skeleton);

	// On the course (lab_walk_course_native.cpp):
	double clear_ankle_at(double p_phase, int p_side, double p_ankle_z) const;
	Vector3 root_moves(double p_cycles) const; // of the body, so many cycles from now
	Vector3 source_stand(int p_side, int p_which) const;
	Vector3 source_ankle(int p_side, double p_cycles, bool &r_stands) const;
	double sink_for(int p_side, const Vector3 &p_hip, const Vector3 &p_ankle) const; // m the hips must come down for the leg to get there
	void walk_clip_by_plan(Skeleton3D *p_skeleton);
	Vector3 made_stand(int p_side, int p_which) const;
	Vector3 made_ankle(int p_side, double p_cycles, bool &r_stands) const;
	Vector3 made_ankle_now(int p_side) const; // with the shoe up before the edges it goes over
	void sink_for_plants();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process_modification_with_delta(double p_delta) override;

	void reset_moving_state();
	void stand(); // still, from the start
	double advance(double p_cycles, double p_step, double p_delta); // of the step asked for, the cycles it goes on
	void replan() { plan_ready = false, plan_travel = -1.0, steps.reset(); } // (the ground changed)
	bool has_plant(int p_side) const { return legs[p_side].planted; }
	Vector3 plant(int p_side) const { return legs[p_side].plant; }
	Vector3 asked(int p_side) const { return legs[p_side].asked; } // (the plant, but for the roll of the foot)
	std::optional<Vector3> source_contact(int p_side) const { return legs[p_side].contact_valid ? std::optional<Vector3>(legs[p_side].contact) : std::nullopt; }
	const Vector3 &source_target(int p_side) const { return legs[p_side].contact; }
	const WalkStepPlan &plan() const { return steps; }
	double step_heading(const WalkStepPlan::Step &p_step) const { return pace.heading(landing_of(p_step.side, p_step.number) + WalkPace::HALF_STAND); } // radians
	double stair_height(double p_z) const; // of the tread under a world z
	double root_height(double p_z) const;
	Vector3 safe_ankle(Vector3 p_target) const;
	static double stair_top() { return STAIR_START - STAIR_STEPS * STAIR_DEPTH; }
	double travel() const { return 2.0 * (stride_now < 0.0 ? stride : stride_now) * amount_now / (1.0 - SWING); } // m a cycle of the gait that is made
};

} // namespace godot

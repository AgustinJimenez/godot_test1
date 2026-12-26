#pragma once

// The body of the procedural moves lab (lab_moves_native.h). Every movement, from standing to climbing, fills in the same list of figures (`MovePose`), so any of them goes over into any other
// (`MoveBlend`), and one place (`MoveRig`) puts them on the bones.
// The body's own space: x to its left, y up, z ahead. A pitch is + leaning ahead, a yaw + to the left, a roll + to its right, degrees; of a foot the pitch is + on its heel.

#include "lab_walk_style_native.h"

#include <array>

namespace godot {

enum MoveFigure {
	ROOT_X, ROOT_Y, ROOT_Z, ROOT_TURN, // the ground under him, in the world, and the way he looks: radians, + to the left of -Z
	PELVIS_X, PELVIS_Y, PELVIS_Z, PELVIS_YAW, PELVIS_PITCH, PELVIS_ROLL, // m off its place in the idle
	CHEST_YAW, CHEST_PITCH, CHEST_ROLL, HEAD_YAW, HEAD_PITCH, HEAD_ROLL,
	ARM_AHEAD, ARM_AHEAD_R, ARM_OUT, ARM_OUT_R, ELBOW, ELBOW_R, ARM_IN, ARM_IN_R, WRIST, WRIST_R, SHOULDER_UP, SHOULDER_UP_R, CURL, CURL_R, // (each arm figure: the left one, then the right)
	HAND_ON, HAND_ON_R, HAND_X, HAND_X_R, HAND_Y, HAND_Y_R, HAND_Z, HAND_Z_R, // 0..1 held to a place in the world, and the place of the wrist
	FOOT_X, FOOT_X_R, FOOT_Y, FOOT_Y_R, FOOT_Z, FOOT_Z_R, // the ankle, in the world
	FOOT_PITCH, FOOT_PITCH_R, FOOT_YAW, FOOT_YAW_R, TOES, TOES_R, KNEE_OUT, KNEE_OUT_R, // (the yaw from the body's)
	MOVE_FIGURES
};

struct MovePose {
	std::array<double, MOVE_FIGURES> at = {};
	double &operator[](int p_figure) { return at[p_figure]; }
	double operator[](int p_figure) const { return at[p_figure]; }
	Vector3 foot(int p_side) const { return Vector3(at[FOOT_X + p_side], at[FOOT_Y + p_side], at[FOOT_Z + p_side]); }
	Vector3 hand(int p_side) const { return Vector3(at[HAND_X + p_side], at[HAND_Y + p_side], at[HAND_Z + p_side]); }
	void set_foot(int p_side, const Vector3 &p_at);
	void set_hand(int p_side, const Vector3 &p_at);
	Transform3D body() const { return Transform3D(Basis(Vector3(0, 1, 0), Math_PI + at[ROOT_TURN]), Vector3(at[ROOT_X], at[ROOT_Y], at[ROOT_Z])); }
};

// From one movement into another with no jump and no corner: what is left of the difference dies away over the new one.
class MoveBlend {
	MovePose shown, raw, off, rate, way;
	double soon = 10.0;
	int fresh = 0;
	bool begun = false;

public:
	void reset() { begun = false; }
	void start(double p_seconds); // the next pose is of another movement
	void hold_foot(int p_side, double p_share = 0.0); // it stands: nothing of the difference may move it, or only that share of it
	const MovePose &go(const MovePose &p_pose, double p_delta);
	const MovePose &now() const { return shown; }
};

// A figure through its keys, with no corner at any of them.
struct MoveKey {
	double when, value;
};
double move_curve(const MoveKey *p_keys, int p_count, double p_at, double p_loop = 0.0); // (p_loop: its length, when it goes round)
template <int N>
double move_curve(const MoveKey (&p_keys)[N], double p_at) {
	return move_curve(p_keys, N, p_at);
}

// Goes to where it is asked with no jolt.
struct MoveFollow {
	double at = 0.0, rate = 0.0;
	void set(double p_at) { at = p_at, rate = 0.0; }
	double go(double p_to, double p_speed, double p_delta);
};

class MoveRig : public WalkStyleBody {
	struct Leg {
		int upper = -1, lower = -1, foot = -1, toe = -1;
		Vector3 ball, hip; // from the ankle to the ball of the foot; the joint from the hips bone, as he stands
		Basis level; // of a foot flat on the ground
		double thigh = 0.0, shin = 0.0;
	};
	Leg legs[2];
	Vector3 hips_at, back[4]; // (his back as he stands: from the hips from joint to joint up to under the neck)
	double upper_arm = 0.0, forearm = 0.0;

	void pose_arm(Skeleton3D *p_skeleton, const Transform3D &p_body, const MovePose &p_pose, int p_side, const Basis &p_chest);
	void pose_leg(Skeleton3D *p_skeleton, const Transform3D &p_body, const MovePose &p_pose, int p_side);

public:
	Vector3 neutral[2]; // the ankle of each foot as he stands, its shoe on the ground
	Vector3 shoulder[2]; // as he stands
	double short_by[2] = {}; // m a leg does not get to its place
	double hand_off[2] = {}; // m a held hand is off its place

	bool prepare(Skeleton3D *p_skeleton, const Vector3 (&p_neutral)[2], const Basis (&p_level)[2]); // in the pose he stands in
	double reach(int p_side) const { return legs[p_side].thigh + legs[p_side].shin; }
	double hips_height() const { return hips_at.y; }
	double arm() const { return upper_arm + forearm; }
	void within(MovePose &r_pose, int p_side, double p_share, double p_gives) const; // that foot no further from its hip than that share of the leg, softly over p_gives metres
	Vector3 shoulder_at(const MovePose &p_pose, int p_side) const; // in the body
	Vector3 hip(const MovePose &p_pose, int p_side) const; // the joint, in the body
	Vector3 rolled(int p_side, double p_yaw, double p_pitch, double p_heel) const; // what the ankle moves as the foot rolls: over its ball, or p_heel 1 over its heel
	void apply(Skeleton3D *p_skeleton, const MovePose &p_pose); // (the skeleton is at p_pose.body())
};

} // namespace godot

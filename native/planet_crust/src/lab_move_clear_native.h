#pragma once

// Arms that stay out of the trunk and the legs, by the outline of the clothed body itself: round every bone of the trunk and the legs, how far the mesh reaches each way. Points of the arm's own mesh that
// are inside, or nearly, turn the shoulder and the elbow until they are out. It keeps nothing from one frame to the next: a smooth movement stays smooth and the arm is never late.

#include "lab_walk_bank_native.h"

namespace godot {

class MoveBody {
	struct Influence {
		int bone;
		float weight;
		Vector3 at; // in the bone
	};
	struct Point {
		std::vector<Influence> influences;
		int part = 0; // of the body: the segment its bone is; of an arm: 0 the upper arm, 1 from the elbow on
	};
	struct Segment { // round the way from one joint to the next
		static constexpr int ROUND = 24, HIGH = 28;
		static constexpr double STEP = 0.025; // m
		int bone = -1;
		bool trunk = false;
		Vector3 axis, u, v, left, front; // in the bone
		double low = 0.0, high = 0.0; // m along it
		float reach[HIGH][ROUND] = {};
		double outline(double p_along, double p_angle) const; // m from its middle to the skin; radians from u to v
	};
	struct Arm {
		int upper = -1, lower = -1;
		std::vector<Point> points; // the whole mesh
		std::vector<int> few; // of them, to move it by
	};
	std::vector<Point> skin; // of the body
	std::vector<Point> whole; // every point there is, its part the bone that moves it most
	std::vector<Segment> segments;
	Arm arms[2];

	static Vector3 posed(const Point &p_point, const std::vector<Transform3D> &p_poses);
	void add_segment(const Skeleton3D *p_skeleton, const char *p_from, const char *p_to, bool p_trunk, double p_below, double p_above);
	double in_wall(const Vector3 &p_at, const Vector3 &p_shoulder, Vector3 &r_way) const; // the same of the walls, out by a side the shoulder is on; in the world
	double inside(const Vector3 &p_at, const std::vector<Transform3D> &p_back, int p_side, Vector3 *r_way, int *r_segment = nullptr) const; // m, less than 0 out of it, and the way out for an arm of that side; in the skeleton

public:
	std::vector<std::pair<Vector3, Vector3>> walls; // boxes the arms stay out of too, in the world: low and high
	double turned[2] = {}; // degrees each shoulder was turned by, the last time

	bool prepare(Node3D *p_character, const Skeleton3D *p_skeleton);
	void fit(const std::vector<Transform3D> &p_poses); // the outline as the mesh is in that pose
	double deepest(int p_side, const std::vector<Transform3D> &p_poses, String *r_where) const; // m of that arm inside the body
	double in_block(const std::vector<Transform3D> &p_poses, const Transform3D &p_at, const Vector3 &p_low, const Vector3 &p_high, int *r_bone) const; // m the deepest point of the whole mesh is in it
	double farthest(const std::vector<Transform3D> &p_poses, const Transform3D &p_at, const Vector3 &p_way, int p_bone, int p_other) const; // m along p_way of what those two bones move
	void keep_out(Skeleton3D *p_skeleton, int p_side, double p_amount, const Transform3D &p_at); // (p_at: where the skeleton is)
};

} // namespace godot

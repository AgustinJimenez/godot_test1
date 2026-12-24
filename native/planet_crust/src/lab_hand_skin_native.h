#pragma once

// The right hand's real skin for the hand grab lab: the body mesh's vertices weighted to the hand, skinned on the CPU from the skeleton's FINAL pose (kept when
// `skeleton_updated` comes, after the IK modifiers), and what is measured on it: the wrist's bend, the arm's angles, how much each finger's flesh is deformed.

#include "player_native.h"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/skin.hpp>

#include <map>
#include <set>
#include <vector>

namespace godot {

extern const char *const LAB_DIGITS[5]; // Thumb, Index, Middle, Ring, Pinky
bool lab_is_finger(const String &p_part); // one of the four (not the thumb, not the palm)
String lab_hand_part(const String &p_bone_name); // the digit a hand bone belongs to, or Palm

class LabHandSkin {
public:
	struct Influence {
		int bone;
		Transform3D bind;
		double weight;
	};
	struct Vertex {
		Vector3 rest; // in the mesh
		std::vector<Influence> influences;
		String part; // the digit of its heaviest bone, or Palm
	};
	struct Frame { // the hand's own directions in the world
		bool known = false;
		Vector3 normal, fingers; // out of the palm; the way the fingers point
		Vector3 across() const { return normal.cross(fingers).normalized(); }
	};

	std::vector<Vertex> vertices;

private:
	Player *player = nullptr;
	std::set<int> bones; // the right hand and everything under it
	std::map<int, Transform3D> pose; // the final pose of the hand's bones and the forearm
	struct Chain {
		std::vector<int> bones;
		std::vector<Vector3> bound; // where the mesh was bound
	};
	std::map<String, Chain> chains;
	std::map<String, std::vector<double>> extended; // the deformation's 1.0: every finger straight

	std::map<String, std::vector<double>> thicknesses();

public:
	bool ready() const { return !vertices.empty(); }
	void read(Player *p_player, const Ref<Mesh> &p_body, const Ref<Skin> &p_skin);
	void keep_pose();
	int bone(const String &p_role) const;
	int digit_bone(const String &p_digit, int p_joint) const { return bone("RightHand" + p_digit + String::num_int64(p_joint)); } // from 1
	bool posed(int p_bone) const { return pose.count(p_bone) > 0; }
	bool has_pose() const { return !pose.empty(); }
	const Transform3D &final_pose(int p_bone) const { return pose.at(p_bone); } // in the skeleton's space
	bool place(const Vertex &p_vertex, Vector3 &r_at) const; // where it is drawn, in the skeleton's space (false: moved by the arm, which is not followed)
	Frame frame() const;

	Vector2 wrist_bend() const; // deg: toward the palm (negative: back), and sideways; the forearm against the line from the wrist to the knuckles
	Vector4 arm_angles() const; // deg of the upper arm in the chest's own frame: behind the front, above the horizontal, out to the side, across the chest

	// How much each finger's flesh has changed from the extended hand: now / extended, per vertex, of its distance to the bone that moves it most.
	bool has_extended() const { return !extended.empty(); }
	void keep_extended() { extended = thicknesses(); }
	String deformation(); // a line: "ok" or "DEFORMED" (a finger with over 3 % of its vertices out of range, or one under half its thickness) and the numbers

	void print_radii() const; // the real thickness of the hand: for PlayerHandHoldIKModifier's FINGER_RADIUS and PALM_SKIN
};

} // namespace godot

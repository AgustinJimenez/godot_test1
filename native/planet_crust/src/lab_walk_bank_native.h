#pragma once

// What the procedural walk lab (lab_walk_native.h) knows of the clips and of the shoes: the poses of each source clip at 120 even phases, where and when its feet touch the ground, and how far the skinned shoe reaches
// below the ankle. The measured figures behind the constants are in docs/procedural_walk_experiment.md.

#include "lab_walk_body_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <array>
#include <functional>
#include <map>
#include <vector>

namespace godot {

enum WalkMode { WALK_ORIGINAL, WALK_UAL, WALK_AIM, WALK_SPRINT, WALK_CROUCH, WALK_STAIR_UP, WALK_STAIR_DOWN, WALK_MODES };
const char *walk_mode_name(int p_mode); // "" for the original
const char *walk_mode_label(int p_mode);
inline bool walk_is_flat(int p_mode) { return p_mode >= WALK_UAL && p_mode <= WALK_CROUCH; } // (played from its clip, its feet held where they land)
inline bool walk_is_stair(int p_mode) { return p_mode == WALK_STAIR_UP || p_mode == WALK_STAIR_DOWN; }
extern const char *const WALK_SIDES[2]; // Left, Right

using GroundHeight = std::function<double(double)>; // of a world z

// How far below its ankle the shoe reaches, by the millimetres ahead of it (+ is ahead in the skeleton): tells a low heel from a raised toe next to a riser.
using ShoeProfile = std::map<int, double>;

// The skinned shoes: their lowest point over the ground, vertex by vertex.
class WalkShoes {
	struct Bind {
		int bone, side;
		bool foot;
		Transform3D inverse_rest;
	};
	struct Influence {
		int bind;
		float weight;
	};
	struct Point {
		Vector3 at;
		int side;
		std::vector<Influence> influences;
	};
	struct Part {
		std::vector<Bind> binds;
		std::vector<Point> points;
	};
	std::vector<Part> parts;

public:
	int vertex_count = 0;
	Vector3 lowest[2]; // of the last sample, in the world
	ShoeProfile profile[2]; // the same, when the ankles were given

	void prepare(Node3D *p_character, const Skeleton3D *p_skeleton);
	std::array<double, 2> sample(const Skeleton3D *p_skeleton, const std::vector<Transform3D> &p_poses, const GroundHeight &p_ground = GroundHeight(), const Vector3 *p_ankles = nullptr);
};

PackedVector3Array walk_shown_vertices(const MeshInstance3D *p_mesh, int p_surface, PackedVector3Array p_vertices); // with the blend shapes that are on (the human's height, weight and muscle)
std::vector<Transform3D> walk_global_poses(const Skeleton3D *p_skeleton);
std::vector<Transform3D> walk_level_poses(const Skeleton3D *p_skeleton); // with both feet as flat as in the rest, the toes as they are

class WalkBank {
	struct Contact {
		double touchdown = 0.0, toe_off = 0.0; // phases, 0..1
		Vector3 touchdown_ankle, toe_off_ankle; // in the skeleton
	};
	struct Mode {
		Ref<Animation> clip;
		std::vector<std::vector<Transform3D>> poses;
		std::vector<std::array<Quaternion, 2>> feet;
		std::vector<std::array<Vector3, 2>> ankles, hips;
		std::vector<std::array<double, 2>> low, drop; // the shoe's lowest vertex; and how far that is under the ankle
		std::vector<std::array<ShoeProfile, 2>> profiles;
		std::vector<double> lift; // of the hips, for the shoes to clear the floor
		Contact contacts[2];
		double toe_reach = 0.0, heel_reach = 0.0; // m the shoe goes ahead of its ankle and behind it while it stands
		double travel = 0.0; // m a cycle, from how fast the planted feet go back
	};
	Mode modes[WALK_MODES];

	bool sample_clips(Node *p_parent, const WalkBody &p_body, int p_bones);
	void store_idle_shoe(AnimationPlayer *p_player, Skeleton3D *p_skeleton, WalkShoes &r_shoes);
	void store_reach(int p_mode);
	void store_contacts(Mode &r_mode, const std::vector<std::array<Vector3, 2>> &p_ankles) const;
	double stance_travel(const Mode &p_mode, const std::vector<std::array<Vector3, 2>> &p_ankles) const;
	double sole_height(int p_mode, double p_phase, int p_side) const;

public:
	static constexpr int SAMPLES = 120;

	bool build(Node *p_parent, const WalkBody &p_body, const Skeleton3D *p_target);
	Ref<Animation> clip(int p_mode) const { return modes[p_mode].clip; }
	const std::vector<std::vector<Transform3D>> &poses(int p_mode) const { return modes[p_mode].poses; }
	const ShoeProfile &profile(int p_mode, int p_sample, int p_side) const { return modes[p_mode].profiles[p_sample][p_side]; }
	double travel(int p_mode) const { return modes[p_mode].travel; }
	double toe_reach(int p_mode) const { return modes[p_mode].toe_reach; }
	double heel_reach(int p_mode) const { return modes[p_mode].heel_reach; }
	double touchdown_phase(int p_mode, int p_side) const { return modes[p_mode].contacts[p_side].touchdown; }
	Vector3 touchdown_ankle(int p_mode, int p_side) const { return modes[p_mode].contacts[p_side].touchdown_ankle; }
	double toe_off_phase(int p_mode, int p_side) const { return modes[p_mode].contacts[p_side].toe_off; }
	Vector3 toe_off_ankle(int p_mode, int p_side) const { return modes[p_mode].contacts[p_side].toe_off_ankle; }
	double contact_weight(int p_mode, int p_side, double p_cycle) const; // p_cycle: the phase as 0..1

	// At a phase in radians:
	std::vector<Transform3D> sample_pose(int p_mode, double p_phase) const;
	Vector3 ankle(int p_mode, double p_phase, int p_side) const; // in the skeleton
	Vector3 hip(int p_mode, double p_phase, int p_side) const;
	Basis foot_basis(int p_mode, double p_phase, int p_side) const;
	double shoe_low(int p_mode, double p_phase, int p_side) const;
	double shoe_drop(int p_mode, double p_phase, int p_side) const;
	double floor_clearance(int p_mode, double p_phase) const;
	double shoe_clearance_ankle(int p_mode, double p_phase, int p_side, double p_ankle_z, const GroundHeight &p_ground) const; // the lowest the ankle can be with no part of the shoe in the ground
};

// The way up, over a landing and down again, ahead of the character. It is only drawn: the three lanes, the feet's targets and the marks all take their heights from here.
class WalkCourse {
public:
	static constexpr int STEPS = 12;
	static constexpr double DEPTH = 0.35, HEIGHT = 0.18, TOP = 0.70, APPROACH = 3.0, RUN = STEPS * DEPTH; // m

	double start_z;

	explicit WalkCourse(double p_character_z) :
			start_z(p_character_z - APPROACH) {}
	double support_height(double p_z) const;
	double root_height(double p_z) const;
	Vector3 safe_ankle(Vector3 p_target, bool p_long_toe, double p_toe_reach, double p_heel_reach) const; // moved along its tread, for the shoe (as far as it reaches, or the figures of old if they are more) to clear both edges
	bool is_climbing(double p_z) const { return start_z - p_z >= 0.0 && start_z - p_z < RUN; }
	bool is_finished(double p_z) const { return start_z - p_z > RUN * 2.0 + TOP + 1.0; }
	void build(Node3D *p_stage) const;
};

void walk_step_box(Node3D *p_stage, double p_lane, double p_z, double p_depth, double p_height, const Color &p_color);
void walk_clear(Node *p_stage); // frees its children

} // namespace godot

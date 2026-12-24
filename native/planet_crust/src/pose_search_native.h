#pragma once

// Pose search ("motion matching") for the humanoid rig: a database of animation clips and a matcher that picks, every few frames, the frame of the database
// that best fits what the character is doing now (the pose of its feet, hands and hips and their speed) and where the player wants it to go (its path over
// the next 0.7 s and its heading). The idea is the one of Epic's PoseSearch plugin (a schema of channels: pose, velocity, trajectory; normalised per group
// and weighted; a bias for the frame already playing; a search interval; a blend when it jumps), written here from the idea, not from its code.
//
//   PoseSearchDatabase  : setup(skeleton, roles), add_clip(name, animation, loop, tags, cost_bias), build(); search(...) is a brute-force scan of the
//                         feature rows (a few thousand rows of ~40 floats: well under a millisecond), predict_trajectory(...) the spring-based path of a stick input.
//   MotionMatcher       : the player. update(delta, desired) advances the playing clip, searches on its interval, jumps (with a blend) when a frame is clearly
//                         better than the one playing, and returns the root motion of the frame. apply_pose(skeleton) writes the (blended) pose, without the clip's
//                         own travel and turn, because the game moves the body with the returned root motion.
// Defaults are the tuned ones: search every 0.1 s, a 0.2 s blend, a jump needs 40 % less cost than the frame playing.
// Features are in the character's frame (root = the hips' ground point, heading from the line of the two thighs: forward = left x up).

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <vector>

namespace godot {

class PoseSearchDatabase : public RefCounted {
	GDCLASS(PoseSearchDatabase, RefCounted)

public:
	static constexpr int BODIES = 4; // left foot, right foot, left hand, right hand
	static constexpr int FUTURE = 4; // trajectory samples ahead
	static constexpr int POSE_POS = BODIES * 3 + 1; // positions in the character frame (+ the hips' height)
	static constexpr int POSE_VEL = BODIES * 3 + 1;
	static constexpr int TRAJ_VEL = 2;
	static constexpr int TRAJ_POS = (FUTURE + 1) * 2; // one sample behind, FUTURE ahead
	static constexpr int TRAJ_DIR = FUTURE * 2;
	static constexpr int DIMS = POSE_POS + POSE_VEL + TRAJ_VEL + TRAJ_POS + TRAJ_DIR;
	static constexpr double PAST_TIME = -0.3;
	static constexpr double FUTURE_TIME[FUTURE] = { 0.2, 0.4, 0.7, 1.1 };

	struct Clip {
		String name;
		Ref<Animation> animation;
		bool loop = false;
		double fps = 30.0;
		int frames = 0;
		int first_row = 0;
		double cost_bias = 0.0;
		PackedStringArray tags;
		std::vector<Vector2> root; // the hips' ground point, per frame (skeleton space)
		std::vector<double> yaw; // heading per frame, unwrapped
	};

	struct Group {
		int begin, count;
		double weight;
		double scale = 1.0; // normalisation: the group's own standard deviation
	};

private:
	struct BoneTrack {
		int position = -1, rotation = -1;
	};

	bool ready = false;
	bool built = false;
	int bone_count = 0;
	std::vector<String> bone_names;
	std::vector<int> bone_parent;
	std::vector<Transform3D> bone_rest;
	int hips = -1, up_leg[2] = { -1, -1 }, body[BODIES] = { -1, -1, -1, -1 };
	std::vector<Clip> clips;
	std::vector<float> rows; // frames x DIMS
	std::vector<int> row_clip;
	std::vector<int> row_frame;
	std::vector<char> row_valid; // not the last frames of a clip that does not loop
	// weights tuned on the lab's scenarios (tests/manual/animation/pose_search_lab.tscn): the trajectory leads (the stick), the pose only keeps the jump continuous
	Group groups[5] = { { 0, POSE_POS, 0.4 }, { POSE_POS, POSE_VEL, 0.6 }, { POSE_POS + POSE_VEL, TRAJ_VEL, 2.0 }, { POSE_POS + POSE_VEL + TRAJ_VEL, TRAJ_POS, 8.0 }, { POSE_POS + POSE_VEL + TRAJ_VEL + TRAJ_POS, TRAJ_DIR, 1.2 } };

	void track_indices(const Ref<Animation> &p_anim, std::vector<BoneTrack> &r_tracks) const;
	void sample_local(const Ref<Animation> &p_anim, const std::vector<BoneTrack> &p_tracks, double p_time, std::vector<Transform3D> &r_local) const;
	void forward_kinematics(const std::vector<Transform3D> &p_local, std::vector<Transform3D> &r_global) const;
	void extract_clip(Clip &r_clip, std::vector<Vector3> &r_positions, std::vector<Vector3> &r_thighs);
	int row_of(int p_clip, double p_time) const;

protected:
	static void _bind_methods();

public:
	const std::vector<Clip> &get_clips() const { return clips; }
	const Clip &clip(int p_index) const { return clips[p_index]; }
	int find_clip(const String &p_name) const;
	bool is_built() const { return built; }
	// true when the clip carries one of the tags (or no tags are asked for)
	bool clip_allowed(int p_clip, const PackedStringArray &p_tags) const;
	int bone_index_count() const { return bone_count; }
	const std::vector<float> &feature_rows() const { return rows; }

	// the character frame of a clip at a time: root point and heading (interpolated)
	Vector2 root_at(int p_clip, double p_time) const;
	double yaw_at(int p_clip, double p_time) const;

	Error setup(Skeleton3D *p_skeleton, const Dictionary &p_roles);
	int add_clip(const String &p_name, const Ref<Animation> &p_animation, bool p_loop, const PackedStringArray &p_tags, double p_cost_bias);
	void build();
	void set_group_weight(const String &p_group, double p_weight);
	double get_group_weight(const String &p_group) const;
	int get_clip_count() const { return (int)clips.size(); }
	String get_clip_name(int p_index) const { return p_index >= 0 && p_index < (int)clips.size() ? clips[p_index].name : String(); }
	double get_clip_length(int p_index) const { return p_index >= 0 && p_index < (int)clips.size() ? clips[p_index].animation->get_length() : 0.0; }
	bool get_clip_loops(int p_index) const { return p_index >= 0 && p_index < (int)clips.size() ? clips[p_index].loop : false; }
	int get_row_count() const { return (int)row_clip.size(); }

	// The query's trajectory (in the character's frame), from a stick: current and wanted world velocity (x, z), current and wanted heading (rad about Y),
	// half-lives of the two springs. Returns {vel: Vector2, past: Vector2, pos: PackedVector2Array(FUTURE), dir: PackedVector2Array(FUTURE)}.
	Dictionary predict_trajectory(const Vector2 &p_velocity, const Vector2 &p_wanted_velocity, double p_yaw, double p_wanted_yaw, double p_velocity_halflife, double p_yaw_halflife) const;

	// Best frame for `desired` (a predict_trajectory result) given the frame playing (p_clip < 0: none yet). tags: only clips with one of them (empty: all).
	// Returns {clip, time, cost, cost_pose, cost_traj, continuing_cost, row} or an empty dictionary.
	Dictionary search(int p_clip, double p_time, const Dictionary &p_desired, const PackedStringArray &p_tags, double p_exclude_same_clip_seconds) const;
	// The features of a clip frame, in order of the groups: for tests and tuning.
	PackedFloat32Array get_features(int p_clip, double p_time) const;
	Dictionary get_stats() const;

	// Pose of a clip at a time with its travel and turn removed (the character's frame), written for MotionMatcher.
	void sample_pose_local(int p_clip, double p_time, std::vector<Transform3D> &r_local) const;
	int hips_bone() const { return hips; }
	const std::vector<Transform3D> &rests() const { return bone_rest; }
	const std::vector<int> &parents() const { return bone_parent; }
	const std::vector<String> &names() const { return bone_names; }
};

class MotionMatcher : public RefCounted {
	GDCLASS(MotionMatcher, RefCounted)

	Ref<PoseSearchDatabase> database;
	int clip = -1;
	double time = 0.0;
	int prev_clip = -1;
	double prev_time = 0.0;
	double blend = 0.0; // weight of the previous pose, falls to 0 over blend_time
	double since_search = 1e9;
	double search_interval = 0.1;
	double blend_time = 0.2;
	double switch_margin = 0.4; // a candidate must be this much (as a fraction of the playing frame's cost) cheaper to take over
	double continue_bias = 0.15; // absolute cost the playing frame is credited
	double same_clip_exclusion = 0.25; // seconds around the playing time that are not candidates
	PackedStringArray tags;
	double last_cost = 0.0;
	bool last_switched = false;
	String last_clip_name;
	int switches = 0;
	std::vector<Transform3D> pose_a, pose_b;

protected:
	static void _bind_methods();

public:
	void set_database(const Ref<PoseSearchDatabase> &p_db) { database = p_db; clip = -1; prev_clip = -1; }
	Ref<PoseSearchDatabase> get_database() const { return database; }
	void set_search_interval(double p_value) { search_interval = p_value; }
	double get_search_interval() const { return search_interval; }
	void set_blend_time(double p_value) { blend_time = p_value; }
	double get_blend_time() const { return blend_time; }
	void set_switch_margin(double p_value) { switch_margin = p_value; }
	double get_switch_margin() const { return switch_margin; }
	void set_continue_bias(double p_value) { continue_bias = p_value; }
	double get_continue_bias() const { return continue_bias; }
	void set_same_clip_exclusion(double p_value) { same_clip_exclusion = p_value; }
	double get_same_clip_exclusion() const { return same_clip_exclusion; }
	void set_tags(const PackedStringArray &p_tags) { tags = p_tags; since_search = 1e9; }
	PackedStringArray get_tags() const { return tags; }
	int get_switch_count() const { return switches; }
	String get_clip_name() const { return last_clip_name; }
	double get_time() const { return time; }
	double get_cost() const { return last_cost; }

	void start(const String &p_clip, double p_time);
	// Advances by `delta` with the player's wish (a predict_trajectory result). Returns {clip, time, switched, cost, root: Vector2 (character frame, metres), yaw: radians}.
	Dictionary update(double p_delta, const Dictionary &p_desired);
	// Writes the playing pose (blended with the one it jumped from) into the skeleton, in the character's frame; weight < 1 mixes it with the pose the skeleton has.
	void apply_pose(Skeleton3D *p_skeleton, double p_weight = 1.0, const PackedInt32Array &p_only_bones = PackedInt32Array());
};

} // namespace godot

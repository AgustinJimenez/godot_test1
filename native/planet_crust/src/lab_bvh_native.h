#pragma once

// The ledge labs' animation helpers (tests/manual/ledge_anim and climb): a BVH reader, a retargeter that matches where each bone points, and the bake of
// the reverse-engineered game's ledge clips into the climb's hang, grab and pull-up. Those clips are read from GALS_DIR, which is not in the repository.

#include "player_native.h"

#include <godot_cpp/classes/animation.hpp>

#include <map>
#include <vector>

namespace godot {

constexpr const char *GALS_DIR = "D:/RE/game_locomotion/anims/bvh_trav_ledge/";

// A BVH file. Every joint has six channels (Xposition Yposition Zposition Zrotation Xrotation Yrotation), Y up, metres, degrees.
struct BvhClip {
	PackedStringArray names;
	std::vector<int> parents;
	std::vector<Vector3> offsets;
	double frame_time = 1.0 / 30.0;
	std::vector<PackedFloat64Array> frames; // six floats per joint, per frame
	String title;

	bool load(const String &p_path); // false: no such file
	int joint(const String &p_name) const { return names.find(p_name); }
	double duration() const { return frame_time * MAX((int)frames.size() - 1, 1); }
	double last_time() const { return ((double)frames.size() - 1.0) * frame_time; }
	std::vector<Transform3D> pose(double p_time, bool p_loop = true) const; // the model-space transform of every joint (frames are blended)
};

// Poses a humanoid Skeleton3D from a BVH pose by matching where each bone points (its own origin to its child's), so the BVH's own rest pose (bones along
// +Z) does not have to match the skeleton's. Twist about a bone is not carried (the rest roll is kept) unless `carry_twist`; the hips carry the position
// and a frame from the spine and the two thighs. The role map is the player's humanoid map: role (Hips, LeftArm, ...) -> bone name on the skeleton.
class BvhRetarget {
	struct Drive {
		String joint; // the source joint
		int child = -1; // the bone it points to (-1: it follows its parent's direction)
		String child_joint;
	};

	std::map<String, int> bone_of; // role -> bone index
	std::map<int, Drive> drives; // bone index -> what turns it
	std::map<int, Basis> calib_target; // bone -> its global basis in the calibration pose
	std::map<int, Basis> calib_source; // bone -> the clip joint's global basis in it
	Basis calib_yaw;

	Vector3 rest(const char *p_role) const;
	Vector3 point(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const String &p_joint) const;
	Basis twisted(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const Drive &p_drive, int p_bone, const Vector3 &p_wanted,
			const Vector3 &p_rest_dir, const Basis &p_rest_basis) const;
	Basis hips_basis(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const Basis &p_rest) const;

public:
	Skeleton3D *skeleton = nullptr;
	Dictionary role_map;
	Basis yaw; // source world -> the skeleton's world (turns the clip to face where the player faces)
	double scale = 1.0;
	Vector3 origin; // the source model-space point placed on the skeleton's origin
	double tilt = 0.0; // radians the body swings back (feet away from where it faces) about `pivot`
	Vector3 pivot; // world-aligned, relative to `origin`: where the hands are (they stay put)
	bool carry_twist = false; // also turn each bone about its own axis the way the clip's joint does
	double wall_top = INFINITY; // below this height above the origin a wall stands at the origin, facing back: the legs stay out of it
	double wall_margin = 0.1; // m a joint keeps clear of the wall (the limbs have thickness)

	BvhRetarget() = default;
	BvhRetarget(Skeleton3D *p_skeleton, const Dictionary &p_role_map);

	bool has_roles() const;
	Vector3 target_forward() const; // where the skeleton's own feet point, flat, in world space: the way the player faces
	double fit_scale(const BvhClip &p_clip) const; // the skeleton's rest leg length over the source's
	Vector3 to_skeleton(const Vector3 &p_point, const String &p_joint = String()) const; // the skeleton-space point of a source point
	Basis facing_yaw(const BvhClip &p_clip, double p_time) const; // the turn that makes the clip's body face where the skeleton faces
	void apply(const BvhClip &p_clip, double p_time, bool p_loop = true);
	// Poses the skeleton to the clip at that time (a standing pose like the player's own) and remembers it: from then on `carry_twist` poses turn each bone
	// from that pose by how far the clip's joint has turned since, so the roll of the arms and legs comes with the clip (its rest pose is nothing like the
	// skeleton's, so its joint angles can only be read against a pose that is known to match).
	void calibrate(const BvhClip &p_clip, double p_time);
};

// Bakes a ledge BVH clip into an Animation on the retarget's skeleton (a rotation track per bone, the hips' position), so the climb plays it like any other.
// The clip is turned to face where the skeleton faces and moved so the anchor frame has the wrists `wrist_height` above the skeleton's origin.
struct BvhBake {
	String track_prefix; // the skeleton's path as the animation player sees it ("Skeleton3D" in "Skeleton3D:Hips")
	double wrist_height = 1.7;
	double wall_height = 1.7;
	int anchor = 0; // the frame lined up with the wrists: 0 the first, 1 the last
	bool looping = false;
	double hands_in = 0.0; // m the wrists are past the capsule toward the wall
	double tilt_from = 0.0; // radians the body swings away from the wall at the clip's start ...
	double tilt_to = 0.0; // ... and after `tilt_span` (a fraction of the clip)
	double tilt_span = 1.0;
	Ref<Animation> settle_to; // a clip (baked the same way) whose first pose this one eases into at its end, or out of at its start (anchor 0)

	Ref<Animation> bake(const String &p_file, BvhRetarget &p_retarget) const; // null: no such file
};

// How the climb takes one of its three clips from the game's files.
struct GalsClip {
	const char *file;
	int anchor;
	double tilt_from, tilt_to, tilt_span;
};
constexpr double GALS_WRIST = 1.7; // m the wrists are above the capsule's feet in the hang
double gals_hands_in(); // BvhBake::hands_in of those clips
const GalsClip *gals_clip(const String &p_file); // null: the climb does not use that file

// Swaps the climb's hang, grab and pull-up clips for the reverse-engineered game's (`p_on`), or the Mixamo ones back. Whether the swap happened.
bool gals_apply_ledge_clips(Player *p_player, bool p_on);

// Prints about the baked climb clips and the BVH files, for reading their axes: the chest bones' facing every twelfth of each climb clip, the way each file
// faces (legs, shoulders, wrists, feet), the skeleton's rest pose, and whether a clip's left is on the left.
void gals_dump_chest(Player *p_player);
void gals_dump_facing(Player *p_player);
void gals_dump_rest(Player *p_player);
void gals_dump_handedness(Player *p_player);

} // namespace godot

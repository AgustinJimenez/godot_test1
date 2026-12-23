#pragma once

// More player satellites in native code (they were GDScript): PlayerLookPoseModifier (the head and torso bend of the look, and the cache of the final pose),
// PlayerGetUpModifier (the get-up after a stun) and PlayerTempWalk (the Mixamo / ALS walk clips loaded and retargeted at start-up).

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace godot {

class PlayerBody;

class PlayerLookPoseModifier : public SkeletonModifier3D {
	GDCLASS(PlayerLookPoseModifier, SkeletonModifier3D)

	uint64_t _body_id = 0;
	Dictionary adjusted_global_poses; // bone index -> Transform3D

	PlayerBody *_body() const;
	void _apply_stair_balance(Skeleton3D *p_skeleton);
	void _bend_torso(Skeleton3D *p_skeleton, double p_pitch, double p_yaw, double p_loco_yaw);
	void _bend_head(Skeleton3D *p_skeleton, double p_pitch, double p_yaw);
	void _cache_adjusted_poses(Skeleton3D *p_skeleton);

protected:
	static void _bind_methods();

public:
	void set_player_body(Object *p_body);
	Object *get_player_body() const;
	Dictionary get_adjusted_global_poses() const { return adjusted_global_poses; }
	void set_adjusted_global_poses(const Dictionary &p_value) { adjusted_global_poses = p_value; }
	// The look the head is really drawn with (pitch, yaw): what the bones are bent by. The camera rides the head bone and turns on the spot by whatever of the look the neck cannot do.
	static Vector2 applied_look(PlayerBody *p_body);
	Transform3D get_adjusted_global_pose(int p_bone_idx) const;
	void _process_modification_with_delta(double p_delta) override;
};

class PlayerGetUpModifier : public SkeletonModifier3D {
	GDCLASS(PlayerGetUpModifier, SkeletonModifier3D)

	static constexpr double DURATION = 1.5;
	static constexpr double WAYPOINT_AT = 0.5; // the share of the time at which the body is in the crouch
	static constexpr double FLOOR_CLEARANCE = 0.01; // m: the lowest joint is kept at least this far above the floor
	static constexpr double LEAD_IN = 0.3; // s: the lying pose into the clip's first frame
	static constexpr double LEAD_OUT = 0.5; // s: the clip's last frame into the animation

	Dictionary _locals; // bone index -> Transform3D: the pose at the start, local to the parent bone
	Dictionary _shown; // bone index -> Transform3D: the pose it last drew, local
	Dictionary _before; // bone index -> Transform3D: the skeleton's own pose before a cancel wrote over it
	void _remember(Skeleton3D *p_skeleton);
	Dictionary _crouch; // bone index -> Quaternion: the crouch pose's rotations (local)
	double _time = 1.0;
	Ref<Animation> _clip;
	Dictionary _clip_rotation; // bone index -> track index
	Dictionary _clip_position;
	double _elapsed = 0.0;

	void _play_clip(Skeleton3D *p_skeleton, double p_delta);
	void _finish();
	void _clamp_to_floor(Skeleton3D *p_skeleton);

protected:
	static void _bind_methods();

public:
	// The waypoint pose: the first frame of `p_animation` (rotation tracks named after the skeleton's bones).
	void set_waypoint(Skeleton3D *p_skeleton, const Ref<Animation> &p_animation);
	void begin(const Dictionary &p_locals, const Ref<Animation> &p_clip = Ref<Animation>());
	// Stops the get-up where it is: the pose it last drew becomes the skeleton's pose (a modifier's output is otherwise undone after drawing).
	void cancel();
	// Puts back what cancel() wrote over: no animation moves the root bone, so it would keep the get-up's value for good.
	void restore();
	void _process_modification_with_delta(double p_delta) override;
};

// The walk set the player plays: the Action Pack's Mixamo walking as `unarmed_walk` and the ALS N_Walk_LF / RF as the A / D sideways walks, both retargeted at start-up onto
// whatever character the player wears. The speed reference, the body-turn rules and the clip edits are in PlayerTempWalkNative.
class PlayerTempWalk : public RefCounted {
	GDCLASS(PlayerTempWalk, RefCounted)

	static bool use_in_headless;
	static bool _skip_headless();
	static Ref<Animation> _mixamo(const Ref<AnimationLibrary> &p_library, PlayerBody *p_body);

protected:
	static void _bind_methods();

public:
	// A headless check can ask for the Mixamo walk (the comparison scene's --temp-walk); it keeps the real UAL walk otherwise.
	static void set_use_in_headless(bool p_value) { use_in_headless = p_value; }
	static bool get_use_in_headless() { return use_in_headless; }
	// Replaces `unarmed_walk` with the Mixamo walk and records its speed and length for the native reference.
	static void apply(const Ref<AnimationLibrary> &p_library, Object *p_body);
	// Called after the Action Pack strafe clips are built (they would overwrite these). Headless checks keep the old strafes, like the forward walk.
	static void apply_side(const Ref<AnimationLibrary> &p_library, Object *p_body);
	// The ALS file has one clip; its bone names differ from the map's (`head`, not `Head`).
	static Ref<Animation> _als(Object *p_body, const String &p_path);
};

} // namespace godot

#pragma once

// What the clip viewer (lab_clip_viewer_native.h) lays over a clip: small skeleton modifiers for an idle and a walk (head sway, arm swing, a look over the shoulder, a walk's
// swing and glances, slow drifts for a looping gait), the breaths of an idle, the raw source skeleton, and the hands put on the knees by Godot's own two-bone IK.
// All of it is for looking at clips; the game has its own (PlayerIdleVariation, FootIKV2Modifier).

#include "idle_variation_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/primitive_mesh.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>

#include <vector>

namespace godot {

int clip_bone(const Skeleton3D *p_skeleton, const Dictionary &p_roles, const String &p_role); // the bone a humanoid role is on, or -1

// A slow sway of the neck. The viewer owns the clock, so a new breath, a pause or an extra pose never restarts it.
class ClipHeadSway : public SkeletonModifier3D {
	GDCLASS(ClipHeadSway, SkeletonModifier3D)

	int bone = -1;
	double time = 0.0;
	Vector3 degrees;

protected:
	static void _bind_methods() {}

public:
	void setup(const Dictionary &p_roles);
	void sample(double p_delta, double p_amplitude);
	void _process_modification_with_delta(double p_delta) override;
	String readout() const;
};

// An idle's arms, turned about the line of the shoulders: the hands go forward and back and are not pulled in toward the thighs.
class ClipArmSwing : public SkeletonModifier3D {
	GDCLASS(ClipArmSwing, SkeletonModifier3D)

	int arms[2] = { -1, -1 };
	int forearms[2] = { -1, -1 };
	Vector3 axis;
	double time = 0.0;
	double degrees[2] = {};
	double elbows[2] = {};

protected:
	static void _bind_methods() {}

public:
	void setup(const Dictionary &p_roles);
	void sample(double p_delta, double p_amplitude);
	void _process_modification_with_delta(double p_delta) override;
	String readout() const;
};

// A look over the shoulder on top of an idle: only the headings of the recorded turn are used, so the idle keeps its footing, its breathing and its arms.
class ClipShoulderLook : public SkeletonModifier3D {
	GDCLASS(ClipShoulderLook, SkeletonModifier3D)

	double elapsed = 0.0;
	double fps = 30.0;
	PackedVector2Array angles; // per source frame: the torso's heading, the head's
	Vector2 turn;
	std::vector<int> bones;

protected:
	static void _bind_methods() {}

public:
	bool playing = false;

	void setup(const Dictionary &p_roles);
	void start();
	void stop();
	void sample(double p_delta, double p_strength);
	void _process_modification_with_delta(double p_delta) override;
	String readout() const;
};

// Additions to the two walks in place: the animated feet drive the opposite shoulder and arm, whichever foot the clip starts on, and now and then the head looks aside.
class ClipWalkLayer : public SkeletonModifier3D {
	GDCLASS(ClipWalkLayer, SkeletonModifier3D)

	enum { LEFT_FOOT, RIGHT_FOOT, LEFT_ARM, RIGHT_ARM, SPINE, NECK, BONES };
	int bones[BONES] = {};
	Dictionary settings; // the panel's values (shared with it)
	Ref<RandomNumberGenerator> rng;
	Vector3 left, forward;
	double swing = 0.0, target = 0.0, change_in = 0.0;
	double next = 0.0, elapsed = 0.0, angle = 0.0, stride = 0.0;
	int direction = 1;

	double setting(const char *p_key) const { return settings[p_key]; }
	double arm_angle() const;

protected:
	static void _bind_methods() {}

public:
	static bool covers(const String &p_clip);

	void setup(const Dictionary &p_roles, const Dictionary &p_settings);
	void reset();
	void glance();
	void sample(double p_delta, const String &p_edited = String());
	void _process_modification_with_delta(double p_delta) override;
	String readout() const;
};

// Variation for a looping gait: the head, the chest and the arms drift slowly, each with periods of its own that have nothing to do with the clip's length, so the loop is never seen to repeat.
class ClipGaitDrift : public SkeletonModifier3D {
	GDCLASS(ClipGaitDrift, SkeletonModifier3D)

	struct Bone {
		int bone;
		Vector3 limits; // degrees of pitch, yaw and roll at amount 1
		double periods[9], phases[9]; // three drifts for each of them
	};
	std::vector<Bone> bones;
	double time = 0.0;

protected:
	static void _bind_methods() {}

public:
	double amount = 1.0;

	void setup(const Dictionary &p_roles);
	void _process_modification_with_delta(double p_delta) override;
};

// The breaths of an idle: each clip holds one, and the next one (deep, a head turn, a sway) is chosen when it ends.
class ClipIdlePreview {
	Ref<IdleVariationNative> variation;
	String base;
	double last_time = 0.0;
	double duration = 0.0;

	double setting(const char *p_key) const { return settings[p_key]; }
	void bake(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_roles, const String &p_edited);
	void replace(const Ref<AnimationLibrary> &p_library, const String &p_suffix, const Ref<Animation> &p_clip);

public:
	Dictionary settings; // the panel's values (shared with it)

	static bool covers(const String &p_clip);

	void prepare(const Ref<AnimationLibrary> &p_library, const String &p_clip, Skeleton3D *p_skeleton, const Dictionary &p_roles);
	double tune(const String &p_edited, AnimationPlayer *p_player, Skeleton3D *p_skeleton, const Dictionary &p_roles); // shows an edit where the breath is now; gives its length
	double update(AnimationPlayer *p_player); // the new breath's length when one starts, else 0
	String readout(AnimationPlayer *p_player) const;
};

// The recorded joints where they were recorded: no target rig, no contact correction, no hands, no catalog edits.
class ClipRawSkeleton : public Node3D {
	GDCLASS(ClipRawSkeleton, Node3D)

	std::vector<MeshInstance3D *> links, joints;

	void build_markers();
	MeshInstance3D *marker(const Ref<PrimitiveMesh> &p_shape, const Color &p_color);

protected:
	static void _bind_methods() {}

public:
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;

	ClipRawSkeleton();
	void _ready() override;
	void load_source(const String &p_path);
	void update_pose(double p_delta);
};

// After the hands' IK: each hand lies on its thigh, the palm down on it and the fingers along it, drooping a little over the knee.
class ClipHandOrient : public SkeletonModifier3D {
	GDCLASS(ClipHandOrient, SkeletonModifier3D)

	int hands[2] = { -1, -1 }, knees[2] = { -1, -1 }, hips[2] = { -1, -1 };
	Basis local[2]; // fingers, palm and their cross, in the hand's own frame

protected:
	static void _bind_methods() {}

public:
	void setup(Skeleton3D *p_skeleton, const int p_hands[2], const int p_fingers[2], const int p_knees[2], const int p_hips[2]);
	void _process_modification_with_delta(double p_delta) override;
};

// The crouch with the forearms on the knees: the clip says roughly where the arms go, and Godot's TwoBoneIK3D puts each hand where the reference has it, over the knee or on the thigh.
// On only while the clip it was made for plays. `-- hand-report` prints how far the hands are from the legs.
class ClipHandIk : public Node {
	GDCLASS(ClipHandIk, Node)

	enum { ARM, FOREARM, HAND, THIGH, SHIN, FOOT, PARTS };
	int bones[2][PARTS];
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	String clip;
	SkeletonModifier3D *ik = nullptr;
	ClipHandOrient *orient = nullptr;
	Node3D *targets[2] = {};
	Node3D *poles[2] = {};
	uint64_t reported = 0;

	Vector3 at(int p_side, int p_part) const { return skeleton->get_bone_global_pose(bones[p_side][p_part]).origin; }
	double leg_length(int p_side) const;
	Vector3 clear_of_legs(Vector3 p_point) const;
	void report();

protected:
	static void _bind_methods() {}

public:
	void setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const String &p_clip);
	void _process(double p_delta) override;
};

// What the foot IK asks of a PlayerBody and nothing more, so the viewer can put it on its own character: the names of the bones, the character and the animation player.
class ClipBodyStub : public Node3D {
	GDCLASS(ClipBodyStub, Node3D)

protected:
	static void _bind_methods();

public:
	Node3D *character = nullptr;
	AnimationPlayer *anim_player = nullptr;
	Dictionary humanoid_map;

	Node3D *get_character() const { return character; }
	AnimationPlayer *get_anim_player() const { return anim_player; }
	StringName resolve_bone_name(const StringName &p_role) const { return humanoid_map.get(String(p_role), p_role); }
};

} // namespace godot

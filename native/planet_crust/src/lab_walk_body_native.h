#pragma once

// The body the procedural walk lab (lab_walk_native.h) walks with: the parametric human of the general playground. Every body of the lab (the one that walks, the
// source beside it, the hidden ones that are measured) is made here, so a clip always meets the skeleton it was fitted to.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

extern const char *const WALK_IDLE; // the name of the still idle in the AnimationPlayer of every body

int walk_bone(const Skeleton3D *p_skeleton, const String &p_name); // by its role ("LeftFoot"), whatever the prefix of the rig
String walk_bone_name(const Skeleton3D *p_skeleton, int p_bone); // the same way back

class WalkBody {
	Dictionary look; // (CharacterStore)
	mutable Ref<Animation> idle;

	void add_idle(Node3D *p_body) const;

public:
	// As LabGeneralPlayground::use_parametric_human: the saved human (the profile's, else the first one, else the default male). A check takes the default male, the same on every
	// machine: its limits are his. --saved-character: a check with the saved one.
	void choose(const Node *p_node);
	Node3D *make(bool p_dressed) const; // p_dressed: with its hair and moving clothes, for the one that is looked at
	Ref<Animation> from_ual(const String &p_clip, Skeleton3D *p_target) const;
	Ref<Animation> stair_clip(bool p_up, Skeleton3D *p_target) const; // without the climb: the lab gives the height
	Ref<Animation> aim_walk(Skeleton3D *p_target) const;
};

} // namespace godot

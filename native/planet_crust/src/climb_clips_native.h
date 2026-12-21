#pragma once

// The hang clips (Mixamo FBX retargeted at start-up onto the player's skeleton): climb_hang_idle,
// climb_hang_grab, climb_up (and climb_down, its reverse), climb_stand_grab. The travel of the
// hips track is moved out of the pose into path() (the capsule follows it).
// Native port of actors/player/climb/climb_clips.gd; the retargeting itself still calls the
// GDScript-only HumanoidRetargeter / UniversalAnimationPools through their scripts.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class ClimbClips : public RefCounted {
	GDCLASS(ClimbClips, RefCounted)

protected:
	static void _bind_methods();

public:
	static StringName idle() { return StringName("climb_hang_idle"); }
	static StringName grab() { return StringName("climb_hang_grab"); }
	static StringName up() { return StringName("climb_up"); }
	static StringName down() { return StringName("climb_down"); }
	static StringName braced() { return StringName("climb_stand_grab"); }
	static String dir() { return "res://assets/models/imported_animations/"; }

	static bool add_to(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_map,
			const Vector3 &p_stand_hips, Node3D *p_owner, const Dictionary &p_overrides = Dictionary());
	static Ref<Animation> reversed(const Ref<Animation> &p_anim);
	static Ref<Animation> retarget(const String &p_path, Skeleton3D *p_skeleton, const Dictionary &p_map, bool p_looping);
	static int hips_track(const Ref<Animation> &p_anim);
	static Vector3 path(const StringName &p_clip, double p_time);
	static double length(const StringName &p_clip);
};

} // namespace godot

#pragma once

// PlayerSlopeClips in native code (it was GDScript): the uphill / downhill walk cycles for ramps, built from the DG sample's PSA walks (task 095; game-derived, NOT
// redistributable). tools/dg_slope/psa_joints.py turns a PSA into joint positions per frame (right-handed Y-up, x = left, z = forward); this retargets by DIRECTION, so no source
// rest pose is needed: every bone is swung from its rest direction onto the direction its source segment points, the pelvis from the source pelvis frame, and the hips follow the
// source height scaled by the leg length.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class PlayerBody;

class PlayerSlopeClips : public RefCounted {
	GDCLASS(PlayerSlopeClips, RefCounted)

protected:
	static void _bind_methods();

public:
	static Array angles(); // the grades (deg) a clip is built for
	static void add_to(const Ref<AnimationLibrary> &p_library, Object *p_body);
	static StringName clip_name(const StringName &p_direction, int p_angle);
	static bool is_slope_clip(const StringName &p_name);
	// The clip whose grade is nearest slope_deg (+ uphill); `current` is kept while it is within 4 deg of the slope (no flapping between grades).
	static StringName clip_for(double p_slope_deg, const StringName &p_current);
	// Playback rate a clip reaches at the capped climb pace: the steeper the grade, the slower the legs step (steps per second = 1.6 x this).
	static double max_rate(const StringName &p_target);
	// Ground speed (m/s at 1x) the clip's steps cover.
	static double ref_speed(const StringName &p_target);
};

} // namespace godot

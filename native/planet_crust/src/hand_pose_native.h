#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

// The pose the relaxed or gripping hand's fingers are given, in C++: what the GDScript `PlayerHandHoldIKModifier._relax_hand` (and its `_cup_knuckle`) do to the skeleton. The script
// keeps its own version as the fallback and the reference (RELAXCMP compares the two on the poses they leave).
class HandPoseNative : public RefCounted {
	GDCLASS(HandPoseNative, RefCounted)

protected:
	static void _bind_methods();

public:
	// Input keys: order (Array of finger names), chains (finger -> PackedInt32Array of bones), bases (PackedInt32Array of the four fingers' first bones), hand (bone), side_right, amount, close_amount,
	// relax_scale, reach_open, grip_amount, only_digit, held_closures, relax_flexion, empty_fist, fist_flexion, relax_spread, palm_cup, fist_relief, fist_spread, spread_extra, cup, joint_extra, metacarpals
	// (finger -> {"bone", "hinge"}), thumb_reach_open. Poses the skeleton; returns {"debug_meta": finger -> [..]}.
	Dictionary relax_hand(Skeleton3D *p_skeleton, const Dictionary &p_input) const;
};

} // namespace godot

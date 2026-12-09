#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

// The thumb's pose round an item, in C++: `PlayerHandHoldIKModifier._thumb_to_surface`, `_thumb_wrap_shaft`, `_thumb_wrap_start`, `_virtual_tip` and `_lay_thumb_on_shaft`. The script keeps its own versions as the
// fallback and the reference (THUMBCMP compares the poses they leave).
class ThumbPoseNative : public RefCounted {
	GDCLASS(ThumbPoseNative, RefCounted)

protected:
	static void _bind_methods();

public:
	// Poses the thumb's bones and returns the state the script keeps: thumb_way, thumb_on_shaft, thumb_local (PackedVector3Array of 4), shaft_original, shaft_lengths, shaft_palm.
	Dictionary thumb_to_surface(Skeleton3D *p_skeleton, const Dictionary &p_input) const;
	// The thumb laid round the shaft again with the search's present distances. Returns {"ok", "thumb_local"}.
	Dictionary lay_on_shaft(Skeleton3D *p_skeleton, const Dictionary &p_input) const;
};

} // namespace godot

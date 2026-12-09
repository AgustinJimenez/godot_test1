#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

// The decision logic of the hand grip's bone search, as pure functions of numbers: what the GDScript `PlayerHandHoldIKModifier._refine_joints` and `_shaft_search_step` decide
// from the gaps the native surface and skin searches found, and the state they keep. The script gathers the inputs (and the constants, so there is one copy of them), applies the answer, and
// keeps its own version as the reference (LOGICCMP compares the two).
class GripLogicNative : public RefCounted {
	GDCLASS(GripLogicNative, RefCounted)

protected:
	static void _bind_methods();

public:
	// One step of a finger's joints. Input keys: consts, near (3, INF where a bone has no skin), in_palm (3, m), spent, extra (3), blocked (3), last_closed, cup, cup_max (-1: no cup for this finger), no_cup,
	// cup_blocked, cup_last, reopens, under_neighbour, bends (3, rad), flexion (3), is_middle. Output: near, extra, blocked, spent, last_closed, cup, cup_blocked, cup_last, reopens, changed, and
	// has_cup / has_cup_blocked / has_cup_last / has_last_closed / has_reopens (which of those the step set).
	Dictionary refine_joints(const Dictionary &p_input) const;

	// One step of the thumb's search round a shaft. Input: consts, near (3), in_index (3, m), thumb_palm (3, mm), thin (3), ok (3), hi (3), settled (3), thumb_spent. Output: state (0 settled, 1 changed),
	// thin, ok, hi, settled, thumb_spent.
	Dictionary shaft_search_step(const Dictionary &p_input) const;
};

} // namespace godot

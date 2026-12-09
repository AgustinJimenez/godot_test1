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

	// One look of `_spread_apart`: from how deep the fingers' skin is in each other (m: thumb_depth for the thumb and index, pair_depths for index-middle, middle-ring, ring-pinky) the index's outer joints that open
	// for the thumb (index_extra, index_blocked: 3 each), the fingers that fan out (spread_extra for the movers Index, Ring, Pinky) and the cup that gives way (cup, 3, movers as before). Output the same fields
	// changed, index_thumb_blocked (set when the index gave way), and cup_blocked (3: set for a cup that gave way).
	Dictionary spread_step(const Dictionary &p_input) const;

	// The close step of the thumb's hinge search (`_refine_thumb_hinge`), once the thumb is not sunk or in the palm: from near (3), flex (2), blocked (2), spent. Output flex, spent, changed.
	Dictionary thumb_hinge_close(const Dictionary &p_input) const;

	// The closing step of a finger as a whole (`_refine_closures`): from the nearest skin point's gap to the item (m, INF: none) and the finger's closure. Output closure and done.
	Dictionary closure_step(const Dictionary &p_input) const;

	// The thumb's state machines (`_thumb_open_sunk`, `_thumb_out_of_palm`, `_guard_thumb`'s clear branch). Input: consts, flex (2), blocked (2), wrap_angle, swing_share, found (4, or empty),
	// plus per call: speed and near (3) for `thumb_open_sunk`; deepest (m), near (3), on_shaft for `thumb_out_of_palm`; near (3) for `thumb_guard_clear`. Output: changed, flex, blocked, wrap_angle, swing_share, found.
	Dictionary thumb_open_sunk(const Dictionary &p_input) const;
	Dictionary thumb_out_of_palm(const Dictionary &p_input) const;
	Dictionary thumb_guard_clear(const Dictionary &p_input) const;
};

} // namespace godot

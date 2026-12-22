#pragma once

// The "Random" button of tests/manual/humans/human_body_lab.gd: a random character of the same gender as a saved-character state, loaded the way a saved one is.
// It draws from the engine's global random generator (seed() makes it repeat). The tables are the lab's.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanLabRandom : public RefCounted {
	GDCLASS(HumanLabRandom, RefCounted)

protected:
	static void _bind_methods();

public:
	// p_tables: {"shapes": FACE_SLIDERS + BODY_SHAPE_SLIDERS, "hair_colours", "eye_colours", "brow_styles", "beard_styles"}.
	// {"state": the new state, "pending": {"preset", "beard"}}.
	static Dictionary character(const Dictionary &p_state, const String &p_gender, const Dictionary &p_body_hair, const Dictionary &p_tables);
};

} // namespace godot

#pragma once

// A standing idle made of one-breath clips (task 109, generated idle clips): the variants of a breath (a deep one, a head turn either way, a body sway either way) are baked from the clip by editing its
// rotation tracks, and a scheduler picks the next breath (its variant and length) at random (the clip viewer of tests/manual/animation plays them too, lab_clip_layers_native.h).
// Static functions bake; an instance schedules.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class IdleVariationNative : public RefCounted {
	GDCLASS(IdleVariationNative, RefCounted)

	Ref<RandomNumberGenerator> rng;
	Dictionary settings; // normal, spread, deep, deep_gap, turn_gap, chance
	String sway_side = "_sway_left";
	int until_deep = 0;
	int until_turn = 0;
	int until_shift = 0; // breaths to the next weight shift (settings "shift_gap" 0: none, and no random draws for it)
	int cycle = 1;

protected:
	static void _bind_methods();

public:
	IdleVariationNative();

	// ---- baking: a copy of `p_source` with the variant's edits (rotation tracks only)
	// the chest bones' motion about the first key's pose scaled by `p_depth` (a deep breath lifts the chest more)
	static Ref<Animation> bake_deep(const Ref<Animation> &p_source, const PackedStringArray &p_bones, double p_depth);
	// the neck (40 %) and head (60 %) turned about their own up axes by `p_degrees` * `p_side` (+1 left, -1 right) over the breath
	static Ref<Animation> bake_turn(const Ref<Animation> &p_source, const String &p_neck, const String &p_head, const Vector3 &p_neck_axis, const Vector3 &p_head_axis, double p_degrees, int p_side);
	// each bone rolled about its axis by `p_degrees` * `p_side` * its weight (the spine toward a shoulder, the neck and arms against it)
	static Ref<Animation> bake_sway(const Ref<Animation> &p_source, const PackedStringArray &p_bones, const PackedVector3Array &p_axes, const PackedFloat32Array &p_weights, double p_degrees, int p_side);
	// a weight shift: the sway's bone rolls (the pelvis one way, the spine against it) and the pelvis moved by `p_offset` * `p_side` over the breath (its position track, in skeleton space)
	static Ref<Animation> bake_shift(const Ref<Animation> &p_source, const String &p_hips, const Vector3 &p_offset, const PackedStringArray &p_bones, const PackedVector3Array &p_axes, const PackedFloat32Array &p_weights, double p_degrees, int p_side);
	static double sway_amount(double p_t);
	static double turn_amount(double p_t);

	// ---- scheduling
	void configure(const Dictionary &p_settings);
	void set_seed(int64_t p_seed);
	void start(); // the first breath's variant draws (a deep breath early, a turn soon)
	Dictionary next_breath(); // {suffix, seconds, cycle}: called at the end of each breath
	// for a panel that changes the settings while it plays: a new gap to the next deep breath, to the next turn, or both from the beginning
	void reschedule_deep();
	void reschedule_turn();
	void reschedule_first();
	int get_cycle() const { return cycle; }
	int get_until_deep() const { return until_deep; }
	int get_until_turn() const { return until_turn; }
	int get_until_shift() const { return until_shift; }
	String get_sway_side() const { return sway_side; }
};

} // namespace godot

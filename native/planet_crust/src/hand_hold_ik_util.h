#pragma once

// Small helpers shared by the hand-hold modifier's translation units.

#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <limits>
#include <vector>

namespace godot {

typedef std::vector<int> HHChain;

// (not static StringName objects: those are built before the engine is up and crash the library at load)
#define HAND_LEFT (StringName("left"))
#define HAND_RIGHT (StringName("right"))

static constexpr double HH_INF = std::numeric_limits<double>::infinity();
static constexpr double HH_TAU = 6.283185307179586;

inline Object *hh_obj(const Variant &p_v) {
	if (p_v.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	Object *o = p_v;
	return o;
}

inline double hh_lerp(double p_a, double p_b, double p_t) {
	return p_a + (p_b - p_a) * p_t;
}

inline double hh_clamp(double p_v, double p_lo, double p_hi) {
	return p_v < p_lo ? p_lo : (p_v > p_hi ? p_hi : p_v);
}

inline double hh_snapped(double p_v, double p_step) {
	return p_step == 0.0 ? p_v : Math::floor(p_v / p_step + 0.5) * p_step;
}

inline PackedFloat64Array hh_pf64(const Array &p_a) {
	PackedFloat64Array out;
	for (int i = 0; i < p_a.size(); i++) {
		out.push_back(double(p_a[i]));
	}
	return out;
}

inline PackedFloat64Array hh_pf64(std::initializer_list<double> p_values) {
	PackedFloat64Array out;
	for (double v : p_values) {
		out.push_back(v);
	}
	return out;
}

inline Array hh_array(const PackedFloat64Array &p_a) {
	Array out;
	for (int i = 0; i < p_a.size(); i++) {
		out.push_back(p_a[i]);
	}
	return out;
}

inline PackedInt32Array hh_pi32(const HHChain &p_chain) {
	PackedInt32Array out;
	for (int v : p_chain) {
		out.push_back(v);
	}
	return out;
}

} // namespace godot

#pragma once

// What the checks of the procedural walk lab share.

#include "lab_check_native.h"
#include "lab_walk_native.h"

namespace godot {

inline const char *passed_word(bool p_ok) {
	return p_ok ? "PASS" : "FAIL";
}

inline double turn_between(const Transform3D &p_a, const Transform3D &p_b) {
	return lab_degrees_between(p_a.basis.get_rotation_quaternion(), p_b.basis.get_rotation_quaternion());
}

inline bool is_leg(const String &p_bone) {
	return p_bone.contains("Leg") || p_bone.contains("Foot") || p_bone.contains("Toe");
}

struct Worst { // the most of a figure, and where it was
	double value = 0.0;
	int frame = -1;
	String bone;
	void see(double p_value, int p_frame, const String &p_bone = String()) {
		if (p_value > value) {
			value = p_value;
			frame = p_frame;
			bone = p_bone;
		}
	}
};
} // namespace godot

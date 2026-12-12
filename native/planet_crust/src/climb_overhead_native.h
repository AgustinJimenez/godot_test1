#pragma once

// The climbs on a line (task 109), in native code: the rope swing, the monkey bars, the zipline and the pole. PlayerClimb (GDScript) gathers the lines in the level and the posed shoulders and writes the results
// to the node and the hand IK; this holds the maths: which line the hands are near, where the body goes so its posed shoulders are an arm's reach under it, where the wrists go.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbOverheadNative : public RefCounted {
	GDCLASS(ClimbOverheadNative, RefCounted)

	Vector3 offset; // where the posed shoulders' middle is from the body's place (smoothed): the generated hang clips curl and lean the body
	Vector3 last; // the body's place at the end of the last fit
	bool known = false;
	int age = 0;
	double hang_height = 1.75;

protected:
	static void _bind_methods();

public:
	// the line of `p_starts` / `p_ends` nearest to `p_hands` within `p_radius`, its point no further along than `p_max_along` (0..1): {index, t (m along it), distance}, {} when none
	static Dictionary nearest_line(const PackedVector3Array &p_starts, const PackedVector3Array &p_ends, const Vector3 &p_hands, double p_radius, double p_max_along);
	// a new state (the first frames have no posed shoulders to read)
	void begin(double p_hang_height);
	// the body's place so its posed shoulders are an arm's reach (0.85) under `p_line_point`; without shoulders, `hang_height` under it
	Vector3 fit_line(const Vector3 &p_line_point, const Vector3 &p_body, bool p_has_shoulders, const Vector3 &p_left, const Vector3 &p_right, double p_arm_reach);
	// the same sideways to a pole: `p_out` the way from the pole to the body; the height is the climb's own
	Vector3 fit_pole(const Vector3 &p_axis, const Vector3 &p_out, double p_radius, const Vector3 &p_body, bool p_has_shoulders, const Vector3 &p_left, const Vector3 &p_right, double p_arm_reach);
	// {left, right}: each wrist a little under its grip point on the line (the fingers curl over it)
	static Dictionary line_wrists(const Vector3 &p_upper, const Vector3 &p_lower, double p_palm_length);
	// {left, right}: the wrists on the pole's surface facing the body, one a little above the other
	static Dictionary pole_wrists(const Vector3 &p_axis, double p_body_y, const Vector3 &p_out, double p_radius);
};

} // namespace godot

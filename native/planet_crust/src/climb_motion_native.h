#pragma once

// The motion maths of the climb's states in native code (task 109): the leap launch solver, the vault arc, the slide's speed, the wall run's step, the pole's pose, the zipline's advance and the cover's
// velocity. Pure functions (no engine state): PlayerClimb (GDScript) keeps the input, the states and the transitions and calls these through ClimbMotion, which keeps a short script copy as the fallback
// (the numbers are handed over in each call, never copied here).

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbMotionNative : public RefCounted {
	GDCLASS(ClimbMotionNative, RefCounted)

protected:
	static void _bind_methods();

public:
	// {ok, velocity, time, reject}: the ballistic launch from `p_from` that ends at `p_target` (the body's hang place) rising slowly when it goes up.
	static Dictionary leap_launch(const Vector3 &p_from, const Vector3 &p_target, double p_gravity, double p_arrive_speed, double p_max_speed, double p_min_time, double p_max_up, double p_grab_speed_y);
	// the body's base on its arc over an obstacle, p in 0..1
	static Vector3 vault_position(const Vector3 &p_from, const Vector3 &p_land, double p_top_y, double p_clearance, double p_p);
	static double slide_speed(double p_speed0, double p_t, double p_time);
	// the wall run's displacement this frame: along the wall, up/down, and the pull toward the right distance from the wall
	static Vector3 wall_run_step(const Vector3 &p_dir, double p_speed, double p_vy, const Vector3 &p_normal, double p_distance, double p_target_distance, double p_delta);
	static Vector3 pole_position(const Vector3 &p_axis, double p_radius, double p_offset, double p_angle, double p_y);
	// {speed, t}: the zipline's speed and distance along it after `p_delta`
	static Vector2 zip_advance(double p_speed, double p_t, double p_length, double p_dir_y, double p_accel, double p_max_speed, double p_delta);
	// (turn this frame in rad, share of the walk speed it may keep): a body on a beam faces the way it goes, turns at `max_rate` rad/s, and walks only once the turn that is left is small
	static Vector2 beam_turn(double p_angle, double p_max_rate, double p_walk_from, double p_walk_to, double p_delta);
	static Vector3 cover_velocity(const Vector3 &p_along, double p_input_x, double p_speed, const Vector3 &p_normal, double p_gap, double p_distance, double p_blend);
};

} // namespace godot

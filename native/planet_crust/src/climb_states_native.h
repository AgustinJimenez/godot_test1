#pragma once

// The kinematic state machines of the climb (task 109), in native code: the vault, the zipline ride, the pole climb and the wall run each keep their state here (begun with the numbers GDScript hands over, stepped
// once per physics frame) and say where the body goes this frame and whether the state has ended and with what velocity. PlayerClimb (GDScript) reads the input, asks the probes, calls these, and moves the node.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbStatesNative : public RefCounted {
	GDCLASS(ClimbStatesNative, RefCounted)

	// vault
	Vector3 v_from, v_land, v_normal;
	double v_top = 0.0, v_t = 0.0, v_len = 0.8, v_speed = 0.0, v_clear = 0.28;
	// zipline
	Vector3 z_from, z_to;
	double z_t = 0.0, z_speed = 0.0, z_accel = 5.0, z_max = 8.0, z_hands = 2.0;
	// pole
	Vector3 p_axis;
	double p_radius = 0.05, p_top = 0.0, p_bottom = 0.0, p_angle = 0.0, p_y = 0.0, p_moving = 0.0;
	double p_up = 1.5, p_down = 2.4, p_turn = 1.0, p_offset = 0.3, p_body_top = 1.8, p_jump_out = 3.0, p_jump_up = 4.0;
	// monkey bars
	Vector3 b_from, b_to;
	double b_t = 0.0, b_speed = 1.3, b_hands = 2.0, b_sign = 1.0, b_moved = 0.0;
	// rope swing
	Vector3 r_anchor, r_axis;
	double r_length = 3.0, r_theta = 0.0, r_omega = 0.0, r_gravity = 9.8, r_pump = 0.9, r_damp = 0.3, r_hands = 2.0, r_limit = 1.0, r_min = 1.2, r_max = 3.0, r_climb_up = 1.1, r_climb_down = 2.0;
	// slide
	Vector3 s_dir;
	double s_speed = 0.0, s_t = 0.0, s_time = 0.9;
	// cover
	Vector3 c_normal;
	double c_speed = 1.7, c_distance = 0.42, c_blend = 0.0;
	// wall run
	Vector3 w_dir, w_normal;
	double w_speed = 0.0, w_vy = 0.0, w_t = 0.0, w_time = 1.3, w_sink = 4.5, w_distance = 0.4, w_kick_out = 3.5, w_kick_up = 4.5;

protected:
	static void _bind_methods();

public:
	void vault_begin(const Vector3 &p_from_pos, const Vector3 &p_land_pos, const Vector3 &p_face_normal, double p_top_y, double p_depth, double p_run_speed, double p_base_time, double p_clearance);
	Dictionary vault_step(double p_delta);
	double vault_length() const { return v_len; }

	void zip_begin(const Vector3 &p_line_from, const Vector3 &p_line_to, double p_start_t, double p_start_speed, double p_accel, double p_max_speed, double p_hands_height);
	Dictionary zip_step(double p_delta, bool p_jump);

	void pole_begin(const Vector3 &p_axis_point, double p_pole_radius, double p_pole_top, double p_pole_bottom, double p_start_angle, double p_start_y, double p_up_speed, double p_down_speed, double p_turn_speed, double p_body_offset, double p_body_top_gap, double p_jump_out_speed, double p_jump_up_speed);
	void pole_set_ends(double p_pole_top, double p_pole_bottom);
	Dictionary pole_step(double p_delta, const Vector2 &p_input, bool p_jump, bool p_crouch);

	void bar_begin(const Vector3 &p_line_from, const Vector3 &p_line_to, double p_start_t, double p_speed, double p_hands_height, const Vector3 &p_player_facing);
	// {position, facing, moving, done, velocity}: `p_along` -1..1 the way along the body's facing the keys ask (forward is up the facing direction)
	Dictionary bar_step(double p_delta, double p_along, bool p_jump, bool p_crouch);
	// the hands are at `p_hands_at` on the rope that hangs `p_length` from `p_anchor`; the body swings along `p_axis` (horizontal), carrying `p_velocity` (the speed it came with)
	void swing_begin(const Vector3 &p_anchor, double p_length, const Vector3 &p_hands_at, const Vector3 &p_velocity, const Vector3 &p_axis, double p_gravity, double p_hands_height, double p_min_length, double p_max_length);
	// {position, facing, theta, done, velocity}: `p_pump` -1..1 the way along the axis the keys push (forward pumps with the swing)
	// `p_climb` -1..1: up the rope (shortens the pendulum) / down it; the result's `length` is where the hands are on the rope now (m from the anchor)
	Dictionary swing_step(double p_delta, double p_pump, double p_climb, bool p_jump, bool p_crouch);
	void slide_begin(const Vector3 &p_dir, double p_speed, double p_time);
	Dictionary slide_step(double p_delta); // {velocity (horizontal), t} for this frame; the script moves the body, then asks slide_done
	bool slide_done(double p_flat_speed_after_move, bool p_on_floor, bool p_jump) const;

	void cover_begin(const Vector3 &p_wall_normal, double p_speed, double p_distance);
	// {velocity, facing, speed, done, exit_velocity}; `p_found` false = the wall ended under the body
	Dictionary cover_step(double p_delta, const Vector2 &p_input, bool p_found, double p_gap, const Vector3 &p_hit_normal, bool p_crouch, bool p_jump);

	void wallrun_begin(const Vector3 &p_dir, double p_speed, double p_start_vy, const Vector3 &p_normal, double p_time, double p_sink, double p_distance, double p_kick_out, double p_kick_up);
	Dictionary wallrun_step(double p_delta, bool p_found, const Vector3 &p_probe_normal, double p_probe_distance, double p_ahead, bool p_jump, bool p_sprint);
};

} // namespace godot

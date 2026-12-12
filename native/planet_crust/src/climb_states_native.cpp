#include "climb_states_native.h"
#include "climb_motion_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void ClimbStatesNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("vault_begin", "from", "land", "face_normal", "top_y", "depth", "run_speed", "base_time", "clearance"), &ClimbStatesNative::vault_begin);
	ClassDB::bind_method(D_METHOD("vault_step", "delta"), &ClimbStatesNative::vault_step);
	ClassDB::bind_method(D_METHOD("vault_length"), &ClimbStatesNative::vault_length);
	ClassDB::bind_method(D_METHOD("zip_begin", "line_from", "line_to", "start_t", "start_speed", "accel", "max_speed", "hands_height"), &ClimbStatesNative::zip_begin);
	ClassDB::bind_method(D_METHOD("zip_step", "delta", "jump"), &ClimbStatesNative::zip_step);
	ClassDB::bind_method(D_METHOD("pole_begin", "axis_point", "radius", "top", "bottom", "start_angle", "start_y", "up_speed", "down_speed", "turn_speed", "body_offset", "body_top_gap", "jump_out", "jump_up"), &ClimbStatesNative::pole_begin);
	ClassDB::bind_method(D_METHOD("pole_set_ends", "top", "bottom"), &ClimbStatesNative::pole_set_ends);
	ClassDB::bind_method(D_METHOD("pole_step", "delta", "input", "jump", "crouch"), &ClimbStatesNative::pole_step);
	ClassDB::bind_method(D_METHOD("bar_begin", "line_from", "line_to", "start_t", "speed", "hands_height", "player_facing"), &ClimbStatesNative::bar_begin);
	ClassDB::bind_method(D_METHOD("bar_step", "delta", "along", "jump", "crouch"), &ClimbStatesNative::bar_step);
	ClassDB::bind_method(D_METHOD("swing_begin", "anchor", "length", "hands_at", "velocity", "axis", "gravity", "hands_height", "min_length", "max_length"), &ClimbStatesNative::swing_begin);
	ClassDB::bind_method(D_METHOD("swing_step", "delta", "pump", "climb", "jump", "crouch"), &ClimbStatesNative::swing_step);
	ClassDB::bind_method(D_METHOD("slide_begin", "dir", "speed", "time"), &ClimbStatesNative::slide_begin);
	ClassDB::bind_method(D_METHOD("slide_step", "delta"), &ClimbStatesNative::slide_step);
	ClassDB::bind_method(D_METHOD("slide_done", "flat_speed_after_move", "on_floor", "jump"), &ClimbStatesNative::slide_done);
	ClassDB::bind_method(D_METHOD("cover_begin", "wall_normal", "speed", "distance"), &ClimbStatesNative::cover_begin);
	ClassDB::bind_method(D_METHOD("cover_step", "delta", "input", "found", "gap", "hit_normal", "crouch", "jump"), &ClimbStatesNative::cover_step);
	ClassDB::bind_method(D_METHOD("wallrun_begin", "dir", "speed", "start_vy", "normal", "time", "sink", "distance", "kick_out", "kick_up"), &ClimbStatesNative::wallrun_begin);
	ClassDB::bind_method(D_METHOD("wallrun_step", "delta", "found", "probe_normal", "probe_distance", "ahead", "jump", "sprint"), &ClimbStatesNative::wallrun_step);
}

// ---- vault

void ClimbStatesNative::vault_begin(const Vector3 &p_from_pos, const Vector3 &p_land_pos, const Vector3 &p_face_normal, double p_top_y, double p_depth, double p_run_speed, double p_base_time, double p_clearance) {
	v_from = p_from_pos;
	v_land = p_land_pos;
	v_normal = p_face_normal;
	v_top = p_top_y;
	v_t = 0.0;
	v_speed = p_run_speed;
	v_clear = p_clearance;
	v_len = std::min(std::max(p_base_time + p_depth * 0.25, 0.55), 1.1);
}

Dictionary ClimbStatesNative::vault_step(double p_delta) {
	v_t = std::min(v_t + p_delta / v_len, 1.0);
	Dictionary r;
	r["position"] = ClimbMotionNative::vault_position(v_from, v_land, v_top, v_clear, v_t);
	Vector3 face = -v_normal;
	r["facing"] = face;
	r["done"] = v_t >= 1.0;
	r["velocity"] = face * (real_t)std::max(v_speed * 0.85, 3.0);
	return r;
}

// ---- zipline

void ClimbStatesNative::zip_begin(const Vector3 &p_line_from, const Vector3 &p_line_to, double p_start_t, double p_start_speed, double p_accel, double p_max_speed, double p_hands_height) {
	z_from = p_line_from;
	z_to = p_line_to;
	z_t = p_start_t;
	z_speed = p_start_speed;
	z_accel = p_accel;
	z_max = p_max_speed;
	z_hands = p_hands_height;
}

Dictionary ClimbStatesNative::zip_step(double p_delta, bool p_jump) {
	Vector3 line = z_to - z_from;
	double length = line.length();
	Vector3 dir = line / (real_t)length;
	Vector2 adv = ClimbMotionNative::zip_advance(z_speed, z_t, length, dir.y, z_accel, z_max, p_delta);
	z_speed = adv.x;
	z_t = adv.y;
	Dictionary r;
	r["position"] = z_from + dir * (real_t)z_t - Vector3(0, 1, 0) * (real_t)z_hands;
	Vector3 flat(dir.x, 0.0, dir.z);
	r["facing"] = flat.length() > 0.001 ? flat.normalized() : Vector3(0, 0, -1);
	bool done = false;
	Vector3 velocity;
	if (p_jump && z_t > 0.5) {
		done = true;
		velocity = dir * (real_t)(z_speed * 0.8) + Vector3(0, 1, 0) * (real_t)3.0;
	} else if (z_t >= length - 0.05) {
		done = true;
		velocity = dir * (real_t)(z_speed * 0.7);
	}
	r["done"] = done;
	r["velocity"] = velocity;
	return r;
}

// ---- rope swing

void ClimbStatesNative::swing_begin(const Vector3 &p_anchor, double p_length, const Vector3 &p_hands_at, const Vector3 &p_velocity, const Vector3 &p_axis, double p_gravity, double p_hands_height, double p_min_length, double p_max_length) {
	r_anchor = p_anchor;
	r_min = p_min_length;
	r_max = std::max(p_max_length, p_min_length);
	r_length = p_length;
	r_axis = Vector3(p_axis.x, 0.0, p_axis.z).normalized();
	r_gravity = p_gravity;
	r_hands = p_hands_height;
	Vector3 rel = p_hands_at - p_anchor;
	r_theta = std::min(std::max(std::atan2((double)rel.dot(r_axis), std::max(-(double)rel.y, 0.05)), -r_limit), r_limit);
	// the speed it came with along the swing's tangent becomes the angular speed
	double tangent = (double)p_velocity.dot(r_axis * (real_t)std::cos(r_theta) + Vector3(0, 1, 0) * (real_t)std::sin(r_theta));
	r_omega = tangent / r_length;
}

Dictionary ClimbStatesNative::swing_step(double p_delta, double p_pump, double p_climb, bool p_jump, bool p_crouch) {
	if (std::fabs(p_climb) > 0.01) { // (climbing the rope: the pendulum gets shorter / longer, and what swing there is keeps its angular momentum)
		double speed = p_climb > 0.0 ? r_climb_up : r_climb_down;
		double new_length = std::min(std::max(r_length - std::min(std::max(p_climb, -1.0), 1.0) * speed * p_delta, r_min), r_max);
		double ratio = r_length / new_length;
		r_omega = std::min(std::max(r_omega * ratio * ratio, -2.5), 2.5);
		r_length = new_length;
	}
	// the pendulum: gravity pulls it back, the keys push with the swing (the push is strongest when it moves the way the keys ask), a little air drag
	double facing_sign = r_omega >= 0.0 ? 1.0 : -1.0; // (the body faces the way it swings: "forward" pushes along that, so it always pumps)
	double push = std::min(std::max(p_pump, -1.0), 1.0) * r_pump * facing_sign;
	double alpha = -(r_gravity / r_length) * std::sin(r_theta) + push - r_damp * r_omega;
	r_omega += alpha * p_delta;
	r_theta += r_omega * p_delta;
	if (r_theta > r_limit || r_theta < -r_limit) { // (the rope goes slack: it turns back)
		r_theta = std::min(std::max(r_theta, -r_limit), r_limit);
		r_omega *= -0.3;
	}
	Vector3 tip = r_anchor + (r_axis * (real_t)std::sin(r_theta) - Vector3(0, 1, 0) * (real_t)std::cos(r_theta)) * (real_t)r_length;
	Dictionary r;
	r["position"] = tip - Vector3(0, 1, 0) * (real_t)r_hands;
	r["theta"] = r_theta;
	r["length"] = r_length;
	r["facing"] = r_omega >= 0.0 ? r_axis : -r_axis;
	bool done = false;
	Vector3 velocity;
	if (p_jump || p_crouch) {
		done = true;
		Vector3 tangent = r_axis * (real_t)std::cos(r_theta) + Vector3(0, 1, 0) * (real_t)std::sin(r_theta);
		velocity = tangent * (real_t)(r_omega * r_length * (p_jump ? 1.0 : 0.6));
		if (p_jump) {
			velocity += Vector3(0, 1, 0) * (real_t)2.0;
		}
	}
	r["done"] = done;
	r["velocity"] = velocity;
	return r;
}

// ---- monkey bars

void ClimbStatesNative::bar_begin(const Vector3 &p_line_from, const Vector3 &p_line_to, double p_start_t, double p_speed, double p_hands_height, const Vector3 &p_player_facing) {
	b_from = p_line_from;
	b_to = p_line_to;
	b_t = p_start_t;
	b_speed = p_speed;
	b_hands = p_hands_height;
	Vector3 dir = (p_line_to - p_line_from).normalized();
	b_sign = dir.dot(p_player_facing) >= 0.0 ? 1.0 : -1.0; // (the body faces the way along the bars it was facing when it took hold)
	b_moved = 0.0;
}

Dictionary ClimbStatesNative::bar_step(double p_delta, double p_along, bool p_jump, bool p_crouch) {
	Vector3 line = b_to - b_from;
	double length = line.length();
	Vector3 dir = line / (real_t)length;
	double move = std::min(std::max(p_along, -1.0), 1.0) * b_sign * b_speed * p_delta;
	b_t = std::min(std::max(b_t + move, 0.0), length);
	b_moved = std::fabs(p_along) > 0.1 ? 1.0 : 0.0;
	Dictionary r;
	r["position"] = b_from + dir * (real_t)b_t - Vector3(0, 1, 0) * (real_t)b_hands;
	Vector3 along_dir = dir * (real_t)b_sign;
	Vector3 flat(along_dir.x, 0.0, along_dir.z);
	r["facing"] = flat.length() > 0.001 ? flat.normalized() : Vector3(0, 0, -1);
	r["moving"] = b_moved > 0.5;
	bool done = false;
	Vector3 velocity;
	if (p_jump) { // (let go forward, up and out)
		done = true;
		velocity = along_dir * (real_t)3.0 + Vector3(0, 1, 0) * (real_t)3.5;
	} else if (p_crouch) {
		done = true; // (a drop)
	} else if (p_along > 0.3 && ((b_sign > 0.0 && b_t >= length - 0.02) || (b_sign < 0.0 && b_t <= 0.02))) {
		done = true; // (the keys ask for more bar than there is: it steps off the end)
		velocity = along_dir * (real_t)1.5;
	}
	r["done"] = done;
	r["velocity"] = velocity;
	return r;
}

// ---- pole

void ClimbStatesNative::pole_begin(const Vector3 &p_axis_point, double p_pole_radius, double p_pole_top, double p_pole_bottom, double p_start_angle, double p_start_y, double p_up_speed, double p_down_speed, double p_turn_speed, double p_body_offset, double p_body_top_gap, double p_jump_out_speed, double p_jump_up_speed) {
	p_axis = p_axis_point;
	p_radius = p_pole_radius;
	p_top = p_pole_top;
	p_bottom = p_pole_bottom;
	p_angle = p_start_angle;
	p_y = p_start_y;
	p_moving = 0.0;
	p_up = p_up_speed;
	p_down = p_down_speed;
	p_turn = p_turn_speed;
	p_offset = p_body_offset;
	p_body_top = p_body_top_gap;
	p_jump_out = p_jump_out_speed;
	p_jump_up = p_jump_up_speed;
}

void ClimbStatesNative::pole_set_ends(double p_pole_top, double p_pole_bottom) {
	p_top = p_pole_top;
	p_bottom = p_pole_bottom;
}

Dictionary ClimbStatesNative::pole_step(double p_delta, const Vector2 &p_input, bool p_jump, bool p_crouch) {
	double vertical = -p_input.y; // up is forward
	double speed = vertical > 0.0 ? p_up * vertical : p_down * vertical;
	p_y += speed * p_delta;
	p_angle -= p_input.x * p_turn * p_delta / (p_radius + p_offset);
	Vector3 out((real_t)std::sin(p_angle), 0.0, (real_t)std::cos(p_angle));
	Dictionary r;
	r["position"] = ClimbMotionNative::pole_position(p_axis, p_radius, p_offset, p_angle, p_y);
	r["facing"] = -out;
	r["vertical"] = vertical;
	r["y"] = p_y;
	bool done = false;
	Vector3 velocity;
	if (p_jump) {
		done = true;
		velocity = out * (real_t)p_jump_out + Vector3(0, 1, 0) * (real_t)p_jump_up;
	} else if (p_crouch || p_y < p_bottom - 1.0) {
		done = true;
	} else if (p_y > p_top - p_body_top + 0.3) { // past the top: it lets go and steps over it
		p_y = p_top - p_body_top + 0.3;
		if (vertical > 0.3) {
			done = true;
			velocity = -out * (real_t)2.0 + Vector3(0, 1, 0) * (real_t)3.0;
		}
	}
	r["done"] = done;
	r["velocity"] = velocity;
	return r;
}

// ---- slide

void ClimbStatesNative::slide_begin(const Vector3 &p_dir, double p_speed, double p_time) {
	s_dir = p_dir;
	s_speed = p_speed;
	s_t = 0.0;
	s_time = p_time;
}

Dictionary ClimbStatesNative::slide_step(double p_delta) {
	s_t += p_delta;
	double speed = ClimbMotionNative::slide_speed(s_speed, s_t, s_time);
	Dictionary r;
	r["velocity"] = Vector3(s_dir.x, 0.0, s_dir.z) * (real_t)speed;
	r["t"] = s_t;
	return r;
}

bool ClimbStatesNative::slide_done(double p_flat_speed_after_move, bool p_on_floor, bool p_jump) const {
	double k = std::min(std::max(s_t / s_time, 0.0), 1.0);
	return k >= 1.0 || p_flat_speed_after_move < 0.6 || p_jump || (!p_on_floor && s_t > 0.2);
}

// ---- cover

void ClimbStatesNative::cover_begin(const Vector3 &p_wall_normal, double p_speed, double p_distance) {
	c_normal = p_wall_normal;
	c_speed = p_speed;
	c_distance = p_distance;
	c_blend = 0.0;
}

Dictionary ClimbStatesNative::cover_step(double p_delta, const Vector2 &p_input, bool p_found, double p_gap, const Vector3 &p_hit_normal, bool p_crouch, bool p_jump) {
	Dictionary r;
	r["facing"] = c_normal;
	r["speed"] = 0.0;
	r["velocity"] = Vector3();
	r["exit_velocity"] = Vector3();
	if (!p_found) { // the wall ended under the body
		r["done"] = true;
		return r;
	}
	c_blend = std::min(c_blend + p_delta * 4.0, 1.0);
	Vector3 along = c_normal.cross(Vector3(0, 1, 0)).normalized();
	r["velocity"] = ClimbMotionNative::cover_velocity(along, p_input.x, c_speed, c_normal, p_gap, c_distance, c_blend);
	r["facing"] = c_normal;
	Vector3 leave = c_normal;
	c_normal = Vector3(p_hit_normal.x, 0.0, p_hit_normal.z).normalized(); // (the wall's face as it is now, for the next frame)
	r["speed"] = std::fabs((double)p_input.x) * c_speed;
	bool done = false;
	Vector3 exit_velocity;
	if (p_crouch || p_jump) {
		done = true;
	} else if (p_input.y < -0.6 && c_blend >= 1.0) { // forward, away from the wall: leaves cover running
		done = true;
		exit_velocity = leave;
	}
	r["done"] = done;
	r["exit_velocity"] = exit_velocity;
	return r;
}

// ---- wall run

void ClimbStatesNative::wallrun_begin(const Vector3 &p_dir, double p_speed, double p_start_vy, const Vector3 &p_normal, double p_time, double p_sink, double p_distance, double p_kick_out, double p_kick_up) {
	w_dir = p_dir;
	w_speed = p_speed;
	w_vy = p_start_vy;
	w_normal = p_normal;
	w_t = 0.0;
	w_time = p_time;
	w_sink = p_sink;
	w_distance = p_distance;
	w_kick_out = p_kick_out;
	w_kick_up = p_kick_up;
}

Dictionary ClimbStatesNative::wallrun_step(double p_delta, bool p_found, const Vector3 &p_probe_normal, double p_probe_distance, double p_ahead, bool p_jump, bool p_sprint) {
	w_t += p_delta;
	bool ended = w_t >= w_time || !p_found || p_ahead < 0.4 || w_vy < -3.0 || !p_sprint;
	double dist = w_distance;
	if (p_found) {
		w_normal = p_probe_normal;
		dist = p_probe_distance;
	}
	w_vy -= w_sink * p_delta;
	Dictionary r;
	r["step"] = ClimbMotionNative::wall_run_step(w_dir, w_speed, w_vy, w_normal, dist, w_distance, p_delta);
	r["facing"] = w_dir;
	bool done = ended || p_jump;
	r["done"] = done;
	Vector3 velocity;
	if (done) {
		if (p_jump) {
			velocity = w_dir * (real_t)(w_speed * 0.8) + w_normal * (real_t)w_kick_out + Vector3(0, 1, 0) * (real_t)w_kick_up;
		} else {
			velocity = w_dir * (real_t)(w_speed * 0.9) + Vector3(0, 1, 0) * (real_t)std::min(w_vy, 1.0);
		}
	}
	r["velocity"] = velocity;
	return r;
}

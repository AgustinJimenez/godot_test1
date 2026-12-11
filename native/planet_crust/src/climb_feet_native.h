#pragma once

// The feet of a hang (task 109), in native code: they stand on the wall face, step when the body has left them behind, re-seat, fidget and swing after a catch. actors/player/climb/climb_foot_steps.gd
// is the script face of it. Sides are 0 = left, 1 = right inside; the script names them &"left" / &"right". Every draw from the generator is its own statement: the order is the chance's order.

#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbFeetNative : public RefCounted {
	GDCLASS(ClimbFeetNative, RefCounted)

	struct Hop {
		bool on = false;
		double from = 0.0, to = 0.0, from_h = 0.0, to_h = 0.0, t = 0.0, time = 0.28, out = 0.0, up = 0.0;
	};
	Ref<RandomNumberGenerator> rng;
	double kick_amount = 0.0, kick_time = 0.0, stance = 0.0, idle = 0.0, reseat_in = 6.0;
	int steps = 0;
	Array step_lengths; // the lab checks that they differ
	double u[2] = { 0.0, 0.0 };
	double h[2] = { 0.62, 0.36 };
	double lat[2] = { 0.0, 0.0 };
	double hj[2] = { 0.0, 0.0 };
	double limit[2] = { 0.26, 0.26 };
	double wait[2] = { -1.0, -1.0 };
	int raised = 0;
	int raised_applied = -1;
	Hop hop[2];
	double glide_from[2][2] = {};
	double glide_to[2][2] = {};
	bool gliding = false;
	double phases[2][3] = { { 0.0, 1.0, 2.0 }, { 3.0, 4.0, 5.0 } };

	double place(int p_side, double p_body_u) const;
	double height_of(int p_side) const;
	double rolled_height(int p_side);
	double arc(int p_side) const;
	void start(int p_side, double p_to, double p_to_h);

protected:
	static void _bind_methods();

public:
	void set_rng(const Ref<RandomNumberGenerator> &p_rng) { rng = p_rng; }
	Ref<RandomNumberGenerator> get_rng() const { return rng; }
	void set_stance(double p_stance) { stance = p_stance; }
	double get_stance() const { return stance; }
	void set_steps(int p_steps) { steps = p_steps; }
	int get_steps() const { return steps; }
	void set_step_lengths(const Array &p_lengths) { step_lengths = p_lengths; }
	Array get_step_lengths() const { return step_lengths; }

	void begin_glide(double p_to_body_u);
	void glide(double p_e);
	void reset(double p_body_u, bool p_rephase);
	void kick(double p_amount);
	void update(double p_body_u, double p_want, bool p_shifting, double p_delta);
	void slow_step(const StringName &p_side, double p_by, double p_by_h, double p_duration);
	double along(const StringName &p_side) const;
	double standing_height(const StringName &p_side) const;
	double height(const StringName &p_side) const;
	double out(const StringName &p_side) const;
	Vector3 sway(const StringName &p_side, double p_time, double p_amount) const;
	Vector2 knee(const StringName &p_side, double p_time) const;
	bool stepping() const { return hop[0].on || hop[1].on; }
};

} // namespace godot

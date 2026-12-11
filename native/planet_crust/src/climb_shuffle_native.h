#pragma once

// The hands along the ledge (task 109), in native code: hand over hand, the hand first and then the body. actors/player/climb/climb_hand_shuffle.gd is the script face of it (its constants name the
// phases and the grip width). A hand is one number: how far along the ledge it is. The chance comes from the RandomNumberGenerator the script hands over, so a seed repeats a shimmy.

#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/string_name.hpp>

namespace godot {

class ClimbShuffleNative : public RefCounted {
	GDCLASS(ClimbShuffleNative, RefCounted)

public:
	enum Phase { READY, REACH, SHIFT, CATCH };

private:
	struct Hop {
		bool on = false;
		double from = 0.0, to = 0.0, t = 0.0, time = 0.45;
	};
	Ref<RandomNumberGenerator> rng;
	double u[2] = { 0.0, 0.0 };
	Hop hop[2];
	double home = 0.22;
	double effort = 1.0;
	double step_now = 0.375;
	int hops = 0;
	int cycles = 0;
	double idle = 0.0;
	int phase_now = READY;
	double dir = 1.0;
	double shift_from = 0.0;
	double hop_time = 0.45;
	double pause = 0.0;
	bool drawn = false;

	void start(int p_side, double p_to);
	void roll_cycle();

protected:
	static void _bind_methods();

public:
	static int side_index(const StringName &p_side) { return p_side == StringName("left") ? 0 : 1; }

	void set_rng(const Ref<RandomNumberGenerator> &p_rng) { rng = p_rng; }
	Ref<RandomNumberGenerator> get_rng() const { return rng; }
	void set_home(double p_home) { home = p_home; }
	double get_home() const { return home; }
	void set_hops(int p_hops) { hops = p_hops; }
	int get_hops() const { return hops; }
	void set_cycles(int p_cycles) { cycles = p_cycles; }
	int get_cycles() const { return cycles; }
	void set_effort(double p_effort) { effort = p_effort; }
	double get_effort() const { return effort; }
	void set_step_now(double p_step) { step_now = p_step; }
	double get_step_now() const { return step_now; }

	void reset(double p_body_u);
	int phase() const { return phase_now; }
	double direction() const { return dir; }
	double progress(double p_body_u) const;
	double body_speed(double p_want, double p_body_u) const;
	void update(double p_body_u, double p_want, double p_delta);
	bool cycling(double p_want) const { return p_want != 0.0 || phase_now != READY; }
	bool hopping() const { return hop[0].on || hop[1].on; }
	bool in_air(const StringName &p_side) const { return hop[side_index(p_side)].on; }
	double along(const StringName &p_side) const { return u[side_index(p_side)]; }
	void nudge(const StringName &p_side, double p_by) { u[side_index(p_side)] += p_by; }
	double lift(const StringName &p_side) const;
};

} // namespace godot

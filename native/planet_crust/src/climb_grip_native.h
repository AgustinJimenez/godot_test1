#pragma once

// The climber's grip (task 109, features: slipping and falling): a store that drains while the body hangs and with every hop, recovers on the ground, and says when a hand slips (the grip gets low)
// and when both let go (empty). PlayerClimb asks `update` every frame of a hang when `gameplay/climb/grip_loss` is on.

#include <godot_cpp/classes/ref_counted.hpp>

namespace godot {

class ClimbGripNative : public RefCounted {
	GDCLASS(ClimbGripNative, RefCounted)

	double grip_ = 1.0;
	double since_slip_ = 100.0;
	double slip_below_ = 0.3;
	double drain_hang_ = 0.012; // per second hanging
	double recover_ = 0.35; // per second on the ground
	int slips_ = 0;
	uint32_t rng_state_ = 12345u;

	double next_random();

protected:
	static void _bind_methods();

public:
	enum Event { NONE = 0, SLIP = 1, RELEASE = 2 };

	void set_grip(double p_grip) { grip_ = p_grip < 0.0 ? 0.0 : (p_grip > 1.0 ? 1.0 : p_grip); }
	double get_grip() const { return grip_; }
	void set_drain_hang(double p_v) { drain_hang_ = p_v; }
	double get_drain_hang() const { return drain_hang_; }
	void set_recover(double p_v) { recover_ = p_v; }
	double get_recover() const { return recover_; }
	void set_slip_below(double p_v) { slip_below_ = p_v; }
	double get_slip_below() const { return slip_below_; }
	int get_slips() const { return slips_; }

	void reset();
	void set_seed(int64_t p_seed);
	void spend(double p_amount); // a hop, a leap, a pull
	int update(double p_delta, bool p_hanging); // 0 nothing, 1 a hand slips, 2 both let go
};

} // namespace godot

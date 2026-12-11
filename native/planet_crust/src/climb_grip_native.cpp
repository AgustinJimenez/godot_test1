#include "climb_grip_native.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void ClimbGripNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("reset"), &ClimbGripNative::reset);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &ClimbGripNative::set_seed);
	ClassDB::bind_method(D_METHOD("spend", "amount"), &ClimbGripNative::spend);
	ClassDB::bind_method(D_METHOD("update", "delta", "hanging"), &ClimbGripNative::update);
	ClassDB::bind_method(D_METHOD("set_grip", "grip"), &ClimbGripNative::set_grip);
	ClassDB::bind_method(D_METHOD("get_grip"), &ClimbGripNative::get_grip);
	ClassDB::bind_method(D_METHOD("set_drain_hang", "per_second"), &ClimbGripNative::set_drain_hang);
	ClassDB::bind_method(D_METHOD("get_drain_hang"), &ClimbGripNative::get_drain_hang);
	ClassDB::bind_method(D_METHOD("set_recover", "per_second"), &ClimbGripNative::set_recover);
	ClassDB::bind_method(D_METHOD("get_recover"), &ClimbGripNative::get_recover);
	ClassDB::bind_method(D_METHOD("set_slip_below", "grip"), &ClimbGripNative::set_slip_below);
	ClassDB::bind_method(D_METHOD("get_slip_below"), &ClimbGripNative::get_slip_below);
	ClassDB::bind_method(D_METHOD("get_slips"), &ClimbGripNative::get_slips);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grip"), "set_grip", "get_grip");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drain_hang"), "set_drain_hang", "get_drain_hang");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "recover"), "set_recover", "get_recover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "slip_below"), "set_slip_below", "get_slip_below");
}

double ClimbGripNative::next_random() {
	rng_state_ = rng_state_ * 1664525u + 1013904223u; // (an LCG: the same on every build)
	return (double)(rng_state_ >> 8) / 16777216.0;
}

void ClimbGripNative::reset() {
	grip_ = 1.0;
	since_slip_ = 100.0;
	slips_ = 0;
}

void ClimbGripNative::set_seed(int64_t p_seed) {
	rng_state_ = (uint32_t)p_seed * 2654435761u + 1u;
}

void ClimbGripNative::spend(double p_amount) {
	grip_ -= p_amount;
	if (grip_ < 0.0) {
		grip_ = 0.0;
	}
}

int ClimbGripNative::update(double p_delta, bool p_hanging) {
	if (!p_hanging) {
		grip_ += recover_ * p_delta;
		if (grip_ > 1.0) {
			grip_ = 1.0;
		}
		since_slip_ = 100.0;
		return NONE;
	}
	grip_ -= drain_hang_ * p_delta;
	since_slip_ += p_delta;
	if (grip_ <= 0.0) {
		grip_ = 0.0;
		return RELEASE;
	}
	if (grip_ < slip_below_ && since_slip_ > 2.5) {
		// the lower the grip, the likelier a slip each second (a hand goes when it is tired, not at a fixed moment)
		double chance_per_second = 0.35 + (slip_below_ - grip_) * 3.0;
		if (next_random() < chance_per_second * p_delta) {
			since_slip_ = 0.0;
			slips_++;
			return SLIP;
		}
	}
	return NONE;
}

#pragma once

// The hang on a ledge (task 109), in native code: the settling after a catch, the shimmy step, the body's own movement, the head's look, the hint of the reach, the hop, the pull-up's maths and where
// the hands and feet go. PlayerClimb (GDScript) reads the input, asks what the state is, starts the transitions, plays the clips and writes the results to the node and the IK modifiers.
// A ledge is {point, normal, top}, as the probe gives it. Every draw from the generator is its own statement: the order is the chance's order.

#include "climb_feet_native.h"
#include "climb_shuffle_native.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbHangNative : public RefCounted {
	GDCLASS(ClimbHangNative, RefCounted)

	struct Regrip {
		bool on = false, done = false;
		double t0 = 0.0, dur = 1.0, shift = 0.0, amp = 1.0;
	};
	struct FootStep {
		bool done = false;
		double t0 = 0.0, by = 0.0, by_h = 0.0, dur = 0.0;
		int side = 0;
	};

	Ref<ClimbShuffleNative> shuffle;
	Ref<ClimbFeetNative> feet;

	// settling
	double adapt_len = 0.0, landing_dip = 0.0, slip_age = 99.0;
	Regrip regrip[2];
	FootStep foot_settle[2];
	int foot_settle_count = 0;
	// shimmy and the body's movement
	double shimmy_lift = 0.0;
	double motion[8] = {}; // twist, roll, bob, yaw, depth, lateral, head, nod
	double motion_phases[6] = {};
	bool motion_phased = false;
	// the head's look
	Vector2 look_dir, look_aim;
	double look_amount = 0.0, look_mult = 1.0, look_delay = 0.0, look_held = 0.0;
	bool look_aim_on = false;
	// the hint
	Dictionary hint_geom;
	double hint_amount = 0.0, hint_du = 0.0, hint_timer = 0.0;
	int hint_side_now = 1;
	bool hint_wanted = false;
	// the hop
	Dictionary hop_from, hop_to;
	double hop_t = 0.0, hop_len = 0.7, hop_hint_k = 0.0;
	Vector2 hop_dir = Vector2(0.0, 1.0);
	Vector3 hop_start;
	int hop_lead = 1, hop_hint_side = 1;
	// the pull-up
	double slide_asked = 0.0, drop_asked = 0.0, lean_asked = 0.0, mantle_pull = 0.0;
	double lift_at_start[2] = { 0.0, 0.0 };

	Vector2 aim_at(const Vector3 &p_point, const Vector3 &p_normal, const Vector3 &p_body) const;
	Vector2 hop_window(int p_side) const;
	double hop_hand_lift(int p_side) const;
	double regrip_lift_of(int p_side, double p_time) const;
	double regrip_shift_of(int p_side, double p_time) const;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<ClimbShuffleNative> &p_shuffle, const Ref<ClimbFeetNative> &p_feet);

	static Vector3 hang_position(const Dictionary &p_ledge, double p_hang_drop, double p_hang_back);
	static Vector3 top_position(const Dictionary &p_ledge);
	static Dictionary lerp_ledge(const Dictionary &p_a, const Dictionary &p_b, double p_e);
	// {ledge, eta} of the first look along the predicted flight that would catch, {} when none would
	static Dictionary predict_grab(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_velocity, const Vector3 &p_forward, const Vector3 &p_gravity, double p_step, double p_horizon, double p_grab_speed_y, int64_t p_mask, const TypedArray<RID> &p_exclude);

	// settling
	void begin_adapt(double p_impact, double p_scale, double p_hang_blend);
	double adapt_progress(double p_time, double p_hang_blend, bool p_hanging) const;
	bool ready_for_input(double p_time, double p_hang_blend, bool p_hanging) const { return !p_hanging || p_time >= p_hang_blend + adapt_len; }
	Vector3 settle_offset(double p_time, double p_hang_blend, bool p_hanging) const;
	void advance_settling(double p_time);
	void start_slip(double p_time);
	void age_slip(double p_delta) { slip_age += p_delta; }
	double slip_dip() const;
	double landing(double p_time) const;
	double get_slip_age() const { return slip_age; }
	double get_adapt_len() const { return adapt_len; }
	Dictionary get_regrip() const;

	// shimmy: {ledge, want}
	Dictionary shimmy(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_input, bool p_ready, double p_delta, int64_t p_mask, const TypedArray<RID> &p_exclude);
	void set_shimmy_lift(double p_lift) { shimmy_lift = p_lift; }
	double get_shimmy_lift() const { return shimmy_lift; }
	void settle_shimmy_lift(double p_delta);

	// the body's movement: {twist, roll, bob, yaw, depth, lateral, head, nod}
	Dictionary hang_motion(double p_delta, double p_want, const Vector3 &p_right, const Vector3 &p_ledge_point, bool p_active, double p_time, double p_hang_blend, bool p_hanging);
	Dictionary get_motion() const;
	void clear_motion(); // the climb is over: the movement and the look start from nothing next time

	// the hint of the reach and the look that goes with a direction held
	void update_hint(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_input, bool p_ready, bool p_allowed, bool p_jump_held, const Vector3 &p_body, int64_t p_mask, const TypedArray<RID> &p_exclude, double p_delta);
	Dictionary hint_hand_ledges(const Dictionary &p_ledge) const;
	double get_hint_amount() const { return hint_amount; }
	StringName get_hint_side() const { return StringName(hint_side_now == 0 ? "left" : "right"); }
	double get_look_mult() const { return look_mult; }

	// the hop
	void hop_begin(const Dictionary &p_ledge, const Dictionary &p_to, const Vector2 &p_direction, const Vector3 &p_body);
	// {ledge, position, done}
	Dictionary hop_step(double p_delta, double p_hang_drop, double p_hang_back, double p_stance_rate);
	Dictionary hop_hand_ledges() const;
	Dictionary get_hop_to() const { return hop_to; }
	Vector2 get_hop_dir() const { return hop_dir; }
	double get_hop_t() const { return hop_t; }

	double hand_lift(const StringName &p_side, bool p_hopping, bool p_hanging, double p_time) const;

	// the pull-up
	void pull_begin(bool p_reverse);
	void clear_pull();
	void pull_update(double p_delta, double p_weight, const Dictionary &p_shoulders, const Dictionary &p_targets, const Dictionary &p_hold_targets, double p_arm_reach, double p_floor_y, const Vector3 &p_normal);
	void pull_look(bool p_reverse, double p_along, double p_delta);
	Vector3 pull_position(const Vector3 &p_from, const Vector3 &p_origin, const Vector3 &p_off, const Vector3 &p_normal, const Vector3 &p_top, double p_time, double p_at, double p_length) const;
	double pull_lean(bool p_reverse, double p_at, double p_length, double p_body_y, double p_ledge_y, double p_shoulder_height) const;
	double get_slide_asked() const { return slide_asked; }
	double get_drop_asked() const { return drop_asked; }
	double get_lean_asked() const { return lean_asked; }
	double get_mantle_pull() const { return mantle_pull; }

	// {targets, hold_targets, feet, foot_targets, knee_way, knee_ways, foot_weight}
	Dictionary place(const Dictionary &p_state, const Dictionary &p_ledge, const Dictionary &p_hand_ledges, const Dictionary &p_shoulders, double p_hook, double p_drop, double p_slide) const;
};

} // namespace godot

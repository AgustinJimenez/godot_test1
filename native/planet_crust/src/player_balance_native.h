#pragma once

// actors/player/climb/player_balance.gd in native code (PlayerBalance): walking carefully on a narrow platform (a beam, a pipe, a ledge). When the ground under the
// feet falls away on both sides the player slows down (no sprinting) and stretches the arms out sideways to balance (the hand IK of the climb module, so it works
// with any walk clip). Driven by PlayerClimb while it is FREE; `balancing` tells the others. The Player and the hand IK stay GDScript objects: read and set
// through their properties.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace godot {

class Object;

class PlayerBalance : public RefCounted {
	GDCLASS(PlayerBalance, RefCounted)

protected:
	static void _bind_methods();

public:
	static constexpr double SIDE_PROBE = 0.45; // m to each side of the feet where ground is looked for
	static constexpr double VOID_DEPTH = 0.6; // m under the feet that counts as "no ground" at the side
	static constexpr double SLOW_SPEED = 1.1; // m/s walk speed on a narrow platform
	static constexpr double ARM_SPREAD = 0.75; // m each hand goes out from the body
	static constexpr double ARM_HEIGHT = 1.35; // m above the feet
	static constexpr double ARM_RATE = 6.0; // 1/s the arms go out and come back
	static constexpr double EDGE_PROBE = 0.28; // m from the feet to the side where the ground is looked for: none there, and the keys push that way, is a push off the beam
	static constexpr double COMMIT_TIME = 0.5; // s a push off the beam is fought; held longer it commits and the body falls
	static constexpr double WOBBLE_RISE = 6.0; // 1/s the flail grows while the push is held against the edge
	static constexpr double WOBBLE_FALL = 2.5; // 1/s it dies away once the push stops (the body has caught itself)
	static constexpr double WOBBLE_RATE = 11.0; // rad/s of the flail
	static constexpr double HOLD_TIME = 0.25; // s the narrow reading must last (a seam in the floor is not a beam)
	static constexpr double TURN_RATE = 140.0 * 3.14159265358979323846 / 180.0; // rad/s the body pivots on the beam (a reversal takes about 1.3 s)
	static constexpr double TURN_WALK_FROM = 18.0 * 3.14159265358979323846 / 180.0; // the turn left above which the walk starts to slow ...
	static constexpr double TURN_WALK_TO = 50.0 * 3.14159265358979323846 / 180.0; // ... and above which the body stands and pivots

	bool balancing = false;
	bool turn_enabled = true; // on a beam the body faces the way it goes and pivots on the spot to turn (the camera does not move with it)
	bool turning = false; // the body is pivoting now (it stands: the walk waits for the turn)
	int64_t turns_made = 0;
	bool edge_catch_enabled = true; // pushing toward the void off a beam: for COMMIT_TIME the body fights for its balance, a held push then commits to the fall
	double wobble = 0.0; // 0..1 how hard the body is fighting for its balance (the arms' flail)
	int64_t wobbles_made = 0; // stumbles begun (for the lab)
	double wobble_peak = 0.0;
	double arm_weight = 0.0;

	static double turn_rate() { return TURN_RATE; }

	Ref<PlayerBalance> setup(Object *p_player, Object *p_hands);
	void reset();
	void update(double p_delta);

	bool get_balancing() const { return balancing; }
	void set_balancing(bool p_value) { balancing = p_value; }
	bool get_turn_enabled() const { return turn_enabled; }
	void set_turn_enabled(bool p_value) { turn_enabled = p_value; }
	bool get_turning() const { return turning; }
	void set_turning(bool p_value) { turning = p_value; }
	int64_t get_turns_made() const { return turns_made; }
	void set_turns_made(int64_t p_value) { turns_made = p_value; }
	bool get_edge_catch_enabled() const { return edge_catch_enabled; }
	void set_edge_catch_enabled(bool p_value) { edge_catch_enabled = p_value; }
	double get_wobble() const { return wobble; }
	void set_wobble(double p_value) { wobble = p_value; }
	int64_t get_wobbles_made() const { return wobbles_made; }
	void set_wobbles_made(int64_t p_value) { wobbles_made = p_value; }
	double get_wobble_peak() const { return wobble_peak; }
	void set_wobble_peak(double p_value) { wobble_peak = p_value; }
	double get_arm_weight() const { return arm_weight; }
	void set_arm_weight(double p_value) { arm_weight = p_value; }

private:
	Object *player_ = nullptr;
	Object *hands_ = nullptr;
	double walk_speed_ = 0.0;
	double sprint_speed_ = 0.0;
	double narrow_time_ = 0.0;
	double wide_time_ = 0.0;
	double wobble_time_ = 0.0;
	double push_held_ = 0.0;
	bool committed_ = false;

	double turn(double p_delta);
	bool pushing_off() const;
	bool is_narrow() const;
	void place_arms();
};

} // namespace godot

#pragma once

// actors/player/player_ledge_nudge.gd in native code: Foot IK v2 only plants feet on small steps; when a resting foot has no ground within reach the
// character walks, slowly, away from the void until both feet have ground. The legs play the walk clip for that direction, so the feet STEP instead of
// the body sliding on planted feet. Static, no state (the state lives in the v2 modifier's ledge object). The Player stays GDScript, so it is read
// through its properties.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace godot {

class Object;

class PlayerLedgeNudgeNative : public RefCounted {
	GDCLASS(PlayerLedgeNudgeNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static constexpr double SPEED = 1.6; // m/s of the walk back to the safe zone

	// True when v2 owns the ledge decision this frame (false: v2 not installed, the player falls back to the v1-driven nudge).
	static bool nudge(Object *p_player, double p_delta);
	// The speed the walk clip is chosen from: the safe-zone walk while it lasts.
	static double speed(Object *p_player, double p_ground_speed);
	// The move direction the walk clip is chosen from.
	static Vector2 input(Object *p_player, const Vector2 &p_move_input);
};

} // namespace godot

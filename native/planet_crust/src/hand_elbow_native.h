#pragma once

// The elbow search of actors/player/climb/hand_hold_ik_modifier.gd (`_best_elbow`) in native code: the right arm's elbow is placed where the shoulder, the elbow
// and the wrist all stay inside what a body does. 72 candidate places round the circle the elbow can lie on, each costed against the arm's limits, the
// way the hand points, the usual pole and last frame's choice. Static, no state: the modifier keeps `_elbow_direction` and `debug_arm_cost`.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class HandElbowNative : public RefCounted {
	GDCLASS(HandElbowNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static constexpr double ARM_BACK_MAX = 30.0; // degrees the upper arm may go behind the chest's front
	static constexpr double ARM_UP_MAX = 75.0; // degrees above the horizontal
	static constexpr double ARM_OUT_MAX = 85.0; // degrees out to the side from the chest's front-to-back plane
	static constexpr double ARM_ACROSS_MAX = 30.0; // degrees across the chest
	static constexpr double ARM_WRIST_MAX = 30.0; // degrees the forearm may be off the way the hand points
	static constexpr double ELBOW_FOLLOW = 0.5; // how far the elbow goes toward the best place each frame (it does not jump)

	// `front` / `up` are the chest's own frame (skeleton space), `aim_local` the way the fingers point in skeleton space (zero: not used), `last_direction`
	// last frame's choice (zero: none). Returns {"elbow": Vector3, "direction": Vector3 (to keep as the next `last_direction`), "cost": float}.
	static Dictionary best_elbow(const Vector3 &p_root, const Vector3 &p_wrist, double p_upper_length, double p_lower_length, const Vector3 &p_way,
			const Vector3 &p_solver_elbow, const Vector3 &p_front, const Vector3 &p_up, const Vector3 &p_aim_local, const Vector3 &p_last_direction);
};

} // namespace godot

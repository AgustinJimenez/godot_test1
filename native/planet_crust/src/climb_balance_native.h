#pragma once

// Balancing on narrow platforms (task 109), in native code: the ray probes that read a beam (void on both sides of the feet, along one of the body's two axes) and a push toward its edge, and where the arms go
// to balance and to flail. actors/player/climb/player_balance.gd keeps the state (balancing, wobble, the walk speeds) and calls these; they are pure functions of what they are given.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbBalanceNative : public RefCounted {
	GDCLASS(ClimbBalanceNative, RefCounted)

protected:
	static void _bind_methods();

public:
	// ground under the feet but none `p_side_probe` m to either side, along the body's right or its forward axis
	static bool is_narrow(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_axis_x, const Vector3 &p_axis_z, double p_side_probe, double p_void_depth, int64_t p_mask, const TypedArray<RID> &p_exclude);
	// `p_wish` (the way the keys ask, in the world) pushes toward a side of the narrow axis where there is no ground `p_edge_probe` m from the feet
	static bool pushing_off(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_axis_x, const Vector3 &p_axis_z, const Vector3 &p_wish, double p_side_probe, double p_void_depth, double p_edge_probe, int64_t p_mask, const TypedArray<RID> &p_exclude);
	// {left, right}: the hands' targets, out to the sides at `p_height`, wheeling against each other with `p_wobble` * sin(`p_phase`)
	static Dictionary arms(const Vector3 &p_feet, const Vector3 &p_right, const Vector3 &p_forward, double p_spread, double p_height, double p_ahead, double p_wobble, double p_phase);
};

} // namespace godot

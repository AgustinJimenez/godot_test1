#pragma once

// Free climbing on a wall of holds (task 109), in native code: actors/player/climb/climb_wall.gd is the script face of it. Every Node3D in the group `climb_hold` is a hold, its +Z the way out of the wall.
// The hands sit on two holds; the stick picks the next hold for one hand, alternating hands, and the body follows the hands. The holds are read from the nodes (by object id) every frame, so a hold
// that moves is followed. PlayerClimb (GDScript) gives the input and the player's place, and writes what comes back (the body's place, the hands' and feet's targets) to the node and the IK.

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class ClimbWallNative : public RefCounted {
	GDCLASS(ClimbWallNative, RefCounted)

	std::vector<uint64_t> holds;
	Vector3 wall_normal = Vector3(0, 0, 1);
	uint64_t hand_hold[2] = { 0, 0 }; // 0 left, 1 right
	int moving = -1;
	Vector3 from;
	uint64_t to_hold = 0;
	double t = 0.0;
	int next_hand = 1;
	double shoulder_back = 0.3, knee_side = 0.9, knee_into = 0.25;

	static Node3D *node(uint64_t p_id);
	static Vector3 at(uint64_t p_id);
	Node3D *nearest(const Vector3 &p_point, uint64_t p_skip, double p_radius) const;
	uint64_t pick(const Vector2 &p_input, int p_side, const Vector3 &p_player, double p_hang_drop) const;
	Vector3 hand_position(int p_side) const;
	Vector3 body_anchor(double p_hang_drop) const;
	void start_move(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop);

protected:
	static void _bind_methods();

public:
	void setup(double p_shoulder_back, double p_knee_side, double p_knee_into);
	// the holds in the tree (`p_nodes` the group's nodes) and the catch of two near the hands' rest spot; false when none is close enough
	bool begin(const Vector3 &p_player, const Array &p_nodes);
	// {position, hands: {left, right}, feet: {side: target}, knee_way, knee_ways, foot_weight}: the body's new place and where the limbs go
	Dictionary update(double p_delta, const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop);
	bool at_top(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) const;
	bool pick_blocked(const Vector2 &p_input, const Vector3 &p_player, double p_hang_drop) const;
	Vector3 get_normal() const { return wall_normal; }
	int hold_count() const { return (int)holds.size(); }
};

} // namespace godot

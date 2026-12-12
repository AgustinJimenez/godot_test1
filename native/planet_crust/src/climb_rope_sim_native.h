#pragma once

// A rope with physics (task 109): a verlet chain hanging from an anchor, one end free (or the rope pinned to the hands of a body that swings on it). It is pushed out of the body's capsule, lies on the floor,
// keeps its length. ClimbRopeSwing (script) feeds it the body and draws the tube it returns.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_int64_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace godot {

class ClimbRopeSimNative : public RefCounted {
	GDCLASS(ClimbRopeSimNative, RefCounted)

	std::vector<Vector3> p, q;
	std::vector<uint64_t> bodies; // the chain's physics bodies (object ids), when the rope is a Jolt chain
	double body_half = 0.2;
	Vector3 anchor;
	double segment = 0.25;

protected:
	static void _bind_methods();

public:
	void setup(const Vector3 &p_anchor, double p_length, int p_nodes);
	// `p_pin` the node held at `p_pin_pos` (-1: none); the body's capsule (`p_cap_a`..`p_cap_b`, radius) pushes the nodes out when `p_body_on`
	void step(double p_delta, int p_pin, const Vector3 &p_pin_pos, bool p_body_on, const Vector3 &p_cap_a, const Vector3 &p_cap_b, double p_cap_radius, double p_floor_y, double p_gravity);
	PackedVector3Array positions() const;
	void set_positions(const PackedVector3Array &p_positions);
	void set_bodies(const PackedInt64Array &p_ids, double p_segment_length); // the rope is these RigidBody3D segments, top to bottom
	void sync_from_bodies(); // the nodes (the top of each segment, then the bottom of the last) from the bodies' transforms
	// the body's capsule `p_feet` + 0.4 .. 1.4 pushes the segments out by a force (m/s^2 at full depth), except the segments within `p_skip` of `p_held` (-1: none)
	void push_by(const Vector3 &p_feet, double p_radius, double p_accel, int p_held, int p_skip);
	void wake_all();
	bool any_awake() const; // the nodes come from outside (a chain of physics bodies): `nearest` and `tube` then work on them
	Dictionary nearest(const Vector3 &p_point) const; // {index, position, distance}
	Dictionary tube(double p_radius, int p_sides) const; // {vertices, normals, indices}
};

} // namespace godot

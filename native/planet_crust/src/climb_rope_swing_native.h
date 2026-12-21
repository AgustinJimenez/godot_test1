#pragma once

// actors/player/climb/climb_rope_swing.gd in native code (ClimbRopeSwing): a rope to swing on (task 109). It hangs `length` below this node (the anchor, in the
// group `rope_swing`). By default it is a chain of Jolt rigid bodies (`use_bodies`): capsule segments joined by ball joints from a fixed anchor, so the engine's
// own solver makes it hang, swing and lie on the floor. It is on its own collision layer (it meets the world, not the player's capsule: the body pushes the
// segments aside by impulses instead, so a rope never blocks or jams the player). While the climb swings on it, a kinematic body at the hands is joined to the
// segment there, and the hands drag the rope. Without bodies (`use_bodies` false) it is the C++ chain (`ClimbRopeSimNative`: a verlet chain). Either way the tube it
// is drawn as and the nearest point to the hands come from the native class.

#include "climb_rope_sim_native.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/pin_joint3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <vector>

namespace godot {

class ClimbRopeSwing : public Node3D {
	GDCLASS(ClimbRopeSwing, Node3D)

protected:
	static void _bind_methods();

public:
	static constexpr uint32_t ROPE_LAYER = 1u << 19; // the physics layer the rope's bodies are on (layer 20): they collide with the world (layer 1), not with the player

	double length = 3.0;
	double thickness = 0.03;
	Color color = Color(0.9f, 0.76f, 0.3f); // the rope's colour (a yellowish hemp)
	double floor_y = 0.0; // the floor the verlet rope lies on (the bodies meet the real floor)
	double body_radius = 0.52; // m the player's body pushes the rope out to (the capsule's own radius is about 0.3)
	bool use_bodies = true; // Jolt bodies and joints (false: the C++ verlet chain)
	double segment_length = 0.4; // m of one body of the chain
	double segment_mass = 0.15;

	ClimbRopeSwing();

	void _ready() override;
	void _physics_process(double p_delta) override;

	// The nodes of the rope now (world space), whichever way it is simulated.
	PackedVector3Array positions();
	// {index, position, distance}: the point of the rope nearest to `point`.
	Dictionary nearest_point(const Vector3 &p_point);
	// Holds node `index` of the rope at `position` (the hands of the body that swings on it).
	void pin(int p_index, const Vector3 &p_position);
	// The rope's node `distance` m from the anchor (the hands' place when the body has climbed there).
	int index_for(double p_distance) const;
	void unpin();

#define CRS_ACCESS(T, N) \
	T get_##N() const { return N; } \
	void set_##N(const T &p_value) { N = p_value; }
	CRS_ACCESS(double, length)
	CRS_ACCESS(double, thickness)
	CRS_ACCESS(Color, color)
	CRS_ACCESS(double, floor_y)
	CRS_ACCESS(double, body_radius)
	CRS_ACCESS(bool, use_bodies)
	CRS_ACCESS(double, segment_length)
	CRS_ACCESS(double, segment_mass)
#undef CRS_ACCESS

private:
	Ref<ClimbRopeSimNative> sim_;
	Ref<ArrayMesh> mesh_;
	MeshInstance3D *instance_ = nullptr;
	int pin_ = -1;
	bool ready_sim_ = false;
	Vector3 pin_position_;
	std::vector<RigidBody3D *> segments_;
	StaticBody3D *anchor_body_ = nullptr;
	AnimatableBody3D *hand_body_ = nullptr;
	PinJoint3D *hand_joint_ = nullptr;
	int hand_segment_ = -1;
	ObjectID player_id_;
	bool asleep_drawn_ = false;
	Vector3 pin_offset_; // from the hands to the rope's own axis at the segment held: the hand body starts on the rope and slides onto the hands
	double pin_age_ = 0.0;

	void ensure();
	void build_chain();
	void follow_pin();
	void rebuild();
};

} // namespace godot

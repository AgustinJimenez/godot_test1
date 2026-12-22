#pragma once

// The two voxel planet demos (were tests/manual/voxel/real_planet.gd and voxel_walk.gd, task 096). Both need the engine with the voxel module
// (E:\Godot\double\src\bin) and the double planet_crust library. The module's classes are driven by name.

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>

namespace godot {

// REAL lines: the load, a flight over the planet, a ball dropped on it, frame times and memory.
class VoxelRealPlanet : public Node3D {
	GDCLASS(VoxelRealPlanet, Node3D)

	Node *terrain = nullptr;
	Camera3D *cam = nullptr;
	RigidBody3D *ball = nullptr;
	Variant gen;
	double radius = 6371000.0, secs = 20.0, speed = 60.0, altitude = 700.0, scale = 1.0, t = 0.0, loaded_at = -1.0, stable = 0.0, ground = 0.0;
	int64_t lods = 12, view = 4096, seed = 1337, lattice = 2;
	bool ball_on = true;
	String shot;
	Vector3 up = Vector3(0, 1, 0), forward = Vector3(0, 0, -1);
	PackedFloat64Array samples;

	void pick_land(Object *p_noise);
	void place_camera();
	void drop_ball();
	void report();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
};

// WALK lines: the real player on the voxel planet. The terrain is not turned: the noise is asked through a rotation that puts a land spot at +Y.
class VoxelWalk : public Node3D {
	GDCLASS(VoxelWalk, Node3D)

	double radius = 6371000.0, ground = 0.0, secs = 60.0, fly = 0.0, t = 0.0, stable = 0.0, loaded_at = -1.0, walk_t0 = -1.0, dig_y = 0.0, dig_at = -1.0, mem0 = 0.0,
		   next_report = 60.0, min_above = 0.0, worst_above = 0.0, worst_frame = 0.0;
	int64_t lods = 12, view = 2048, lattice = 2, seed = 1337, exact_lods = 1, mid_lods = 3, lattice_far = 4, on_floor = 0, frames = 0, slow = 0;
	bool native_gen = false, caves = false, dig = false, seams = false, dig_many = false, jump = false, did_special = false, visit = false;
	String shot;
	Variant noise, gen;
	Basis frame;
	Node *terrain = nullptr;
	Node3D *anchor = nullptr; // the voxel viewer follows this (the player once there)
	CharacterBody3D *player = nullptr;
	Vector3 start, cave_at;
	PackedStringArray hitches;

	Vector3 pick_land();
	double ground_height_at(const Vector3 &p_world) const;
	double ground_above(const Vector3 &p_world) const;
	void spawn_player();
	void report();
	void find_cave();
	void seam_check();
	void dig_many_holes();
	void probe_gap(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_at);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

} // namespace godot

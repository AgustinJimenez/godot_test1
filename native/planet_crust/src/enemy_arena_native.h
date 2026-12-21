#pragma once

// Native port of levels/enemy_arena.gd: a playable field to fight enemies in (the real Player with weapons, ammo and bandages, a navmesh over open ground with some
// cover, and a spawner for each kind: zombies, wolves, boars, bears and deer).
// Command line: --focus=<enemy id> --capture=<png> --capture-frame=<n> (a screenshot beside the first enemy of that kind), --rush (every enemy hunts the player and
// fps and health are logged every 2 s).

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

namespace godot {

class EnemyArena : public Node3D {
	GDCLASS(EnemyArena, Node3D)

	Node3D *player = nullptr;
	String capture;
	int64_t capture_frame = 300;
	String focus;
	Camera3D *camera = nullptr;
	int64_t frame = 0;
	bool rush = false;

	void build_world();
	void finish_setup();
	void give_items();
	void spawn_group(const Vector3 &p_position, const PackedStringArray &p_ids, const PackedFloat32Array &p_weights, int p_count, double p_radius, bool p_alerted = false);
	void spawners();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	Node3D *get_player() const { return player; }
};

} // namespace godot

#pragma once

// Native ports of systems/enemies/enemy_spawner.gd and planet_enemies.gd (they were GDScript).

#include "enemy_native.h"
#include "game_items_native.h"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <cmath>

namespace godot {

class EnemySpawner : public Node3D {
	GDCLASS(EnemySpawner, Node3D)

public:
	Array defs; // Array[EnemyDef]
	PackedFloat32Array weights;
	int max_alive = 6;
	int spawn_at_start = 3;
	double spawn_radius = 30.0;
	double min_player_distance = 14.0;
	double respawn_seconds = 25.0;
	double despawn_distance = 110.0;
	int ground_mask = 1;
	bool start_alerted = false;
	Array alive; // Array[Enemy]
	double _timer = 0.0;

protected:
	static void _bind_methods();

public:
#define SP(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	SP(defs, Array)
	SP(weights, PackedFloat32Array)
	SP(max_alive, int)
	SP(spawn_at_start, int)
	SP(spawn_radius, double)
	SP(min_player_distance, double)
	SP(respawn_seconds, double)
	SP(despawn_distance, double)
	SP(ground_mask, int)
	SP(start_alerted, bool)
	SP(alive, Array)
#undef SP
	void _ready() override;
	void _physics_process(double p_delta) override;
	Ref<EnemyDef> _pick_def();
	Enemy *spawn_one();
	void _drop_loot(const Array &p_drops, const Vector3 &p_where);
};

class PlanetEnemies : public Node {
	GDCLASS(PlanetEnemies, Node)

public:
	enum Biome { BEACH, MEADOW, FOREST, ROCKY, SNOW, MARSH, DESERT };

	ObjectID planet_id;
	int max_enemies = 14;
	double spawn_min = 55.0;
	double spawn_max = 150.0;
	double despawn_distance = 230.0;
	double spawn_interval = 2.0;
	double zombie_day_weight = 0.35;
	double zombie_night_weight = 3.0;
	Array enemies; // Array[Enemy]
	Dictionary _defs;
	double _timer = 0.0;
	Vector3 _last_player = Vector3(INFINITY, INFINITY, INFINITY);
	Ref<RandomNumberGenerator> _rng;
	double _shot_timer = 0.0;
	bool _enabled = false;

protected:
	static void _bind_methods();

public:
	Object *get_planet() const;
	void set_planet(Object *p_planet);
#define PE(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	PE(max_enemies, int)
	PE(spawn_min, double)
	PE(spawn_max, double)
	PE(despawn_distance, double)
	PE(spawn_interval, double)
	PE(zombie_day_weight, double)
	PE(zombie_night_weight, double)
	PE(enemies, Array)
#undef PE
	void _ready() override;
	void _on_planet_loaded();
	void _physics_process(double p_delta) override;
	void _follow_recentring(Node3D *p_player);
	double _night() const;
	Enemy *spawn_near(Node3D *p_player, bool p_with_zombies = true);
	String _pick(int p_biome, double p_night, bool p_with_zombies = true);
	void _drop_loot(const Array &p_drops, const Vector3 &p_where);
};

} // namespace godot

VARIANT_ENUM_CAST(godot::PlanetEnemies::Biome);

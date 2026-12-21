#include "enemy_spawners_native.h"
#include "zombie_appearance_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

#define BIND_PROP(CLASS, NAME, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CLASS::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CLASS::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);


// ---------------------------------------------------------------------------------------------------------
// EnemySpawner

void EnemySpawner::_bind_methods() {
	ADD_SIGNAL(MethodInfo("spawned", PropertyInfo(Variant::OBJECT, "enemy", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "Enemy")));
	BIND_PROP(EnemySpawner, defs, PropertyInfo(Variant::ARRAY, "defs", PROPERTY_HINT_TYPE_STRING, "24/17:EnemyDef"))
	BIND_PROP(EnemySpawner, weights, PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "weights"))
	BIND_PROP(EnemySpawner, max_alive, PropertyInfo(Variant::INT, "max_alive"))
	BIND_PROP(EnemySpawner, spawn_at_start, PropertyInfo(Variant::INT, "spawn_at_start"))
	BIND_PROP(EnemySpawner, spawn_radius, PropertyInfo(Variant::FLOAT, "spawn_radius"))
	BIND_PROP(EnemySpawner, min_player_distance, PropertyInfo(Variant::FLOAT, "min_player_distance"))
	BIND_PROP(EnemySpawner, respawn_seconds, PropertyInfo(Variant::FLOAT, "respawn_seconds"))
	BIND_PROP(EnemySpawner, despawn_distance, PropertyInfo(Variant::FLOAT, "despawn_distance"))
	BIND_PROP(EnemySpawner, ground_mask, PropertyInfo(Variant::INT, "ground_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS))
	BIND_PROP(EnemySpawner, start_alerted, PropertyInfo(Variant::BOOL, "start_alerted"))
	ClassDB::bind_method(D_METHOD("get_alive"), &EnemySpawner::get_alive);
	ClassDB::bind_method(D_METHOD("set_alive", "value"), &EnemySpawner::set_alive);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "alive", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_alive", "get_alive");
	ClassDB::bind_method(D_METHOD("spawn_one"), &EnemySpawner::spawn_one);
	ClassDB::bind_method(D_METHOD("_drop_loot", "drops", "where"), &EnemySpawner::_drop_loot);
}

void EnemySpawner::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	for (int i = 0; i < spawn_at_start; i++) {
		spawn_one();
	}
}

void EnemySpawner::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Array kept;
	for (int i = 0; i < alive.size(); i++) {
		Enemy *enemy = Object::cast_to<Enemy>(alive[i]);
		if (enemy != nullptr && enemy->state != Enemy::DEAD) {
			kept.push_back(enemy);
		}
	}
	alive = kept;
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	if (player != nullptr) {
		Array copy = alive.duplicate();
		for (int i = 0; i < copy.size(); i++) {
			Enemy *enemy = Object::cast_to<Enemy>(copy[i]);
			if ((double)enemy->get_global_position().distance_to(player->get_global_position()) > despawn_distance) {
				alive.erase(enemy);
				enemy->queue_free();
			}
		}
	}
	if (alive.size() >= max_alive) {
		_timer = 0.0;
		return;
	}
	_timer += p_delta;
	if (_timer >= respawn_seconds) {
		_timer = 0.0;
		spawn_one();
	}
}

Ref<EnemyDef> EnemySpawner::_pick_def() {
	if (defs.is_empty()) {
		return Ref<EnemyDef>();
	}
	double total = 0.0;
	for (int i = 0; i < defs.size(); i++) {
		total += i < weights.size() ? (double)weights[i] : 1.0;
	}
	double roll = UtilityFunctions::randf() * total;
	for (int i = 0; i < defs.size(); i++) {
		roll -= i < weights.size() ? (double)weights[i] : 1.0;
		if (roll <= 0.0) {
			return Ref<EnemyDef>(defs[i]);
		}
	}
	return Ref<EnemyDef>(defs[defs.size() - 1]);
}

// One enemy now, on a clear patch of ground out of the player's way. Null when no place was found.
Enemy *EnemySpawner::spawn_one() {
	Ref<EnemyDef> def = _pick_def();
	if (def.is_null()) {
		return nullptr;
	}
	const Vector3 up = get_global_transform().basis.get_column(1).normalized();
	const Vector3 forward_ref = Math::abs(up.dot(Vector3(0, 0, -1))) < 0.9f ? Vector3(0, 0, -1) : Vector3(1, 0, 0);
	const Vector3 side = up.cross(forward_ref).normalized();
	const Vector3 forward = side.cross(up);
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	for (int attempt = 0; attempt < 12; attempt++) {
		const double angle = UtilityFunctions::randf() * Math_TAU;
		const double reach = std::sqrt(UtilityFunctions::randf()) * spawn_radius;
		const Vector3 guess = get_global_position() + (side * (real_t)std::cos(angle) + forward * (real_t)std::sin(angle)) * (real_t)reach;
		const Vector3 from = guess + up * 40.0f;
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from, guess - up * 80.0f, (uint32_t)ground_mask);
		const Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(query);
		if (hit.is_empty() || ((Vector3)hit["normal"]).dot(up) < 0.6f) {
			continue;
		}
		const Vector3 point = hit["position"];
		if (player != nullptr && (double)point.distance_to(player->get_global_position()) < min_player_distance) {
			continue;
		}
		Enemy *enemy = EnemyFactory::spawn(def, (int)UtilityFunctions::randi());
		get_parent()->add_child(enemy);
		enemy->set_global_position(point + up * 0.05f);
		enemy->rotate(up, (real_t)(UtilityFunctions::randf() * Math_TAU));
		enemy->home = enemy->get_global_position();
		enemy->connect("loot_dropped", Callable(this, "_drop_loot"));
		alive.push_back(enemy);
		if (start_alerted && player != nullptr) {
			enemy->receive_alert(player, player->get_global_position());
		}
		emit_signal("spawned", enemy);
		return enemy;
	}
	return nullptr;
}

void EnemySpawner::_drop_loot(const Array &p_drops, const Vector3 &p_where) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://levels/props/item_pickup.tscn");
	for (int i = 0; i < p_drops.size(); i++) {
		const Dictionary drop = p_drops[i];
		ItemPickup *pickup = scene.is_valid() ? Object::cast_to<ItemPickup>(scene->instantiate()) : nullptr;
		if (pickup == nullptr) {
			continue;
		}
		pickup->item = Ref<Item>(drop["item"]);
		pickup->count = (int)drop["count"];
		get_tree()->get_current_scene()->add_child(pickup);
		pickup->set_global_position(p_where + Vector3((real_t)UtilityFunctions::randf_range(-0.4, 0.4), 0.25f, (real_t)UtilityFunctions::randf_range(-0.4, 0.4)));
	}
}

// ---------------------------------------------------------------------------------------------------------
// PlanetEnemies

namespace {
// id -> weight by biome (the zombies are added by night).
Dictionary biome_weights(int p_biome) {
	Dictionary d;
	switch (p_biome) {
		case PlanetEnemies::BEACH:
			d["boar"] = 1.0;
			break;
		case PlanetEnemies::FOREST:
			d["wolf"] = 3.0;
			d["boar"] = 3.0;
			d["bear"] = 1.0;
			d["deer"] = 2.0;
			break;
		case PlanetEnemies::ROCKY:
			d["bear"] = 2.0;
			d["wolf"] = 1.5;
			break;
		case PlanetEnemies::SNOW:
			d["wolf"] = 2.5;
			d["bear"] = 0.7;
			break;
		case PlanetEnemies::MARSH:
			d["boar"] = 2.0;
			break;
		case PlanetEnemies::DESERT:
			d["wolf"] = 0.4;
			break;
		default: // MEADOW
			d["deer"] = 4.0;
			d["boar"] = 1.0;
			d["wolf"] = 1.0;
			break;
	}
	return d;
}
} // namespace

void PlanetEnemies::_bind_methods() {
	BIND_ENUM_CONSTANT(BEACH);
	BIND_ENUM_CONSTANT(MEADOW);
	BIND_ENUM_CONSTANT(FOREST);
	BIND_ENUM_CONSTANT(ROCKY);
	BIND_ENUM_CONSTANT(SNOW);
	BIND_ENUM_CONSTANT(MARSH);
	BIND_ENUM_CONSTANT(DESERT);
	ADD_SIGNAL(MethodInfo("enemy_spawned", PropertyInfo(Variant::OBJECT, "enemy", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "Enemy")));
	ClassDB::bind_method(D_METHOD("get_planet"), &PlanetEnemies::get_planet);
	ClassDB::bind_method(D_METHOD("set_planet", "planet"), &PlanetEnemies::set_planet);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "planet", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "PlanetWorld"), "set_planet", "get_planet");
	BIND_PROP(PlanetEnemies, max_enemies, PropertyInfo(Variant::INT, "max_enemies"))
	BIND_PROP(PlanetEnemies, spawn_min, PropertyInfo(Variant::FLOAT, "spawn_min"))
	BIND_PROP(PlanetEnemies, spawn_max, PropertyInfo(Variant::FLOAT, "spawn_max"))
	BIND_PROP(PlanetEnemies, despawn_distance, PropertyInfo(Variant::FLOAT, "despawn_distance"))
	BIND_PROP(PlanetEnemies, spawn_interval, PropertyInfo(Variant::FLOAT, "spawn_interval"))
	BIND_PROP(PlanetEnemies, zombie_day_weight, PropertyInfo(Variant::FLOAT, "zombie_day_weight"))
	BIND_PROP(PlanetEnemies, zombie_night_weight, PropertyInfo(Variant::FLOAT, "zombie_night_weight"))
	ClassDB::bind_method(D_METHOD("get_enemies"), &PlanetEnemies::get_enemies);
	ClassDB::bind_method(D_METHOD("set_enemies", "value"), &PlanetEnemies::set_enemies);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "enemies", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_enemies", "get_enemies");
	ClassDB::bind_method(D_METHOD("spawn_near", "player", "with_zombies"), &PlanetEnemies::spawn_near, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("_on_planet_loaded"), &PlanetEnemies::_on_planet_loaded);
	ClassDB::bind_method(D_METHOD("_drop_loot", "drops", "where"), &PlanetEnemies::_drop_loot);
}

Object *PlanetEnemies::get_planet() const {
	return ObjectDB::get_instance(planet_id);
}

void PlanetEnemies::set_planet(Object *p_planet) {
	planet_id = p_planet != nullptr ? ObjectID(p_planet->get_instance_id()) : ObjectID();
}

void PlanetEnemies::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	_rng.instantiate();
	_rng->randomize();
	if (Object *planet = get_planet()) {
		// the zombie bodies take seconds to make: not during the planet's loading, but on a worker thread once it is up
		planet->connect("loaded", Callable(this, "_on_planet_loaded"));
	}
	if (OS::get_singleton()->has_environment("ENEMIES_NEAR")) { // (a check aid: spawn close, to look at them)
		spawn_min = 12.0;
		spawn_max = 28.0;
	}
	const char *ids[7] = { "zombie_walker", "zombie_runner", "zombie_brute", "wolf", "boar", "bear", "deer" };
	for (int i = 0; i < 7; i++) {
		_defs[String(ids[i])] = ResourceLoader::get_singleton()->load(String("res://systems/enemies/defs/") + ids[i] + ".tres");
	}
}

void PlanetEnemies::_on_planet_loaded() {
	_enabled = true;
	ZombieAppearance::prewarm_async();
}

void PlanetEnemies::_physics_process(double p_delta) {
	Object *planet = get_planet();
	if (planet == nullptr || !_enabled || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	// (a check aid: ENEMIES_SHOT=path saves a picture after ENEMIES_SHOT_AFTER seconds, then quits)
	OS *os = OS::get_singleton();
	if (os->has_environment("ENEMIES_SHOT")) {
		_shot_timer += p_delta;
		const double after = os->has_environment("ENEMIES_SHOT_AFTER") ? os->get_environment("ENEMIES_SHOT_AFTER").to_float() : 25.0;
		if (_shot_timer > after) {
			get_viewport()->get_texture()->get_image()->save_png(os->get_environment("ENEMIES_SHOT"));
			UtilityFunctions::print("PLANET_ENEMIES shot saved, alive ", enemies.size());
			get_tree()->quit();
		}
	}
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	if (player == nullptr) {
		return;
	}
	_follow_recentring(player);
	Array kept;
	for (int i = 0; i < enemies.size(); i++) {
		if (Enemy *enemy = Object::cast_to<Enemy>(enemies[i])) {
			kept.push_back(enemy);
		}
	}
	enemies = kept;
	Array copy = enemies.duplicate();
	for (int i = 0; i < copy.size(); i++) {
		Enemy *enemy = Object::cast_to<Enemy>(copy[i]);
		if (enemy->state != Enemy::DEAD && (double)enemy->get_global_position().distance_to(player->get_global_position()) > despawn_distance) {
			enemies.erase(enemy);
			enemy->queue_free();
		}
	}
	_timer += p_delta;
	if (_timer < spawn_interval) {
		return;
	}
	_timer = 0.0;
	int alive = 0;
	for (int i = 0; i < enemies.size(); i++) {
		if (Object::cast_to<Enemy>(enemies[i])->state != Enemy::DEAD) {
			alive++;
		}
	}
	if (alive < max_enemies) {
		spawn_near(player, ZombieAppearance::ready());
	}
}

// The world recentres when the player is 2 km out: the player is moved back, so everything near them must move the same way.
void PlanetEnemies::_follow_recentring(Node3D *p_player) {
	const Vector3 here = p_player->get_global_position();
	if (!std::isinf(_last_player.x)) {
		const Vector3 jump = here - _last_player;
		if (jump.length() > 400.0f) {
			for (int i = 0; i < enemies.size(); i++) {
				if (Enemy *enemy = Object::cast_to<Enemy>(enemies[i])) {
					enemy->set_global_position(enemy->get_global_position() + jump);
					enemy->home += jump;
				}
			}
		}
	}
	_last_player = here;
}

double PlanetEnemies::_night() const {
	Object *planet = get_planet();
	if (planet == nullptr) {
		return 0.0;
	}
	Object *air = Object::cast_to<Object>(planet->get("atmosphere"));
	if (air != nullptr && air->has_method("night_amount")) {
		return CLAMP((double)air->call("night_amount"), 0.0, 1.0);
	}
	return 0.0;
}

// One enemy on dry ground 55-150 m from the player, not in the line of its sight, of a kind that suits the place and the hour.
Enemy *PlanetEnemies::spawn_near(Node3D *p_player, bool p_with_zombies) {
	Object *planet = get_planet();
	if (planet == nullptr || p_player == nullptr) {
		return nullptr;
	}
	const double night = _night();
	for (int attempt = 0; attempt < 10; attempt++) {
		const double angle = _rng->randf() * Math_TAU;
		const double reach = Math::lerp(spawn_min, spawn_max, std::sqrt(_rng->randf()));
		const double x = (double)p_player->get_global_position().x + std::cos(angle) * reach;
		const double z = (double)p_player->get_global_position().z + std::sin(angle) * reach;
		const Dictionary ground = planet->call("ground_at", x, z, (double)p_player->get_global_position().y);
		if (ground.is_empty() || (bool)ground.get("wet", true)) {
			continue;
		}
		const int biome = (int)ground.get("biome", (int)MEADOW);
		const String id = _pick(biome, night, p_with_zombies);
		if (id.is_empty()) {
			continue;
		}
		Ref<EnemyDef> def = _defs.get(id, Variant());
		if (def.is_null()) {
			continue;
		}
		Enemy *enemy = EnemyFactory::spawn(def, (int)_rng->randi());
		add_child(enemy);
		enemy->set_global_position(Vector3((real_t)x, (real_t)((double)ground["y"] + 0.3), (real_t)z));
		enemy->rotate_y((real_t)(_rng->randf() * Math_TAU));
		enemy->home = enemy->get_global_position();
		enemies.push_back(enemy);
		enemy->connect("loot_dropped", Callable(this, "_drop_loot"));
		if (OS::get_singleton()->has_environment("ENEMIES_LOG")) {
			UtilityFunctions::print(vformat("PLANET_ENEMIES spawned %s biome %d night %.2f at %.0f m (%d alive)", id, (int)ground.get("biome", -1), night, reach, enemies.size()));
		}
		emit_signal("enemy_spawned", enemy);
		return enemy;
	}
	return nullptr;
}

String PlanetEnemies::_pick(int p_biome, double p_night, bool p_with_zombies) {
	Dictionary table = biome_weights(p_biome);
	if (p_with_zombies && p_biome != SNOW && p_biome != DESERT) {
		const double scale = Math::lerp(zombie_day_weight, zombie_night_weight, p_night);
		table["zombie_walker"] = 6.0 * scale;
		table["zombie_runner"] = 2.0 * scale;
		table["zombie_spitter"] = 1.2 * scale;
		table["zombie_brute"] = 0.7 * scale;
	}
	double total = 0.0;
	Array keys = table.keys();
	for (int i = 0; i < keys.size(); i++) {
		total += (double)table[keys[i]];
	}
	if (total <= 0.0) {
		return "";
	}
	double roll = _rng->randf() * total;
	for (int i = 0; i < keys.size(); i++) {
		roll -= (double)table[keys[i]];
		if (roll <= 0.0) {
			return keys[i];
		}
	}
	return "";
}

void PlanetEnemies::_drop_loot(const Array &p_drops, const Vector3 &p_where) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://levels/props/item_pickup.tscn");
	for (int i = 0; i < p_drops.size(); i++) {
		const Dictionary drop = p_drops[i];
		ItemPickup *pickup = scene.is_valid() ? Object::cast_to<ItemPickup>(scene->instantiate()) : nullptr;
		if (pickup == nullptr) {
			continue;
		}
		pickup->item = Ref<Item>(drop["item"]);
		pickup->count = (int)drop["count"];
		get_tree()->get_current_scene()->add_child(pickup);
		pickup->set_global_position(p_where + Vector3((real_t)_rng->randf_range(-0.4f, 0.4f), 0.3f, (real_t)_rng->randf_range(-0.4f, 0.4f)));
	}
}

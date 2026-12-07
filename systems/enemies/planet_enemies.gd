class_name PlanetEnemies
extends Node
## Enemies on the planet: a small population kept in a ring round the player, chosen by the biome
## under the spawn point and the time of day.
## Add it as a child of the PlanetWorld (`planet_lab.tscn -- --enemies` does) and set `planet`.
## Ground height, wetness and biome come from
## PlanetWorld.ground_at (no physics needed to place an enemy); the enemies themselves walk on the
## real tile colliders, steer with feelers (the planet
## has no navmesh), and are shifted with the world when it recentres every 2 km. Nothing is saved:
## they are made fresh, and removed when far.

signal enemy_spawned(enemy: Enemy)

## PlanetNoise biomes (planet_noise_native.cpp): beach, meadow, forest, rocky, snow, marsh, desert.
const BEACH := 0
const MEADOW := 1
const FOREST := 2
const ROCKY := 3
const SNOW := 4
const MARSH := 5
const DESERT := 6
const DEF_DIR := "res://systems/enemies/defs/"
## id -> weight by biome (the zombies are added by night, below).
const WEIGHTS: Dictionary = {
	BEACH: {"boar": 1.0},
	MEADOW: {"deer": 4.0, "boar": 1.0, "wolf": 1.0},
	FOREST: {"wolf": 3.0, "boar": 3.0, "bear": 1.0, "deer": 2.0},
	ROCKY: {"bear": 2.0, "wolf": 1.5},
	SNOW: {"wolf": 2.5, "bear": 0.7},
	MARSH: {"boar": 2.0},
	DESERT: {"wolf": 0.4},
}
const ZOMBIES: Dictionary = {
	"zombie_walker": 6.0, "zombie_runner": 2.0, "zombie_spitter": 1.2, "zombie_brute": 0.7
}

var planet: PlanetWorld
@export var max_enemies: int = 14
@export var spawn_min: float = 55.0
@export var spawn_max: float = 150.0
@export var despawn_distance: float = 230.0
@export var spawn_interval: float = 2.0
## How much of the population is the undead by day and by night (0..1 of the weights).
@export var zombie_day_weight: float = 0.35
@export var zombie_night_weight: float = 3.0

var enemies: Array[Enemy] = []
var _defs: Dictionary = {}
var _timer := 0.0
var _last_player := Vector3.INF
var _rng := RandomNumberGenerator.new()
var _shot_timer := 0.0
var _enabled := false


func _ready() -> void:
	_rng.randomize()
	if planet != null:
		# the zombie bodies take seconds to make: not during the planet's loading (it stretched from 6 to
		# 15 s), but on a worker thread once it is up
		planet.loaded.connect(_on_planet_loaded)
	if OS.has_environment("ENEMIES_NEAR"):  # (a check aid: spawn close, to look at them)
		spawn_min = 12.0
		spawn_max = 28.0
	for id: String in [
		"zombie_walker", "zombie_runner", "zombie_brute", "wolf", "boar", "bear", "deer"
	]:
		_defs[id] = load(DEF_DIR + id + ".tres") as EnemyDef


func _on_planet_loaded() -> void:
	_enabled = true
	ZombieAppearance.prewarm_async()


func _physics_process(delta: float) -> void:
	if planet == null or not _enabled:
		return
	# (a check aid: ENEMIES_SHOT=path saves a picture after ENEMIES_SHOT_AFTER seconds, then quits)
	if OS.has_environment("ENEMIES_SHOT"):
		_shot_timer += delta
		if (
			_shot_timer
			> float(
				(
					OS.get_environment("ENEMIES_SHOT_AFTER")
					if OS.has_environment("ENEMIES_SHOT_AFTER")
					else "25"
				)
			)
		):
			get_viewport().get_texture().get_image().save_png(OS.get_environment("ENEMIES_SHOT"))
			print("PLANET_ENEMIES shot saved, alive ", enemies.size())
			get_tree().quit()
	var player := get_tree().get_first_node_in_group(&"player") as Node3D
	if player == null:
		return
	_follow_recentring(player)
	enemies = enemies.filter(func(e: Enemy) -> bool: return is_instance_valid(e))
	for enemy: Enemy in enemies.duplicate():
		if (
			enemy.state != Enemy.State.DEAD
			and enemy.global_position.distance_to(player.global_position) > despawn_distance
		):
			enemies.erase(enemy)
			enemy.queue_free()
	_timer += delta
	if _timer < spawn_interval:
		return
	_timer = 0.0
	var alive := 0
	for enemy: Enemy in enemies:
		if enemy.state != Enemy.State.DEAD:
			alive += 1
	if alive < max_enemies:
		spawn_near(player, ZombieAppearance.ready())


## The world recentres when the player is 2 km out: the player is moved back, so everything near
## them must move the same way.
func _follow_recentring(player: Node3D) -> void:
	var here := player.global_position
	if _last_player != Vector3.INF:
		var jump := here - _last_player
		if jump.length() > 400.0:
			for enemy: Enemy in enemies:
				if is_instance_valid(enemy):
					enemy.global_position += jump
					enemy.home += jump
	_last_player = here


func _night() -> float:
	var air: Object = planet.atmosphere
	return (
		clampf(float(air.call("night_amount")), 0.0, 1.0)
		if air != null and air.has_method("night_amount")
		else 0.0
	)


## One enemy on dry ground 55-150 m from the player, not in the line of its sight, of a kind that
## suits the place and the hour. Null if no spot was found.
func spawn_near(player: Node3D, with_zombies: bool = true) -> Enemy:
	var night := _night()
	for _attempt in 10:
		var angle := _rng.randf() * TAU
		var reach := lerpf(spawn_min, spawn_max, sqrt(_rng.randf()))
		var x := player.global_position.x + cos(angle) * reach
		var z := player.global_position.z + sin(angle) * reach
		var ground: Dictionary = planet.ground_at(x, z, player.global_position.y)
		if ground.is_empty() or bool(ground.get("wet", true)):
			continue
		var id := _pick(int(ground.get("biome", MEADOW)), night, with_zombies)
		if id == "":
			continue
		var def: EnemyDef = _defs.get(id)
		if def == null:
			continue
		var enemy := EnemyFactory.spawn(def, _rng.randi())
		add_child(enemy)
		enemy.global_position = Vector3(x, float(ground["y"]) + 0.3, z)
		enemy.rotate_y(_rng.randf() * TAU)
		enemy.home = enemy.global_position
		enemies.append(enemy)
		enemy.loot_dropped.connect(_drop_loot)
		if OS.has_environment("ENEMIES_LOG"):
			print(
				(
					"PLANET_ENEMIES spawned %s biome %d night %.2f at %.0f m (%d alive)"
					% [id, int(ground.get("biome", -1)), night, reach, enemies.size()]
				)
			)
		enemy_spawned.emit(enemy)
		return enemy
	return null


func _pick(biome: int, night: float, with_zombies: bool = true) -> String:
	var table: Dictionary = (WEIGHTS.get(biome, WEIGHTS[MEADOW]) as Dictionary).duplicate()
	if with_zombies and biome != SNOW and biome != DESERT:
		var scale := lerpf(zombie_day_weight, zombie_night_weight, night)
		for id: String in ZOMBIES:
			table[id] = float(ZOMBIES[id]) * scale
	var total := 0.0
	for id: String in table:
		total += float(table[id])
	if total <= 0.0:
		return ""
	var roll := _rng.randf() * total
	for id: String in table:
		roll -= float(table[id])
		if roll <= 0.0:
			return id
	return ""


func _drop_loot(drops: Array, where: Vector3) -> void:
	for drop: Dictionary in drops:
		var pickup := (
			(load("res://levels/props/item_pickup.tscn") as PackedScene).instantiate() as ItemPickup
		)
		pickup.item = drop["item"]
		pickup.count = int(drop["count"])
		get_tree().current_scene.add_child(pickup)
		pickup.global_position = (
			where + Vector3(_rng.randf_range(-0.4, 0.4), 0.3, _rng.randf_range(-0.4, 0.4))
		)

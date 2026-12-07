class_name EnemySpawner
extends Node3D
## Keeps a small population of enemies around a point: picks a kind by weight, finds ground with a
## ray along the spawner's own
## down (so it works on a planet: rotate the node so its +Y points away from the planet's centre),
## never spawns in sight of the
## player, refills after `respawn_seconds`, removes stragglers that wandered too far from the
## player, and turns an enemy's drops
## into real item pickups. Several spawners (one per camp, one per forest) make a world.

signal spawned(enemy: Enemy)

const PICKUP_SCENE := preload("res://levels/props/item_pickup.tscn")

@export var defs: Array[EnemyDef] = []
## Relative chance of each def (same order); missing entries count 1.
@export var weights: PackedFloat32Array = PackedFloat32Array()
@export var max_alive: int = 6
@export var spawn_at_start: int = 3
@export var spawn_radius: float = 30.0
@export var min_player_distance: float = 14.0
@export var respawn_seconds: float = 25.0
@export var despawn_distance: float = 110.0
@export_flags_3d_physics var ground_mask: int = 1
## Spawn enemies already hunting the player (a horde coming for you).
@export var start_alerted := false

var alive: Array[Enemy] = []
var _timer := 0.0


func _ready() -> void:
	for _i in spawn_at_start:
		spawn_one()


func _physics_process(delta: float) -> void:
	alive = alive.filter(
		func(e: Enemy) -> bool: return is_instance_valid(e) and e.state != Enemy.State.DEAD
	)
	var player := get_tree().get_first_node_in_group(&"player") as Node3D
	if player != null:
		for enemy: Enemy in alive.duplicate():
			if enemy.global_position.distance_to(player.global_position) > despawn_distance:
				alive.erase(enemy)
				enemy.queue_free()
	if alive.size() >= max_alive:
		_timer = 0.0
		return
	_timer += delta
	if _timer >= respawn_seconds:
		_timer = 0.0
		spawn_one()


func _pick_def() -> EnemyDef:
	if defs.is_empty():
		return null
	var total := 0.0
	for i in defs.size():
		total += weights[i] if i < weights.size() else 1.0
	var roll := randf() * total
	for i in defs.size():
		roll -= weights[i] if i < weights.size() else 1.0
		if roll <= 0.0:
			return defs[i]
	return defs[defs.size() - 1]


## One enemy now, on a clear patch of ground out of the player's way. Null when no place was found.
func spawn_one() -> Enemy:
	var def := _pick_def()
	if def == null:
		return null
	var up := global_transform.basis.y.normalized()
	var side := (
		up
		. cross(Vector3.FORWARD if absf(up.dot(Vector3.FORWARD)) < 0.9 else Vector3.RIGHT)
		. normalized()
	)
	var forward := side.cross(up)
	var player := get_tree().get_first_node_in_group(&"player") as Node3D
	for _attempt in 12:
		var angle := randf() * TAU
		var reach := sqrt(randf()) * spawn_radius
		var guess := global_position + (side * cos(angle) + forward * sin(angle)) * reach
		var from := guess + up * 40.0
		var query := PhysicsRayQueryParameters3D.create(from, guess - up * 80.0, ground_mask)
		var hit := get_world_3d().direct_space_state.intersect_ray(query)
		if hit.is_empty() or (hit["normal"] as Vector3).dot(up) < 0.6:
			continue
		var point: Vector3 = hit["position"]
		if player != null and point.distance_to(player.global_position) < min_player_distance:
			continue
		var enemy := EnemyFactory.spawn(def, randi())
		get_parent().add_child(enemy)
		enemy.global_position = point + up * 0.05
		enemy.rotate(up, randf() * TAU)
		enemy.home = enemy.global_position
		enemy.loot_dropped.connect(_drop_loot)
		alive.append(enemy)
		if start_alerted and player != null:
			enemy.receive_alert(player, player.global_position)
		spawned.emit(enemy)
		return enemy
	return null


func _drop_loot(drops: Array, where: Vector3) -> void:
	for drop: Dictionary in drops:
		var pickup := PICKUP_SCENE.instantiate() as ItemPickup
		pickup.item = drop["item"]
		pickup.count = int(drop["count"])
		get_tree().current_scene.add_child(pickup)
		pickup.global_position = (
			where + Vector3(randf_range(-0.4, 0.4), 0.25, randf_range(-0.4, 0.4))
		)

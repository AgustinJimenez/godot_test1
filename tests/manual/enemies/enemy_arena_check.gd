extends Node3D
## The enemies against the real Player: godot --headless --fixed-fps 60 --quit-after 3600 --path .
## res://tests/manual/enemies/enemy_arena_check.tscn
## -> ENEMY_ARENA_RESULT PASS / FAIL. The pistol's WeaponStats hurt a zombie and the shot alerts a
## far one; a zombie reaches the player, hurts it and staggers
## it; an EnemySpawner fills its population; a killed enemy's loot becomes pickups.

const PLAYER := preload("res://actors/player/player.tscn")

var player: Player
var _problems: PackedStringArray = []


func _ready() -> void:
	_run.call_deferred()


func _check(ok: bool, what: String) -> void:
	if not ok:
		_problems.append(what)


func _press(action: StringName, pressed: bool) -> void:
	var event := InputEventAction.new()
	event.action = action
	event.pressed = pressed
	Input.parse_input_event(event)


func _frames(n: int) -> void:
	for _i in n:
		await get_tree().physics_frame


func _run() -> void:
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(300.0, 1.0, 300.0)
	shape.shape = box
	shape.position.y = -0.5
	ground.add_child(shape)
	add_child(ground)
	add_child(DirectionalLight3D.new())
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0, 0.05, 0)
	await _frames(30)
	var walker := load("res://systems/enemies/defs/zombie_walker.tres") as EnemyDef
	# 1. the pistol hurts a zombie put on the camera's ray, with its stats' damage
	var zombie := EnemyFactory.spawn(walker, 1)
	add_child(zombie)
	zombie.set_physics_process(false)  # (holds still: this part is about the shot)
	var cam: Camera3D = player.camera
	zombie.global_position = (
		cam.global_position + (-cam.global_transform.basis.z) * 4.0 - Vector3(0, 0.95, 0)
	)
	var far_zombie := EnemyFactory.spawn(walker, 2)
	add_child(far_zombie)
	far_zombie.global_position = Vector3(0, 0, 30)  # behind the player, out of sight and 30 m off
	await _frames(5)
	var pistol := load("res://items/pistol_9mm.tres") as Item
	var inventory: Inventory = player.get_node("Inventory")
	inventory.add_item(pistol, 1)
	inventory.add_item(load("res://items/ammo_9mm.tres"), 30)
	if not player.is_item_equipped(pistol):
		player.toggle_equip_item(pistol)
	_check(player.is_item_equipped(pistol), "the pistol equips")
	player.weapon.magazine = player.weapon.magazine_size
	await _frames(10)
	var hp_before := zombie.health.current
	_press(&"fire", true)
	await _frames(3)
	_press(&"fire", false)
	await _frames(5)
	var lost := hp_before - zombie.health.current
	_check(lost > 0.0, "the pistol hurt the zombie (lost %f)" % lost)
	_check(
		is_equal_approx(lost, 25.0) or is_equal_approx(lost, 50.0),
		"a shot or two of 25 damage (lost %f)" % lost
	)
	# 2. the shot was heard 30 m away (the pistol's noise radius is 45 m)
	_check(
		far_zombie.state in [Enemy.State.INVESTIGATE, Enemy.State.CHASE],
		"the far zombie heard the shot (state %d)" % far_zombie.state
	)
	zombie.queue_free()
	far_zombie.queue_free()
	await _frames(3)
	# 3. a zombie hurts and staggers the player
	var biter := EnemyFactory.spawn(walker, 3)
	add_child(biter)
	biter.global_position = Vector3(0, 0, -2.2)
	biter.rotation_degrees.y = 180.0  # faces the player (+Z)
	var player_hp: float = player.health.current
	var staggered := [false]
	player.staggered.connect(func(_v: Vector3) -> void: staggered[0] = true)
	await _frames(240)
	_check(
		player.health.current < player_hp,
		"the zombie hurt the player (hp %f -> %f)" % [player_hp, player.health.current]
	)
	_check(staggered[0], "the blow staggered the player")
	biter.health.apply_hit(DamageInfo.make(9999.0, DamageInfo.Type.BULLET, player))
	await _frames(3)
	# 4. a spawner fills its population around itself, and a killed enemy's loot becomes pickups
	var rich := walker.duplicate() as EnemyDef
	rich.loot = [{"item": load("res://items/bandage.tres"), "chance": 1.0, "min": 2, "max": 2}]
	var spawner := EnemySpawner.new()
	spawner.defs = [rich]
	spawner.spawn_at_start = 3
	spawner.max_alive = 3
	spawner.spawn_radius = 20.0
	spawner.min_player_distance = 8.0
	spawner.position = Vector3(0, 0, 60)
	add_child(spawner)
	await _frames(10)
	_check(spawner.alive.size() == 3, "the spawner made 3 enemies (%d)" % spawner.alive.size())
	var victim: Enemy = spawner.alive[0]
	victim.health.apply_hit(DamageInfo.make(9999.0, DamageInfo.Type.BULLET, player))
	await _frames(5)
	var pickups := get_tree().current_scene.find_children("*", "ItemPickup", true, false)
	_check(pickups.size() >= 1, "the dead enemy dropped a pickup (%d)" % pickups.size())
	print(
		(
			"ENEMY_ARENA_RESULT %s %s"
			% ["PASS" if _problems.is_empty() else "FAIL", "; ".join(_problems)]
		)
	)
	get_tree().quit(0 if _problems.is_empty() else 1)

extends SceneTree
## Headless check of the enemy AI on flat ground with no animation: godot --headless --path . -s
## tests/manual/enemies/enemy_ai_check.gd
## Prints ENEMY_AI_CHECK PASS / FAIL. Steering is direct (no navmesh) so this tests the decisions,
## senses, attacks and reactions.

var failures := 0
var player: CharacterBody3D


func _initialize() -> void:
	_run.call_deferred()


func _check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
		print("ENEMY_AI_CHECK FAIL ", what)


func _frames(n: int) -> void:
	for _i in n:
		await physics_frame


func _floor() -> void:
	var ground := StaticBody3D.new()
	ground.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(200, 1, 200)
	shape.shape = box
	shape.position = Vector3(0, -0.5, 0)
	ground.add_child(shape)
	root.add_child(ground)


func _player_at(where: Vector3) -> void:
	if player != null:
		player.queue_free()
	player = CharacterBody3D.new()
	player.collision_layer = 2
	player.collision_mask = 1
	player.add_to_group(&"player")
	var shape := CollisionShape3D.new()
	var capsule := CapsuleShape3D.new()
	shape.shape = capsule
	shape.position = Vector3(0, 0.9, 0)
	player.add_child(shape)
	var health := Health.new()
	health.name = &"Health"
	health.max_health = 100.0
	player.add_child(health)
	player.position = where
	root.add_child(player)


func _zombie() -> EnemyDef:
	var def := EnemyDef.new()
	def.id = &"zombie"
	def.temperament = EnemyDef.Temperament.HUNTER
	def.max_health = 60.0
	def.walk_speed = 1.0
	def.run_speed = 2.4
	def.vision_range = 15.0
	def.notice_time = 0.5
	var bite := AttackDef.new()
	bite.attack_name = &"swipe"
	bite.damage = 12.0
	bite.reach = 1.5
	bite.contact_time = 0.4
	bite.recover_time = 0.4
	bite.cooldown = 0.6
	def.attacks = [bite]
	return def


func _spawn(def: EnemyDef, where: Vector3, facing_degrees: float = 0.0) -> Enemy:
	var enemy := EnemyFactory.create(def)
	enemy.position = where
	enemy.rotation_degrees.y = facing_degrees
	root.add_child(enemy)
	return enemy


func _run() -> void:
	_floor()
	await _frames(2)
	# 1. a zombie facing the player notices, chases and hurts it
	_player_at(Vector3(0, 0, -8))
	var zombie := _spawn(_zombie(), Vector3.ZERO, 0.0)  # faces -Z: toward the player
	await _frames(420)
	_check(
		zombie.state in [Enemy.State.CHASE, Enemy.State.ATTACK],
		"zombie in chase/attack, state %d" % zombie.state
	)
	var hp: float = player.get_node("Health").current
	_check(hp < 100.0, "zombie hurt the player, hp %f" % hp)
	_check(
		zombie.global_position.distance_to(player.global_position) < 2.5,
		"zombie closed in, %f" % zombie.global_position.distance_to(player.global_position)
	)
	# 2. killing it
	var info := DamageInfo.make(500.0, DamageInfo.Type.BULLET, player)
	zombie.health.apply_hit(info)
	_check(
		zombie.state == Enemy.State.DEAD and not zombie.is_in_group(&"enemies"),
		"zombie dies and leaves the group"
	)
	zombie.queue_free()
	await _frames(2)
	# 3. a deaf-to-sight zombie behind a wall of distance hears a gunshot
	_player_at(Vector3(0, 0, 80))
	var sleeper := _spawn(_zombie(), Vector3(0, 0, 0), 180.0)  # faces away, far
	await _frames(5)
	EnemyNoise.emit(self, Vector3(0, 0, 10), 40.0, player)
	await _frames(5)
	_check(
		sleeper.state == Enemy.State.INVESTIGATE,
		"the zombie investigates a noise, state %d" % sleeper.state
	)
	sleeper.queue_free()
	# 4. a skittish animal runs from the player
	var deer_def := EnemyDef.new()
	deer_def.id = &"deer"
	deer_def.temperament = EnemyDef.Temperament.SKITTISH
	deer_def.max_health = 40.0
	deer_def.territory_radius = 12.0
	deer_def.run_speed = 7.0
	deer_def.walk_speed = 1.5
	deer_def.notice_time = 0.3
	_player_at(Vector3(0, 0, -6))
	var deer := _spawn(deer_def, Vector3.ZERO, 0.0)
	var before := deer.global_position.distance_to(player.global_position)
	await _frames(300)
	var after := deer.global_position.distance_to(player.global_position)
	_check(
		deer.state == Enemy.State.FLEE and after > before + 12.0,
		"the deer fled: state %d, distance %f -> %f" % [deer.state, before, after]
	)
	deer.queue_free()
	# 5. a territorial animal ignores a far player, attacks one inside its radius
	var boar_def := _zombie()
	boar_def.id = &"boar"
	boar_def.temperament = EnemyDef.Temperament.TERRITORIAL
	boar_def.territory_radius = 6.0
	boar_def.wander_radius = 0.0
	_player_at(Vector3(0, 0, -14))
	var boar := _spawn(boar_def, Vector3.ZERO, 0.0)
	await _frames(120)
	_check(
		boar.state in [Enemy.State.IDLE],
		"the boar leaves a far player alone, state %d" % boar.state
	)
	player.position = Vector3(0, 0, -4)
	await _frames(120)
	_check(
		boar.state in [Enemy.State.CHASE, Enemy.State.ATTACK],
		"the boar charges an intruder, state %d" % boar.state
	)
	boar.queue_free()
	# 6. hurting a territorial animal from afar provokes it
	_player_at(Vector3(0, 0, -20))
	var boar2 := _spawn(boar_def, Vector3.ZERO, 0.0)
	await _frames(10)
	boar2.health.apply_hit(DamageInfo.make(5.0, DamageInfo.Type.BULLET, player))
	await _frames(30)
	_check(
		(
			boar2.provoked
			and boar2.state in [Enemy.State.CHASE, Enemy.State.STAGGER, Enemy.State.ATTACK]
		),
		"a shot provokes the boar, state %d" % boar2.state
	)
	boar2.queue_free()
	# 7. a predator stalks before it attacks and runs when badly hurt
	var wolf_def := _zombie()
	wolf_def.id = &"wolf"
	wolf_def.temperament = EnemyDef.Temperament.PREDATOR
	wolf_def.territory_radius = 7.0
	wolf_def.flee_health_fraction = 0.3
	wolf_def.max_health = 50.0
	wolf_def.run_speed = 6.0
	_player_at(Vector3(0, 0, -12))
	var wolf := _spawn(wolf_def, Vector3.ZERO, 0.0)
	var saw_stalk := false
	for _i in 200:
		await physics_frame
		if wolf.state == Enemy.State.STALK:
			saw_stalk = true
	_check(saw_stalk, "the wolf stalked")
	wolf.health.apply_hit(DamageInfo.make(40.0, DamageInfo.Type.BULLET, player))
	await _frames(20)
	_check(wolf.state == Enemy.State.FLEE, "the wounded wolf flees, state %d" % wolf.state)
	# 8. no navmesh: a wall between the zombie and the player, and it must find its way round
	_player_at(Vector3(0, 0, -14))
	var wall := StaticBody3D.new()
	wall.collision_layer = 1
	var wall_shape := CollisionShape3D.new()
	var wall_box := BoxShape3D.new()
	wall_box.size = Vector3(16, 3, 0.6)
	wall_shape.shape = wall_box
	wall_shape.position = Vector3(0, 1.5, 0)
	wall.add_child(wall_shape)
	wall.position = Vector3(0, 0, -6)
	root.add_child(wall)
	var walker := _zombie()
	walker.run_speed = 3.0
	walker.lose_interest_time = 30.0
	var round_it := _spawn(walker, Vector3(0, 0, 4), 0.0)
	round_it.receive_alert(player, player.global_position)
	await _frames(900)
	_check(
		round_it.global_position.z < -7.0,
		"the zombie got round the wall (z %f)" % round_it.global_position.z
	)
	wall.queue_free()
	round_it.queue_free()
	# 9. a ranged enemy hurts from a distance and does not walk up to melee
	_player_at(Vector3(0, 0, -11))
	var spitter_def := _zombie()
	var spit := AttackDef.new()
	spit.attack_name = &"spit"
	spit.kind = AttackDef.Kind.PROJECTILE
	spit.damage = 10.0
	spit.damage_type = DamageInfo.Type.ACID
	spit.reach = 16.0
	spit.min_range = 5.0
	spit.contact_time = 0.4
	spit.recover_time = 0.4
	spit.cooldown = 1.0
	spit.projectile_speed = 16.0
	spitter_def.attacks = [spit]
	var spitter := _spawn(spitter_def, Vector3(0, 0, 0), 0.0)
	spitter.receive_alert(player, player.global_position)
	var closest := 99.0
	for _i in 420:
		await physics_frame
		closest = minf(closest, spitter.global_position.distance_to(player.global_position))
	_check(player.get_node("Health").current < 100.0, "the spitter hurt the player from range")
	_check(closest > 4.0, "the spitter stayed back (closest %f m)" % closest)
	spitter.queue_free()
	print("ENEMY_AI_CHECK ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
	quit(0 if failures == 0 else 1)

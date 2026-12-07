extends SceneTree
## Builds every enemy definition in systems/enemies/defs/ and checks that its body has every clip
## the AI will ask for,
## then lets each one fight a stand-in target for a few seconds. godot --headless --path . -s
## tests/manual/enemies/enemy_defs_check.gd
## Prints ENEMY_DEFS_CHECK PASS / FAIL.

var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
		print("ENEMY_DEFS_CHECK FAIL ", what)


func _run() -> void:
	var ground := StaticBody3D.new()
	ground.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(300, 1, 300)
	shape.shape = box
	shape.position.y = -0.5
	ground.add_child(shape)
	root.add_child(ground)
	var ids: PackedStringArray = []
	for file_name: String in DirAccess.get_files_at("res://systems/enemies/defs/"):
		if file_name.ends_with(".tres"):
			ids.append(file_name.get_basename())
	ids.sort()
	_check(ids.size() >= 8, "expected the 8 shipped enemy defs, found %d" % ids.size())
	for id: String in ids:
		await _check_def(id)
	print("ENEMY_DEFS_CHECK ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
	quit(0 if failures == 0 else 1)


func _check_def(id: String) -> void:
	var def := load("res://systems/enemies/defs/%s.tres" % id) as EnemyDef
	_check(def != null, id + " loads")
	if def == null:
		return
	var enemy := EnemyFactory.spawn(def, 1)
	enemy.position = Vector3.ZERO
	root.add_child(enemy)
	_check(
		enemy.visual != null and enemy.visual.player != null,
		id + " has a visual with an AnimationPlayer"
	)
	if enemy.visual != null:
		for logical: StringName in [&"idle", &"walk", &"run", &"hit", &"death"]:
			_check(enemy.visual.has_clip(logical), "%s has the %s clip" % [id, logical])
		for attack: AttackDef in def.attacks:
			_check(
				enemy.visual.has_clip(attack.clip),
				"%s: the attack clip %s exists" % [id, attack.clip]
			)
			_check(
				enemy.visual.length_of(attack.clip) > 0.1,
				"%s: the attack clip %s has a length" % [id, attack.clip]
			)
	_check(def.attacks.size() > 0, id + " has an attack")
	for event: StringName in [&"idle", &"alert", &"attack", &"hit", &"death", &"impact", &"fall"]:
		var files: Array = def.sounds.get(event, [])
		_check(not files.is_empty(), "%s has %s sounds" % [id, event])
		for path: String in files:
			_check(load(path) is AudioStream, "%s: %s loads as sound" % [id, path])
	_check(enemy.voice != null and enemy.effects != null, id + " has its voice and effects players")
	var voices_heard: Array[AudioStream] = []
	# a fight: the target stands 5 m in front; hunters and predators must hurt it, skittish animals
	# must run
	var target := CharacterBody3D.new()
	target.collision_layer = 2
	target.add_to_group(&"player")
	var health := Health.new()
	health.name = &"Health"
	health.max_health = 500.0
	target.add_child(health)
	var tshape := CollisionShape3D.new()
	tshape.shape = CapsuleShape3D.new()
	tshape.position.y = 0.9
	target.add_child(tshape)
	target.position = Vector3(0, 0, -5)
	root.add_child(target)
	for _i in 600:
		await physics_frame
		if (
			enemy.voice != null
			and enemy.voice.stream != null
			and not voices_heard.has(enemy.voice.stream)
		):
			voices_heard.append(enemy.voice.stream)
	var hurt := health.current < 500.0
	match def.temperament:
		EnemyDef.Temperament.HUNTER, EnemyDef.Temperament.PREDATOR:
			_check(hurt, "%s hurt the target (hp %f, state %d)" % [id, health.current, enemy.state])
		EnemyDef.Temperament.SKITTISH:
			_check(
				not hurt and enemy.global_position.distance_to(target.global_position) > 8.0,
				(
					"%s kept away (dist %f)"
					% [id, enemy.global_position.distance_to(target.global_position)]
				)
			)
		EnemyDef.Temperament.TERRITORIAL:
			_check(true, "")
	_check(not voices_heard.is_empty(), id + " made a sound during the fight")
	# and it dies on a big hit, with a death clip playing
	enemy.health.apply_hit(DamageInfo.make(5000.0, DamageInfo.Type.BULLET, target))
	await physics_frame
	_check(enemy.state == Enemy.State.DEAD, id + " dies")
	if enemy.visual != null and enemy.visual.player != null:
		_check(
			enemy.visual.player.current_animation == enemy.visual.resolve(&"death"),
			"%s plays its death clip (%s)" % [id, enemy.visual.player.current_animation]
		)
	_check(
		(
			not get_nodes_in_group(&"enemies").has(enemy)
			and root.find_children("*", "BloodDecal", true, false).size() > 0
		),
		id + " left a pool of blood"
	)
	enemy.queue_free()
	target.queue_free()
	await physics_frame

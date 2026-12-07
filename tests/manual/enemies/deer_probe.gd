extends SceneTree


func _initialize() -> void:
	_run.call_deferred()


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
	var def := load("res://systems/enemies/defs/deer.tres") as EnemyDef
	var enemy := EnemyFactory.spawn(def, 1)
	root.add_child(enemy)
	var target := CharacterBody3D.new()
	target.add_to_group(&"player")
	var health := Health.new()
	health.name = &"Health"
	health.max_health = 500.0
	target.add_child(health)
	target.position = Vector3(0, 0, -5)
	root.add_child(target)
	enemy.state_changed.connect(
		func(a: int, b: int) -> void:
			print("PROBE state ", a, "->", b, " at ", enemy.global_position, " hp ", health.current)
	)
	for i in 400:
		await physics_frame
		if i % 60 == 0:
			print(
				"PROBE t=",
				i,
				" pos=",
				enemy.global_position,
				" state=",
				enemy.state,
				" hp=",
				health.current,
				" stuck=",
				enemy._stuck_time
			)
	quit(0)

extends SceneTree
## Headless check of the damage layer: godot --headless --path . -s
## tests/manual/enemies/damage_check.gd
## Prints DAMAGE_CHECK PASS / FAIL.

var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
		print("DAMAGE_CHECK FAIL ", what)


func _run() -> void:
	var body := Node3D.new()
	var health := Health.new()
	health.name = "Health"
	health.max_health = 100.0
	body.add_child(health)
	root.add_child(body)
	await process_frame
	# a plain blow
	var info := DamageInfo.make(10.0, DamageInfo.Type.BULLET)
	_check(
		is_equal_approx(health.damage_for(info), 10.0),
		"plain blow is 10, got %f" % health.damage_for(info)
	)
	# a headshot
	var head := DamageInfo.make(10.0, DamageInfo.Type.BULLET).at(Vector3(0, 1.7, 0))
	health.apply_hit(head)
	_check(head.zone == DamageInfo.Zone.HEAD, "a hit at 1.7 m is a headshot")
	_check(is_equal_approx(health.current, 80.0), "headshot took 20, health %f" % health.current)
	# a limb
	var leg := DamageInfo.make(10.0, DamageInfo.Type.BULLET).at(Vector3(0, 0.3, 0))
	health.apply_hit(leg)
	_check(
		leg.zone == DamageInfo.Zone.LIMB and is_equal_approx(health.current, 72.5),
		"limb 7.5, health %f" % health.current
	)
	# resistance and immunity
	health.resistances = {
		DamageInfo.Type.FIRE: 0.0, DamageInfo.Type.BLUNT: 0.5, DamageInfo.Type.SLASH: 2.0
	}
	_check(health.apply_hit(DamageInfo.make(30.0, DamageInfo.Type.FIRE)) == 0.0, "immune to fire")
	_check(
		is_equal_approx(health.damage_for(DamageInfo.make(10.0, DamageInfo.Type.BLUNT)), 5.0),
		"half from blunt"
	)
	_check(
		is_equal_approx(health.damage_for(DamageInfo.make(10.0, DamageInfo.Type.SLASH)), 20.0),
		"double from slash"
	)
	# armour never takes a blow to nothing
	health.armor = 50.0
	_check(
		is_equal_approx(health.damage_for(DamageInfo.make(5.0, DamageInfo.Type.BULLET)), 1.0),
		"armour leaves 1"
	)
	health.armor = 0.0
	# the hit signal and last_hit
	var heard := []
	health.hit.connect(func(i: DamageInfo, applied: float) -> void: heard.append(applied))
	health.apply_hit(DamageInfo.make(10.0, DamageInfo.Type.BULLET))
	_check(heard.size() == 1 and health.last_hit != null, "hit signal and last_hit")
	# death through a hit
	var died := [false]
	health.died.connect(func() -> void: died[0] = true)
	health.apply_hit(DamageInfo.make(500.0, DamageInfo.Type.BULLET))
	_check(died[0] and health.is_dead(), "a big hit kills")
	# weapon stats: falloff
	var stats := WeaponStats.new()
	stats.damage = 40.0
	stats.falloff_start = 10.0
	stats.weapon_range = 50.0
	stats.falloff_scale = 0.5
	_check(is_equal_approx(stats.damage_at(5.0), 40.0), "full damage inside the fall-off start")
	_check(
		is_equal_approx(stats.damage_at(30.0), 30.0),
		"halfway through the fall-off is 30, got %f" % stats.damage_at(30.0)
	)
	_check(is_equal_approx(stats.damage_at(50.0), 20.0), "the range's end is 20")
	_check(is_equal_approx(stats.fire_interval(), 60.0 / 170.0), "fire interval from rpm")
	var made := stats.make_hit(30.0, Vector3(1, 1, 1), Vector3.UP, Vector3.FORWARD)
	_check(
		is_equal_approx(made.amount, 30.0) and made.type == DamageInfo.Type.BULLET,
		"make_hit carries damage and type"
	)
	# noise reaches only enemies in range
	var listener := load("res://tests/manual/enemies/noise_listener.gd")
	var near := Node3D.new()
	near.set_script(listener)
	near.add_to_group(&"enemies")
	var far := Node3D.new()
	far.set_script(listener)
	far.add_to_group(&"enemies")
	root.add_child(near)
	root.add_child(far)
	far.position = Vector3(100, 0, 0)
	_check(EnemyNoise.emit(self, Vector3.ZERO, 10.0) == 1, "one enemy in earshot")
	_check(near.heard == 1 and far.heard == 0, "the near enemy heard it, the far one did not")
	print("DAMAGE_CHECK ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
	quit(0 if failures == 0 else 1)

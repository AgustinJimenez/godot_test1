extends SceneTree
## Writes the weapons' stats (items/stats/*.tres). godot --headless --path . -s
## tools/enemies/make_weapon_stats.gd


func _initialize() -> void:
	_run.call_deferred()


# gdlint: ignore=function-arguments-number
func _make(
	file: String,
	display: String,
	damage: float,
	type: int,
	reach: float,
	falloff_start: float,
	falloff_scale: float,
	rpm: float,
	spread: float,
	knock: float,
	stagger: float,
	noise: float,
	magazine: int = 0,
	reload: float = 1.4
) -> void:
	var s := WeaponStats.new()
	s.display_name = display
	s.damage = damage
	s.damage_type = type
	s.weapon_range = reach
	s.falloff_start = falloff_start
	s.falloff_scale = falloff_scale
	s.rounds_per_minute = rpm
	s.spread_degrees = spread
	s.knockback = knock
	s.stagger = stagger
	s.noise_radius = noise
	s.magazine_size = magazine
	s.reload_seconds = reload
	var path := "res://items/stats/%s.tres" % file
	print("WEAPON_STATS ", path, " ", "ok" if ResourceSaver.save(s, path) == OK else "ERROR")


func _run() -> void:
	var bullet := DamageInfo.Type.BULLET
	_make(
		"pistol_9mm_stats",
		"9mm pistol",
		25.0,
		bullet,
		60.0,
		25.0,
		0.55,
		60.0 / 0.35,
		0.0,
		2.0,
		0.2,
		45.0,
		7,
		1.4
	)
	_make(
		"machine_gun_stats",
		"Machine gun",
		14.0,
		bullet,
		70.0,
		20.0,
		0.45,
		60.0 / 0.085,
		1.1,
		0.8,
		0.0,
		65.0,
		30,
		2.1
	)
	_make(
		"stick_stats",
		"Hardwood stick",
		24.0,
		DamageInfo.Type.BLUNT,
		1.6,
		1.6,
		1.0,
		70.0,
		0.0,
		4.5,
		0.45,
		8.0
	)
	_make(
		"knife_stats",
		"Rusty knife",
		12.0,
		DamageInfo.Type.SLASH,
		1.2,
		1.2,
		1.0,
		110.0,
		0.0,
		1.0,
		0.15,
		3.0
	)
	_make(
		"fists_stats",
		"Fists",
		8.0,
		DamageInfo.Type.BLUNT,
		1.15,
		1.15,
		1.0,
		90.0,
		0.0,
		2.0,
		0.25,
		4.0
	)
	quit(0)

extends SceneTree
## Writes the enemy definitions (systems/enemies/defs/*.tres) so they can be tuned in the editor.
## godot --headless --path . -s tools/enemies/make_enemy_defs.gd

const OUT := "res://systems/enemies/defs/"


func _initialize() -> void:
	_run.call_deferred()


# gdlint: ignore=function-arguments-number
func _attack(
	attack_name: StringName,
	clip: StringName,
	damage: float,
	reach: float,
	contact: float,
	recover: float,
	cooldown: float,
	knock: float,
	stagger: float,
	kind := AttackDef.Kind.STRIKE,
	lunge := 0.0,
	type := DamageInfo.Type.CLAW
) -> AttackDef:
	var a := AttackDef.new()
	a.attack_name = attack_name
	a.clip = clip
	a.damage = damage
	a.reach = reach
	a.contact_time = contact
	a.recover_time = recover
	a.cooldown = cooldown
	a.knockback = knock
	a.stagger = stagger
	a.kind = kind
	a.lunge_speed = lunge
	a.damage_type = type
	return a


## The sound table of a species (files from tools/audio/make_enemy_sounds.py): event -> paths, plus
## the generic blow and fall sounds.
func _voices(prefix: String, counts: Dictionary) -> Dictionary:
	var table := {}
	for event: String in counts:
		var list: Array = []
		for i in int(counts[event]):
			list.append("res://assets/sfx/enemies/%s_%s_%d.wav" % [prefix, event, i + 1])
		table[StringName(event)] = list
	table[&"impact"] = [
		"res://assets/sfx/enemies/hit_flesh_1.wav",
		"res://assets/sfx/enemies/hit_flesh_2.wav",
		"res://assets/sfx/enemies/hit_flesh_3.wav"
	]
	table[&"fall"] = [
		"res://assets/sfx/enemies/body_fall_1.wav", "res://assets/sfx/enemies/body_fall_2.wav"
	]
	return table


## The estimated ground speeds of an animal's gait clips (written by tools/blender/make_animals.py
## next to its glb).
func _gait(def: EnemyDef, species: String) -> void:
	var path := "res://assets/models/animals/%s.gait.json" % species
	if not FileAccess.file_exists(path):
		return
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(path))
	def.walk_clip_speed = float(data.get("walk", 0.0))
	def.stalk_clip_speed = float(data.get("stalk", 0.0))
	def.run_clip_speed = float(data.get("run", 0.0))


func _save(def: EnemyDef) -> void:
	var path := OUT + String(def.id) + ".tres"
	var error := ResourceSaver.save(def, path)
	print("ENEMY_DEFS ", path, " ", "ok" if error == OK else "ERROR %d" % error)


func _run() -> void:
	var bandage := load("res://items/bandage.tres")
	var zombie_clips := ZombieAppearance.clip_map()

	var walker := EnemyDef.new()
	walker.id = &"zombie_walker"
	walker.display_name = "Walker"
	walker.archetype = EnemyDef.Archetype.HUMANOID
	walker.temperament = EnemyDef.Temperament.HUNTER
	walker.max_health = 80.0
	walker.head_multiplier = 3.0
	walker.limb_multiplier = 0.6
	walker.walk_speed = 0.9
	walker.run_speed = 1.7
	walker.turn_speed = 3.5
	walker.vision_range = 13.0
	walker.vision_angle_deg = 100.0
	walker.notice_time = 1.4
	walker.hearing_scale = 1.3
	walker.lose_interest_time = 8.0
	walker.alert_radius = 7.0
	walker.flinch_damage = 14.0
	walker.clips = {
		&"idle": &"zombie/idle",
		&"walk": &"zombie/walk",
		&"run": &"zombie/walk",
		&"hit": &"zombie/hit",
		&"death": &"zombie/death",
		&"attack_scratch": &"zombie/attack_scratch"
	}
	walker.attacks = [_attack(&"scratch", &"attack_scratch", 12.0, 1.5, 0.55, 0.65, 1.0, 1.2, 0.2)]
	walker.loot = [{"item": bandage, "chance": 0.12, "min": 1, "max": 1}]
	walker.corpse_seconds = 40.0
	walker.sounds = _voices("zombie", {"idle": 3, "alert": 2, "attack": 3, "hit": 3, "death": 2})
	_save(walker)

	var spitter := EnemyDef.new()
	spitter.id = &"zombie_spitter"
	spitter.display_name = "Spitter"
	spitter.temperament = EnemyDef.Temperament.HUNTER
	spitter.max_health = 55.0
	spitter.head_multiplier = 3.0
	spitter.walk_speed = 0.9
	spitter.run_speed = 1.5
	spitter.vision_range = 18.0
	spitter.notice_time = 1.1
	spitter.alert_radius = 7.0
	spitter.flinch_damage = 14.0
	spitter.blood_colour = Color(0.18, 0.28, 0.04)
	spitter.clips = {
		&"idle": &"zombie/idle",
		&"walk": &"zombie/walk",
		&"run": &"zombie/walk",
		&"hit": &"zombie/hit",
		&"death": &"zombie/death",
		&"attack_throw": &"zombie/attack_throw",
		&"attack_scratch": &"zombie/attack_scratch"
	}
	var spit := _attack(
		&"spit", &"attack_throw", 12.0, 16.0, 0.55, 0.7, 3.5, 3.0, 0.3, AttackDef.Kind.PROJECTILE
	)
	spit.damage_type = DamageInfo.Type.ACID
	spit.min_range = 5.0
	spit.projectile_speed = 15.0
	spit.noise_radius = 3.0
	var claw := _attack(&"scratch", &"attack_scratch", 9.0, 1.5, 0.55, 0.65, 1.0, 1.2, 0.2)
	claw.weight = 0.5
	spitter.attacks = [spit, claw]
	spitter.sounds = _voices("zombie", {"idle": 3, "alert": 2, "attack": 3, "hit": 3, "death": 2})
	spitter.voice_pitch = 1.08
	spitter.corpse_seconds = 40.0
	_save(spitter)

	var runner := EnemyDef.new()
	runner.id = &"zombie_runner"
	runner.display_name = "Runner"
	runner.temperament = EnemyDef.Temperament.HUNTER
	runner.max_health = 45.0
	runner.head_multiplier = 3.0
	runner.walk_speed = 1.4
	runner.run_speed = 4.6
	runner.acceleration = 14.0
	runner.turn_speed = 6.0
	runner.vision_range = 16.0
	runner.vision_angle_deg = 120.0
	runner.notice_time = 0.8
	runner.hearing_scale = 1.5
	runner.lose_interest_time = 6.0
	runner.alert_radius = 10.0
	runner.flinch_damage = 20.0
	runner.clips = {
		&"idle": &"zombie/idle",
		&"walk": &"zombie/walk",
		&"run": &"zombie/sprint",
		&"hit": &"zombie/hit",
		&"death": &"zombie/death",
		&"attack_swipe": &"zombie/attack_punch"
	}
	runner.attacks = [_attack(&"swipe", &"attack_swipe", 8.0, 1.4, 0.3, 0.35, 0.6, 0.8, 0.1)]
	runner.corpse_seconds = 40.0
	runner.sounds = _voices("zombie", {"idle": 3, "alert": 2, "attack": 3, "hit": 3, "death": 2})
	runner.voice_pitch = 1.18
	_save(runner)

	var brute := EnemyDef.new()
	brute.id = &"zombie_brute"
	brute.display_name = "Brute"
	brute.temperament = EnemyDef.Temperament.HUNTER
	brute.max_health = 260.0
	brute.armor = 4.0
	brute.head_multiplier = 2.0
	brute.limb_multiplier = 0.5
	brute.capsule_radius = 0.5
	brute.capsule_height = 2.05
	brute.head_height = 1.75
	brute.visual_scale = 1.14
	brute.walk_speed = 0.8
	brute.run_speed = 2.2
	brute.turn_speed = 2.6
	brute.vision_range = 12.0
	brute.notice_time = 1.6
	brute.lose_interest_time = 9.0
	brute.flinch_damage = 60.0
	brute.flinch_time = 0.25
	brute.clips = {
		&"idle": &"zombie/idle",
		&"walk": &"zombie/walk",
		&"run": &"zombie/walk",
		&"hit": &"zombie/hit",
		&"death": &"zombie/death",
		&"attack_hook": &"zombie/attack_hook"
	}
	brute.attacks = [
		_attack(
			&"hook",
			&"attack_hook",
			34.0,
			1.8,
			0.75,
			0.9,
			2.2,
			6.0,
			0.6,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.BLUNT
		)
	]
	brute.attacks[0].cone_degrees = 70.0
	brute.corpse_seconds = 60.0
	brute.sounds = _voices("zombie", {"idle": 3, "alert": 2, "attack": 3, "hit": 3, "death": 2})
	brute.voice_pitch = 0.72
	_save(brute)

	var animal_clips := {
		&"idle": &"idle",
		&"walk": &"walk",
		&"run": &"run",
		&"stalk": &"stalk",
		&"hit": &"hit",
		&"death": &"death",
		&"attack_bite": &"attack_bite",
		&"attack_pounce": &"attack_pounce",
		&"attack_gore": &"attack_gore",
		&"attack_swipe": &"attack_swipe"
	}

	var wolf := EnemyDef.new()
	wolf.id = &"wolf"
	wolf.display_name = "Wolf"
	wolf.archetype = EnemyDef.Archetype.QUADRUPED
	wolf.temperament = EnemyDef.Temperament.PREDATOR
	wolf.visual_scene = load("res://assets/models/animals/wolf.glb")
	wolf.clips = animal_clips
	wolf.capsule_radius = 0.28
	wolf.capsule_height = 0.95
	wolf.head_height = 0.82
	wolf.limb_height = 0.35
	wolf.max_health = 55.0
	wolf.walk_speed = 0.95
	wolf.run_speed = 7.0
	wolf.acceleration = 14.0
	wolf.turn_speed = 7.0
	wolf.vision_range = 24.0
	wolf.vision_angle_deg = 150.0
	wolf.notice_time = 0.7
	wolf.hearing_scale = 1.3
	wolf.smell_range = 16.0
	wolf.lose_interest_time = 10.0
	wolf.territory_radius = 7.0
	wolf.flee_health_fraction = 0.3
	wolf.alert_radius = 28.0
	wolf.flinch_damage = 18.0
	wolf.wander_radius = 14.0
	wolf.attacks = [
		_attack(
			&"bite",
			&"attack_bite",
			14.0,
			1.25,
			0.42,
			0.5,
			0.9,
			1.5,
			0.15,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.BITE
		),
		_attack(
			&"pounce",
			&"attack_pounce",
			20.0,
			2.5,
			0.5,
			0.7,
			3.0,
			4.5,
			0.5,
			AttackDef.Kind.POUNCE,
			6.5,
			DamageInfo.Type.BITE
		)
	]
	wolf.attacks[1].min_range = 1.7
	wolf.attacks[1].weight = 0.6
	wolf.sounds = _voices("wolf", {"idle": 2, "alert": 2, "attack": 3, "hit": 2, "death": 2})
	wolf.voice_range = 120.0
	_gait(wolf, "wolf")
	_save(wolf)

	var boar := EnemyDef.new()
	boar.id = &"boar"
	boar.display_name = "Wild boar"
	boar.archetype = EnemyDef.Archetype.QUADRUPED
	boar.temperament = EnemyDef.Temperament.TERRITORIAL
	boar.visual_scene = load("res://assets/models/animals/boar.glb")
	boar.clips = animal_clips
	boar.capsule_radius = 0.36
	boar.capsule_height = 0.9
	boar.head_height = 0.78
	boar.limb_height = 0.3
	boar.max_health = 110.0
	boar.armor = 2.0
	boar.walk_speed = 0.75
	boar.run_speed = 6.2
	boar.acceleration = 12.0
	boar.turn_speed = 4.5
	boar.vision_range = 14.0
	boar.vision_angle_deg = 130.0
	boar.notice_time = 1.0
	boar.smell_range = 12.0
	boar.territory_radius = 7.0
	boar.lose_interest_time = 8.0
	boar.flinch_damage = 30.0
	boar.wander_radius = 8.0
	boar.attacks = [
		_attack(
			&"gore",
			&"attack_gore",
			22.0,
			1.6,
			0.5,
			0.65,
			1.6,
			7.0,
			0.5,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.PIERCE
		),
		_attack(
			&"bite",
			&"attack_bite",
			12.0,
			1.3,
			0.42,
			0.5,
			1.0,
			1.5,
			0.15,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.BITE
		)
	]
	boar.attacks[1].weight = 0.4
	boar.sounds = _voices("boar", {"idle": 3, "alert": 2, "attack": 2, "hit": 2, "death": 2})
	boar.voice_range = 50.0
	_gait(boar, "boar")
	_save(boar)

	var bear := EnemyDef.new()
	bear.id = &"bear"
	bear.display_name = "Brown bear"
	bear.archetype = EnemyDef.Archetype.QUADRUPED
	bear.temperament = EnemyDef.Temperament.TERRITORIAL
	bear.visual_scene = load("res://assets/models/animals/bear.glb")
	bear.clips = animal_clips
	bear.capsule_radius = 0.48
	bear.capsule_height = 1.25
	bear.head_height = 1.05
	bear.limb_height = 0.4
	bear.max_health = 320.0
	bear.armor = 3.0
	bear.walk_speed = 0.9
	bear.run_speed = 5.6
	bear.acceleration = 9.0
	bear.turn_speed = 4.0
	bear.vision_range = 18.0
	bear.vision_angle_deg = 120.0
	bear.notice_time = 1.0
	bear.smell_range = 22.0
	bear.territory_radius = 9.0
	bear.lose_interest_time = 12.0
	bear.flinch_damage = 60.0
	bear.wander_radius = 10.0
	bear.attacks = [
		_attack(
			&"swipe",
			&"attack_swipe",
			36.0,
			2.0,
			0.6,
			0.9,
			2.2,
			6.0,
			0.6,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.CLAW
		),
		_attack(
			&"bite",
			&"attack_bite",
			28.0,
			1.5,
			0.45,
			0.6,
			1.8,
			3.0,
			0.4,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.BITE
		)
	]
	bear.attacks[0].cone_degrees = 80.0
	bear.attacks[1].weight = 0.5
	bear.sounds = _voices("bear", {"idle": 2, "alert": 2, "attack": 3, "hit": 2, "death": 2})
	bear.voice_range = 80.0
	_gait(bear, "bear")
	_save(bear)

	var deer := EnemyDef.new()
	deer.id = &"deer"
	deer.display_name = "Red deer"
	deer.archetype = EnemyDef.Archetype.QUADRUPED
	deer.temperament = EnemyDef.Temperament.SKITTISH
	deer.visual_scene = load("res://assets/models/animals/deer.glb")
	deer.clips = animal_clips
	deer.capsule_radius = 0.3
	deer.capsule_height = 1.25
	deer.head_height = 1.05
	deer.limb_height = 0.5
	deer.max_health = 70.0
	deer.walk_speed = 1.3
	deer.run_speed = 9.0
	deer.acceleration = 16.0
	deer.turn_speed = 8.0
	deer.vision_range = 30.0
	deer.vision_angle_deg = 230.0
	deer.notice_time = 0.5
	deer.hearing_scale = 1.6
	deer.smell_range = 20.0
	deer.territory_radius = 18.0
	deer.wander_radius = 16.0
	deer.flinch_damage = 25.0
	deer.sounds = _voices("deer", {"idle": 3, "alert": 2, "attack": 2, "hit": 2, "death": 2})
	deer.voice_range = 55.0
	deer.attacks = [
		_attack(
			&"gore",
			&"attack_gore",
			14.0,
			1.5,
			0.5,
			0.6,
			2.0,
			4.0,
			0.3,
			AttackDef.Kind.STRIKE,
			0.0,
			DamageInfo.Type.PIERCE
		)
	]
	_gait(deer, "deer")
	_save(deer)
	quit(0)

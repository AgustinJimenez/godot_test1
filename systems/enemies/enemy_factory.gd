class_name EnemyFactory
extends RefCounted
## Builds a living Enemy from an EnemyDef: the physics body and capsule, Health set from the def, a
## NavigationAgent3D and the visual with its animation map. `model` overrides the def's own visual
## (the zombies' generated humans are built elsewhere and handed in).

const LOOPING: Array[StringName] = [&"idle", &"walk", &"run", &"stalk"]


## An enemy with its body chosen from its archetype: humanoids get a generated zombie human, others
## the def's own model.
static func spawn(def: EnemyDef, seed_value: int = 0) -> Enemy:
	var model: Node3D = null
	if def.archetype == EnemyDef.Archetype.HUMANOID and def.visual_scene == null:
		model = ZombieAppearance.create(seed_value)
	return create(def, model)


static func create(def: EnemyDef, model: Node3D = null) -> Enemy:
	var enemy := Enemy.new()
	enemy.name = String(def.display_name)
	enemy.def = def
	enemy.collision_layer = 4
	enemy.collision_mask = 1
	enemy.floor_max_angle = deg_to_rad(50.0)
	enemy.floor_snap_length = def.step_height
	var shape := CollisionShape3D.new()
	var capsule := CapsuleShape3D.new()
	capsule.radius = def.capsule_radius
	capsule.height = maxf(def.capsule_height, def.capsule_radius * 2.0 + 0.01)
	shape.shape = capsule
	shape.position = Vector3(0.0, capsule.height * 0.5, 0.0)
	shape.name = &"CollisionShape3D"
	enemy.add_child(shape)
	var health := Health.new()
	health.name = &"Health"
	health.max_health = def.max_health
	health.armor = def.armor
	health.resistances = def.resistances.duplicate()
	health.head_multiplier = def.head_multiplier
	health.limb_multiplier = def.limb_multiplier
	health.head_height = def.head_height
	health.limb_height = def.limb_height
	enemy.add_child(health)
	enemy.health = health
	var nav := NavigationAgent3D.new()
	nav.name = &"NavigationAgent3D"
	nav.radius = def.capsule_radius
	nav.path_desired_distance = 0.6
	nav.target_desired_distance = 0.8
	nav.max_speed = def.run_speed
	enemy.add_child(nav)
	enemy.nav = nav
	if not def.sounds.is_empty():
		for player_name: StringName in [&"Voice", &"Effects"]:
			var speaker := AudioStreamPlayer3D.new()
			speaker.name = player_name
			speaker.max_distance = def.voice_range
			speaker.unit_size = 6.0
			speaker.position = Vector3(0.0, def.capsule_height * 0.8, 0.0)
			enemy.add_child(speaker)
			if player_name == &"Voice":
				enemy.voice = speaker
			else:
				enemy.effects = speaker
	if def.show_health_bar:
		var bar := WorldHealthBar.new()
		bar.name = &"WorldHealthBar"
		bar.position = Vector3(0.0, def.capsule_height + 0.45, 0.0)
		bar.scale = Vector3.ONE * def.health_bar_scale
		enemy.add_child(bar)
	var body := model
	if body == null and def.visual_scene != null:
		body = def.visual_scene.instantiate() as Node3D
	if body != null:
		body.name = &"Visual"
		if def.archetype == EnemyDef.Archetype.QUADRUPED:
			_apply_coat(body)
		body.rotation.y += deg_to_rad(def.visual_yaw_degrees)
		body.scale *= def.visual_scale
		enemy.add_child(body)
		var anim_player := body.find_child("AnimationPlayer", true, false) as AnimationPlayer
		var visual := EnemyVisual.new()
		visual.setup(body, anim_player, def.clips)
		if anim_player != null:
			for logical: StringName in LOOPING:
				var clip_name: StringName = def.clips.get(logical, &"")
				if clip_name != &"" and anim_player.has_animation(clip_name):
					anim_player.get_animation(clip_name).loop_mode = Animation.LOOP_LINEAR
		enemy.visual = visual
	return enemy


static var _coat_material: Material


## The painted coat (vertex colours from tools/blender/make_animals.py) with the fur shader on an
## animal's meshes.
static func _apply_coat(body: Node) -> void:
	if _coat_material == null:
		var coat := ShaderMaterial.new()
		coat.shader = load("res://shaders/animal_fur.gdshader") as Shader
		_coat_material = coat
	for node: Node in body.find_children("*", "MeshInstance3D", true, false):
		(node as MeshInstance3D).material_override = _coat_material

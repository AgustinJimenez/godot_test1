extends Node3D
## Enemy lab: a floor with a navmesh, a stand-in target and any enemies, to look at and to fight.
## godot --path . --screen 1 --windowed res://tests/manual/enemies/enemy_lab.tscn --
## --enemy=zombie_walker,zombie_runner --count=3
##   --still (no wandering) --capture=<png> --capture-frame=240 --distance=7 --look-y=1.0 --yaw=20
## --target=<metres in front of the first enemy> --calm (no target: they just idle/wander)
## Keys: 1-9 spawn the nth listed enemy near the camera, K kills all, Space applies a 30 damage
## bullet hit to the nearest enemy, N a noise at the target.

const DEF_DIR := "res://systems/enemies/defs/"

var _enemy_ids: PackedStringArray = ["zombie_walker"]
var _count := 3
var _capture := ""
var _capture_frame := 240
var _distance := 7.0
var _look_y := 1.0
var _yaw := 20.0
var _target_gap := 9.0
var _calm := false
var _still := false
var _clip := &""
var _sheet := 0
var _kill_at := -1
var _sheet_step := 4
var _frame := 0
var _target: CharacterBody3D
var _camera: Camera3D
var _enemies: Array[Enemy] = []


func _ready() -> void:
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--enemy="):
			_enemy_ids = arg.trim_prefix("--enemy=").split(",")
		elif arg.begins_with("--count="):
			_count = int(arg.trim_prefix("--count="))
		elif arg.begins_with("--capture="):
			_capture = arg.trim_prefix("--capture=")
		elif arg.begins_with("--capture-frame="):
			_capture_frame = int(arg.trim_prefix("--capture-frame="))
		elif arg.begins_with("--distance="):
			_distance = float(arg.trim_prefix("--distance="))
		elif arg.begins_with("--look-y="):
			_look_y = float(arg.trim_prefix("--look-y="))
		elif arg.begins_with("--yaw="):
			_yaw = float(arg.trim_prefix("--yaw="))
		elif arg.begins_with("--target="):
			_target_gap = float(arg.trim_prefix("--target="))
		elif arg == "--calm":
			_calm = true
		elif arg == "--still":
			_still = true
		elif arg.begins_with("--clip="):
			_clip = StringName(arg.trim_prefix("--clip="))
		elif arg.begins_with("--kill="):
			_kill_at = int(arg.trim_prefix("--kill="))
		elif arg.begins_with("--sheet="):
			_sheet = int(arg.trim_prefix("--sheet="))
		elif arg.begins_with("--sheet-step="):
			_sheet_step = int(arg.trim_prefix("--sheet-step="))
	_build_world()
	_spawn_enemies()


func _build_world() -> void:
	var env := WorldEnvironment.new()
	var environment := Environment.new()
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	environment.sky = sky
	environment.background_mode = Environment.BG_SKY
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.environment = environment
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, -35, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var region := NavigationRegion3D.new()
	add_child(region)
	var ground := StaticBody3D.new()
	ground.collision_layer = 1
	region.add_child(ground)
	var mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(120, 120)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.32, 0.36, 0.27)
	material.roughness = 1.0
	plane.material = material
	mesh.mesh = plane
	ground.add_child(mesh)
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(120, 1, 120)
	shape.shape = box
	shape.position = Vector3(0, -0.5, 0)
	ground.add_child(shape)
	for i in 6:  # some obstacles to path around
		var rock := StaticBody3D.new()
		rock.collision_layer = 1
		var rock_mesh := MeshInstance3D.new()
		var cube := BoxMesh.new()
		cube.size = Vector3(1.6, 1.4, 1.6)
		rock_mesh.mesh = cube
		rock.add_child(rock_mesh)
		var rock_shape := CollisionShape3D.new()
		var rock_box := BoxShape3D.new()
		rock_box.size = cube.size
		rock_shape.shape = rock_box
		rock.add_child(rock_shape)
		rock.position = Vector3(-12.0 + i * 4.8, 0.7, -22.0 + (i % 2) * 6.0)
		region.add_child(rock)
	var navmesh := NavigationMesh.new()
	navmesh.agent_radius = 0.5
	navmesh.geometry_parsed_geometry_type = NavigationMesh.PARSED_GEOMETRY_STATIC_COLLIDERS
	navmesh.geometry_collision_mask = 1
	region.navigation_mesh = navmesh
	region.bake_navigation_mesh(false)
	_camera = Camera3D.new()
	add_child(_camera)


func _spawn_enemies() -> void:
	var first_def: EnemyDef
	for i in _count:
		var id := _enemy_ids[i % _enemy_ids.size()]
		var def := load(DEF_DIR + id + ".tres") as EnemyDef
		if def == null:
			push_error("no enemy def " + id)
			continue
		if first_def == null:
			first_def = def
		if _still:
			def = def.duplicate() as EnemyDef
			def.wander_radius = 0.0
		var enemy := EnemyFactory.spawn(def, i)
		enemy.position = Vector3((i - (_count - 1) * 0.5) * 1.8, 0.0, 6.0 + (i % 2) * 1.2)
		enemy.rotation_degrees.y = 0.0  # faces -Z
		add_child(enemy)
		_enemies.append(enemy)
		if _clip != &"" and enemy.visual != null:
			enemy.set_physics_process(false)
			enemy.visual.play(_clip, 1.0, 0.0)
	_target = CharacterBody3D.new()
	_target.collision_layer = 2
	_target.collision_mask = 1
	_target.add_to_group(&"player")
	var tshape := CollisionShape3D.new()
	var capsule := CapsuleShape3D.new()
	tshape.shape = capsule
	tshape.position.y = 0.9
	_target.add_child(tshape)
	var health := Health.new()
	health.name = &"Health"
	health.max_health = 1000.0
	_target.add_child(health)
	var marker := MeshInstance3D.new()
	var marker_mesh := CylinderMesh.new()
	marker_mesh.top_radius = 0.25
	marker_mesh.bottom_radius = 0.25
	marker_mesh.height = 1.8
	marker.mesh = marker_mesh
	marker.position.y = 0.9
	var marker_material := StandardMaterial3D.new()
	marker_material.albedo_color = Color(0.2, 0.4, 0.8)
	marker_mesh.material = marker_material
	_target.add_child(marker)
	_target.position = Vector3(0, 0, 6.0 - _target_gap)
	if _calm:
		_target.position = Vector3(300, 0, 300)
	add_child(_target)


func _process(_delta: float) -> void:
	_frame += 1
	# (--kill=N: everything dies at frame N: to look at the corpses and the blood)
	if _kill_at >= 0 and _frame == _kill_at:
		for enemy: Enemy in _enemies:
			if is_instance_valid(enemy):
				enemy.health.apply_hit(DamageInfo.make(9999.0, DamageInfo.Type.BULLET, _target))
	var centre := Vector3(0, _look_y, 3.0)
	if not _enemies.is_empty() and is_instance_valid(_enemies[0]):
		centre = _enemies[0].global_position + Vector3(0, _look_y, 0)
	var yaw := deg_to_rad(_yaw)
	_camera.position = centre + Vector3(sin(yaw), 0.15, -cos(yaw)) * -_distance * Vector3(1, 1, 1)
	_camera.look_at(centre)
	if _sheet > 0 and _capture != "":
		var index := (_frame - _capture_frame) / _sheet_step
		if _frame >= _capture_frame and (_frame - _capture_frame) % _sheet_step == 0:
			get_viewport().get_texture().get_image().save_png(
				_capture.replace(".png", "_%02d.png" % index)
			)
			if index >= _sheet - 1:
				print("ENEMY_LAB sheet done")
				get_tree().quit()
		return
	if _capture != "" and _frame == _capture_frame:
		for e: Enemy in _enemies:
			print(
				"ENEMY_LAB enemy %s state %d pos %s floor %s"
				% [e.def.id, e.state, e.global_position, e.is_on_floor()]
			)
		print("ENEMY_LAB camera ", _camera.global_position)
		get_viewport().get_texture().get_image().save_png(_capture)
		print("ENEMY_LAB captured ", _capture)
		get_tree().quit()


func _unhandled_key_input(event: InputEvent) -> void:
	if not (event is InputEventKey and event.pressed):
		return
	var key := (event as InputEventKey).keycode
	if key == KEY_K:
		for enemy: Enemy in _enemies:
			if is_instance_valid(enemy):
				enemy.health.apply_hit(DamageInfo.make(9999.0, DamageInfo.Type.BULLET, _target))
	elif key == KEY_SPACE:
		var nearest: Enemy
		for enemy: Enemy in _enemies:
			if (
				is_instance_valid(enemy)
				and enemy.state != Enemy.State.DEAD
				and (
					nearest == null
					or (
						enemy.global_position.distance_to(_target.global_position)
						< nearest.global_position.distance_to(_target.global_position)
					)
				)
			):
				nearest = enemy
		if nearest != null:
			nearest.health.apply_hit(
				(
					DamageInfo
					. make(30.0, DamageInfo.Type.BULLET, _target)
					. at(nearest.global_position + Vector3.UP * 1.6)
					. pushing(3.0, 0.3)
				)
			)
	elif key == KEY_N:
		EnemyNoise.emit(get_tree(), _target.global_position, 30.0, _target)

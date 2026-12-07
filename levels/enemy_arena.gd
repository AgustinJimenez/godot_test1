extends Node3D
## A playable field to fight enemies in: the real Player with a pistol, a machine gun, a stick, ammo
## and bandages, a navmesh over open ground with some cover,
## and a spawner for each kind: zombies (walkers, runners and a brute), a wolf pack, boars, bears
## and deer.
## godot --path . res://levels/enemy_arena.tscn      (Esc as in every level; the HUD shows health
## and ammo)

const PLAYER := preload("res://actors/player/player.tscn")
const DEF_DIR := "res://systems/enemies/defs/"

var player: Node3D
var _capture := ""
var _capture_frame := 300
var _focus := ""
var _camera: Camera3D
var _frame := 0
var _rush := false
var _fps_samples: Array[float] = []


func _ready() -> void:
	# --focus=<enemy id> --capture=<png> --capture-frame=<n>: a screenshot beside the first enemy of
	# that kind (for checking looks)
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--focus="):
			_focus = arg.trim_prefix("--focus=")
		elif arg.begins_with("--capture="):
			_capture = arg.trim_prefix("--capture=")
		elif arg.begins_with("--capture-frame="):
			_capture_frame = int(arg.trim_prefix("--capture-frame="))
		# every enemy starts hunting the player (a stress test: fps and health are logged every 2 s)
		elif arg == "--rush":
			_rush = true
	_build_world()
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0, 0.1, 0)
	await get_tree().physics_frame
	_give_items()
	_spawners()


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
	sun.rotation_degrees = Vector3(-48, -35, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var region := NavigationRegion3D.new()
	add_child(region)
	var ground := StaticBody3D.new()
	ground.collision_layer = 1
	region.add_child(ground)
	var mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(400, 400)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.3, 0.34, 0.24)
	material.roughness = 1.0
	plane.material = material
	mesh.mesh = plane
	ground.add_child(mesh)
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(400, 1, 400)
	shape.shape = box
	shape.position.y = -0.5
	ground.add_child(shape)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var stone_material := StandardMaterial3D.new()
	stone_material.albedo_color = Color(0.45, 0.44, 0.42)
	stone_material.roughness = 0.95
	for i in 40:  # boulders and low walls: cover to run around and to path around
		var block := StaticBody3D.new()
		block.collision_layer = 1
		var size := Vector3(
			rng.randf_range(1.2, 5.0), rng.randf_range(0.8, 2.6), rng.randf_range(1.2, 5.0)
		)
		var block_mesh := MeshInstance3D.new()
		var cube := BoxMesh.new()
		cube.size = size
		cube.material = stone_material
		block_mesh.mesh = cube
		block.add_child(block_mesh)
		var block_shape := CollisionShape3D.new()
		var block_box := BoxShape3D.new()
		block_box.size = size
		block_shape.shape = block_box
		block.add_child(block_shape)
		var angle := rng.randf() * TAU
		var distance := rng.randf_range(14.0, 110.0)
		block.position = Vector3(cos(angle) * distance, size.y * 0.5, sin(angle) * distance)
		block.rotation.y = rng.randf() * TAU
		region.add_child(block)
	var navmesh := NavigationMesh.new()
	navmesh.agent_radius = 0.5
	navmesh.cell_size = 0.25
	navmesh.geometry_parsed_geometry_type = NavigationMesh.PARSED_GEOMETRY_STATIC_COLLIDERS
	navmesh.geometry_collision_mask = 1
	region.navigation_mesh = navmesh
	region.bake_navigation_mesh(false)


func _give_items() -> void:
	var inventory := player.get_node_or_null(^"Inventory") as Inventory
	if inventory == null:
		return
	inventory.add_item(load("res://items/pistol_9mm.tres"), 1)
	inventory.add_item(load("res://items/machine_gun.tres"), 1)
	inventory.add_item(load("res://items/stick.tres"), 1)
	inventory.add_item(load("res://items/ammo_9mm.tres"), 240)
	inventory.add_item(load("res://items/bandage.tres"), 4)


func _spawn_group(
	position: Vector3,
	ids: Array,
	weights: PackedFloat32Array,
	count: int,
	radius: float,
	alerted: bool = false
) -> void:
	var spawner := EnemySpawner.new()
	var defs: Array[EnemyDef] = []
	for id: String in ids:
		defs.append(load(DEF_DIR + id + ".tres") as EnemyDef)
	spawner.defs = defs
	spawner.weights = weights
	spawner.spawn_at_start = count
	spawner.max_alive = count
	spawner.spawn_radius = radius
	spawner.respawn_seconds = 40.0
	spawner.min_player_distance = 16.0
	spawner.start_alerted = alerted or _rush
	spawner.position = position
	add_child(spawner)


func _spawners() -> void:
	_spawn_group(
		Vector3(0, 0, -60),
		["zombie_walker", "zombie_runner", "zombie_spitter", "zombie_brute"],
		PackedFloat32Array([6, 2, 2, 1]),
		9,
		30.0
	)
	_spawn_group(Vector3(70, 0, 20), ["wolf"], PackedFloat32Array([1]), 4, 14.0)
	_spawn_group(Vector3(-70, 0, 10), ["boar"], PackedFloat32Array([1]), 3, 16.0)
	_spawn_group(Vector3(-40, 0, 70), ["bear"], PackedFloat32Array([1]), 2, 14.0)
	_spawn_group(Vector3(40, 0, 80), ["deer"], PackedFloat32Array([1]), 5, 20.0)


func _process(_delta: float) -> void:
	_frame += 1
	if _rush and _frame % 120 == 0:
		var hp := (player.get_node("Health") as Health).current if player != null else -1.0
		var close := 0
		var fighting := 0
		for node: Node in get_tree().get_nodes_in_group(&"enemies"):
			var enemy := node as Enemy
			if enemy == null or player == null:
				continue
			if enemy.global_position.distance_to(player.global_position) < 12.0:
				close += 1
			if enemy.state == Enemy.State.ATTACK:
				fighting += 1
		_fps_samples.append(Engine.get_frames_per_second())
		print(
			(
				"ARENA_RUSH t=%.0fs fps=%d enemies=%d within12m=%d attacking=%d player_hp=%.0f"
				% [
					_frame / 60.0,
					Engine.get_frames_per_second(),
					get_tree().get_nodes_in_group(&"enemies").size(),
					close,
					fighting,
					hp
				]
			)
		)
	if _capture == "":
		return
	if _focus != "" and _camera == null:
		_camera = Camera3D.new()
		add_child(_camera)
		_camera.current = true
	if _camera != null:
		for node: Node in get_tree().get_nodes_in_group(&"enemies"):
			var enemy := node as Enemy
			if enemy != null and String(enemy.def.id) == _focus:
				var centre := enemy.global_position + Vector3(0, 0.9, 0)
				_camera.global_position = centre + Vector3(-3.5, 0.6, 5.0)
				_camera.look_at(centre)
				break
	if _frame == _capture_frame:
		get_viewport().get_texture().get_image().save_png(_capture)
		print("ARENA captured ", _capture)
		get_tree().quit()

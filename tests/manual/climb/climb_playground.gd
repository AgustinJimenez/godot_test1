extends Node3D
## The climb playground (task 109): one scene with every traversal the climb has, to play by hand (the labs are scripted). Open it and Play Scene (F6): the mouse is captured as in the game, the player stands at the
## start (south, looking north). Stations in a row from west to east, each with a sign; see `_stations`. `-- --smoke` builds it, runs 90 frames and prints PLAYGROUND_OK.
## godot --path . res://tests/manual/climb/climb_playground.tscn

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

var player: Player
var _pool: ClimbPlaygroundPool
var climb: PlayerClimb
var _frames := 0
var _smoke := false
var _stats: Label ## fps (average over the last second), frame ms, draw calls and primitives: what Play Scene shows
var _fps_time := 0.0
var _fps_frames := 0
var _pool_check := false
var _pool_failures: Array[String] = []
var _pool_min_y := 0.0
var _pool_float_y := 0.0
var _pool_hard := 0


func _ready() -> void:
	_smoke = "--smoke" in OS.get_cmdline_user_args()
	_pool_check = "--pool-check" in OS.get_cmdline_user_args()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.45, 0.55, 0.65)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.7, 0.7, 0.75)
	add_child(environment)
	if "--no-world" in OS.get_cmdline_user_args():
		_floor_only()
	else:
		_floor_and_pool()
		_stations()
	HumanAvatar.build_without_head_hair = "--bald" in OS.get_cmdline_user_args() # (the head hair is the game's level 1; `-- --bald` leaves it off)
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 6.0)
	var args := OS.get_cmdline_user_args()
	if not "--no-v2" in args:
		INSTALL_V2.install(player.body, player.skeleton)
	if not "--no-climb" in args:
		climb = INSTALL_CLIMB.install(player)
		if "--off-handik" in args:
			player.skeleton.get_node("HandHoldIK").active = false
		if "--off-ledge" in args:
			player.skeleton.get_node("LedgeHands").active = false
		if "--off-lines" in args:
			for g in [&"rope_swing", &"zipline", &"monkey_bars"]:
				for n in get_tree().get_nodes_in_group(g):
					n.queue_free()
	player.body.generated_idle_enabled = not "--old-idle" in OS.get_cmdline_user_args() # (the generated idle with its breaths, head turns and sways)
	_pool.target = player
	_hud()


func _process(delta: float) -> void:
	_fps_time += delta
	_fps_frames += 1
	if _fps_time >= 1.0 and _stats != null:
		_stats.text = "%d fps (avg of the last second), %.1f ms a frame, %d draw calls, %.2f M primitives, hair %s" % [roundi(_fps_frames / _fps_time), 1000.0 * _fps_time / _fps_frames, Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME) / 1.0e6, "off" if HumanAvatar.build_without_head_hair else "on"]
		_fps_time = 0.0
		_fps_frames = 0


func _physics_process(_delta: float) -> void:
	_frames += 1
	if "--idle-check" in OS.get_cmdline_user_args():
		_idle_check()
		return
	if _pool_check:
		_pool_step()
		return
	if "--perf" in OS.get_cmdline_user_args() and _frames in [240, 540]:
		print("PERF frame %d: process %.2f ms physics %.2f ms objects %d nodes %d bodies %d fps %d draws %d prims %d" % [_frames, Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0, Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0, Performance.get_monitor(Performance.OBJECT_COUNT), Performance.get_monitor(Performance.OBJECT_NODE_COUNT), Performance.get_monitor(Performance.PHYSICS_3D_ACTIVE_OBJECTS), Engine.get_frames_per_second(), Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME)])
		if false:
			var rows := []
			for n in player.find_children("*", "MeshInstance3D", true, false):
				var mi := n as MeshInstance3D
				if mi.mesh != null and mi.visible:
					var tris := 0
					for sidx in mi.mesh.get_surface_count():
						var arrays := mi.mesh.surface_get_arrays(sidx)
						var idx = arrays[Mesh.ARRAY_INDEX]
						tris += (idx.size() if idx != null else arrays[Mesh.ARRAY_VERTEX].size()) / 3
					rows.append([tris, String(mi.get_path()).trim_prefix(String(player.get_path())), mi.mesh.get_class(), mi.cast_shadow])
			rows.sort_custom(func(a, b): return a[0] > b[0])
			for r in rows.slice(0, 8):
				print("PERFMESH ", r)
		if _frames == 540:
			get_tree().quit()
	if _smoke and _frames == 90:
		var ok := climb != null and player.is_on_floor() and absf(player.global_position.y) < 0.3
		print("PLAYGROUND_%s state=%d y=%.2f floor=%s" % ["OK" if ok else "FAIL", climb.state, player.global_position.y, player.is_on_floor()])
		get_tree().quit(0 if ok else 1)


## `-- --pool-check`: walks into the pool (it floats), dives (crouch), surfaces (jump), then drops in from the tower (it must end up swimming, with no hard landing). Prints POOL_CHECK.
func _pool_step() -> void:
	var f := _frames
	if f == 1:
		player.global_position = Vector3(60.5, 0.05, 6.0)
		player.velocity = Vector3.ZERO
	if f < 150:
		player.movement_input_override = Vector2(1.0, 0.0) # (east, into the pool)
	elif f >= 150 and f < 230:
		player.movement_input_override = Vector2.ZERO
		if f == 160 and not _pool.swimming:
			_pool_failures.append("not swimming 1.6 s after walking into the pool (y %.2f)" % player.global_position.y)
		if f == 225:
			_pool_float_y = player.global_position.y
			if _pool_float_y < -2.0 or _pool_float_y > -0.9:
				_pool_failures.append("floats at y %.2f (the surface is -0.3: the feet should hang about 1.2 m under it)" % _pool_float_y)
	elif f >= 230 and f < 330:
		Input.action_press(&"crouch") # (dive)
		_pool_min_y = minf(_pool_min_y, player.global_position.y)
	elif f == 330:
		Input.action_release(&"crouch")
		if _pool_min_y > -2.2:
			_pool_failures.append("dived only to y %.2f (the pool is 3 m deep)" % _pool_min_y)
	elif f >= 330 and f < 420:
		Input.action_press(&"jump") # (rise)
	elif f == 420:
		Input.action_release(&"jump")
		if player.global_position.y < _pool_min_y + 0.8:
			_pool_failures.append("did not rise (y %.2f from %.2f)" % [player.global_position.y, _pool_min_y])
	elif f == 421:
		player.global_position = Vector3(60.0, 2.6, 0.0) # (on top of the tower, the pool 2 m to the east)
		player.velocity = Vector3.ZERO
		_pool_hard = player.hard_landings + player.landing_rolls
	elif f > 421 and f < 580:
		player.movement_input_override = Vector2(1.0, 0.0)
	elif f == 580:
		player.movement_input_override = Vector2.ZERO
	elif f == 640:
		if not _pool.swimming:
			_pool_failures.append("not swimming after dropping in from the tower (y %.2f)" % player.global_position.y)
		player.movement_input_override = Vector2(-1.0, 0.0) # (west, toward the steps by the deck)
	elif f > 640 and f < 900:
		player.movement_input_override = Vector2(-1.0, 0.0)
		if _pool.swimming:
			Input.action_press(&"jump") # (rise onto the steps while floating: held, as a player does)
		else:
			Input.action_release(&"jump")
	elif f == 900:
		Input.action_release(&"jump")
		player.movement_input_override = Vector2.ZERO
		if player.global_position.x > 62.5 or player.global_position.y < -0.6:
			_pool_failures.append("could not leave the pool by the steps (x %.2f, y %.2f)" % [player.global_position.x, player.global_position.y])
	elif f == 960:
		if player.hard_landings + player.landing_rolls != _pool_hard:
			_pool_failures.append("a hard landing / roll in the water")
		print("POOL_CHECK %s float_y=%.2f dived_to=%.2f swimming=%s %s" % ["PASS" if _pool_failures.is_empty() else "FAIL", _pool_float_y, _pool_min_y, _pool.swimming, "; ".join(_pool_failures)])
		get_tree().quit(0 if _pool_failures.is_empty() else 1)


func _stations() -> void:
	# 1: a wall of holds (x = -24): walk up to it and jump, then up / down / sideways with the move keys, up past the top to mantle
	_box(Vector3(-24.0, 3.0, -3.0), Vector3(8.0, 6.0, 0.4))
	var holds := ClimbHoldWall.new()
	add_child(holds)
	holds.position = Vector3(-24.0, 0.6, -2.8)
	_sign(Vector3(-24.0, 2.2, 1.0), "1  WALL OF HOLDS\nJump at the wall, then move keys\n(up past the top to pull up)")
	# 2: a rope swing (x = -16): stand under the rope's end and press jump, forward / back pump, jump lets go
	var swing := ClimbRopeSwing.new()
	swing.length = 10.0 # (it hangs down to the floor: the hands take it anywhere along it)
	add_child(swing)
	swing.position = Vector3(-16.0, 10.2, 0.0)
	_box(Vector3(-16.0, 10.5, 0.0), Vector3(0.9, 0.6, 0.9), Color(0.62, 0.27, 0.2)) # (the brick block the rope hangs from)
	_sign(Vector3(-16.0, 3.4, 2.0), "2  ROPE SWING\nJump at the rope anywhere along it to grab\nW / S climb up / down the rope\nsprint + W / S pump the swing, jump lets go, crouch drops")
	# 3: monkey bars (x = -8): stand under the bar and press jump, W / S along it, jump lets go forward, crouch drops
	var bars := ClimbMonkeyBars.new()
	bars.end = Vector3(8.0, 0.0, 0.0)
	add_child(bars)
	bars.position = Vector3(-10.0, 2.75, 0.0)
	_box(Vector3(-10.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_box(Vector3(-2.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_sign(Vector3(-6.0, 3.4, 2.0), "3  MONKEY BARS\nStand under the bar, jump to grab\nW / S along it, jump lets go, crouch drops")
	# 4: a beam (x = 0): steps up (jump), a 1 m platform, an 8 m beam 0.3 m wide, a far platform. Push sideways: a short push is caught, a held one falls. Walk back (S) on the beam: it pivots.
	_box(Vector3(0.0, 0.25, 1.1), Vector3(3.0, 0.5, 1.4))
	_box(Vector3(0.0, 0.5, -1.0), Vector3(3.0, 1.0, 3.0))
	_box(Vector3(0.0, 0.5, -6.5), Vector3(0.3, 1.0, 8.0))
	_box(Vector3(0.0, 0.5, -12.5), Vector3(3.0, 1.0, 4.0))
	_sign(Vector3(0.0, 2.6, 3.2), "4  BEAM\nSteps up to a platform, then the beam north\nA / D at the edge: caught if short, falls if held\nS on the beam: it pivots round")
	# 5: a ledge beside a wall (x = 8): walk onto the 0.7 m ledge from the west end, face the wall and press crouch: it shuffles along it (A / D)
	_box(Vector3(8.0, 1.2, -3.0), Vector3(12.0, 2.4, 0.4))
	_box(Vector3(8.0, 0.5, -2.45), Vector3(8.0, 1.0, 0.7))
	_box(Vector3(2.8, 0.25, -2.45), Vector3(2.0, 0.5, 0.7))
	_sign(Vector3(8.0, 3.0, 1.0), "5  LEDGE WALK\nOnto the ledge by the wall (jump up the steps),\nface the wall, crouch: A / D shuffle, crouch lets go")
	# 6: cover (x = 16): crouch beside the low wall, A / D slide, hold aim to stand up over it
	_box(Vector3(17.0, 0.6, -3.0), Vector3(4.0, 1.2, 0.4))
	_sign(Vector3(17.0, 2.4, 1.0), "6  COVER\nStand at the low wall facing it, press crouch\nA / D slide, hold aim to stand up, crouch leaves")
	# 7: a zipline (x = 24): stand under the line near its start and press jump; jump lets go
	var line := ClimbZipline.new()
	line.end = Vector3(16.0, -0.4, 0.0)
	add_child(line)
	line.position = Vector3(24.0, 2.8, 0.0)
	_box(Vector3(24.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_sign(Vector3(24.0, 3.8, 2.0), "7  ZIPLINE\nStand under the line, jump to grab it\nJump lets go early")
	# 8: a pole (x = 44) and a rope (x = 48): hug them with jump, W / S climb, A / D round, jump kicks off
	_pole(Vector3(44.0, 0.0, 0.0), 0.1, 5.0)
	_pole(Vector3(48.0, 0.0, 0.0), 0.03, 5.0)
	_sign(Vector3(46.0, 3.0, 2.0), "8  POLE and ROPE\nJump at them, W / S climb, A / D go round\nJump kicks off")
	# 10: a pool (x = 62 .. 78): a diving tower to jump from (grab its edge: 2.5 m), a 16 x 16 m basin 3 m deep. In the water: jump rises, crouch dives, the swim clips play.
	_box(Vector3(60.5, 1.25, 0.0), Vector3(3.0, 2.5, 3.0)) # (x 59 .. 62: its edge is the pool's edge)
	for step in 7: # (steps out of the pool, 0.375 m a step (the player steps up 0.4 at most), the top one 0.375 m under the deck, 3 m wide)
		var top := -0.375 * float(step + 1)
		_box(Vector3(62.25 + 0.5 * float(step), (-3.0 + top) * 0.5, 0.0), Vector3(0.5, top + 3.0, 3.0), Color(0.6, 0.66, 0.72))
	_sign(Vector3(70.0, 3.2, 10.0), "10  POOL\nSwim: walk in (over 1 m deep you float), jump rises, crouch dives\nDive: catch the tower's edge (jump at it), walk off it into the water")
	# 9: a tall wall with a ledge (x = 56): jump to grab the top edge, shimmy, hop up (jump + direction), pull up (W)
	_box(Vector3(56.0, 1.5, -3.0), Vector3(8.0, 3.0, 2.0)) # (3 m: the climb catches an edge up to 3.2 m above the feet)
	_sign(Vector3(56.0, 3.0, 1.0), "9  LEDGE\nJump at the edge to catch it, A / D shimmy,\nW pulls up, jump + direction hops")


## The floor, 4 m thick, with a hole 16 x 16 m and 3 m deep at x 62..78 for the pool, and the pool's swimming (the water stands at y = -0.3).
func _floor_and_pool() -> void:
	_box(Vector3(-2.0, -2.0, 0.0), Vector3(128.0, 4.0, 60.0)) # x -66 .. 62
	_box(Vector3(70.0, -2.0, -19.0), Vector3(16.0, 4.0, 22.0)) # north of the pool
	_box(Vector3(70.0, -2.0, 19.0), Vector3(16.0, 4.0, 22.0)) # south of it
	_box(Vector3(82.0, -2.0, 0.0), Vector3(8.0, 4.0, 60.0)) # east of it
	_box(Vector3(70.0, -3.2, 0.0), Vector3(16.0, 0.4, 16.0), Color(0.55, 0.62, 0.7)) # the pool's floor, its top at y = -3
	var water := MeshInstance3D.new()
	var water_mesh := BoxMesh.new()
	water_mesh.size = Vector3(16.0, 2.7, 16.0)
	water.mesh = water_mesh
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.15, 0.45, 0.75, 0.4)
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	water.material_override = material
	add_child(water)
	water.position = Vector3(70.0, -1.65, 0.0)
	_pool = ClimbPlaygroundPool.new()
	_pool.surface = -0.3
	_pool.area = Rect2(62.0, -8.0, 16.0, 16.0)
	add_child(_pool)


func _pole(at: Vector3, radius: float, height: float) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var cylinder := CylinderShape3D.new()
	cylinder.radius = radius
	cylinder.height = height
	shape.shape = cylinder
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var cylinder_mesh := CylinderMesh.new()
	cylinder_mesh.top_radius = radius
	cylinder_mesh.bottom_radius = radius
	cylinder_mesh.height = height
	mesh.mesh = cylinder_mesh
	body.add_child(mesh)
	add_child(body)
	body.position = at + Vector3(0.0, height * 0.5, 0.0)


func _box(at: Vector3, size: Vector3, color := Color(-1.0, 0.0, 0.0)) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	shape.shape = box
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = size
	mesh.mesh = box_mesh
	if color.r >= 0.0:
		var material := StandardMaterial3D.new()
		material.albedo_color = color
		material.roughness = 0.95
		mesh.material_override = material
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _sign(at: Vector3, text: String) -> void:
	var label := Label3D.new()
	label.text = text
	label.font_size = 28
	label.pixel_size = 0.008
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.modulate = Color(1.0, 0.95, 0.6)
	add_child(label)
	label.position = at


func _hud() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	var label := Label.new()
	label.text = "CLIMB PLAYGROUND  -  stations west to east: 1 hold wall, 2 rope swing, 3 monkey bars, 4 beam, 5 ledge walk, 6 cover, 7 zipline, 8 pole / rope, 9 ledge, 10 pool (swim / dive).  Esc frees the mouse."
	label.position = Vector2(12.0, 8.0)
	layer.add_child(label)
	_stats = Label.new()
	_stats.position = Vector2(12.0, 40.0)
	layer.add_child(_stats)


func _floor_only() -> void:
	var body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	(shape.shape as BoxShape3D).size = Vector3(200.0, 1.0, 200.0)
	shape.position = Vector3(0.0, -0.5, 0.0)
	body.add_child(shape)
	add_child(body)


var _idle_names: Array[String] = []
var _idle_steps: Array[float] = []
var _idle_pose := {}
var _idle_switch_steps: Array[float] = []


## `-- --idle-check`: stands 90 s and logs the clips the generated idle plays; the largest bone turn between two frames at a switch of clip must stay close to the ordinary frame-to-frame motion.
func _idle_check() -> void:
	if _frames < 60:
		return
	var name := String(player.body.anim_player.current_animation)
	var switched := _idle_names.is_empty() or _idle_names[-1] != name
	if switched:
		_idle_names.append(name)
	var worst := 0.0
	for bone in player.skeleton.get_bone_count():
		var q := player.skeleton.get_bone_pose_rotation(bone)
		if _idle_pose.has(bone):
			worst = maxf(worst, (_idle_pose[bone] as Quaternion).angle_to(q))
		_idle_pose[bone] = q
	if _frames > 90:
		(_idle_switch_steps if switched else _idle_steps).append(worst)
	if _frames == 60 + 90 * 60:
		var variants := {}
		for n in _idle_names:
			var key := n.trim_prefix("moves/gvhmr_HY_Idle_Default_v2").trim_prefix("_2")
			variants[key] = int(variants.get(key, 0)) + 1
		_idle_steps.sort()
		var typical := _idle_steps[_idle_steps.size() / 2]
		var p99 := _idle_steps[int(_idle_steps.size() * 0.99)]
		var worst_switch := 0.0
		for v in _idle_switch_steps:
			worst_switch = maxf(worst_switch, v)
		var ok := _idle_names.size() >= 8 and variants.size() >= 3 and worst_switch < maxf(p99 * 3.0, 0.02)
		print("IDLE_GAME_CHECK %s clips=%d variants=%s step median=%.4f p99=%.4f worst_switch=%.4f" % ["PASS" if ok else "FAIL", _idle_names.size(), variants, typical, p99, worst_switch])
		get_tree().quit(0 if ok else 1)

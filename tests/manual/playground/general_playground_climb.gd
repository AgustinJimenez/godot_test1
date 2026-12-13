extends Node
## The climb area of the general playground (task 109): the lab's floor is the FOOT IK AREA (ramps, stairs, the ragdoll area); south of it, on the same ground, the CLIMB AREA: the climb course (every traversal with a sign, and a pool), the ledge course, a row of teleport pads at its start (one per station, and back),
## a pad in the main area that leads there, and the climb, the foot IK and the generated idle on the lab's player. Built in a window, and headless only for its own checks: `-- --smoke`, `--pool-check`,
## `--idle-check`, `--perf` (the foot IK checks of the lab run without it, so their numbers are the same).
## Flags: `--old-idle` (the imported idle instead of the generated one), `--climb-start` (start in the course).

const TELEPORT_PAD := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_teleport_pad.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")
const ORIGIN := Vector3(0.0, 0.0, 150.0) ## the climb area's origin: its floor starts at the edge of the lab's 340 x 240 m floor (z 120) and goes on south, one walkable ground
const ENTRY_PAD := Vector3(-3.0, 0.0, 9.0) ## in the main area, beside the ragdoll pad (3, 0, 9)
const OWN_FLAGS := ["--smoke", "--pool-check", "--idle-check", "--perf", "--climb-start"]

var course: ClimbCourse
var player: Player
var _frames := 0
var _args := OS.get_cmdline_user_args()
var _stats: Label
var _fps_time := 0.0
var _fps_frames := 0
var _pool_failures: Array[String] = []
var _pool_min_y := 0.0
var _pool_float_y := 0.0
var _pool_hard := 0
var _idle_names: Array[String] = []
var _idle_steps: Array[float] = []
var _idle_pose := {}
var _idle_switch_steps: Array[float] = []


func _ready() -> void:
	var wanted := DisplayServer.get_name() != "headless"
	for flag: String in OWN_FLAGS:
		wanted = wanted or flag in _args
	if not wanted:
		return
	var lab := get_parent()
	player = lab.get_node_or_null("Player") as Player
	course = ClimbCourse.new()
	course.position = ORIGIN
	lab.add_child.call_deferred(course)
	await get_tree().process_frame
	await get_tree().process_frame
	if player == null:
		return
	if player.climb == null:
		INSTALL_CLIMB.install(player)
	player.body.generated_idle_enabled = not "--old-idle" in _args # (the generated idle with its breaths, head turns, sways and weight shifts)
	course.attach_player(player)
	_area_signs(lab)
	_pads(lab)
	_hud(lab)
	if "--climb-start" in _args or _own_check():
		_teleport(ORIGIN + Vector3(0.0, 0.05, 6.0), 0.0)
	set_physics_process(true)


func _own_check() -> bool:
	for flag: String in ["--smoke", "--pool-check", "--idle-check", "--perf"]:
		if flag in _args:
			return true
	return false


func _teleport(at: Vector3, yaw: float) -> void:
	player.global_position = at
	player.velocity = Vector3.ZERO
	player.rotation = Vector3(0.0, yaw, 0.0)


## A pad in the main area to the course, a row of pads at the course's start (one to each station, and back), each arriving 6 m south of its station looking north.
func _pads(lab: Node) -> void:
	var back := _pad(lab, "<<  BACK TO THE MAIN AREA", Color(0.2, 0.85, 1.0), ORIGIN + Vector3(-40.0, 0.0, 16.0))
	var entry := _pad(lab, "CLIMB COURSE  >>", Color(0.4, 1.0, 0.45), ENTRY_PAD)
	entry.target = back
	back.target = entry
	var x := -30.0
	for station: Array in course.stations:
		var pad := _pad(lab, String(station[0]), Color(1.0, 0.85, 0.3), ORIGIN + Vector3(x, 0.0, 16.0))
		pad.target = pad
		pad.arrival_position = ORIGIN + (station[1] as Vector3)
		pad.arrival_yaw = 0.0 # (looking north, at the station)
		x += 6.0


func _pad(lab: Node, text: String, color: Color, at: Vector3) -> Node3D:
	var pad: Node3D = TELEPORT_PAD.new()
	pad.label_text = text
	pad.color = color
	pad.position = at
	lab.add_child(pad)
	return pad


## Big signs that name the areas: one over the lab's start (the foot IK area), one at the seam between the two floors, one over the climb area's start.
func _area_signs(lab: Node) -> void:
	_big_sign(lab, Vector3(0.0, 9.0, -14.0), "FOOT IK AREA\nramps 15 / 30 / 45 deg and stairs to the east, the ragdoll area by the orange pad (x 3, z 9)\nthe climb area is south: walk on, or the green pad (x -3, z 9)", Color(0.4, 0.85, 1.0))
	_big_sign(lab, Vector3(0.0, 9.0, 118.0), "^  FOOT IK AREA   |   CLIMB AREA  v", Color(1.0, 1.0, 1.0))
	_big_sign(lab, ORIGIN + Vector3(-20.0, 9.0, 12.0), "CLIMB AREA\nthe row of pads goes to each station; the stations run west to east along the line of signs", Color(1.0, 0.85, 0.3))


func _big_sign(lab: Node, at: Vector3, text: String, color: Color) -> void:
	var label := Label3D.new()
	label.text = text
	label.font_size = 64
	label.pixel_size = 0.02
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.modulate = color
	label.outline_size = 16
	label.position = at
	lab.add_child(label)


func _hud(lab: Node) -> void:
	var layer := CanvasLayer.new()
	lab.add_child(layer)
	var label := Label.new()
	label.text = "Foot IK area north, climb area south (z > 120): walk on, or the green pad in the main area; in the climb area a row of pads goes to each station.  Esc frees the mouse."
	label.position = Vector2(12.0, 8.0)
	layer.add_child(label)
	_stats = Label.new()
	_stats.position = Vector2(12.0, 40.0)
	layer.add_child(_stats)


func _process(delta: float) -> void:
	_fps_time += delta
	_fps_frames += 1
	if _fps_time >= 1.0 and _stats != null:
		_stats.text = "%d fps (avg of the last second), %.1f ms a frame, %d draw calls, %.2f M primitives" % [roundi(_fps_frames / _fps_time), 1000.0 * _fps_time / _fps_frames,
				Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME) / 1.0e6]
		_fps_time = 0.0
		_fps_frames = 0


func _physics_process(_delta: float) -> void:
	if player == null or course == null or player.climb == null:
		return
	_frames += 1
	if "--idle-check" in _args:
		_idle_check()
	elif "--pool-check" in _args:
		_pool_step()
	elif "--perf" in _args and _frames in [240, 540]:
		print("PERF frame %d: process %.2f ms physics %.2f ms fps %d draws %d prims %d" % [_frames, Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0, Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0,
				Engine.get_frames_per_second(), Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME)])
		if _frames == 540:
			get_tree().quit()
	elif "--smoke" in _args and _frames == 90:
		var ok := player.is_on_floor() and absf(player.global_position.y - ORIGIN.y) < 0.3 and player.global_position.distance_to(ORIGIN + Vector3(0.0, 0.0, 6.0)) < 3.0
		print("PLAYGROUND_%s state=%d y=%.2f floor=%s at %s" % ["OK" if ok else "FAIL", player.climb.state, player.global_position.y, player.is_on_floor(), player.global_position])
		get_tree().quit(0 if ok else 1)


## `-- --pool-check`: walks into the pool (it floats), dives (crouch), surfaces (jump), drops in from the tower (it must end up swimming, with no hard landing), leaves by the steps. Prints POOL_CHECK.
func _pool_step() -> void:
	var f := _frames
	var pool := course.pool
	var y := player.global_position.y - ORIGIN.y
	if f == 1:
		_teleport(ORIGIN + Vector3(60.5, 0.05, 6.0), 0.0)
	if f < 150:
		player.movement_input_override = Vector2(1.0, 0.0) # (east, into the pool)
	elif f >= 150 and f < 230:
		player.movement_input_override = Vector2.ZERO
		if f == 160 and not pool.swimming:
			_pool_failures.append("not swimming 1.6 s after walking into the pool (y %.2f)" % y)
		if f == 225:
			_pool_float_y = y
			if _pool_float_y < -2.0 or _pool_float_y > -0.9:
				_pool_failures.append("floats at y %.2f (the surface is -0.3: the feet should hang about 1.2 m under it)" % _pool_float_y)
	elif f >= 230 and f < 330:
		Input.action_press(&"crouch") # (dive)
		_pool_min_y = minf(_pool_min_y, y)
	elif f == 330:
		Input.action_release(&"crouch")
		if _pool_min_y > -2.2:
			_pool_failures.append("dived only to y %.2f (the pool is 3 m deep)" % _pool_min_y)
	elif f >= 330 and f < 420:
		Input.action_press(&"jump") # (rise)
	elif f == 420:
		Input.action_release(&"jump")
		if y < _pool_min_y + 0.8:
			_pool_failures.append("did not rise (y %.2f from %.2f)" % [y, _pool_min_y])
	elif f == 421:
		_teleport(ORIGIN + Vector3(60.0, 2.6, 0.0), 0.0) # (on top of the tower, the pool 2 m to the east)
		_pool_hard = player.hard_landings + player.landing_rolls
	elif f > 421 and f < 580:
		player.movement_input_override = Vector2(1.0, 0.0)
	elif f == 580:
		player.movement_input_override = Vector2.ZERO
	elif f == 640:
		if not pool.swimming:
			_pool_failures.append("not swimming after dropping in from the tower (y %.2f)" % y)
		player.movement_input_override = Vector2(-1.0, 0.0) # (west, toward the steps by the deck)
	elif f > 640 and f < 900:
		player.movement_input_override = Vector2(-1.0, 0.0)
		if pool.swimming:
			Input.action_press(&"jump") # (rise onto the steps while floating: held, as a player does)
		else:
			Input.action_release(&"jump")
	elif f == 900:
		Input.action_release(&"jump")
		player.movement_input_override = Vector2.ZERO
		if player.global_position.x - ORIGIN.x > 62.5 or y < -0.6:
			_pool_failures.append("could not leave the pool by the steps (x %.2f, y %.2f)" % [player.global_position.x - ORIGIN.x, y])
	elif f == 960:
		if player.hard_landings + player.landing_rolls != _pool_hard:
			_pool_failures.append("a hard landing / roll in the water")
		print("POOL_CHECK %s float_y=%.2f dived_to=%.2f swimming=%s %s" % ["PASS" if _pool_failures.is_empty() else "FAIL", _pool_float_y, _pool_min_y, pool.swimming, "; ".join(_pool_failures)])
		get_tree().quit(0 if _pool_failures.is_empty() else 1)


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

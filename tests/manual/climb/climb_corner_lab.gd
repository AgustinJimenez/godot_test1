extends Node3D
## Corners (task 109): a ledge that goes round a pillar (outside corners) or round the inside of a room (inside corners), hopped along with the action key and a direction held, the way a player
## goes round it. `-- --corner-check [--corner=out|in] [--video]` prints one CORNER_CHECK line (PASS / FAIL and the numbers).

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")
const LEDGE_Y := 3.6 ## the ring's top
const TIMEOUT_FRAMES := 7000

var player: Player
var climb: PlayerClimb
var _variant := false
var _variant_frame := 0
var _variant_error := 0.0
var _pipe := false
var _pipe_frame := 0
var _pipe_x0 := 0.0
var _slip_hand_error := 0.0
var _grip := false
var _grip_phase := "hang"
var _grip_slips_seen := 0
var _inside := false
var _check := false
var _video := false
var _camera: Camera3D
var _frame := 0
var _phase := "wait"
var _phase_frame := 0
var _hops0 := 0
var _hops_done := 0
var _press_frames := 0
var _failures: Array[String] = []
var _start_pos := Vector3.ZERO
var _yaw_turned := 0.0
var _last_yaw := 0.0
var _max_off_ring := 0.0
var _seen_corners := 0
var _prev_ledge := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_check = "--corner-check" in args
	_video = "--video" in args
	_inside = "--corner=in" in args
	_grip = "--grip-check" in args
	_pipe = "--pipe-check" in args
	_variant = "--variant-check" in args
	_build()
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	var seed_value := 11
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--seed="):
			seed_value = arg.get_slice("=", 1).to_int()
	climb.shuffle.set_seed(seed_value)
	var ledge := _start_ledge()
	player.global_position = Vector3(0.0, 0.0, 0.0)
	climb._ledge = ledge
	player.global_position = climb._hang_position()
	player.rotation.y = atan2(-(-(ledge["normal"] as Vector3)).x, -(-(ledge["normal"] as Vector3)).z) if false else 0.0
	climb.face(-(ledge["normal"] as Vector3), 1.0)
	_start_pos = player.global_position
	if _video:
		_camera = Camera3D.new()
		add_child(_camera)
		_camera.make_current()


func _box(at: Vector3, size: Vector3) -> void:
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
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _build_pipe() -> void:
	_box(Vector3(0.0, 4.0, -0.5), Vector3(14.0, 8.0, 1.0)) # a wall, its face at z = 0
	var pipe := StaticBody3D.new()
	pipe.collision_layer = 1
	var shape := CollisionShape3D.new()
	var cyl := CylinderShape3D.new()
	cyl.radius = 0.1
	cyl.height = 10.0
	shape.shape = cyl
	pipe.add_child(shape)
	var mesh := MeshInstance3D.new()
	var cmesh := CylinderMesh.new()
	cmesh.top_radius = 0.1
	cmesh.bottom_radius = 0.1
	cmesh.height = 10.0
	mesh.mesh = cmesh
	pipe.add_child(mesh)
	add_child(pipe)
	pipe.rotation_degrees = Vector3(0.0, 0.0, 90.0) # (along x)
	pipe.position = Vector3(0.0, 3.0, 0.35) # (a pipe on brackets, 0.25 m off the wall)


func _build() -> void:
	if _pipe:
		_build_pipe()
		var light := DirectionalLight3D.new()
		add_child(light)
		_box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0))
		return
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0))
	var t := 0.14 # the ledge's thickness
	if not _inside:
		_box(Vector3(0.0, 4.0, 0.0), Vector3(4.0, 8.0, 4.0)) # the pillar
		_box(Vector3(0.0, LEDGE_Y - t * 0.5, 0.0), Vector3(4.6, t, 4.6)) # the ring round it (a plate 0.3 wider than the pillar)
	else:
		for wall in [[Vector3(0, 4, -3.25), Vector3(7, 8, 0.5)], [Vector3(0, 4, 3.25), Vector3(7, 8, 0.5)], [Vector3(-3.25, 4, 0), Vector3(0.5, 8, 7)], [Vector3(3.25, 4, 0), Vector3(0.5, 8, 7)]]:
			_box(wall[0], wall[1])
		for slab in [[Vector3(0, LEDGE_Y - t * 0.5, -2.85), Vector3(6, t, 0.3)], [Vector3(0, LEDGE_Y - t * 0.5, 2.85), Vector3(6, t, 0.3)], [Vector3(-2.85, LEDGE_Y - t * 0.5, 0), Vector3(0.3, t, 6)], [Vector3(2.85, LEDGE_Y - t * 0.5, 0), Vector3(0.3, t, 6)]]:
			_box(slab[0], slab[1])


## The ledge the player begins on: the middle of a side of the ring, looking at the wall.
func _start_ledge() -> Dictionary:
	if _pipe:
		return {"point": Vector3(0.0, 3.1, 0.45), "normal": Vector3(0.0, 0.0, 1.0), "top": 3.1}
	if not _inside:
		return {"point": Vector3(0.0, LEDGE_Y, 2.3), "normal": Vector3(0.0, 0.0, 1.0), "top": LEDGE_Y}
	return {"point": Vector3(-1.5, LEDGE_Y, -2.7), "normal": Vector3(0.0, 0.0, 1.0), "top": LEDGE_Y}


func _physics_process(_delta: float) -> void:
	_frame += 1
	_phase_frame += 1
	Input.action_release(&"jump")
	if _phase == "wait":
		if _phase_frame == 1:
			if "--hard-catch" in OS.get_cmdline_user_args():
				player.velocity = Vector3(0.0, -8.0, 0.0) # (a catch out of a fall)
			climb._catch(_start_ledge())
			climb._begin_adapt(0.0, 0.2)
		if climb.state == PlayerClimb.State.HANG and climb.ready_for_input():
			_phase = "go"
			_phase_frame = 0
		return
	if climb.corners_made != _seen_corners:
		_seen_corners = climb.corners_made
		print("CORNER from ", str(_prev_ledge), " to ", str(climb._hop_to))
	if climb.state == PlayerClimb.State.HANG:
		_prev_ledge = climb._ledge
	if _pipe:
		_pipe_step()
		return
	if _variant:
		_variant_step()
		return
	if _grip:
		_grip_step()
		return
	if climb.state == PlayerClimb.State.FREE:
		_fail("the player let go at %s" % str(player.global_position))
		return
	if climb.state == PlayerClimb.State.HANG and climb.ready_for_input():
		player.movement_input_override = Vector2(1.0, 0.0) # (right)
		Input.action_press(&"jump")
		_press_frames += 1
	elif climb.state == PlayerClimb.State.HOP:
		player.movement_input_override = null
	if climb.corners_made >= 4 and climb.state == PlayerClimb.State.HANG and climb.ready_for_input():
		_finish()
		return
	if _frame > TIMEOUT_FRAMES:
		_fail("timed out: %d corners, %d hops, ledge %s, body %s" % [climb.corners_made, climb.hops_made, str(climb._ledge), str(player.global_position)])


## Grip: hanging still with a fast drain, a hand slips (and the body drops), then both let go; on the ground the grip comes back.
func _grip_step() -> void:
	if _phase_frame == 1 and _grip_phase == "hang":
		climb.grip_enabled = true
		climb.grip.set_drain_hang(0.2)
		climb.grip.set_recover(0.5)
	match _grip_phase:
		"hang":
			if climb._slip_age < climb.SLIP_TIME and climb.hands != null and climb.hands.weight > 0.9: # (a slip: how far the wrists are from their holds)
				for side: StringName in [&"left", &"right"]:
					if climb.hands.targets.has(side) and climb.hands.debug_wrist.has(side) and not climb._regrip.has(side):
						_slip_hand_error = maxf(_slip_hand_error, (climb.hands.debug_wrist[side] as Vector3).distance_to(climb.hands.targets[side] as Vector3))
			if climb.state == PlayerClimb.State.FREE:
				_grip_phase = "fall"
				_phase_frame = 0
			elif _phase_frame > 1500:
				_fail("hanging still for %d frames never let go (grip %.2f, %d slips)" % [_phase_frame, climb.grip.get_grip(), climb.slips_made])
		"fall":
			if player.is_on_floor():
				_grip_phase = "recover"
				_phase_frame = 0
			elif _phase_frame > 600:
				_fail("did not land")
		"recover":
			if _phase_frame > 180:
				if climb.slips_made < 1:
					_failures.append("the grip ran out without a hand slipping first")
				if climb.grip_falls != 1:
					_failures.append("%d grip falls (wanted 1)" % climb.grip_falls)
				if climb.slips_made > 0 and _slip_hand_error > 0.1:
					_failures.append("in a slip the held hand was %.2f m from its hold (limit 0.10)" % _slip_hand_error)
				if float(climb.grip.get_grip()) < 0.6:
					_failures.append("the grip did not come back on the ground (%.2f)" % float(climb.grip.get_grip()))
				_finish()


## A pipe (round, 20 cm): found from below as an edge, hung from, and hopped along.
func _pipe_step() -> void:
	_pipe_frame += 1
	if _pipe_frame == 1:
		_pipe_x0 = player.global_position.x
		var found := ClimbProbe.find(player.get_world_3d(), Vector3(0.0, 1.0, 1.2), Vector3(0.0, 0.0, -1.0), player.collision_mask, [player.get_rid()])
		if found.is_empty():
			_failures.append("the pipe was not found as an edge from below")
		elif absf((found["top"] as float) - 3.1) > 0.08:
			_failures.append("the pipe's top read %.2f (3.10)" % found["top"])
	player.movement_input_override = Vector2(1.0, 0.0) if climb.state == PlayerClimb.State.HANG and climb.ready_for_input() else Vector2.ZERO
	if climb.state == PlayerClimb.State.HANG and climb.ready_for_input() and _pipe_frame % 30 == 0:
		Input.action_press(&"jump")
	else:
		Input.action_release(&"jump")
	if climb.state == PlayerClimb.State.FREE and _pipe_frame > 60:
		_failures.append("the player let go of the pipe at x %.2f" % player.global_position.x)
		_pipe_end()
	if _pipe_frame == 900:
		var along := player.global_position.x - _pipe_x0
		if along < 1.5:
			_failures.append("hopped only %.2f m along the pipe" % along)
		_pipe_end()


func _pipe_end() -> void:
	set_physics_process(false)
	print("PIPE_CHECK %s along=%.2f hops=%d %s" % ["PASS" if _failures.is_empty() else "FAIL", player.global_position.x - _pipe_x0, climb.hops_made, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


## Idle hang variants: the variant timer is brought forward; a variant clip plays and the hands stay on the ledge.
func _variant_step() -> void:
	_variant_frame += 1
	if _variant_frame == 5:
		climb._variant_next = climb._time + 0.2
	if climb._variant_clip != &"" and climb._time < climb._variant_until and climb.hands != null and climb.hands.weight > 0.9:
		for side: StringName in [&"left", &"right"]:
			if climb.hands.targets.has(side) and climb.hands.debug_wrist.has(side):
				_variant_error = maxf(_variant_error, (climb.hands.debug_wrist[side] as Vector3).distance_to(climb.hands.targets[side] as Vector3))
	if _variant_frame == 420:
		if climb.hang_variants_played < 1:
			_failures.append("no hang variant played in 7 s of idle hanging")
		if _variant_error > 0.1:
			_failures.append("a hang variant pulled a hand %.2f m off its hold (limit 0.10)" % _variant_error)
		print("VARIANT_CHECK %s played=%d hand_error=%.3f %s" % ["PASS" if _failures.is_empty() else "FAIL", climb.hang_variants_played, _variant_error, "; ".join(_failures)])
		get_tree().quit(0 if _failures.is_empty() else 1)


func _fail(reason: String) -> void:
	_failures.append(reason)
	_finish()


func _process(_delta: float) -> void:
	if _camera != null and player != null:
		var focus := player.global_position + Vector3(0.0, 0.8, 0.0)
		_camera.look_at_from_position(focus + Vector3(0.0, 1.0, 5.5), focus)


func _finish() -> void:
	set_physics_process(false)
	var hops := climb.hops_made
	if "--hard-catch" in OS.get_cmdline_user_args() and climb.fall_catches != 1:
		_failures.append("a catch at 8 m/s did not play the fall-catch clip (%d)" % climb.fall_catches)
	if climb.corners_made < 4 and not _grip and not ("--hard-catch" in OS.get_cmdline_user_args()):
		_failures.append("only %d corners (wanted 4)" % climb.corners_made)
	var back := Vector2(player.global_position.x, player.global_position.z).distance_to(Vector2(_start_pos.x, _start_pos.z))
	print("CORNER_CHECK %s mode=%s corners=%d hops=%d y=%.2f slips=%d slip_hand_error=%.3f %s" % ["PASS" if _failures.is_empty() else "FAIL", "in" if _inside else "out", climb.corners_made, hops, player.global_position.y, climb.slips_made, _slip_hand_error, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)

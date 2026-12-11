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
	_build()
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	climb.shuffle.set_seed(11)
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


func _build() -> void:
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
				if float(climb.grip.get_grip()) < 0.6:
					_failures.append("the grip did not come back on the ground (%.2f)" % float(climb.grip.get_grip()))
				_finish()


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
	print("CORNER_CHECK %s mode=%s corners=%d hops=%d y=%.2f %s" % ["PASS" if _failures.is_empty() else "FAIL", "in" if _inside else "out", climb.corners_made, hops, player.global_position.y, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)

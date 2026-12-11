extends Node3D
## Wall running (task 109): thrown along a wall in the air at a run, on the right and on the left, the body runs along it for about a second (it must go several metres along it, not fall at once,
## and come off it still moving). A kick-off with the action key leaves it away from the wall. `-- --wallrun-check [--video]` prints one WALLRUN_CHECK line.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

var player: Player
var climb: PlayerClimb
var _check := false
var _video := false
var _camera: Camera3D
var _case := 0
var _frame := 0
var _runs_before := 0
var _start := Vector3.ZERO
var _peak_along := 0.0
var _was_running := false
var _kicked := false
var _results: Array[String] = []
var _failures: Array[String] = []
# (wall side to run on: +1 right, -1 left; kick off with the action key)
const CASES := [[1, false], [-1, false], [1, true]]


func _ready() -> void:
	_check = "--wallrun-check" in OS.get_cmdline_user_args()
	_video = "--video" in OS.get_cmdline_user_args()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_box(Vector3(0.0, -0.2, 0.0), Vector3(80.0, 0.4, 80.0))
	_box(Vector3(2.0, 4.0, -15.0), Vector3(1.0, 8.0, 40.0)) # a wall on the +x side of the lane (its face at x = 1.5)
	_box(Vector3(-2.0, 4.0, -15.0), Vector3(1.0, 8.0, 40.0)) # and one on the -x side (face at x = -1.5)
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	_begin()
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


func _begin() -> void:
	var side: int = CASES[_case][0]
	# thrown along -z in the lane between the walls, 0.5 m from the wall on `side` (x = side * 1.0), 1.2 m up, at 6 m/s
	player.global_position = Vector3(float(side) * 0.95, 1.2, 4.0)
	player.velocity = Vector3(0.0, 2.0, -6.0)
	player.rotation.y = 0.0
	_frame = 0
	_runs_before = climb.wall_runs_made
	_start = player.global_position
	_was_running = false
	_kicked = false
	_peak_along = 0.0


func _physics_process(_delta: float) -> void:
	if not _check and not _video:
		return
	_frame += 1
	Input.action_press(&"sprint")
	player.movement_input_override = Vector2(0.0, -1.0)
	var running := climb.state == PlayerClimb.State.WALLRUN
	if running:
		_was_running = true
		_peak_along = maxf(_peak_along, _start.z - player.global_position.z)
		if bool(CASES[_case][1]) and not _kicked and _frame > 40:
			_kicked = true
			Input.action_press(&"jump")
	else:
		Input.action_release(&"jump")
	if _frame >= 200:
		_end_case()


func _end_case() -> void:
	var c: Array = CASES[_case]
	var runs := climb.wall_runs_made - _runs_before
	var ok := runs == 1 and _peak_along > 3.0 and _was_running
	_results.append("%s%s:%.1fm" % ["R" if c[0] == 1 else "L", "+kick" if c[1] else "", _peak_along])
	if not ok:
		_failures.append("case side %d kick %s: %d wall runs, %.1f m along the wall (wanted 1 and 3+)" % [c[0], str(c[1]), runs, _peak_along])
	if bool(c[1]) and player.global_position.y < 0.0:
		_failures.append("fell through the floor")
	_case += 1
	if _case >= CASES.size():
		set_physics_process(false)
		Input.action_release(&"sprint")
		print("WALLRUN_CHECK %s %s %s" % ["PASS" if _failures.is_empty() else "FAIL", " ".join(_results), "; ".join(_failures)])
		get_tree().quit(0 if _failures.is_empty() else 1)
	else:
		_begin()


func _process(_delta: float) -> void:
	if _camera != null and player != null:
		var focus := player.global_position + Vector3(0.0, 0.9, 0.0)
		_camera.look_at_from_position(focus + Vector3(-0.2, 0.6, 3.2), focus)

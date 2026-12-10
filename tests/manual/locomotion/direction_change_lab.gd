extends Node
## A run that changes direction: the chest's lean (PlayerInertiaLeanModifier) and the snaps of the final pose. The player sprints forward, reverses, strafes, turns diagonally and stops, on a flat floor,
## by scripted input. `--direction-check` grades it and prints DIRECTION_CHECK; `--joint-log` prints the snaps one by one. Run:
## godot --headless --fixed-fps 60 --path . res://tests/manual/locomotion/direction_change_lab.tscn -- --direction-check [--no-lean] [--joint-log]

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const RECORDER := preload("res://tests/manual/animation/skeleton_joint_recorder.gd")
## Each leg of the run: [name, input (x right, y back: -1 is forward), sprint, frames].
const LEGS := [
	["start", Vector2(0.0, -1.0), true, 150],
	["reverse", Vector2(0.0, 1.0), true, 150],
	["forward again", Vector2(0.0, -1.0), true, 150],
	["strafe", Vector2(1.0, 0.0), true, 120],
	["diagonal", Vector2(-0.7, -0.7), true, 120],
	["stop", Vector2.ZERO, false, 90],
]
const LEAN_REVERSE_MIN := 6.0 ## deg: the lean in the reversal's braking, at least
const LEAN_MAX := 19.0
const SNAP_TURN_MAX := 70.0 ## deg a joint may turn in one frame (the clip changes of the run: sprint to walk, back to forward)
const SNAP_BODY_MAX := 2

var player: Player
var _leg := 0
var _leg_frame := 0
var _frame := 0
var _log: Node
var _check := false
var _lean_peak: Dictionary = {} ## leg name -> the largest lean (deg)
var _speed_peak: Dictionary = {}
var _no_lean := false
var _no_stop := false
var _stop_frames := 0 ## physics frames the run-stop clip played
var _stop_end_speed := -1.0
var _failures: Array[String] = []
var _shots := false
var _camera: Camera3D
var _shot_dir := "/tmp"


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_check = "--direction-check" in args
	_no_lean = "--no-lean" in args
	_no_stop = "--no-stop" in args
	var floor_body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(400.0, 0.4, 400.0)
	shape.shape = box
	floor_body.add_child(shape)
	floor_body.position = Vector3(0.0, -0.2, 0.0)
	add_child(floor_body)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	player = PLAYER_SCENE.instantiate() as Player
	player.third_person_start = true
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	INSTALL_V2.install(player.body, player.skeleton)
	player.inertia_lean_enabled = not _no_lean
	player.run_stop_enabled = not _no_stop
	_log = RECORDER.new().setup(player.skeleton, "direction", "--joint-log=trace" in args, player.body.anim_player)
	_log.print_each = "--joint-log" in args or "--joint-log=trace" in args
	add_child(_log)
	for arg in args:
		if arg.begins_with("--shot-dir="):
			_shot_dir = arg.substr(11)
	_shots = "--shots" in args
	if _shots:
		_camera = Camera3D.new()
		add_child(_camera)
		_camera.make_current()


func _physics_process(_delta: float) -> void:
	_frame += 1
	if _frame < 60: # the player settles
		return
	Input.action_release(&"sprint")
	var leg: Array = LEGS[_leg]
	player.movement_input_override = leg[1]
	if leg[2]:
		Input.action_press(&"sprint")
	_leg_frame += 1
	var name: String = leg[0]
	if player._inertia_lean != null:
		_lean_peak[name] = maxf(float(_lean_peak.get(name, 0.0)), player._inertia_lean.lean_deg)
	if name == "stop" and player.body.is_action_active():
		_stop_frames += 1
	if name == "stop" and _leg_frame == 60:
		_stop_end_speed = Vector3(player.velocity.x, 0.0, player.velocity.z).length()
	_speed_peak[name] = maxf(float(_speed_peak.get(name, 0.0)), Vector3(player.velocity.x, 0.0, player.velocity.z).length())
	if _leg_frame >= int(leg[3]):
		_leg += 1
		_leg_frame = 0
		_log.phase = String(LEGS[mini(_leg, LEGS.size() - 1)][0])
		_log.mark("leg " + _log.phase)
		if _leg >= LEGS.size():
			_finish()


func _process(_delta: float) -> void:
	if _camera != null:
		if not _camera.current:
			_camera.make_current() # (the player's own camera takes over on its first frames)
		_camera.look_at_from_position(player.global_position + Vector3(3.5, 1.0, 0.0), player.global_position + Vector3(0.0, 0.95, 0.0))
	if _shots and _frame >= 60 and _leg < LEGS.size() and (LEGS[_leg][0] == "reverse") and _leg_frame in [8, 20, 32, 44, 56, 68, 80, 92, 110]:
		get_viewport().get_texture().get_image().save_png("%s/dir_%s_%d.png" % [_shot_dir, "nolean" if _no_lean else "lean", _leg_frame])


func _finish() -> void:
	Input.action_release(&"sprint")
	var worst_turn := 0.0
	var body_wide := {}
	for event: Dictionary in _log.events:
		if event["kind"] == "turn":
			worst_turn = maxf(worst_turn, event["value"])
		elif event["kind"] == "body":
			body_wide[event["phase"]] = int(body_wide.get(event["phase"], 0)) + 1
	var reverse_lean: float = _lean_peak.get("reverse", 0.0)
	if not _no_lean:
		if reverse_lean < LEAN_REVERSE_MIN:
			_failures.append("the reversal leaned only %.1f deg (wanted %.0f)" % [reverse_lean, LEAN_REVERSE_MIN])
		for name: String in _lean_peak:
			if _lean_peak[name] > LEAN_MAX:
				_failures.append("%s leaned %.1f deg (limit %.0f)" % [name, _lean_peak[name], LEAN_MAX])
	if not _no_stop and _stop_frames < 20:
		_failures.append("the run stop clip played %d frames (wanted 20+)" % _stop_frames)
	if _stop_end_speed > 0.3:
		_failures.append("still moving %.1f m/s 1 s after letting go" % _stop_end_speed)
	if worst_turn > SNAP_TURN_MAX:
		_failures.append("a joint turned %.0f deg in one frame (limit %.0f)" % [worst_turn, SNAP_TURN_MAX])
	for phase: String in body_wide:
		if body_wide[phase] > SNAP_BODY_MAX:
			_failures.append("%d body-wide jumps in %s" % [body_wide[phase], phase])
	print("DIRECTION_CHECK %s stop_frames=%d lean=%s speed=%s worst_turn=%.0f body_wide=%s %s" % ["PASS" if _failures.is_empty() else "FAIL", _stop_frames,
			str(_lean_peak.keys().map(func(k): return "%s:%.1f" % [k, _lean_peak[k]])), str(_speed_peak.keys().map(func(k): return "%s:%.1f" % [k, _speed_peak[k]])), worst_turn, str(body_wide), "; ".join(_failures)])
	get_tree().quit()

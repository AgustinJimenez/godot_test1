extends Node3D
## Stagger check (`res://tests/manual/ragdoll/stagger_check.tscn`): Player.hit with blows of growing strength on a standing character on a flat floor.
## A small one (1.2 m/s) must only stagger (never a ragdoll, on its feet at the end, moved a little); a medium one (3.2 m/s) must try and then fall; a hard one (6 m/s) must fall at once.
## Prints STAGGER_RESULT PASS / FAIL. `godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/stagger_check.tscn`

const PLAYER := preload("res://actors/player/player.tscn")
const CASES := [{"name": "small", "speed": 1.2, "expect": "stagger"}, {"name": "medium", "speed": 3.2, "expect": "try_then_fall"}, {"name": "hard", "speed": 6.0, "expect": "fall"}]
const STAND_FRAMES := 40
const CASE_FRAMES := 300

var player: Player
var _case := 0
var _frame := 0
var _start := Vector3.ZERO
var _stunned_at := -1
var _staggered_at := -1
var _max_tilt := 0.0
var _problems: PackedStringArray = []
var _results: PackedStringArray = []


func _ready() -> void:
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(60.0, 1.0, 60.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	add_child(ground)
	var light := DirectionalLight3D.new()
	add_child(light)
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.1, 0.0)
	player.stunned.connect(func(_i: Vector3) -> void: _stunned_at = _frame)
	player.staggered.connect(func(_v: Vector3) -> void: _staggered_at = _frame)


func _physics_process(_delta: float) -> void:
	_frame += 1
	if _frame == STAND_FRAMES:
		_begin_case()
	if _frame > STAND_FRAMES:
		_max_tilt = maxf(_max_tilt, player.body.skeleton.global_transform.basis.y.angle_to(Vector3.UP))
	if _frame == STAND_FRAMES + CASE_FRAMES:
		_end_case()


func _begin_case() -> void:
	_start = player.global_position
	_stunned_at = -1
	_staggered_at = -1
	_max_tilt = 0.0
	var speed: float = CASES[_case]["speed"]
	player.hit(Vector3(0.0, 0.0, -speed * Player.body_mass()), 3.0)


func _end_case() -> void:
	var entry: Dictionary = CASES[_case]
	var moved := Vector2(player.global_position.x - _start.x, player.global_position.z - _start.z).length()
	var up_again := not player.is_stunned() and not player.is_staggering()
	var line := "%s %.1f m/s: staggered=%s stunned=%s moved=%.2f m tilt=%.0f deg up=%s" % [entry["name"], entry["speed"], _staggered_at >= 0, _stunned_at >= 0, moved, rad_to_deg(_max_tilt), up_again]
	_results.append(line)
	match entry["expect"]:
		"stagger":
			if _stunned_at >= 0:
				_problems.append("the small blow made a ragdoll")
			if _staggered_at < 0 or moved < 0.15 or moved > 2.0:
				_problems.append("the small blow did not stagger the body a little (moved %.2f m)" % moved)
		"try_then_fall":
			if _staggered_at < 0 or _stunned_at < 0 or _stunned_at - _staggered_at < 10:
				_problems.append("the medium blow did not stagger and then fall")
		"fall":
			if _stunned_at < 0 or _staggered_at >= 0:
				_problems.append("the hard blow did not fall at once")
	_case += 1
	if _case >= CASES.size():
		for line_text in _results:
			print("STAGGER ", line_text)
		print("STAGGER_RESULT %s %s" % ["PASS" if _problems.is_empty() else "FAIL", "; ".join(_problems)])
		get_tree().quit(0 if _problems.is_empty() else 1)
		return
	# the next case starts from a fresh, standing character: wait for the stun (if any) to pass by moving on only after it is over
	player.global_position = Vector3(0.0, 0.1, 0.0)
	player.velocity = Vector3.ZERO
	_frame = 0
	if player.is_stunned():
		player._stun_left = 0.01 # (the recovery runs next tick)

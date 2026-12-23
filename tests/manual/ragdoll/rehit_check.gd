extends Node3D
## A second blow on a character that is already down, and one while it is getting up (`rehit_check.tscn`). Both must react, and the second fall must start from
## the pose that was on screen, not from standing. Run: godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/rehit_check.tscn
## Then the same with the stun course's real cylinders: the sweeper must hit again while the character has not yet stood up. Prints REHIT_RESULT PASS / FAIL.

const PLAYER := preload("res://actors/player/player.tscn")
const DOWN_PUSH_MIN := 0.3 ## m the lying body moves the way of a second blow (sideways to the first, so the first fall cannot count)
const START_POP_MAX := 0.1 ## m the pelvis may differ between the pose on screen and the first simulated frame

var player: Node
var skeleton: Skeleton3D
var _shown_pelvis_y := 0.0 ## the pelvis height of the pose drawn last (after every modifier)
var _pelvis_bone := -1
var _problems: PackedStringArray = []


func _ready() -> void:
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(60.0, 1.0, 60.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	add_child(ground)
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	_run()


func _frames(count: int) -> void:
	for i in count:
		await get_tree().physics_frame


func _pelvis() -> PhysicalBone3D:
	var ragdoll: Object = player._ragdoll
	if ragdoll == null or not ragdoll.is_active():
		return null
	return ragdoll.bodies.get("pelvis")


## Frames until `done` is true; false (and a problem) when it never is.
func _until(done: Callable, limit: int, what: String) -> bool:
	for i in limit:
		if done.call():
			return true
		await get_tree().physics_frame
	_problems.append("never happened: " + what)
	return false


func _lying() -> bool:
	var ragdoll: Object = player._ragdoll
	return ragdoll != null and ragdoll.is_active() and ragdoll.lying_seconds() > 0.2


func _run() -> void:
	await _frames(40)
	skeleton = player.body.skeleton
	_pelvis_bone = skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
	skeleton.skeleton_updated.connect(func() -> void: _shown_pelvis_y = (skeleton.global_transform * skeleton.get_bone_global_pose(_pelvis_bone)).origin.y)

	player.stun(Vector3(0.0, 40.0, -260.0), 8.0)
	if await _until(_lying, 400, "the first fall"):
		await _hit_while_down()
		if await _until(func() -> bool: return not player.is_stunned(), 600, "the first get-up"):
			await _hit_while_getting_up()
	await _under_the_sweeper()
	_finish()


func _hit_while_down() -> void:
	var before := _pelvis().global_position
	var reacted: bool = player.stun(Vector3(300.0, 80.0, 0.0), 8.0)
	await _frames(30)
	var moved: float = _pelvis().global_position.x - before.x if _pelvis() != null else 0.0
	print("REHIT_DOWN reacted=%s moved=%.2f m" % [reacted, moved])
	if not reacted or moved < DOWN_PUSH_MIN:
		_problems.append("a blow on the lying body did nothing (reacted %s, moved %.2f m)" % [reacted, moved])


func _hit_while_getting_up() -> void:
	await _frames(25)
	var shown := _shown_pelvis_y
	var reacted: bool = player.hit(Vector3(0.0, 40.0, -300.0), 8.0)
	if not reacted or not player.is_stunned():
		print("REHIT_UP reacted=%s stunned=%s" % [reacted, player.is_stunned()])
		_problems.append("a hard blow during the get-up did not knock the character down")
		return
	if not await _until(func() -> bool: return _pelvis() != null, 60, "the second fall"):
		return
	var first := _pelvis().global_position.y
	print("REHIT_UP reacted=%s pelvis_shown=%.2f first_simulated=%.2f" % [reacted, shown, first])
	if absf(first - shown) > START_POP_MAX:
		_problems.append("the second fall jumped from %.2f m to %.2f m" % [shown, first])
	if await _until(func() -> bool: return not player.is_stunned(), 600, "the second get-up"):
		await _frames(300)
		var anim: AnimationPlayer = player.body.anim_player
		if not anim.is_active() or _shown_pelvis_y < 0.7:
			_problems.append("not standing after the second get-up (pelvis %.2f m)" % _shown_pelvis_y)


func _under_the_sweeper() -> void:
	await _until(func() -> bool: return not player.is_stunned(), 600, "a free character before the course")
	await _frames(300)
	var course := LabStunCourse.new()
	course.position = Vector3(20.0, 0.0, 0.0)
	add_child(course)
	var hits: Array[bool] = [] # for each hit: had the character stood up since the one before?
	var stood: Array[bool] = [true]
	player.stunned.connect(func(_impulse: Vector3) -> void:
		hits.append(stood[0])
		stood[0] = false)
	player.got_up.connect(func() -> void: stood[0] = true)
	player.global_position = course.position + Vector3(0.0, 0.3, -14.3) # (close to the bar's axis: a light blow that leaves it within reach)
	player.velocity = Vector3.ZERO
	course.player = player
	await _frames(1200)
	var while_down := hits.count(false)
	print("REHIT_COURSE hits=%d before_standing=%d" % [hits.size(), while_down])
	if while_down == 0:
		_problems.append("the sweeper never hit the character again before it stood up (%d hits)" % hits.size())


func _finish() -> void:
	print("REHIT_RESULT %s %s" % ["PASS" if _problems.is_empty() else "FAIL", "; ".join(_problems)])
	get_tree().quit(0 if _problems.is_empty() else 1)

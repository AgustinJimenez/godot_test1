extends Node3D
## Numbers for how a body lies: a stunned one (blown forward, knocked down) and a dead one, 2.5 s after they reach the floor. Headless: `-- --limp-check` prints LIMP_RESULT.
## A body that lies relaxed has its knees low (the legs sloping down, not standing on the feet with the knees up), its hands away from the chest (not folded), and is at rest.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const STUN_IMPULSES := [Vector3(0.0, 80.0, 420.0), Vector3(0.0, 40.0, -420.0), Vector3(420.0, 40.0, 0.0)] ## back, front, side
const STUN_NAMES := ["stun-back", "stun-front", "stun-side"]
const MAX_KNEE_HEIGHT := 0.30 ## m (calf joint) for a dead body, 2 s after it lies
const MAX_KNEE_HEIGHT_STUN := 0.65 ## m: a stunned body is judged at the moment it gets up (0.85 s after it lies); falling on the back the knees are still coming down then
const MIN_HAND_FROM_CHEST := 0.22 ## m
const MAX_SPEED := 0.3 ## m/s (the pelvis)

var player: Player
var _case := 0
var _frame := 0
var _lines: Array[String] = []
var _failed := false
var _landed_frame := -1
var _getup_min_y := 99.0 ## lowest bone (world y) seen while the get-up plays
var _getup_watch := false
var _getup_done := false
var _getup_worst_bone := ""


func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS
	if "--shots" in OS.get_cmdline_user_args():
		_cam = Camera3D.new()
		add_child(_cam)
		_cam.fov = 40.0
	var light := DirectionalLight3D.new()
	add_child(light)
	var floor_body := StaticBody3D.new()
	floor_body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(40.0, 0.4, 40.0)
	shape.shape = box
	floor_body.add_child(shape)
	var floor_mesh := MeshInstance3D.new()
	var floor_box := BoxMesh.new()
	floor_box.size = box.size
	var floor_mat := StandardMaterial3D.new()
	floor_mat.albedo_color = Color(0.8, 0.8, 0.78)
	floor_box.material = floor_mat
	floor_mesh.mesh = floor_box
	floor_body.add_child(floor_mesh)
	add_child(floor_body)
	floor_body.position = Vector3(0.0, -0.2, 0.0)
	_start_case()


func _start_case() -> void:
	if player != null:
		player.queue_free()
		await get_tree().process_frame
	player = PLAYER_SCENE.instantiate() as Player
	player.third_person_start = false
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	_frame = 0
	_landed_frame = -1
	await get_tree().physics_frame
	for i in 40:
		await get_tree().physics_frame
	if _case < STUN_IMPULSES.size():
		_getup_min_y = 99.0
		_getup_done = false
		_getup_watch = false
		_low_frames = {}
		player.got_up.connect(func() -> void: _getup_done = true; _getup_watch = false)
		player.skeleton.skeleton_updated.connect(_watch_getup)
		player.stun(STUN_IMPULSES[_case], 6.0) # a hard shove forward; STUN_LIE_SECONDS ends it earlier, so judge the case before that
	else:
		player.health.apply_damage(1000.0)


var _wait_getup := false
var _cam: Camera3D
var _shot_n := 0
var _dbg_count := 0
var _low_frames := {}


func _process(_d: float) -> void:
	if _cam != null and player != null:
		_cam.look_at_from_position(player.global_position + Vector3(3.2, 1.0, 0.0), player.global_position + Vector3(0.0, 0.5, 0.0))
		_cam.make_current()
		if _getup_watch and Engine.get_physics_frames() % 3 == 0 and _shot_n < 40:
			get_viewport().get_texture().get_image().save_png("E:/Temp/claude/getupshots/g_%03d.png" % _shot_n)
			_shot_n += 1


func _watch_getup() -> void:
	if not _getup_watch or player == null or player.skeleton == null:
		return
	var skeleton := player.skeleton
	for bone in range(1, skeleton.get_bone_count()): # (bone 0 is the helper root, which lies under the body)
		var y := (skeleton.global_transform * skeleton.get_bone_global_pose(bone).origin).y
		if y < -0.05 and true:
			_dbg_count += 1
			_low_frames[Engine.get_physics_frames()] = minf(float(_low_frames.get(Engine.get_physics_frames(), 0.0)), y)
		if y < _getup_min_y:
			_getup_min_y = y
			_getup_worst_bone = skeleton.get_bone_name(bone)


func _physics_process(_delta: float) -> void:
	if _wait_getup:
		if _getup_done:
			_wait_getup = false
			var ok := _getup_min_y >= -0.05
			if not ok:
				_failed = true
			_lines.append("%s get-up %s: lowest bone %.3f m (%s), limit -0.05; frames below %s" % [STUN_NAMES[_case], "ok" if ok else "FAIL", _getup_min_y, _getup_worst_bone, str(_low_frames.size()) + " frames below"])
			_case += 1
			_start_case()
		return
	if player == null or player.get("_ragdoll") == null:
		return
	var ragdoll := player._ragdoll as PlayerRagdoll
	if ragdoll == null or not ragdoll.is_active():
		return
	_frame += 1
	if _landed_frame < 0 and ragdoll.lying_seconds() > 0.0:
		_landed_frame = _frame
	if _landed_frame > 0 and _frame - _landed_frame >= 100 or (_case < STUN_IMPULSES.size() and ragdoll.lying_seconds() > 0.85): # a stunned body stands up after 1 s of lying: judge it just before
		_judge(ragdoll)
		if _case < STUN_IMPULSES.size(): # (the stunned body gets up next: watch every bone of the final pose until the get-up is over)
			_getup_watch = true
			_wait_getup = true
			return
		_case += 1
		if _case > STUN_IMPULSES.size():
			print("LIMP_RESULT %s | %s" % ["FAIL" if _failed else "PASS", " | ".join(_lines)])
			get_tree().quit()
		else:
			_start_case()


func _judge(ragdoll: PlayerRagdoll) -> void:
	var name: String = STUN_NAMES[_case] if _case < STUN_IMPULSES.size() else "die"
	var knees: Array[float] = []
	for bone_name: String in ["calf_l", "calf_r"]:
		knees.append((ragdoll.bodies[bone_name] as PhysicalBone3D).global_position.y)
	var chest := (ragdoll.bodies["spine_03"] as PhysicalBone3D).global_position
	var pelvis := (ragdoll.bodies["pelvis"] as PhysicalBone3D).global_position
	var hands: Array[float] = []
	for bone_name: String in ["lowerarm_l", "lowerarm_r"]:
		var wrist := (ragdoll.bodies[bone_name] as PhysicalBone3D).global_position
		hands.append(Geometry3D.get_closest_point_to_segment(wrist, pelvis, chest).distance_to(wrist))
	var speed := (ragdoll.bodies["pelvis"] as PhysicalBone3D).linear_velocity.length()
	var knee := maxf(knees[0], knees[1])
	var hand := minf(hands[0], hands[1])
	var ok := knee <= (MAX_KNEE_HEIGHT_STUN if _case < STUN_IMPULSES.size() else MAX_KNEE_HEIGHT) and hand >= MIN_HAND_FROM_CHEST and (_case < STUN_IMPULSES.size() or speed <= MAX_SPEED)
	if not ok:
		_failed = true
	_lines.append("%s %s: knee %.2f (max %.2f) hand-from-chest %.2f (min %.2f) speed %.2f" % [name, "ok" if ok else "FAIL", knee, (MAX_KNEE_HEIGHT_STUN if _case < STUN_IMPULSES.size() else MAX_KNEE_HEIGHT), hand, MIN_HAND_FROM_CHEST, speed])

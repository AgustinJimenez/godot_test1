extends Node3D
## Locomotion transition lab (`res://tests/manual/locomotion/transition_snap_lab.tscn`): the player is driven through a fixed sequence of states (idle, walk, sprint, stop, backward,
## strafes, a diagonal, crouch, jump, roll) on a flat floor and the FINAL pose (after every modifier, read in skeleton_updated) is checked frame by frame: the largest rotation any
## joint (fingers left out) makes in ONE frame is a "snap". Per segment it prints the worst joint; the run PASSes when no frame goes over SNAP_LIMIT_DEG.
## Run: godot --headless --fixed-fps 60 --path . res://tests/manual/locomotion/transition_snap_lab.tscn   (SNAP_REPORT=1 prints every frame over SNAP_REPORT_DEG)
## The limit is today's measured worst plus a margin: it only catches a regression; the printed table is what to read to find the snaps.

const PLAYER := preload("res://actors/player/player.tscn")
const SNAP_LIMIT_DEG := 62.0 # today's worst (a mid-air calf at 58 deg; the clip's own): a regression guard, NOT a claim that these are fine (see AGENT_TASKS/099)
const SNAP_REPORT_DEG := 25.0
const FINGER_PARTS := ["index", "middle", "ring", "pinky", "thumb"]

## name, frames, input (x = right, y = back), held actions, one-shot action pressed at the segment's start
## `--look`: the mouse instead of the keys. "yaw_rate" is degrees a frame turned with the mouse (Player._apply_yaw: the head leads to its limit, the body follows).
const LOOK_SEQUENCE := [
	{"name": "idle", "frames": 40, "input": Vector2.ZERO},
	{"name": "look_slow_right", "frames": 120, "input": Vector2.ZERO, "yaw_rate": -1.0},
	{"name": "look_hold", "frames": 40, "input": Vector2.ZERO},
	{"name": "look_flick_left", "frames": 30, "input": Vector2.ZERO, "yaw_rate": 8.0},
	{"name": "look_settle", "frames": 60, "input": Vector2.ZERO},
	{"name": "walk_turning_right", "frames": 120, "input": Vector2(0.0, -1.0), "yaw_rate": -1.5},
	{"name": "walk_flick", "frames": 20, "input": Vector2(0.0, -1.0), "yaw_rate": 9.0},
	{"name": "walk_on", "frames": 40, "input": Vector2(0.0, -1.0)},
	{"name": "sprint_turning", "frames": 100, "input": Vector2(0.0, -1.0), "hold": ["sprint"], "yaw_rate": 2.0},
	{"name": "stop_after_sprint", "frames": 50, "input": Vector2.ZERO},
	{"name": "fast_spin", "frames": 45, "input": Vector2.ZERO, "yaw_rate": 12.0},
	{"name": "end", "frames": 50, "input": Vector2.ZERO},
]

const SEQUENCE := [
	{"name": "idle", "frames": 60, "input": Vector2.ZERO},
	{"name": "walk", "frames": 90, "input": Vector2(0.0, -1.0)},
	{"name": "sprint", "frames": 90, "input": Vector2(0.0, -1.0), "hold": ["sprint"]},
	{"name": "stop_from_sprint", "frames": 60, "input": Vector2.ZERO},
	{"name": "walk_back", "frames": 70, "input": Vector2(0.0, 1.0)},
	{"name": "strafe_left", "frames": 70, "input": Vector2(-1.0, 0.0)},
	{"name": "strafe_right", "frames": 70, "input": Vector2(1.0, 0.0)},
	{"name": "diagonal", "frames": 70, "input": Vector2(0.7071, -0.7071)},
	{"name": "stop", "frames": 50, "input": Vector2.ZERO},
	{"name": "crouch_down", "frames": 50, "input": Vector2.ZERO, "press": "crouch"},
	{"name": "crouch_walk", "frames": 70, "input": Vector2(0.0, -1.0)},
	{"name": "stand_up", "frames": 50, "input": Vector2.ZERO, "press": "crouch"},
	{"name": "run_into_jump", "frames": 40, "input": Vector2(0.0, -1.0), "hold": ["sprint"]},
	{"name": "jump", "frames": 90, "input": Vector2(0.0, -1.0), "hold": ["sprint"], "press": "jump"},
	{"name": "after_landing", "frames": 60, "input": Vector2.ZERO},
	{"name": "roll", "frames": 90, "input": Vector2(0.0, -1.0), "press": "roll"},
	{"name": "end", "frames": 40, "input": Vector2.ZERO},
]

var player: Node
var skeleton: Skeleton3D
var _index := -1
var _left := 0
var _segment := "setup"
var _frame := 0
var _previous := {} # bone index -> Quaternion (local, final pose)
var _worst := {} # segment -> [degrees, bone name, frame in segment]
var _worst_all := 0.0
var _events: PackedStringArray = []
var _held: Array = []
var _segment_frame := 0
var _warmup := 45
var _slope_deg := 0.0
var _pairs := false
var _body_scale := 1.0
var _ticks := 60
var _sequence: Array = SEQUENCE
var _yaw_rate := 0.0
var _edge_deg := 0.0
var _camera: Camera3D
var _limit_override := 0.0


func _ready() -> void:
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(200.0, 1.0, 200.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--scale="): # the character's size (a taller / shorter person): the body is scaled, the IK measures its own legs
			_body_scale = arg.trim_prefix("--scale=").to_float()
		if arg.begins_with("--ticks="): # the physics rate (Hz): the per-frame turns are normalised to 60 Hz so the runs compare
			_ticks = arg.trim_prefix("--ticks=").to_int()
			Engine.physics_ticks_per_second = _ticks
		if arg == "--pairs":
			_sequence = _pair_sequence()
			_pairs = true
		if arg == "--look":
			_sequence = LOOK_SEQUENCE
		if arg.begins_with("--limit="):
			_limit_override = arg.trim_prefix("--limit=").to_float()
		if arg.begins_with("--ramp-edge="): # flat floor for z > 0 and a slope from z = 0 on (positive = rises): the walk crosses the edge
			_edge_deg = arg.trim_prefix("--ramp-edge=").to_float()
			_slope_deg = absf(_edge_deg)
		if arg.begins_with("--slope="): # a tilted floor: positive = rises in the walking direction (uphill), negative = downhill
			ground.rotation_degrees.x = arg.trim_prefix("--slope=").to_float()
			_slope_deg = absf(arg.trim_prefix("--slope=").to_float())
	if _edge_deg != 0.0:
		box.size = Vector3(200.0, 1.0, 100.0)
		shape.position = Vector3(0.0, -0.5, 50.0)
		var ramp := StaticBody3D.new()
		ramp.rotation_degrees.x = _edge_deg
		var ramp_shape := CollisionShape3D.new()
		var ramp_box := BoxShape3D.new()
		ramp_box.size = Vector3(200.0, 1.0, 100.0)
		ramp_shape.shape = ramp_box
		ramp_shape.position = Vector3(0.0, -0.5, -50.0)
		ramp.add_child(ramp_shape)
		add_child(ramp)
	add_child(ground)
	var floor_mesh := MeshInstance3D.new() # (visible floor and marker posts, for recordings; they are not part of the test)
	var floor_box := BoxMesh.new()
	floor_box.size = Vector3(200.0, 1.0, 200.0)
	floor_mesh.mesh = floor_box
	var floor_material := StandardMaterial3D.new()
	floor_material.albedo_color = Color(0.32, 0.34, 0.37)
	floor_mesh.material_override = floor_material
	floor_mesh.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(floor_mesh)
	for post_index in range(-20, 21):
		var post := MeshInstance3D.new()
		var post_box := BoxMesh.new()
		post_box.size = Vector3(0.12, 0.8, 0.12)
		post.mesh = post_box
		post.position = Vector3(1.5, 0.4, post_index * 2.0)
		ground.add_child(post)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	add_child(light)
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 4.0 if _edge_deg != 0.0 else 0.0)
	_camera = Camera3D.new() # (for recordings: it follows the player from the side and a little behind)
	_camera.fov = 50.0
	add_child(_camera)
	_camera.current = true


func _physics_process(_delta: float) -> void:
	_frame += 1
	if _camera != null and player != null:
		var target: Vector3 = player.global_position + Vector3(0.0, 0.9, 0.0)
		_camera.global_position = _camera.global_position.lerp(target + Vector3(3.2, 0.9, 3.4), 0.12) if _frame > 1 else target + Vector3(3.2, 0.9, 3.4)
		_camera.look_at(target)
	if _frame == _warmup: # the player has settled onto the floor: connect and start
		skeleton = player.body.skeleton
		if _body_scale != 1.0:
			player.body.scale = Vector3.ONE * _body_scale
		skeleton.skeleton_updated.connect(_on_pose)
		if OS.get_environment("SNAP_NOIK") != "":
			player.body._foot_ik.active = false # (to tell what the foot IK adds)
		_next_segment()
		return
	if _frame < _warmup:
		return
	_segment_frame += 1
	if _yaw_rate != 0.0:
		player._apply_yaw(deg_to_rad(_yaw_rate)) # the mouse
	_physics_process_debug()
	_foot_debug()
	_knee_debug()
	if _segment in ["walk", "sprint", "strafe_left", "diagonal"]:
		_perf_ms += Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0
		_perf_frames += 1
	_left -= 1
	if _left <= 0:
		_next_segment()


func _next_segment() -> void:
	for action: String in _held:
		Input.action_release(action)
	_held.clear()
	_index += 1
	if _index >= _sequence.size():
		_finish()
		return
	var step: Dictionary = _sequence[_index]
	_segment = step["name"]
	_left = int(step["frames"])
	_segment_frame = 0
	player.movement_input_override = step["input"]
	_yaw_rate = float(step.get("yaw_rate", 0.0))
	for action: String in step.get("hold", []):
		Input.action_press(action)
		_held.append(action)
	if step.has("press"):
		var press := InputEventAction.new()
		press.action = StringName(step["press"])
		press.pressed = true
		Input.parse_input_event(press)
		var release := InputEventAction.new()
		release.action = press.action
		release.pressed = false
		get_tree().create_timer(0.1).timeout.connect(func() -> void: Input.parse_input_event(release))


func _on_pose() -> void:
	if _segment == "setup":
		return
	for bone in skeleton.get_bone_count():
		var parent := skeleton.get_bone_parent(bone)
		if parent < 0:
			continue
		var bone_name := skeleton.get_bone_name(bone).to_lower()
		var skip := false
		for part: String in FINGER_PARTS:
			if bone_name.contains(part):
				skip = true
		if skip:
			continue
		var local := (skeleton.get_bone_global_pose(parent).basis.inverse() * skeleton.get_bone_global_pose(bone).basis).orthonormalized().get_rotation_quaternion()
		if _previous.has(bone):
			var turned := rad_to_deg((_previous[bone] as Quaternion).angle_to(local)) * float(_ticks) / 60.0 # (per 60 Hz frame)
			if turned > float((_worst.get(_segment, [0.0]) as Array)[0]):
				_worst[_segment] = [turned, skeleton.get_bone_name(bone), _segment_frame]
			_worst_all = maxf(_worst_all, turned)
			if turned >= SNAP_REPORT_DEG and OS.get_environment("SNAP_REPORT") != "":
				_events.append("%s f%d %s %.0f deg" % [_segment, _segment_frame, skeleton.get_bone_name(bone), turned])
		_previous[bone] = local


func _finish() -> void:
	if _pairs:
		_print_pairs()
	for step: Dictionary in ([] if _pairs else _sequence):
		var entry: Array = _worst.get(step["name"], [0.0, "-", 0])
		print("SNAP_SEGMENT %-18s worst %5.1f deg  %s  (frame %d)" % [step["name"], entry[0], entry[1], entry[2]])
	for event in _events:
		print("SNAP_EVENT ", event)
	if _perf_frames > 0:
		print("SNAP_PERF physics process %.3f ms a frame over %d moving frames (headless; foot IK %s)" % [_perf_ms / _perf_frames, _perf_frames, "OFF" if OS.get_environment("SNAP_NOIK") != "" else "on"])
	var passed := _worst_all <= (_limit_override if _limit_override > 0.0 else SNAP_LIMIT_DEG)
	print("SNAP_RESULT %s worst_one_frame_rotation=%.1f deg (limit %.0f) slope=%.0f" % ["PASS" if passed else "FAIL", _worst_all, SNAP_LIMIT_DEG, _slope_deg])
	get_tree().quit(0 if passed else 1)


## Debug (env SNAP_SOURCE=1): the ANIMATION's own per-frame rotation of a bone (read before the modifiers have run, so without foot IK / look / grips) next to the final one,
## to tell a snap in the clip from one added by a modifier.
var _anim_previous := {}
var _perf_ms := 0.0
var _perf_frames := 0


func _physics_process_debug() -> void:
	if skeleton == null or _segment == "setup" or OS.get_environment("SNAP_SOURCE") == "":
		return
	for bone_name: String in ["thigh_l", "calf_l", "foot_l", "thigh_r", "calf_r", "foot_r", "upperarm_r", "lowerarm_r"]:
		var bone := skeleton.find_bone(bone_name)
		var parent := skeleton.get_bone_parent(bone)
		var local := (skeleton.get_bone_global_pose(parent).basis.inverse() * skeleton.get_bone_global_pose(bone).basis).orthonormalized().get_rotation_quaternion()
		if _anim_previous.has(bone_name):
			var turned := rad_to_deg((_anim_previous[bone_name] as Quaternion).angle_to(local))
			if turned >= 25.0:
				print("SNAP_SOURCE ", _segment, " f", _segment_frame, " ", bone_name, " pose-before-modifiers turned ", snappedf(turned, 0.1))
		_anim_previous[bone_name] = local


## Debug (env SNAP_FOOT=1): the left foot's IK state in the crouch segments.
func _foot_debug() -> void:
	var wanted_segment := OS.get_environment("SNAP_FOOT_SEG")
	if OS.get_environment("SNAP_FOOT") == "" or skeleton == null or not ((wanted_segment == "" and (_segment == "crouch_down" or _segment == "crouch_walk")) or (wanted_segment == _segment and _segment_frame >= 81 and _segment_frame <= 90)):
		return
	var ik = player.body._foot_ik
	var side := &"left"
	var foot := skeleton.find_bone("foot_l")
	var rel: Vector3 = ik.final_basis.inverse() * ((ik.final_pose[foot] as Transform3D).origin - (ik.debug_animated_ankle.get(side, Vector3.ZERO) as Vector3)) if ik.final_pose.has(foot) else Vector3.ZERO
	print("SNAP_FOOT ", _segment, " f", _segment_frame, " state=", ik.debug_state.get(side), "/", ik.debug_skip_reason.get(side), " plant=%.2f" % float(ik.debug_plant_weight.get(side, -1.0)), " step=", ik.debug_stepping.get(side, false), " pelvis_drop=%.3f" % float(ik.debug_pelvis_drop), " rel=", rel.snappedf(0.001), " align=", ik.debug_align.get(side, {}), " toe_lift=", ik.debug_toe_lift.get(side, 0.0), " crouched=", player._crouched, " cap_y=%.2f" % player.global_position.y)


## Debug (env SNAP_KNEE=1): the final left knee against the animated one while the crouch walk starts (displacement in metres, and the angle the bend direction turned).
func _knee_debug() -> void:
	if OS.get_environment("SNAP_KNEE") == "" or skeleton == null or not (_segment_frame in [20, 40] or (_segment == "crouch_walk" and _segment_frame <= 7)) or not _segment in ["idle", "walk", "sprint", "strafe_left", "strafe_right", "crouch_down", "crouch_walk", "stand_up", "walk_back"]:
		return
	var ik = player.body._foot_ik
	var hip := skeleton.find_bone("thigh_l")
	var knee := skeleton.find_bone("calf_l")
	var foot := skeleton.find_bone("foot_l")
	if not (ik.final_pose.has(knee) and ik.final_pose.has(hip) and ik.final_pose.has(foot)):
		return
	var animated_hip := skeleton.global_transform * skeleton.get_bone_global_pose(hip).origin
	var animated_knee := skeleton.global_transform * skeleton.get_bone_global_pose(knee).origin
	var animated_foot := skeleton.global_transform * skeleton.get_bone_global_pose(foot).origin
	var final_hip: Vector3 = (ik.final_pose[hip] as Transform3D).origin
	var final_knee: Vector3 = (ik.final_pose[knee] as Transform3D).origin
	var final_foot: Vector3 = (ik.final_pose[foot] as Transform3D).origin
	var animated_across := (animated_knee - animated_hip) - (animated_foot - animated_hip).normalized() * (animated_knee - animated_hip).dot((animated_foot - animated_hip).normalized())
	var final_across := (final_knee - final_hip) - (final_foot - final_hip).normalized() * (final_knee - final_hip).dot((final_foot - final_hip).normalized())
	var solve_record: Dictionary = ik.debug_solve.get(&"left", {})
	print("SNAP_SOLVE ", _segment, " f", _segment_frame, " across_share=%.2f" % float(solve_record.get("across_share", -1.0)), " needed=%.3f clamped=%.3f reach=%.3f" % [float(solve_record.get("needed", 0.0)), float(solve_record.get("clamped_distance", 0.0)), float(solve_record.get("reach", 0.0))], " pole=", (solve_record.get("pole", Vector3.ZERO) as Vector3).snappedf(0.01), " hint_dir=", (solve_record.get("hint_dir", Vector3.ZERO) as Vector3).snappedf(0.01), " animated_dir=", (solve_record.get("animated_dir", Vector3.ZERO) as Vector3).snappedf(0.01))
	print("SNAP_KNEE f", _segment_frame, " walk=%.2f level=%s" % [float((ik.debug_solve.get(&"left", {}) as Dictionary).get("walk", -1.0)), str((ik.debug_solve.get(&"left", {}) as Dictionary).get("level", "?"))], " knee_offset=%.3f m" % final_knee.distance_to(animated_knee), " bend_dir_turn=%.0f deg" % rad_to_deg(animated_across.angle_to(final_across)), " foot_offset=%.3f m" % final_foot.distance_to(animated_foot), " hip_offset=%.3f" % final_hip.distance_to(animated_hip))


## `--pairs`: every ordered pair of locomotion states (A held, then B): the worst one-frame joint turn of each transition, as a table. The segment of a pair is "A>B".
const PAIR_STATES := {
	"idle": {"input": Vector2.ZERO},
	"walk": {"input": Vector2(0.0, -1.0)},
	"sprint": {"input": Vector2(0.0, -1.0), "hold": ["sprint"]},
	"back": {"input": Vector2(0.0, 1.0)},
	"strafe_l": {"input": Vector2(-1.0, 0.0)},
	"strafe_r": {"input": Vector2(1.0, 0.0)},
	"diag_fl": {"input": Vector2(-0.7071, -0.7071)},
	"diag_br": {"input": Vector2(0.7071, 0.7071)},
}


static func _pair_sequence() -> Array:
	var out: Array = []
	for from_state: String in PAIR_STATES:
		for to_state: String in PAIR_STATES:
			if from_state == to_state:
				continue
			var a: Dictionary = (PAIR_STATES[from_state] as Dictionary).duplicate()
			a["name"] = "warm"
			a["frames"] = 45
			out.append(a)
			var b: Dictionary = (PAIR_STATES[to_state] as Dictionary).duplicate()
			b["name"] = "%s>%s" % [from_state, to_state]
			b["frames"] = 40
			out.append(b)
	return out


func _print_pairs() -> void:
	var rows: Array = []
	for step: Dictionary in _sequence:
		var step_name: String = step["name"]
		if step_name == "warm" or not _worst.has(step_name):
			continue
		var entry: Array = _worst[step_name]
		rows.append([float(entry[0]), step_name, str(entry[1]), int(entry[2])])
	rows.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) > float(b[0]))
	for index in mini(rows.size(), 14):
		print("SNAP_PAIR %-18s worst %5.1f deg  %s  (frame %d)" % [rows[index][1], rows[index][0], rows[index][2], rows[index][3]])
	print("SNAP_PAIRS %d transitions, the median worst %.1f deg" % [rows.size(), float((rows[rows.size() / 2] as Array)[0]) if rows.size() > 0 else 0.0])

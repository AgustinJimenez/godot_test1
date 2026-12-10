extends Node3D
## Animation joint check: every clip of the player's `moves` library is sampled frame by frame straight from its tracks (no modifier, no IK: the animation itself), the skeleton's joints are
## put through forward kinematics, and each joint's per-frame motion is compared with that same joint's motion over the rest of the clip, the way the foot IK v2 lab's joint flash does for the legs
## (`foot_ik_v2_joint_flash.gd`): a turn (or move) of one frame that is more than MARGIN times the largest of every other frame of the clip, and over a floor, is a snap.
## It also reads the loop seam (the pose at the end of the clip against its start, for a looping clip), joints that stretch or are not finite, and quaternions that are not unit length.
##
##   godot --headless --fixed-fps 60 --path . res://tests/manual/animation/animation_joint_check.tscn -- [flags]
##   --clips=a,b       only these clips (names in the `moves` library; default all)
##   --step=60         samples a second (default 60)
##   --top=25          how many of the worst snaps to list (default 25)
##   --trace           also write every frame's joints (skeleton-space position, local rotation) to user://animation_joints.jsonl
##   --bones=a,b       with --trace: only these bones
##   --all             list every flagged frame, not just the worst of each joint of each clip
## Prints `ANIM_JOINT_CHECK PASS` or `FAIL` (a hard snap: over HARD_TURN_DEG and RATIO_HARD times the rest of the clip; or a joint that is not finite; or a quaternion off unit length).

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const TRACE_PATH := "user://animation_joints.jsonl"
const MARGIN := 1.5 ## a frame's turn over this times the largest turn of the rest of the clip is flagged
const FLOOR_DEG := 4.0 ## ...and over this many degrees
const FLOOR_METERS := 0.04 ## a joint's move in a frame, the same for the position check
const HARD_TURN_DEG := 45.0
const RATIO_HARD := 2.5
const SEAM_FLOOR_DEG := 6.0 ## the loop seam: the end pose against the start pose
const STRETCH_METERS := 0.02 ## a bone whose length (joint to parent joint) drifts this far from its rest length
const UNIT_TOLERANCE := 0.001

var _player: Player
var _skeleton: Skeleton3D
var _names: PackedStringArray = []
var _parents: PackedInt32Array = []
var _rest: Array[Transform3D] = []
var _rest_length: PackedFloat64Array = []
var _only_clips: PackedStringArray = []
var _step_hz := 60.0
var _top := 25
var _trace := false
var _list_all := false
var _trace_bones: Dictionary = {}
var _trace_file: FileAccess
var _flags: Array[Dictionary] = []
var _sanity: Array[String] = []
var _clips_done := 0
var _frames_done := 0


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--clips="):
			_only_clips = arg.substr(8).split(",", false)
		elif arg.begins_with("--step="):
			_step_hz = maxf(float(arg.substr(7)), 1.0)
		elif arg.begins_with("--top="):
			_top = int(arg.substr(6))
		elif arg == "--trace":
			_trace = true
		elif arg.begins_with("--bones="):
			for bone_name in arg.substr(8).split(",", false):
				_trace_bones[bone_name] = true
		elif arg == "--all":
			_list_all = true
	var light := DirectionalLight3D.new()
	add_child(light)
	var floor_body := StaticBody3D.new()
	var floor_shape := CollisionShape3D.new()
	floor_shape.shape = BoxShape3D.new()
	(floor_shape.shape as BoxShape3D).size = Vector3(30.0, 0.4, 30.0)
	floor_shape.position = Vector3(0.0, -0.2, 0.0)
	floor_body.add_child(floor_shape)
	add_child(floor_body)
	_player = PLAYER_SCENE.instantiate() as Player
	add_child(_player)
	_player.global_position = Vector3(0.0, 0.05, 0.0)
	for i in 8:
		await get_tree().process_frame # (the body builds its clip library on entering the tree)
	_run()


func _run() -> void:
	_skeleton = _player.skeleton
	var anim_player := _player.body.anim_player
	var count := _skeleton.get_bone_count()
	for b in count:
		_names.append(_skeleton.get_bone_name(b))
		_parents.append(_skeleton.get_bone_parent(b))
		_rest.append(_skeleton.get_bone_rest(b))
		_rest_length.append(_skeleton.get_bone_rest(b).origin.length())
	if _trace:
		_trace_file = FileAccess.open(TRACE_PATH, FileAccess.WRITE)
	var lib := anim_player.get_animation_library(&"moves")
	var clip_names: Array[StringName] = []
	for clip in lib.get_animation_list():
		if _only_clips.is_empty() or String(clip) in _only_clips:
			clip_names.append(clip)
	clip_names.sort()
	print("ANIM_JOINT_CHECK ", clip_names.size(), " clips, ", count, " bones, ", _step_hz, " samples a second")
	for clip in clip_names:
		_check_clip(clip, lib.get_animation(clip))
	if _trace_file != null:
		_trace_file.close()
		print("trace written to ", ProjectSettings.globalize_path(TRACE_PATH))
	_report()
	get_tree().quit()


## The skeleton-space joints of `anim` at time `t`: per bone [global position, local rotation quaternion, local position].
func _pose_at(anim: Animation, tracks: Dictionary, t: float) -> Array:
	var count := _names.size()
	var local_rot: Array[Quaternion] = []
	var local_pos: Array[Vector3] = []
	var local_scale: Array[Vector3] = []
	local_rot.resize(count)
	local_pos.resize(count)
	local_scale.resize(count)
	for b in count:
		local_rot[b] = _rest[b].basis.get_rotation_quaternion()
		local_pos[b] = _rest[b].origin
		local_scale[b] = _rest[b].basis.get_scale()
	for b: int in tracks:
		var entry: Dictionary = tracks[b]
		if entry.has("rot"):
			local_rot[b] = anim.rotation_track_interpolate(entry["rot"] as int, t)
		if entry.has("pos"):
			local_pos[b] = anim.position_track_interpolate(entry["pos"] as int, t)
		if entry.has("scale"):
			local_scale[b] = anim.scale_track_interpolate(entry["scale"] as int, t)
	var global: Array[Transform3D] = []
	global.resize(count)
	var done := PackedByteArray()
	done.resize(count)
	var pose: Array = []
	pose.resize(count)
	for b in count:
		_fk(b, local_rot, local_pos, local_scale, global, done)
	for b in count:
		pose[b] = [global[b].origin, local_rot[b], local_pos[b]]
	return pose


func _fk(b: int, local_rot: Array[Quaternion], local_pos: Array[Vector3], local_scale: Array[Vector3], global: Array[Transform3D], done: PackedByteArray) -> void:
	if done[b] != 0:
		return
	var local := Transform3D(Basis(local_rot[b]).scaled(local_scale[b]), local_pos[b])
	if _parents[b] >= 0:
		_fk(_parents[b], local_rot, local_pos, local_scale, global, done)
		global[b] = global[_parents[b]] * local
	else:
		global[b] = local
	done[b] = 1


func _turn_degrees(a: Quaternion, b: Quaternion) -> float:
	return rad_to_deg(2.0 * acos(clampf(absf(a.dot(b)), 0.0, 1.0)))


func _check_clip(clip: StringName, anim: Animation) -> void:
	var tracks := {}
	for track in anim.get_track_count():
		var path := anim.track_get_path(track)
		if path.get_subname_count() == 0:
			continue
		var bone := _skeleton.find_bone(path.get_subname(0))
		if bone < 0:
			continue
		var entry: Dictionary = tracks.get(bone, {})
		match anim.track_get_type(track):
			Animation.TYPE_ROTATION_3D:
				entry["rot"] = track
			Animation.TYPE_POSITION_3D:
				entry["pos"] = track
			Animation.TYPE_SCALE_3D:
				entry["scale"] = track
		tracks[bone] = entry
	var length := anim.length
	var dt := 1.0 / _step_hz
	var samples := maxi(int(ceil(length / dt - 0.0001)) + 1, 2)
	var frames: Array = []
	for i in samples:
		var t := minf(i * dt, length)
		var pose := _pose_at(anim, tracks, t)
		frames.append(pose)
		if _trace_file != null:
			_trace_frame(clip, i, t, pose)
	var count := _names.size()
	var looping := anim.loop_mode != Animation.LOOP_NONE
	var clip_flags := 0
	var worst_by_bone := {}
	for b in count:
		var turns := PackedFloat64Array()
		var moves := PackedFloat64Array()
		var stretches := 0.0
		for i in range(1, samples):
			var q_a: Quaternion = (frames[i - 1] as Array)[b][1]
			var q_b: Quaternion = (frames[i] as Array)[b][1]
			if not (is_finite(q_b.x) and is_finite(q_b.y) and is_finite(q_b.z) and is_finite(q_b.w)):
				_sanity.append("%s frame %d %s: rotation not finite" % [clip, i, _names[b]])
				turns.append(0.0)
				moves.append(0.0)
				continue
			if absf(q_b.length() - 1.0) > UNIT_TOLERANCE:
				_sanity.append("%s frame %d %s: rotation length %.4f" % [clip, i, _names[b], q_b.length()])
			var p_a: Vector3 = (frames[i - 1] as Array)[b][0]
			var p_b: Vector3 = (frames[i] as Array)[b][0]
			if not (is_finite(p_b.x) and is_finite(p_b.y) and is_finite(p_b.z)):
				_sanity.append("%s frame %d %s: position not finite" % [clip, i, _names[b]])
			turns.append(_turn_degrees(q_a, q_b))
			moves.append(p_a.distance_to(p_b))
		for i in samples:
			if _parents[b] >= 0:
				var local_pos: Vector3 = (frames[i] as Array)[b][2]
				stretches = maxf(stretches, absf(local_pos.length() - _rest_length[b]))
		if stretches > STRETCH_METERS and _has_position_track(tracks, b):
			_sanity_note("%s %s: bone length drifts %.1f cm from its rest length" % [clip, _names[b], stretches * 100.0])
		# every frame against the largest of the others (the frame itself, its neighbours' turns included, are what a snap is made of: only the frame itself is left out)
		var turn_max := _top_two(turns)
		var move_max := _top_two(moves)
		for k in turns.size():
			var other_turn := turn_max[1] if turns[k] == turn_max[0] else turn_max[0]
			var other_move := move_max[1] if moves[k] == move_max[0] else move_max[0]
			if turns[k] > FLOOR_DEG and turns[k] > MARGIN * other_turn:
				_flag(clip, k + 1, k * dt + dt, _names[b], "turn", turns[k], other_turn, MARGIN * other_turn, worst_by_bone)
				clip_flags += 1
			if moves[k] > FLOOR_METERS and moves[k] > MARGIN * other_move:
				_flag(clip, k + 1, k * dt + dt, _names[b], "move", moves[k] * 100.0, other_move * 100.0, MARGIN * other_move * 100.0, worst_by_bone)
				clip_flags += 1
		if looping and samples > 3: # the loop seam: the pose at the clip's end against the pose at its start, as a looping animation shows it in one frame
			var q_end: Quaternion = (frames[samples - 1] as Array)[b][1]
			var q_start: Quaternion = (frames[0] as Array)[b][1]
			var seam := _turn_degrees(q_end, q_start)
			if seam > SEAM_FLOOR_DEG and seam > MARGIN * maxf(turn_max[0], 0.5):
				_flag(clip, 0, 0.0, _names[b], "seam", seam, turn_max[0], MARGIN * turn_max[0], worst_by_bone)
				clip_flags += 1
	_clips_done += 1
	_frames_done += samples
	print("  %-34s %6.2f s %4d samples  loop=%s  flags=%d" % [clip, length, samples, "yes" if looping else "no", clip_flags])


func _has_position_track(tracks: Dictionary, bone: int) -> bool:
	return tracks.has(bone) and (tracks[bone] as Dictionary).has("pos")


var _notes: Array[String] = []


func _sanity_note(text: String) -> void:
	_notes.append(text)


func _top_two(values: PackedFloat64Array) -> Array[float]:
	var first := 0.0
	var second := 0.0
	for v in values:
		if v > first:
			second = first
			first = v
		elif v > second:
			second = v
	return [first, second]


func _flag(clip: StringName, frame: int, time: float, bone: String, kind: String, value: float, others: float, limit: float, worst_by_bone: Dictionary) -> void:
	var key := "%s %s" % [bone, kind]
	var flag := {"clip": String(clip), "frame": frame, "t": time, "bone": bone, "kind": kind, "value": value, "others": others, "limit": limit, "ratio": value / maxf(others, 0.001)}
	if _list_all:
		_flags.append(flag)
		return
	if not worst_by_bone.has(key) or value > (worst_by_bone[key] as Dictionary)["value"]:
		if worst_by_bone.has(key):
			_flags.erase(worst_by_bone[key])
		worst_by_bone[key] = flag
		_flags.append(flag)


func _trace_frame(clip: StringName, frame: int, t: float, pose: Array) -> void:
	var joints := {}
	for b in pose.size():
		if not _trace_bones.is_empty() and not _trace_bones.has(_names[b]):
			continue
		var p: Vector3 = (pose[b] as Array)[0]
		var q: Quaternion = (pose[b] as Array)[1]
		joints[_names[b]] = [snappedf(p.x, 0.0001), snappedf(p.y, 0.0001), snappedf(p.z, 0.0001), snappedf(q.x, 0.00001), snappedf(q.y, 0.00001), snappedf(q.z, 0.00001), snappedf(q.w, 0.00001)]
	_trace_file.store_line(JSON.stringify({"clip": String(clip), "frame": frame, "t": snappedf(t, 0.0001), "joints": joints}))


func _report() -> void:
	_flags.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return (a["ratio"] as float) > (b["ratio"] as float))
	print("\n", _clips_done, " clips, ", _frames_done, " samples, ", _flags.size(), " flagged joints/kinds")
	var hard := 0
	var shown := 0
	print("worst snaps (ratio = this frame against the largest of the rest of the clip):")
	for flag in _flags:
		var is_hard: bool = (flag["kind"] == "turn" or flag["kind"] == "seam") and (flag["value"] as float) > HARD_TURN_DEG and (flag["ratio"] as float) >= RATIO_HARD
		if is_hard:
			hard += 1
		if shown < _top or _list_all:
			shown += 1
			var unit := "deg" if flag["kind"] != "move" else "cm"
			print("  %-30s f%-4d t=%.3f %-22s %-5s %7.1f %s  (rest of clip max %.1f, ratio %.1f)%s" % [flag["clip"], flag["frame"], flag["t"], flag["bone"], flag["kind"], flag["value"], unit, flag["others"], flag["ratio"], "  HARD" if is_hard else ""])
	for note in _notes:
		print("  note: ", note)
	for line in _sanity:
		print("  SANITY: ", line)
	var verdict := "PASS" if hard == 0 and _sanity.is_empty() else "FAIL"
	print("ANIM_JOINT_CHECK ", verdict, " hard_snaps=", hard, " sanity=", _sanity.size(), " notes=", _notes.size())

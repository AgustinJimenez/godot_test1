extends SceneTree
## Headless reel diagnostic. Pass -- prefix=Climb_Ledge trace=<absolute csv path>.
## Sample both players at the same source times, including both loop endpoints.

const JOINTS := ["pelvis", "left_hip", "right_hip", "left_shoulder", "right_shoulder",
		"head", "left_wrist", "right_wrist", "left_ankle", "right_ankle"]


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var path := "user://hy_pose_trace.csv"
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("trace="):
			path = arg.trim_prefix("trace=")
	var file := FileAccess.open(path, FileAccess.WRITE)
	if not file:
		push_error("Cannot write trace at " + path)
		quit(1)
		return
	var reel = (load("res://tests/manual/animation/hy_clip_viewer.tscn") as PackedScene).instantiate()
	root.add_child(reel)
	var name: String = reel._clips[reel._index]
	var source_path := GvhmrPack.source_path(reel._entries[name])
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(source_path))
	var fps: float = data["fps"]
	var frames := int(data["frames"])
	if reel._raw.visible:
		reel._toggle_raw(false)
	reel._raw.load_source(source_path)
	var header := PackedStringArray(["clip", "rig", "loop", "frame", "clip_s", "elapsed_s",
			"hips_deg", "hips_step_deg", "shoulders_deg", "pelvis_step_3d_deg",
			"pelvis_qx", "pelvis_qy", "pelvis_qz", "pelvis_qw"])
	for joint: String in JOINTS:
		for axis: String in ["x", "y", "z"]:
			header.append(joint + "_" + axis + "_m")
	file.store_csv_line(header)
	for raw: bool in [true, false]:
		var player: AnimationPlayer = reel._raw.player if raw else reel._player
		var skel: Skeleton3D = reel._raw.skeleton if raw else reel._skeleton
		# Seeking to length on a looping player returns frame zero. Keep the
		# recorded last pose and log the reset on the next cycle's first row.
		player.get_animation(player.current_animation).loop_mode = Animation.LOOP_NONE
		var bones: Array[int] = []
		for joint: String in JOINTS:
			var role: StringName = RetargetSmplx.role_map()[StringName(joint)]
			var bone := skel.find_bone(joint if raw else String(reel._manifest.humanoid_map[role]))
			if bone < 0:
				push_error("Missing joint " + joint)
				quit(1)
				return
			bones.append(bone)
		var last_yaw := 0.0
		var last_rotation := Quaternion.IDENTITY
		for cycle in 2:
			for frame in frames:
				var time := frame / fps
				player.seek(minf(time, player.current_animation_length), true)
				var points := PackedVector3Array()
				for bone: int in bones:
					points.append(skel.to_global(skel.get_bone_global_pose(bone).origin))
				var rotation := (skel.global_basis * skel.get_bone_global_pose(bones[0]).basis
						).orthonormalized().get_rotation_quaternion()
				var yaw := _heading(points[2] - points[1])
				var first := cycle == 0 and frame == 0
				var step := 0.0 if first else wrapf(yaw - last_yaw, -180.0, 180.0)
				var angle := 0.0 if first else rad_to_deg(last_rotation.angle_to(rotation))
				var row := PackedStringArray([name, "raw" if raw else "avatar", str(cycle + 1),
						str(frame), str(time), str(time + cycle * (frames - 1) / fps),
						str(yaw), str(step), str(_heading(points[4] - points[3])), str(angle),
						str(rotation.x), str(rotation.y), str(rotation.z), str(rotation.w)])
				for point: Vector3 in points:
					row.append_array(PackedStringArray([str(point.x), str(point.y), str(point.z)]))
				file.store_csv_line(row)
				last_yaw = yaw
				last_rotation = rotation
	file.close()
	print("HY_TRACE ", name, " ", frames, " frames at ", fps, " fps x 2 cycles x 2 rigs")
	quit()


func _heading(across: Vector3) -> float:
	# Same convention as tools/gvhmr/turn_fix.py. Wrap only the step, so a
	# transition from +179 to -179 degrees counts as two degrees of motion.
	return rad_to_deg(atan2(-across.z, across.x))

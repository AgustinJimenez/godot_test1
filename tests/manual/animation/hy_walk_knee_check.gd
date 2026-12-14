extends Node
## godot --headless --path . res://tests/manual/animation/hy_walk_knee_check.tscn
## Compare the two baked clips with knee alignment on and off, including the loop seam.

const WalkPreview = preload("res://tests/manual/animation/hy_walk_preview.gd")
const Reel = preload("res://tests/manual/animation/hy_clip_viewer.gd")


func _ready() -> void:
	var reel := Reel.new()
	add_child(reel)
	var passed := true
	for clip: String in WalkPreview.CLIPS:
		if not reel._entries.has(clip) or not _check(reel, clip):
			passed = false
	print("HY_WALK_KNEES ", "PASS" if passed else "FAIL")
	get_tree().quit(0 if passed else 1)


func _check(reel: Reel, clip: String) -> bool:
	reel._select_clip(clip)
	var player := reel._player
	var skel := reel._skeleton
	var roles: Dictionary = reel._manifest.humanoid_map
	var entry: Dictionary = reel._entries[clip]
	var options := GvhmrPack.options_of(entry)
	options.knee_alignment = 0.0
	player.stop()
	var original := GvhmrPack.retarget(GvhmrPack.source_path(entry), skel, roles, options)
	reel._library.add_animation(&"unadjusted", original)
	var bones: Array[int] = []
	for side: String in ["Left", "Right"]:
		for role: String in ["UpLeg", "Leg", "Foot", "ToeBase"]:
			var bone := skel.find_bone(roles[side + role])
			if bone < 0:
				return false
			bones.append(bone)
	var source: Dictionary = JSON.parse_string(
			FileAccess.get_file_as_string(GvhmrPack.source_path(entry)))
	var reference: Array[Transform3D] = []
	var sample := 0
	var worst_before := 0.0
	var worst_after := 0.0
	var max_drift := 0.0
	var max_turn := 0.0
	for name: String in ["unadjusted", clip]:
		player.get_animation(name).loop_mode = Animation.LOOP_NONE
		player.play(name)
		for frame in int(source.frames):
			player.seek(float(frame) / float(source.fps), true)
			for i: int in [0, 4]:
				var hip := skel.get_bone_global_pose(bones[i]).origin
				var knee := skel.get_bone_global_pose(bones[i + 1]).origin
				var ankle := skel.get_bone_global_pose(bones[i + 2]).origin
				var line := hip.lerp(ankle, inverse_lerp(hip.y, ankle.y, knee.y))
				var bow := absf(knee.x - line.x)
				if name == "unadjusted":
					worst_before = maxf(worst_before, bow)
				else:
					worst_after = maxf(worst_after, bow)
				for j: int in [2, 3]:
					var pose := skel.get_bone_global_pose(bones[i + j])
					if name == "unadjusted":
						reference.append(pose)
						continue
					var old := reference[sample]
					sample += 1
					max_drift = maxf(max_drift, old.origin.distance_to(pose.origin))
					var old_q := old.basis.get_rotation_quaternion()
					var new_q := pose.basis.get_rotation_quaternion()
					max_turn = maxf(max_turn, rad_to_deg(old_q.angle_to(new_q)))
	player.stop()
	reel._library.remove_animation(&"unadjusted")
	print("%s bow %.1f -> %.1f mm, foot drift %.4f mm, turn %.4f deg" % [
			clip, worst_before * 1000, worst_after * 1000, max_drift * 1000, max_turn])
	return worst_after < worst_before * 0.5 and max_drift < 0.0001 and max_turn < 0.1

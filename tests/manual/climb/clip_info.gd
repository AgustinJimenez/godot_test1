extends Node
## Prints what the hang clips do (length, where the hips travel, the hands' height): `godot --headless --path . res://tests/manual/climb/clip_info.tscn -- [--file=idle_to_braced_hang]`.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
var player: Player
var _frames := 0


func _ready() -> void:
	player = PLAYER_SCENE.instantiate()
	add_child(player)


func _physics_process(_delta: float) -> void:
	_frames += 1
	if _frames != 20:
		return
	var library := player.body.anim_player.get_animation_library(&"moves")
	var idle := library.get_animation(&"unarmed_idle")
	print("CLIP idle hips track ", ClimbClips.hips_track(idle), " tracks ", idle.get_track_count(), " first path ", idle.track_get_path(0), " ", idle.track_get_path(1))
	var installed := PlayerClimbInstall.install(player)
	print("CLIP clips_ok ", installed.clips_ok, " library has ", library.has_animation(ClimbClips.grab()))
	if "--list" in OS.get_cmdline_user_args():
		var names := []
		for n in library.get_animation_list():
			names.append("%s(%.2f)" % [n, library.get_animation(n).length])
		print("CLIPLIST ", ", ".join(names))
	var files: Array[String] = ["hanging_idle", "jumping_to_hanging", "freehang_climb", "idle_to_braced_hang"]
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--file="):
			files = [arg.get_slice("=", 1)]
	for file in files:
		var anim: Animation = ClimbClips.retarget(ClimbClips.dir() + file + ".fbx", player.skeleton, player.body._target_humanoid_map, false)
		if anim == null:
			print("CLIP ", file, " not loaded")
			continue
		var hips := ClimbClips.hips_track(anim)
		for t in 3:
			print("  track ", t, " ", anim.track_get_path(t), " type ", anim.track_get_type(t))
		print("CLIP ", file, " length ", snappedf(anim.length, 0.01), " s, tracks ", anim.get_track_count(), ", hips keys ", anim.track_get_key_count(hips))
		var count := anim.track_get_key_count(hips)
		for k in [0, count / 4, count / 2, count * 3 / 4, count - 1]:
			var v: Vector3 = anim.track_get_key_value(hips, k)
			print("  t=", snappedf(anim.track_get_key_time(hips, k), 0.01), " hips ", Vector3(snappedf(v.x, 0.001), snappedf(v.y, 0.001), snappedf(v.z, 0.001)))
		for bone in ["mixamorig_LeftHand", "mixamorig_RightHand", "mixamorig_LeftFoot", "mixamorig_RightFoot"]:
			var track := -1
			for t in anim.get_track_count():
				if String(anim.track_get_path(t)).ends_with(":" + bone) and anim.track_get_type(t) == Animation.TYPE_ROTATION_3D:
					track = t
			print("   ", bone, " rotation track ", track)
	var idle_anim := library.get_animation(&"unarmed_idle")
	for pair in [[&"climb_up", 1.0], [&"climb_down", 0.0], [&"climb_hang_idle", 0.0], [&"climb_hang_grab", 1.0]]:
		var anim := library.get_animation(pair[0])
		var at := anim.length * float(pair[1])
		var worst := []
		for track in anim.get_track_count():
			if anim.track_get_type(track) != Animation.TYPE_ROTATION_3D:
				continue
			var other := idle_anim.find_track(anim.track_get_path(track), Animation.TYPE_ROTATION_3D)
			if other < 0:
				continue
			var a: Quaternion = anim.rotation_track_interpolate(track, at)
			var b: Quaternion = idle_anim.rotation_track_interpolate(other, 0.0)
			worst.append([rad_to_deg(2.0 * acos(clampf(absf(a.dot(b)), 0.0, 1.0))), String(anim.track_get_path(track)).get_slice(":", 1).trim_prefix("mixamorig_")])
		worst.sort_custom(func(x, y): return x[0] > y[0])
		print("CLIP ", pair[0], " at ", snappedf(at, 0.01), " vs idle: ", worst.slice(0, 8))
	get_tree().quit()

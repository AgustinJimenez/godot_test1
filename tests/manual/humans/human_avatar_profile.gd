extends SceneTree
## How long the parametric human takes to build, stage by stage.
## godot --path . --rendering-driver vulkan --windowed --script tests/manual/humans/human_avatar_profile.gd -- --avatar-profile [--character=NAME] [--cloth] [--async]


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var name := "avatar_male"
	var cloth := false
	var hair_async := false
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--character="):
			name = arg.trim_prefix("--character=")
		elif arg == "--cloth":
			cloth = true
		elif arg == "--async":
			hair_async = true
	var start := Time.get_ticks_msec()
	var avatar := HumanAvatar.build_saved(name, "user://characters", cloth, hair_async)
	print("HUMAN_AVATAR_PROFILE total ", Time.get_ticks_msec() - start, " ms ", "(null)" if avatar == null else "")
	if hair_async:
		var host := Node3D.new()
		root.add_child(host)
		host.add_child(avatar)
		var waited := 0
		while avatar.find_child("HairAttachment", true, false) == null and waited < 1200:
			await process_frame
			waited += 1
		print("HUMAN_AVATAR_PROFILE hair attached after ", Time.get_ticks_msec() - start, " ms (", waited, " frames)")
	quit(0)

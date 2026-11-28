extends SceneTree
## A picture of a saved character as the game builds it (HumanAvatar, task 106), lit by a plain sun.
## godot --path . --screen 1 --windowed --script tests/manual/humans/human_avatar_shot.gd -- --character=NAME --out=PNG [--yaw=DEG] [--face] [--walk]
## --walk plays the Mixamo walk clip on the avatar (retargeted by the clip's own bone names).

var _frames := 0
var _out := ""
var _avatar: Node3D


func _init() -> void:
	var name := "avatar_test"
	var yaw := 0.0
	var face := false
	var walk := false
	var pose := false
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--character="):
			name = arg.trim_prefix("--character=")
		elif arg.begins_with("--out="):
			_out = arg.trim_prefix("--out=")
		elif arg.begins_with("--yaw="):
			yaw = float(arg.trim_prefix("--yaw="))
		elif arg == "--face":
			face = true
		elif arg == "--walk":
			walk = true
		elif arg == "--pose":
			pose = true
	_avatar = HumanAvatar.build_saved(name)
	if _avatar == null:
		print("HUMAN_AVATAR_SHOT no character ", name)
		quit(1)
		return
	var root := Node3D.new()
	root.add_child(_avatar)
	_avatar.rotation_degrees.y = yaw
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.62, 0.72)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.7, 0.72, 0.78)
	env.environment.ambient_light_energy = 0.6
	root.add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40.0, 35.0, 0.0)
	sun.light_energy = 1.2
	root.add_child(sun)
	var camera := Camera3D.new()
	root.add_child(camera)
	get_root().add_child(root)
	var skeleton: Skeleton3D = _avatar.find_children("*", "Skeleton3D", true, false)[0]
	var head_y: float = skeleton.get_bone_global_rest(skeleton.find_bone("mixamorig_Head")).origin.y
	if face:
		camera.look_at_from_position(Vector3(0.0, head_y + 0.05, 0.75), Vector3(0.0, head_y + 0.05, 0.0))
	else:
		camera.look_at_from_position(Vector3(0.0, head_y * 0.55, head_y * 1.5), Vector3(0.0, head_y * 0.52, 0.0))
	camera.current = true
	get_root().size = Vector2i(1280, 960)
	if pose:
		# a test pose: both arms raised and a knee bent (skinning that is wrong shows as torn geometry)
		for bone: String in ["mixamorig_LeftArm", "mixamorig_RightArm"]:
			var i: int = skeleton.find_bone(bone)
			skeleton.set_bone_pose_rotation(i, skeleton.get_bone_rest(i).basis.get_rotation_quaternion() * Quaternion(Vector3.FORWARD, deg_to_rad(70.0 if bone.contains("Left") else -70.0)))
		var knee: int = skeleton.find_bone("mixamorig_LeftLeg")
		skeleton.set_bone_pose_rotation(knee, skeleton.get_bone_rest(knee).basis.get_rotation_quaternion() * Quaternion(Vector3.RIGHT, deg_to_rad(-60.0)))
	if walk:
		var clip_root: Node = (load("res://assets/models/action_adventure_pack/walking.fbx") as PackedScene).instantiate()
		var clip_player := clip_root.find_child("AnimationPlayer", true, false) as AnimationPlayer
		var animation: Animation = clip_player.get_animation(clip_player.get_animation_list()[0]).duplicate()
		var library := AnimationLibrary.new()
		library.add_animation(&"walk", animation)
		var player := AnimationPlayer.new()
		_avatar.add_child(player)
		player.root_node = player.get_path_to(skeleton.get_parent())
		player.add_animation_library(&"", library)
		player.play(&"walk")
		player.seek(0.4, true)
		player.pause()
		clip_root.free()


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 30 and _out != "":
		get_root().get_texture().get_image().save_png(_out)
		print("HUMAN_AVATAR_SHOT saved ", _out)
		quit(0)
	return false

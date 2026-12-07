extends SceneTree
## A picture of a saved character as the game builds it (HumanAvatar, task 106), lit by a plain sun.
## godot --path . --screen 1 --windowed --script tests/manual/humans/human_avatar_shot.gd -- --character=NAME --out=PNG [--yaw=DEG] [--face] [--hips] [--walk] [--clip=FBX] [--time=SECONDS]
## --walk poses the avatar at --time= of the Mixamo walk (retargeted as the game does); --yaw=180 looks at the back.

var _frames := 0
var _out := ""
var _avatar: Node3D
var _walk := false
var _walk_time := 0.4
var _clip := "res://assets/models/action_adventure_pack/walking.fbx"
var _skeleton: Skeleton3D
var _cloth := false
var _play := false
var _ual := ""   # --ual=CLIP: a clip of the Universal Animation Library (the player's own: Jump, Walk, ...) retargeted the way the game does
var _anim: Animation
var _camera: Camera3D
var _cam_off := Vector3.ZERO


func _init() -> void:
	var name := "avatar_test"
	var yaw := 0.0
	var face := false
	var hips := false
	var torso := false
	var walk := false
	var pose := false
	var walk_time := 0.4
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--character="):
			name = arg.trim_prefix("--character=")
		elif arg.begins_with("--out="):
			_out = arg.trim_prefix("--out=")
		elif arg.begins_with("--yaw="):
			yaw = float(arg.trim_prefix("--yaw="))
		elif arg == "--face":
			face = true
		elif arg == "--hips":
			hips = true
		elif arg == "--torso":   # the camera on the arms and chest
			torso = true
		elif arg == "--walk":
			walk = true
		elif arg == "--cloth":
			_cloth = true
		elif arg.begins_with("--ual="):
			_ual = arg.trim_prefix("--ual=")
			walk = true
		elif arg == "--play":
			_play = true
		elif arg == "--pose":
			pose = true
		elif arg.begins_with("--clip="):
			_clip = arg.trim_prefix("--clip=")
		elif arg.begins_with("--time="):
			walk_time = float(arg.trim_prefix("--time="))
	_avatar = HumanAvatar.build_saved(name, "user://characters", _cloth)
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
	if hips:
		camera.look_at_from_position(Vector3(0.0, head_y * 0.52, head_y * 0.75), Vector3(0.0, head_y * 0.5, 0.0))
	elif torso:
		camera.look_at_from_position(Vector3(0.0, head_y * 0.85, head_y * 1.0), Vector3(0.0, head_y * 0.85, 0.0))
	elif face:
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
	_walk = walk
	_walk_time = walk_time
	_skeleton = skeleton
	_camera = camera


func _apply_walk() -> void:
	var skeleton: Skeleton3D = _skeleton
	var walk_time := _walk_time
	if _anim != null:
		_pose(_anim, skeleton, walk_time)
		return
	if _walk and _ual != "":
		var player_constants: Dictionary = (load("res://actors/player/player_body.gd") as GDScript).get_script_constant_map()   # (loaded here, not named: the player script needs the game's autoloads to compile)
		var ual_root: Node = (load(_ual if _ual.begins_with("res://") else player_constants["UAL_PATH"]) as PackedScene).instantiate()   # (--ual=res://...scn: a scene made by tools/uasset_anim)
		var ual_player := ual_root.find_child("AnimationPlayer", true, false) as AnimationPlayer
		var ual_skeleton := ual_root.find_child("Skeleton3D", true, false) as Skeleton3D
		var ual_source: Animation = null
		for library_name: StringName in ual_player.get_animation_library_list():
			var library := ual_player.get_animation_library(library_name)
			if _ual.begins_with("res://") and library.get_animation_list().size() > 0:
				ual_source = library.get_animation(library.get_animation_list()[0])
			elif library.has_animation(StringName(_ual)):
				ual_source = library.get_animation(StringName(_ual))
		var ual_map := {}
		for bone_index: int in skeleton.get_bone_count():
			var bone_name := skeleton.get_bone_name(bone_index)
			if bone_name.begins_with("mixamorig_"):
				ual_map[bone_name.trim_prefix("mixamorig_")] = bone_name
		var ual_config := HumanoidRetargeter.build_bone_map_config(player_constants["BONE_MAP"], ual_map)
		_anim = HumanoidRetargeter.retarget_clip(ual_skeleton, ual_source, skeleton, ual_config, false)
		print("HUMAN_AVATAR_SHOT ual ", _ual, " length ", _anim.length, " tracks ", _anim.get_track_count())
		ual_root.free()
		_pose(_anim, skeleton, walk_time)
		for bone_name: String in ["mixamorig_Hips", "mixamorig_Spine2", "mixamorig_Head"]:
			var global_basis: Basis = skeleton.get_bone_global_pose(skeleton.find_bone(bone_name)).basis
			print("HUMAN_AVATAR_SHOT ", bone_name, " yaw/pitch/roll deg ", (global_basis.get_euler(EULER_ORDER_YXZ) * 180.0 / PI).snapped(Vector3.ONE * 0.1))
		for pair: Array in [["mixamorig_LeftUpLeg", "mixamorig_RightUpLeg", "pelvis"], ["mixamorig_LeftArm", "mixamorig_RightArm", "shoulders"], ["mixamorig_LeftFoot", "mixamorig_RightFoot", "feet"]]:
			var left: Vector3 = skeleton.get_bone_global_pose(skeleton.find_bone(pair[0])).origin
			var right: Vector3 = skeleton.get_bone_global_pose(skeleton.find_bone(pair[1])).origin
			var line := left - right
			print("HUMAN_AVATAR_SHOT facing ", pair[2], " turned ", snappedf(rad_to_deg(atan2(line.z, -line.x)), 0.1), " deg from straight ahead")
		return
	if _walk:
		# the Mixamo walk the way the game retargets it (HumanoidRetargeter + the avatar's own bone names), the pose at --time= set straight on the skeleton
		var clip_root: Node = (load(_clip) as PackedScene).instantiate()
		var clip_player := clip_root.find_child("AnimationPlayer", true, false) as AnimationPlayer
		var source_skeleton := clip_root.find_child("Skeleton3D", true, false) as Skeleton3D
		var source: Animation = null
		for library_name: StringName in clip_player.get_animation_library_list():
			for clip_name: StringName in clip_player.get_animation_library(library_name).get_animation_list():
				if clip_name != &"RESET":
					source = clip_player.get_animation_library(library_name).get_animation(clip_name)
		var humanoid_map := {}
		for bone_index: int in skeleton.get_bone_count():
			var bone_name := skeleton.get_bone_name(bone_index)
			if bone_name.begins_with("mixamorig_"):
				humanoid_map[bone_name.trim_prefix("mixamorig_")] = bone_name
		var prefix = HumanoidRetargeter.detect_bone_prefix(source_skeleton)
		print("HUMAN_AVATAR_SHOT prefix ", prefix, " source bones ", source_skeleton.get_bone_count(), " clip ", source.get_path() if source else "none", " tracks ", source.get_track_count() if source else -1)
		var config := UniversalAnimationPools.mixamo_to_target_map_config(prefix if prefix != null else "mixamorig_", humanoid_map)
		var animation: Animation = _anim if _anim != null else HumanoidRetargeter.retarget_clip(source_skeleton, source, skeleton, config, true, false)
		if _anim == null:
			HumanoidRetargeter.make_clip_in_place(animation)
		_anim = animation
		_pose(animation, skeleton, walk_time)
		print("HUMAN_AVATAR_SHOT walk tracks ", animation.get_track_count(), " lleg ", skeleton.get_bone_pose_rotation(skeleton.find_bone("mixamorig_LeftUpLeg")), " rest ", skeleton.get_bone_rest(skeleton.find_bone("mixamorig_LeftUpLeg")).basis.get_rotation_quaternion())
		clip_root.free()


func _pose(animation: Animation, skeleton: Skeleton3D, walk_time: float) -> void:
	for track: int in animation.get_track_count():
		var bone := skeleton.find_bone(animation.track_get_path(track).get_subname(0))
		if bone < 0:
			continue
		if animation.track_get_type(track) == Animation.TYPE_ROTATION_3D:
			skeleton.set_bone_pose_rotation(bone, animation.rotation_track_interpolate(track, walk_time))
		elif animation.track_get_type(track) == Animation.TYPE_POSITION_3D:
			skeleton.set_bone_pose_position(bone, animation.position_track_interpolate(track, walk_time))
	if _play and _camera != null:
		var hips := skeleton.global_transform * skeleton.get_bone_global_pose(skeleton.find_bone("mixamorig_Hips")).origin
		if _cam_off == Vector3.ZERO:
			_cam_off = _camera.global_position - hips
		_camera.global_position = hips + _cam_off


func _process(_delta: float) -> bool:
	_frames += 1
	if _play:
		if _frames >= 5:
			_walk_time = fposmod((_frames - 5) / 60.0 * 1.0, _anim.length if _anim != null else 1.0)
			_apply_walk()
		var first := 8 if _ual != "" else 91
		var step := 5 if _ual != "" else 7
		if _frames >= first and (_frames - first) % step == 0 and _out != "":
			var path := _out.replace(".png", "_%d.png" % _frames)
			get_root().get_texture().get_image().save_png(path)
			if _frames >= first + step * (14 if _ual != "" else 7):
				quit(0)
		return false
	if _frames == 5:
		_apply_walk()
	if _frames == 30 and _out != "":
		get_root().get_texture().get_image().save_png(_out)
		print("HUMAN_AVATAR_SHOT saved ", _out)
		quit(0)
	return false

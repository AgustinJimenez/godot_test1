extends SceneTree
## The JSON files of tools/uasset_anim/uasset_anim.py -> one scene each: a Skeleton3D (the Unreal mannequin's, in Godot's axes) and an AnimationPlayer with the clip.
## godot --headless --path . --script tools/uasset_anim/build_scene.gd -- --in=DIR_OF_JSON --out=res://assets/animations/unreal


func _init() -> void:
	var source := ""
	var target := ""
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--in="):
			source = arg.trim_prefix("--in=")
		elif arg.begins_with("--out="):
			target = arg.trim_prefix("--out=")
	if source == "" or target == "":
		push_error("usage: -- --in=DIR --out=DIR")
		quit(1)
		return
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(target) if target.begins_with("res://") else target)
	for file: String in DirAccess.get_files_at(source):
		if file.ends_with(".json"):
			_build(source.path_join(file), target.path_join(file.get_basename() + ".scn"))
	quit(0)


func _build(json_path: String, scene_path: String) -> void:
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(json_path))
	var root := Node3D.new()
	root.name = String(data["name"])
	var skeleton := Skeleton3D.new()
	skeleton.name = "Skeleton3D"
	root.add_child(skeleton)
	skeleton.owner = root
	var bones: Array = data["skeleton"]
	for bone: Dictionary in bones:
		skeleton.add_bone(String(bone["name"]))
	for i in bones.size():
		var bone: Dictionary = bones[i]
		if int(bone["parent"]) >= 0:
			skeleton.set_bone_parent(i, int(bone["parent"]))
		var q: Array = bone["rot"]
		var s: Array = bone["scale"]
		var p: Array = bone["pos"]
		var rest := Transform3D(Basis(Quaternion(q[0], q[1], q[2], q[3])).scaled(Vector3(s[0], s[1], s[2])), Vector3(p[0], p[1], p[2]))
		skeleton.set_bone_rest(i, rest)
	skeleton.reset_bone_poses()
	var animation := Animation.new()
	animation.length = float(data["length"])
	animation.step = 1.0 / 30.0
	for track: Dictionary in data["tracks"]:
		var bone_name := String(track["bone"])
		if skeleton.find_bone(bone_name) < 0:
			continue
		var path := NodePath("Skeleton3D:" + bone_name)
		_add(animation, Animation.TYPE_POSITION_3D, path, track["pos"], animation.length)
		_add(animation, Animation.TYPE_ROTATION_3D, path, track["rot"], animation.length)
		_add(animation, Animation.TYPE_SCALE_3D, path, track["scale"], animation.length)
	var library := AnimationLibrary.new()
	library.add_animation(StringName(data["name"]), animation)
	var player := AnimationPlayer.new()
	player.name = "AnimationPlayer"
	root.add_child(player)
	player.owner = root
	player.add_animation_library(&"", library)
	var scene := PackedScene.new()
	scene.pack(root)
	var error := ResourceSaver.save(scene, scene_path)
	print("UASSET_BUILD ", scene_path, " tracks ", animation.get_track_count(), " length ", animation.length, " error ", error)
	root.free()


static func _add(animation: Animation, type: int, path: NodePath, keys: Array, length: float) -> void:
	if keys.is_empty():
		return
	var track := animation.add_track(type)
	animation.track_set_path(track, path)
	var step := length / float(maxi(keys.size() - 1, 1))
	for i in keys.size():
		var key: Array = keys[i]
		var value: Variant
		if type == Animation.TYPE_ROTATION_3D:
			value = Quaternion(key[0], key[1], key[2], key[3]).normalized()
		else:
			value = Vector3(key[0], key[1], key[2])
		animation.track_insert_key(track, step * i, value)

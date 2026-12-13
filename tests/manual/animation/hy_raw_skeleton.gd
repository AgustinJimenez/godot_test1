extends Node3D
## Display the source joints at their recorded positions. No target rig,
## contact correction, hand preset or catalog motion edits are involved.

var skeleton: Skeleton3D
var player := AnimationPlayer.new()
var _links: Array[MeshInstance3D] = []
var _joints: Array[MeshInstance3D] = []


func _ready() -> void:
	add_child(player)
	player.root_node = ^".."
	player.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_MANUAL


func load_source(path: String) -> void:
	player.stop()
	if player.has_animation_library(&""):
		player.remove_animation_library(&"")
	if skeleton:
		skeleton.free()
	var source := SmplxJsonSource.load_clip(path)
	skeleton = source["skeleton"]
	add_child(skeleton)
	var clip: Animation = source["animation"]
	clip.loop_mode = Animation.LOOP_LINEAR
	var library := AnimationLibrary.new()
	library.add_animation(&"source", clip)
	player.add_animation_library(&"", library)
	player.play(&"source")
	if _joints.is_empty():
		_build_markers()
	update_pose(0.0)


func _build_markers() -> void:
	# The JSON loader animates the first 22 SMPL-X body joints.
	for i in 22:
		var bone := String(skeleton.get_bone_name(i))
		var color := Color("f5ce86")
		if bone.begins_with("left_"):
			color = Color("47d8eb")
		elif bone.begins_with("right_"):
			color = Color("ff8060")
		var ball := SphereMesh.new()
		ball.radius = 0.095 if bone == "head" else 0.036
		ball.height = ball.radius * 2.0
		_joints.append(_marker(ball, color))
		var link := CylinderMesh.new()
		link.top_radius = 0.023
		link.bottom_radius = 0.023
		link.height = 1.0
		_links.append(_marker(link, color))
	_links[0].visible = false


func _marker(shape: PrimitiveMesh, color: Color) -> MeshInstance3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.emission_enabled = true
	material.emission = color * 0.28
	shape.material = material
	var marker := MeshInstance3D.new()
	marker.mesh = shape
	add_child(marker)
	return marker


func update_pose(delta: float) -> void:
	player.advance(delta)
	for i in _joints.size():
		var point := skeleton.get_bone_global_pose(i).origin
		_joints[i].position = point
		var parent := skeleton.get_bone_parent(i)
		if parent < 0:
			continue
		var start := _joints[parent].position
		var offset := point - start
		if offset.is_zero_approx():
			_links[i].visible = false
			continue
		_links[i].visible = true
		var basis := Basis(Quaternion(Vector3.UP, offset.normalized()))
		basis.y *= offset.length()
		_links[i].transform = Transform3D(basis, (start + point) * 0.5)

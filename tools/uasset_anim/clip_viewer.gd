extends Node3D
## The converted Unreal clips as they are, with no retargeting and no character: the mannequin's skeleton drawn as lines (left blue, right red, the middle white, the IK
## and twist bones dim), playing the clip's own keys.
## godot --path . res://tools/uasset_anim/clip_viewer.tscn     [-- --clip=anim_Jog_Loop_Fwd --side|--front --shot=PNG --after=SECONDS]
## Left / Right: another clip.  Space: pause.  Up / Down: speed.  F: the camera follows the pelvis (on) or stays (off: the root's walk shows).  Drag: turn.  Wheel: zoom.
## S: side view, A: front view.  M: the body (capsules along the bones: the pack's mannequin mesh is a binary Unreal skeletal mesh, not read here) on or off.  L: the bone lines on or off.

const CLIP_DIR := "res://assets/animations/unreal/"

var _clips: PackedStringArray = []
var _index := 0
var _clip_node: Node
var _skeleton: Skeleton3D
var _player: AnimationPlayer
var _mesh := ArrayMesh.new()
var _skeleton_lines := MeshInstance3D.new()
var _label := Label.new()
var _camera := Camera3D.new()
var _yaw := 0.6
var _pitch := 0.15
var _distance := 3.0
var _follow := true
var _paused := false
var _speed := 1.0
var _shot := ""
var _shot_after := 3.0
var _time := 0.0
var _pelvis := -1
var _body := Node3D.new()
var _segments: Array = []   # [parent bone, bone, cylinder node, joint node]
var _show_body := true
var _show_lines := true
## The body's radius by the bone a segment ends at (metres): a capsule-and-ball mannequin along the skeleton
const RADII := {
	"pelvis": 0.11, "spine_01": 0.1, "spine_02": 0.1, "spine_03": 0.11, "spine_04": 0.11, "spine_05": 0.1, "neck_01": 0.045, "neck_02": 0.04, "head": 0.075,
	"clavicle_l": 0.04, "clavicle_r": 0.04, "upperarm_l": 0.05, "upperarm_r": 0.05, "lowerarm_l": 0.04, "lowerarm_r": 0.04, "hand_l": 0.035, "hand_r": 0.035,
	"thigh_l": 0.08, "thigh_r": 0.08, "calf_l": 0.058, "calf_r": 0.058, "foot_l": 0.045, "foot_r": 0.045, "ball_l": 0.035, "ball_r": 0.035,
}


func _ready() -> void:
	var wanted := ""
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--clip="):
			wanted = arg.trim_prefix("--clip=")
		elif arg.begins_with("--shot="):
			_shot = arg.trim_prefix("--shot=")
		elif arg.begins_with("--after="):
			_shot_after = float(arg.trim_prefix("--after="))
		elif arg == "--side":
			_yaw = PI * 0.5
			_pitch = 0.0
		elif arg == "--front":
			_yaw = 0.0
			_pitch = 0.0
	for file: String in DirAccess.get_files_at(CLIP_DIR):
		if file.ends_with(".scn"):
			_clips.append(file.get_basename())
	_clips.sort()
	if _clips.is_empty():
		push_error("no clips in " + CLIP_DIR)
		return
	if wanted != "" and _clips.has(wanted):
		_index = _clips.find(wanted)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.13, 0.14, 0.17)
	add_child(environment)
	add_child(_camera)
	_camera.make_current()
	_skeleton_lines.top_level = true
	add_child(_skeleton_lines)
	_body.top_level = true
	add_child(_body)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	sun.light_energy = 0.9
	add_child(sun)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.7, 0.72, 0.8)
	environment.environment.ambient_light_energy = 0.35
	_floor()
	var layer := CanvasLayer.new()
	add_child(layer)
	_label.position = Vector2(12.0, 10.0)
	layer.add_child(_label)
	_load(_index)


func _line_material() -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.vertex_color_use_as_albedo = true
	return material


func _floor() -> void:
	var grid := MeshInstance3D.new()
	var points := PackedVector3Array()
	var colours := PackedColorArray()
	for i in range(-20, 21):
		var shade := Color(0.3, 0.3, 0.34) if i != 0 else Color(0.55, 0.55, 0.6)
		for point: Vector3 in [Vector3(i * 0.5, 0.0, -10.0), Vector3(i * 0.5, 0.0, 10.0), Vector3(-10.0, 0.0, i * 0.5), Vector3(10.0, 0.0, i * 0.5)]:
			points.append(point)
			colours.append(shade)
	grid.mesh = _lines(points, colours)
	grid.material_override = _flat(Color(0.32, 0.33, 0.38))
	add_child(grid)


static func _lines(points: PackedVector3Array, colours: PackedColorArray) -> ArrayMesh:
	var arrays: Array = []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_COLOR] = colours
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_LINES, arrays)
	return mesh


func _load(index: int) -> void:
	if _clip_node != null:
		_clip_node.queue_free()
	_index = posmod(index, _clips.size())
	_clip_node = (load(CLIP_DIR + _clips[_index] + ".scn") as PackedScene).instantiate()
	add_child(_clip_node)
	_skeleton = _clip_node.find_child("Skeleton3D", true, false) as Skeleton3D
	_player = _clip_node.find_child("AnimationPlayer", true, false) as AnimationPlayer
	_pelvis = _skeleton.find_bone("pelvis")
	var animation_name := _player.get_animation_list()[0]
	_player.get_animation(animation_name).loop_mode = Animation.LOOP_LINEAR
	_player.play(animation_name)
	_player.speed_scale = 0.0 if _paused else _speed
	_time = 0.0
	_build_body()


func _unhandled_input(event: InputEvent) -> void:
	var motion := event as InputEventMouseMotion
	if motion != null and (motion.button_mask & MOUSE_BUTTON_MASK_LEFT) != 0:
		_yaw -= motion.relative.x * 0.008
		_pitch = clampf(_pitch + motion.relative.y * 0.005, -1.4, 1.4)
	var button := event as InputEventMouseButton
	if button != null and button.pressed:
		if button.button_index == MOUSE_BUTTON_WHEEL_UP:
			_distance = clampf(_distance * 0.92, 0.8, 12.0)
		elif button.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_distance = clampf(_distance * 1.08, 0.8, 12.0)
	var key := event as InputEventKey
	if key != null and key.pressed and not key.echo:
		match key.keycode:
			KEY_RIGHT:
				_load(_index + 1)
			KEY_LEFT:
				_load(_index - 1)
			KEY_SPACE:
				_paused = not _paused
				_player.speed_scale = 0.0 if _paused else _speed
			KEY_UP:
				_speed = minf(_speed * 1.25, 4.0)
				_player.speed_scale = 0.0 if _paused else _speed
			KEY_DOWN:
				_speed = maxf(_speed * 0.8, 0.05)
				_player.speed_scale = 0.0 if _paused else _speed
			KEY_M:
				_show_body = not _show_body
			KEY_L:
				_show_lines = not _show_lines
			KEY_F:
				_follow = not _follow
			KEY_S:
				_yaw = PI * 0.5
				_pitch = 0.0
			KEY_A:
				_yaw = 0.0
				_pitch = 0.0


func _process(delta: float) -> void:
	_time += delta
	if _skeleton == null:
		return
	var target := Vector3(0.0, 0.9, 0.0)
	if _follow and _pelvis >= 0:
		var pelvis := _skeleton.global_transform * _skeleton.get_bone_global_pose(_pelvis).origin
		target = Vector3(pelvis.x, 0.9, pelvis.z)
	var offset := Vector3(0.0, 0.0, _distance)
	offset = Basis(Vector3.RIGHT, -_pitch) * offset
	offset = Basis(Vector3.UP, _yaw) * offset
	_camera.look_at_from_position(target + offset, target)
	_draw_skeleton()
	_pose_body()
	_skeleton_lines.visible = _show_lines
	_body.visible = _show_body
	_label.text = "%s   %.2f / %.2f s   speed %.2f   (Left/Right clip, Space pause, Up/Down speed, F follow %s, drag turn, wheel zoom, S side, A front)" % [
			_clips[_index], _player.current_animation_position, _player.current_animation_length, 0.0 if _paused else _speed, "on" if _follow else "off"]
	if _shot != "" and _time >= _shot_after:
		get_viewport().get_texture().get_image().save_png(_shot)
		print("CLIP_VIEWER saved ", _shot)
		get_tree().quit(0)


var _materials := {}


func _flat(colour: Color) -> StandardMaterial3D:
	if not _materials.has(colour):
		var material := StandardMaterial3D.new()
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.albedo_color = colour
		_materials[colour] = material
	return _materials[colour]


func _draw_skeleton() -> void:
	var by_colour := {}
	var world := _skeleton.global_transform
	for i in _skeleton.get_bone_count():
		var parent := _skeleton.get_bone_parent(i)
		if parent < 0:
			continue
		var bone_name := _skeleton.get_bone_name(i)
		var colour := Color.WHITE
		if bone_name.ends_with("_l"):
			colour = Color(0.35, 0.65, 1.0)
		elif bone_name.ends_with("_r"):
			colour = Color(1.0, 0.45, 0.4)
		if bone_name.begins_with("ik_") or bone_name.contains("twist") or bone_name.contains("corrective") or bone_name.begins_with("interaction") or bone_name == "center_of_mass":
			colour = colour.darkened(0.6)
		if not by_colour.has(colour):
			by_colour[colour] = PackedVector3Array()
		var points: PackedVector3Array = by_colour[colour]
		points.append(world * _skeleton.get_bone_global_pose(parent).origin)
		points.append(world * _skeleton.get_bone_global_pose(i).origin)
		by_colour[colour] = points
	var mesh := ArrayMesh.new()
	for colour: Color in by_colour:
		var arrays: Array = []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = by_colour[colour]
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_LINES, arrays)
		mesh.surface_set_material(mesh.get_surface_count() - 1, _flat(colour))
	_skeleton_lines.mesh = mesh


func _build_body() -> void:
	for node: Node in _body.get_children():
		node.queue_free()
	_segments.clear()
	for i in _skeleton.get_bone_count():
		var bone_name := _skeleton.get_bone_name(i)
		var parent := _skeleton.get_bone_parent(i)
		if parent < 0 or not RADII.has(bone_name) or _skeleton.get_bone_name(parent) == "root":
			continue
		var radius: float = RADII[bone_name]
		var skin := _limb_material(bone_name)
		var cylinder := MeshInstance3D.new()
		var cylinder_mesh := CylinderMesh.new()
		cylinder_mesh.height = 1.0
		cylinder_mesh.top_radius = radius
		cylinder_mesh.bottom_radius = radius
		cylinder_mesh.radial_segments = 16
		cylinder_mesh.rings = 1
		cylinder.mesh = cylinder_mesh
		cylinder.material_override = skin
		_body.add_child(cylinder)
		var joint := MeshInstance3D.new()
		var sphere := SphereMesh.new()
		sphere.radius = radius
		sphere.height = radius * 2.0
		sphere.radial_segments = 16
		sphere.rings = 8
		joint.mesh = sphere
		joint.material_override = skin
		_body.add_child(joint)
		_segments.append([parent, i, cylinder, joint, bone_name == "head"])


# One colour a limb: arms blue (left) and red (right), legs teal (left) and orange (right), the trunk grey, the neck and head sand.
func _limb_material(bone_name: String) -> StandardMaterial3D:
	var colour := Color(0.5, 0.52, 0.58)
	var left := bone_name.ends_with("_l")
	var right := bone_name.ends_with("_r")
	if bone_name.begins_with("clavicle") or bone_name.begins_with("upperarm") or bone_name.begins_with("lowerarm") or bone_name.begins_with("hand"):
		colour = Color(0.25, 0.5, 0.95) if left else Color(0.9, 0.25, 0.25)
	elif bone_name.begins_with("thigh") or bone_name.begins_with("calf") or bone_name.begins_with("foot") or bone_name.begins_with("ball"):
		colour = Color(0.1, 0.65, 0.6) if left else Color(0.95, 0.6, 0.15)
	elif bone_name.begins_with("neck") or bone_name == "head":
		colour = Color(0.78, 0.66, 0.5)
	elif bone_name == "pelvis":
		colour = Color(0.4, 0.4, 0.45)
	if not _limb_materials.has(colour):
		var material := StandardMaterial3D.new()
		material.albedo_color = colour
		material.roughness = 0.6
		_limb_materials[colour] = material
	return _limb_materials[colour]


var _limb_materials := {}


func _pose_body() -> void:
	var world := _skeleton.global_transform
	for segment: Array in _segments:
		var a: Vector3 = world * _skeleton.get_bone_global_pose(segment[0]).origin
		var b: Vector3 = world * _skeleton.get_bone_global_pose(segment[1]).origin
		var cylinder: Node3D = segment[2]
		var joint: Node3D = segment[3]
		if segment[4]:
			# the head: a ball a head's height above the neck's end along the neck's direction
			var up := (b - a).normalized()
			cylinder.visible = false
			joint.global_position = b + up * 0.09
			continue
		var along := b - a
		var length := along.length()
		if length < 0.001:
			cylinder.visible = false
			continue
		cylinder.visible = true
		var y := along / length
		var x := y.cross(Vector3.FORWARD if absf(y.dot(Vector3.FORWARD)) < 0.9 else Vector3.RIGHT).normalized()
		var z := x.cross(y)
		cylinder.global_transform = Transform3D(Basis(x, y * length, z), (a + b) * 0.5)
		joint.global_position = b

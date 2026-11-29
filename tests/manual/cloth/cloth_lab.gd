extends Node3D
## A cloth test bench (GPU cloth solver, no character): cloth hangs from a rail or a post while a cylinder moves through or inside it, to see how the cloth reacts and to put numbers on it.
##   left    a flat piece of cloth hanging from a rail, a horizontal rod passing back and forth through it (the sliders' settings)
##   middle  a tube of cloth (a sleeve, a trouser leg) hanging round a limb: a cylinder hinged at its top, which is static, and swinging at the other end like a pendulum (the sliders' settings)
##   right   the same tube with the settings the game gives the shirt (ClothSetup for the shirt recipe, and the avatar's travel)
## Every change of a slider rebuilds them (many solver settings are read only at init).
## Numbers under the picture: how far the free end swings against the pinned end, and the clipping: how deep the cloth's particles get inside the cylinder (a particle rests about
## 6 mm outside it; the "inside" count is the ones more than 2 mm in).
## godot --path . res://tests/manual/cloth/cloth_lab.tscn      [-- --shot=PNG --after=SECONDS --set=slider=value ... : saves a picture and prints the numbers, then quits]
## Keys: Space pauses the motion, R rebuilds. Camera: drag with the left mouse button to turn it, wheel to zoom (O: turn by itself).

const GRID_COLUMNS := 28
const GRID_ROWS := 34
const TUBE_SEGMENTS := 28
const TUBE_ROWS := 30
const CURTAIN_WIDTH := 0.7
const CURTAIN_HEIGHT := 0.8
const ROD_RADIUS := 0.05
const ROD_HEIGHT_FRACTION := 0.9   # (how far down the curtain the rod is, of its height)
const TUBE_RADIUS := 0.12
const TUBE_HEIGHT := 0.62
const LIMB_RADIUS := 0.07
const LIMB_LENGTH := 0.6
const LIFT := 0.2   # (how far the curtain's skinned shape rises over the rod when it passes)
const COLLIDER_NAMES := ["primitive capsule", "triangle mesh", "sphere cloud", "free capsule (new)", "SoftBody3D (Jolt)"]
const CLIP_DEPTH := 0.002   # (a particle this far inside the cylinder counts as clipping)
const SHIRT_TRAVEL := 0.05   # (HumanAvatar.SHIRT_TRAVEL)
const SWATCH_X := [-1.0, 0.0, 1.0]
const SWATCH_NAMES := ["curtain (sliders)", "tube (sliders)", "tube (game shirt)"]

# what the sliders hold: name -> [minimum, maximum, step, value]
var _params := {
	"stiffness": [0.0, 1.0, 0.01, 0.9],
	"bend_stiffness": [0.0, 1.0, 0.01, 0.6],
	"damping": [0.9, 1.0, 0.001, 0.985],
	"max_travel": [0.0, 0.2, 0.005, 0.05],
	"inertia": [0.0, 3.0, 0.05, 1.0],
	"iterations": [1.0, 16.0, 1.0, 4.0],
	"substeps": [1.0, 8.0, 1.0, 2.0],
	"pinned_rows": [1.0, 5.0, 1.0, 1.0],
	"push_depth": [0.0, 1.0, 0.01, 1.0],
	"swing_degrees": [0.0, 70.0, 1.0, 35.0],
	"period": [0.4, 3.0, 0.05, 1.0],
	"collider": [0.0, 4.0, 1.0, 3.0],
	"rod_height": [0.5, 1.1, 0.01, 0.7],
	"thickness": [0.002, 0.04, 0.002, 0.026],
}
var _values := {}
var _swatches: Array[Dictionary] = []
var _time := 0.0
var _paused := false
var _labels := {}
var _readout: Label
var _shot := ""
var _side_view := false
var _tunnelled_frames := 0
var _shot_after := 8.0
var _frame := 0
var _camera: Camera3D
var _orbit := 0.0   # (radians; the camera turns by itself, or drag with the left mouse button, wheel to zoom, O toggles the turning)
var _orbit_auto := false
var _orbit_pitch := 0.0
var _orbit_zoom := 1.0
var _poses: Dictionary = {}   # process frame -> [rod position (curtain), swing angle (tubes)]: the pose the cloth was simulated against
var _history: Array = []      # per swatch: Array of Vector2(time, free end against the pinned end)
var _clip_worst: Array = []   # per swatch: the deepest particle seen over the last second [time, depth]


func _ready() -> void:
	for key: String in _params:
		_values[key] = _params[key][3]
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--shot="):
			_shot = arg.trim_prefix("--shot=")
		elif arg.begins_with("--after="):
			_shot_after = float(arg.trim_prefix("--after="))
		elif arg == "--side":   # a view along the rail from the curtain's end (the rod's push shows)
			_side_view = true
		elif arg.begins_with("--set="):   # --set=substeps=4 (a slider's value, for a run with a picture)
			var pair := arg.trim_prefix("--set=").split("=")
			if pair.size() == 2 and _values.has(pair[0]):
				_values[pair[0]] = float(pair[1])
	_build_world()
	_build_ui()
	_rebuild()


func _build_world() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.2, 0.22, 0.26)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.75, 0.78, 0.85)
	env.environment.ambient_light_energy = 0.4
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35.0, 25.0, 0.0)
	sun.light_energy = 0.8
	add_child(sun)
	var camera := Camera3D.new()
	add_child(camera)
	if _side_view:
		camera.look_at_from_position(Vector3(-3.4, -0.4, 0.0), Vector3(-1.0, -0.4, 0.0))
	else:
		camera.look_at_from_position(Vector3(0.6, -0.15, 3.0), Vector3(0.0, -0.35, 0.0))
	camera.make_current()
	_camera = camera


func _build_ui() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	var panel := PanelContainer.new()
	panel.position = Vector2(12.0, 12.0)
	layer.add_child(panel)
	var box := VBoxContainer.new()
	panel.add_child(box)
	for key: String in _params:
		var row := HBoxContainer.new()
		box.add_child(row)
		var label := Label.new()
		label.custom_minimum_size = Vector2(190.0, 0.0)
		row.add_child(label)
		_labels[key] = label
		var slider := HSlider.new()
		slider.custom_minimum_size = Vector2(190.0, 0.0)
		slider.min_value = _params[key][0]
		slider.max_value = _params[key][1]
		slider.step = _params[key][2]
		slider.value = _values[key]
		slider.value_changed.connect(_on_slider.bind(key))
		slider.drag_ended.connect(func(_changed: bool) -> void: _rebuild())
		row.add_child(slider)
		_on_slider(_values[key], key)
	var buttons := HBoxContainer.new()
	box.add_child(buttons)
	var rebuild := Button.new()
	rebuild.text = "Rebuild (R)"
	rebuild.pressed.connect(_rebuild)
	buttons.add_child(rebuild)
	var pause := Button.new()
	pause.text = "Pause (Space)"
	pause.pressed.connect(func() -> void: _paused = not _paused)
	buttons.add_child(pause)
	_readout = Label.new()
	_readout.anchor_top = 1.0
	_readout.anchor_bottom = 1.0
	_readout.offset_top = -150.0
	_readout.offset_left = 12.0
	layer.add_child(_readout)


func _on_slider(value: float, key: String) -> void:
	_values[key] = value
	(_labels[key] as Label).text = "%s  %s" % [key, str(snappedf(value, 0.001))]
	if key == "collider":
		(_labels[key] as Label).text = "collider  " + COLLIDER_NAMES[int(value)]


func _unhandled_input(event: InputEvent) -> void:
	var motion := event as InputEventMouseMotion
	if motion != null and (motion.button_mask & MOUSE_BUTTON_MASK_LEFT) != 0:
		_orbit_auto = false
		_orbit -= motion.relative.x * 0.008
		_orbit_pitch = clampf(_orbit_pitch + motion.relative.y * 0.005, -0.8, 0.8)
	var button := event as InputEventMouseButton
	if button != null and button.pressed:
		if button.button_index == MOUSE_BUTTON_WHEEL_UP:
			_orbit_zoom = clampf(_orbit_zoom * 0.92, 0.4, 2.0)
		elif button.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_orbit_zoom = clampf(_orbit_zoom * 1.08, 0.4, 2.0)


func _unhandled_key_input(event: InputEvent) -> void:
	var key := event as InputEventKey
	if key != null and key.pressed and not key.echo:
		if key.keycode == KEY_SPACE:
			_paused = not _paused
		elif key.keycode == KEY_R:
			_rebuild()
		elif key.keycode == KEY_O:
			_orbit_auto = not _orbit_auto


# --- swatches ---

func _rebuild() -> void:
	for swatch: Dictionary in _swatches:
		(swatch["holder"] as Node).queue_free()
	_swatches.clear()
	_history = [[], [], []]
	_clip_worst = [[], [], []]
	_poses.clear()
	_tunnelled_frames = 0
	var mine := {
		"stiffness": _values["stiffness"], "bend_stiffness": _values["bend_stiffness"], "damping": _values["damping"],
		"max_travel": _values["max_travel"], "inertia": _values["inertia"], "iterations": int(_values["iterations"]), "substeps": int(_values["substeps"]),
		"pinned_rows": int(_values["pinned_rows"]),
	}
	_swatches.append(_make_swatch("Curtain", SWATCH_X[0], mine, false))
	_swatches.append(_make_swatch("TubeSliders", SWATCH_X[1], mine, true))
	_swatches.append(_make_swatch("TubeShirt", SWATCH_X[2], _game_params("shirt"), true))
	_time = 0.0


# The values the game gives a garment (ClothSetup.configure for its recipe; the shirt's travel is the avatar's).
func _game_params(recipe_name: String) -> Dictionary:
	var solver := GPUClothSolver.new()
	ClothSetup.configure(solver, ClothSetup.load_recipe(recipe_name))
	var result := {
		"stiffness": solver.stiffness, "bend_stiffness": solver.bend_stiffness, "damping": solver.damping,
		"max_travel": SHIRT_TRAVEL if recipe_name == "shirt" else solver.max_travel_distance,
		"inertia": solver.inertia_scale.x, "iterations": solver.solver_iterations, "substeps": solver.substeps, "pinned_rows": 1,
	}
	solver.free()
	return result


func _make_swatch(swatch_name: String, x: float, p: Dictionary, tube: bool) -> Dictionary:
	var mode := int(_values["collider"])
	var free := mode == 3 and not tube   # (the curtain as free cloth: no skinned shape, no leash, the side of the rod from where the cloth was)
	if mode == 4 and not tube:
		return _make_soft_curtain(swatch_name, x)
	var holder := Node3D.new()
	holder.name = swatch_name
	holder.position = Vector3(x, 0.0, 0.0)
	add_child(holder)
	var rail := MeshInstance3D.new()
	var rail_mesh := BoxMesh.new()
	rail_mesh.size = Vector3(0.9, 0.02, 0.05)
	rail.mesh = rail_mesh
	rail.position = Vector3(0.0, 0.012, 0.0)
	holder.add_child(rail)
	var instance := MeshInstance3D.new()
	instance.name = "Cloth"
	if tube:
		instance.mesh = _tube(TUBE_SEGMENTS, TUBE_ROWS, TUBE_RADIUS, TUBE_HEIGHT, int(p["pinned_rows"]))
	else:
		instance.mesh = _grid(GRID_COLUMNS, GRID_ROWS, CURTAIN_WIDTH, CURTAIN_HEIGHT, int(p["pinned_rows"]), INF if free else -CURTAIN_HEIGHT * float(_values["rod_height"]))
	holder.add_child(instance)
	var solver := GPUClothSolver.new()
	solver.name = "Solver"
	solver.target_mesh = NodePath("../Cloth")
	var skeleton: Skeleton3D = null
	if not free:
		# a two-bone skeleton (a fixed root, the limb's bone hinged at the top) and the tube skinned to it: as in the game, the cloth's skinned shape follows the limb
		skeleton = Skeleton3D.new()
		skeleton.name = "Skeleton"
		skeleton.add_bone("Root")
		skeleton.add_bone("Limb")
		skeleton.set_bone_parent(1, 0)
		skeleton.add_bone("Rod")
		skeleton.set_bone_parent(2, 0)
		holder.add_child(skeleton)
		var skin := Skin.new()
		skin.add_bind(0, Transform3D.IDENTITY)
		skin.add_bind(1, Transform3D.IDENTITY)
		instance.skin = skin
		instance.skeleton = NodePath("../Skeleton")
		solver.skeleton = NodePath("../Skeleton")
	var material := ShaderMaterial.new()
	material.shader = load("res://addons/godot_gpu_cloth/shaders/cloth_surface_textured.gdshader")
	material.set_shader_parameter("color_tint", Color(0.78, 0.68, 0.48))
	solver.cloth_material = material
	solver.cloth_weight_channel = 2
	solver.flip_normals = true
	solver.free_side_collision = free
	solver.edge_collision = free
	solver.interpolate_colliders = free
	solver.weld_epsilon = 0.0005
	solver.stiffness = p["stiffness"]
	solver.bend_stiffness = p["bend_stiffness"]
	solver.damping = p["damping"]
	solver.max_travel_distance = p["max_travel"] if tube else (0.0 if free else 0.3)   # (the curtain has no skinned shape: the limit holds it near its rest place, so the rod has to be able to push it further than the game garments move)
	solver.inertia_scale = Vector3.ONE * float(p["inertia"])
	solver.solver_iterations = p["iterations"]
	solver.substeps = p["substeps"]
	solver.body_collider_thickness = _values["thickness"]
	solver.collider_friction = 0.5
	if free:   # (a rod crossing the cloth fast: eight substeps and a little more padding keep the particles out of it; fewer clip by a few mm)
		solver.substeps = maxi(solver.substeps, 8)
		solver.body_collider_thickness = maxf(solver.body_collider_thickness, 0.034)
	solver.enable_fishing_line = false
	var pivot := Node3D.new()   # (the tube's limb hangs from it; the curtain's rod is moved directly)
	pivot.name = "Pivot"
	holder.add_child(pivot)
	var collider := GPUClothCollider.new()
	collider.shape = GPUClothCollider.Shape.CAPSULE
	var visual: MeshInstance3D
	var body: MeshInstance3D
	var rod_rest := Vector3.ZERO
	if tube:
		# the limb: hinged at the top (the pivot is where the cloth is pinned), hanging down, swinging at the free end
		collider.name = "Limb"
		collider.radius = LIMB_RADIUS
		collider.height = LIMB_LENGTH
		collider.position = Vector3(0.0, -LIMB_LENGTH * 0.5, 0.0)
		pivot.add_child(collider)
		visual = _capsule_visual(LIMB_RADIUS, LIMB_LENGTH)
		visual.position = collider.position
		pivot.add_child(visual)
		solver.collider_targets = [NodePath("../Pivot/Limb")]
		rod_rest = Vector3.ZERO
		body = _body_mesh(LIMB_RADIUS, LIMB_LENGTH, Vector3(0.0, -LIMB_LENGTH * 0.5, 0.0), false, 1)
	else:
		# a horizontal rod lying along the cloth's width, moved through its plane by the lab
		collider.name = "Rod"
		collider.radius = ROD_RADIUS
		collider.height = CURTAIN_WIDTH * 0.9
		collider.rotation_degrees.z = 90.0
		holder.add_child(collider)
		visual = _capsule_visual(ROD_RADIUS, collider.height)
		visual.rotation_degrees.z = 90.0
		holder.add_child(visual)
		solver.collider_targets = [NodePath("../Rod")]
		rod_rest = Vector3(0.0, -CURTAIN_HEIGHT * float(_values["rod_height"]), -ROD_RADIUS - float(_values["thickness"]) - 0.03 - 0.5 * float(_values["push_depth"]))
		body = _body_mesh(ROD_RADIUS, CURTAIN_WIDTH * 0.9, rod_rest, true, 2)
	# the collider technique: the primitive above, or a triangle mesh / sphere cloud made from a body mesh (a capsule skinned to the same bone), the way the game's bodies are
	if mode == 1 or mode == 2:
		solver.collider_targets = []
		body.name = "Body"
		body.visible = false
		holder.add_child(body)
		solver.body_mesh = NodePath("../Body")
		if mode == 1:
			solver.body_collider_voxel_resolution = 100
			solver.body_collider_contact_reach = 0.6   # (the default 0.04 only lets the mesh act near the cloth's skinned shape, which a rod coming from afar is not)
		else:
			solver.body_sphere_lod = 3
			solver.body_sphere_radius = 0.02
	else:
		body.free()
	holder.add_child(solver)
	return {"rod_rest": rod_rest, "holder": holder, "solver": solver, "collider": collider, "visual": visual, "pivot": pivot, "tube": tube, "skeleton": skeleton}


# A capsule (axis along y, or along x when horizontal) centred at `centre`, skinned wholly to one bone: the body the triangle mesh / sphere cloud colliders are made from.
func _body_mesh(radius: float, length: float, centre: Vector3, horizontal: bool, bone: int) -> MeshInstance3D:
	var capsule := CapsuleMesh.new()
	capsule.radius = radius
	capsule.height = length
	capsule.radial_segments = 16
	capsule.rings = 6
	var arrays := capsule.get_mesh_arrays()
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for i in vertices.size():
		var v := vertices[i]
		if horizontal:
			v = Vector3(v.y, -v.x, v.z)
		vertices[i] = v + centre
		bones.append_array([bone, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arrays[Mesh.ARRAY_VERTEX] = vertices
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	arrays[Mesh.ARRAY_TANGENT] = null
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	var skin := Skin.new()
	for i in 3:
		skin.add_bind(i, Transform3D.IDENTITY)
	instance.skin = skin
	instance.skeleton = NodePath("../Skeleton")
	return instance


# The curtain as the engine's own cloth: a SoftBody3D (Jolt) pinned along its top row, with the rod an AnimatableBody3D the lab moves.
func _make_soft_curtain(swatch_name: String, x: float) -> Dictionary:
	var holder := Node3D.new()
	holder.name = swatch_name
	holder.position = Vector3(x, 0.0, 0.0)
	add_child(holder)
	var rail := MeshInstance3D.new()
	var rail_mesh := BoxMesh.new()
	rail_mesh.size = Vector3(0.9, 0.02, 0.05)
	rail.mesh = rail_mesh
	rail.position = Vector3(0.0, 0.012, 0.0)
	holder.add_child(rail)
	var soft := SoftBody3D.new()
	soft.name = "Soft"
	soft.mesh = _grid(GRID_COLUMNS, GRID_ROWS, CURTAIN_WIDTH, CURTAIN_HEIGHT, 1, INF)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.78, 0.68, 0.48)
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	soft.material_override = material
	soft.simulation_precision = 20
	soft.total_mass = 2
	soft.linear_stiffness = 0.9
	soft.damping_coefficient = 0.5
	soft.drag_coefficient = 0.01
	holder.add_child(soft)
	for column in GRID_COLUMNS + 1:
		soft.set_point_pinned(column, true)
	var rod := AnimatableBody3D.new()
	rod.name = "Rod"
	rod.rotation_degrees.z = 90.0
	var shape := CollisionShape3D.new()
	var capsule := CapsuleShape3D.new()
	capsule.radius = ROD_RADIUS
	capsule.height = CURTAIN_WIDTH * 0.9
	shape.shape = capsule
	rod.add_child(shape)
	holder.add_child(rod)
	var visual := _capsule_visual(ROD_RADIUS, CURTAIN_WIDTH * 0.9)
	visual.rotation_degrees.z = 90.0
	holder.add_child(visual)
	var rod_rest := Vector3(0.0, -CURTAIN_HEIGHT * float(_values["rod_height"]), -ROD_RADIUS - 0.03 - 0.5 * float(_values["push_depth"]))
	return {"rod_rest": rod_rest, "holder": holder, "solver": null, "soft": soft, "collider": rod, "visual": visual, "pivot": null, "tube": false, "skeleton": null}


func _capsule_visual(radius: float, height: float) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	var capsule := CapsuleMesh.new()
	capsule.radius = radius
	capsule.height = height
	instance.mesh = capsule
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.85, 0.35, 0.3)
	instance.material_override = material
	return instance


# --- meshes (the free weight is the vertex colour's blue: 0 pinned, 1 free) ---

static func _grid(columns: int, rows: int, width: float, height: float, pinned_rows: int, rod_y: float) -> ArrayMesh:
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var vertices := PackedVector3Array()
	var uvs := PackedVector2Array()
	var colors := PackedColorArray()
	var normals := PackedVector3Array()
	for r in rows + 1:
		for c in columns + 1:
			vertices.append(Vector3((float(c) / columns - 0.5) * width, -float(r) / rows * height, 0.0))
			uvs.append(Vector2(float(c) / columns, float(r) / rows))
			colors.append(Color(0.0, 0.0, 0.0 if r < pinned_rows else 1.0, 1.0))
			normals.append(Vector3.BACK)
			# a bone that rides in front of the rod drives the skinned shape near the rod, so the solver's side test keeps the cloth in front of it
			var follow := 0.0 if r < pinned_rows else clampf(1.0 - absf(-float(r) / rows * height - rod_y) / 0.3, 0.0, 1.0)
			if not is_inf(rod_y):
				bones.append_array([0, 1, 0, 0])
				weights.append_array([1.0 - follow, follow, 0.0, 0.0])
	var indices := PackedInt32Array()
	for r in rows:
		for c in columns:
			var a := r * (columns + 1) + c
			indices.append_array([a, a + 1, a + columns + 1, a + 1, a + columns + 2, a + columns + 1])
	return _mesh(vertices, normals, uvs, colors, indices, bones, weights)


static func _tube(segments: int, rows: int, radius: float, height: float, pinned_rows: int) -> ArrayMesh:
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var vertices := PackedVector3Array()
	var uvs := PackedVector2Array()
	var colors := PackedColorArray()
	var normals := PackedVector3Array()
	for r in rows + 1:
		for s in segments + 1:
			var angle := float(s) / segments * TAU
			vertices.append(Vector3(sin(angle) * radius, -float(r) / rows * height, cos(angle) * radius))
			uvs.append(Vector2(float(s) / segments, float(r) / rows))
			colors.append(Color(0.0, 0.0, 0.0 if r < pinned_rows else 1.0, 1.0))
			normals.append(Vector3(sin(angle), 0.0, cos(angle)))
			# the skin the game's garments have: the cloth's rest shape follows the limb's bone (what the travel limit is measured from), the pinned ring stays on the root
			var follow := clampf(float(r - pinned_rows + 1) / 6.0, 0.0, 1.0)
			bones.append_array([0, 1, 0, 0])
			weights.append_array([1.0 - follow, follow, 0.0, 0.0])
	var indices := PackedInt32Array()
	for r in rows:
		for s in segments:
			var a := r * (segments + 1) + s
			indices.append_array([a, a + 1, a + segments + 1, a + 1, a + segments + 2, a + segments + 1])
	var mesh := _mesh(vertices, normals, uvs, colors, indices, bones, weights)
	return mesh


static func _mesh(vertices: PackedVector3Array, normals: PackedVector3Array, uvs: PackedVector2Array, colors: PackedColorArray, indices: PackedInt32Array, bones := PackedInt32Array(), weights := PackedFloat32Array()) -> ArrayMesh:
	var arrays: Array = []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_COLOR] = colors
	arrays[Mesh.ARRAY_INDEX] = indices
	if not bones.is_empty():
		arrays[Mesh.ARRAY_BONES] = bones
		arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


# --- run ---

func _process(delta: float) -> void:
	_frame += 1
	if _orbit_auto and _shot == "":
		_orbit += delta * 0.35
	if _camera != null and not _side_view:
		var target := Vector3(0.0, -0.35, 0.0)
		var offset := Vector3(0.6, 0.2, 3.0) * _orbit_zoom
		offset = Basis(Vector3.RIGHT, _orbit_pitch) * offset
		offset = Basis(Vector3.UP, _orbit) * offset
		_camera.look_at_from_position(target + offset, target)
	if not _paused:
		_time += delta
	var phase: float = _time * TAU / float(_values["period"])
	# the rod starts wholly behind the cloth, comes forward pushing it by push_depth, and goes back. Its axis must stay behind the cloth's rest plane (z = 0): the solver
	# decides which side of a collider a particle belongs on from its REST position (cloth_collide.glsl, step 1), so a rod whose axis went past that plane would have the
	# cloth thrown to the other side of it
	var behind := -ROD_RADIUS - float(_values["thickness"]) - 0.03 - 0.5 * float(_values["push_depth"])
	var rod_position := Vector3(0.0, -CURTAIN_HEIGHT * float(_values["rod_height"]), behind + (0.5 - 0.5 * cos(phase)) * (-behind + float(_values["push_depth"])))
	var angle: float = deg_to_rad(float(_values["swing_degrees"])) * sin(phase)
	for swatch: Dictionary in _swatches:
		if swatch["tube"]:
			(swatch["pivot"] as Node3D).rotation.z = angle   # (the pendulum: static at the top, swinging at the other end)
			(swatch["skeleton"] as Skeleton3D).set_bone_pose_rotation(1, Quaternion(Vector3.BACK, angle))
		else:
			# the cloth's skinned shape rides in front of the rod while it pushes, then lifts over it (and rides along at its z) so the rod passes beneath the cloth
			var lift := smoothstep(0.03, 0.14, rod_position.z)
			var ahead := maxf(0.0, rod_position.z + ROD_RADIUS + float(_values["thickness"]) + 0.01)
			if swatch["skeleton"] != null:
				(swatch["skeleton"] as Skeleton3D).set_bone_pose_position(1, Vector3(0.0, LIFT * lift, lerpf(ahead, maxf(0.0, rod_position.z), lift)))
			if swatch["skeleton"] != null:
				(swatch["skeleton"] as Skeleton3D).set_bone_pose_position(2, rod_position - (swatch["rod_rest"] as Vector3))
			(swatch["collider"] as Node3D).position = rod_position
			(swatch["visual"] as Node3D).position = rod_position
		if swatch["solver"] != null:
			(swatch["solver"] as GPUClothSolver).request_positions()
	_poses[Engine.get_process_frames()] = [rod_position, angle]
	_poses.erase(Engine.get_process_frames() - 30)
	_measure()
	if _shot != "" and _time >= _shot_after:
		get_viewport().get_texture().get_image().save_png(_shot)
		print("CLOTH_LAB saved ", _shot)
		print(_readout.text)
		get_tree().quit(0)


# The cylinder's axis (two points of the capsule, in the holder's frame) as it was when the positions of that frame were simulated.
func _segment(swatch: Dictionary, pose: Array) -> Array:
	if swatch["tube"]:
		var basis := Basis(Vector3.BACK, pose[1])   # (rotation about z)
		var half := LIMB_LENGTH * 0.5 - LIMB_RADIUS
		var centre: Vector3 = basis * Vector3(0.0, -LIMB_LENGTH * 0.5, 0.0)
		var up: Vector3 = basis * Vector3.UP
		return [centre - up * half, centre + up * half, LIMB_RADIUS]
	var rod: Vector3 = pose[0]
	var half_rod := CURTAIN_WIDTH * 0.9 * 0.5 - ROD_RADIUS
	return [rod - Vector3(half_rod, 0.0, 0.0), rod + Vector3(half_rod, 0.0, 0.0), ROD_RADIUS]


func _measure() -> void:
	var lines := PackedStringArray()
	for index in _swatches.size():
		var swatch: Dictionary = _swatches[index]
		var solver: GPUClothSolver = swatch["solver"]
		var positions: PackedVector3Array = PackedVector3Array()
		var soft: SoftBody3D = swatch.get("soft")
		if soft != null:
			var holder_at: Vector3 = (swatch["holder"] as Node3D).position
			for point in (GRID_COLUMNS + 1) * (GRID_ROWS + 1):
				positions.append(PhysicsServer3D.soft_body_get_point_global_position(soft.get_physics_rid(), point) - holder_at)
		else:
			positions = solver.latest_positions
		if positions.is_empty():
			continue
		var low := INF
		var high := -INF
		for p: Vector3 in positions:
			low = minf(low, p.y)
			high = maxf(high, p.y)
		var free_end := Vector3.ZERO
		var free_count := 0
		var pinned := Vector3.ZERO
		var pinned_count := 0
		for p: Vector3 in positions:
			if p.y < low + 0.01:
				free_end += p
				free_count += 1
			elif p.y > high - 0.01:
				pinned += p
				pinned_count += 1
		if free_count == 0 or pinned_count == 0:
			continue
		free_end /= float(free_count)
		pinned /= float(pinned_count)
		# how far the free end is pushed (the curtain: along the rod's push, z; the tube: sideways, x), against the pinned end
		var offset: float = (free_end.x - pinned.x) if swatch["tube"] else (free_end.z - pinned.z)
		var history: Array = _history[index]
		history.append(Vector2(_time, offset))
		while history.size() > 0 and (history[0] as Vector2).x < _time - 4.0:
			history.pop_front()
		var peak := 0.0
		for entry: Vector2 in history:
			peak = maxf(peak, absf(entry.y))
		# the clipping: the particles' distance to the cylinder's axis minus its radius, against the pose of the frame they were simulated for
		var depth := 0.0
		var inside := 0
		var pose: Variant = _poses.get(Engine.get_process_frames()) if soft != null else _poses.get(solver.latest_positions_frame - 1)   # (the request is made before the solver simulates in the same frame: the buffer holds the previous frame, simulated against that frame's pose)
		if pose != null:
			var segment: Array = _segment(swatch, pose)
			var a: Vector3 = segment[0]
			var b: Vector3 = segment[1]
			var radius: float = segment[2]
			var axis := b - a
			var length_squared := axis.length_squared()
			for p: Vector3 in positions:
				var t := clampf((p - a).dot(axis) / length_squared, 0.0, 1.0)
				var clearance := p.distance_to(a + axis * t) - radius
				if clearance < -CLIP_DEPTH:
					inside += 1
				depth = minf(depth, clearance)
			if not swatch["tube"] and positions.size() == (GRID_COLUMNS + 1) * (GRID_ROWS + 1):
				# the cloth between its particles: points along every edge (vertical, horizontal, diagonal), where an edge can run through the rod with both its ends outside it
				var columns := GRID_COLUMNS + 1
				for row in GRID_ROWS + 1:
					for column in columns:
						var here := positions[row * columns + column]
						for step: Vector2i in [Vector2i(1, 0), Vector2i(0, 1), Vector2i(1, 1)]:
							if column + step.x >= columns or row + step.y > GRID_ROWS:
								continue
							var there := positions[(row + step.y) * columns + column + step.x]
							for fraction in [0.25, 0.5, 0.75]:
								var q := here.lerp(there, fraction)
								var u := clampf((q - a).dot(axis) / length_squared, 0.0, 1.0)
								depth = minf(depth, q.distance_to(a + axis * u) - radius)
			var worst: Array = _clip_worst[index]
			worst.append(Vector2(_time, depth))
			while worst.size() > 0 and (worst[0] as Vector2).x < _time - 3.0:
				worst.pop_front()
		var at_rod := ""
		if not swatch["tube"] and pose != null:
			# the cloth at the rod's height, along z, against the rod's front and back: the cloth must be pushed ahead of the rod, never behind it
			var rod: Vector3 = (pose as Array)[0]
			var z_low := INF
			var z_high := -INF
			for p: Vector3 in positions:
				if absf(p.y - rod.y) < 0.03 and absf(p.x) < 0.15:
					z_low = minf(z_low, p.z)
					z_high = maxf(z_high, p.z)
			if z_low < INF and rod.z > 0.0 and z_high < rod.z:
				_tunnelled_frames += 1   # (the cloth at the rod's height is wholly behind the rod's axis: the rod went through it)
			if z_low < INF:
				at_rod = "   rod z %.0f cm (%.0f to %.0f), cloth there z %.0f to %.0f cm" % [rod.z * 100.0, (rod.z - ROD_RADIUS) * 100.0, (rod.z + ROD_RADIUS) * 100.0, z_low * 100.0, z_high * 100.0]
		var deepest := 0.0
		for entry: Vector2 in _clip_worst[index]:
			deepest = minf(deepest, entry.y)
		lines.append("%s: free end pushed %.1f cm   clipping: deepest %.1f mm over the last 3 s, %d particles more than 2 mm inside now   length %.1f cm%s" % [
			SWATCH_NAMES[index], peak * 100.0, -deepest * 1000.0, inside, (high - low) * 100.0, at_rod])
	_readout.text = "\n".join(lines)

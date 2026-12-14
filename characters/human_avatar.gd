class_name HumanAvatar
extends RefCounted
## The parametric human of the character editor (tests/manual/humans/human_body_lab.gd) as a game character, built from a saved CharacterStore state without the
## editor's UI (task 106): the rigged body (the Mixamo-named skeleton, the six body shapes applied to the skeleton and the meshes), the face shapes on every mesh,
## the skin shader with the saved values, the eyes, the generated brows and lashes (rigid on the head bone) and the underwear skinned like the body.
## The result is a Node3D with a Skeleton3D under it, the shape PlayerBody wants (it finds the skeleton and the first mesh, retargets its clips onto the bones by
## their "mixamorig_" prefix and drives the pose); `HumanAvatar.rig_of(node)` is the HumanRig that keeps the skeleton's rest in step with the shapes.
## The head hair and the beard are grown here too (one HumanHair build, at a game level of detail: HAIR_LODS); the outfit (skinned garments, ClothSetup's recipes) is put on over the underwear. The body hair and the GPU cloth simulation are not in the game yet.

const BODIES: Dictionary = {
	"Male": ["res://assets/models/humans/male_rigged.glb", "res://assets/models/humans/male_rig.json"],
	"Female": ["res://assets/models/humans/female_rigged.glb", "res://assets/models/humans/female_rig.json"],
}
## The brow style the editor saved (a file suffix) -> the generated style
const BROW_STYLES: Dictionary = {"_mf": "thick_flat", "_mf03": "thin_straight", "_mf06": "thick_arched", "_mf09": "medium_arched"}
const SKIN_TONES: Array = [Color("#f6ede4"), Color("#f3e7db"), Color("#f7ead0"), Color("#eadaba"), Color("#d7bd96"), Color("#a07e56"), Color("#825c43"), Color("#604134"), Color("#3a312a"), Color("#292420")]
## The hair's level of detail in the game: [share of the lab's 170,000 hairs, points cap per hair, width x, beard, wisps x] (the editor's HAIR_LODS; the planet's
## camera looks from 3-5 m, where level 1 is drawn in the editor)
const HAIR_LODS: Array = [[1.0, 16, 1.0, true, 1.0], [0.35, 8, 1.6, true, 0.6], [0.1, 5, 3.0, false, 0.2]]
const DEFAULT_TARGET_HAIRS: int = 170000
const HAIR_VISIBLE_RANGE: float = 30.0   ## m from the camera beyond which the head hair is not drawn (the strands are ~1 ms of GPU each, and a head that far is a few pixels)
const HEAD_BONE: StringName = &"mixamorig_Head"
const META_RIG: StringName = &"human_rig"

## True while a crowd of stand-ins is built (the foot IK lab's dummies): they get no head hair, which is drawn and simulated every frame for each character and made 16 dummies cost seconds per frame.
static var build_without_head_hair := false
static var saved_hair_lod := 1 ## the hair level `build_saved` (the player) grows: 1 is 2.9 M primitives (60 fps on the 4090 in the playground; 17 fps in a loaded run), 2 is 1.0 M


## The saved character `character_name` (CharacterStore, `dir`) as a game character, or null when there is no such character.
static func build_saved(character_name: String, dir: String = "user://characters", simulate_cloth: bool = false, hair_async: bool = false) -> Node3D:
	var state: Dictionary = CharacterStore.load_character(dir, character_name)
	if state.is_empty():
		return null
	return build(state, saved_hair_lod, simulate_cloth, hair_async)


# The glutes dented when a thigh swung back (the weights changed from the pelvis to the thigh over a few millimetres): HumanRig.smooth_skin averages the weights of the
# vertices that carry the pelvis or a thigh with their neighbours, so the change takes a hand's width.
const HIP_SMOOTH_BONES: Array[String] = ["mixamorig_Hips", "mixamorig_LeftUpLeg", "mixamorig_RightUpLeg"]
const HIP_SMOOTH_PASSES := 80
const HIP_SMOOTH_AMOUNT := 0.5


static func _smooth_hip_skin(mesh: ArrayMesh, skeleton: Skeleton3D) -> ArrayMesh:
	var bones := PackedInt32Array()
	for bone_name: String in HIP_SMOOTH_BONES:
		var bone: int = skeleton.find_bone(bone_name)
		if bone >= 0:
			bones.append(bone)
	var smoothed: ArrayMesh = HumanRig.smooth_skin(mesh, bones, HIP_SMOOTH_PASSES, HIP_SMOOTH_AMOUNT)
	return smoothed if smoothed != null else mesh


# "--avatar-profile" prints how long each stage of a build takes
static var _face_meshes: Dictionary = {}   # face key -> {eyes, centres, body, Brows, Lashes}: the meshes avatars with the same face share
static var _body_meshes: Dictionary = {}   # gender -> the finished body ArrayMesh, shared by every avatar of it
static var _lap_start := 0
static var _lap_last := 0


static func _lap(label: String) -> void:
	if not OS.get_cmdline_user_args().has("--avatar-profile"):
		return
	var now := Time.get_ticks_usec()
	if label == "begin":
		_lap_start = now
	else:
		print("HUMAN_AVATAR_BUILD %-22s %6.0f ms (at %6.0f ms)" % [label, (now - _lap_last) / 1000.0, (now - _lap_start) / 1000.0])
	_lap_last = now


static func rig_of(avatar: Node) -> HumanRig:
	return avatar.get_meta(META_RIG, null) as HumanRig


## `simulate_cloth`: the garments the recipes mark as cloth (shirt, trousers) hang and swing on the GPU cloth solver instead of following the skeleton (needs a renderer
## with a RenderingDevice: ignored headless).
static func build(state: Dictionary, hair_lod: int = 1, simulate_cloth: bool = false, hair_async: bool = false) -> Node3D:
	_lap("begin")
	var gender: String = str(state.get("gender", "Male"))
	if not BODIES.has(gender):
		gender = "Male"
	var entry: Array = BODIES[gender]
	var root: Node3D = (load(entry[0]) as PackedScene).instantiate() as Node3D
	root.name = "HumanAvatar"
	var skeleton: Skeleton3D = root.find_children("*", "Skeleton3D", true, false)[0] as Skeleton3D
	var body: MeshInstance3D = root.find_children("*", "MeshInstance3D", true, false)[0] as MeshInstance3D
	var face_values: Dictionary = state.get("face_values", {}) if state.get("face_values") is Dictionary else {}
	var base: String = "res://assets/models/humans/%s_" % gender.to_lower()
	# the rigged glb has only the six body shapes: the face shapes come from the body glb (the same vertices) onto the rigged skin.
	# The finished body mesh is the same for every avatar of a gender, so it is built once and SHARED (the skeleton, skin and blend shape values stay per avatar).
	var shared_body: ArrayMesh = _body_meshes.get(gender) as ArrayMesh
	if shared_body != null:
		body.mesh = shared_body
		_lap("body mesh (shared)")
	else:
		body.mesh = _with_face_shapes(body.mesh as ArrayMesh, base + "body.glb")
		_lap("load glb + face shapes")
		body.mesh = _smooth_hip_skin(body.mesh as ArrayMesh, skeleton)
		var welded: ArrayMesh = HumanRig.weld_skin_seams(body.mesh as ArrayMesh) # (after the smoothing, which treats the two copies of a UV-seam vertex apart: they follow the same bones, so no crack down the back when the spine twists)
		if welded != null:
			body.mesh = welded
		_body_meshes[gender] = body.mesh
		_lap("hip skin smoothing")

	var skin: ShaderMaterial = _skin_material(state)
	body.material_override = skin
	_apply_face_frame(skin, body.mesh)

	var pieces: Array = [body]
	# underwear: the body's own skin weights, so nothing is naked under the clothes added in stage 3
	var underwear: MeshInstance3D = _take_mesh(base + "underwear.glb")
	var cloth: ShaderMaterial = ShaderMaterial.new()
	cloth.shader = load("res://shaders/human_underwear_fabric.gdshader")
	underwear.material_override = cloth
	HumanRig.attach_skinned(underwear, body, skeleton)
	pieces.append(underwear)
	_lap("underwear")

	# the eyes (generated) and the brows and lashes (generated on the face as the face shapes make it), rigid on the head bone
	# (the meshes depend only on the gender and the face, so avatars with the same face share them; the materials stay per avatar)
	var face_key: String = "%s|%s|%s|%s|%s|%s|%s|%s" % [gender, face_values, state.get("brow_style", "_mf"), state.get("brow_height", 3.0), state.get("brow_thickness", 1.0), state.get("lash_length", 1.0), state.get("lash_curl", 0.6), body.mesh.get_instance_id()]
	var face: Dictionary = _face_meshes.get(face_key, {})
	if face.is_empty():
		var eye_mesh: ArrayMesh = HumanEyes.build_for(gender)
		face["eyes"] = eye_mesh
		face["centres"] = _eye_centres(_baked(eye_mesh, face_values))
		face["body"] = _baked(body.mesh as ArrayMesh, face_values)
		_face_meshes[face_key] = face
	var eyes := MeshInstance3D.new()
	eyes.name = "Eyes"
	eyes.mesh = face["eyes"]
	eyes.material_override = _eye_material(state)
	var eye_centres: PackedVector3Array = face["centres"]
	HumanRig.attach_rigid(eyes, skeleton, HEAD_BONE)
	pieces.append(eyes)
	var face_body: ArrayMesh = face["body"]
	_set_eye_centre(skin, eye_centres)
	for piece: MeshInstance3D in _face_hair(state, gender, face_body, eye_centres, face):
		HumanRig.attach_rigid(piece, skeleton, HEAD_BONE)
		pieces.append(piece)

	_lap("eyes, brows, lashes")
	var outfit: Dictionary = _outfit(state, gender, body, skeleton, underwear)
	_lap("outfit")
	pieces.append_array(outfit["pieces"])
	root.set_meta(&"human_outfit", outfit["name"])
	root.set_meta(&"human_footwear_lift", outfit["lift"])   # (metres the wearer stands above the ground in these shoes: ClothSetup.footwear_lift)

	# the head hair: grown here (the avatar is whole when this returns), or on a worker thread while the avatar is already in use (`hair_async`: it appears a few seconds later)
	var hair_params: Dictionary = _hair_params(state, gender, hair_lod)
	if not hair_params.is_empty():
		var head_rest: Transform3D = skeleton.get_bone_global_rest(skeleton.find_bone(HEAD_BONE))   # (before the shapes move the rest: the hair is grown on the unshaped head)
		var hair_job := HairJob.new()
		hair_job.name = "HairJob"
		hair_job.setup(state, hair_params, face_body, skin, skeleton, head_rest)
		root.add_child(hair_job)
		if hair_async:
			hair_job.start()
		else:
			hair_job.finish_now()

	_lap("head hair")
	# the six body shapes: the skeleton's rest follows them (HumanRig), the meshes show them; the face shapes only on the meshes
	var rig := HumanRig.new()
	if not rig.setup(skeleton, pieces, HumanRig.load_data(entry[1])):
		push_error("HumanAvatar: HumanRig.setup failed")
	var weights: Dictionary = HumanRig.shape_weights(float(state.get("height", 0.0)), float(state.get("weight", 0.0)), float(state.get("muscle", 0.0)))
	for piece: MeshInstance3D in pieces:
		for shape: StringName in weights:
			var index: int = piece.find_blend_shape_by_name(shape)
			if index >= 0:
				piece.set_blend_shape_value(index, float(weights[shape]))
		for key: StringName in face_values:
			var face_index: int = piece.find_blend_shape_by_name(key)
			if face_index >= 0:
				piece.set_blend_shape_value(face_index, float(face_values[key]))
	rig.apply(weights)
	var knees := KneeCorrective.new() # (the volume a deep knee bend loses to the skinning: blend shapes on the legs' meshes, driven by how far each knee is bent)
	knees.name = "KneeCorrective"
	root.add_child(knees)
	knees.setup(skeleton, pieces)
	root.set_meta(META_RIG, rig)
	root.set_meta(&"human_gender", gender)
	_lap("rig + shapes")
	if simulate_cloth and outfit["pieces"].size() > 0 and RenderingServer.get_rendering_device() != null:
		_simulate_cloth(root, skeleton, body, outfit)
		_lap("cloth setup")
	return root


# --- the clothes as cloth ---

# The garments the recipes mark as cloth are given to GPUClothSolvers, as the body lab does it: the solver reads the base vertices of the meshes, so the body
# (a hidden copy, the collider) and those garments are BAKED to the shapes they show now; the skeleton moves them, the solver lets the cloth hang and swing.
# The solvers are children of the avatar's root and start when it enters the tree. The shoes stay skinned.
const SHIRT_TRAVEL := 0.05
const HEM_BAND := 0.2        # (metres above the lowest vertex of the shirt that keep the full travel)
const BODY_TRAVEL_SHARE := 0.4


# The garment's free weight (vertex colour blue) scaled down above the hem band: the hem swings, the sleeves and the chest stay near the skin.
static func _loosen_hem(mesh: ArrayMesh) -> ArrayMesh:
	var arrays: Array = mesh.surface_get_arrays(0)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var colors: PackedColorArray = arrays[Mesh.ARRAY_COLOR]
	if colors.size() != vertices.size() or vertices.is_empty():
		return mesh
	var lowest := INF
	for v: Vector3 in vertices:
		lowest = minf(lowest, v.y)
	for i in vertices.size():
		if vertices[i].y > lowest + HEM_BAND:
			colors[i].b *= BODY_TRAVEL_SHARE
	arrays[Mesh.ARRAY_COLOR] = colors
	var result := ArrayMesh.new()
	result.add_surface_from_arrays(mesh.surface_get_primitive_type(0), arrays, [], {}, mesh.surface_get_format(0) & Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS)
	result.surface_set_material(0, mesh.surface_get_material(0))
	return result


static func _simulate_cloth(root: Node3D, skeleton: Skeleton3D, body: MeshInstance3D, outfit: Dictionary) -> void:
	var garments: Array = outfit["garments"]
	var pieces: Array = outfit["pieces"]
	var simulated: Array = []
	for i: int in garments.size():
		if ClothSetup.is_simulated(garments[i]):
			simulated.append(i)
	if simulated.is_empty():
		return
	var collider := MeshInstance3D.new()
	collider.name = "ClothCollider"
	collider.mesh = _baked_shapes(body)
	collider.skin = body.skin
	collider.visible = false
	skeleton.add_child(collider)
	collider.skeleton = NodePath("..")
	var solvers: Array = []
	for i: int in simulated:
		var piece: MeshInstance3D = pieces[i]
		piece.mesh = _baked_shapes(piece)
		var solver := GPUClothSolver.new()
		solver.name = String(garments[i]["name"]) + "Cloth"
		ClothSetup.configure(solver, garments[i])
		solver.cloth_material = piece.material_override
		if not (garments[i].get("covers", []) as Array).has("forearm"):
			solver.weld_epsilon = 0.01   # (the trousers: their middle seam has vertices a few mm apart and drew a dark line down the back; 1 cm closes it; on the shirt it opened holes in the sleeves)
		if (garments[i].get("covers", []) as Array).has("forearm"):
			# the shirt: free 4-8 cm from the skinned shape the sleeve lagged and the swinging arm showed through it, but 2 cm made the hem stiff: the travel is 5 cm and
			# only the hem's band keeps the whole of it (the rest of the shirt has half of it and follows the skin a little)
			solver.max_travel_distance = SHIRT_TRAVEL
			piece.mesh = _loosen_hem(piece.mesh as ArrayMesh)
		solver.use_final_pose = true   # (the pose after the foot IK: read from outside the modifiers the cloth followed the leg's pose before the IK moved it)
		piece.material_override = null   # (the solver puts its own copy on the surface; an instance override would win over it and show the skinned mesh)
		solver.target_mesh = NodePath("../" + String(root.get_path_to(piece)))
		solver.skeleton = NodePath("../" + String(root.get_path_to(skeleton)))
		solver.body_mesh = NodePath("../" + String(root.get_path_to(collider)))
		solvers.append(solver)
	ClothSetup.connect_peers(solvers)
	for solver: GPUClothSolver in solvers:
		root.add_child(solver)
	root.set_meta(&"human_cloth_solvers", solvers)


# The mesh as it is drawn now: its blend shapes added into the base vertices, no shapes left (the cloth solver reads only the base vertices).
static func _baked_shapes(target: MeshInstance3D) -> ArrayMesh:
	var source: ArrayMesh = target.mesh as ArrayMesh
	var baked := ArrayMesh.new()
	var relative: bool = source.blend_shape_mode == Mesh.BLEND_SHAPE_MODE_RELATIVE
	for surface: int in source.get_surface_count():
		var arrays: Array = source.surface_get_arrays(surface)
		var shapes: Array = source.surface_get_blend_shape_arrays(surface)
		var base: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var vertices: PackedVector3Array = base.duplicate()
		for shape: int in source.get_blend_shape_count():
			var amount: float = target.get_blend_shape_value(shape)
			if absf(amount) < 0.00001:
				continue
			var moved: PackedVector3Array = (shapes[shape] as Array)[Mesh.ARRAY_VERTEX]
			for v: int in vertices.size():
				vertices[v] += (moved[v] if relative else moved[v] - base[v]) * amount
		arrays[Mesh.ARRAY_VERTEX] = vertices
		var flags: int = source.surface_get_format(surface) & Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS
		baked.add_surface_from_arrays(source.surface_get_primitive_type(surface), arrays, [], {}, flags)
		baked.surface_set_material(surface, source.surface_get_material(surface))
	return baked


# --- the skin ---

static func _skin_material(state: Dictionary) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = load("res://shaders/human_skin.gdshader")
	var values: Dictionary = state.get("skin_values", {}) if state.get("skin_values") is Dictionary else {}
	for key: StringName in values:
		material.set_shader_parameter(key, values[key])
	material.set_shader_parameter(&"skin_color", _skin_colour(values))
	var skin_file: String = str(state.get("skin_file", ""))
	if skin_file != "":
		var texture := load("res://assets/models/humans/skins/%s.jpg" % skin_file) as Texture2D
		if texture != null:
			material.set_shader_parameter(&"skin_tex", texture)
			material.set_shader_parameter(&"has_skin_tex", true)
			var normal_path := "res://assets/models/humans/skins/%s_n.png" % skin_file
			var spec_path := "res://assets/models/humans/skins/%s_s.jpg" % skin_file
			if ResourceLoader.exists(normal_path):
				material.set_shader_parameter(&"skin_normal", load(normal_path) as Texture2D)
				material.set_shader_parameter(&"has_skin_normal", true)
			if ResourceLoader.exists(spec_path):
				material.set_shader_parameter(&"skin_spec", load(spec_path) as Texture2D)
				material.set_shader_parameter(&"has_skin_spec", true)
	return material


# The flat skin colour from the tone (along the Monk scale) and the undertone: the editor's own mapping (human_body_lab.gd _apply_skin_tone).
static func _skin_colour(values: Dictionary) -> Color:
	var tone: float = clampf(float(values.get(&"skin_tone", 0.45)), 0.0, 1.0) * float(SKIN_TONES.size() - 1)
	var i: int = mini(int(tone), SKIN_TONES.size() - 2)
	var c: Color = (SKIN_TONES[i] as Color).lerp(SKIN_TONES[i + 1], tone - float(i))
	var f: float = tone / float(SKIN_TONES.size() - 1)
	c = Color(c.r * (1.03 + 0.14 * f), c.g * (0.90 - 0.02 * f), c.b * (0.84 - 0.10 * f)) * lerpf(0.88, 1.0, f)
	var under: float = clampf(float(values.get(&"undertone", 0.0)), -1.0, 1.0)
	if under < 0.0:
		c = Color(c.r * (1.0 - 0.03 * under), c.g * (1.0 + 0.05 * under), c.b * (1.0 - 0.02 * under))
	else:
		c = Color(c.r * (1.0 - 0.03 * under), c.g * (1.0 + 0.03 * under), c.b * (1.0 - 0.08 * under))
	return c


# The skin's face zones (nose tip, top of the head, chin, mouth line): worked out from the body mesh. The editor's own computation (human_body_lab.gd
# _compute_face_frame). The zones that need the joints (knees, elbows, knuckles, nails) are left off here: the skin shader reads the skinned position, so a
# rest-pose joint zone would slide off the joint as soon as the character walks.
static func _apply_face_frame(material: ShaderMaterial, mesh: Mesh) -> void:
	if mesh == null or mesh.get_surface_count() == 0:
		return
	var vertices: PackedVector3Array = mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var top: float = -INF
	for p: Vector3 in vertices:
		top = maxf(top, p.y)
	var nose := Vector3(0.0, 0.0, -INF)
	for p: Vector3 in vertices:
		if p.y > top - 0.25 and absf(p.x) < 0.006 and p.z > nose.z:
			nose = p
	if is_inf(nose.z):
		material.set_shader_parameter(&"has_face", false)
		return
	var chin_y: float = nose.y
	for p: Vector3 in vertices:
		if absf(p.x) < 0.006 and p.y > top - 0.27 and p.z > nose.z - 0.045:
			chin_y = minf(chin_y, p.y)
	material.set_shader_parameter(&"face_nose", nose)
	var front_z: Dictionary = {}
	for p: Vector3 in vertices:
		if absf(p.x) < 0.004 and p.y < nose.y - 0.015 and p.y > nose.y - 0.05:
			var step: int = int(round((nose.y - p.y) * 1000.0))
			front_z[step] = maxf(float(front_z.get(step, -INF)), p.z)
	var upper_step: int = -1
	for step: int in range(18, 36):
		if front_z.has(step) and (upper_step < 0 or float(front_z[step]) > float(front_z[upper_step])):
			upper_step = step
	var mouth_step: int = -1
	if upper_step >= 0:
		var best: float = INF
		for step: int in range(upper_step + 1, 50):
			if not front_z.has(step):
				continue
			var z: float = front_z[step]
			var around: float = maxf(float(front_z.get(step - 1, z)), float(front_z.get(step + 1, z)))
			if z < around - 0.004:
				continue
			if z < best:
				best = z
				mouth_step = step
			elif z > best + 0.0005:
				break
	material.set_shader_parameter(&"has_mouth", mouth_step >= 0)
	if mouth_step >= 0:
		material.set_shader_parameter(&"mouth_y", nose.y - float(mouth_step) * 0.001)
	material.set_shader_parameter(&"face_top", top)
	material.set_shader_parameter(&"face_chin", chin_y)
	material.set_shader_parameter(&"has_face", true)


static func _set_eye_centre(material: ShaderMaterial, eyes: PackedVector3Array) -> void:
	if eyes.size() >= 2:
		material.set_shader_parameter(&"face_eye", eyes[0])
		material.set_shader_parameter(&"has_eye", true)


# --- the eyes, brows and lashes ---

static func _eye_material(state: Dictionary) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = load("res://shaders/human_eye.gdshader")
	var iris: Color = state["eye_color"] if state.get("eye_color") is Color else Color(0.32, 0.2, 0.1)
	var other: Color = state["eye_color_other"] if state.get("eye_color_other") is Color else iris
	material.set_shader_parameter(&"iris_color", iris)
	material.set_shader_parameter(&"iris_color_other", other)
	material.set_shader_parameter(&"different_eyes", bool(state.get("different_eyes", false)))
	material.set_shader_parameter(&"iris_radius_deg", float(state.get("iris_deg", 26.0)))
	material.set_shader_parameter(&"pupil_size", float(state.get("pupil", 0.38)))
	material.set_shader_parameter(&"sclera_tint", float(state.get("sclera_tint", 0.0)))
	material.set_shader_parameter(&"vein_amount", float(state.get("veins", 0.25)))
	return material


static func _eye_centres(eyes: ArrayMesh) -> PackedVector3Array:
	var plus := Vector3.ZERO
	var minus := Vector3.ZERO
	var n_plus := 0
	var n_minus := 0
	for p: Vector3 in eyes.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]:
		if p.x > 0.0:
			plus += p
			n_plus += 1
		else:
			minus += p
			n_minus += 1
	if n_plus == 0 or n_minus == 0:
		return PackedVector3Array()
	return PackedVector3Array([plus / float(n_plus), minus / float(n_minus)])


# the mesh with the face shapes applied (HumanHair.bake_shapes), or the mesh itself when there are none
static func _baked(mesh: ArrayMesh, face_values: Dictionary) -> ArrayMesh:
	var names := PackedStringArray()
	var values := PackedFloat32Array()
	for key: StringName in face_values:
		if absf(float(face_values[key])) > 0.0001:
			names.append(String(key))
			values.append(float(face_values[key]))
	if names.is_empty():
		return mesh
	return HumanHair.bake_shapes(mesh, names, values)


static func _face_hair(state: Dictionary, gender: String, face_body: ArrayMesh, eyes: PackedVector3Array, face: Dictionary) -> Array:
	var pieces: Array = []
	if eyes.size() < 2:
		return pieces
	var hair_shader: Shader = load("res://shaders/human_face_hair.gdshader")
	var colour: Color = state["brow_color"] if state.get("brow_color") is Color else Color(0.1, 0.07, 0.05)
	var grey: float = float(state.get("brow_grey", 0.0))
	var body_data: HumanHairBody = null # (made when a mesh is not shared yet)
	var thickness: float = float(state.get("brow_thickness", 1.0))
	var brow_params: Dictionary = HumanBrows.default_params_for(gender)
	brow_params["eyes"] = eyes
	brow_params["style"] = BROW_STYLES.get(str(state.get("brow_style", "_mf")), "thick_arched")
	brow_params["height"] = float(state.get("brow_height", 3.0))
	brow_params["thickness"] = thickness
	if not face.has("Brows"):
		body_data = HumanHair.prepare(face_body) if body_data == null else body_data
		var brows: Dictionary = HumanBrows.build_arrays(body_data, brow_params)
		face["Brows"] = HumanHair.make_mesh(brows) if brows.has("arrays") else null
	if face["Brows"] != null:
		var material := ShaderMaterial.new()
		material.shader = hair_shader
		material.set_shader_parameter(&"hair_color", colour)
		material.set_shader_parameter(&"grey", grey)
		material.set_shader_parameter(&"brow_density", float(state.get("brow_density", 0.8)))
		var piece := MeshInstance3D.new()
		piece.name = "Brows"
		piece.mesh = face["Brows"]
		piece.material_override = material
		pieces.append(piece)
	if not face.has("Lashes"):
		face["Lashes"] = null
		var rows: Dictionary = _lash_rows(gender)
		if not rows.is_empty():
			body_data = HumanHair.prepare(face_body) if body_data == null else body_data
			var lashes: Dictionary = HumanBrows.build_lashes(body_data, {"eyes": eyes, "rows_plus": rows["plus"], "rows_minus": rows["minus"],
					"length": float(state.get("lash_length", 1.0)), "curl": float(state.get("lash_curl", 0.6)), "thickness": thickness, "seed": 1})
			if lashes.has("arrays"):
				face["Lashes"] = HumanHair.make_mesh(lashes)
	if face["Lashes"] != null:
		var lash_material := ShaderMaterial.new()
		lash_material.shader = hair_shader
		lash_material.set_shader_parameter(&"is_lash", true)
		lash_material.set_shader_parameter(&"hair_color", colour)
		lash_material.set_shader_parameter(&"grey", grey)
		var lash_piece := MeshInstance3D.new()
		lash_piece.name = "Lashes"
		lash_piece.mesh = face["Lashes"]
		lash_piece.material_override = lash_material
		pieces.append(lash_piece)
	return pieces


# The lid-rim rows (assets/models/humans/<gender>_lash_rows.json) tied to the NEUTRAL body's vertices, and their mirror for the other eye.
static func _lash_rows(gender: String) -> Dictionary:
	var file := FileAccess.open("res://assets/models/humans/%s_lash_rows.json" % gender.to_lower(), FileAccess.READ)
	if file == null:
		return {}
	var data: Dictionary = JSON.parse_string(file.get_as_text())
	var scene: Node = (load(BODIES[gender][0]) as PackedScene).instantiate()
	var neutral_mesh: ArrayMesh = (scene.find_children("*", "MeshInstance3D", true, false)[0] as MeshInstance3D).mesh as ArrayMesh
	var neutral: HumanHairBody = HumanHair.prepare(neutral_mesh)
	scene.free()
	var plus: Array = []
	var minus: Array = []
	for row: Array in data["rows"]:
		var points := PackedVector3Array()
		var mirrored := PackedVector3Array()
		for p: Array in row:
			points.append(Vector3(p[0], p[1], p[2]))
			mirrored.append(Vector3(-float(p[0]), p[1], p[2]))
		plus.append(HumanBrows.bind_points(neutral, points))
		minus.append(HumanBrows.bind_points(neutral, mirrored))
	return {"plus": plus, "minus": minus}


# The mesh instance of a glb, taken out of its scene (an accessory's glb carries a copy of the skeleton we do not want).
static func _take_mesh(path: String) -> MeshInstance3D:
	var scene: Node = (load(path) as PackedScene).instantiate()
	var found: MeshInstance3D = scene.find_children("*", "MeshInstance3D", true, false)[0] as MeshInstance3D
	found.get_parent().remove_child(found)
	scene.free()
	return found


# --- the head hair and the beard ---

# One HumanHair build (the head hair and the beard together) from the saved style: the editor's own parameters (human_body_lab.gd _rebuild_hair_now) at the
# game's level of detail, with the hair shader's saved colours. Returns null for a character saved without a hair style (bald). Also gives the skin shader the
# scalp's weights (the skin darkens to the hair root colour under the hair) and the lips.
static func _hair_params(state: Dictionary, gender: String, hair_lod: int) -> Dictionary:
	if build_without_head_hair:
		return {}
	if not (state.get("hair_style") is Dictionary):
		return {}
	var lod: int = clampi(hair_lod, 0, HAIR_LODS.size() - 1)
	var lod_row: Array = HAIR_LODS[lod]
	var params: Dictionary = HumanHair.default_params()
	params["beard_length"] = 0.0
	params["extras"] = 0.0
	params["locks"] = 4200
	for key: StringName in state["hair_style"]:
		params[key] = (state["hair_style"] as Dictionary)[key]
	if state.get("hair_zones") is Dictionary and not (state["hair_zones"] as Dictionary).is_empty():
		params["zones"] = (state["hair_zones"] as Dictionary).duplicate(true)
	params["eye_drop"] = HumanHair.default_params_for(gender)["eye_drop"]
	var wet: float = float(state.get("wet", 0.0))
	params["wet"] = wet
	var scalp_layer: float = float(state.get("scalp_layer", 1.0))
	if lod > 0:
		var cap: int = int(lod_row[1])
		var own: int = int(params.get(&"points", 0))
		params[&"points"] = cap if own < 3 else mini(own, cap)
		params[&"strand_width"] = float(params.get(&"strand_width", 0.0004)) * float(lod_row[2])
		params[&"lock_share"] = pow(float(lod_row[0]), 0.4)
		if not bool(lod_row[3]):
			params[&"beard"] = 0.0
		params[&"wisps"] = float(params.get(&"wisps", 0.0)) * float(lod_row[4])
		scalp_layer = maxf(scalp_layer, 1.0)
	params[&"beard"] = 1.0 if float(params.get(&"beard_length", 0.0)) > 0.00005 else 0.0
	if gender == "Female":
		params[&"beard"] = 0.0
	if lod > 0 and not bool(lod_row[3]):
		params[&"beard"] = 0.0
	# hairs per lock: the editor learns it by rebuilding until the count meets the target; here the first estimate (real hairs = locks x share x strands x about 0.58)
	var target: int = int(state.get("target_hairs", DEFAULT_TARGET_HAIRS))
	if int(params.get(&"strands", 0)) > 8:
		var locks: float = float(params.get(&"locks", 4200)) * float(params.get(&"lock_share", 1.0))
		params[&"strands"] = clampi(int(round(float(target) * float(lod_row[0]) / (maxf(locks, 1.0) * 0.58))), 3, 96)
	params["scalp_layer_used"] = scalp_layer   # (not a hair parameter: carried to the material)
	return params


# The hair's node: its mesh and material, from the grown arrays.
static func _hair_piece(state: Dictionary, params: Dictionary, mesh: ArrayMesh, skin: ShaderMaterial) -> MeshInstance3D:
	var scalp_layer: float = float(params.get("scalp_layer_used", 1.0))
	var wet: float = float(state.get("wet", 0.0))
	var material := ShaderMaterial.new()
	material.shader = load("res://shaders/human_hair.gdshader")
	var colour: Color = state["hair_color"] if state.get("hair_color") is Color else Color(0.15, 0.09, 0.05)
	material.set_shader_parameter(&"hair_color", colour)
	material.set_shader_parameter(&"scalp_layer", scalp_layer)
	material.set_shader_parameter(&"density", float(state.get("hair_density", 1.0)))
	if state.get("tip_color") is Color:
		material.set_shader_parameter(&"tip_color", state["tip_color"])
	material.set_shader_parameter(&"tip_mix", float(state.get("tip_mix", 0.0)))
	if state.has("shine"):
		material.set_shader_parameter(&"shine", float(state["shine"]))
	material.set_shader_parameter(&"wet", wet)
	material.set_shader_parameter(&"hair_grey", float(state.get("hair_grey", 0.0)))
	if float(state.get("beard_grey", 0.0)) > 0.0:
		material.set_shader_parameter(&"beard_grey", float(state["beard_grey"]))
	if float(state.get("beard_ginger", 0.0)) > 0.0:
		material.set_shader_parameter(&"beard_ginger", float(state["beard_ginger"]))
	material.set_shader_parameter(&"single_hairs", int(params.get(&"strands", 0)) > 0)
	var piece := MeshInstance3D.new()
	piece.name = "Hair"
	piece.mesh = mesh
	piece.material_override = material
	piece.visibility_range_end = HAIR_VISIBLE_RANGE   # (hair by distance: beyond this the head is bare; the skin already darkens under the hair, so a far head reads right)
	piece.visibility_range_end_margin = 4.0
	piece.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_DISABLED
	piece.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF   # (measured: the strands in the sun's shadow maps were ~40% of the hair's GPU cost)
	_upload_scalp(skin, mesh, colour)
	return piece


# The skin shader darkens the scalp (where the hair grows) to the colour of the hair roots: the weights come with the hair mesh (the editor's _upload_scalp).
static func _upload_scalp(skin: ShaderMaterial, built: ArrayMesh, colour: Color) -> void:
	if not built.has_meta(&"hair_scalp_weight"):
		return
	var weights: PackedFloat32Array = built.get_meta(&"hair_scalp_weight")
	var width: int = 1024
	var height: int = int(ceil(float(weights.size()) / float(width)))
	var padded := PackedFloat32Array()
	padded.resize(width * height)
	for i in weights.size():
		padded[i] = weights[i]
	var image := Image.create_from_data(width, height, false, Image.FORMAT_RF, padded.to_byte_array())
	skin.set_shader_parameter(&"scalp_tex", ImageTexture.create_from_image(image))
	skin.set_shader_parameter(&"scalp_width", width)
	if built.has_meta(&"hair_mouth"):
		var mouth: Vector3 = built.get_meta(&"hair_mouth")
		skin.set_shader_parameter(&"lip_info", mouth)
		skin.set_shader_parameter(&"has_lips", mouth != Vector3.ZERO)
	skin.set_shader_parameter(&"has_scalp", true)
	skin.set_shader_parameter(&"scalp_color", colour * 0.55)


# The rigged body's mesh (its skin: bones and weights, the six body shapes) with the body glb's other blend shapes (the face shapes). The two glbs have the same
# vertices but NOT in the same order (and not in the same space), so each shape is carried over by matching a vertex to the body glb's vertex at the same place
# in the base shape (to 0.1 mm); the shape's move there is added to the rigged vertex.
static func _with_face_shapes(rigged: ArrayMesh, body_path: String) -> ArrayMesh:
	var scene: Node = (load(body_path) as PackedScene).instantiate()
	var full: ArrayMesh = (scene.find_children("*", "MeshInstance3D", true, false)[0] as MeshInstance3D).mesh as ArrayMesh
	var arrays: Array = rigged.surface_get_arrays(0)
	var positions: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var full_positions: PackedVector3Array = full.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	# the rigged mesh's vertices and the body glb's may sit in different frames (the skeleton's armature): find the offset that lines them up (their centres)
	var offset: Vector3 = _centre(positions) - _centre(full_positions)
	var lookup: Dictionary = {}
	for i in full_positions.size():
		var key := Vector3i((full_positions[i] + offset) * 10000.0)
		if not lookup.has(key):
			lookup[key] = i
	var map := PackedInt32Array()
	map.resize(positions.size())
	var missed: int = 0
	for i in positions.size():
		var key := Vector3i(positions[i] * 10000.0)
		var found: int = int(lookup.get(key, -1))
		if found < 0:
			found = _nearest(lookup, key)
		if found < 0:
			missed += 1
			found = 0
		map[i] = found
	if missed > positions.size() / 50:
		push_error("HumanAvatar: only %d of %d body vertices matched the body glb; the face shapes are left out" % [positions.size() - missed, positions.size()])
		scene.free()
		return rigged
	var full_blend: Array = full.surface_get_blend_shape_arrays(0)
	var full_base: PackedVector3Array = full_positions
	var rigged_blend: Array = rigged.surface_get_blend_shape_arrays(0)
	var result := ArrayMesh.new()
	var blend_arrays: Array = []
	var have: Dictionary = {}
	for i in rigged.get_blend_shape_count():
		result.add_blend_shape(rigged.get_blend_shape_name(i))
		have[rigged.get_blend_shape_name(i)] = true
		blend_arrays.append(rigged_blend[i])
	for i in full.get_blend_shape_count():
		var shape_name: StringName = full.get_blend_shape_name(i)
		if have.has(shape_name):
			continue
		var shape_positions: PackedVector3Array = (full_blend[i] as Array)[Mesh.ARRAY_VERTEX]
		var moved := PackedVector3Array()
		moved.resize(positions.size())
		for k in positions.size():
			var m: int = map[k]
			moved[k] = positions[k] + (shape_positions[m] - full_base[m])
		var shape: Array = []
		shape.resize(Mesh.ARRAY_MAX)
		shape[Mesh.ARRAY_VERTEX] = moved
		shape[Mesh.ARRAY_NORMAL] = arrays[Mesh.ARRAY_NORMAL]
		blend_arrays.append(shape)
		result.add_blend_shape(shape_name)
	result.blend_shape_mode = rigged.blend_shape_mode
	var weights_per_vertex: int = (arrays[Mesh.ARRAY_WEIGHTS] as PackedFloat32Array).size() / positions.size()
	result.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, blend_arrays, {}, Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS if weights_per_vertex == 8 else 0)
	scene.free()
	return result


static func _centre(points: PackedVector3Array) -> Vector3:
	var low := Vector3(INF, INF, INF)
	var high := Vector3(-INF, -INF, -INF)
	for p: Vector3 in points:
		low = low.min(p)
		high = high.max(p)
	return (low + high) * 0.5


# the vertex in the cell next to `key` (the rounding to 0.1 mm can land a vertex in a neighbouring cell), or -1
static func _nearest(lookup: Dictionary, key: Vector3i) -> int:
	for dx in [-1, 0, 1]:
		for dy in [-1, 0, 1]:
			for dz in [-1, 0, 1]:
				var neighbour: Variant = lookup.get(key + Vector3i(dx, dy, dz), null)
				if neighbour != null:
					return int(neighbour)
	return -1


# --- the outfit ---

# The saved outfit's garments skinned with the body's weights (as the underwear), the way the rig lab wears them (the cloth simulation is the labs'; the game wears
# them skinned): {"name", "pieces", "lift"}. An unknown or unbuilt outfit leaves the underwear.
static func _outfit(state: Dictionary, gender: String, body: MeshInstance3D, skeleton: Skeleton3D, underwear: MeshInstance3D) -> Dictionary:
	var result: Dictionary = {"name": "underwear", "pieces": [], "lift": 0.0, "garments": []}
	var wanted: String = str(state.get("clothes", "")).to_lower().replace(" ", "_")
	if wanted == "" or wanted == "underwear" or not wanted in ClothSetup.outfit_names():
		return result
	var outfit: Dictionary = ClothSetup.load_outfit(wanted)
	var base: String = "res://assets/models/humans/%s_" % gender.to_lower()
	for garment: Dictionary in outfit.get("garments", []):
		if not ResourceLoader.exists(base + "%s_%s.glb" % [outfit["name"], garment["name"]]):
			push_warning("HumanAvatar: %s%s_%s.glb is not built (tools/blender/build_outfit.py): the underwear instead" % [base, outfit["name"], garment["name"]])
			return result
	if (outfit.get("garments", []) as Array).is_empty():
		return result
	var flaws: Dictionary = state.get("cloth_flaws", {}) if state.get("cloth_flaws") is Dictionary else {}
	var materials: Dictionary = ClothSetup.materials()
	var pieces: Array = []
	var cloth_materials: Array = []
	for garment: Dictionary in outfit["garments"]:
		var cloth := ShaderMaterial.new()
		cloth.shader = load(ClothSetup.shader_path(garment))
		var look: Dictionary = materials.get(String(garment.get("material", "linen")), {}).get("look", {})
		for key: String in look:
			cloth.set_shader_parameter(StringName(key), float(look[key]))
		var colour: Array = (outfit.get("colours", {}) as Dictionary).get(garment["name"], {}).get(gender.to_lower(), [0.6, 0.55, 0.45])
		cloth.set_shader_parameter(&"cloth_color", Color(float(colour[0]), float(colour[1]), float(colour[2])))
		cloth.set_shader_parameter(&"imperfection", float(flaws.get("imperfection", 0.3)))
		var piece: MeshInstance3D = _take_mesh(base + "%s_%s.glb" % [outfit["name"], garment["name"]])
		piece.material_override = cloth
		HumanRig.attach_skinned(piece, body, skeleton)
		pieces.append(piece)
		cloth_materials.append(cloth)
	underwear.visible = false
	ClothSetup.apply_covered(outfit["garments"], pieces, cloth_materials)
	result["name"] = outfit["name"]
	result["pieces"] = pieces
	result["lift"] = ClothSetup.footwear_lift(outfit["garments"])
	result["garments"] = outfit["garments"]
	return result


## Grows the head hair and puts it on the head bone (a BoneAttachment3D: the hair is rigid on the head, so it needs no skin of its own, and skinning a mesh this big cost
## four seconds). `start()` grows it on a worker thread and attaches it when it is ready (a few seconds later, in the main thread's _process); `finish_now()` does it all here.
class HairJob extends Node:
	var _state: Dictionary
	var _params: Dictionary
	var _body: HumanHairBody
	var _skin: ShaderMaterial
	var _skeleton: Skeleton3D
	var _head_rest: Transform3D
	var _task := -1
	var _built: Dictionary = {}

	func setup(state: Dictionary, params: Dictionary, face_body: ArrayMesh, skin: ShaderMaterial, skeleton: Skeleton3D, head_rest: Transform3D) -> void:
		_state = state
		_params = params
		_skin = skin
		_skeleton = skeleton
		_head_rest = head_rest
		_body = HumanHair.prepare(face_body)   # (main thread: it reads the mesh)
		set_process(false)

	func start() -> void:
		_task = WorkerThreadPool.add_task(_grow, false, "head hair")
		set_process(true)

	func _grow() -> void:
		_built = HumanHair.build_arrays(_body, _params)

	func _process(_delta: float) -> void:
		if _task >= 0 and WorkerThreadPool.is_task_completed(_task):
			WorkerThreadPool.wait_for_task_completion(_task)
			_task = -1
			_attach()
			queue_free()

	func finish_now() -> void:
		_grow()
		_attach()
		queue_free()

	func _attach() -> void:
		var mesh: ArrayMesh = HumanHair.make_mesh(_built)
		_built = {}
		if mesh == null or not is_instance_valid(_skeleton):
			return
		var piece: MeshInstance3D = HumanAvatar._hair_piece(_state, _params, mesh, _skin)
		var attachment := BoneAttachment3D.new()
		attachment.name = "HairAttachment"
		attachment.bone_name = HumanAvatar.HEAD_BONE
		_skeleton.add_child(attachment)
		piece.transform = _head_rest.affine_inverse()   # (the hair's vertices are in the skeleton's space as it was grown; the bone brings them along)
		attachment.add_child(piece)
		HumanAvatar._lap("hair attached")

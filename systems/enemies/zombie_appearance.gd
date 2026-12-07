class_name ZombieAppearance
extends RefCounted
## Zombies are people: a generated human (HumanAvatar, the same parametric body the player can be)
## with the undead skin
## (grey-green pallor, bruises, dead patches, sunken eyes, blood: the `decay` and `gore` skin
## parameters), the peasant outfit
## worn through (stained and ragged), and the Universal Animation Library's zombie clips retargeted
## onto its skeleton.
## A few variants are built once and copied for every zombie (a horde costs a copy, not a body
## generation).

const UAL1 := "res://assets/models/universal_animation_library/UAL1_Standard.glb"
const UAL2 := "res://assets/models/universal_animation_library_2/UAL2_Standard.glb"
const BONE_PREFIX := "mixamorig_"
## logical clip -> [source glb, clip in it, loops]
const CLIPS: Dictionary = {
	&"idle": [UAL2, &"Zombie_Idle", true],
	&"walk": [UAL2, &"Zombie_Walk_Fwd", true],
	&"run": [UAL1, &"Jog_Fwd", true],
	&"sprint": [UAL1, &"Sprint", true],
	&"hit": [UAL2, &"Hit_Knockback", false],
	&"hit_head": [UAL1, &"Hit_Head", false],
	&"death": [UAL1, &"Death01", false],
	&"attack_scratch": [UAL2, &"Zombie_Scratch", false],
	&"attack_punch": [UAL1, &"Punch_Cross", false],
	&"attack_hook": [UAL2, &"Melee_Hook", false],
	&"attack_throw": [UAL2, &"OverhandThrow", false],
}
const VARIANTS := 3
## Hair for the dead (copied from the character editor's presets): matted, dirty and greying, at the
## game's cheapest level of detail.
const HAIR_MALE: Dictionary = {
	"Messy crop":
	{
		&"side_trim": 0.6,
		&"length": 0.07,
		&"volume": 1.3,
		&"curl": 0.15,
		&"fringe": 0.8,
		&"sweep": 0.0,
		&"hug": 0.2,
		&"gravity": 0.7,
		&"parting": 0.2,
		&"quiff": 0.2,
		&"swept": 0.0,
		&"strands": 40,
		&"points": 6
	},
	"Bedhead":
	{
		&"side_trim": 0.3,
		&"length": 0.11,
		&"volume": 1.7,
		&"curl": 0.3,
		&"fringe": 0.4,
		&"sweep": 0.0,
		&"hug": 0.0,
		&"gravity": 0.3,
		&"parting": 0.1,
		&"quiff": 0.3,
		&"swept": 0.0,
		&"strands": 40,
		&"points": 6
	},
	"Short":
	{
		&"side_trim": 0.55,
		&"length": 0.07,
		&"volume": 1.0,
		&"curl": 0.0,
		&"fringe": 0.35,
		&"sweep": 0.0,
		&"hug": 0.7,
		&"gravity": 0.7,
		&"parting": 0.2,
		&"strands": 40,
		&"points": 6
	},
	"Spiky":
	{
		&"side_trim": 0.6,
		&"length": 0.07,
		&"volume": 1.6,
		&"curl": 0.0,
		&"fringe": 0.1,
		&"sweep": 0.0,
		&"hug": 0.0,
		&"gravity": 0.05,
		&"parting": 0.0,
		&"quiff": 0.0,
		&"swept": 0.0,
		&"spike": 0.75,
		&"strands": 40,
		&"points": 7
	},
}
const HAIR_FEMALE: Dictionary = {
	"Long waves":
	{
		&"side_trim": 0.0,
		&"length": 0.3,
		&"volume": 1.1,
		&"curl": 0.18,
		&"fringe": 0.0,
		&"sweep": 0.3,
		&"hug": 0.0,
		&"gravity": 1.0,
		&"parting": 0.5,
		&"quiff": 0.5,
		&"swept": 1.0,
		&"strands": 36,
		&"points": 12
	},
	"Shaggy":
	{
		&"side_trim": 0.2,
		&"length": 0.12,
		&"volume": 1.7,
		&"curl": 0.6,
		&"fringe": 0.25,
		&"sweep": 0.0,
		&"hug": 0.0,
		&"gravity": 0.55,
		&"parting": 0.2,
		&"quiff": 0.1,
		&"swept": 0.2,
		&"strands": 32,
		&"points": 10
	},
	"Bob":
	{
		&"side_trim": 0.0,
		&"length": 0.17,
		&"volume": 1.0,
		&"curl": 0.0,
		&"fringe": 0.0,
		&"sweep": 0.0,
		&"hug": 0.0,
		&"gravity": 1.0,
		&"parting": 0.3,
		&"strands": 40,
		&"points": 7,
		&"swept": 0.6,
		&"quiff": 0.5
	},
	"Mop top":
	{
		&"side_trim": 0.2,
		&"length": 0.14,
		&"volume": 1.3,
		&"curl": 0.1,
		&"fringe": 0.9,
		&"sweep": 0.0,
		&"hug": 0.0,
		&"gravity": 0.9,
		&"parting": 0.0,
		&"quiff": 0.0,
		&"swept": 0.0,
		&"strands": 40,
		&"points": 7
	},
}
const OUTFITS: Array[String] = ["peasant", "villager", "wayfarer"]

static var _built: Array[Node3D] = []
static var _made: Array[Node3D] = []
static var _task_id := -1
static var _made_mutex := Mutex.new()


## A fresh zombie body (a copy of one of the variants). The clips are in its AnimationPlayer's
## "zombie" library.
static func create(seed_value: int = 0) -> Node3D:
	if _built.is_empty():
		for i in VARIANTS:
			_built.append(build_variant(1000 + i * 37))
	return _built[absi(seed_value) % _built.size()].duplicate() as Node3D


## Starts making the variants on a worker thread (about 2 s each): zombies are only offered once
## `ready()`. Nodes made off the tree are fine; they are
## adopted by the main thread when the thread is done.
static func prewarm_async() -> void:
	if _task_id != -1 or not _built.is_empty():
		return
	_task_id = WorkerThreadPool.add_task(_build_all_variants, false, "zombie bodies")


static func _build_all_variants() -> void:
	var made: Array[Node3D] = []
	for i in VARIANTS:
		made.append(build_variant(1000 + i * 37))
	_made_mutex.lock()
	_made = made
	_made_mutex.unlock()


## True once the variants exist (adopts them from the worker thread when it has finished).
static func ready() -> bool:
	if not _built.is_empty():
		return true
	if _task_id == -1 or not WorkerThreadPool.is_task_completed(_task_id):
		return false
	WorkerThreadPool.wait_for_task_completion(_task_id)
	_made_mutex.lock()
	_built = _made.duplicate()
	_made_mutex.unlock()
	_task_id = -1
	return not _built.is_empty()


## Builds all the variants now, on this thread (the tests do).
static func prewarm() -> void:
	if _built.is_empty():
		for i in VARIANTS:
			_built.append(build_variant(1000 + i * 37))


static func clip_map() -> Dictionary:
	var map: Dictionary = {}
	for logical: StringName in CLIPS:
		map[logical] = StringName("zombie/" + String(logical))
	return map


static func build_variant(seed_value: int) -> Node3D:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var gender: String = "Male" if rng.randf() < 0.6 else "Female"
	var state: Dictionary = {
		"gender": gender,
		"height": clampf(rng.randfn(0.0, 0.35), -1.0, 1.0),
		"weight": clampf(rng.randfn(-0.25, 0.35), -1.0, 1.0),
		"muscle": clampf(rng.randfn(-0.2, 0.3), -1.0, 1.0),
		"face_values": {},
		"skin_values":
		{
			&"skin_tone": rng.randf_range(0.1, 0.6),
			&"undertone": rng.randf_range(-0.3, 0.2),
			&"age": rng.randf_range(0.4, 0.9),
			&"redness": 0.05,
			&"veins": 1.0,
			&"eye_shadow": 1.0,
			&"spots": 0.8,
			&"tone_variation": 0.25
		},
		"skin_file": "",
		"clothes": OUTFITS[(maxi(seed_value - 1000, 0) / 37) % OUTFITS.size()],
		"hair_style": _hair_for(gender, rng),
		"hair_color": Color(0.16, 0.12, 0.09).lerp(Color(0.32, 0.3, 0.27), rng.randf()),
		"hair_grey": rng.randf_range(0.2, 0.85),
		"hair_zones": {},
		"beard_grey": 0.5,
		"beard_ginger": 0.0,
		"cloth_flaws":
		{
			"seed": float(rng.randi() % 10000),
			"imperfection": rng.randf_range(0.8, 1.0),
			"wear": rng.randf_range(0.8, 1.0)
		},
	}
	var avatar: Node3D = HumanAvatar.build(state, 3, false, false)
	if avatar == null:
		return null
	_make_undead(avatar, rng)
	_attach_clips(avatar)
	return avatar


static func _hair_for(gender: String, rng: RandomNumberGenerator) -> Dictionary:
	var presets: Dictionary = HAIR_MALE if gender == "Male" else HAIR_FEMALE
	var names: Array = presets.keys()
	return (presets[names[rng.randi() % names.size()]] as Dictionary).duplicate()


## The skin material turned undead: pallor, bruises, dead patches, blood, a different pattern for
## each body.
static func _make_undead(avatar: Node3D, rng: RandomNumberGenerator) -> void:
	for node: Node in avatar.find_children("*", "MeshInstance3D", true, false):
		var mesh_node := node as MeshInstance3D
		var material := mesh_node.material_override as ShaderMaterial
		if (
			material == null
			or material.shader == null
			or not material.shader.code.contains("uniform float decay")
		):
			continue
		material.set_shader_parameter(&"decay", rng.randf_range(0.7, 1.0))
		material.set_shader_parameter(&"gore", rng.randf_range(0.25, 1.0))
		material.set_shader_parameter(&"decay_seed", rng.randf() * 100.0)
		material.set_shader_parameter(&"sss_strength", 0.12)
		material.set_shader_parameter(&"oil", 0.0)
		material.set_shader_parameter(&"fuzz", 0.0)


static func _attach_clips(avatar: Node3D) -> void:
	var skeleton := avatar.find_child("Skeleton3D", true, false) as Skeleton3D
	if skeleton == null:
		return
	var anim_player := avatar.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if anim_player == null:
		anim_player = AnimationPlayer.new()
		anim_player.name = &"AnimationPlayer"
		avatar.add_child(anim_player)
	anim_player.root_node = anim_player.get_path_to(skeleton.get_parent())
	var library := AnimationLibrary.new()
	for logical: StringName in CLIPS:
		var spec: Array = CLIPS[logical]
		var animation := UnrealMixamoAnimation.retarget_clip(
			spec[0], spec[1], skeleton, BONE_PREFIX
		)
		if animation == null:
			continue
		animation.loop_mode = Animation.LOOP_LINEAR if spec[2] else Animation.LOOP_NONE
		library.add_animation(logical, animation)
	anim_player.add_animation_library(&"zombie", library)

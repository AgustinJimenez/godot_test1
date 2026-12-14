class_name PlayerIdleVariation
extends RefCounted
## The standing idle made of the generated one-breath clips (HY_Idle_Default_v2 and _v2_2) with variation: breaths of different length, now and then a deep one, a head turn either way, a body sway either way.
## The variants are baked once from the clips (IdleVariationNative.bake_*) into the player's library as "<clip>_deep", "_left", "_right", "_sway_left", "_sway_right"; `step` says which one plays next, at the end of
## each breath, with the same schedule as the viewer (tests/manual/animation/hy_clip_viewer.tscn). PlayerBody asks for it while it stands still; the clip it picks replaces `unarmed_idle`.

const TAKES: Array[String] = ["HY_Idle_Default_v2", "HY_Idle_Default_v2_2"]
const SWAY_WEIGHTS := {"Spine": 0.65, "Spine1": 0.35, "Neck": -0.8, "LeftArm": -0.43, "RightArm": -0.43}
const CHEST_ROLES := ["Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm", "Neck"]
const SETTINGS := {"normal": 4.1, "spread": 0.5, "deep": 5.6, "depth": 2.2, "deep_gap": 4, "turn": 5.0, "turn_gap": 4, "chance": 60, "sway": 1.1,
		"shift_gap": 6, "shift_offset": 0.05, "shift_degrees": 4.0}
## A weight shift: the pelvis rolls one way and the spine against it (the sum is zero: the shoulders and head stay level), and the pelvis moves over the loaded leg.
const SHIFT_WEIGHTS := {"Hips": 1.0, "Spine": -0.5, "Spine1": -0.3, "Spine2": -0.2}

var ready := false ## the clips and their variants are in the library
var _scheduler: IdleVariationNative
var _library: AnimationLibrary
var _clip: StringName = &"" ## the clip chosen now (a take or one of its variants)
var _take := 0
var _last_position := 0.0
var _rate := 1.0


## Adds the takes and bakes their variants into `library`; false when the pack lacks the clips or the native library is missing.
func setup(library: AnimationLibrary, skeleton: Skeleton3D, roles: Dictionary, seed_value: int = 0) -> bool:
	if not ClassDB.class_exists(&"IdleVariationNative"):
		return false
	if GvhmrPack.add_named(library, skeleton, roles, TAKES) < TAKES.size() and not library.has_animation(StringName("gvhmr_" + TAKES[0])):
		return false
	var chest: PackedStringArray = []
	for role: String in CHEST_ROLES:
		if roles.has(role):
			chest.append(roles[role])
	var neck: String = roles.get("Neck", "")
	var head: String = roles.get("Head", "")
	var neck_bone := skeleton.find_bone(neck)
	var head_bone := skeleton.find_bone(head)
	if neck_bone < 0 or head_bone < 0 or not roles.has("LeftArm") or not roles.has("RightArm"):
		return false
	var up_neck := skeleton.get_bone_global_rest(neck_bone).basis.inverse() * Vector3.UP
	var up_head := skeleton.get_bone_global_rest(head_bone).basis.inverse() * Vector3.UP
	var across := skeleton.get_bone_global_rest(skeleton.find_bone(roles["LeftArm"])).origin - skeleton.get_bone_global_rest(skeleton.find_bone(roles["RightArm"])).origin
	var roll := Vector3.UP.cross(across).normalized()
	var sway_bones: PackedStringArray = []
	var sway_axes := PackedVector3Array()
	var sway_weights := PackedFloat32Array()
	for role: String in SWAY_WEIGHTS:
		var bone := skeleton.find_bone(roles.get(role, ""))
		if bone >= 0:
			sway_bones.append(roles[role])
			sway_axes.append((skeleton.get_bone_global_rest(bone).basis.inverse() * roll).normalized())
			sway_weights.append(SWAY_WEIGHTS[role])
	var shift_bones: PackedStringArray = []
	var shift_axes := PackedVector3Array()
	var shift_weights := PackedFloat32Array()
	for role: String in SHIFT_WEIGHTS:
		var bone := skeleton.find_bone(roles.get(role, ""))
		if bone >= 0:
			shift_bones.append(roles[role])
			shift_axes.append((skeleton.get_bone_global_rest(bone).basis.inverse() * roll).normalized())
			shift_weights.append(SHIFT_WEIGHTS[role])
	var lateral := across.normalized() * float(SETTINGS.shift_offset) # (toward the left: a positive side)
	for take: String in TAKES:
		var base := StringName("gvhmr_" + take)
		var source := library.get_animation(base)
		source.loop_mode = Animation.LOOP_LINEAR
		_add(library, base, "_deep", IdleVariationNative.bake_deep(source, chest, SETTINGS.depth))
		for side: int in [-1, 1]:
			var suffix := "_left" if side > 0 else "_right"
			_add(library, base, suffix, IdleVariationNative.bake_turn(source, neck, head, up_neck, up_head, SETTINGS.turn, side))
			_add(library, base, "_sway" + suffix, IdleVariationNative.bake_sway(source, sway_bones, sway_axes, sway_weights, SETTINGS.sway, side))
			_add(library, base, "_shift" + suffix, IdleVariationNative.bake_shift(source, roles["Hips"], lateral, shift_bones, shift_axes, shift_weights, SETTINGS.shift_degrees, side))
	_library = library
	_scheduler = IdleVariationNative.new()
	_scheduler.configure(SETTINGS)
	_scheduler.set_seed(seed_value if seed_value != 0 else int(Time.get_ticks_usec()))
	ready = true
	return true


func _add(library: AnimationLibrary, base: StringName, suffix: String, clip: Animation) -> void:
	clip.loop_mode = Animation.LOOP_LINEAR
	library.add_animation(StringName(String(base) + suffix), clip)


## Standing starts again from a calm breath (the body stopped after moving).
func restart() -> void:
	_clip = &""
	_last_position = 0.0
	if _scheduler != null:
		_scheduler.start()


## The clip and play rate for this frame while standing. The breath playing goes on; when its clip wraps (a breath ended) the scheduler picks the next one and its length. `playing` is the library name now
## playing (without "moves/"), `position` how far into it. {clip, rate}
func step(playing: StringName, position: float) -> Dictionary:
	if _clip == &"" or String(playing) != String(_clip) and not _is_idle(playing):
		_clip = StringName("gvhmr_" + TAKES[_take]) # (coming from walking or any other clip: a calm breath first)
		_rate = 1.0
		_last_position = 0.0
	elif String(playing) == String(_clip) and position < _last_position - 0.05:
		_take = 1 - _take
		var breath := _scheduler.next_breath()
		_clip = StringName("gvhmr_" + TAKES[_take] + String(breath["suffix"]))
		_rate = _library.get_animation(_clip).length / maxf(float(breath["seconds"]), 0.5)
		_last_position = 0.0
		return {"clip": _clip, "rate": _rate}
	_last_position = position
	return {"clip": _clip, "rate": _rate}


func _is_idle(clip: StringName) -> bool:
	return String(clip).begins_with("gvhmr_HY_Idle_Default")

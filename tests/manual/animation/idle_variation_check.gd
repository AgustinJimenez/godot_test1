extends Node
## IdleVariationNative against the viewer's script (hy_idle_preview.gd): the baked variants (deep, turns, sways) have the same keys, and with the same seed the scheduler makes the same breaths
## (variant and length) for 60 breaths. Prints IDLE_VARIATION_CHECK PASS / FAIL.

const IdlePreview = preload("res://tests/manual/animation/hy_idle_preview.gd")
const SETTINGS := {"normal": 4.1, "spread": 0.5, "deep": 5.6, "depth": 2.2, "deep_gap": 4, "turn": 5.0, "turn_gap": 4, "chance": 60, "sway": 1.1}
const CLIP := "HY_Idle_Default_v2"


func _ready() -> void:
	var failures: Array[String] = []
	if not ClassDB.class_exists(&"IdleVariationNative"):
		print("IDLE_VARIATION_CHECK FAIL (the native library is not loaded)")
		get_tree().quit(1)
		return
	var manifest: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://assets/models/mixamo_characters/Y Bot.character.json"))
	var root: Node = (load(manifest["model_path"]) as PackedScene).instantiate()
	add_child(root)
	var skel := root.find_child("Skeleton3D", true, false) as Skeleton3D
	var roles: Dictionary = manifest["humanoid_map"]
	var entry := {}
	for e: Dictionary in GvhmrPack.catalog():
		if e["name"] == CLIP:
			entry = e
	var source := GvhmrPack.retarget(GvhmrPack.source_path(entry), skel, roles, GvhmrPack.options_of(entry))
	var library := AnimationLibrary.new()
	library.add_animation(CLIP, source)
	var player := AnimationPlayer.new()
	root.add_child(player)
	player.add_animation_library(&"", library)
	var preview := IdlePreview.new()
	preview.settings = SETTINGS.duplicate()
	preview._rng.seed = 42
	preview.prepare(library, CLIP, skel, roles)
	# ---- the bakes
	var chest: PackedStringArray = []
	for role: String in IdlePreview.UPPER:
		if roles.has(role):
			chest.append(roles[role])
	_same(failures, "deep", library.get_animation(CLIP + "_deep"), IdleVariationNative.bake_deep(source, chest, SETTINGS.depth))
	for side: int in [-1, 1]:
		var suffix := "_left" if side > 0 else "_right"
		var neck: String = roles["Neck"]
		var head: String = roles["Head"]
		var up_neck := skel.get_bone_global_rest(skel.find_bone(neck)).basis.inverse() * Vector3.UP
		var up_head := skel.get_bone_global_rest(skel.find_bone(head)).basis.inverse() * Vector3.UP
		_same(failures, "turn" + suffix, library.get_animation(CLIP + suffix), IdleVariationNative.bake_turn(source, neck, head, up_neck, up_head, SETTINGS.turn, side))
		var left := skel.get_bone_global_rest(skel.find_bone(roles["LeftArm"])).origin
		var right := skel.get_bone_global_rest(skel.find_bone(roles["RightArm"])).origin
		var axis := Vector3.UP.cross(left - right).normalized()
		var bones: PackedStringArray = []
		var axes := PackedVector3Array()
		var weights := PackedFloat32Array()
		for role: String in IdlePreview.SWAY_WEIGHTS:
			if not roles.has(role) or skel.find_bone(roles[role]) < 0:
				continue
			bones.append(roles[role])
			axes.append((skel.get_bone_global_rest(skel.find_bone(roles[role])).basis.inverse() * axis).normalized())
			weights.append(IdlePreview.SWAY_WEIGHTS[role])
		_same(failures, "sway" + suffix, library.get_animation(CLIP + "_sway" + suffix), IdleVariationNative.bake_sway(source, bones, axes, weights, SETTINGS.sway, side))
	# ---- the scheduler: the script's `update` is driven by a player that wraps once per breath
	var native := IdleVariationNative.new()
	native.configure(SETTINGS)
	native.set_seed(42)
	native.start()
	if int(native.get_until_deep()) != preview._until_deep or int(native.get_until_turn()) != preview._until_turn or native.get_sway_side() != preview._sway_side:
		failures.append("start: until_deep %d/%d until_turn %d/%d side %s/%s" % [native.get_until_deep(), preview._until_deep, native.get_until_turn(), preview._until_turn, native.get_sway_side(), preview._sway_side])
	player.play(CLIP)
	var variants := {}
	for breath in 60:
		player.seek(player.current_animation_length * 0.9, true)
		preview.update(player)
		player.seek(0.05, true)
		var seconds := preview.update(player)
		var suffix := String(player.current_animation).trim_prefix(CLIP)
		var wanted := native.next_breath()
		variants[suffix] = int(variants.get(suffix, 0)) + 1
		if String(wanted["suffix"]) != suffix or absf(float(wanted["seconds"]) - seconds) > 1e-4:
			failures.append("breath %d: script %s %.4f s, native %s %.4f s" % [breath, suffix, seconds, wanted["suffix"], wanted["seconds"]])
			break
	print("IDLE_VARIATION_CHECK variants over 60 breaths: ", variants)
	print("IDLE_VARIATION_CHECK ", "PASS" if failures.is_empty() else "FAIL " + "; ".join(failures))
	get_tree().quit(0 if failures.is_empty() else 1)


func _same(failures: Array[String], label: String, a: Animation, b: Animation) -> void:
	if a == null or b == null:
		failures.append(label + ": missing")
		return
	var worst := 0.0
	for track in a.get_track_count():
		if a.track_get_type(track) != Animation.TYPE_ROTATION_3D:
			continue
		for key in a.track_get_key_count(track):
			worst = maxf(worst, (a.track_get_key_value(track, key) as Quaternion).angle_to(b.track_get_key_value(track, key) as Quaternion))
	if worst > 1e-4:
		failures.append("%s: keys differ by %.5f rad" % [label, worst])

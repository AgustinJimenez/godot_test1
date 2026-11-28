extends SceneTree
## HumanAvatar (task 106): a saved character state becomes a game character: a Skeleton3D with the Mixamo-named bones under a Node3D, the body, the underwear,
## the eyes, the brows and the lashes as meshes, the skin shader with the saved values, the HumanRig kept on the node. Both genders, defaults and a character with
## shapes, face shapes and colours. Also the whole way through the store: saved by CharacterStore, built again by name. Prints HUMAN_AVATAR_CHECK PASS or FAIL lines.

var _failures: PackedStringArray = []


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _init() -> void:
	var states: Dictionary = {
		"Male defaults": {"gender": "Male"},
		"Female defaults": {"gender": "Female"},
		"Female shaped": {
			"gender": "Female", "height": 0.5, "weight": -0.4, "muscle": 0.3,
			"face_values": {&"eyes_big": 0.8, &"head_narrow": 0.5, &"nose_wide": -0.5},
			"skin_values": {&"skin_tone": 0.8, &"undertone": 0.3},
			"eye_color": Color(0.2, 0.5, 0.3), "brow_style": "_mf09", "brow_color": Color(0.5, 0.3, 0.1), "brow_density": 0.6, "lash_length": 1.3,
		},
		"Male shaped": {"gender": "Male", "height": -0.6, "weight": 0.7, "muscle": 0.9, "face_values": {&"head_wide": 0.9}, "brow_style": "_mf06"},
	}
	for label: String in states:
		var started := Time.get_ticks_msec()
		var avatar: Node3D = HumanAvatar.build(states[label])
		var ms: int = Time.get_ticks_msec() - started
		print("HUMAN_AVATAR_CHECK ", label, " built in ", ms, " ms")
		if avatar == null:
			_failures.append("%s: no avatar" % label)
			continue
		var skeletons: Array = avatar.find_children("*", "Skeleton3D", true, false)
		_expect(skeletons.size() == 1, "%s: %d skeletons" % [label, skeletons.size()])
		var skeleton: Skeleton3D = skeletons[0]
		_expect(skeleton.find_bone("mixamorig_Head") >= 0 and skeleton.find_bone("mixamorig_LeftFoot") >= 0, "%s: the Mixamo bones are missing" % label)
		var meshes: Array = avatar.find_children("*", "MeshInstance3D", true, false)
		var names: PackedStringArray = []
		for m: MeshInstance3D in meshes:
			names.append(m.name)
			_expect(m.get_parent() == skeleton, "%s: %s is not under the skeleton" % [label, m.name])
			_expect(m.skin != null, "%s: %s has no skin" % [label, m.name])
		_expect(meshes.size() == 5, "%s: %d meshes (%s)" % [label, meshes.size(), ", ".join(names)])
		for expected: String in ["Eyes", "Brows", "Lashes"]:
			_expect(expected in names, "%s: no %s" % [label, expected])
		_expect(meshes[0] is MeshInstance3D and (meshes[0] as MeshInstance3D).material_override is ShaderMaterial, "%s: the first mesh (the body PlayerBody takes) has no skin shader" % label)
		_expect(HumanAvatar.rig_of(avatar) != null, "%s: no HumanRig kept" % label)
		var shaped: Dictionary = states[label]
		if shaped.has("skin_values"):
			var material: ShaderMaterial = (meshes[0] as MeshInstance3D).material_override
			var colour: Color = material.get_shader_parameter(&"skin_color")
			_expect(colour.r < 0.5, "%s: the dark skin tone did not reach the shader (%s)" % [label, colour])
		if shaped.has("height"):
			var head: int = skeleton.find_bone("mixamorig_Head")
			var base: Node3D = HumanAvatar.build({"gender": shaped["gender"]})
			var base_head: float = (base.find_children("*", "Skeleton3D", true, false)[0] as Skeleton3D).get_bone_global_rest(head).origin.y
			var head_y: float = skeleton.get_bone_global_rest(head).origin.y
			_expect((head_y > base_head) == (float(shaped["height"]) > 0.0) and absf(head_y - base_head) > 0.05, "%s: the skeleton did not follow the height (%.3f against %.3f)" % [label, head_y, base_head])
			base.free()
		avatar.free()
	# through the store
	var dir: String = "user://avatar_check_characters"
	_expect(CharacterStore.save_character(dir, "check", {"gender": "Female", "height": 0.2, "eye_color": Color(0.1, 0.2, 0.9)}) == OK, "the character did not save")
	var from_store: Node3D = HumanAvatar.build_saved("check", dir)
	_expect(from_store != null, "the saved character did not build")
	if from_store != null:
		from_store.free()
	_expect(HumanAvatar.build_saved("no such character", dir) == null, "a missing character built")
	CharacterStore.delete_character(dir, "check")
	if _failures.is_empty():
		print("HUMAN_AVATAR_CHECK PASS")
		quit(0)
	else:
		for f in _failures:
			print("HUMAN_AVATAR_CHECK FAIL ", f)
		quit(1)

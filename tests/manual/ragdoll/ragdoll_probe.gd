extends SceneTree
## Prints what a 6DOF PhysicalBone3D exposes and the player skeleton's bones. Run: godot --headless --path . --script tests/manual/ragdoll/ragdoll_probe.gd


func _initialize() -> void:
	var bone := PhysicalBone3D.new()
	bone.joint_type = PhysicalBone3D.JOINT_TYPE_6DOF
	var names: PackedStringArray = []
	for property: Dictionary in bone.get_property_list():
		var property_name := str(property["name"])
		if property_name.begins_with("joint_constraints/x") or property_name.begins_with("joint_") or property_name.contains("damp") or property_name == "body_offset":
			names.append(property_name)
	print("PROBE_PROPS ", ", ".join(names))
	var scene: PackedScene = load("res://actors/player/player.tscn")
	var player := scene.instantiate()
	root.add_child(player)
	await process_frame
	await process_frame
	var skeleton: Skeleton3D = player.body.skeleton
	var out: PackedStringArray = []
	for index in skeleton.get_bone_count():
		out.append("%d:%s<%d" % [index, skeleton.get_bone_name(index), skeleton.get_bone_parent(index)])
	print("PROBE_BONES ", " ".join(out))
	for bone_name: String in ["Hips", "Spine", "Spine2", "Head", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "LeftArm", "LeftForeArm", "LeftHand", "RightUpLeg"]:
		var index := skeleton.find_bone(bone_name)
		if index >= 0:
			print("PROBE_REST ", bone_name, " ", skeleton.get_bone_global_rest(index).origin)
	print("PROBE_SKEL ", skeleton.get_path(), " modifiers: ", skeleton.get_children())
	quit()

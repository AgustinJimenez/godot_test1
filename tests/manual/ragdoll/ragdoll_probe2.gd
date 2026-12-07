extends SceneTree
## Do Jolt's PhysicalBone3D joints enforce limits when set from script? A 2-bone chain (a = root, b hangs 0.5 above it) is dropped lying on a floor; the angle between the
## two capsules after it settles shows what the joint allowed. Run: godot --headless --fixed-fps 60 --path . --script tests/manual/ragdoll/ragdoll_probe2.gd -- hinge90|hinge_free|cone|pin|sixdof
## (one case per run: the bodies of several cases collide with each other)

var frame := 0
var bodies: Array[PhysicalBone3D] = []
var skeleton: Skeleton3D
var final_a := Vector3.ZERO
var final_b := Vector3.ZERO


func _initialize() -> void:
	var mode := "hinge90"
	for arg in OS.get_cmdline_user_args():
		mode = arg
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(40, 1, 20)
	shape.shape = box
	shape.position = Vector3(0, -0.5, 0)
	ground.add_child(shape)
	root.add_child(ground)
	skeleton = Skeleton3D.new()
	skeleton.add_bone("a")
	skeleton.add_bone("b")
	skeleton.set_bone_parent(1, 0)
	skeleton.set_bone_rest(0, Transform3D(Basis.IDENTITY, Vector3(0, 1.0, 0)))
	skeleton.set_bone_rest(1, Transform3D(Basis.IDENTITY, Vector3(0, 0.5, 0)))
	skeleton.reset_bone_poses()
	skeleton.rotation_degrees = Vector3(0, 0, 20) # tilted, or the capsules stay balanced on their ends
	root.add_child(skeleton)
	var simulator := PhysicalBoneSimulator3D.new()
	skeleton.add_child(simulator)
	for bone_name: String in ["a", "b"]:
		var body := PhysicalBone3D.new()
		body.bone_name = bone_name
		simulator.add_child(body)
		var collision := CollisionShape3D.new()
		var capsule := CapsuleShape3D.new()
		capsule.radius = 0.08
		capsule.height = 0.5
		collision.shape = capsule
		collision.position = Vector3(0, 0.25, 0)
		body.add_child(collision)
		bodies.append(body)
	var joint := bodies[1]
	match mode:
		"hinge90", "hinge_free":
			joint.joint_type = PhysicalBone3D.JOINT_TYPE_HINGE
			if mode == "hinge90":
				joint.set("joint_constraints/angular_limit_enabled", true)
				joint.set("joint_constraints/angular_limit_lower", deg_to_rad(0.0))
				joint.set("joint_constraints/angular_limit_upper", deg_to_rad(90.0))
		"cone":
			joint.joint_type = PhysicalBone3D.JOINT_TYPE_CONE
			joint.set("joint_constraints/swing_span", deg_to_rad(30.0))
			joint.set("joint_constraints/twist_span", deg_to_rad(10.0))
		"open_x", "open_y", "open_z":
			joint.joint_type = PhysicalBone3D.JOINT_TYPE_6DOF
			var open_axis := mode.trim_prefix("open_")
			for axis in ["x", "y", "z"]:
				var span := 170.0 if axis == open_axis else 1.0
				joint.set("joint_constraints/%s/angular_limit_enabled" % axis, true)
				joint.set("joint_constraints/%s/angular_limit_lower" % axis, deg_to_rad(-span))
				joint.set("joint_constraints/%s/angular_limit_upper" % axis, deg_to_rad(span))
		"sixdof":
			joint.joint_type = PhysicalBone3D.JOINT_TYPE_6DOF
			for axis in ["x", "y", "z"]:
				joint.set("joint_constraints/%s/angular_limit_enabled" % axis, true)
				joint.set("joint_constraints/%s/angular_limit_lower" % axis, deg_to_rad(-20.0))
				joint.set("joint_constraints/%s/angular_limit_upper" % axis, deg_to_rad(20.0))
		_:
			joint.joint_type = PhysicalBone3D.JOINT_TYPE_PIN
	simulator.physical_bones_start_simulation()
	print("PROBE3 mode=", mode, " props: ", ",".join(PackedStringArray(joint.get_property_list().filter(func(p: Dictionary) -> bool: return str(p["name"]).begins_with("joint_constraints")).map(func(p: Dictionary) -> String: return str(p["name"]).trim_prefix("joint_constraints/")))).left(300))
	skeleton.skeleton_updated.connect(func() -> void:
		final_a = skeleton.get_bone_global_pose(0).origin
		final_b = skeleton.get_bone_global_pose(1).origin)


func _physics_process(_delta: float) -> bool:
	frame += 1
	if frame == 300:
		var axis_a := bodies[0].global_transform.basis.y
		var axis_b := bodies[1].global_transform.basis.y
		print("PROBE3 result angle between capsules=%.0f deg" % rad_to_deg(axis_a.angle_to(axis_b)), " a=", bodies[0].global_position.snappedf(0.01), " b=", bodies[1].global_position.snappedf(0.01), " axis_a=", axis_a.snappedf(0.01), " axis_b=", axis_b.snappedf(0.01))
	return frame > 300

extends SkeletonModifier3D
## Records the skeleton's FINAL pose: placed after every other modifier, it reads the global poses from inside the modifier stack, where they include what the other
## modifiers did (a foot IK moving the legs). Read from outside the stack, Skeleton3D.get_bone_global_pose() gives the pose before the modifiers: a cloth driven by it
## ended up where the leg was before the IK moved it, and the leg poked through the cloth. GPUClothSolver.use_final_pose installs one.

var poses: Array[Transform3D] = []


func _process_modification_with_delta(_delta: float) -> void:
	var skeleton := get_skeleton()
	if skeleton == null:
		return
	var count := skeleton.get_bone_count()
	if poses.size() != count:
		poses.resize(count)
	for i in count:
		poses[i] = skeleton.get_bone_global_pose(i)


## The tap goes last again (the modifiers run in child order): call it after another modifier was added to the skeleton.
func move_last() -> void:
	var skeleton := get_skeleton()
	if skeleton != null and get_parent() == skeleton:
		skeleton.move_child(self, skeleton.get_child_count() - 1)

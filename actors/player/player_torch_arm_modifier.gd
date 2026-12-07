class_name PlayerTorchArmModifier
extends SkeletonModifier3D
## Holds the torch arm up while the body plays another clip (walking, running, crouching, falling): after the animation it sets the holding arm's bones (shoulder to fingers)
## to the pose they have in the torch idle, blended in and out. In the torch idle itself the clip already has them, so it is off there.
## The upper arm is held in the CHARACTER's frame (where it points in the torch idle), not relative to the chest: a run twists and leans the chest, and an arm that turned
## with it swung away from the front. The forearm, the hand and the fingers keep their own rotations from the upper arm on.

## The bone name -> its local rotation in the torch pose (captured from the torch idle's first frame).
var rotations: Dictionary = {}
var blend_rate := 6.0
## The upper arm's bone and where it points in the torch idle (its global basis in the skeleton's space).
var upper_arm_bone := &""
var upper_arm_global := Basis.IDENTITY


## Blends the hold in or out; the player calls it every tick. It cannot be done inside _process_modification_with_delta: the skeleton does not call a modifier whose
## influence is 0, so a modifier that raised its own influence there would never switch on.
func update(wanted: bool, delta: float) -> void:
	influence = move_toward(influence, 1.0 if wanted else 0.0, delta * blend_rate)
	active = influence > 0.0


func _process_modification_with_delta(_delta: float) -> void:
	var skel := get_skeleton()
	if skel == null:
		return
	var bones: Array = []
	for bone_name: StringName in rotations:
		var bone_index := skel.find_bone(bone_name)
		if bone_index >= 0:
			bones.append([bone_index, bone_name])
	bones.sort()   # (parents before children)
	for entry: Array in bones:
		var bone_index: int = entry[0]
		if entry[1] == upper_arm_bone and skel.get_bone_parent(bone_index) >= 0:
			var parent := skel.get_bone_global_pose(skel.get_bone_parent(bone_index)).basis.orthonormalized()
			skel.set_bone_pose_rotation(bone_index, (parent.inverse() * upper_arm_global).get_rotation_quaternion())
		else:
			skel.set_bone_pose_rotation(bone_index, rotations[entry[1]])


## The torch arm of `torch_idle` against `idle`: the side whose arm differs most between them holds the torch, and its bones' first-frame rotations are the held pose.
static func from_clips(skeleton: Skeleton3D, idle: Animation, torch_idle: Animation, is_arm_track: Callable) -> PlayerTorchArmModifier:
	var gaps := {"Left": 0.0, "Right": 0.0}
	for track in torch_idle.get_track_count():
		var path := torch_idle.track_get_path(track)
		if torch_idle.track_get_type(track) != Animation.TYPE_ROTATION_3D or not is_arm_track.call(path):
			continue
		var other := idle.find_track(path, Animation.TYPE_ROTATION_3D)
		if other < 0:
			continue
		var bone := String(path.get_subname(0))
		for side: String in gaps:
			if bone.contains(side):
				gaps[side] += (torch_idle.rotation_track_interpolate(track, 0.0) as Quaternion).angle_to(idle.rotation_track_interpolate(other, 0.0))
	var holding := "Left" if gaps["Left"] >= gaps["Right"] else "Right"
	var modifier := PlayerTorchArmModifier.new()
	modifier.name = &"TorchArmModifier"
	modifier.influence = 0.0
	modifier.active = false
	var skeleton_path := ""   # (the clip's path to the skeleton node, read off an arm track: the first track of the clip may belong to something else)
	for track in torch_idle.get_track_count():
		var path := torch_idle.track_get_path(track)
		if torch_idle.track_get_type(track) == Animation.TYPE_ROTATION_3D and is_arm_track.call(path) and String(path.get_subname(0)).contains(holding):
			modifier.rotations[StringName(path.get_subname(0))] = torch_idle.rotation_track_interpolate(track, 0.0)
			skeleton_path = String(path.get_concatenated_names())
	# where the upper arm points in the torch idle: the rotations of the bones from the root to it (the clip's, else the rest's) multiplied down
	for bone_name: StringName in modifier.rotations:
		var text := String(bone_name)
		if text.ends_with("Arm") and not text.contains("ForeArm"):
			modifier.upper_arm_bone = bone_name
	if modifier.upper_arm_bone != &"" and skeleton != null:
		var chain: Array = []
		var bone := skeleton.find_bone(modifier.upper_arm_bone)
		while bone >= 0:
			chain.push_front(bone)
			bone = skeleton.get_bone_parent(bone)
		var global := Basis.IDENTITY
		for index: int in chain:
			var track := torch_idle.find_track(NodePath(skeleton_path + ":" + skeleton.get_bone_name(index)), Animation.TYPE_ROTATION_3D)
			var local: Quaternion = torch_idle.rotation_track_interpolate(track, 0.0) if track >= 0 else skeleton.get_bone_rest(index).basis.get_rotation_quaternion()
			global = global * Basis(local)
		modifier.upper_arm_global = global
	return modifier

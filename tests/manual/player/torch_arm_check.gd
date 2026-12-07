extends SceneTree
## PlayerTorchArmModifier on a small rig, no game needed (task 106 / IK review):
##   godot --headless --path . --script tests/manual/player/torch_arm_check.gd
## 1. wanted = false leaves the pose alone; 2. wanted = true brings the arm in (influence ramps up, never starts stuck at 0);
## 3. the upper arm stays where it points in the torch idle in the CHARACTER's frame while the chest twists and leans (what a run does);
## 4. the forearm and the hand keep their rotations from the upper arm on; 5. the arm that is not the torch arm is never touched; 6. wanted = false again lets it go.

## Runs after the modifier under test and writes down the global poses it left (the skeleton puts the local poses back after the whole pass, so a script cannot read the result any other way).
class Probe extends SkeletonModifier3D:
	var seen := {}

	func _process_modification_with_delta(_delta: float) -> void:
		var skel := get_skeleton()
		for bone: int in skel.get_bone_count():
			seen[bone] = skel.get_bone_global_pose(bone).basis.orthonormalized()


const SIDES := ["Left", "Right"]
var failures := 0
var _frames := 0
var _skeleton: Skeleton3D
var _modifier: PlayerTorchArmModifier
var _raised: Dictionary
var _probe: Probe
var _arm := -1
var _fore := -1
var _hand := -1
var _left := -1
var _spine := -1
var _chest := -1


func _check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL "), what)
	if not ok:
		failures += 1


func _init() -> void:
	var skeleton := Skeleton3D.new()
	skeleton.name = &"Skel"
	var root := Node3D.new()
	root.add_child(skeleton)
	get_root().add_child(root)
	var chain := {}
	var add := func(bone_name: String, parent: int, rest_origin: Vector3) -> int:
		var index := skeleton.add_bone(bone_name)
		skeleton.set_bone_parent(index, parent)
		skeleton.set_bone_rest(index, Transform3D(Basis.IDENTITY, rest_origin))
		return index
	var hips: int = add.call("Hips", -1, Vector3(0, 1, 0))
	var spine: int = add.call("Spine", hips, Vector3(0, 0.2, 0))
	var chest: int = add.call("Spine2", spine, Vector3(0, 0.25, 0))
	chain["Spine2"] = chest
	for side: String in SIDES:
		var sign := 1.0 if side == "Left" else -1.0
		var shoulder: int = add.call("%sShoulder" % side, chest, Vector3(sign * 0.08, 0.15, 0))
		var arm: int = add.call("%sArm" % side, shoulder, Vector3(sign * 0.12, 0, 0))
		var fore: int = add.call("%sForeArm" % side, arm, Vector3(sign * 0.28, 0, 0))
		add.call("%sHand" % side, fore, Vector3(sign * 0.25, 0, 0))
	skeleton.reset_bone_poses()

	# the clips: idle = rest everywhere; torch idle = the right arm raised (upper arm 70 deg about Z, forearm 50 deg about Y, hand 20 deg about X); the left arm unchanged
	var idle := Animation.new()
	var torch := Animation.new()
	var raised := {
		"RightShoulder": Quaternion(Vector3.BACK, deg_to_rad(10.0)),
		"RightArm": Quaternion(Vector3.BACK, deg_to_rad(70.0)),
		"RightForeArm": Quaternion(Vector3.UP, deg_to_rad(50.0)),
		"RightHand": Quaternion(Vector3.RIGHT, deg_to_rad(20.0)),
		"LeftShoulder": Quaternion.IDENTITY, "LeftArm": Quaternion.IDENTITY, "LeftForeArm": Quaternion.IDENTITY, "LeftHand": Quaternion.IDENTITY,
	}
	for bone_name: String in raised:
		for clip: Animation in [idle, torch]:
			var track := clip.add_track(Animation.TYPE_ROTATION_3D)
			clip.track_set_path(track, NodePath("Skel:" + bone_name))
			clip.rotation_track_insert_key(track, 0.0, Quaternion.IDENTITY if clip == idle else raised[bone_name])
	var modifier := PlayerTorchArmModifier.from_clips(skeleton, idle, torch, func(path: NodePath) -> bool:
		var bone := String(path.get_subname(0))
		return bone.contains("Shoulder") or bone.contains("Arm") or bone.contains("Hand"))
	_check(modifier.upper_arm_bone == &"RightArm", "the holding side is the one that differs (right), upper arm bone = %s" % modifier.upper_arm_bone)
	_check(modifier.rotations.size() == 4, "4 bones held (shoulder, arm, forearm, hand), got %d" % modifier.rotations.size())
	skeleton.add_child(modifier)
	var probe := Probe.new()
	skeleton.add_child(probe)   # (after the modifier: it sees the pose the modifier made)
	_probe = probe
	_skeleton = skeleton
	_modifier = modifier
	_raised = raised
	_arm = skeleton.find_bone("RightArm")
	_fore = skeleton.find_bone("RightForeArm")
	_hand = skeleton.find_bone("RightHand")
	_left = skeleton.find_bone("LeftArm")
	_spine = skeleton.find_bone("Spine")
	_chest = skeleton.find_bone("Spine2")


## What the skeleton gives a modifier's result: the GLOBAL pose after the pass (the local pose is put back afterwards, so only global poses show the hold).
func _global_arm(bone: int) -> Basis:
	return _probe.seen.get(bone, Basis.IDENTITY)


## The test runs frame by frame in the real (idle) modifier mode; each phase is judged on the frame after its last one.
func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 3:
		return false   # (the nodes are in the tree and ready by now)
	var dt := 1.0 / 60.0
	var step := _frames - 3
	# phase 0 (frames 0-4): not wanted, the animation's pose stands
	# phase 1 (5-44): wanted, chest still;  phase 2 (45-64): chest twisted and leaned;  phase 3 (65-124): not wanted again
	var wanted := step >= 5 and step < 65
	if step >= 45 and step < 65:
		_skeleton.set_bone_pose_rotation(_spine, Quaternion(Vector3.UP, deg_to_rad(40.0)) * Quaternion(Vector3.RIGHT, deg_to_rad(15.0)))
		_skeleton.set_bone_pose_rotation(_chest, Quaternion(Vector3.UP, deg_to_rad(-25.0)))
	else:
		_skeleton.set_bone_pose_rotation(_spine, Quaternion.IDENTITY)
		_skeleton.set_bone_pose_rotation(_chest, Quaternion.IDENTITY)
	_modifier.update(wanted, dt)
	if step == 4:
		_check(_global_arm(_arm).get_rotation_quaternion().angle_to(Quaternion.IDENTITY) < deg_to_rad(0.5), "not wanted: the arm is left alone")
	elif step == 44:
		var aim := _modifier.upper_arm_global.get_rotation_quaternion()
		_check(_modifier.influence > 0.99, "wanted: influence reaches 1 (%.2f)" % _modifier.influence)
		_check(_global_arm(_arm).get_rotation_quaternion().angle_to(aim) < deg_to_rad(1.0), "wanted: the upper arm is at its torch-idle orientation (%.2f deg off)" % rad_to_deg(_global_arm(_arm).get_rotation_quaternion().angle_to(aim)))
	elif step == 64:
		var aim := _modifier.upper_arm_global.get_rotation_quaternion()
		var drift := _global_arm(_arm).get_rotation_quaternion().angle_to(aim)
		_check(drift < deg_to_rad(1.0), "chest twisted and leaned: the upper arm drifted %.2f deg from its torch-idle orientation (limit 1)" % rad_to_deg(drift))
		_check(_skeleton.get_bone_pose_rotation(_fore).angle_to(_raised["RightForeArm"]) < deg_to_rad(0.5) or (_global_arm(_arm).inverse() * _global_arm(_fore)).get_rotation_quaternion().angle_to(_raised["RightForeArm"]) < deg_to_rad(0.5), "the forearm keeps its torch-idle rotation relative to the upper arm")
		_check((_global_arm(_fore).inverse() * _global_arm(_hand)).get_rotation_quaternion().angle_to(_raised["RightHand"]) < deg_to_rad(0.5), "the hand keeps its torch-idle rotation relative to the forearm")
		_check(_global_arm(_left).get_rotation_quaternion().angle_to(_global_arm(_chest).get_rotation_quaternion()) < deg_to_rad(0.5), "the left arm is not touched (it follows the chest)")
	elif step == 124:
		_check(_modifier.influence < 0.01, "not wanted again: influence back to 0 (%.2f)" % _modifier.influence)
		_check(_global_arm(_arm).get_rotation_quaternion().angle_to(Quaternion.IDENTITY) < deg_to_rad(0.5), "not wanted again: the animation's pose stands")
		print("TORCH_ARM_CHECK ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
		quit(1 if failures > 0 else 0)
	return false

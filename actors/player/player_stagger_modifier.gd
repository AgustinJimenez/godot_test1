class_name PlayerStaggerModifier
extends SkeletonModifier3D
## The upper body of a character that was shoved but keeps its feet (Player.hit with a small blow): the chest and head lean the way the blow goes (and the head stays level
## against the lean), the arms fly out for balance and flail. It sits right after the animation (before the foot IK), so the feet that step to catch the body (the walk clips
## the capsule's velocity plays) stay planted. The player calls update() every tick; it cannot be done inside the modifier (see PlayerTorchArmModifier.update).

const SPINE := [["spine_01", "Spine"], ["spine_02", "Spine1"], ["spine_03", "Spine2"]]
const NECK := [["neck_01", "Neck"], ["Head", "Head"]]
const ARMS := [["upperarm_l", "LeftArm"], ["upperarm_r", "RightArm"]]
const MAX_LEAN_DEG := 34.0 ## the chest at a full blow, shared over the three spine bones
const ARM_OUT_DEG := 78.0 ## how far the arms fly out
const ARM_FLAIL_DEG := 20.0
const FLAIL_RATE := 11.0 ## rad/s
const RATE := 10.0 ## how fast the amount follows (1/s)

var _direction := Vector3.ZERO ## the way the body is going, horizontal, in the world
var _amount := 0.0 ## the amount now (0..1)
var _wanted := 0.0
var _time := 0.0
var _bones: Dictionary = {} ## role index -> bone index (found at the first use)


## `p_direction`: the way the blow sends the body (world, horizontal); `p_amount` 0..1: how strong the reaction is now.
func update(p_direction: Vector3, p_amount: float, p_delta: float) -> void:
	if p_direction.length() > 0.01:
		_direction = p_direction.normalized()
	_wanted = p_amount
	_amount = move_toward(_amount, _wanted, p_delta * RATE)
	_time += p_delta
	active = _amount > 0.001


func _find(p_skeleton: Skeleton3D, p_names: Array) -> int:
	for bone_name: String in p_names:
		var index := p_skeleton.find_bone(bone_name)
		if index >= 0:
			return index
	for bone_name: String in p_names:
		for index in p_skeleton.get_bone_count():
			if p_skeleton.get_bone_name(index).ends_with(bone_name):
				return index
	return -1


## Turns the bone in the SKELETON's frame by `p_turn` (the bones after it follow because they are set after it).
func _turn(p_skeleton: Skeleton3D, p_bone: int, p_turn: Basis) -> void:
	var parent := p_skeleton.get_bone_parent(p_bone)
	var parent_global := p_skeleton.get_bone_global_pose(parent).basis.orthonormalized() if parent >= 0 else Basis.IDENTITY
	var current := p_skeleton.get_bone_global_pose(p_bone).basis.orthonormalized()
	p_skeleton.set_bone_pose_rotation(p_bone, (parent_global.inverse() * (p_turn * current)).get_rotation_quaternion())


func _process_modification_with_delta(_delta: float) -> void:
	var skeleton := get_skeleton()
	if skeleton == null or _direction == Vector3.ZERO:
		return
	if _bones.is_empty():
		for group: Array in [SPINE, NECK, ARMS]:
			for names: Array in group:
				_bones[names[0]] = _find(skeleton, names)
	var to_skeleton := skeleton.global_transform.basis.orthonormalized().inverse()
	var direction := (to_skeleton * _direction).normalized()
	var lean_axis := Vector3.UP.cross(direction) # (turning "up" towards the direction)
	if lean_axis.length() < 0.001:
		return
	lean_axis = lean_axis.normalized()
	var lean := deg_to_rad(MAX_LEAN_DEG) * _amount
	for names: Array in SPINE:
		var bone: int = _bones[names[0]]
		if bone >= 0:
			_turn(skeleton, bone, Basis(lean_axis, lean / 3.0))
	for names: Array in NECK: # (the head stays level against the chest's lean, about 60 %)
		var bone: int = _bones[names[0]]
		if bone >= 0:
			_turn(skeleton, bone, Basis(lean_axis, -lean * 0.3))
	var chest: int = _bones["spine_03"]
	if chest < 0:
		return
	var chest_origin := skeleton.get_bone_global_pose(chest).origin
	for names: Array in ARMS:
		var bone: int = _bones[names[0]]
		if bone < 0:
			continue
		var side := skeleton.get_bone_global_pose(bone).origin - chest_origin
		side.y = 0.0
		if side.length() < 0.001:
			continue
		side = side.normalized()
		var swing_sign := 1.0 if names[0].ends_with("_l") else -1.0
		var flail := sin(_time * FLAIL_RATE + swing_sign * 1.7) * deg_to_rad(ARM_FLAIL_DEG)
		var out_axis := (-Vector3.UP).cross(side).normalized() # (turning the hanging arm out to the side)
		_turn(skeleton, bone, Basis(out_axis, deg_to_rad(ARM_OUT_DEG) * _amount + flail * _amount))

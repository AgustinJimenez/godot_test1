class_name PlayerInertiaLeanModifier
extends SkeletonModifier3D
## The body's inertia while the speed or the direction of the run changes: the chest leans the way the body accelerates (forward when it speeds up, back when it brakes, into the curve
## when it turns, the way a runner banks), the head stays level against it, and the arms swing a little against the lean. A reversal at a run is a lean back while the body brakes and a
## lean the other way while it speeds up again, not the same upright pose sliding. It sits right after the animation (before the foot IK, like PlayerStaggerModifier), so the feet stay
## where the clip and the IK put them.
## The player calls `update()` every physics tick with the capsule's velocity; the acceleration is taken from it here (smoothed: a stair or a bump is not a lean).

const SPINE := [["spine_01", "Spine"], ["spine_02", "Spine1"], ["spine_03", "Spine2"]]
const NECK := [["neck_01", "Neck"], ["Head", "Head"]]
const SPINE_SHARE := [0.25, 0.4, 0.35] ## how the lean is shared over the three spine bones
const GAIN := 0.38 ## lean (rad) per atan of the acceleration over gravity: 12 m/s2 (the player's) is about 15 deg
const MAX_LEAN_DEG := 18.0
const SMOOTHING := 9.0 ## 1/s the acceleration is smoothed with
const FOLLOW := 12.0 ## 1/s the lean follows its wanted value (a spring-less ease: the body has weight)
const HEAD_LEVEL := 0.35 ## the share of the chest's lean the head and neck take back
const RUN_SPEED := 4.5 ## m/s: the pace of a full lean
const PACE_FLOOR := 0.3 ## the share of the lean at a crawl

var enabled := true
var lean_deg := 0.0 ## the lean now (deg), for the labs
var lean_axis_world := Vector3.ZERO
var acceleration_smoothed := Vector3.ZERO ## m/s2, horizontal, world

var _last_velocity := Vector3.ZERO
var _peak_speed := 0.0
var _have_last := false
var _lean := 0.0 ## rad now
var _direction := Vector3.ZERO ## the way the body leans (world, horizontal)
var _bones: Dictionary = {}


## `p_velocity`: the capsule's velocity after this tick (world); `p_grounded`: the feet are on the ground (an airborne body keeps no lean).
func update(p_velocity: Vector3, p_grounded: bool, p_delta: float) -> void:
	var flat := Vector3(p_velocity.x, 0.0, p_velocity.z)
	if _have_last and p_delta > 0.0:
		var raw := (flat - _last_velocity) / p_delta
		acceleration_smoothed = acceleration_smoothed.lerp(raw, clampf(p_delta * SMOOTHING, 0.0, 1.0))
	_peak_speed = lerpf(_peak_speed, flat.length(), clampf(p_delta * 2.0, 0.0, 1.0)) if flat.length() < _peak_speed else flat.length() # (the speed it had a moment ago: a brake to a stop still leans like the run it ends)
	_last_velocity = flat
	_have_last = true
	var wanted := 0.0
	if enabled and p_grounded:
		var accel := acceleration_smoothed.length()
		var pace := clampf(maxf(flat.length(), _peak_speed) / RUN_SPEED, PACE_FLOOR, 1.0) # (a walk leans less than a run)
		wanted = clampf(atan(accel / 9.8) * GAIN * pace, 0.0, deg_to_rad(MAX_LEAN_DEG))
		if accel > 0.05:
			_direction = acceleration_smoothed / accel
	_lean = lerpf(_lean, wanted, clampf(p_delta * FOLLOW, 0.0, 1.0))
	lean_deg = rad_to_deg(_lean)
	active = _lean > deg_to_rad(0.3) and _direction != Vector3.ZERO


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
	if skeleton == null or _direction == Vector3.ZERO or _lean <= 0.0:
		return
	if _bones.is_empty():
		for group: Array in [SPINE, NECK]:
			for names: Array in group:
				_bones[names[0]] = _find(skeleton, names)
	var to_skeleton := skeleton.global_transform.basis.orthonormalized().inverse()
	var direction := (to_skeleton * _direction).normalized()
	var axis := Vector3.UP.cross(direction) # (turning "up" towards the direction: the chest goes the way the body accelerates)
	if axis.length() < 0.001:
		return
	axis = axis.normalized()
	lean_axis_world = skeleton.global_transform.basis * axis
	for index in SPINE.size():
		var bone: int = _bones[(SPINE[index] as Array)[0]]
		if bone >= 0:
			_turn(skeleton, bone, Basis(axis, _lean * float(SPINE_SHARE[index])))
	for names: Array in NECK:
		var bone: int = _bones[names[0]]
		if bone >= 0:
			_turn(skeleton, bone, Basis(axis, -_lean * HEAD_LEVEL * 0.5))

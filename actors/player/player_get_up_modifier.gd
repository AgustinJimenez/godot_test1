class_name PlayerGetUpModifier
extends SkeletonModifier3D
## The get-up after a stun. With a get-up clip (`begin(locals, clip)`: the ALS GetUp_Back / GetUp_Front retargeted onto the body) the pose the ragdoll lay in blends into the clip's first
## frame (LEAD_IN), the clip plays (the body pushes itself up onto its knees), and the clip's last frame blends into the animation (LEAD_OUT). Without a clip: the pose goes through a crouch
## (the first frame of the crouch idle, `set_waypoint`) and then into the animation, bone by bone (rotations slerped, the hips' position lerped). Added last on the skeleton, after
## the foot IK; inactive until `begin` is called.

signal finished ## the body is standing again (the get-up is over)

const DURATION := 1.5
const WAYPOINT_AT := 0.5 ## the share of the time at which the body is in the crouch
const FLOOR_CLEARANCE := 0.01 ## m: the lowest joint is kept at least this far above the floor
const LEAD_IN := 0.3 ## s: the lying pose into the clip's first frame
const LEAD_OUT := 0.5 ## s: the clip's last frame into the animation

var _locals: Dictionary = {} ## bone index -> Transform3D: the pose at the start, local to the parent bone
var _crouch: Dictionary = {} ## bone index -> Quaternion: the crouch pose's rotations (local)
var _time := 1.0
var _clip: Animation
var _clip_rotation: Dictionary = {} ## bone index -> track index
var _clip_position: Dictionary = {}
var _elapsed := 0.0


## The waypoint pose: the first frame of `p_animation` (rotation tracks named after the skeleton's bones).
func set_waypoint(p_skeleton: Skeleton3D, p_animation: Animation) -> void:
	_crouch.clear()
	if p_animation == null:
		return
	for track in p_animation.get_track_count():
		if p_animation.track_get_type(track) != Animation.TYPE_ROTATION_3D:
			continue
		var bone := p_skeleton.find_bone(String(p_animation.track_get_path(track).get_subname(0)))
		if bone >= 0:
			_crouch[bone] = p_animation.rotation_track_interpolate(track, 0.0) as Quaternion


func begin(p_locals: Dictionary, p_clip: Animation = null) -> void:
	_locals = p_locals
	_time = 0.0
	_elapsed = 0.0
	_clip = p_clip
	_clip_rotation.clear()
	_clip_position.clear()
	if _clip != null:
		var skeleton := get_skeleton()
		for track in _clip.get_track_count():
			var bone := skeleton.find_bone(String(_clip.track_get_path(track).get_subname(0))) if skeleton != null else -1
			if bone < 0:
				continue
			if _clip.track_get_type(track) == Animation.TYPE_ROTATION_3D:
				_clip_rotation[bone] = track
			elif _clip.track_get_type(track) == Animation.TYPE_POSITION_3D and bone <= 1:
				_clip_position[bone] = track
	active = true


func _process_modification_with_delta(p_delta: float) -> void:
	var skeleton := get_skeleton()
	if skeleton == null:
		_finish()
		return
	if _clip != null:
		_play_clip(skeleton, p_delta)
		return
	if _time >= 1.0:
		_finish()
		return
	_time = minf(_time + p_delta / DURATION, 1.0)
	var weight := smoothstep(0.0, 1.0, _time) # 0 = the lying pose, 1 = the animation
	for bone: int in _locals:
		var from: Transform3D = _locals[bone]
		var current := skeleton.get_bone_pose(bone) # (the animation after the modifiers before this one)
		var from_rotation := from.basis.get_rotation_quaternion()
		var to_rotation := current.basis.get_rotation_quaternion()
		var rotation := from_rotation.slerp(to_rotation, weight)
		if _crouch.has(bone):
			var crouch_rotation: Quaternion = _crouch[bone]
			rotation = from_rotation.slerp(crouch_rotation, smoothstep(0.0, 1.0, _time / WAYPOINT_AT)) if _time < WAYPOINT_AT else crouch_rotation.slerp(to_rotation, smoothstep(0.0, 1.0, (_time - WAYPOINT_AT) / (1.0 - WAYPOINT_AT)))
		skeleton.set_bone_pose_rotation(bone, rotation)
		if bone <= 1: # the root and the hips: their position carries the body's height above the floor
			skeleton.set_bone_pose_position(bone, from.origin.lerp(current.origin, weight))
	_clamp_to_floor(skeleton)
	if _time >= 1.0:
		_finish()


## The three phases of a get-up with a clip: lying -> clip start, the clip, clip end -> the animation.
func _play_clip(p_skeleton: Skeleton3D, p_delta: float) -> void:
	_elapsed += p_delta
	var length := _clip.length
	if _elapsed >= LEAD_IN + length + LEAD_OUT:
		_finish()
		return
	var clip_time := clampf(_elapsed - LEAD_IN, 0.0, length)
	var lead_in := smoothstep(0.0, 1.0, _elapsed / LEAD_IN) # 0 = still lying, 1 = at the clip
	var lead_out := smoothstep(0.0, 1.0, (_elapsed - LEAD_IN - length) / LEAD_OUT) # 0 = at the clip's end, 1 = the animation
	for bone: int in _locals:
		var from: Transform3D = _locals[bone]
		var current := p_skeleton.get_bone_pose(bone)
		var current_rotation := current.basis.get_rotation_quaternion()
		var from_rotation := from.basis.get_rotation_quaternion()
		var rotation: Quaternion
		if _clip_rotation.has(bone):
			var clip_rotation := _clip.rotation_track_interpolate(_clip_rotation[bone], clip_time) as Quaternion
			rotation = from_rotation.slerp(clip_rotation, lead_in) if _elapsed < LEAD_IN else clip_rotation.slerp(current_rotation, lead_out)
		else: # (a bone the clip does not move: the lying pose into the animation over the whole get-up)
			rotation = from_rotation.slerp(current_rotation, smoothstep(0.0, 1.0, _elapsed / (LEAD_IN + length + LEAD_OUT)))
		p_skeleton.set_bone_pose_rotation(bone, rotation)
		if bone <= 1:
			var position: Vector3
			if _clip_position.has(bone):
				var clip_position := _clip.position_track_interpolate(_clip_position[bone], clip_time) as Vector3
				position = from.origin.lerp(clip_position, lead_in) if _elapsed < LEAD_IN else clip_position.lerp(current.origin, lead_out)
			else:
				position = from.origin.lerp(current.origin, smoothstep(0.0, 1.0, _elapsed / (LEAD_IN + length + LEAD_OUT)))
			p_skeleton.set_bone_pose_position(bone, position)
	_clamp_to_floor(p_skeleton)


func _finish() -> void:
	if active:
		active = false
		finished.emit()


## Nothing may be below the floor: blending the physics' lying pose into the clip's first pose turns the chest and the arms through poses that sink 0.2-0.65 m into it (measured by
## tests/manual/ragdoll/limp_check.tscn), so the hips are lifted by the deepest joint's depth (the root bone is a helper that lies under the body: skipped).
func _clamp_to_floor(p_skeleton: Skeleton3D) -> void:
	var to_world := p_skeleton.global_transform
	var lowest := INF
	for bone in range(1, p_skeleton.get_bone_count()):
		lowest = minf(lowest, (to_world * p_skeleton.get_bone_global_pose(bone).origin).y)
	var floor_y := to_world.origin.y # the capsule stands on the floor: the skeleton's origin is at it
	var deficit := floor_y + FLOOR_CLEARANCE - lowest
	if deficit <= 0.0:
		return
	var hips := 1
	var pose := p_skeleton.get_bone_global_pose(hips)
	pose.origin += to_world.basis.inverse() * Vector3(0.0, deficit, 0.0)
	p_skeleton.set_bone_global_pose(hips, pose)

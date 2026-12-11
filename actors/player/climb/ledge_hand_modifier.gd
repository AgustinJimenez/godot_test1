class_name PlayerLedgeHandModifier
extends SkeletonModifier3D
## The hands on a ledge: runs after PlayerHandHoldIKModifier (which puts the wrists where they belong).
## `hook` 1: the hand hooks the ledge from the front, as a hanging climber does: the palm against the wall's face below the lip, the knuckles at the lip, the fingers bent over it and lying on
## the top pointing away from the player, the thumb against the face. `hook` 0: palm down on the top, fingers pointing away (the push of the pull-up). Between them the hand turns from one to the other.
## Every finger joint is one finger-radius off the surface it lies on (the skin touches it: no gap, no clipping). `amount` (0..1) fades it in and out; `plane_y` is the top's height (world),
## `normal` the horizontal direction out of the wall (toward the player), `lip` a point on the lip (the wall's face plane goes through it).

const TOE_TIP_CLEARANCE := 0.012 ## m the toe tip's bone is kept off the wall's face (the skin is about that round it)
const TOE_BASE_CLEARANCE := 0.02
const FOOT_DROOP := 0.45 ## rad a dangling foot droops, toes down
const PITCH_FOLLOW := 0.5 ## the share of the way to the new pitch taken each pass
const PITCH_UP_RATE := 0.35 ## rad a pass the foot may pitch up (and half that back down)
const FINGERS := ["Index", "Middle", "Ring", "Pinky", "Thumb"]
const SKIN_GAP := 0.001 ## m kept between the skin and the surface (a touch, not a push)
const MAX_TURN := 0.6 ## rad a hand may turn between two passes (the arm's elbow can flip when a hand is dragged: the hand does not follow in one frame)

var hold: PlayerHandHoldIKModifier
var player_body: PlayerBody
var amount := 0.0 ## set from the hand IK's weight each pass while the climb feeds a ledge (`active_until_frame`)
var active_until_frame := 0
var plane_y := 0.0
var normal := Vector3.BACK
var lip := Vector3.ZERO
var plane_y_side := {} ## side -> the height of the top that hand lies on (a hop: the hands are on different edges), absent: `plane_y`
var lip_side := {} ## side -> the lip point of the edge that hand holds
var hook := 1.0
var head_yaw := 0.0 ## rad the head and neck are turned about the vertical (positive to the left): the look toward the reaching hand, third person only (set by the climb)
var head_pitch := 0.0 ## rad the head is lifted (positive up)
var dangle := 0.0 ## 0..1, set by the climb: how much the legs dangle (hanging still) rather than stand on the wall
var sides: Array[StringName] = [&"left", &"right"]
const FINGER_TURN := 0.5 ## rad a finger bone may turn between two passes (a hand arriving at the ledge brings its fingers over in a few frames)
var _last_bone := {} ## bone -> [basis, frame] this modifier left last pass
var _last_hand_frame := {}
var _last_hand := {} ## side -> the hand's basis (skeleton space) this modifier left last pass
var debug_gap := {} ## "side/finger" -> the lowest skin-to-surface distance of that finger after the pass (m; negative: inside the ledge)
var debug_pose := {} ## "side/finger" -> the chain's joints [world position] after the pass
var debug_toe := {} ## side -> [pitch applied (rad), the toe tip's distance to the wall face after (m)]
var _foot_pitch := {} ## side -> the pitch applied last pass (rad)
var debug_palm := {} ## side -> the palm's distance to the wall's face (hooked) (m)


func _process_modification_with_delta(_delta: float) -> void:
	if hold == null or player_body == null:
		return
	amount = hold.weight if Engine.get_physics_frames() < active_until_frame else 0.0
	if amount <= 0.001:
		return
	var skel := get_skeleton()
	if skel == null:
		return
	_stay_last(skel)
	for side in sides:
		if hold._bones.has(side):
			_hand(skel, side)
		_foot(skel, side)
	_head(skel)


## Modifiers added later (the item hand IK, which relaxes the fingers) would run after this one and undo the fingers: this one moves itself to the end of the list.
func _stay_last(skel: Skeleton3D) -> void:
	var count := skel.get_child_count()
	if count > 0 and skel.get_child(count - 1) != self and skel.get_child(count - 1) is SkeletonModifier3D:
		skel.move_child.call_deferred(self, count - 1)


## The neck and head turned about the vertical by `head_yaw` (the neck a share, the head the rest) and lifted by `head_pitch`: the look at the hand that reaches.
func _head(skel: Skeleton3D) -> void:
	if absf(head_yaw) < 0.002 and absf(head_pitch) < 0.002:
		return
	var up := (skel.global_transform.basis.inverse() * Vector3.UP).normalized()
	var neck := skel.find_bone(player_body.resolve_bone_name(&"Neck"))
	var head := skel.find_bone(player_body.resolve_bone_name(&"Head"))
	for entry in [[neck, 0.4], [head, 0.6]]:
		var bone: int = entry[0]
		if bone < 0:
			continue
		var share: float = entry[1]
		var pose := skel.get_bone_global_pose(bone)
		var sideways := up.cross(pose.basis.y).normalized() # (the head's own side axis for the lift: a nod about the way the face points is not wanted here)
		pose.basis = Basis(up, head_yaw * share * amount) * pose.basis
		if sideways.length_squared() > 0.5:
			pose.basis = Basis(pose.basis.x.normalized(), -head_pitch * share * amount) * pose.basis
		skel.set_bone_global_pose(bone, pose)


func _hand(skel: Skeleton3D, side: StringName) -> void:
	var to_skeleton := skel.global_transform.basis.inverse()
	var from_skeleton := skel.global_transform.affine_inverse()
	var up := (to_skeleton * Vector3.UP).normalized()
	var toward := (to_skeleton * normal).normalized() # (out of the wall, toward the player)
	var away := -toward
	var plane := (from_skeleton * Vector3(0.0, float(plane_y_side.get(side, plane_y)), 0.0)).dot(up) # (up . x = plane: the top)
	var face := (from_skeleton * (lip_side.get(side, lip) as Vector3)).dot(toward) # (toward . x = face: the wall's face)
	_orient_hand(skel, side, up, away)
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	for finger in FINGERS:
		var chain: Array[int] = []
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + str(joint + 1))))
			if bone >= 0:
				chain.append(bone)
		if chain.size() < 3:
			continue
		var radius: float = (PlayerHandHoldIKModifier.FINGER_RADIUS[finger] as float) + SKIN_GAP
		var joints := mini(chain.size() - 1, 3)
		var on_face := false # (the thumb goes over the lip too, beside the index; against the face it stuck up above the ledge)
		for k in joints:
			if on_face:
				_lay(skel, chain[k], chain[k + 1], up, toward, face + radius)
			else:
				_lay(skel, chain[k], chain[k + 1], away, up, plane + radius)
		var joints_at := []
		for bone in chain:
			joints_at.append(skel.global_transform * skel.get_bone_global_pose(bone).origin)
		debug_pose[String(side) + "/" + finger] = joints_at
		if on_face:
			debug_gap[String(side) + "/" + finger] = _lowest(skel, chain, toward, face, radius - SKIN_GAP)
		else:
			debug_gap[String(side) + "/" + finger] = _lowest(skel, chain, up, plane, radius - SKIN_GAP, toward, face)
	var hand_origin := skel.get_bone_global_pose(hold._bones[side][2]).origin
	debug_palm[side] = hand_origin.dot(toward) - face - PlayerHandHoldIKModifier.PALM_SKIN


## The hand turned about the wrist by `amount`: hooked (`hook` 1) the fingers point up and the palm faces the wall; flat (0) the fingers point away and the palm faces down; blended between.
func _orient_hand(skel: Skeleton3D, side: StringName, up: Vector3, away: Vector3) -> void:
	var hand: int = hold._bones[side][2]
	var palm := hold._palm_normal(skel, side)
	var fingers := hold._fingers_direction(skel, side)
	if palm == Vector3.ZERO or fingers == Vector3.ZERO:
		return
	var palm_now := (palm - fingers * palm.dot(fingers)).normalized()
	var flat := _turn_for(fingers, palm_now, (away - up * away.dot(up)).normalized(), -up)
	var hooked := _turn_for(fingers, palm_now, up, away)
	var turn := flat.slerp(hooked, clampf(hook, 0.0, 1.0))
	var pose := skel.get_bone_global_pose(hand)
	pose.basis = Basis(Quaternion.IDENTITY.slerp(turn, amount)) * pose.basis
	if _last_hand.has(side) and Engine.get_physics_frames() - int(_last_hand_frame.get(side, -99)) <= 2: # (it turns on from where it was last pass, not in one jump)
		var before: Quaternion = (_last_hand[side] as Basis).get_rotation_quaternion()
		var wanted := pose.basis.get_rotation_quaternion()
		var angle := before.angle_to(wanted)
		if angle > MAX_TURN:
			pose.basis = Basis(before.slerp(wanted, MAX_TURN / angle))
	_last_hand[side] = pose.basis
	_last_hand_frame[side] = Engine.get_physics_frames()
	skel.set_bone_global_pose(hand, pose)


## The rotation that takes the hand (fingers along `fingers`, palm facing `palm_now`) to fingers along `aim`, the palm facing `facing`.
func _turn_for(fingers: Vector3, palm_now: Vector3, aim: Vector3, facing: Vector3) -> Quaternion:
	var palm_wanted := (facing - aim * facing.dot(aim)).normalized()
	if palm_now.length_squared() < 0.5 or palm_wanted.length_squared() < 0.5 or aim.length_squared() < 0.5:
		return Quaternion.IDENTITY
	var turn := Basis(palm_wanted, aim, palm_wanted.cross(aim)) * Basis(palm_now, fingers, palm_now.cross(fingers)).inverse()
	return turn.get_rotation_quaternion()


## `bone` turned (the shortest way) so its child lands at height `child_height` (n . x) in front of it along `along` (the direction the finger runs, flattened onto the surface); by `amount`.
## `n` is the surface's normal (out of it).
func _lay(skel: Skeleton3D, bone: int, child: int, along: Vector3, n: Vector3, child_height: float) -> void:
	var pose := skel.get_bone_global_pose(bone)
	var current := skel.get_bone_global_pose(child).origin - pose.origin
	var length := current.length()
	if length < 0.0001:
		return
	var flat := along - n * along.dot(n)
	if flat.length_squared() < 0.000001:
		return
	var drop := child_height - pose.origin.dot(n)
	if absf(drop) >= length * 0.98: # (cannot reach that height with this bone)
		drop = signf(drop) * length * 0.98
	var wanted := flat.normalized() * sqrt(length * length - drop * drop) + n * drop
	var turn := Quaternion(current / length, wanted.normalized())
	var full := Basis(turn) * pose.basis
	pose.basis = pose.basis.slerp(full, amount)
	var last: Array = _last_bone.get(bone, [])
	if not last.is_empty() and Engine.get_physics_frames() - int(last[1]) <= 2:
		var before: Quaternion = (last[0] as Basis).get_rotation_quaternion()
		var target_turn := pose.basis.get_rotation_quaternion()
		var angle := before.angle_to(target_turn)
		if angle > FINGER_TURN:
			pose.basis = Basis(before.slerp(target_turn, FINGER_TURN / angle))
	_last_bone[bone] = [pose.basis, Engine.get_physics_frames()]
	skel.set_bone_global_pose(bone, pose)


## How far the finger's lowest point (bone joints minus the flesh radius) is off the surface (n . x = plane).
func _lowest(skel: Skeleton3D, chain: Array[int], n: Vector3, plane: float, radius: float, toward := Vector3.ZERO, face := 0.0) -> float:
	var lowest := INF
	for bone in chain:
		var at := skel.get_bone_global_pose(bone).origin
		if toward != Vector3.ZERO and at.dot(toward) > face + 0.004:
			continue # (a joint in front of the wall's face is below the lip, in the air: only what is over the top is held to its surface)
		lowest = minf(lowest, at.dot(n) - radius - plane)
	return lowest


## The foot pitched up about the ankle (toes toward the sky) by the least that keeps the toe bones off the wall's face: with the toes pointing at the wall a flat foot has its tip a few centimetres in it.
func _foot(skel: Skeleton3D, side: StringName) -> void:
	var prefix := "Right" if side == &"right" else "Left"
	var foot := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "Foot")))
	var toe := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "ToeBase")))
	if foot < 0 or toe < 0:
		return
	var to_skeleton := skel.global_transform.basis.inverse()
	var from_skeleton := skel.global_transform.affine_inverse()
	var up := (to_skeleton * Vector3.UP).normalized()
	var toward := (to_skeleton * normal).normalized()
	var face := (from_skeleton * lip).dot(toward)
	var top := (from_skeleton * Vector3(0.0, plane_y, 0.0)).dot(up)
	var pose := skel.get_bone_global_pose(foot)
	var ankle := pose.origin
	var toe_at := skel.get_bone_global_pose(toe).origin
	var tip_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "Toe_End")))
	var tip_at := skel.get_bone_global_pose(tip_bone).origin if tip_bone >= 0 else toe_at + (toe_at - ankle) * 0.4
	var wanted := 0.0
	if ankle.dot(up) < top - 0.02: # (a foot above the lip is on the top, not against the face)
		var axis := toward.cross(up).normalized()
		var before: float = _foot_pitch.get(side, 0.0)
		# the least turn, each way about the axis, that keeps the toes off the wall (found exactly: a coarse search moved the toe in 5 mm steps, a shake); the way it already turns is kept
		# unless the other is much smaller (the two crossing made the toe jump 25 mm back and forth)
		var plus := _clear_angle(ankle, toe_at, tip_at, axis, 1.0, toward, face)
		var minus := _clear_angle(ankle, toe_at, tip_at, axis, -1.0, toward, face)
		var keep_sign := signf(before) if absf(before) > 0.01 else 0.0
		var chosen := 0.0
		if dangle > 0.5 and minus >= 0.0: # (a dangling foot relaxes toes down, it does not lift them to the wall)
			chosen = -minus
		elif plus >= 0.0 and minus >= 0.0:
			if keep_sign > 0.0:
				chosen = plus if plus <= minus * 2.0 else -minus
			elif keep_sign < 0.0:
				chosen = -minus if minus <= plus * 2.0 else plus
			else:
				chosen = plus if plus <= minus else -minus
		elif plus >= 0.0:
			chosen = plus
		elif minus >= 0.0:
			chosen = -minus
		if chosen <= 0.0: # (and hangs with a little droop of its own, more the more it dangles, the clearance only adds to it)
			chosen = minf(chosen, -dangle * FOOT_DROOP)
		wanted = chosen
		var step := PITCH_UP_RATE if absf(wanted) > absf(before) else PITCH_UP_RATE * 0.5
		wanted = lerpf(before, move_toward(before, wanted * amount, step), PITCH_FOLLOW) # (and smoothed: the solution itself moves a little every frame)
		if absf(wanted) > 0.001:
			pose.basis = Basis(axis, wanted) * pose.basis
			skel.set_bone_global_pose(foot, pose)
	else:
		wanted = move_toward(float(_foot_pitch.get(side, 0.0)), 0.0, PITCH_UP_RATE * 0.5)
	_foot_pitch[side] = wanted
	var after_tip := skel.get_bone_global_pose(tip_bone).origin if tip_bone >= 0 else skel.get_bone_global_pose(toe).origin
	debug_toe[side] = [wanted, after_tip.dot(toward) - face]


## The smallest turn (rad, 0 up to 1.5) of the foot about `axis` in the direction `sign` that puts the toe base and tip off the wall's face by their clearances; -1 when none does. A coarse
## search brackets it and a bisection makes it exact.
func _clear_angle(ankle: Vector3, toe_at: Vector3, tip_at: Vector3, axis: Vector3, sign: float, toward: Vector3, face: float) -> float:
	if _clear(ankle, toe_at, tip_at, axis, 0.0, toward, face):
		return 0.0
	var low := 0.0
	var high := 0.05
	while high <= 1.5 and not _clear(ankle, toe_at, tip_at, axis, high * sign, toward, face):
		low = high
		high += 0.05
	if high > 1.5:
		return -1.0
	for i in 9:
		var mid := (low + high) * 0.5
		if _clear(ankle, toe_at, tip_at, axis, mid * sign, toward, face):
			high = mid
		else:
			low = mid
	return high


func _clear(ankle: Vector3, toe_at: Vector3, tip_at: Vector3, axis: Vector3, angle: float, toward: Vector3, face: float) -> bool:
	return (ankle + _rotated(tip_at - ankle, axis, angle)).dot(toward) - face >= TOE_TIP_CLEARANCE and (ankle + _rotated(toe_at - ankle, axis, angle)).dot(toward) - face >= TOE_BASE_CLEARANCE


func _rotated(v: Vector3, axis: Vector3, angle: float) -> Vector3:
	return v.rotated(axis, angle)

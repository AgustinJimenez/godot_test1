class_name PlayerLedgeHandModifier
extends SkeletonModifier3D
## The hands on a ledge's top: runs after PlayerHandHoldIKModifier (which puts the wrists where they belong). Each hand turns palm down with the fingers pointing away from the player, over the
## ledge's top surface; the fingers and the thumb then lie ON that surface: every joint is one finger-radius above the plane (the skin touches it, no gap, no clipping), the finger's own
## spread and sideways direction kept. `amount` (0..1) fades it in and out; `plane_y` is the top's height (world), `normal` the horizontal direction out of the wall (toward the player).

const FINGERS := ["Index", "Middle", "Ring", "Pinky", "Thumb"]
const SKIN_GAP := 0.001 ## m kept between the skin and the surface (a touch, not a push)
const CURL := 0.0 ## m: how much the finger tips come down past the line of the pads (a slight arch is a hand pressing; 0: lying flat)

var hold: PlayerHandHoldIKModifier
var player_body: PlayerBody
var amount := 0.0 ## set from the hand IK's weight each pass while the climb feeds a ledge (`active_until_frame`)
var active_until_frame := 0
var plane_y := 0.0
var normal := Vector3.BACK
var sides: Array[StringName] = [&"left", &"right"]
const MAX_TURN := 0.6 ## rad a hand may turn between two passes (the arm's elbow can flip when a hand is dragged: the hand does not follow in one frame)
var _last_hand_frame := {}
var _last_hand := {} ## side -> the hand's basis (skeleton space) this modifier left last pass
var debug_gap := {} ## "side/finger" -> the lowest skin-to-plane distance of that finger after the pass (m; negative: inside the ledge)


func _process_modification_with_delta(_delta: float) -> void:
	if hold == null or player_body == null:
		return
	amount = hold.weight if Engine.get_physics_frames() < active_until_frame else 0.0
	if amount <= 0.001:
		return
	var skel := get_skeleton()
	if skel == null:
		return
	for side in sides:
		if hold._bones.has(side):
			_hand(skel, side)


func _hand(skel: Skeleton3D, side: StringName) -> void:
	var to_skeleton := skel.global_transform.basis.inverse()
	var up := (to_skeleton * Vector3.UP).normalized()
	var plane := (skel.global_transform.affine_inverse() * Vector3(0.0, plane_y, 0.0)).dot(up) # (n . x = plane)
	_orient_hand(skel, side, up, (to_skeleton * -normal).normalized())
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
		var joints := mini(chain.size() - 1, 3) # (the bones that aim at a child: base, middle; the third at the leaf when there is one)
		for k in joints:
			_lay(skel, chain[k], chain[k + 1], up, plane + radius - (CURL if k == joints - 1 else 0.0))
		debug_gap[String(side) + "/" + finger] = _lowest(skel, chain, up, plane, radius - SKIN_GAP)


## The hand turned about the wrist: fingers along `away` (horizontal), the palm facing down, by `amount`.
func _orient_hand(skel: Skeleton3D, side: StringName, up: Vector3, away: Vector3) -> void:
	var hand: int = hold._bones[side][2]
	var palm := hold._palm_normal(skel, side)
	var fingers := hold._fingers_direction(skel, side)
	if palm == Vector3.ZERO or fingers == Vector3.ZERO:
		return
	var aim := (away - up * away.dot(up)).normalized()
	var facing := -up
	var palm_now := (palm - fingers * palm.dot(fingers)).normalized()
	var palm_wanted := (facing - aim * facing.dot(aim)).normalized()
	if palm_now.length_squared() < 0.5 or palm_wanted.length_squared() < 0.5:
		return
	var turn := Basis(palm_wanted, aim, palm_wanted.cross(aim)) * Basis(palm_now, fingers, palm_now.cross(fingers)).inverse()
	var pose := skel.get_bone_global_pose(hand)
	pose.basis = Basis(Quaternion.IDENTITY.slerp(turn.get_rotation_quaternion(), amount)) * pose.basis
	if _last_hand.has(side) and Engine.get_physics_frames() - int(_last_hand_frame.get(side, -99)) <= 2: # (it turns on from where it was last pass, not in one jump)
		var before: Quaternion = (_last_hand[side] as Basis).get_rotation_quaternion()
		var wanted := pose.basis.get_rotation_quaternion()
		var angle := before.angle_to(wanted)
		if angle > MAX_TURN:
			pose.basis = Basis(before.slerp(wanted, MAX_TURN / angle))
	_last_hand[side] = pose.basis
	_last_hand_frame[side] = Engine.get_physics_frames()
	skel.set_bone_global_pose(hand, pose)


## `bone` turned (the shortest way) so its child lands at height `child_height` (n . x) in front of it along the bone's own horizontal direction; by `amount`.
func _lay(skel: Skeleton3D, bone: int, child: int, up: Vector3, child_height: float) -> void:
	var pose := skel.get_bone_global_pose(bone)
	var along := skel.get_bone_global_pose(child).origin - pose.origin
	var length := along.length()
	if length < 0.0001:
		return
	var flat := along - up * along.dot(up)
	if flat.length_squared() < 0.000001:
		return
	var drop := child_height - pose.origin.dot(up)
	if absf(drop) >= length * 0.98: # (cannot reach that height with this bone)
		drop = signf(drop) * length * 0.98
	var wanted := flat.normalized() * sqrt(length * length - drop * drop) + up * drop
	var turn := Quaternion(along / length, wanted.normalized())
	var full := Basis(turn) * pose.basis
	pose.basis = pose.basis.slerp(full, amount)
	skel.set_bone_global_pose(bone, pose)


## How far the finger's lowest point (bone joints minus the flesh radius) is above the plane.
func _lowest(skel: Skeleton3D, chain: Array[int], up: Vector3, plane: float, radius: float) -> float:
	var lowest := INF
	for bone in chain:
		lowest = minf(lowest, skel.get_bone_global_pose(bone).origin.dot(up) - radius - plane)
	return lowest

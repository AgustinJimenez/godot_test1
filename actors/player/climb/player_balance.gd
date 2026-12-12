class_name PlayerBalance
extends RefCounted
## Walking carefully on a narrow platform (a beam, a pipe, a ledge): when the ground under the
## feet falls away on both sides the player slows down (no sprinting) and stretches the arms out
## sideways to balance (the hand IK of the climb module, so it works with any walk clip).
## Driven by PlayerClimb while it is FREE; `balancing` tells the others.

const SIDE_PROBE := 0.45 # m to each side of the feet where ground is looked for
const VOID_DEPTH := 0.6 # m under the feet that counts as "no ground" at the side
const SLOW_SPEED := 1.1 # m/s walk speed on a narrow platform
const ARM_SPREAD := 0.75 # m each hand goes out from the body
const ARM_HEIGHT := 1.35 # m above the feet
const ARM_RATE := 6.0 # 1/s the arms go out and come back
const EDGE_PROBE := 0.28 # m from the feet to the side where the ground is looked for: none there, and the keys push that way, is a push off the beam
const COMMIT_TIME := 0.5 # s a push off the beam is fought; held longer it commits and the body falls
const WOBBLE_RISE := 6.0 # 1/s the flail grows while the push is held against the edge
const WOBBLE_FALL := 2.5 # 1/s it dies away once the push stops (the body has caught itself)
const WOBBLE_RATE := 11.0 # rad/s of the flail
const HOLD_TIME := 0.25 # s the narrow reading must last (a seam in the floor is not a beam)
const TURN_RATE := deg_to_rad(140.0) # rad/s the body pivots on the beam (a reversal takes about 1.3 s)
const TURN_WALK_FROM := deg_to_rad(18.0) # the turn left above which the walk starts to slow ...
const TURN_WALK_TO := deg_to_rad(50.0) # ... and above which the body stands and pivots

var balancing := false
var turn_enabled := true ## on a beam the body faces the way it goes and pivots on the spot to turn (the camera does not move with it)
var turning := false ## the body is pivoting now (it stands: the walk waits for the turn)
var turns_made := 0
var edge_catch_enabled := true ## pushing toward the void off a beam: for COMMIT_TIME the body fights for its balance (the arms flail, it hardly moves), a held push then commits to the fall
var wobble := 0.0 ## 0..1 how hard the body is fighting for its balance (the arms' flail)
var wobbles_made := 0 ## stumbles begun (for the lab)
var wobble_peak := 0.0
var _wobble_time := 0.0
var _push_held := 0.0
var _committed := false
var arm_weight := 0.0

var _player: Player
var _hands: PlayerHandHoldIKModifier
var _walk_speed := 0.0
var _sprint_speed := 0.0
var _narrow_time := 0.0
var _wide_time := 0.0


func setup(player: Player, hands: PlayerHandHoldIKModifier) -> PlayerBalance:
	_player = player
	_hands = hands
	_walk_speed = player.walk_speed
	_sprint_speed = player.sprint_speed
	return self


## Everything it did to the body undone: the walk speeds back, no pivot, no flail, the arms down (another state has the body, or the climb is switched off).
func reset() -> void:
	balancing = false
	turning = false
	wobble = 0.0
	arm_weight = 0.0
	_push_held = 0.0
	_committed = false
	_narrow_time = 0.0
	_wide_time = 0.0
	if _player != null:
		_player.walk_speed = _walk_speed
		_player.sprint_speed = _sprint_speed


func update(delta: float) -> void:
	var narrow := _player.is_on_floor() and _is_narrow()
	_narrow_time = _narrow_time + delta if narrow else 0.0
	_wide_time = 0.0 if narrow else _wide_time + delta
	if not balancing and _narrow_time >= HOLD_TIME:
		balancing = true
	elif balancing and _wide_time >= HOLD_TIME:
		balancing = false
	var pace := _turn(delta) if balancing and turn_enabled else 1.0
	if edge_catch_enabled and balancing and _push_held > 0.0 and not _committed:
		pace *= 1.0 - 0.92 * wobble # (the body fights the push: it hardly moves toward the void; a held push commits and lets go)
	_player.walk_speed = minf(_walk_speed, SLOW_SPEED) * pace if balancing else _walk_speed
	_player.sprint_speed = _player.walk_speed if balancing else _sprint_speed
	arm_weight = move_toward(arm_weight, 1.0 if balancing else 0.0, ARM_RATE * delta)
	var pushing_off: bool = edge_catch_enabled and balancing and _pushing_off()
	_push_held = _push_held + delta if pushing_off else 0.0
	_committed = pushing_off and (_committed or _push_held >= COMMIT_TIME)
	if pushing_off and wobble <= 0.01:
		wobbles_made += 1
	wobble = move_toward(wobble, 1.0 if pushing_off else 0.0, (WOBBLE_RISE if pushing_off else WOBBLE_FALL) * delta)
	wobble_peak = maxf(wobble_peak, wobble)
	_wobble_time += delta
	_place_arms()


## The body faces the way it goes: the direction the keys ask (relative to the camera), the turn left to it taken at TURN_RATE with the camera staying where it is; the walk keeps only the share the
## turn left allows, so a reversal on the beam is a slow pivot on the spot and then a walk. Returns the share of the walk speed (1 when nothing is asked).
func _turn(delta: float) -> float:
	var input := _player.debug_movement_input
	var was := turning
	turning = false
	if input.length() < 0.3:
		return 1.0
	var wish := _player.look_basis() * Vector3(input.x, 0.0, input.y)
	var face := -_player.global_basis.z
	var angle := Vector2(face.x, face.z).angle_to(Vector2(wish.x, wish.z))
	var result := ClimbMotion.beam_turn(-angle, TURN_RATE, TURN_WALK_FROM, TURN_WALK_TO, delta)
	_player.turn_body(result.x)
	turning = absf(angle) > TURN_WALK_TO
	if turning and not was:
		turns_made += 1
	return result.y


## The keys push toward a side of the body where there is no ground just beside the feet (the beam's edge), along the axis that reads as narrow.
func _pushing_off() -> bool:
	var input := _player.debug_movement_input
	if input.length() < 0.3:
		return false
	var wish := _player.look_basis() * Vector3(input.x, 0.0, input.y)
	var feet := _player.global_position
	var space := _player.get_world_3d().direct_space_state
	var exclude: Array[RID] = [_player.get_rid()]
	for axis: Vector3 in [_player.global_basis.x, _player.global_basis.z]:
		var flat := Vector3(axis.x, 0.0, axis.z).normalized()
		if not _void_both_sides(axis):
			continue
		for side: float in [-1.0, 1.0]:
			if wish.dot(flat * side) < 0.4:
				continue
			var from := feet + flat * side * EDGE_PROBE + Vector3.UP * 0.3
			var query := PhysicsRayQueryParameters3D.create(from, from - Vector3.UP * (0.3 + VOID_DEPTH), _player.collision_mask, exclude)
			if space.intersect_ray(query).is_empty():
				return true
	return false


## Ground under the feet but none a little to either side (the void is deeper than VOID_DEPTH), across either of the body's two axes: a body pivoting on a beam has the beam along its right axis
## for a moment, and it is still on a beam.
func _is_narrow() -> bool:
	return _void_both_sides(_player.global_basis.x) or _void_both_sides(_player.global_basis.z)


func _void_both_sides(axis: Vector3) -> bool:
	var feet := _player.global_position
	var flat := Vector3(axis.x, 0.0, axis.z).normalized()
	var mask := _player.collision_mask
	var exclude: Array[RID] = [_player.get_rid()]
	var space := _player.get_world_3d().direct_space_state
	for side: float in [-1.0, 1.0]:
		var from := feet + flat * side * SIDE_PROBE + Vector3.UP * 0.3
		var query := PhysicsRayQueryParameters3D.create(from, from - Vector3.UP * (0.3 + VOID_DEPTH),
				mask, exclude)
		if not space.intersect_ray(query).is_empty():
			return false
	return true


func _place_arms() -> void:
	if _hands == null:
		return
	if arm_weight <= 0.0:
		if _hands.weight > 0.0 and _hands.targets.has(&"_balance"):
			_hands.weight = 0.0
			_hands.targets.clear()
		return
	var feet := _player.global_position
	var right := _player.global_basis.x
	var ahead := -_player.global_basis.z * 0.1
	var height := Vector3.UP * ARM_HEIGHT
	var flail := wobble * sin(_wobble_time * WOBBLE_RATE) # (the arms wheel against each other: one up and back, the other down and forward)
	var spread := right * ARM_SPREAD * (1.0 + 0.25 * wobble)
	var forward := -_player.global_basis.z
	_hands.targets = {&"left": feet - spread + height + ahead + Vector3.UP * 0.35 * flail + forward * 0.3 * flail,
			&"right": feet + spread + height + ahead - Vector3.UP * 0.35 * flail - forward * 0.3 * flail, &"_balance": feet}
	_hands.weight = arm_weight

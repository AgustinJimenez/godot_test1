class_name ClimbWall
extends RefCounted
## Free climbing on a wall of holds (bricks, pegs, handles): every Node3D in the group `climb_hold`
## is a hold, its +Z the way out of the wall. The hands sit on two holds; the stick picks the next
## hold for one hand (up, down, sideways or diagonal), alternating hands, and the body follows the
## hands. Reaching the top of the wall hands over to the ledge hang (PlayerClimb). The searches and
## the state are native (`ClimbWallNative`, native/planet_crust/src/climb_wall_native.cpp); this is its
## face: it gives the input and the player's place, and writes what comes back to the node and the IK.

const GROUP := &"climb_hold"

var native: Object = ClassDB.instantiate(&"ClimbWallNative") if ClassDB.class_exists(&"ClimbWallNative") else null
var normal: Vector3: ## out of the wall, from the first hold
	get: return native.get_normal() if native != null else Vector3.BACK

var _climb: PlayerClimb
var _player: Player


func setup(climb: PlayerClimb, player: Player) -> ClimbWall:
	_climb = climb
	_player = player
	if native != null:
		native.setup(PlayerClimb.SHOULDER_BACK, PlayerClimb.KNEE_SIDE, PlayerClimb.KNEE_INTO)
	return self


## Catch two holds near the hands' rest spot (the holds in the tree are read now: they may come and go); false when none is close enough.
func begin() -> bool:
	return native != null and native.begin(_player.global_position, _player.get_tree().get_nodes_in_group(GROUP))


## One physics step. `input` is x right, y backward (the move stick). Returns false when the wall
## lets go of the player (the caller then decides: ledge, drop).
func update(delta: float, input: Vector2) -> bool:
	var step: Dictionary = native.update(delta, input, _player.global_position, _climb.hang_drop())
	if bool(step.get("done", false)):
		return false # (the holds the hands were on are gone)
	_player.global_position = step["position"]
	_climb.face(-normal, delta)
	var hands := _climb.hands
	if hands == null:
		return true
	hands.targets = step["hands"]
	hands.weight = 1.0
	hands.foot_targets.clear()
	hands.foot_targets.merge(step["feet"], true)
	hands.knee_way = step["knee_way"]
	hands.knee_ways.merge(step["knee_ways"], true)
	hands.foot_weight = step["foot_weight"]
	return true


## True when the stick asks for UP and no hold is above: the wall is over (a ledge may be near).
func at_top(input: Vector2) -> bool:
	return native.at_top(input, _player.global_position, _climb.hang_drop())


## True when the stick asks for a way and neither hand has a hold that way.
func pick_blocked(input: Vector2) -> bool:
	return native.pick_blocked(input, _player.global_position, _climb.hang_drop())

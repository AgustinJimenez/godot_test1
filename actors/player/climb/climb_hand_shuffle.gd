class_name ClimbHandShuffle
extends RefCounted
## Hand over hand along a ledge, the hand first and then the body: the hand on the side the body is going reaches ahead (the body waits), the body shifts over that planted hand, then the other
## hand comes up to its place. No two cycles are alike: each draws its own step length, hop time, hesitation and effort from `rng`. Positions are one number each: how far along the ledge (the
## body's "right") the hand is. The maths and the state are native (`ClimbShuffleNative`, native/planet_crust/src/climb_shuffle_native.cpp); this is its face for the scripts.

const HOME := 0.22 # m each hand sits from the body when it is still
const READY := 0
const REACH := 1
const SHIFT := 2
const CATCH := 3

var native: Object = ClassDB.instantiate(&"ClimbShuffleNative") if ClassDB.class_exists(&"ClimbShuffleNative") else null
var rng := RandomNumberGenerator.new()
var home: float: ## m each hand sits from the body when still (a clip with a wider grip sets it)
	get: return native.get_home()
	set(value): native.set_home(value)
var hops: int: ## counted for the lab checks
	get: return native.get_hops()
var cycles: int:
	get: return native.get_cycles()
var effort: float: ## this cycle's effort (0.7 - 1.15)
	get: return native.get_effort()


func _init() -> void:
	rng.randomize()
	if native != null:
		native.set_rng(rng)


func set_seed(seed_value: int) -> void:
	rng.seed = seed_value


func reset(body_u: float) -> void:
	native.reset(body_u)


func phase() -> int:
	return native.phase()


func direction() -> float:
	return native.direction()


## How far into the phase it is (0..1).
func progress(body_u: float) -> float:
	return native.progress(body_u)


## How fast the body may shift now (a share of the shimmy speed).
func body_speed(want: float, body_u: float) -> float:
	return native.body_speed(want, body_u)


## A cycle: REACH (the leading hand goes a step ahead), SHIFT (the body follows), CATCH (the trailing hand comes up).
func update(body_u: float, want: float, delta: float) -> void:
	native.update(body_u, want, delta)


## True while a shimmy cycle is going on: the body hangs higher then.
func cycling(want: float) -> bool:
	return native.cycling(want)


## A hand is in the air.
func hopping() -> bool:
	return native.hopping()


## This hand is in the air.
func in_air(side: StringName) -> bool:
	return native.in_air(side)


## Where the hand is along the ledge.
func along(side: StringName) -> float:
	return native.along(side)


## The hand takes a slightly different hold on the ledge: its place moves by `by` (m).
func nudge(side: StringName, by: float) -> void:
	native.nudge(side, by)


## How far the hand is lifted off the ledge (m).
func lift(side: StringName) -> float:
	return native.lift(side)

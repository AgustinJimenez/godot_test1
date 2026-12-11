class_name ClimbFootSteps
extends RefCounted
## The feet of a hang: they stand on the wall face and are not carried along with the body. While the body shimmies a foot that has fallen too far behind its place steps; hanging still a foot now
## and then re-seats; a hanging body sways and swings after a catch. Positions are one number each, as the hands' (`ClimbHandShuffle`). The maths and the state are native (`ClimbFeetNative`,
## native/planet_crust/src/climb_feet_native.cpp); this is its face for the scripts.

var native: Object = ClassDB.instantiate(&"ClimbFeetNative") if ClassDB.class_exists(&"ClimbFeetNative") else null
var rng: RandomNumberGenerator: ## the shimmy's, so a seed repeats the legs too
	set(value):
		rng = value
		if native != null:
			native.set_rng(value)
var stance: float: ## 0 the legs dangle, 1 the feet are set on the wall to climb: the climb moves it
	get: return native.get_stance()
	set(value): native.set_stance(value)
var steps: int: ## counted for the lab checks
	get: return native.get_steps()
var step_lengths: Array:
	get: return native.get_step_lengths()


func _init() -> void:
	rng = RandomNumberGenerator.new()


## A hop is coming: the feet will be carried to where they stand for the new hold (`glide` moves them as the hop goes).
func begin_glide(to_body_u: float) -> void:
	native.begin_glide(to_body_u)


func glide(e: float) -> void:
	native.glide(e)


func reset(body_u: float, rephase := true) -> void:
	native.reset(body_u, rephase)


## The catch swings the legs like pendulums.
func kick(amount: float) -> void:
	native.kick(amount)


## `shifting`: the body is moving now (a foot waits for it to stop).
func update(body_u: float, want: float, shifting: bool, delta: float) -> void:
	native.update(body_u, want, shifting, delta)


func slow_step(side: StringName, by: float, by_h: float, duration: float) -> void:
	native.slow_step(side, by, by_h, duration)


func along(side: StringName) -> float:
	return native.along(side)


## The height the foot stands at on the wall (m above the capsule's base), no lift or dangle.
func standing_height(side: StringName) -> float:
	return native.standing_height(side)


func height(side: StringName) -> float:
	return native.height(side)


func out(side: StringName) -> float:
	return native.out(side)


func sway(side: StringName, time: float, amount := 1.0) -> Vector3:
	return native.sway(side, time, amount)


func knee(side: StringName, time: float) -> Vector2:
	return native.knee(side, time)


func stepping() -> bool:
	return native.stepping()

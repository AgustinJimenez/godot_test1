class_name ClimbFootSteps
extends RefCounted
## The feet of a hang: they stand on the wall face and are not carried along with the body. While the body shimmies a foot that has fallen too far behind its place steps (it swings out from
## the wall, a little up, and lands at its place again); while the hands are still hanging a foot now and then re-seats (lifts, lands a hand's width higher or lower); a hanging body sways a little.
## Positions are one number each, as the hands' (`ClimbHandShuffle`): how far along the ledge (the body's "right") the foot is.

const HIGH := 0.62 # m above the capsule's base: the raised foot (the one on the side the body goes)
const LOW := 0.36 # and the other
const LATERAL := 0.17 # m each foot's place is from the body's middle
const LIMIT := 0.26 # m a foot may be from its place before it steps
const AHEAD := 0.06 # m past its place a step lands (the body keeps going)
const FOOT_SPEED := 0.8 # m/s a foot travels in a step (a step takes at least MIN_TIME)
const MIN_TIME := 0.3 # s
const SWING_OUT := 0.10 # m a stepping foot swings out from the wall
const SWING_UP := 0.05 # m and up
const RESEAT_AFTER := 2.4 # s of standing still before a foot re-seats
const RESEAT_RISE := 0.07 # m the re-seated foot's height changes (up, then back down the next time)
const SWAY := 0.012 # m the feet's idle sway

var steps := 0 # counted for the lab checks
var _u := {&"left": 0.0, &"right": 0.0}
var _h := {&"left": HIGH, &"right": LOW} # m above the capsule's base: where each foot stands on the wall
var _raised := &"left" # the side of the raised foot: the side the body last went to
var _hop := {} # side -> {from, to, from_h, to_h, t}
var _idle := 0.0
var _next := &"left"


func reset(body_u: float) -> void:
	_u = {&"left": body_u - LATERAL, &"right": body_u + LATERAL}
	_h = {&"left": _height_of(&"left"), &"right": _height_of(&"right")}
	_hop.clear()
	_idle = 0.0


## `shifting`: the body is moving now (a foot waits for it to stop, the hands' cycle is the pace).
func update(body_u: float, want: float, shifting: bool, delta: float) -> void:
	for side: StringName in _hop.keys():
		var hop: Dictionary = _hop[side]
		hop["t"] = float(hop["t"]) + delta / float(hop["time"])
		var k := smoothstep(0.0, 1.0, minf(float(hop["t"]), 1.0))
		_u[side] = lerpf(hop["from"], hop["to"], k)
		_h[side] = lerpf(hop["from_h"], hop["to_h"], k)
		if float(hop["t"]) >= 1.0:
			_hop.erase(side)
	if want != 0.0 and _raised != (&"right" if want > 0.0 else &"left"): # (it turned round: the foot on the side it goes to is the raised one now)
		_raised = &"right" if want > 0.0 else &"left"
	if not _hop.is_empty() or shifting:
		return
	_idle = 0.0 if want != 0.0 else _idle + delta
	var worst := &""
	var most := LIMIT
	for side: StringName in _u:
		var place := body_u + (-LATERAL if side == &"left" else LATERAL)
		var drift := absf(float(_u[side]) - place)
		if drift > most:
			most = drift
			worst = side
	if worst != &"":
		var place := body_u + (-LATERAL if worst == &"left" else LATERAL)
		var toward := signf(place - float(_u[worst]))
		_start(worst, place + toward * AHEAD, _height_of(worst))
		return
	for side: StringName in _u: # (a foot whose height is not the one it should have: it steps to it, in place)
		if absf(float(_h[side]) - _height_of(side)) > 0.02:
			_start(side, float(_u[side]), _height_of(side))
			return
	if want == 0.0 and _idle >= RESEAT_AFTER:
		_idle = 0.0
		var side := _next
		_next = &"right" if side == &"left" else &"left"
		_start(side, float(_u[side]), _height_of(side) + (0.0 if absf(float(_h[side]) - _height_of(side)) > 0.01 else RESEAT_RISE))


func along(side: StringName) -> float:
	return float(_u[side])


## The foot's height above the capsule's base (m), a step's lift on top.
func height(side: StringName) -> float:
	return float(_h[side]) + SWING_UP * _arc(side)


## How far the foot is out from the wall face (m), on top of its usual distance.
func out(side: StringName) -> float:
	return SWING_OUT * _arc(side)


## The idle sway of the foot's height and distance from the wall (m), `time` the hang's time, the feet in opposite phases.
func sway(side: StringName, time: float) -> Vector2:
	var phase := 0.0 if side == &"left" else PI
	return Vector2(sin(time * 1.7 + phase), sin(time * 1.1 + phase + 1.0)) * SWAY


func _height_of(side: StringName) -> float:
	return HIGH if side == _raised else LOW


func stepping() -> bool:
	return not _hop.is_empty()


func _arc(side: StringName) -> float:
	if not _hop.has(side):
		return 0.0
	return sin(PI * minf(float((_hop[side] as Dictionary)["t"]), 1.0))


func _start(side: StringName, to: float, to_h: float) -> void:
	_hop[side] = {"from": float(_u[side]), "to": to, "from_h": float(_h[side]), "to_h": to_h, "t": 0.0, "time": maxf(MIN_TIME, absf(to - float(_u[side])) / FOOT_SPEED)}
	steps += 1

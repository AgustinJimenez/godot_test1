class_name ClimbFootSteps
extends RefCounted
## The feet of a hang: they stand on the wall face and are not carried along with the body. While the body shimmies a foot that has fallen too far behind its place steps (it swings out from
## the wall, a little up, and lands near its place again); while the hands are still hanging a foot now and then re-seats (lifts, lands a hand's width higher or lower); a hanging body sways a little.
## Positions are one number each, as the hands' (`ClimbHandShuffle`): how far along the ledge (the body's "right") the foot is.
## Nothing about a foot is the same twice: each step draws its own reaction delay, how far behind it lets itself fall, how far it lands ahead, its spacing from the body and its height on the wall,
## how far it swings out and up and how long it takes; the feet fidget now and then while the hands work; the order they go in changes. Drawn from `rng` (the shimmy's, so a seed repeats it).

const HIGH := 0.62 # m above the capsule's base: the raised foot (the one on the side the body goes)
const LOW := 0.36 # and the other
const LATERAL := 0.17 # m each foot's place is from the body's middle, on average
const LATERAL_VARY := 0.04 # m a step may land nearer or wider than that
const LIMIT := Vector2(0.18, 0.34) # m a foot may be from its place before it wants to step
const AHEAD := Vector2(0.0, 0.14) # m past its place a step lands (the body keeps going)
const REACTION := Vector2(0.0, 0.22) # s a foot waits after it wants to step
const HEIGHT_VARY := 0.05 # m a step may land higher or lower on the wall
const FOOT_SPEED := Vector2(0.6, 1.1) # m/s a foot travels in a step (a step takes at least MIN_TIME)
const MIN_TIME := 0.28 # s
const SWING_OUT := Vector2(0.05, 0.17) # m a stepping foot swings out from the wall
const SWING_UP := Vector2(0.02, 0.09) # m and up
const FIDGET_PER_SECOND := 0.35 # chance a second, while the hands work, that a foot makes a small adjustment
const RESEAT_AFTER := Vector2(4.5, 9.0) # s of hanging still before a foot re-seats (a person hangs a while before shifting a foot)
const RESEAT_SKIP := 0.35 # the chance a re-seat is skipped
const RESEAT_RISE := 0.05 # m the re-seated foot's height changes (up, then back down the next time)
const KICK_DECAY := 1.2 # s the legs' swing from a catch dies away in
const KICK_DEPTH := 0.11 # m toward / away from the wall at most
const KICK_ALONG := 0.06 # m along it
const KICK_RATE := 6.0 # rad/s
const SWAY := 0.012 # m the feet's idle sway (while climbing)
const DANGLE_HIGH := 0.20 # m above the capsule's base: the feet of a body hanging still (the legs nearly straight, the raised foot a little higher)
const DANGLE_LOW := 0.08
const DANGLE_OUT := 0.10 # m the dangling feet hang further from the wall (under the body, not pressed to it)
const DANGLE_SWING := Vector3(0.006, 0.03, 0.018) # m the dangling legs swing like weights: height, toward / away from the wall, along it

var _kick := 0.0 # how hard the catch swung the legs (0..1); it dies away over a second or two
var _kick_time := 0.0
var stance := 0.0 # 0 the legs dangle (a body hanging still), 1 the feet are set on the wall to climb (shimmy, pull-up): the climb moves it
var steps := 0 # counted for the lab checks
var step_lengths: Array[float] = [] # the lab checks that they differ
var rng := RandomNumberGenerator.new()
var _u := {&"left": 0.0, &"right": 0.0}
var _h := {&"left": HIGH, &"right": LOW} # m above the capsule's base: where each foot stands on the wall
var _lat := {&"left": 0.0, &"right": 0.0} # m: this foot's own spacing from its usual place (drawn per step)
var _hj := {&"left": 0.0, &"right": 0.0} # m: this foot's own height jitter (drawn per step)
var _limit := {&"left": 0.26, &"right": 0.26} # m: how far this foot lets itself fall behind (drawn per step)
var _wait := {&"left": -1.0, &"right": -1.0} # s: the reaction delay of a foot that wants to step (negative: it does not want to)
var _raised := &"left" # the side of the raised foot: the side the body last went to
var _hop := {} # side -> {from, to, from_h, to_h, t, time, out, up}
var _idle := 0.0
var _reseat_in := 6.0
var _raised_applied := &"" # the raised side the feet's heights were last set for
var _phases := {&"left": [0.0, 1.0, 2.0], &"right": [3.0, 4.0, 5.0]} # the idle sway's own phases


## A hop is coming: the feet will be carried to where they stand for the new hold (`glide` moves them as the hop goes), not put there when it ends.
func begin_glide(to_body_u: float) -> void:
	_glide_from = {&"left": [float(_u[&"left"]), float(_h[&"left"])], &"right": [float(_u[&"right"]), float(_h[&"right"])]}
	_glide_to = {&"left": [to_body_u - LATERAL, _height_of(&"left")], &"right": [to_body_u + LATERAL, _height_of(&"right")]}
	_lat = {&"left": 0.0, &"right": 0.0}
	_hj = {&"left": 0.0, &"right": 0.0}
	_hop.clear()
	_wait = {&"left": -1.0, &"right": -1.0}


func glide(e: float) -> void:
	for side: StringName in _glide_from:
		_u[side] = lerpf((_glide_from[side] as Array)[0], (_glide_to[side] as Array)[0], e)
		_h[side] = lerpf((_glide_from[side] as Array)[1], (_glide_to[side] as Array)[1], e)


var _glide_from := {}
var _glide_to := {}


func reset(body_u: float, rephase := true) -> void:
	_u = {&"left": body_u - LATERAL, &"right": body_u + LATERAL}
	_lat = {&"left": 0.0, &"right": 0.0}
	_hj = {&"left": 0.0, &"right": 0.0}
	_h = {&"left": _height_of(&"left"), &"right": _height_of(&"right")}
	_raised_applied = _raised
	_reseat_in = rng.randf_range(RESEAT_AFTER.x, RESEAT_AFTER.y)
	_wait = {&"left": -1.0, &"right": -1.0}
	_hop.clear()
	_idle = 0.0
	if not rephase: # (after a hop: the sway carries on, the legs do not jump)
		return
	for side: StringName in _phases:
		_phases[side] = [rng.randf() * TAU, rng.randf() * TAU, rng.randf() * TAU]


## The catch swings the legs like pendulums, the two out of step, dying away.
func kick(amount: float) -> void:
	_kick = clampf(amount, 0.0, 1.0)
	_kick_time = 0.0


## `shifting`: the body is moving now (a foot waits for it to stop, the hands' cycle is the pace).
func update(body_u: float, want: float, shifting: bool, delta: float) -> void:
	_kick_time += delta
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
	# which feet want to step, and the one that goes first (usually the one furthest behind, not always)
	var due: Array[StringName] = []
	for side: StringName in _u:
		var drift := absf(float(_u[side]) - _place(side, body_u))
		if drift > float(_limit[side]):
			due.append(side)
			if float(_wait[side]) < 0.0:
				_wait[side] = rng.randf_range(REACTION.x, REACTION.y) # (it notices, and goes after a moment)
		else:
			_wait[side] = -1.0
	for side: StringName in _wait:
		if float(_wait[side]) >= 0.0:
			_wait[side] = maxf(float(_wait[side]) - delta, 0.0)
	var ready: Array[StringName] = []
	for side in due:
		if float(_wait[side]) <= 0.0:
			ready.append(side)
	if not ready.is_empty():
		var side := ready[0]
		if ready.size() > 1:
			var far := absf(float(_u[ready[0]]) - _place(ready[0], body_u)) >= absf(float(_u[ready[1]]) - _place(ready[1], body_u))
			side = ready[0] if (far == (rng.randf() < 0.7)) else ready[1]
		_lat[side] = rng.randf_range(-LATERAL_VARY, LATERAL_VARY) # (this step's own spacing from the body)
		_limit[side] = rng.randf_range(LIMIT.x, LIMIT.y) # (and how far it lets itself fall behind next time)
		var place := _place(side, body_u)
		var toward := signf(place - float(_u[side]))
		_wait[side] = -1.0
		_start(side, place + toward * rng.randf_range(AHEAD.x, AHEAD.y), _height_of(side) + _rolled_height(side))
		return
	if _raised != _raised_applied: # (the body turned round: each foot steps to its new height, in place, one after the other)
		for side: StringName in _u:
			if absf(float(_h[side]) - (_height_of(side) + float(_hj[side]))) > 0.02:
				_start(side, float(_u[side]), _height_of(side) + _rolled_height(side))
				return
		_raised_applied = _raised
	if want != 0.0:
		if rng.randf() < FIDGET_PER_SECOND * delta: # (a small adjustment while the hands work)
			var side: StringName = &"left" if rng.randf() < 0.5 else &"right"
			_start(side, float(_u[side]) + rng.randf_range(-0.06, 0.06), _height_of(side) + _rolled_height(side))
		return
	if _idle >= _reseat_in:
		_idle = 0.0
		_reseat_in = rng.randf_range(RESEAT_AFTER.x, RESEAT_AFTER.y)
		if rng.randf() < RESEAT_SKIP:
			return
		var side: StringName = &"left" if rng.randf() < 0.5 else &"right"
		var rise := RESEAT_RISE * rng.randf_range(0.6, 1.3) * (1.0 if rng.randf() < 0.5 else -1.0)
		_start(side, float(_u[side]) + rng.randf_range(-0.03, 0.03), _height_of(side) + float(_hj[side]) + rise)


## One slow step of a foot, in place or a little aside, lifting `by_h` (m): the body feeling for a better footing while it settles into the hang.
func slow_step(side: StringName, by: float, by_h: float, duration: float) -> void:
	if _hop.has(side):
		return
	_start(side, float(_u[side]) + by, float(_h[side]) + by_h)
	(_hop[side] as Dictionary)["time"] = duration
	(_hop[side] as Dictionary)["out"] = 0.06
	(_hop[side] as Dictionary)["up"] = 0.04


func along(side: StringName) -> float:
	return float(_u[side])


## The foot's height above the capsule's base (m), a step's lift on top.
func height(side: StringName) -> float:
	var dangle := (HIGH - DANGLE_HIGH) if side == _raised else (LOW - DANGLE_LOW)
	return float(_h[side]) - (1.0 - stance) * dangle + float((_hop.get(side, {}) as Dictionary).get("up", 0.0)) * _arc(side)


## How far the foot is out from the wall face (m), on top of its usual distance.
func out(side: StringName) -> float:
	return float((_hop.get(side, {}) as Dictionary).get("out", 0.0)) * _arc(side) + (1.0 - stance) * DANGLE_OUT


## The idle sway of the foot: x its height, y its distance from the wall, z along the ledge (m). Climbing it is small; hanging still the legs swing a little, like weights on a pendulum, the two
## out of step; `amount` > 1 while the body works.
func sway(side: StringName, time: float, amount := 1.0) -> Vector3:
	var ph: Array = _phases[side]
	var height := sin(time * 1.7 + float(ph[0])) + 0.5 * sin(time * 0.9 + float(ph[1]))
	var depth := sin(time * 1.1 + float(ph[2])) + 0.4 * sin(time * 2.3 + float(ph[0]))
	var along := sin(time * 0.8 + float(ph[1]) + 1.3)
	var climbing := Vector3(height, depth, 0.3 * along) * SWAY * amount
	var dangling := Vector3(height * DANGLE_SWING.x, sin(time * 0.9 + float(ph[2])) * DANGLE_SWING.y, along * DANGLE_SWING.z)
	var swing := _kick * exp(-_kick_time / KICK_DECAY)
	var sign := 1.0 if side == &"left" else -1.0
	var kicked := Vector3(0.0, swing * KICK_DEPTH * cos(_kick_time * KICK_RATE + (0.0 if sign > 0.0 else 0.7)), swing * KICK_ALONG * sin(_kick_time * KICK_RATE) * sign)
	return dangling.lerp(climbing, stance) + kicked


## How wide this knee points (a share of the usual) and how much it points up (m of pole), slowly drifting: the knees are not parallel.
func knee(side: StringName, time: float) -> Vector2:
	var ph: Array = _phases[side]
	var wide := 1.0 + 0.3 * sin(time * 0.71 + float(ph[1]))
	var up := 0.5 + 0.25 * sin(time * 0.53 + float(ph[2]))
	return Vector2(lerpf(0.3, wide, stance), lerpf(0.1, up, stance)) # (a dangling knee points forward, hardly out to the side)


func stepping() -> bool:
	return not _hop.is_empty()


func _place(side: StringName, body_u: float) -> float:
	return body_u + (-1.0 if side == &"left" else 1.0) * LATERAL + float(_lat[side])


func _height_of(side: StringName) -> float:
	return HIGH if side == _raised else LOW


func _rolled_height(side: StringName) -> float:
	_hj[side] = rng.randf_range(-HEIGHT_VARY, HEIGHT_VARY)
	return float(_hj[side])


func _arc(side: StringName) -> float:
	if not _hop.has(side):
		return 0.0
	return sin(PI * minf(float((_hop[side] as Dictionary)["t"]), 1.0))


func _start(side: StringName, to: float, to_h: float) -> void:
	var distance := absf(to - float(_u[side]))
	_hop[side] = {"from": float(_u[side]), "to": to, "from_h": float(_h[side]), "to_h": to_h, "t": 0.0,
			"time": maxf(MIN_TIME, distance / rng.randf_range(FOOT_SPEED.x, FOOT_SPEED.y)),
			"out": rng.randf_range(SWING_OUT.x, SWING_OUT.y), "up": rng.randf_range(SWING_UP.x, SWING_UP.y)}
	steps += 1
	step_lengths.append(distance)

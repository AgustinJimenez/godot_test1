class_name ClimbHandShuffle
extends RefCounted
## Hand over hand along a ledge, the hand first and then the body: the hand on the side the body is going reaches ahead (the body waits), the body shifts over that planted hand, then the other
## hand comes up to its place (one hand at a time, the body waits for it too). Standing still, the hands settle back to either side of the body. Positions are one number each: how far along the
## ledge (the body's "right") the hand is.
## No two cycles are alike: each draws its own step length, hop time, a hesitation before the reach and an effort (how much the body swings with it) from `rng`, the way a person's shimmy is not
## a machine's; `progress()` says how far into the phase it is, so the body can move with it (`PlayerClimb._hang_motion`).

const HOME := 0.22 # m each hand sits from the body when it is still
const STEP := 0.375 # m a cycle moves on average: the leading hand reaches this far past its place, the body follows by this much, the trailing hand catches up (the arms reach about 0.17 m sideways from their shoulders)
const STEP_VARY := Vector2(0.8, 1.1) # the share of STEP a cycle draws
const BODY_SPEED := 1.3 # of the shimmy speed while the body shifts between two reaches (the speed rises and falls through the shift: it starts slow, is fastest in the middle, ends slow)
const HOP_TIME := 0.45 # s a hand takes to reach, on average
const HOP_VARY := Vector2(0.85, 1.2)
const HESITATE_CHANCE := 0.45 # a cycle starts with a pause now and then
const HESITATE_MAX := 0.15 # s
const EFFORT_VARY := Vector2(0.7, 1.15) # how much the body swings with a cycle
const LIFT := 0.08 # m a hopping hand rises off the ledge
const IDLE_RETURN := 0.3 # s of standing still before the hands settle back

var home := HOME # m each hand sits from the body when still (a clip with a wider grip sets it)
var hops := 0 # counted for the lab checks
var cycles := 0
var effort := 1.0 # this cycle's effort (0.7 - 1.15)
var step_now := STEP # this cycle's step length (m)
var rng := RandomNumberGenerator.new()
var _u := {&"left": 0.0, &"right": 0.0}
var _hop := {} # side -> {from, to, t, time}
var _idle := 0.0
const READY := 0
const REACH := 1
const SHIFT := 2
const CATCH := 3
var _phase := READY
var _dir := 1.0
var _shift_from := 0.0
var _hop_time := HOP_TIME
var _pause := 0.0 # s of hesitation left before this cycle's reach
var _drawn := false # this cycle's step, hop time and effort have been drawn


func _init() -> void:
	rng.randomize()


func set_seed(seed_value: int) -> void:
	rng.seed = seed_value


func reset(body_u: float) -> void:
	_u = {&"left": body_u - home, &"right": body_u + home}
	_hop.clear()
	_idle = 0.0
	_phase = READY
	_pause = 0.0
	_drawn = false


func phase() -> int:
	return _phase


func direction() -> float:
	return _dir


## How far into the phase it is (0..1): the reach and the catch by their hop, the shift by the distance the body has moved.
func progress(body_u: float) -> float:
	match _phase:
		REACH, CATCH:
			for side: StringName in _hop:
				return clampf(float((_hop[side] as Dictionary)["t"]), 0.0, 1.0)
			return 1.0
		SHIFT:
			return clampf((body_u - _shift_from) * _dir / step_now, 0.0, 1.0)
	return 0.0


## How fast the body may shift now (a share of the shimmy speed): only in the SHIFT phase of a cycle (the leading hand is planted ahead), by a step at most, slow at its start and its end and
## fastest in the middle (the body's weight getting going and coming to rest).
func body_speed(want: float, body_u: float) -> float:
	if _phase != SHIFT or want == 0.0 or want != _dir or not _hop.is_empty():
		return 0.0
	var moved := (body_u - _shift_from) * _dir
	if moved >= step_now:
		return 0.0
	var p := clampf(moved / step_now, 0.0, 1.0)
	return BODY_SPEED * (0.35 + 0.9 * sin(PI * p))


## `body_u` the body's place along the ledge, `want` -1 / 0 / 1 the way the player asks it to shimmy. A cycle: REACH (the leading hand goes a step ahead), SHIFT (the body follows by the step),
## CATCH (the trailing hand comes up); then the next one.
func update(body_u: float, want: float, delta: float) -> void:
	for side: StringName in _hop.keys():
		var hop: Dictionary = _hop[side]
		hop["t"] = float(hop["t"]) + delta / float(hop["time"])
		_u[side] = lerpf(hop["from"], hop["to"], smoothstep(0.0, 1.0, minf(float(hop["t"]), 1.0)))
		if float(hop["t"]) >= 1.0:
			_hop.erase(side)
	if not _hop.is_empty():
		return
	if _phase == REACH: # (the reach has landed)
		_phase = SHIFT
		_shift_from = body_u
	elif _phase == CATCH: # (the catch has landed)
		_phase = READY
	if want != 0.0:
		_idle = 0.0
		if _phase != READY and want != _dir and _phase == SHIFT:
			_phase = READY # (it turned round: a new cycle the other way)
		if _phase == READY:
			if not _drawn:
				_roll_cycle()
				_drawn = true
			if _pause > 0.0:
				_pause -= delta # (a hesitation before the reach)
				return
			_drawn = false
			var lead := &"right" if want > 0.0 else &"left"
			_dir = want
			_start(lead, body_u + want * (home + step_now))
			_phase = REACH
		elif _phase == SHIFT and (body_u - _shift_from) * _dir >= step_now * 0.99:
			var trail := &"left" if _dir > 0.0 else &"right"
			_start(trail, body_u - _dir * home) # (the body has shifted over the planted hand: the other hand catches up to its place)
			_phase = CATCH
		return
	_idle += delta
	if _idle < IDLE_RETURN:
		return
	_phase = READY
	_pause = 0.0
	_drawn = false
	for side: StringName in _u:
		var rest := body_u + (-home if side == &"left" else home)
		if absf(float(_u[side]) - rest) > 0.03:
			_start(side, rest)
			return


## This cycle's own step, hop time, effort, and now and then a hesitation before it starts.
func _roll_cycle() -> void:
	step_now = STEP * rng.randf_range(STEP_VARY.x, STEP_VARY.y)
	_hop_time = HOP_TIME * rng.randf_range(HOP_VARY.x, HOP_VARY.y)
	effort = rng.randf_range(EFFORT_VARY.x, EFFORT_VARY.y)
	cycles += 1
	_pause = rng.randf_range(0.03, HESITATE_MAX) if rng.randf() < HESITATE_CHANCE else 0.0


## True while a shimmy cycle is going on (keys held, or one still finishing): the body hangs higher then.
func cycling(want: float) -> bool:
	return want != 0.0 or _phase != READY


## A hand is in the air: the body slows (the other arm is at its stretch).
func hopping() -> bool:
	return not _hop.is_empty()


## Where the hand is along the ledge.
func along(side: StringName) -> float:
	return float(_u[side])


## How far the hand is lifted off the ledge (m).
## The hand takes a slightly different hold on the ledge: its place moves by `by` (m).
func nudge(side: StringName, by: float) -> void:
	_u[side] = float(_u[side]) + by


func lift(side: StringName) -> float:
	if not _hop.has(side):
		return 0.0
	return LIFT * sin(PI * minf(float((_hop[side] as Dictionary)["t"]), 1.0))


func _start(side: StringName, to: float) -> void:
	_hop[side] = {"from": float(_u[side]), "to": to, "t": 0.0, "time": _hop_time}
	hops += 1

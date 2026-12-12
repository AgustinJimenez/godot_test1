class_name PlayerClimb
extends RefCounted
## Ledge climbing for the player (Uncharted-style, opt-in: PlayerClimbInstall puts it on a Player).
## FREE -> a jump toward a ledge in reach catches it -> HANG (hands IK'd to the edge, A / D
## shimmy along it, W pulls up, jump leaps, crouch drops) -> MANTLE (up and over onto the top) ->
## FREE. Crouch at a wall's edge, facing off it, lowers into a hang.
## `update()` returns true on the frames it owns the body; the player then skips its own movement.
## With the Mixamo hang clips (ClimbClips) the body plays them and the hand IK only fine-tunes the
## hands onto the ledge; without them the legs play the fall clip and the arms are IK alone.

enum State { FREE, HANG, MANTLE, WALL, HOP, VAULT, WALLRUN, SLIDE, POLE, ZIP, COVER, BAR, SWING }

const GRAB_SPEED_Y := 3.5 # m/s: faster upward than this the jump is still launching
const PREDICT_STEP := 0.05 ## s between two looks along the predicted flight
const PREDICT_HORIZON := 0.9 ## s of flight looked ahead
const PREDICT_EVERY := 3 ## physics frames between two predictions
const ANTICIPATE_TIME := 0.5 ## s before the catch the arms begin to rise
const ANTICIPATE_MAX := 0.85 ## of the hands' IK weight before the catch
const ANTICIPATE_RATE := 5.0 ## 1/s
const HANG_VARIANT_AFTER := Vector2(6.0, 12.0) ## s of idle hanging before a variant clip plays (drawn)
const HANG_VARIANT_BLEND := 0.9 ## s the body takes to go into a variant clip and back out (the clips move the whole body)
const HANG_VARIANT_MAX := 3.0 ## s a variant clip plays at most
const SLIP_TIME := 0.7 ## s a slip lasts
const HOP_GRIP_COST := 0.03 ## of the grip a hop takes
const LEAP_GRIP_COST := 0.08
const GRIP_FALL_COOLDOWN := 1.5 ## s after the grip gave out before anything can be caught
const FALL_CATCH_SPEED := 5.5 ## m/s of fall speed at a catch above which the generated fall-catch clip plays
const COVER_SPEED := 1.7 ## m/s along the wall in cover
const LEDGE_WALK_MIN_DISTANCE := 0.28 ## m from the wall on a narrow ledge at the least (the capsule's radius and a little)
const COVER_DISTANCE := 0.42 ## m from the wall
const ZIP_HANDS_HEIGHT := 1.75 ## m from the feet to the line (a rope, a bar, a cable overhead: the most the arms reach in the generated hang poses is about 1.65 m at the wrists)
const ZIP_GRAB_RADIUS := 1.1 ## m the hands may be from the line to catch it
const ZIP_ACCEL := 5.0 ## m/s^2 (more downhill)
const ZIP_MAX_SPEED := 8.0
const SWING_GRAB_RADIUS := 1.3 ## m the hands may be from a rope's free end to take it
const BAR_SPEED := 1.3 ## m/s hand over hand along monkey bars
const POLE_ROPE_RADIUS := 0.05 ## m: a thinner one is a rope (its own clip)
const POLE_UP_SPEED := 1.5 ## m/s up a pole
const POLE_DOWN_SPEED := 2.4 ## m/s down
const POLE_TURN_SPEED := 1.0 ## m/s round it
const POLE_OFFSET := 0.3 ## m the body's middle is out from the pole's surface
const POLE_BODY_TOP := 1.8 ## m the pole must go above the feet (the hands reach about this far)
const POLE_JUMP_OUT := 3.0
const POLE_JUMP_UP := 4.0
const SLIDE_MIN_SPEED := 4.3 ## m/s to start a slide
const SLIDE_BLEND_IN := 0.35 ## s the run takes to go into the slide clip
const SLIDE_BLEND_OUT := 0.7 ## s the slide takes to go back to the locomotion
const SLIDE_TIME := 0.9 ## s
const WALLRUN_MIN_SPEED := 4.2 ## m/s along the wall to start
const WALLRUN_TIME := 1.3 ## s at most
const WALLRUN_RISE := 2.2 ## m/s up it starts with at least
const WALLRUN_SINK := 4.5 ## m/s^2 down (gravity is about 2x that)
const WALLRUN_DISTANCE := 0.4 ## m the body's middle is from the wall
const WALLRUN_KICK_OUT := 3.5
const WALLRUN_KICK_UP := 4.5
const VAULT_MIN_SPEED := 2.2 ## m/s: the run an obstacle is vaulted at
const VAULT_START_DISTANCE := 0.95 ## m from its face
const VAULT_BASE_TIME := 0.62 ## s
const VAULT_CLEARANCE := 0.28 ## m the body's base goes over the top
const LEAP_CATCH_DISTANCE := 0.35 ## m from the hang place the leap takes hold
const LEAP_REACH_SCALE := 1.75 ## times a hop's reach: how far a gap leap may go
const LEAP_MAX_SPEED := 4.2 ## m/s along the ground of a leap
const LEAP_MIN_TIME := 0.42 ## s of flight at the least
const LEAP_ARRIVE_SPEED := 1.2 ## m/s up the arc ends at when it goes up to the edge
const LEAP_MAX_UP := 8.0 ## m/s: the fastest a leap may leave upward
const HOP_REPEAT_AFTER := 0.3 ## s the action key has been held in the hang before the hops repeat by themselves
const HOP_BLEND := 0.06 ## s the body takes to settle into the hang place after a hop
const HOP_ADAPT := 0.5 ## the share of the adaptation time a hop onto an edge takes
const GRAB_BLEND := 0.2 # s to settle into the hang
const MANTLE_TIME := 1.0 # s
const MANTLE_RISE := 0.6 # fraction of the mantle spent going up before going over
const COOLDOWN := 0.5 # s after letting go / mantling before the next grab
const HAND_BACK := 0.07 # m behind the edge, on the top surface
const SHOULDER_BACK := 0.3 # m the body hangs from the wall face (capsule radius + a little)
const SHOULDER_BEHIND := 0.08 # m the shoulders sit behind the capsule centre (measured)
const REACH_FRACTION := 0.9 # of the full arm: the elbows stay a little bent
const TURN_SPEED := 8.0 # 1/s the body turns to face the wall
const LEAP_UP := 6.5 # m/s a leap off a hold goes up
const LEAP_OUT := 3.0 # m/s it goes toward / away from the wall or sideways
const WRIST_HANG := 1.78 # m the wrists are above the capsule in the hang clip (measured)
const WRIST_UP := 2.0 # the same at the start of the pull-up clip
const STANCE_RATE := 2.0 ## 1/s: how fast the legs go from dangling to the climbing stance and back
const KNEE_SIDE := 0.9 ## the sideways part of the knee pole while the feet are on the wall
const KNEE_INTO := 0.25 ## and the part toward the wall
const HANG_BACK := 0.24 # m out from the wall face the capsule hangs with the clips
const GRAB_CLIP_SPEED := 3.0 # the jump-to-hang clip plays this much faster than authored
const GRAB_CLIP_TIME := 0.5 # s before the hang idle takes over
const STAND_GRAB_MIN := 1.7 # m above the feet: the lowest ledge a standing body reaches up to (the clip is for about 2.2 m)
const STAND_GRAB_MAX := 2.6 # m: the highest
const STAND_GRAB_SPEED := 1.0 # the reach clip plays at this rate
const STAND_GRAB_MAX_SPEED := 2.0 # m/s the body may be moving over the floor for the reach (faster: the jump takes it)
const STAND_HANG_BLEND := 0.45 # s the body takes to rise from the reach to the hang
const HOOK_RELEASE_FROM := 0.12 ## of the pull-up clip: the hooked hand turns to push on the top (palm down)
const HOOK_RELEASE_TO := 0.4
const PUSH_RELEASE_FROM := 0.82 ## the hands let go of the edge, once both feet are over it (the clip's arms hang at the sides by then)
const PUSH_RELEASE_TO := 0.97
const IK_FADE := 0.18 # s the hands' and feet's IK takes to come in and to go out (the pose snapped 40-135 deg at each grab, let-go and leap when it stepped from 0 to 1)
const UP_SPEED := 2.0 # the pull-up clip plays this much faster than authored

var state := State.FREE
var enabled := true
var hands: PlayerHandHoldIKModifier
var _motion: Dictionary: # the body's human movement while it hangs and shimmies (`_hang_motion`), smoothed
	get: return core.get_motion()
var motion_enabled := true
enum GrabMode { AUTO, KEY }
## How a ledge is caught in mid-air: AUTO the body catches any ledge in reach while it is not rising fast; KEY only while `grab_key_action` is held (jump by default). From ProjectSettings
## `gameplay/climb/air_grab_mode` ("auto" / "key") and `gameplay/climb/air_grab_action`; set at will in a script.
var grab_mode: GrabMode = GrabMode.KEY if str(ProjectSettings.get_setting("gameplay/climb/air_grab_mode", "auto")).to_lower() == "key" else GrabMode.AUTO
var grab_key_action: StringName = StringName(str(ProjectSettings.get_setting("gameplay/climb/air_grab_action", "jump")))
var anticipate_enabled := true ## the arms reach for a ledge the jump is going to catch, before the catch
var anticipating := false # true while the hands are reaching for a predicted ledge
var predicted_eta := -1.0 # s until the predicted catch (-1: none)
var anticipated_frames := 0 # frames the reach was up before the last catch (lab)
var weight_at_catch := 0.0 # the hands' IK weight on the frame of the catch (lab)
var _pred_ledge: Dictionary = {}
var _pred_frame := 0
var feet := ClimbFootSteps.new() ## the feet of the hang: they step on the wall as the body shimmies
var _shimmy_lift: float: # m the body is above its hang place while it shimmies
	get: return core.get_shimmy_lift()
	set(value): core.set_shimmy_lift(value)
var _hold_targets := {} # side -> where the ledge holds the hand this frame (before the drop to the sides)
var _slide_asked: float: # 0..1: how far the planted hands have slid on the platform toward the body
	get: return core.get_slide_asked()
var _drop_asked: float: # 0..1: how far the hands have gone from the ledge to the body's sides
	get: return core.get_drop_asked()
var _last_delta := 0.016
var _lean_asked: float: # rad the arms ask the chest to lean over the ledge
	get: return core.get_lean_asked()
var _mantle_pull: float: # m the pull-up draws the body toward the wall
	get: return core.get_mantle_pull()
var ledge_hands: PlayerLedgeHandModifier ## the hands lying on the ledge's top (palms down, fingers on the surface); fed by `_place_hands`

var _player: Player
var _ledge: Dictionary = {}
var _time := 0.0
var _from := Vector3.ZERO
var _cooldown := 0.0
var _hang_drop := 1.8 # m from the hands to the feet while hanging (from the arm length)
var _wall: ClimbWall
var balance: PlayerBalance
var shuffle := ClimbHandShuffle.new() # the hands along the ledge while hanging
var _down_time := 0.0 # s the stick has asked for DOWN with no hold below
var clips_ok := false # the hang clips are in the animation library
var _hang_back := SHOULDER_BACK
var _wrist_up := WRIST_UP
var _foot_ik_drops: Array = [0.0, 0.0] # the foot IK's pelvis drop limits to give back after the climb
var _foot_ik_weight := -1.0 # the foot IK weight to give back after the climb (-1 = not held)
var _clip: StringName = &""
var _grab_pending := false
var _reverse := false # the pull-up clip plays backwards: lowering into a hang
var _origin := Vector3.ZERO # capsule position when the pull-up clip is at its start
var _stand_grab := false # the MANTLE state is the reach from standing (not the pull-up or the lowering)
## Free climbing: with a direction held, the action key (jump) hops to the next edge that has room for the hands in that direction (up, down, along, diagonal), on any geometry; none there: the leap as before.
var free_climb_enabled := true
var hops_made := 0 # counted for the lab
## The direction hint (as in Uncharted): holding a direction with an edge to go to there, and not pressing the action key, the nearer arm stretches toward that edge, a part of the way, and the head
## looks that way; let go of the direction and the arm comes back to its hold.
## Continuous climbing (Assassin's Creed): the action key held down keeps hopping, to the edge in the direction held, at every moment the character is ready; a tap hops once.
var continuous_hop := true
## The gap leap: a tap of the action key with no edge in a hop's reach but one further off in the direction held jumps for it.
## Grip (the climb may tire): the native store `ClimbGripNative` drains while hanging and with each hop, recovers on the ground; low, a hand slips (it lifts off and shakes, the body drops a hand's breadth),
## empty, both let go and the body falls. Off unless `gameplay/climb/grip_loss` is on (the climb is not tiring by default).
var grip_enabled: bool = ProjectSettings.get_setting("gameplay/climb/grip_loss", false)
var grip: Object = null
var _states: Object = null
var core: Object = null ## ClimbHangNative: the hang's, the hop's and the pull-up's state and maths
var slips_made := 0
var slip_clip_enabled := true
var grip_falls := 0
var _slip_age: float:
	get: return core.get_slip_age()
var corners_enabled := true ## the hop sideways at the end of a ledge goes round an outside corner or to an inside one
var corners_made := 0
var leap_enabled := true
var leaps_made := 0
var leap_reject := "" # why the last gap leap was not made (for the lab)
var _leap_target: Dictionary = {}
var _leap_total := 0.0
var _leap_time := 0.0
var _jump_held := 0.0
var hint_enabled := true
var _hint_amount: float: # 0..1 how far the arm has stretched
	get: return core.get_hint_amount()
var _hint_side: StringName: # the arm that stretches: the nearer one
	get: return core.get_hint_side()
## The head faces the direction held (up, down, diagonal; third person): after a reaction time drawn each time the direction is taken up, by a strength drawn too, with a slow wander on top.
var _look_mult: float:
	get: return core.get_look_mult()
var _hop_to: Dictionary:
	get: return core.get_hop_to()
var _hop_t: float: # 0..1
	get: return core.get_hop_t()
var _hop_dir: Vector2: # x along the wall to the right, y up
	get: return core.get_hop_dir()
var _adapt_len: float: # s after the body has settled into the hang before it can act (drawn at each catch)
	get: return core.get_adapt_len()
var _regrip: Dictionary: # side -> {t0, dur, shift, done}: the hands that are taking a better hold
	get: return core.get_regrip()
var _hang_blend := GRAB_BLEND # s the capsule takes to settle into the hang place
var _hands_ready := false # the hands' places along the ledge are set already (a lowering sets them: the hang does not put them back to either side of the body)
var _foot_head := 0.0 # s of the hang's foot ramp already done when the hang starts (after a lowering the feet are on the wall already: the ramp does not start again from nothing)
var _hang_mix := 0.0 # in a pull-up or a lowering: 1 = the feet where a hang has them, 0 = where a pull-up has them (they move from one to the other, not in one frame)
var _ik_blend := 0.0 # how much of the climb's hand and foot IK is on (it fades in and out, never steps)
var _fade_out := false # the climb is over and its IK is still fading out
var _hand_weight := 0.0 # what the climb asked of the hands / feet before the fade scaled it
var _foot_weight := 0.0


func setup(player: Player, hand_modifier: PlayerHandHoldIKModifier) -> PlayerClimb:
	_player = player
	hands = hand_modifier
	feet.rng = shuffle.rng # (one source of chance: a seed repeats the shimmy and the legs)
	_wall = ClimbWall.new().setup(self, player)
	_add_generated_clips()
	if ClassDB.class_exists(&"ClimbStatesNative"):
		_states = ClassDB.instantiate(&"ClimbStatesNative") # (the vault, zipline, pole and wall run keep their state here, in C++: without the library those four are off)
	if ClassDB.class_exists(&"ClimbGripNative"):
		grip = ClassDB.instantiate(&"ClimbGripNative")
		grip.call(&"set_seed", 7)
	if ClassDB.class_exists(&"ClimbHangNative"):
		core = ClassDB.instantiate(&"ClimbHangNative")
		core.setup(shuffle.native, feet.native)
	else:
		enabled = false # (no native library: no climbing at all)
		push_warning("PlayerClimb: the planet_crust library is not loaded, climbing is off")
	balance = PlayerBalance.new().setup(player, hands)
	var reach := hands.arm_reach() * REACH_FRACTION
	var across := SHOULDER_BACK + HAND_BACK + SHOULDER_BEHIND # shoulder to hand, horizontally
	_hang_drop = hands.shoulder_height() + sqrt(maxf(reach * reach - across * across, 0.01))
	return self


## True while climbing owns the player this physics frame.
func update(delta: float) -> bool:
	if not enabled or _player == null:
		if balance != null and _player != null and (balance.balancing or balance.turning or balance.wobble > 0.0):
			balance.reset() # (the climb is off: the walk speed it slowed on a beam comes back)
		return false
	if state != State.FREE and balance != null and (balance.balancing or balance.turning or balance.wobble > 0.0 or balance.arm_weight > 0.0):
		balance.reset() # (another state has the body: the beam's slow walk, pivot and flailing arms end with it)
	_cooldown = maxf(_cooldown - delta, 0.0)
	_foot_ik_hold(state != State.FREE or _fade_out or anticipating)
	match state:
		State.FREE:
			balance.update(delta)
			if grip != null and grip_enabled and _player.is_on_floor():
				grip.call(&"update", delta, false)
			if not _leap_target.is_empty() and _leap_flight(delta):
				weight_at_catch = hands.weight if hands != null else 0.0
				anticipating = false
				return true
			_anticipate(delta)
			if _try_cover() or _try_zipline() or _try_bar() or _try_swing() or _try_pole() or _try_slide() or _try_wall_run(delta) or _try_vault() or _try_drop_to_hang() or _try_stand_grab() or _try_grab():
				weight_at_catch = hands.weight if hands != null else 0.0
				anticipating = false
				return true
			_fade_out_step(delta)
			return false
		State.HANG:
			_hang(delta)
		State.MANTLE:
			_mantle(delta)
		State.WALL:
			_on_wall(delta)
		State.HOP:
			_hop_step(delta)
		State.VAULT:
			_vault_step(delta)
		State.WALLRUN:
			_wall_run_step(delta)
		State.SLIDE:
			_slide_step(delta)
		State.POLE:
			_pole_step(delta)
		State.ZIP:
			_zip_step(delta)
		State.COVER:
			_cover_step(delta)
		State.BAR:
			_bar_step(delta)
		State.SWING:
			_swing_step(delta)
	if state != State.FREE: # (a handler may have let go in this very frame: its fade-out is next frame's)
		_fade_in_step(delta)
	return true


## The foot IK plants feet on whatever is under them (the ledge top, the floor): it gives way to the climb's own IK as that fades in and comes back as it fades out (a step from one to the other was a 40-60 deg snap of both legs). Its pelvis drop is held at zero meanwhile: a weight of 0 still lowers the pelvis towards a floor that is far below the feet, a 0.4 m drop of the whole body in a standing grab (the body rises, the floor stays); the pelvis settles back by the foot IK's own release speed.
func _foot_ik_hold(hold: bool) -> void:
	var v2 := _player.skeleton.get_node_or_null("FootIKV2")
	if v2 == null:
		return
	if hold and _foot_ik_weight < 0.0:
		_foot_ik_weight = v2.weight
		_foot_ik_drops = [v2.max_pelvis_drop, v2.moving_pelvis_drop]
	if _foot_ik_weight < 0.0:
		return
	v2.weight = _foot_ik_weight * (1.0 - _ik_blend)
	if hold:
		v2.max_pelvis_drop = 0.0
		v2.moving_pelvis_drop = 0.0
	if not hold and _ik_blend <= 0.0:
		v2.weight = _foot_ik_weight
		v2.max_pelvis_drop = _foot_ik_drops[0]
		v2.moving_pelvis_drop = _foot_ik_drops[1]
		_foot_ik_weight = -1.0


## The climb's own frame is done: what it asked of the IK is scaled by how far the fade has come.
func _fade_in_step(delta: float) -> void:
	_fade_out = false
	_ik_blend = move_toward(_ik_blend, 1.0, delta / IK_FADE)
	if hands == null:
		return
	_hand_weight = hands.weight
	_foot_weight = hands.foot_weight
	hands.weight = _hand_weight * _ik_blend
	hands.foot_weight = _foot_weight * _ik_blend


## After the climb: the hands and feet let go over IK_FADE instead of in one frame.
func _fade_out_step(delta: float) -> void:
	if not _fade_out or hands == null:
		return
	_ik_blend = move_toward(_ik_blend, 0.0, delta / IK_FADE)
	hands.weight = _hand_weight * _ik_blend
	hands.foot_weight = _foot_weight * _ik_blend
	if _ik_blend <= 0.0:
		_fade_out = false
		hands.weight = 0.0
		hands.targets.clear()
		hands.foot_weight = 0.0
		hands.foot_targets.clear()


## Jump at a wall while standing, the ledge in reach of the arms: the body crouches, springs and catches it (the reach clip), then rises into the hang.
func _try_stand_grab() -> bool:
	if not clips_ok or _cooldown > 0.0 or not _player.is_on_floor() or not Input.is_action_just_pressed(&"jump"):
		return false
	if Vector3(_player.velocity.x, 0.0, _player.velocity.z).length() > STAND_GRAB_MAX_SPEED:
		return false
	var ledge := ClimbProbe.find(_player.get_world_3d(), _player.global_position, -_player.global_basis.z,
			_player.collision_mask, [_player.get_rid()])
	if ledge.is_empty():
		return false
	var rise: float = (ledge["top"] as float) - _player.global_position.y
	if rise < STAND_GRAB_MIN or rise > STAND_GRAB_MAX:
		return false
	_ledge = ledge
	_from = _player.global_position
	_time = 0.0
	_foot_head = 0.0
	_hands_ready = false
	_hang_blend = STAND_HANG_BLEND
	_stand_grab = true
	_hang_mix = 0.0
	shuffle.reset((_ledge["point"] as Vector3).dot((-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()))
	feet.reset((_ledge["point"] as Vector3).dot((-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()))
	feet.stance = 1.0 # (the standing grab sets the toes on the wall as it springs)
	_reverse = false
	_grab_pending = false
	_clip = &""
	state = State.MANTLE
	_player.velocity = Vector3.ZERO
	return true


func _grab_allowed() -> bool:
	return grab_mode == GrabMode.AUTO or Input.is_action_pressed(grab_key_action)


## The way a mid-air catch looks for the ledge: the way the body flies, not the way it looks (unless it hardly moves sideways).
func _grab_forward(velocity: Vector3) -> Vector3:
	var flat := Vector3(velocity.x, 0.0, velocity.z)
	return flat.normalized() if flat.length() > 0.5 else -_player.global_basis.z


## Does the jump end in a catch? The flight is followed ahead as a ballistic arc (the speed it has now, gravity), and at each step after it stops rising fast the ledge probe is asked, as the catch
## would ask it. {"ledge", "eta"} for the first step that would catch, {} when none would.
func _predict_grab() -> Dictionary:
	return core.predict_grab(_player.get_world_3d(), _player.global_position, _player.velocity, _grab_forward(_player.velocity), _player.get_gravity(), PREDICT_STEP, PREDICT_HORIZON, GRAB_SPEED_Y,
			_player.collision_mask, [_player.get_rid()])


## In the air: when the jump is going to catch a ledge the arms rise toward it first, more as the catch comes (the same IK, the same fade as the catch itself carries on from, so nothing pops).
func _anticipate(delta: float) -> void:
	var want := anticipate_enabled and not _player.is_on_floor() and _cooldown <= 0.0 and _grab_allowed() and hands != null
	if want:
		_pred_frame += 1
		if _pred_frame % PREDICT_EVERY == 0:
			var found := _predict_grab()
			_pred_ledge = found.get("ledge", {})
			predicted_eta = float(found.get("eta", -1.0))
		elif predicted_eta >= 0.0:
			predicted_eta = maxf(predicted_eta - delta, 0.0)
	else:
		_pred_ledge = {}
		predicted_eta = -1.0
	var reaching := not _pred_ledge.is_empty() and predicted_eta <= ANTICIPATE_TIME
	if reaching:
		if not anticipating:
			anticipating = true
			anticipated_frames = 0
			_hands_ready = false
		anticipated_frames += 1
		_ledge = _pred_ledge
		_foot_head = 0.0
		var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
		shuffle.reset((_ledge["point"] as Vector3).dot(right))
		_hand_weight = 1.0
		_ik_blend = move_toward(_ik_blend, ANTICIPATE_MAX * smoothstep(ANTICIPATE_TIME, ANTICIPATE_TIME * 0.25, predicted_eta), ANTICIPATE_RATE * delta)
		_place_hands(1.0)
		hands.weight = _hand_weight * _ik_blend
		hands.foot_weight = 0.0
		hands.foot_targets.clear()
	elif anticipating:
		anticipating = false
		_fade_out = _ik_blend > 0.0 # (the jump ends in no catch after all: the hands let go as after a climb)
		_hand_weight = 1.0


## A gap leap in the air: the body faces the wall it goes to, the arms rise toward the edge as it comes, and the catch is the edge aimed for (the arc was made to end at its hang place).
func _leap_flight(delta: float) -> bool:
	_leap_time += delta
	if _leap_clip != &"" and _leap_time <= delta * 1.5: # (the first frame of the flight: the generated leap clip, run quicker than it was made: a flight is under a second)
		_player.body.anim_player.play("moves/" + _leap_clip, 0.12, 1.8)
	var target := _leap_target
	var normal: Vector3 = target["normal"]
	face(-normal, delta)
	var remaining := _leap_total - _leap_time
	var target_body := _hang_place_of(target)
	var near := _player.global_position.distance_to(target_body)
	if _player.is_on_floor() and _leap_time > 0.1: # (landed short on the ground: no catch)
		_leap_target = {}
		anticipating = false
		return false
	if remaining <= 0.0 or near < LEAP_CATCH_DISTANCE:
		_leap_target = {}
		_catch(target)
		return true
	if _leap_time > _leap_total + 0.45:
		_leap_target = {}
		return false
	if hands != null: # (the arms reach for the edge, more as it comes: the same fade the jump catch uses)
		_pred_ledge = target
		predicted_eta = remaining
		if remaining <= ANTICIPATE_TIME:
			if not anticipating:
				anticipating = true
				anticipated_frames = 0
				_hands_ready = false
			anticipated_frames += 1
			_ledge = target
			_foot_head = 0.0
			var right := (-normal).cross(Vector3.UP).normalized()
			shuffle.reset((target["point"] as Vector3).dot(right))
			_hand_weight = 1.0
			_ik_blend = move_toward(_ik_blend, ANTICIPATE_MAX * smoothstep(ANTICIPATE_TIME, ANTICIPATE_TIME * 0.25, remaining), ANTICIPATE_RATE * delta)
			_place_hands(1.0)
			hands.weight = _hand_weight * _ik_blend
			hands.foot_weight = 0.0
			hands.foot_targets.clear()
	return false


func _hang_place_of(ledge: Dictionary) -> Vector3:
	var saved := _ledge
	_ledge = ledge
	var place := _hang_position()
	_ledge = saved
	return place


func _try_grab() -> bool:
	if _cooldown > 0.0 or _player.is_on_floor() or _player.velocity.y > GRAB_SPEED_Y or not _grab_allowed():
		return false
	var forward := _grab_forward(_player.velocity)
	var ledge := ClimbProbe.find(_player.get_world_3d(), _player.global_position, forward,
			_player.collision_mask, [_player.get_rid()])
	if ledge.is_empty():
		if _wall.begin():
			state = State.WALL
			_player.velocity = Vector3.ZERO
			_down_time = 0.0
			return true
		return false
	_catch(ledge)
	return true


## The body takes hold of `ledge` from the air (a jump's catch, a gap leap's end).
func _catch(ledge: Dictionary) -> void:
	_ledge = ledge
	_from = _player.global_position
	_time = 0.0
	_foot_head = 0.0
	_hands_ready = false
	_hang_blend = clampf(_from.distance_to(_hang_position()) / 1.5, GRAB_BLEND, STAND_HANG_BLEND) # (a catch far from the hang place takes longer to settle: 2 m/s at most)
	_stand_grab = false
	_grab_pending = true
	_catch_clip = &""
	if -_player.velocity.y > FALL_CATCH_SPEED and _generated_ok and _player.body.anim_player.has_animation("moves/gvhmr_HY_FallCatch_s0"): # (a hard catch from a fall: the generated slam-and-swing clip, not the standard grab)
		_catch_clip = &"gvhmr_HY_FallCatch_s0"
		fall_catches += 1
	state = State.HANG
	_begin_adapt(maxf(-_player.velocity.y, 0.0) + Vector3(_player.velocity.x, 0.0, _player.velocity.z).length() * 0.3)
	_player.velocity = Vector3.ZERO


## The catch has landed: how long the body needs to be ready (drawn, and more for a hard catch), how far the hips dip, how the legs swing, whether a hand takes a better hold. `impact` is how
## fast it came onto the ledge (m/s); 0 for a calm entry (it was lowered over the edge, or the standing grab's own clip ended).
func _begin_adapt(impact: float, scale := 1.0) -> void:
	core.begin_adapt(impact, scale, _hang_blend)


## A long idle hang is not one loop of the same clip: after a while (6-12 s, drawn) the body plays a generated hang clip (a swing, a tired shift) for its length, then the idle again.
var hang_variants_enabled := true
var hang_variants_played := 0
var _variant_clip := &""
var _variant_until := 0.0
var _variant_next := -1.0


func _update_hang_variant() -> void:
	if not hang_variants_enabled or not _generated_ok or state != State.HANG or not ready_for_input():
		return
	if _variant_next < 0.0:
		_variant_next = _time + shuffle.rng.randf_range(HANG_VARIANT_AFTER.x, HANG_VARIANT_AFTER.y)
	if _time < _variant_next or (_variant_clip != &"" and _time < _variant_until) or shuffle.phase() != ClimbHandShuffle.READY:
		return
	var options: Array[StringName] = []
	for name: String in ["gvhmr_HY_HangSwing_s0", "gvhmr_HY_HangTired_s0"]:
		if _player.body.anim_player.has_animation("moves/" + name):
			options.append(StringName(name))
	if options.is_empty():
		return
	_variant_clip = options[shuffle.rng.randi() % options.size()]
	_variant_until = _time + minf(_player.body.anim_player.get_animation("moves/" + _variant_clip).length, HANG_VARIANT_MAX)
	_variant_next = _variant_until + shuffle.rng.randf_range(HANG_VARIANT_AFTER.x, HANG_VARIANT_AFTER.y)
	hang_variants_played += 1


## The grip tires: a hand slips, then both let go (the body falls). True when it let go.
func _grip_step(delta: float) -> bool:
	core.age_slip(delta)
	if grip == null or not grip_enabled:
		return false
	var event: int = grip.call(&"update", delta, true)
	if event == 1:
		_start_slip()
	elif event == 2:
		grip_falls += 1
		_finish(Vector3.ZERO)
		_cooldown = GRIP_FALL_COOLDOWN # (a body with no grip left does not catch the ledge it just fell from)
		return true
	return false


## The body is ready to hold and move: the adaptation time after a catch has passed (and always, outside a hang).
func ready_for_input() -> bool:
	return core.ready_for_input(_time, _hang_blend, state == State.HANG)


func _hang(delta: float) -> void:
	_update_hang_variant()
	if _grip_step(delta):
		return
	_time += delta
	var normal: Vector3 = _ledge["normal"]
	var right := (-normal).cross(Vector3.UP).normalized() # to the player's right, facing the wall
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	if movement_override() is Vector2:
		input = movement_override()
	if _time <= delta * 1.5 and not _hands_ready: # just grabbed: the hands start either side of the body
		shuffle.reset((_ledge["point"] as Vector3).dot(right))
		feet.reset((_ledge["point"] as Vector3).dot(right))
	var ready := ready_for_input()
	_update_hint(input, ready, delta)
	var step: Dictionary = core.shimmy(_player.get_world_3d(), _ledge, input, ready, delta, _player.collision_mask, [_player.get_rid()]) # (the hand first, then the body; the feet step)
	_ledge = step["ledge"]
	var want: float = step["want"]
	if ready and input.y < -0.5 and _start_mantle():
		return
	_jump_held = _jump_held + delta if Input.is_action_pressed(&"jump") else 0.0
	var repeating := continuous_hop and free_climb_enabled and Input.is_action_pressed(&"jump") and _jump_held > HOP_REPEAT_AFTER # (the action key held: the next hop begins by itself at each ready moment, in the direction held)
	var tapped := Input.is_action_just_pressed(&"jump")
	if ready and (tapped or repeating) and free_climb_enabled and _try_hop(input, tapped):
		return
	if ready and Input.is_action_just_pressed(&"jump"):
		_leap(_ledge["normal"], input)
		return
	if _time >= _hang_blend and Input.is_action_just_pressed(&"crouch"):
		_finish(Vector3.ZERO)
		return
	_hang_motion(delta, want, right, true)
	var landing: float = core.landing(_time) # (the catch jolts the hips down, and they come back with a small overshoot)
	core.advance_settling(_time)
	var motion := _motion
	var held: Vector3 = _hang_position() + core.settle_offset(_time, _hang_blend, state == State.HANG) + Vector3.UP * (_shimmy_lift + float(motion["bob"]) + landing - float(core.slip_dip())) + normal * float(motion["depth"]) + right * float(motion["lateral"])
	_player.global_position = _from.lerp(held, smoothstep(0.0, _hang_blend, _time))
	face((-normal).rotated(Vector3.UP, float(motion["yaw"])), delta)
	_place_hands(1.0, 1.0, 0.0, 0.0, _hint_hand_ledges())
	_animate_hang(delta)


## The body of a person shimmying, not a rail: with each reach the torso twists and tilts toward the reaching hand and the shoulders lead (the yaw), the hips dip as the weight goes onto the planted
## hand and rise as the body shifts, swing out a little from the wall, and come back with the catch; each cycle with its own effort (`ClimbHandShuffle.effort`), so no two are alike; hanging still
## the body sways, breathes and shifts its weight, slowly. Smoothed, so nothing steps. `active` false lets the values ease out (the pull-up).
func _hang_motion(delta: float, want: float, right: Vector3, active: bool) -> void:
	var motion: Dictionary = core.hang_motion(delta, want, right, _ledge["point"], active and motion_enabled, _time, _hang_blend, state == State.HANG)
	hands.torso_turn = float(motion["twist"])
	var third_person := is_instance_valid(_player.camera) and not _player.camera.current # (the head only turns for the hand in third person: in first person the view is the head)
	if ledge_hands != null:
		ledge_hands.head_yaw = float(motion["head"]) if third_person else 0.0
		ledge_hands.head_pitch = float(motion["nod"]) if third_person else 0.0
	if state == State.HANG:
		hands.hinge = false
		hands.lean = absf(float(motion["roll"]))
		hands.lean_direction = right * (shuffle.direction() if shuffle.direction() != 0.0 else 1.0)


## The action key with a direction: the next edge that way, and the hop to it. False when there is none.
## The look for an edge in the direction held (up, down, diagonal: not along the wall, that is the shimmy), a few times a second; the arm nearer it stretches while there is one.
func _update_hint(input: Vector2, ready: bool, delta: float) -> void:
	core.update_hint(_player.get_world_3d(), _ledge, input, ready, hint_enabled and free_climb_enabled, Input.is_action_pressed(&"jump"), _player.global_position,
			_player.collision_mask, [_player.get_rid()], delta)


## The hands that are not where the edge holds them: while a hop is on, both; while the hint is up, the nearer one, a part of the way to the next edge.
func _hint_hand_ledges() -> Dictionary:
	return core.hint_hand_ledges(_ledge)


func _try_hop(input: Vector2, allow_leap := false) -> bool:
	var direction := Vector2(input.x, -input.y) # (forward is up the wall)
	if direction.length() < 0.3:
		direction = Vector2.UP # (the action key alone goes up if there is something above)
	var found := ClimbProbe.find_next(_player.get_world_3d(), _ledge, direction, _player.collision_mask, [_player.get_rid()])
	if found.is_empty() and corners_enabled and absf(direction.x) > 0.5 and absf(direction.y) < 0.6: # (along the wall and nothing there: the ledge may go round a corner)
		found = ClimbProbe.find_corner(_player.get_world_3d(), _ledge, 1 if direction.x > 0.0 else -1, _player.collision_mask, [_player.get_rid()])
		if not found.is_empty():
			corners_made += 1
	if found.is_empty():
		return allow_leap and leap_enabled and _try_gap_leap(direction)
	_begin_hop(found, direction)
	return true


## No edge within a hop's reach: one further off (LEAP_REACH_SCALE times the reach), if there is one, is jumped for: the body lets go on a ballistic arc that ends at that edge's hang place with the arms
## up (the catch and the arms' anticipation take the target as given, not found by the air probes). Only on a tap of the action key, not while it is held.
func _try_gap_leap(direction: Vector2) -> bool:
	var found := ClimbProbe.find_next(_player.get_world_3d(), _ledge, direction, _player.collision_mask, [_player.get_rid()], LEAP_REACH_SCALE)
	if found.is_empty():
		return false
	var saved := _ledge
	_ledge = found
	var target_body := _hang_position()
	_ledge = saved
	var launch := ClimbMotion.leap_launch(_player.global_position, target_body, _player.get_gravity().length(), LEAP_ARRIVE_SPEED, LEAP_MAX_SPEED, LEAP_MIN_TIME, LEAP_MAX_UP, GRAB_SPEED_Y)
	if not bool(launch["ok"]):
		leap_reject = launch["reject"]
		return false # (an arc that does not end in a catch, or a jump that high the body cannot make)
	var t: float = launch["time"]
	var velocity: Vector3 = launch["velocity"]
	_leap_target = found
	_leap_clip = _leap_clip_for(direction)
	_leap_total = t
	_leap_time = 0.0
	leaps_made += 1
	if grip != null and grip_enabled:
		grip.call(&"spend", LEAP_GRIP_COST)
	_finish(velocity)
	_cooldown = 0.0
	return true


## A hand slips: it lifts off its hold and shakes back onto it, the body drops and swings back, the legs kick.
func _start_slip() -> void:
	core.start_slip(_time)
	slips_made += 1


## Vaulting (Assassin's Creed / Uncharted): running at an obstacle 0.45-1.3 m high and at most 1.2 m deep (a wall, a crate, a car) with the run key held (or the action key tapped) goes over it: a quick
## arc over its top with one hand on it, landing on the far side still running. `ClimbProbe.find_vault` finds it (native).
var vault_enabled := true
var vaults_made := 0
var _vault: Dictionary = {}
var _vault_from := Vector3.ZERO
var _vault_t := 0.0
var _vault_len := 0.8
var _vault_speed := 0.0
var _vault_clip := &""


func _try_vault() -> bool:
	if _states == null or not vault_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null:
		return false
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z)
	if flat.length() < VAULT_MIN_SPEED:
		return false
	if not (Input.is_action_pressed(&"sprint") or Input.is_action_just_pressed(&"jump")):
		return false
	var found := ClimbProbe.find_vault(_player.get_world_3d(), _player.global_position, flat.normalized(), _player.collision_mask, [_player.get_rid()])
	if found.is_empty():
		return false
	var to_face := ((found["point"] as Vector3) - _player.global_position)
	to_face.y = 0.0
	if to_face.length() > VAULT_START_DISTANCE: # (still too far from it)
		return false
	_vault = found
	_vault_from = _player.global_position
	_vault_speed = flat.length()
	_states.call(&"vault_begin", _player.global_position, found["land"], found["normal"], found["top"], found["depth"], flat.length(), VAULT_BASE_TIME, VAULT_CLEARANCE)
	_vault_len = _states.call(&"vault_length")
	_vault_clip = &"gvhmr_HY_VaultLow_s0" if (found["top"] as float) - _player.global_position.y < 0.95 else &"gvhmr_HY_VaultWaist_s0"
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _vault_clip)):
		_vault_clip = &""
	if _vault_clip != &"":
		_player.body.anim_player.play("moves/" + _vault_clip, 0.1, 2.5 / _vault_len * 0.6)
	state = State.VAULT
	vaults_made += 1
	_player.velocity = Vector3.ZERO
	return true


func _vault_step(delta: float) -> void:
	var r: Dictionary = _states.call(&"vault_step", delta) # (the arc over the obstacle: native; the body's base peaks above the top, a hand on it, the legs swing over)
	_player.global_position = r["position"]
	face(r["facing"], delta)
	if bool(r["done"]):
		_end_vault(r["velocity"])


func _end_vault(velocity: Vector3) -> void:
	state = State.FREE
	_cooldown = 0.25
	_vault = {}
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 400
		_player.body._airborne = false


## Cover (Uncharted / Assassin\'s Creed): crouch with a low wall (0.6-1.5 m, `ClimbProbe.find_cover`, native) within a metre ahead takes cover behind it: the body snaps to 0.42 m from the wall, back to it, crouched; left / right
## slides along it (1.7 m/s) while the wall goes on; crouch again, the action key (a hop over: the vault) or running away from the wall leaves. The player\'s own crouch clips play.
var cover_enabled := true
var covers_taken := 0
var _cover: Dictionary = {}
var _cover_blend := 0.0


var _cover_ledge := false ## the cover is a ledge walk: standing on a narrow ledge beside a wall, facing it, shuffling along it
var ledge_walks := 0
var cover_peeks := 0 ## the aim key held in cover: the body stands up out of its crouch to see over the wall (and ducks back when it is let go)
var _cover_peeking := false


func _try_cover() -> bool:
	if _states == null or not cover_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null or not Input.is_action_just_pressed(&"crouch"):
		return false
	var facing := -_player.global_basis.z
	var found := ClimbProbe.find_cover(_player.get_world_3d(), _player.global_position, facing, _player.collision_mask, [_player.get_rid()])
	if found.is_empty():
		return false
	_cover = found
	_cover_ledge = balance != null and balance.balancing # (on a narrow ledge: it stays standing, close to the wall it was, facing it)
	var distance := COVER_DISTANCE
	if _cover_ledge:
		distance = clampf(absf((_player.global_position - (found["point"] as Vector3)).dot(found["normal"])), LEDGE_WALK_MIN_DISTANCE, COVER_DISTANCE)
		ledge_walks += 1
	_states.call(&"cover_begin", found["normal"], COVER_SPEED, distance)
	_player._crouched = not _cover_ledge
	_cover_peeking = false
	_player.velocity = Vector3.ZERO
	state = State.COVER
	covers_taken += 1
	return true


func _cover_step(delta: float) -> void:
	var normal: Vector3 = _cover["normal"]
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	var override: Variant = _player.movement_input_override
	if override is Vector2:
		input = override as Vector2
	# the wall's face now: from the body toward it (-normal): the engine's ray, the rest is native
	var mid := _player.global_position + Vector3.UP * 0.8
	var space := _player.get_world_3d().direct_space_state
	var query := PhysicsRayQueryParameters3D.create(mid, mid - normal * 1.2, _player.collision_mask, [_player.get_rid()])
	var hit := space.intersect_ray(query)
	var found := not hit.is_empty() and absf((hit["normal"] as Vector3).y) <= 0.3
	var gap := ((hit["position"] as Vector3) - mid).dot(-normal) if found else 0.0
	var asked := Vector2(-input.x, 0.0) if _cover_ledge else input # (facing the wall, the body's right is the other way along it; and stepping back is no way out of a ledge)
	var r: Dictionary = _states.call(&"cover_step", delta, asked, found, gap, hit["normal"] if found else Vector3.ZERO, Input.is_action_just_pressed(&"crouch"), Input.is_action_just_pressed(&"jump"))
	if not found:
		_end_cover(Vector3.ZERO) # (the wall ended under the body)
		return
	_cover["normal"] = Vector3((hit["normal"] as Vector3).x, 0.0, (hit["normal"] as Vector3).z).normalized()
	_player.velocity = r["velocity"]
	_player.move_and_slide()
	var peek := not _cover_ledge and _player.firearm_out() == null and Input.is_action_pressed(&"aim") # (pop up over the wall to look and aim, duck back down when the key is let go)
	if peek and not _cover_peeking:
		cover_peeks += 1
	_cover_peeking = peek
	_player._crouched = not (peek or _cover_ledge)
	face(-(r["facing"] as Vector3) if _cover_ledge else r["facing"], delta)
	_player._update_capsule(delta)
	_player.body.update_motion(not (peek or _cover_ledge), false, r["speed"], false, true, 0.0, delta, false, Vector2(input.x, 0.0))
	if bool(r["done"]):
		_end_cover(r["exit_velocity"])


func _end_cover(push: Vector3) -> void:
	_cover_ledge = false
	_cover_peeking = false
	state = State.FREE
	_cooldown = 0.2
	_cover = {}
	_player._crouched = false
	_player.velocity = push
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 200
		_player.body._airborne = false


## Ziplines (Uncharted): the action key with a `ClimbZipline` line within reach over the head (0.9 m from the hands, the line's ends cut off) takes hold of it and rides down it, speeding up to 8 m/s along the line,
## hanging from the hands (the generated hang clip, arms overhead); the action key lets go early (a hop off forward), the end of the line drops the body with its speed.
var zipline_enabled := true
var ziplines_ridden := 0
var _zip_from := Vector3.ZERO
var _zip_to := Vector3.ZERO
var _zip_t := 0.0 # metres along the line
var _zip_speed := 0.0


## The hands on a line overhead (a rope, a bar, a cable): each wrist goes a little under its grip point on the line (the fingers curl over it), the hand IK keeps it there. `upper` / `lower` are the two grip points.
var _overhead_height := ZIP_HANDS_HEIGHT ## kept for the begin of a state (the first frames have no posed shoulders to read)
var _overhead_offset := Vector3.ZERO ## where the posed shoulders' middle is from the body's place (smoothed): the generated hang clips curl and lean the body, so a fixed hang left the hands 0.4 m short of the line
var _overhead_last := Vector3.ZERO
var _overhead_known := false
var _overhead_age := 0


## Fits the body's place so its posed shoulders are under the grip point `line_point`, an arm's reach (0.85 of it) below: the arms then reach the line in any pose the clip passes through.
func _fit_overhead(line_point: Vector3) -> void:
	if hands != null and _overhead_known and hands.shoulders.has(&"left") and hands.shoulders.has(&"right"):
		var middle := ((hands.shoulders[&"left"] as Vector3) + (hands.shoulders[&"right"] as Vector3)) * 0.5
		_overhead_age += 1
		_overhead_offset = _overhead_offset.lerp(middle - _overhead_last, 0.3 if _overhead_age < 45 else 0.08) # (fast while the pose changes at the grab, then only the clip's average pose: its own cyclic shoulder motion is the arm IK's to follow, not the body's to cancel)
		_player.global_position = line_point - Vector3.UP * (0.85 * hands.arm_reach()) - _overhead_offset
	else:
		_player.global_position = Vector3(_player.global_position.x, line_point.y - _overhead_height, _player.global_position.z)
		_overhead_offset = Vector3(0.0, _overhead_height - 0.85 * (hands.arm_reach() if hands != null else 0.5), 0.0)
	_overhead_last = _player.global_position
	_overhead_known = true


func _begin_overhead() -> void:
	_overhead_known = false
	_overhead_age = 0
	_overhead_height = ZIP_HANDS_HEIGHT


func _grip_overhead(upper: Vector3, lower: Vector3) -> void:
	if hands == null:
		return
	var under := Vector3.UP * (hands.palm_length() * 0.55)
	hands.targets = {&"left": upper - under, &"right": lower - under}
	hands.weight = 1.0
	hands.foot_weight = 0.0
	hands.foot_targets.clear()
	hands.hinge = false
	hands.lean = 0.0
	hands.turn_step = 0.5
	hands.elbow_step = 0.05


func _try_zipline() -> bool:
	if _states == null or not zipline_enabled or _cooldown > 0.0 or _player.body == null or not Input.is_action_just_pressed(&"jump"):
		return false
	var hands_at := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
	var best_d := ZIP_GRAB_RADIUS
	var best_t := -1.0
	var best_line: ClimbZipline = null
	for node: Node in _player.get_tree().get_nodes_in_group(&"zipline"):
		var line := node as ClimbZipline
		if line == null:
			continue
		var a := line.start_point()
		var b := line.end_point()
		var ab := b - a
		var along := clampf((hands_at - a).dot(ab) / ab.length_squared(), 0.0, 1.0)
		var d := (a + ab * along).distance_to(hands_at)
		if d < best_d and along < 0.95:
			best_d = d
			best_t = along * ab.length()
			best_line = line
	if best_line == null:
		return false
	_zip_from = best_line.start_point()
	_zip_to = best_line.end_point()
	_zip_t = best_t
	_zip_speed = maxf(_player.velocity.dot((_zip_to - _zip_from).normalized()), 1.0)
	_begin_overhead()
	_states.call(&"zip_begin", _zip_from, _zip_to, _zip_t, _zip_speed, ZIP_ACCEL, ZIP_MAX_SPEED, ZIP_HANDS_HEIGHT)
	var clip := &"gvhmr_HY_ZipHang_s3" if _generated_ok and _player.body.anim_player.has_animation("moves/gvhmr_HY_ZipHang_s3") else &"gvhmr_HY_HangIdleA_s0" # (a body hanging from a cable by both hands, swaying: the generated clip; the hang idle without it)
	if _generated_ok and _player.body.anim_player.has_animation("moves/" + clip):
		_player.body.anim_player.play("moves/" + clip, 0.15, 1.0)
	state = State.ZIP
	ziplines_ridden += 1
	_player.velocity = Vector3.ZERO
	return true


func _zip_step(delta: float) -> void:
	var r: Dictionary = _states.call(&"zip_step", delta, Input.is_action_just_pressed(&"jump"))
	_player.global_position = r["position"]
	face(r["facing"], delta)
	var along := (_zip_to - _zip_from).normalized()
	var zip_hands := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
	_fit_overhead(zip_hands)
	_grip_overhead(zip_hands + along * 0.12, zip_hands - along * 0.12) # (both hands on the line, one a little ahead)
	if bool(r["done"]):
		_end_zip(r["velocity"])


func _end_zip(velocity: Vector3) -> void:
	state = State.FREE
	_fade_out = hands != null and _ik_blend > 0.0 # (the hands let go of the line over the IK fade)
	_cooldown = 0.5
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		_player.body._airborne = false


## Rope swings (Uncharted): the action key with the hands near the free end of a `ClimbRopeSwing` rope takes hold of it; the body swings on it as a pendulum (`ClimbStatesNative.swing_*`, it keeps the speed it came with),
## forward / back pump it, the action key lets go with the swing's speed (up and out), crouch drops. The pose is the generated rope swing clip (`HY_RopeSwing_s2`, the hang without it).
var swing_enabled := true
var swings_made := 0
var swing_peak := 0.0 ## the biggest angle the swing has reached (rad, for the lab)
var swing_theta := 0.0 ## the angle now (rad, + along the swing's axis)
var swing_length := 0.0 ## how far down the rope the hands are (m from the anchor)
var swing_climbing := false
var _swing_rope: ClimbRopeSwing = null
var _swing_pin := 0
var _swing_phase := 0.0
var _swing_amplitude := 0.0
var _swing_pose := false
var _swing_climb_amount := 0.0
var _swing_length_before := 0.0
var _swing_axis := Vector3.RIGHT


func _try_swing() -> bool:
	if _states == null or not swing_enabled or _cooldown > 0.0 or _player.body == null or not Input.is_action_just_pressed(&"jump"):
		return false
	var hands_at := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
	var best: ClimbRopeSwing = null
	var best_near: Dictionary = {}
	var best_d := SWING_GRAB_RADIUS
	for node: Node in _player.get_tree().get_nodes_in_group(&"rope_swing"):
		var rope := node as ClimbRopeSwing
		if rope == null:
			continue
		var near := rope.nearest_point(hands_at)
		if float(near["distance"]) < best_d:
			best_d = float(near["distance"])
			best_near = near
			best = rope
	if best == null:
		return false
	var grab: Vector3 = best_near["position"] # (it takes hold where its hands are on the rope: the pendulum is as long as the rope above that point)
	var pendulum := maxf(grab.distance_to(best.global_position), 1.2) # (as short as the native state's minimum: the body is put exactly where the hands took hold)
	var flat_velocity := Vector3(_player.velocity.x, 0.0, _player.velocity.z)
	_swing_axis = flat_velocity.normalized() if flat_velocity.length() > 0.5 else -_player.global_basis.z
	_states.call(&"swing_begin", best.global_position, pendulum, grab, _player.velocity, _swing_axis, _player.get_gravity().length(), ZIP_HANDS_HEIGHT, 1.2, maxf(best.length - 0.6, pendulum))
	_swing_rope = best
	_swing_pin = int(best_near["index"])
	swing_length = 0.0 # (a swing starts from nothing: not the last one's length, phase or climbing)
	_swing_phase = 0.0
	_swing_climb_amount = 0.0
	swing_climbing = false
	_begin_overhead()
	state = State.SWING
	swings_made += 1
	swing_peak = 0.0
	_swing_amplitude = 0.0
	_swing_pose = false
	_bar_clip = &""
	_player.velocity = Vector3.ZERO
	return true


func _swing_step(delta: float) -> void:
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	if _player.movement_input_override is Vector2:
		input = _player.movement_input_override
	var pumping := Input.is_action_pressed(&"sprint") # (sprint + forward / back pushes the swing; forward / back alone climb up / down the rope)
	var r: Dictionary = _states.call(&"swing_step", delta, -input.y if pumping else 0.0, 0.0 if pumping else -input.y, Input.is_action_just_pressed(&"jump"), Input.is_action_just_pressed(&"crouch"))
	swing_climbing = not pumping and absf(input.y) > 0.1
	if is_instance_valid(_swing_rope):
		_swing_pin = _swing_rope.index_for(float(r["length"]))
	_player.global_position = r["position"]
	face(r["facing"], delta)
	swing_theta = float(r["theta"])
	_swing_length_before = swing_length if swing_length > 0.0 else float(r["length"])
	swing_length = float(r["length"])
	swing_peak = maxf(swing_peak, absf(swing_theta))
	if is_instance_valid(_swing_rope):
		var swing_hands := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
		_fit_overhead(swing_hands)
		_swing_rope.pin(_swing_pin, swing_hands) # (the rope's node at the hands goes with them; the part below hangs free, the body pushes it aside)
		var up_the_rope := (_swing_rope.global_position - swing_hands).normalized()
		_swing_phase += (_swing_length_before - swing_length) / 0.35 # (one hand-over-hand cycle every 0.35 m of rope)
		_swing_climb_amount = move_toward(_swing_climb_amount, 1.0 if swing_climbing else 0.0, delta * 6.0)
		var wave := sin(TAU * _swing_phase) * 0.13 * _swing_climb_amount
		_grip_overhead(swing_hands + up_the_rope * (0.22 + wave), swing_hands - up_the_rope * wave) # (one hand over the other on the rope; climbing, they take turns reaching up)
	if _generated_ok:
		_swing_amplitude = maxf(absf(swing_theta), _swing_amplitude - delta * 0.5) # (how much of a swing there is, falling away when it dies down)
		if _swing_amplitude > 0.35: # (a swing: the swing pose; back to the calm hang only when it has all but stopped: one threshold made the pose switch, and the shoulders pop, as the swing died down)
			_swing_pose = true
		elif _swing_amplitude < 0.2:
			_swing_pose = false
		var clip := &"gvhmr_HY_RopeSwing_s2" if _swing_pose else &"gvhmr_HY_ZipHang_s3" # (a swing: the generated swing pose, legs thrown forward; hanging or climbing: the calm hang, the hands do the climbing by IK; the generated rope climb clip collapses the hips)
		if not _player.body.anim_player.has_animation("moves/" + clip):
			clip = &"gvhmr_HY_ZipHang_s3"
		if clip != _bar_clip and _player.body.anim_player.has_animation("moves/" + clip):
			_bar_clip = clip
			_player.body.anim_player.play("moves/" + clip, 0.2, 1.0)
	if bool(r["done"]):
		_end_bar(r["velocity"])


## Monkey bars (Uncharted): the action key with a `ClimbMonkeyBars` bar within reach over the head takes hold of it; forward / back move the body along it hand over hand (the generated cable hang clip), the action key lets go forward, crouch drops, the end of the bars steps off. The state is `ClimbStatesNative.bar_*`.
var bars_enabled := true
var bars_grabbed := 0
var _bar_clip := &""


func _try_bar() -> bool:
	if _states == null or not bars_enabled or _cooldown > 0.0 or _player.body == null or not Input.is_action_just_pressed(&"jump"):
		return false
	var hands_at := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
	var best_d := ZIP_GRAB_RADIUS
	var best_t := -1.0
	var best_line: ClimbZipline = null
	for node: Node in _player.get_tree().get_nodes_in_group(&"monkey_bars"):
		var line := node as ClimbZipline
		if line == null:
			continue
		var a := line.start_point()
		var ab := line.end_point() - a
		var along := clampf((hands_at - a).dot(ab) / ab.length_squared(), 0.0, 1.0)
		var d := (a + ab * along).distance_to(hands_at)
		if d < best_d:
			best_d = d
			best_t = along * ab.length()
			best_line = line
	if best_line == null:
		return false
	_begin_overhead()
	_states.call(&"bar_begin", best_line.start_point(), best_line.end_point(), best_t, BAR_SPEED, ZIP_HANDS_HEIGHT, -_player.global_basis.z)
	_bar_clip = &""
	state = State.BAR
	bars_grabbed += 1
	_player.velocity = Vector3.ZERO
	return true


func _bar_step(delta: float) -> void:
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	if _player.movement_input_override is Vector2:
		input = _player.movement_input_override
	var r: Dictionary = _states.call(&"bar_step", delta, -input.y, Input.is_action_just_pressed(&"jump"), Input.is_action_just_pressed(&"crouch"))
	_player.global_position = r["position"]
	face(r["facing"], delta)
	var bar_hands := _player.global_position + Vector3.UP * ZIP_HANDS_HEIGHT
	_fit_overhead(bar_hands)
	var bar_way: Vector3 = r["facing"]
	_grip_overhead(bar_hands + bar_way * 0.16, bar_hands - bar_way * 0.16)
	if _generated_ok:
		var clip := &"gvhmr_HY_ZipHang_s3" # (the generated monkey bars clip tilted the body nearly flat while moving: the cable hang does for both, the hands are overhead)
		if clip != _bar_clip and _player.body.anim_player.has_animation("moves/" + clip):
			_bar_clip = clip
			_player.body.anim_player.play("moves/" + clip, 0.2, 1.0)
	if bool(r["done"]):
		_end_bar(r["velocity"])


func _end_bar(velocity: Vector3) -> void:
	_release_swing()
	state = State.FREE
	_fade_out = hands != null and _ik_blend > 0.0 # (the hands let go of the line over the IK fade)
	_cooldown = 0.5
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		_player.body._airborne = false


## Poles and pipes (Uncharted): the action key (jump) with a thin vertical pole within reach ahead (`ClimbProbe.find_pole`, native) takes hold of it: the body hugs the pole, forward climbs up it at 1.5 m/s,
## back goes down (2.4 m/s, a slide), left / right goes round it, the action key jumps off backwards, crouch lets go. At the top of the pole it lets go and steps off it forward.
var pole_enabled := true
var poles_made := 0
var _pole: Dictionary = {}
var _pole_angle := 0.0
var _pole_y := 0.0
var _pole_moving := 0.0
var _pole_probe := 0.0
var _pole_misses := 0
var _pole_phase := 0.0
var _pole_out := Vector3.BACK
var _pole_clip := &""


func _try_pole() -> bool:
	if _states == null or not pole_enabled or _cooldown > 0.0 or _player.body == null:
		return false
	var grounded := _player.is_on_floor()
	if not (Input.is_action_just_pressed(&"jump") if grounded else (_player.velocity.y < 4.0 and Input.is_action_pressed(&"jump"))):
		return false
	var facing := -_player.global_basis.z
	var found := ClimbProbe.find_pole(_player.get_world_3d(), _player.global_position, facing, _player.collision_mask, [_player.get_rid()])
	if found.is_empty() or (found["top"] as float) - (found["bottom"] as float) < 1.8:
		return false
	_pole = found
	var n: Vector3 = found["normal"]
	_pole_angle = atan2(n.x, n.z)
	_pole_out = Vector3(sin(_pole_angle), 0.0, cos(_pole_angle))
	_pole_y = clampf(_player.global_position.y, (found["bottom"] as float) - 1.0, (found["top"] as float) - POLE_BODY_TOP)
	_pole_moving = 0.0
	_states.call(&"pole_begin", found["axis"], found["radius"], found["top"], found["bottom"], _pole_angle, _pole_y, POLE_UP_SPEED, POLE_DOWN_SPEED, POLE_TURN_SPEED, POLE_OFFSET, POLE_BODY_TOP, POLE_JUMP_OUT, POLE_JUMP_UP)
	_pole_clip = &"gvhmr_HY_PoleUp_s0" # (a rope too: the generated rope clip collapses the hips, so the wrists could not stay on a thin rope; the hands are on it by IK either way)
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _pole_clip)):
		_pole_clip = &"gvhmr_HY_PoleUp_s0" # (no rope clip loaded: the pole one)
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _pole_clip)):
		_pole_clip = &""
	_pole_misses = 0
	_begin_overhead()
	state = State.POLE
	poles_made += 1
	_player.velocity = Vector3.ZERO
	return true


## Fits the body sideways to the pole: its posed shoulders at arm's reach (0.85 of it) from the pole's surface (the rope clip leans the body away from a thin rope; the height is the climb's own).
func _fit_pole(axis: Vector3, radius: float) -> void:
	if hands != null and _overhead_known and hands.shoulders.has(&"left") and hands.shoulders.has(&"right"):
		var middle := ((hands.shoulders[&"left"] as Vector3) + (hands.shoulders[&"right"] as Vector3)) * 0.5
		_overhead_age += 1
		_overhead_offset = _overhead_offset.lerp(middle - _overhead_last, 0.3 if _overhead_age < 45 else 0.08) # (fast while the pose changes at the grab, then only the clip's average pose: its own cyclic shoulder motion is the arm IK's to follow, not the body's to cancel)
		var want := Vector3(axis.x, 0.0, axis.z) + _pole_out * (radius + 0.85 * hands.arm_reach())
		var body := want - Vector3(_overhead_offset.x, 0.0, _overhead_offset.z)
		_player.global_position = Vector3(body.x, _player.global_position.y, body.z)
	_overhead_last = _player.global_position
	_overhead_known = true


## The hands on the pole: one a little above the other, each wrist on its side of the pole's surface facing the body (the fingers wrap round it); the hand IK holds them there while the body climbs.
func _grip_pole(axis: Vector3, radius: float) -> void:
	if hands == null:
		return
	var base := Vector3(axis.x, _player.global_position.y, axis.z)
	var side := _pole_out.cross(Vector3.UP).normalized()
	var reach := radius + 0.06
	hands.targets = {&"left": base + Vector3.UP * 1.55 + _pole_out * reach - side * 0.08, &"right": base + Vector3.UP * 1.3 + _pole_out * reach + side * 0.08}
	hands.weight = 1.0
	hands.foot_weight = 0.0
	hands.foot_targets.clear()
	hands.hinge = false
	hands.lean = 0.0
	hands.turn_step = 0.5
	hands.elbow_step = 0.05


func _pole_step(delta: float) -> void:
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	var override: Variant = _player.movement_input_override
	if override is Vector2:
		input = override as Vector2
	var axis: Vector3 = _pole["axis"]
	var radius: float = _pole["radius"]
	_pole_probe -= delta
	if _pole_probe <= 0.0: # (the pole's ends are looked for again as the body climbs: the first look only sees a few metres of it)
		_pole_probe = 0.2
		var again := ClimbProbe.find_pole(_player.get_world_3d(), Vector3(axis.x, _pole_y, axis.z) + _pole_out * (radius + 0.5), -_pole_out, _player.collision_mask, [_player.get_rid()])
		if not again.is_empty():
			_pole_misses = 0
			_pole["top"] = maxf(float(_pole["top"]), float(again["top"]))
			_pole["bottom"] = minf(float(_pole["bottom"]), float(again["bottom"]))
			_states.call(&"pole_set_ends", _pole["top"], _pole["bottom"])
		elif _pole_y > float(_pole["bottom"]) + 1.0:
			_pole_misses += 1
			if _pole_misses >= 3: # (nothing there three looks running: the top of the pole is at the hands; one missed look (a collar, a bracket) is not the end of it)
				_pole["top"] = _pole_y + POLE_BODY_TOP - 0.3
				_states.call(&"pole_set_ends", _pole["top"], _pole["bottom"])
	var r: Dictionary = _states.call(&"pole_step", delta, input, Input.is_action_just_pressed(&"jump"), Input.is_action_just_pressed(&"crouch"))
	_pole_y = r["y"]
	_pole_out = -(r["facing"] as Vector3)
	var vertical: float = r["vertical"]
	_player.global_position = r["position"]
	face(r["facing"], delta)
	_fit_pole(axis, radius)
	_grip_pole(axis, radius)
	if _pole_clip != &"":
		var ap := _player.body.anim_player
		if ap.current_animation != "moves/" + _pole_clip:
			ap.play("moves/" + _pole_clip, 0.15, 0.0)
		ap.speed_scale = 1.0
		var anim := ap.get_animation("moves/" + _pole_clip)
		if anim != null and absf(vertical) > 0.05:
			_pole_phase = fposmod(_pole_phase + vertical * delta * 1.2, anim.length * 2.0) # (back and forth through the clip: its loop would pop the body's height)
			ap.seek(_pole_phase if _pole_phase < anim.length else anim.length * 2.0 - _pole_phase, true)
	if bool(r["done"]):
		_end_pole(r["velocity"])


func _end_pole(velocity: Vector3) -> void:
	state = State.FREE
	_fade_out = hands != null and _ik_blend > 0.0 # (the hands let go of the pole over the IK fade)
	_cooldown = 0.4
	_pole = {}
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		_player.body._airborne = false


## Sliding (Assassin's Creed / Uncharted): crouch while running (sprint held, >= 4.3 m/s) slides along the ground feet first, low (the crouch capsule), slowing to a stop over 0.9 s; the action key jumps out of it.
## The player's own physics carry the body (move_and_slide), so it goes under what the low capsule fits under and stops at what is in the way.
var slide_enabled := true
var slides_made := 0
var _slide_dir := Vector3.ZERO
var _slide_speed := 0.0
var _slide_t := 0.0


func _try_slide() -> bool:
	if _states == null or not slide_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null:
		return false
	if not (Input.is_action_just_pressed(&"crouch") and Input.is_action_pressed(&"sprint")):
		return false
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z)
	if flat.length() < SLIDE_MIN_SPEED:
		return false
	_slide_dir = flat.normalized()
	_states.call(&"slide_begin", _slide_dir, flat.length(), SLIDE_TIME)
	_player._crouched = true
	var clip := &"gvhmr_HY_SlideLow_s2" # (lying on the back, feet first: the picked variant; the first slide clip is the fallback)
	if _generated_ok and not _player.body.anim_player.has_animation("moves/" + clip):
		clip = &"gvhmr_HY_SlideFeet_s0"
	if _generated_ok and _player.body.anim_player.has_animation("moves/" + clip):
		_player.body.anim_player.play("moves/" + clip, SLIDE_BLEND_IN, 1.0)
	state = State.SLIDE
	slides_made += 1
	return true


func _slide_step(delta: float) -> void:
	var r: Dictionary = _states.call(&"slide_step", delta) # (the speed falling to a stop: native)
	_player.velocity.x = (r["velocity"] as Vector3).x
	_player.velocity.z = (r["velocity"] as Vector3).z
	if not _player.is_on_floor():
		_player.velocity += _player.get_gravity() * delta
	_player.move_and_slide()
	_player._update_capsule(delta)
	face(_slide_dir, delta)
	var jump := Input.is_action_just_pressed(&"jump")
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z).length()
	if bool(_states.call(&"slide_done", flat, _player.is_on_floor(), jump)):
		state = State.FREE
		_cooldown = 0.15
		_player._crouched = false
		if jump:
			_player.velocity.y = _player.jump_velocity
		if clips_ok:
			_clip = &""
			_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 400
			_player.body.climb_exit_blend_time = SLIDE_BLEND_OUT # (from lying to running: slowly, over most of a second; set after the window, which resets it to the default)
			_player.body._airborne = false


## Wall running (Prince of Persia / Assassin's Creed): in the air, sprint held, moving fast along a wall that is beside the body (a tall near-vertical wall within 0.75 m at the knee, chest and head),
## the body runs along it for up to 1.3 s, rising a little then sinking slowly, then comes off it (or kicks off with the action key, away from the wall and up). `ClimbProbe.find_run_wall` (native).
var wall_run_enabled := true
var wall_runs_made := 0
var _wr_dir := Vector3.ZERO
var _wr_speed := 0.0
var _wr_vy := 0.0
var _wr_t := 0.0
var _wr_normal := Vector3.ZERO
var _wr_side := 1
var _wr_cool := 0.0
var _wr_clip := &""


func _try_wall_run(delta: float) -> bool:
	_wr_cool = maxf(_wr_cool - delta, 0.0)
	if _states == null or not wall_run_enabled or _wr_cool > 0.0 or _cooldown > 0.0 or _player.is_on_floor() or _player.body == null:
		return false
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z)
	if flat.length() < WALLRUN_MIN_SPEED or not Input.is_action_pressed(&"sprint") or _player.velocity.y < -3.0:
		return false
	var found := ClimbProbe.find_run_wall(_player.get_world_3d(), _player.global_position, flat.normalized(), _player.collision_mask, [_player.get_rid()])
	if found.is_empty() or (found["ahead"] as float) < 0.5:
		return false
	_wr_normal = found["normal"]
	_wr_side = found["side"]
	_wr_dir = (flat - _wr_normal * flat.dot(_wr_normal)).normalized() # (along the wall)
	_wr_speed = maxf(flat.length(), WALLRUN_MIN_SPEED)
	_wr_vy = maxf(_player.velocity.y, WALLRUN_RISE)
	_wr_t = 0.0
	_states.call(&"wallrun_begin", _wr_dir, _wr_speed, _wr_vy, _wr_normal, WALLRUN_TIME, WALLRUN_SINK, WALLRUN_DISTANCE, WALLRUN_KICK_OUT, WALLRUN_KICK_UP)
	_wr_clip = &"gvhmr_HY_WallRun_s0"
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _wr_clip)):
		_wr_clip = &""
	if _wr_clip != &"":
		_player.body.anim_player.play("moves/" + _wr_clip, 0.12, 1.3)
	state = State.WALLRUN
	wall_runs_made += 1
	_player.velocity = Vector3.ZERO
	return true


func _wall_run_step(delta: float) -> void:
	var found := ClimbProbe.find_run_wall(_player.get_world_3d(), _player.global_position, _wr_dir, _player.collision_mask, [_player.get_rid()])
	var r: Dictionary = _states.call(&"wallrun_step", delta, not found.is_empty(), found.get("normal", Vector3.ZERO), found.get("distance", 0.0), found.get("ahead", 0.0),
			Input.is_action_just_pressed(&"jump"), Input.is_action_pressed(&"sprint"))
	_player.global_position += r["step"]
	face(r["facing"], delta)
	if bool(r["done"]):
		_end_wall_run(r["velocity"])


func _end_wall_run(velocity: Vector3) -> void:
	state = State.FREE
	_cooldown = 0.2
	_wr_cool = 0.8
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		_player.body._airborne = false


## The generated clips the climb plays (HY-Motion, task 109): the leaps. They are loaded into the player's animation library at setup, only these (the whole pack is off by default).
const GENERATED_CLIPS := ["HY_LeapUp_s0", "HY_LeapForward_s0", "HY_LeapSideRight_s0", "HY_LeapSideLeft_s0", "HY_VaultLow_s0", "HY_VaultWaist_s0", "HY_WallRun_s0", "HY_SlideFeet_s0", "HY_PoleUp_s0", "HY_FallCatch_s0", "HY_HardLand_s0", "HY_HangIdleA_s0", "HY_SlideLow_s2", "HY_RopeC_s0", "HY_SlipOneHand_s0", "HY_HangSwing_s0", "HY_HangTired_s0", "HY_ZipHang_s3", "HY_RopeSwing_s2", "HY_WallUpA_s0", "HY_WallDownR_s1", "HY_BeamWalk_s2", "HY_BeamIdle_s3"]
var generated_clips_enabled := true
var wall_clips_enabled := true ## the climb up / down clips play on a wall of holds
var _generated_ok := false
var _leap_clip := &""
var _catch_clip := &""
var fall_catches := 0


func _add_generated_clips() -> void:
	if not generated_clips_enabled or _player == null or _player.body == null:
		return
	var body := _player.body
	var map: Variant = body.get("_target_humanoid_map")
	var lib: AnimationLibrary = body.anim_player.get_animation_library(&"moves") if body.anim_player != null else null
	if lib == null or not (map is Dictionary) or (map as Dictionary).is_empty():
		return
	GvhmrPack.add_named(lib, body.skeleton, map as Dictionary, GENERATED_CLIPS)
	_generated_ok = true


## The clip for a leap in `direction` (x along the wall to the right, y up), "" when it is not there.
func _leap_clip_for(direction: Vector2) -> StringName:
	if not _generated_ok:
		return &""
	var name := "HY_LeapUp_s0"
	if absf(direction.x) > 0.6 and absf(direction.y) < 0.6:
		name = "HY_LeapSideRight_s0" if direction.x > 0.0 else "HY_LeapSideLeft_s0"
	elif direction.y < 0.3:
		name = "HY_LeapForward_s0"
	var clip := StringName("gvhmr_" + name)
	return clip if _player.body.anim_player.has_animation("moves/" + clip) else &""


func _begin_hop(to: Dictionary, direction: Vector2) -> void:
	core.hop_begin(_ledge, to, direction, _player.global_position) # (draws the hop's length and the leading hand; the legs go with the body to the new hold)
	if grip != null and grip_enabled:
		grip.call(&"spend", HOP_GRIP_COST)
	state = State.HOP
	hops_made += 1


func _hop_step(delta: float) -> void:
	_time += delta
	var step: Dictionary = core.hop_step(delta, _hang_drop, _hang_back, STANCE_RATE) # (the ledge between the two, the body's arc, the legs and the head)
	_ledge = step["ledge"]
	_player.global_position = step["position"]
	var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
	face(-(_ledge["normal"] as Vector3), delta)
	_hang_motion(delta, 0.0, right, false)
	_place_hands(1.0, 1.0, 0.0, 0.0, core.hop_hand_ledges())
	_animate_hang(delta)
	if step["done"]:
		_end_hop()


func _end_hop() -> void:
	_ledge = _hop_to
	var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
	state = State.HANG
	_from = _player.global_position
	_time = 0.0
	_hang_blend = HOP_BLEND
	_hands_ready = false
	_grab_pending = false
	_shimmy_lift = 0.0
	shuffle.reset((_ledge["point"] as Vector3).dot(right))
	feet.reset((_ledge["point"] as Vector3).dot(right), false)
	_begin_adapt(0.0, HOP_ADAPT)


func _start_mantle() -> bool:
	var normal: Vector3 = _ledge["normal"]
	var top := _top_position()
	var space_ok := not _player.test_move(Transform3D(_player.global_basis, top + Vector3.UP * 0.05),
			Vector3.ZERO)
	if not space_ok:
		return false
	if clips_ok:
		_begin_clip(false)
		return true
	_from = _player.global_position
	_time = 0.0
	_hang_mix = 0.0
	state = State.MANTLE
	return normal != Vector3.ZERO


func _mantle(delta: float) -> void:
	if _stand_grab:
		_stand_grab_clip(delta)
		return
	if clips_ok:
		_mantle_clip(delta)
		return
	_time += delta
	var progress := clampf(_time / MANTLE_TIME, 0.0, 1.0)
	var top := _top_position()
	var over := _from
	over.y = top.y + 0.02
	if progress < MANTLE_RISE:
		_player.global_position = _from.lerp(over, smoothstep(0.0, 1.0, progress / MANTLE_RISE))
	else:
		_player.global_position = over.lerp(top, smoothstep(0.0, 1.0,
				(progress - MANTLE_RISE) / (1.0 - MANTLE_RISE)))
	_place_hands(1.0 - smoothstep(MANTLE_RISE, 1.0, progress))
	animate(delta)
	if progress >= 1.0:
		_finish(Vector3.ZERO)


## Jump off a hold: up, toward the wall with W, away from it with S, sideways with A / D.
func _leap(normal: Vector3, input: Vector2) -> void:
	var right := (-normal).cross(Vector3.UP).normalized()
	_finish(Vector3.UP * LEAP_UP - normal * (LEAP_OUT * -input.y) + right * (LEAP_OUT * input.x))


## Lets go of everything (the climbing is switched off).
## The rope the body swung on lets go of the hands (whatever way the swing ended).
func _release_swing() -> void:
	if is_instance_valid(_swing_rope):
		_swing_rope.unpin()
		_swing_rope = null


func release() -> void:
	if state != State.FREE:
		_finish(Vector3.ZERO)


## True while the climb has the body (hanging, pulling up, on a wall).
func is_active() -> bool:
	return state != State.FREE


## True when the crouch key means "drop" (hanging, or at an edge to hang from), not crouch.
func wants_crouch() -> bool:
	return state != State.FREE or not _drop_ledge().is_empty()


## Standing at the top of a wall: the ledge to lower down to. `anywhere` looks all around (the
## nearest edge to the way the body faces), else only straight ahead.
func _drop_ledge(anywhere := false) -> Dictionary:
	if not _player.is_on_floor() or _cooldown > 0.0:
		return {}
	var facing := -_player.global_basis.z
	facing.y = 0.0
	var ledge := {}
	for turn: int in ([0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7, 8] if anywhere else [0]):
		ledge = ClimbProbe.find_below(_player.get_world_3d(), _player.global_position,
				facing.normalized().rotated(Vector3.UP, turn * PI / 8.0), _player.collision_mask,
				[_player.get_rid()])
		if not ledge.is_empty():
			break
	if ledge.is_empty():
		return {}
	var feet := (ledge["point"] as Vector3) - Vector3.UP * (_hang_drop + 0.3)
	if ClimbProbe.ground_within(_player.get_world_3d(), feet + (ledge["normal"] as Vector3) * 0.3,
			0.3, _player.collision_mask, [_player.get_rid()]):
		return {} # too low to hang from: just step down
	return ledge


## Crouch at an edge you face, or E at any edge (the body turns round to the wall as it hangs).
func _try_drop_to_hang() -> bool:
	var by_key := Input.is_action_just_pressed(&"interact") and _player._current_interactable() == null
	if not by_key and not Input.is_action_just_pressed(&"crouch"):
		return false
	var ledge := _drop_ledge(by_key)
	if ledge.is_empty():
		return false
	_ledge = ledge
	_from = _player.global_position
	_time = 0.0
	_grab_pending = false
	if clips_ok:
		_begin_clip(true)
		return true
	_foot_head = 0.0
	_hands_ready = false
	state = State.HANG
	_player.velocity = Vector3.ZERO
	return true


func _finish(velocity: Vector3) -> void:
	if state == State.COVER or state == State.SLIDE:
		_player._crouched = false # (let go of while crouched in cover or in a slide: it stands)
	_release_swing()
	state = State.FREE
	_clear_lean()
	if core != null:
		core.clear_motion() # (the body's movement and the look start from nothing next time)
	if ledge_hands != null:
		ledge_hands.head_yaw = 0.0
		ledge_hands.head_pitch = 0.0
	if hands != null:
		hands.torso_turn = 0.0
	_stand_grab = false
	_cooldown = COOLDOWN
	_player.velocity = velocity
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 600
		_player.body._airborne = false # the next update_motion starts the jump or the idle
	if hands != null:
		_fade_out = _ik_blend > 0.0 # (the IK fades out in the next frames, FREE's update)
		if not _fade_out:
			hands.weight = 0.0
			hands.targets.clear()
			hands.foot_weight = 0.0
			hands.foot_targets.clear()


## Where the body hangs: against the wall, the hands the arm's length under the edge.
func _hang_position() -> Vector3:
	return core.hang_position(_ledge, _hang_drop, _hang_back)


## Standing on the top, just inside the edge.
func _top_position() -> Vector3:
	return core.top_position(_ledge)


## How far the hand is lifted off the ledge: a hop's arc in the hang; the pull-up starts from the lift the hand had and eases it out over 0.2 s.
func _hand_lift(side: StringName) -> float:
	return core.hand_lift(side, state == State.HOP, state == State.HANG, _time)


func _place_hands(weight: float, hook := 1.0, drop := 0.0, slide := 0.0, hand_ledges := {}) -> void:
	if hands == null:
		return
	var normal: Vector3 = _ledge["normal"]
	var placed: Dictionary = core.place({"hanging": state == State.HANG, "hopping": state == State.HOP, "mantling": state == State.MANTLE and not _stand_grab,
			"stand_grab": state == State.MANTLE and _stand_grab, "time": _time, "body": _player.global_position, "hang_mix": _hang_mix, "foot_head": _foot_head,
			"palm_length": hands.palm_length(), "arm_reach": hands.arm_reach(), "palm_skin": PlayerHandHoldIKModifier.PALM_SKIN}, _ledge, hand_ledges, hands.shoulders, hook, drop, slide)
	hands.targets = placed["targets"]
	_hold_targets.merge(placed["hold_targets"], true) # (where the ledge holds the hand: the reach and the lean are worked out against this, not the dropped target)
	if ledge_hands != null:
		ledge_hands.plane_y = (_ledge["point"] as Vector3).y
		ledge_hands.normal = normal
		ledge_hands.lip = _ledge["point"]
		ledge_hands.hook = hook
		ledge_hands.dangle = 1.0 - feet.stance
		ledge_hands.plane_y_side.clear()
		ledge_hands.lip_side.clear()
		for hand_side: StringName in hand_ledges:
			ledge_hands.plane_y_side[hand_side] = (hand_ledges[hand_side]["point"] as Vector3).y
			ledge_hands.lip_side[hand_side] = hand_ledges[hand_side]["point"]
		ledge_hands.active_until_frame = Engine.get_physics_frames() + 15
	hands.turn_step = 0.5 # (an arm bone turns 29 degrees a frame at most: the clip's own twist of the arm flips in one frame at the top of the pull-up)
	hands.elbow_step = 0.05 # (an elbow moves 5 cm a frame at most: the arm flipped its bend in one frame when the shoulders came above the hands in the pull-up)
	hands.weight = weight
	hands.foot_targets.clear()
	hands.foot_weight = 0.0
	if placed["feet"]: # (a hang puts the toes on the wall face, knees bent out; the pull-up keeps the feet on the face until they come up to the top)
		hands.foot_targets.merge(placed["foot_targets"], true)
		hands.knee_way = placed["knee_way"]
		hands.knee_ways.merge(placed["knee_ways"], true)
		hands.foot_weight = placed["foot_weight"]


func face(direction: Vector3, delta: float) -> void:
	var yaw := atan2(-direction.x, -direction.z)
	var step := angle_difference(_player.rotation.y, yaw) * minf(TURN_SPEED * delta, 1.0)
	# the view stays where the mouse put it while the body turns (as the player's own catch-up does)
	_player._look_yaw -= step
	_player.third_person_arm.rotation.y = _player._look_yaw
	_player.rotate_y(step)


func animate(delta: float) -> void:
	_player.body.update_motion(false, false, 0.0, false, false, -1.0, delta, false)


func movement_override() -> Variant:
	return _player.movement_input_override


## The distance from the hands to the feet while hanging (the arm's length under the hold).
func hang_drop() -> float:
	return _hang_drop


func _on_wall(delta: float) -> void:
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	if movement_override() is Vector2:
		input = movement_override()
	if Input.is_action_just_pressed(&"jump"):
		_leap(_wall.normal, input)
		return
	if Input.is_action_just_pressed(&"crouch"):
		_finish(Vector3.ZERO)
		return
	if _wall.at_top(input):
		var ledge := ClimbProbe.find(_player.get_world_3d(), _player.global_position,
				-_wall.normal, _player.collision_mask, [_player.get_rid()])
		if not ledge.is_empty():
			_ledge = ledge
			_from = _player.global_position
			_time = 0.0
			_foot_head = 0.0
			_hands_ready = false
			state = State.HANG
			return
	if not _wall.update(delta, input): # (the holds the hands were on are gone)
		_finish(_wall.normal)
		return
	_down_time = _down_time + delta if input.y > 0.5 and _wall.pick_blocked(input) else 0.0
	if _down_time > 0.6: # nothing lower to hold: let go
		_finish(_wall.normal * 1.0)
		return
	_wall_animate(delta, input)


## The body on a wall of holds: the generated climb up / down clips play while the stick asks for up / down (the hands and feet are on their holds by IK), the standing pose otherwise.
func _wall_animate(delta: float, input: Vector2) -> void:
	animate(delta)
	if not _generated_ok or not wall_clips_enabled:
		return
	var clip := &""
	if input.y < -0.3:
		clip = &"gvhmr_HY_WallUpA_s0"
	elif input.y > 0.3:
		clip = &"gvhmr_HY_WallDownR_s1"
	if clip == &"" or not _player.body.anim_player.has_animation("moves/" + clip):
		_clip = &""
		return
	_play(clip, 0.25, 1.0)


## Switches to the hang clips: the wrists sit WRIST_HANG above the capsule, the body HANG_BACK
## out from the wall face.
## On a beam (`PlayerBalance.balancing`, not wobbling): the generated beam walk while it moves and the beam idle while it stands, played over the locomotion's clip after the player's `update_motion`; when the beam is
## over the body's own locomotion is given back (the blend the climb exits use).
var beam_clips_enabled := true
var _beam_clip_on := false


func balance_animate() -> void:
	if balance == null or _player == null or _player.body == null or not _generated_ok or not beam_clips_enabled:
		return
	var anim := _player.body.anim_player
	var on_beam := balance.balancing and state == State.FREE and _player.is_on_floor() and balance.wobble < 0.2
	if on_beam:
		var moving := Vector2(_player.velocity.x, _player.velocity.z).length() > 0.3 and not balance.turning
		var clip := "moves/gvhmr_HY_BeamWalk_s2" if moving else "moves/gvhmr_HY_BeamIdle_s3"
		if anim.has_animation(clip) and anim.current_animation != clip:
			anim.play(clip, 0.25, 1.0)
		_beam_clip_on = true
	elif _beam_clip_on:
		_beam_clip_on = false
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		if _player.is_on_floor(): # (in the air the locomotion's own jump / fall clip is already the one playing: forcing the idle there showed a standing body mid-jump)
			_player.body._airborne = false
			anim.play("moves/unarmed_idle", 0.25, 1.0)


func use_clips(wrist_hang := WRIST_HANG, wrist_up := WRIST_UP, hang_back := HANG_BACK,
		hand_home := ClimbHandShuffle.HOME) -> void:
	clips_ok = true
	_hang_drop = wrist_hang
	_wrist_up = wrist_up
	_hang_back = hang_back
	shuffle.home = hand_home


func _animate_hang(delta: float) -> void:
	if not clips_ok:
		animate(delta)
		return
	if _time > GRAB_CLIP_TIME:
		_grab_pending = false
	if _variant_clip != &"" and _time < _variant_until and _slip_age >= SLIP_TIME: # (a long idle hang: now and then the body swings or tires, from the generated clips, the hands stay on the ledge by IK)
		_play(_variant_clip, HANG_VARIANT_BLEND, 1.0)
	elif _slip_age < SLIP_TIME and slip_clip_enabled and _generated_ok and _player.body.anim_player.has_animation("moves/gvhmr_HY_SlipOneHand_s0"): # (a slip: the body's own motion from the generated clip, the hands stay on the ledge by IK)
		_play(&"gvhmr_HY_SlipOneHand_s0", 0.08, 1.0)
	elif _grab_pending and _catch_clip != &"":
		_play(_catch_clip, 0.1, 1.2)
	elif _grab_pending:
		_play(ClimbClips.GRAB, 0.1, GRAB_CLIP_SPEED)
	else:
		_play(ClimbClips.IDLE, HANG_VARIANT_BLEND if (_variant_until > 0.0 and _time < _variant_until + 1.5) else 0.2, 1.0) # (back from a variant: as slowly as it went in)


func _play(clip: StringName, blend: float, speed: float, reverse := false) -> void:
	var body := _player.body
	var key := StringName("%s%s" % [clip, "<" if reverse else ">"])
	if _clip == key:
		return
	_clip = key
	body.anim_player.play("moves/" + clip, blend, -speed if reverse else speed, reverse)
	body.anim_player.speed_scale = 1.0


func _clear_lean() -> void:
	core.clear_pull()
	if hands != null:
		hands.lean = 0.0
		hands.hips_drop = 0.0
		hands.hinge = false


## Starts the pull-up clip (or, `reverse`, its lowering into a hang).
func _begin_clip(reverse: bool) -> void:
	core.pull_begin(reverse) # (keeps the lift each hand had: the pull-up eases it out)
	_reverse = reverse
	_clear_lean()
	_stand_grab = false
	if reverse:
		var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
		shuffle.reset((_ledge["point"] as Vector3).dot(right))
		feet.reset((_ledge["point"] as Vector3).dot(right))
	_hands_ready = reverse
	_from = _player.global_position
	_time = 0.0
	_origin = _hang_position()
	_origin.y = (_ledge["point"] as Vector3).y - _wrist_up
	state = State.MANTLE
	_player.velocity = Vector3.ZERO
	_clip = &""


## The reach clip: the body stays where it stood (the clip's own crouch and spring move the pose), slides in to the wall, the hands come onto the ledge for the last part, and the hang takes over.
func _stand_grab_clip(delta: float) -> void:
	_time += delta
	var length := ClimbClips.length(ClimbClips.BRACED)
	var clip_time := _time * STAND_GRAB_SPEED
	var progress := clampf(clip_time / length, 0.0, 1.0)
	var normal: Vector3 = _ledge["normal"]
	var held := _hang_position()
	var in_to := Vector3(held.x, _from.y, held.z)
	_player.global_position = _from.lerp(in_to, smoothstep(0.15, 0.85, progress))
	face(-normal, delta)
	_hang_mix = smoothstep(0.55, 0.95, progress)
	_place_hands(smoothstep(0.3, 0.75, progress))
	_play(ClimbClips.BRACED, 0.15, STAND_GRAB_SPEED)
	if clip_time >= length:
		_from = _player.global_position
		_time = 0.0
		_foot_head = 0.3
		_hands_ready = false
		_stand_grab = false
		state = State.HANG
		_begin_adapt(0.0)


## What the pull-up asks of the body so the planted hands stay on the platform: it is drawn toward the wall (`_mantle_pull`), the chest leans over the ledge (`_lean_asked`), the palms slide on the floor
## toward the body (`_slide_asked`) and, when the shoulders are too high for the arms to reach the floor at all, the hands go down to the body's sides (`_drop_asked`). They all read how far the arms
## fell short last frame (the hands' IK reports the shoulders), and are INTEGRATORS with a dead band: a value only moves while the arms are short (or have plenty of slack), so it settles where the
## arms just reach and holds there. (Set straight from the shortfall they swung between two values every frame: the shake.)
func _update_pull(normal: Vector3) -> void:
	if hands == null:
		return
	core.pull_update(_last_delta, hands.weight, hands.shoulders, hands.targets, _hold_targets, hands.arm_reach(), (_ledge["point"] as Vector3).y + PlayerHandHoldIKModifier.PALM_SKIN, normal)


func _mantle_clip(delta: float) -> void:
	_time += delta
	_last_delta = delta
	feet.stance = move_toward(feet.stance, 1.0, STANCE_RATE * delta) # (the pull-up and the lowering have the feet on the wall)
	var along := clampf(_time * UP_SPEED / ClimbClips.length(ClimbClips.UP), 0.0, 1.0)
	core.pull_look(_reverse, along, delta) # (the head goes where the body goes: up in the pull-up, down in the lowering, and eases back near the end)
	_hang_motion(delta, 0.0, (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized(), false) # (the hang's sway eases out as the pull-up starts)
	core.settle_shimmy_lift(delta) # (the feet stay where they were as the body comes down from the shimmy's height)
	var length := ClimbClips.length(ClimbClips.UP)
	var clip_time := _time * UP_SPEED
	var at := clampf(length - clip_time if _reverse else clip_time, 0.0, length)
	var normal: Vector3 = _ledge["normal"]
	var off := ClimbClips.path(ClimbClips.UP, at)
	if not _reverse:
		_update_pull(normal)
	_player.global_position = core.pull_position(_from, _origin, off, normal, _top_position(), _time, at, length)
	face(-normal, delta)
	var progress := clip_time / length
	_hang_mix = smoothstep(0.55, 0.95, progress) if _reverse else 1.0 - smoothstep(0.0, 0.3, _time)
	hands.hinge = true
	hands.lean_direction = -normal
	hands.lean = core.pull_lean(_reverse, at, length, _player.global_position.y, (_ledge["point"] as Vector3).y, hands.shoulder_height()) # (the chest goes down over the ledge only as far as its top allows)
	_place_hands(1.0 - smoothstep(PUSH_RELEASE_FROM, PUSH_RELEASE_TO, at / length), 1.0 - smoothstep(HOOK_RELEASE_FROM, HOOK_RELEASE_TO, at / length), _drop_asked, _slide_asked)
	_play(ClimbClips.DOWN if _reverse else ClimbClips.UP, 0.1, UP_SPEED)
	if clip_time >= length - 0.05:
		if _reverse:
			_from = _player.global_position
			_time = 0.0
			_grab_pending = false
			_foot_head = 0.3
			state = State.HANG
			_begin_adapt(0.0)
		else:
			_finish(Vector3.ZERO)

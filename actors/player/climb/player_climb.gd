class_name PlayerClimb
extends RefCounted
## Ledge climbing for the player (Uncharted-style, opt-in: PlayerClimbInstall puts it on a Player).
## FREE -> a jump toward a ledge in reach catches it -> HANG (hands IK'd to the edge, A / D
## shimmy along it, W pulls up, jump leaps, crouch drops) -> MANTLE (up and over onto the top) ->
## FREE. Crouch at a wall's edge, facing off it, lowers into a hang.
## `update()` returns true on the frames it owns the body; the player then skips its own movement.
## With the Mixamo hang clips (ClimbClips) the body plays them and the hand IK only fine-tunes the
## hands onto the ledge; without them the legs play the fall clip and the arms are IK alone.

enum State { FREE, HANG, MANTLE, WALL, HOP, VAULT, WALLRUN, SLIDE, POLE, ZIP, COVER }

const GRAB_SPEED_Y := 3.5 # m/s: faster upward than this the jump is still launching
const HANG_FOOT_OUT := 0.12 # m the ankle is out from the wall face (the foot's thickness)
const HANG_FOOT_WEIGHT := 0.9
const PREDICT_STEP := 0.05 ## s between two looks along the predicted flight
const PREDICT_HORIZON := 0.9 ## s of flight looked ahead
const PREDICT_EVERY := 3 ## physics frames between two predictions
const ANTICIPATE_TIME := 0.5 ## s before the catch the arms begin to rise
const ANTICIPATE_MAX := 0.85 ## of the hands' IK weight before the catch
const ANTICIPATE_RATE := 5.0 ## 1/s
const ADAPT_MIN := 0.5 ## s: the shortest the body takes after a catch to be ready to hold and move
const ADAPT_MAX := 1.6 ## the longest of the draw ...
const ADAPT_HARD := 0.7 ## ... and up to this much more after a hard catch (a fast fall onto the ledge)
const ADAPT_CALM := 0.45 ## the share a calm entry takes (lowered over the edge, the standing grab)
const REGRIP_LIFT := 0.022 ## m a hand lifts to take a better hold
const HANG_VARIANT_AFTER := Vector2(6.0, 12.0) ## s of idle hanging before a variant clip plays (drawn)
const HANG_VARIANT_BLEND := 0.9 ## s the body takes to go into a variant clip and back out (the clips move the whole body)
const HANG_VARIANT_MAX := 3.0 ## s a variant clip plays at most
const SLIP_LIFT := 3.5 ## times that, for a hand that slips
const SLIP_DIP := 0.1 ## m the body drops when a hand slips
const SLIP_TIME := 0.7 ## s a slip lasts
const HOP_GRIP_COST := 0.03 ## of the grip a hop takes
const LEAP_GRIP_COST := 0.08
const GRIP_FALL_COOLDOWN := 1.5 ## s after the grip gave out before anything can be caught
const REGRIP_SHIFT := 0.035 ## m a hand moves along the ledge as it does
const SETTLE_RISE := 0.06 ## m the body hangs higher at the start of the settling than it will (the elbows bent: the arms have 2-3 cm of slack, so it cannot hang lower without the hands leaving the ledge)
const SETTLE_PULLS := 3.0 ## small pulls (how many times it hauls itself a little higher) in the settling
const SETTLE_TWIST := 0.10 ## rad the torso shifts its weight to either side while it settles
const SETTLE_LOOK := 0.5 ## rad the head turns to check each hand (third person)
const LOOK_AIM_DEPTH := 0.6 ## m in front of the face the angles to a target edge are worked from
const LOOK_AIM_MAX := Vector2(0.55, 0.75) ## rad the head turns at most to a target edge (yaw, pitch)
const LOOK_AIM_GAIN := Vector2(0.5, 1.2) ## how much of the angle to the edge the head takes (the neck turns easily to the side, so a side edge got too much)
const LEDGE_HEAD_HEIGHT := 1.55 ## m above the feet
const LOOK_YAW := 0.6 ## rad the head turns to a side held
const LOOK_UP := 0.32 ## rad it lifts for up
const LOOK_DOWN := 0.22 ## rad it drops for down
const LOOK_DELAY := Vector2(0.04, 0.28) ## s: the reaction time before the head follows a direction (drawn each time)
const LOOK_STRENGTH := Vector2(0.75, 1.2) ## how far it goes (drawn each time)
const LOOK_RISE := 5.0
const LOOK_BACK := 3.0
const FALL_CATCH_SPEED := 5.5 ## m/s of fall speed at a catch above which the generated fall-catch clip plays
const COVER_SPEED := 1.7 ## m/s along the wall in cover
const COVER_DISTANCE := 0.42 ## m from the wall
const ZIP_HANDS_HEIGHT := 2.0 ## m from the feet to the line
const ZIP_GRAB_RADIUS := 0.9 ## m the hands may be from the line to catch it
const ZIP_ACCEL := 5.0 ## m/s^2 (more downhill)
const ZIP_MAX_SPEED := 8.0
const POLE_ROPE_RADIUS := 0.05 ## m: a thinner one is a rope (its own clip)
const POLE_UP_SPEED := 1.5 ## m/s up a pole
const POLE_DOWN_SPEED := 2.4 ## m/s down
const POLE_TURN_SPEED := 1.0 ## m/s round it
const POLE_OFFSET := 0.3 ## m the body's middle is out from the pole's surface
const POLE_BODY_TOP := 1.8 ## m the pole must go above the feet (the hands reach about this far)
const POLE_JUMP_OUT := 3.0
const POLE_JUMP_UP := 4.0
const SLIDE_MIN_SPEED := 4.3 ## m/s to start a slide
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
const HINT_REACH := 0.42 ## of the way from the held edge to the next the nearer hand stretches
const HINT_RISE_RATE := 4.0 ## 1/s the arm stretches
const HINT_BACK_RATE := 5.0 ## and comes back
const HINT_CHECK_EVERY := 0.2 ## s between two looks for the edge that way
const HINT_LIFT := 0.02 ## m the stretching hand comes off its hold
const HOP_HAND_LIFT := 0.07 ## m a hand lifts off an edge on its way to the next
const HOP_DIP := 0.05 ## m the body crouches (up) or takes the weight (down) in a hop
const HOP_RISE := 0.07 ## m it springs past the next edge going up
const HOP_BLEND := 0.06 ## s the body takes to settle into the hang place after a hop
const HOP_ADAPT := 0.5 ## the share of the adaptation time a hop onto an edge takes
const GRAB_BLEND := 0.2 # s to settle into the hang
const SHIMMY_SPEED := 1.0 # m/s
const MANTLE_TIME := 1.0 # s
const MANTLE_RISE := 0.6 # fraction of the mantle spent going up before going over
const COOLDOWN := 0.5 # s after letting go / mantling before the next grab
const HAND_SPREAD := 0.22 # m each hand sits from the middle
const HAND_BACK := 0.07 # m behind the edge, on the top surface
const SHOULDER_BACK := 0.3 # m the body hangs from the wall face (capsule radius + a little)
const SHOULDER_BEHIND := 0.08 # m the shoulders sit behind the capsule centre (measured)
const REACH_FRACTION := 0.9 # of the full arm: the elbows stay a little bent
const TURN_SPEED := 8.0 # 1/s the body turns to face the wall
const LEAP_UP := 6.5 # m/s a leap off a hold goes up
const LEAP_OUT := 3.0 # m/s it goes toward / away from the wall or sideways
const WRIST_HANG := 1.78 # m the wrists are above the capsule in the hang clip (measured)
const WRIST_UP := 2.0 # the same at the start of the pull-up clip
const SHIMMY_LIFT := 0.2 ## m the body hangs higher while it shimmies (the elbows bend): a hand then reaches 0.4 m to the side of its shoulder, straight down the arms reach 0.17
const SHIMMY_LIFT_RATE := 1.0 ## m/s
const STANCE_RATE := 2.0 ## 1/s: how fast the legs go from dangling to the climbing stance and back
const HEAD_LOOK := 0.6 ## rad the head turns toward the reaching hand (third person)
const HEAD_NOD := 0.12 ## rad it lifts to see the hand on the ledge
const MOTION_TWIST := 0.22 ## rad the torso twists toward the reaching hand
const MOTION_ROLL := 0.10 ## rad it tilts toward the way it goes
const MOTION_BOB_DIP := 0.025 ## m the hips dip as the weight goes onto the planted hand
const MOTION_BOB_RISE := 0.03 ## m they rise while the body shifts
const MOTION_YAW := 0.05 ## rad the shoulders lead the body's turn
const MOTION_DEPTH := 0.02 ## m the hips swing out from the wall in the shift
const MOTION_FOLLOW := 9.0 ## 1/s: how fast these follow (smoothed)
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
const HOOK_GAP := 0.003 ## m between the hooked palm and the wall's face
const HOOK_KNUCKLE_UP := 0.012 ## m the knuckle bones are above the lip when the hand hooks it (a finger's flesh radius: the finger lies on the top from there)
const HOOK_RELEASE_FROM := 0.12 ## of the pull-up clip: the hooked hand turns to push on the top (palm down)
const HOOK_RELEASE_TO := 0.4
const LEAN_MAX := 1.4 ## rad the chest leans over the ledge toward the hands during the pull-up (the shoulders come down and forward, the planted hands stay in reach longer)
const SIDE_REACH := 0.85 ## of the arm: how far under the shoulder the hand hangs at the body's side
const SIDE_OUT := 0.1 ## m out to the side of the shoulder
const SLIDE_FROM := 0.04 ## m the arms are short of the hold (with the lean doing what it can) before the palms slide on the floor toward the body
const SLIDE_GAIN := 20.0 ## 1/s per metre of shortfall past SLIDE_FROM
const SLIDE_BACK_RATE := 1.5
const SLIDE_MAX := 0.45 ## m a palm slides at most
const SIDE_FLOOR_REACH := 0.97 ## of the arm: the shoulders higher over the floor than this, the hands leave the platform
const DROP_SPAN := 0.1
const DROP_RATE := 4.0 ## 1/s
const DROP_DEAD := 0.01 ## m the shoulders may be too high for the floor before the hands go
const DROP_SLACK_BAND := 0.04
const DROP_BACK_RATE := 3.0
const LEAN_SLACK := 0.92 ## of the arm: the lean begins when a hold is further than this from its shoulder
const LEAN_GAIN := 55.0 ## rad/s the lean grows per metre of shortfall (an integrator: it settles where the arms just reach)
const LEAN_DEAD := 0.004 ## m of shortfall the lean ignores
const LEAN_SLACK_BAND := 0.05 ## m of slack in the arms before the lean, slide and drop come back
const LEAN_DOWN_RATE := 1.0 ## rad/s
const LEAN_HIPS_HEIGHT := 0.95 ## m the hips are above the capsule's base
const LEAN_CLEARANCE := 0.14 ## m the leaned chest stays above the ledge's top
const LEAN_OUT_FROM := 0.8 ## of the clip: the chest comes upright again
const LEAN_OUT_TO := 0.97
const PUSH_RELEASE_FROM := 0.82 ## the hands let go of the edge, once both feet are over it (the clip's arms hang at the sides by then)
const PUSH_RELEASE_TO := 0.97
const PULL_MAX := 0.2 ## m the pull-up draws the body toward the wall to keep the shoulders within the arms' reach of the planted hands (the clip's body swings out to 0.7 m, its arms are longer than this rig's)
const PULL_FOLLOW := 0.7 ## of the reach excess corrected a frame, at the PULL_RATE at most
const PULL_RATE := 1.2 ## m/s the pull may grow
const PULL_SLACK := 0.04 ## m of slack in the arms before the pull relaxes
const PULL_RELAX := 0.4 ## m/s the pull relaxes
const MANTLE_BULGE := 0.0 # m the pull-up and the lowering keep the body out from the wall at their middle
const IK_FADE := 0.18 # s the hands' and feet's IK takes to come in and to go out (the pose snapped 40-135 deg at each grab, let-go and leap when it stepped from 0 to 1)
const UP_SPEED := 2.0 # the pull-up clip plays this much faster than authored

var state := State.FREE
var enabled := true
var hands: PlayerHandHoldIKModifier
var _motion := {"twist": 0.0, "roll": 0.0, "bob": 0.0, "yaw": 0.0, "depth": 0.0, "lateral": 0.0, "head": 0.0, "nod": 0.0} # the body's human movement while it hangs and shimmies (`_hang_motion`), smoothed
var _motion_phases: Array[float] = [] # the idle sway's own phases, drawn once: no two climbs sway alike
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
var _shimmy_lift := 0.0 # m the body is above its hang place while it shimmies
var _lift_at_start := {} # side -> the lift the hand had when the pull-up began
var _hold_targets := {} # side -> where the ledge holds the hand this frame (before the drop to the sides)
var _slide_asked := 0.0 # 0..1: how far the planted hands have slid on the platform toward the body (`_update_pull`)
var _drop_asked := 0.0 # 0..1: how far the hands have gone from the ledge to the body's sides (`_update_pull`: when the arms cannot reach the edge any more)
var _last_delta := 0.016
var _lean_asked := 0.0 # rad the arms ask the chest to lean over the ledge (`_update_pull`)
var _mantle_pull := 0.0 # m the pull-up draws the body toward the wall (`_update_pull`)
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
var slips_made := 0
var slip_clip_enabled := true
var grip_falls := 0
var _slip_age := 99.0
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
var _hint_geom: Dictionary = {} # the edge hinted at (kept while the arm comes back)
var _hint_amount := 0.0 # 0..1 how far the arm has stretched
var _hint_side := &"right" # the arm that stretches: the nearer one
var _hint_dv := 0.0 # and how far up (m)
var _hint_du := 0.0 # how far along the wall the edge is (m, to the right)
var _hint_timer := 0.0
## The head faces the direction held (up, down, diagonal; third person): after a reaction time drawn each time the direction is taken up, by a strength drawn too, with a slow wander on top.
var _look_dir := Vector2.ZERO # x to the right, y up
var _look_amount := 0.0 # 0..1
var _look_mult := 1.0
var _look_delay := 0.0
var _look_held := 0.0 # s the direction has been held
var _look_aim := Vector2.ZERO # when on: where the head turns (yaw to the right, pitch up, rad) to see the edge it is going to, worked out from the head to that edge
var _look_aim_on := false
var _hop_hint_k := 0.0
var _hop_hint_side := &"right"
var _hop_from: Dictionary = {}
var _hop_to: Dictionary = {}
var _hop_t := 0.0 # 0..1
var _hop_len := 0.7 # s
var _hop_dir := Vector2.UP # x along the wall to the right, y up
var _hop_start := Vector3.ZERO # the body's place when the hop began
var _hop_lead := &"right" # the hand that goes first
var _adapt_len := 0.0 # s after the body has settled into the hang before it can act: it finds its grip and its balance (drawn at each catch)
var _landing_dip := 0.0 # m the hips dip at the catch (the harder the catch, the more), recovering with a small overshoot
var _regrip := {} # side -> {t0, dur, shift}: when a hand lifts, moves a little and takes a better hold, and how long it takes
var _foot_settle := [] # [{t0, side, by, by_h, dur}] the slow steps the feet make while it settles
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
	if ClassDB.class_exists(&"ClimbGripNative"):
		grip = ClassDB.instantiate(&"ClimbGripNative")
		grip.call(&"set_seed", 7)
	balance = PlayerBalance.new().setup(player, hands)
	var reach := hands.arm_reach() * REACH_FRACTION
	var across := SHOULDER_BACK + HAND_BACK + SHOULDER_BEHIND # shoulder to hand, horizontally
	_hang_drop = hands.shoulder_height() + sqrt(maxf(reach * reach - across * across, 0.01))
	return self


## True while climbing owns the player this physics frame.
func update(delta: float) -> bool:
	if not enabled or _player == null:
		return false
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
			if _try_cover() or _try_zipline() or _try_pole() or _try_slide() or _try_wall_run(delta) or _try_vault() or _try_drop_to_hang() or _try_stand_grab() or _try_grab():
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
	var forward := _grab_forward(_player.velocity)
	var gravity := _player.get_gravity()
	var at := _player.global_position
	var velocity := _player.velocity
	var time := 0.0
	while time < PREDICT_HORIZON:
		at += velocity * PREDICT_STEP + 0.5 * gravity * PREDICT_STEP * PREDICT_STEP
		velocity += gravity * PREDICT_STEP
		time += PREDICT_STEP
		if velocity.y > GRAB_SPEED_Y:
			continue
		var ledge := ClimbProbe.find(_player.get_world_3d(), at, forward, _player.collision_mask, [_player.get_rid()])
		if not ledge.is_empty():
			return {"ledge": ledge, "eta": time}
	return {}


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
	var hard := clampf(impact / 8.0, 0.0, 1.0)
	var calm := impact <= 0.01
	_adapt_len = (shuffle.rng.randf_range(ADAPT_MIN, ADAPT_MAX) * (ADAPT_CALM if calm else 1.0) + hard * ADAPT_HARD) * scale
	_landing_dip = clampf(impact * 0.012, 0.0, 0.09)
	feet.kick(hard)
	_regrip.clear()
	_foot_settle.clear()
	if scale < 0.5: # (a hop onto the next edge: the body is ready almost at once, no slow settling)
		return
	var window := maxf(_adapt_len, 0.4)
	var first_left := shuffle.rng.randf() < 0.5
	for i in 2: # (the hands take their holds one after the other, each over about a third of the time, in a random order)
		var side: StringName = (&"left" if first_left else &"right") if i == 0 else (&"right" if first_left else &"left")
		if calm and shuffle.rng.randf() < 0.4:
			continue
		_regrip[side] = {"t0": _hang_blend + window * (0.08 + 0.42 * i) + shuffle.rng.randf_range(0.0, window * 0.08), "dur": window * shuffle.rng.randf_range(0.28, 0.36),
				"shift": shuffle.rng.randf_range(-REGRIP_SHIFT, REGRIP_SHIFT), "done": false}
	for i in 2: # (and a foot or two feel for a better footing, slowly)
		if shuffle.rng.randf() < 0.75:
			_foot_settle.append({"t0": _hang_blend + window * (0.25 + 0.4 * i), "side": &"left" if shuffle.rng.randf() < 0.5 else &"right", "by": shuffle.rng.randf_range(-0.06, 0.06),
					"by_h": shuffle.rng.randf_range(-0.04, 0.05), "dur": window * 0.3, "done": false})


## How far through the adaptation it is (0 at the catch's settle, 1 when ready), and the slow settling of the whole body over it.
func _adapt_progress() -> float:
	if state != State.HANG or _adapt_len <= 0.0:
		return 1.0
	return clampf((_time - _hang_blend) / _adapt_len, 0.0, 1.0)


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
	_slip_age += delta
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


## The body hangs a little high at first, the elbows bent, and relaxes into the hang place over the adaptation, with a few small pulls on the way.
func _settle_offset(_normal: Vector3) -> Vector3:
	var a := _adapt_progress()
	if a >= 1.0:
		return Vector3.ZERO
	var s := clampf((1.0 - smoothstep(0.0, 1.0, a)) + 0.07 * sin(a * PI * SETTLE_PULLS) * (1.0 - a), 0.0, 1.1)
	return Vector3.UP * (SETTLE_RISE * s)


## The hands' and feet's part of the settling: a hand lifts and takes its hold a little aside (the shift is given to the hand for good when it lands), a foot takes one slow step.
func _advance_settling() -> void:
	for side: StringName in _regrip.keys():
		var g: Dictionary = _regrip[side]
		if not bool(g["done"]) and _time >= float(g["t0"]) + float(g["dur"]):
			g["done"] = true
			shuffle.nudge(side, float(g["shift"]))
	for step: Dictionary in _foot_settle:
		if not bool(step["done"]) and _time >= float(step["t0"]):
			step["done"] = true
			feet.slow_step(step["side"], float(step["by"]), float(step["by_h"]), float(step["dur"]))


## The body is ready to hold and move: the adaptation time after a catch has passed (and always, outside a hang).
func ready_for_input() -> bool:
	return state != State.HANG or _time >= _hang_blend + _adapt_len


## How far a hand lifts off the ledge to take a better hold (m): one slow arc in the adaptation, each hand its own time.
func _regrip_lift(side: StringName) -> float:
	if not _regrip.has(side):
		return 0.0
	var g: Dictionary = _regrip[side]
	var at := (_time - float(g["t0"])) / float(g["dur"])
	return REGRIP_LIFT * float(g.get("amp", 1.0)) * sin(PI * at) if at >= 0.0 and at <= 1.0 else 0.0


## How far along the ledge the hand has moved so far on its way to the better hold (m): it slides over while lifted, and keeps it (the shuffle's place takes it over when the hold is done).
func _regrip_shift(side: StringName) -> float:
	if not _regrip.has(side):
		return 0.0
	var g: Dictionary = _regrip[side]
	if bool(g["done"]):
		return 0.0
	var at := (_time - float(g["t0"])) / float(g["dur"])
	return float(g["shift"]) * smoothstep(0.0, 1.0, clampf(at, 0.0, 1.0))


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
	var moved := 0.0
	var ready := ready_for_input()
	_update_hint(input, ready, delta)
	var want := signf(input.x) if ready and not (_hint_amount > 0.15 and absf(input.y) >= 0.35) else 0.0 # (a direction with an edge there is a hint of the reach, not a shimmy)
	var allowed := shuffle.body_speed(want, (_ledge["point"] as Vector3).dot(right)) # (the hand first: the body waits for the reaching hand, then shifts over it)
	if allowed > 0.0:
		var next := (_ledge["point"] as Vector3) + right * input.x * SHIMMY_SPEED * allowed * delta
		var found := ClimbProbe.follow(_player.get_world_3d(), _ledge, next,
				_player.collision_mask, [_player.get_rid()])
		if not found.is_empty():
			_ledge = found
			moved = input.x
	shuffle.update((_ledge["point"] as Vector3).dot(right), want, delta)
	feet.update((_ledge["point"] as Vector3).dot(right), want, allowed > 0.0, delta)
	_shimmy_lift = move_toward(_shimmy_lift, SHIMMY_LIFT if shuffle.cycling(want) else 0.0, SHIMMY_LIFT_RATE * delta)
	feet.stance = move_toward(feet.stance, 1.0 if shuffle.cycling(want) else 0.0, STANCE_RATE * delta) # (the legs dangle while it hangs still, set themselves on the wall to shimmy)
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
	var landing := -_landing_dip * exp(-_time * 4.5) * cos(_time * 9.0) # (the catch jolts the hips down, and they come back with a small overshoot)
	_advance_settling()
	var held := _hang_position() + _settle_offset(normal) + Vector3.UP * (_shimmy_lift + float(_motion["bob"]) + landing - _slip_dip()) + normal * float(_motion["depth"]) + right * float(_motion["lateral"])
	_player.global_position = _from.lerp(held, smoothstep(0.0, _hang_blend, _time))
	face((-normal).rotated(Vector3.UP, float(_motion["yaw"])), delta)
	_place_hands(1.0, 1.0, 0.0, 0.0, _hint_hand_ledges())
	_animate_hang(delta)


## The body of a person shimmying, not a rail: with each reach the torso twists and tilts toward the reaching hand and the shoulders lead (the yaw), the hips dip as the weight goes onto the planted
## hand and rise as the body shifts, swing out a little from the wall, and come back with the catch; each cycle with its own effort (`ClimbHandShuffle.effort`), so no two are alike; hanging still
## the body sways, breathes and shifts its weight, slowly. Smoothed, so nothing steps. `active` false lets the values ease out (the pull-up).
## Where the head turns to see an edge: the angles from the head to it, seen from the wall's face.
func _aim_at(point: Vector3) -> Vector2:
	var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
	var to := point - (_player.global_position + Vector3.UP * LEDGE_HEAD_HEIGHT)
	return Vector2(clampf(atan2(to.dot(right), LOOK_AIM_DEPTH) * LOOK_AIM_GAIN.x, -LOOK_AIM_MAX.x, LOOK_AIM_MAX.x), clampf(atan2(to.y, LOOK_AIM_DEPTH) * LOOK_AIM_GAIN.y, -LOOK_AIM_MAX.y * 0.7, LOOK_AIM_MAX.y))


func _hang_motion(delta: float, want: float, right: Vector3, active: bool) -> void:
	if _motion_phases.is_empty():
		for i in 6:
			_motion_phases.append(shuffle.rng.randf() * TAU)
	var target := {"twist": 0.0, "roll": 0.0, "bob": 0.0, "yaw": 0.0, "depth": 0.0, "lateral": 0.0, "head": 0.0, "nod": 0.0}
	if active and motion_enabled:
		var body_u := (_ledge["point"] as Vector3).dot(right)
		var d := shuffle.direction()
		var e := shuffle.effort
		var p := shuffle.progress(body_u)
		var s := sin(PI * p)
		var k := smoothstep(0.0, 1.0, p)
		match shuffle.phase():
			ClimbHandShuffle.REACH:
				target["head"] = -d * HEAD_LOOK * e * smoothstep(0.0, 0.6, p) # (the head looks at the hand that reaches, a little before the body: it leads)
				target["nod"] = HEAD_NOD * e * smoothstep(0.0, 0.6, p)
				target["twist"] = -d * MOTION_TWIST * e * k
				target["roll"] = MOTION_ROLL * e * k
				target["bob"] = -MOTION_BOB_DIP * e * s
				target["yaw"] = -d * MOTION_YAW * e * k
				target["depth"] = -MOTION_DEPTH * 0.5 * e * s
			ClimbHandShuffle.SHIFT:
				target["head"] = -d * HEAD_LOOK * e * (1.0 - 0.45 * k) # (and keeps looking the way it goes)
				target["nod"] = HEAD_NOD * e * (1.0 - 0.5 * k)
				target["twist"] = -d * MOTION_TWIST * e * (1.0 - k)
				target["roll"] = MOTION_ROLL * e * (1.0 - k)
				target["bob"] = MOTION_BOB_RISE * e * s
				target["yaw"] = -d * MOTION_YAW * e * (1.0 - k)
				target["depth"] = MOTION_DEPTH * e * s
			ClimbHandShuffle.CATCH:
				target["head"] = -d * HEAD_LOOK * 0.55 * e * (1.0 - k) # (the other hand comes up: the look eases back)
				target["nod"] = HEAD_NOD * 0.5 * e * (1.0 - k)
				target["twist"] = d * MOTION_TWIST * 0.45 * e * s
				target["bob"] = -MOTION_BOB_DIP * 0.5 * e * s
				target["yaw"] = d * MOTION_YAW * 0.6 * e * s
		# the idle sway: slow, a few sines with their own phases (always there, a little more when still)
		var calm := 1.0 if want == 0.0 and shuffle.phase() == ClimbHandShuffle.READY else 0.5
		target["twist"] = float(target["twist"]) + calm * (0.035 * sin(_time * 0.62 + _motion_phases[0]) + 0.02 * sin(_time * 1.31 + _motion_phases[1]))
		target["yaw"] = float(target["yaw"]) + calm * 0.03 * sin(_time * 0.47 + _motion_phases[2])
		target["bob"] = float(target["bob"]) + calm * 0.007 * sin(_time * 1.15 + _motion_phases[3])
		target["lateral"] = calm * 0.012 * sin(_time * 0.53 + _motion_phases[4])
		target["roll"] = float(target["roll"]) + calm * 0.02 * (0.5 + 0.5 * sin(_time * 0.71 + _motion_phases[5]))
		var a := _adapt_progress()
		if a < 1.0: # (settling into the hang: the weight shifts from side to side, the chest eases, and the head checks the holds, left then right (or the other way), after a look up at the ledge)
			var fade := 1.0 - a
			target["twist"] = float(target["twist"]) + SETTLE_TWIST * sin(a * TAU * 1.5 + _motion_phases[0]) * fade
			target["roll"] = float(target["roll"]) + 0.07 * fade * (0.5 + 0.5 * sin(a * TAU * 1.5 + _motion_phases[1]))
			target["nod"] = float(target["nod"]) + 0.22 * fade
			var first := -1.0 if _regrip.has(&"left") and float((_regrip[&"left"] as Dictionary)["t0"]) <= float((_regrip.get(&"right", {&"t0": 1e9}) as Dictionary)["t0"]) else 1.0
			target["head"] = float(target["head"]) + SETTLE_LOOK * (first * smoothstep(0.10, 0.25, a) * (1.0 - smoothstep(0.35, 0.5, a)) - first * smoothstep(0.5, 0.62, a) * (1.0 - smoothstep(0.78, 0.9, a)))
		target["head"] = float(target["head"]) + calm * 0.12 * sin(_time * 0.37 + _motion_phases[2] + 1.0) * clampf(sin(_time * 0.21 + _motion_phases[4]) * 3.0, 0.0, 1.0) # (a glance now and then while hanging still)
	if _look_amount > 0.01: # (the head faces the direction held: to that side, up or down; stronger when there is an edge there, with its own wander)
		var look := smoothstep(0.0, 1.0, _look_amount) * _look_mult * (1.15 if _hint_amount > 0.3 else 1.0)
		var wander := sin(_time * 1.3 + _motion_phases[3]) * 0.07 + sin(_time * 0.7 + _motion_phases[5]) * 0.05
		if _look_aim_on: # (an edge it is going to: the head turns to see it)
			target["head"] = float(target["head"]) - (_look_aim.x + wander) * look
			target["nod"] = float(target["nod"]) + (_look_aim.y + wander * 0.5) * look
		else:
			target["head"] = float(target["head"]) - (_look_dir.x * LOOK_YAW + wander) * look
			target["nod"] = float(target["nod"]) + (LOOK_UP * maxf(_look_dir.y, 0.0) - LOOK_DOWN * maxf(-_look_dir.y, 0.0) + wander * 0.5) * look
	var settled := smoothstep(_hang_blend, _hang_blend + 0.5, _time) if state == State.HANG else 1.0 # (nothing sways while the grab is still settling)
	for key: String in target:
		target[key] = float(target[key]) * settled
	var follow := 1.0 - exp(-MOTION_FOLLOW * delta)
	for key: String in _motion:
		_motion[key] = lerpf(float(_motion[key]), float(target[key]), follow)
	hands.torso_turn = float(_motion["twist"])
	var third_person := is_instance_valid(_player.camera) and not _player.camera.current # (the head only turns for the hand in third person: in first person the view is the head)
	if ledge_hands != null:
		ledge_hands.head_yaw = float(_motion["head"]) if third_person else 0.0
		ledge_hands.head_pitch = float(_motion["nod"]) if third_person else 0.0
	if state == State.HANG:
		hands.hinge = false
		hands.lean = absf(float(_motion["roll"]))
		hands.lean_direction = right * (shuffle.direction() if shuffle.direction() != 0.0 else 1.0)


## The action key with a direction: the next edge that way, and the hop to it. False when there is none.
## The look for an edge in the direction held (up, down, diagonal: not along the wall, that is the shimmy), a few times a second; the arm nearer it stretches while there is one.
func _update_hint(input: Vector2, ready: bool, delta: float) -> void:
	var holding := ready and absf(input.y) >= 0.35
	if holding:
		if _look_held <= 0.0: # (a direction taken up: this time's reaction time and strength)
			_look_delay = shuffle.rng.randf_range(LOOK_DELAY.x, LOOK_DELAY.y)
			_look_mult = shuffle.rng.randf_range(LOOK_STRENGTH.x, LOOK_STRENGTH.y)
		_look_held += delta
		_look_dir = Vector2(input.x, -input.y).normalized()
	else:
		_look_held = 0.0
	var looking := holding and _look_held > _look_delay
	_look_amount = move_toward(_look_amount, 1.0 if looking else 0.0, (LOOK_RISE if looking else LOOK_BACK) * delta)
	var wants := hint_enabled and free_climb_enabled and ready and absf(input.y) >= 0.35 and not Input.is_action_pressed(&"jump")
	_hint_timer -= delta
	if wants and _hint_timer <= 0.0:
		_hint_timer = HINT_CHECK_EVERY
		var found := ClimbProbe.find_next(_player.get_world_3d(), _ledge, Vector2(input.x, -input.y), _player.collision_mask, [_player.get_rid()])
		if found.is_empty():
			_hint_geom = {} if _hint_amount <= 0.01 else _hint_geom
			_hint_wanted = false
		else:
			_hint_geom = found
			_hint_wanted = true
			var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
			_hint_du = ((found["point"] as Vector3) - (_ledge["point"] as Vector3)).dot(right)
			_hint_dv = (found["point"] as Vector3).y - (_ledge["point"] as Vector3).y
			var left_gap := absf(_hint_du - (-shuffle.home))
			var right_gap := absf(_hint_du - shuffle.home)
			_hint_side = &"left" if left_gap < right_gap else &"right"
	elif not wants:
		_hint_wanted = false
	_look_aim_on = false
	if not _hint_geom.is_empty() and _hint_amount > 0.01 and holding:
		_look_aim = _aim_at((_hint_geom["point"] as Vector3) + Vector3.UP * 0.05)
		_look_aim_on = true
	_hint_amount = move_toward(_hint_amount, 1.0 if (_hint_wanted and wants) else 0.0, (HINT_RISE_RATE if (_hint_wanted and wants) else HINT_BACK_RATE) * delta)
	if _hint_amount <= 0.0:
		_hint_geom = {}


var _hint_wanted := false


## The hands that are not where the edge holds them: while a hop is on, both; while the hint is up, the nearer one, a part of the way to the next edge.
func _hint_hand_ledges() -> Dictionary:
	if _hint_amount <= 0.01 or _hint_geom.is_empty():
		return {}
	return {_hint_side: _lerp_ledge(_ledge, _hint_geom, HINT_REACH * smoothstep(0.0, 1.0, _hint_amount))}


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


## How far the body has dropped in a slip (m): quickly down, then back as the hand takes hold again.
func _slip_dip() -> float:
	if _slip_age >= SLIP_TIME:
		return 0.0
	return SLIP_DIP * sin(PI * clampf(_slip_age / SLIP_TIME, 0.0, 1.0))


## A hand slips: it lifts off its hold and shakes back onto it, the body drops and swings back, the legs kick.
func _start_slip() -> void:
	var side: StringName = &"left" if shuffle.rng.randf() < 0.5 else &"right"
	_regrip[side] = {"t0": _time, "dur": SLIP_TIME, "shift": shuffle.rng.randf_range(-0.04, 0.04), "done": false, "amp": SLIP_LIFT}
	_slip_age = 0.0
	slips_made += 1
	feet.kick(0.8)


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
	if not vault_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null:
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
	_vault_t = 0.0
	_vault_speed = flat.length()
	_vault_len = clampf(VAULT_BASE_TIME + (found["depth"] as float) * 0.25, 0.55, 1.1)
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
	_vault_t = minf(_vault_t + delta / _vault_len, 1.0)
	var p := _vault_t
	var f: Vector3 = -(_vault["normal"] as Vector3)
	var land: Vector3 = _vault["land"]
	var top_y: float = _vault["top"]
	_player.global_position = ClimbMotion.vault_position(_vault_from, land, top_y, VAULT_CLEARANCE, p) # (the body's base peaks above the top: a hand on it, the legs swing over)
	face(f, delta)
	if p >= 1.0:
		_end_vault(f)


func _end_vault(forward: Vector3) -> void:
	state = State.FREE
	_cooldown = 0.25
	_vault = {}
	_player.velocity = forward * maxf(_vault_speed * 0.85, 3.0)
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


func _try_cover() -> bool:
	if not cover_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null or not Input.is_action_just_pressed(&"crouch"):
		return false
	var facing := -_player.global_basis.z
	var found := ClimbProbe.find_cover(_player.get_world_3d(), _player.global_position, facing, _player.collision_mask, [_player.get_rid()])
	if found.is_empty():
		return false
	_cover = found
	_cover_blend = 0.0
	_player._crouched = true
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
	_cover_blend = minf(_cover_blend + delta * 4.0, 1.0)
	var along := normal.cross(Vector3.UP).normalized() # (right of a body facing away from the wall)
	var want := Vector3(_player.global_position.x, 0.0, _player.global_position.z)
	# the wall's face now: from the body toward it (-normal); the body is kept COVER_DISTANCE from it
	var mid := _player.global_position + Vector3.UP * 0.8
	var space := _player.get_world_3d().direct_space_state
	var query := PhysicsRayQueryParameters3D.create(mid, mid - normal * 1.2, _player.collision_mask, [_player.get_rid()])
	var hit := space.intersect_ray(query)
	if hit.is_empty() or absf((hit["normal"] as Vector3).y) > 0.3:
		_end_cover(Vector3.ZERO) # (the wall ended under the body)
		return
	var gap := ((hit["position"] as Vector3) - mid).dot(-normal)
	_cover["normal"] = Vector3((hit["normal"] as Vector3).x, 0.0, (hit["normal"] as Vector3).z).normalized()
	_player.velocity = ClimbMotion.cover_velocity(along, input.x, COVER_SPEED, normal, gap, COVER_DISTANCE, _cover_blend) # (along the wall, and to the right distance from it)
	_player.move_and_slide()
	face(normal, delta)
	_player._update_capsule(delta)
	var speed := absf(input.x) * COVER_SPEED
	_player.body.update_motion(true, false, speed, false, true, 0.0, delta, false, Vector2(input.x, 0.0))
	if Input.is_action_just_pressed(&"crouch"):
		_end_cover(Vector3.ZERO)
	elif Input.is_action_just_pressed(&"jump"):
		_end_cover(Vector3.ZERO)
	elif input.y < -0.6 and _cover_blend >= 1.0: # (forward: away from the wall: leaves cover running)
		_end_cover(normal * 1.0)


func _end_cover(push: Vector3) -> void:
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


func _try_zipline() -> bool:
	if not zipline_enabled or _cooldown > 0.0 or _player.body == null or not Input.is_action_just_pressed(&"jump"):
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
	var clip := &"gvhmr_HY_HangIdleA_s0"
	if _generated_ok and _player.body.anim_player.has_animation("moves/" + clip):
		_player.body.anim_player.play("moves/" + clip, 0.15, 1.0)
	state = State.ZIP
	ziplines_ridden += 1
	_player.velocity = Vector3.ZERO
	return true


func _zip_step(delta: float) -> void:
	var line := _zip_to - _zip_from
	var length := line.length()
	var dir := line / length
	var advanced := ClimbMotion.zip_advance(_zip_speed, _zip_t, length, dir.y, ZIP_ACCEL, ZIP_MAX_SPEED, delta)
	_zip_speed = advanced.x
	_zip_t = advanced.y
	var on_line := _zip_from + dir * _zip_t
	_player.global_position = on_line - Vector3.UP * ZIP_HANDS_HEIGHT
	face(Vector3(dir.x, 0.0, dir.z).normalized(), delta)
	if Input.is_action_just_pressed(&"jump") and _zip_t > 0.5:
		_end_zip(dir * _zip_speed * 0.8 + Vector3.UP * 3.0)
	elif _zip_t >= length - 0.05:
		_end_zip(dir * _zip_speed * 0.7)


func _end_zip(velocity: Vector3) -> void:
	state = State.FREE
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
var _pole_phase := 0.0
var _pole_clip := &""


func _try_pole() -> bool:
	if not pole_enabled or _cooldown > 0.0 or _player.body == null:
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
	_pole_y = clampf(_player.global_position.y, (found["bottom"] as float) - 1.0, (found["top"] as float) - POLE_BODY_TOP)
	_pole_moving = 0.0
	_pole_clip = &"gvhmr_HY_RopeC_s0" if (found["radius"] as float) < POLE_ROPE_RADIUS else &"gvhmr_HY_PoleUp_s0" # (a rope: the thin one, the picked rope variant)
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _pole_clip)):
		_pole_clip = &"gvhmr_HY_PoleUp_s0" # (no rope clip loaded: the pole one)
	if not (_generated_ok and _player.body.anim_player.has_animation("moves/" + _pole_clip)):
		_pole_clip = &""
	state = State.POLE
	poles_made += 1
	_player.velocity = Vector3.ZERO
	return true


func _pole_step(delta: float) -> void:
	var input := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	var override: Variant = _player.movement_input_override
	if override is Vector2:
		input = override as Vector2
	var radius: float = _pole["radius"]
	var axis: Vector3 = _pole["axis"]
	var top: float = _pole["top"]
	var bottom: float = _pole["bottom"]
	var vertical := -input.y # up is forward
	var speed := POLE_UP_SPEED * vertical if vertical > 0.0 else POLE_DOWN_SPEED * vertical
	_pole_y += speed * delta
	_pole_angle -= input.x * POLE_TURN_SPEED * delta / (radius + POLE_OFFSET)
	_pole_moving = move_toward(_pole_moving, absf(vertical), 6.0 * delta)
	var out := Vector3(sin(_pole_angle), 0.0, cos(_pole_angle))
	_pole_probe -= delta
	if _pole_probe <= 0.0: # (the pole's ends are looked for again as the body climbs: the first look only sees a few metres of it)
		_pole_probe = 0.2
		var again := ClimbProbe.find_pole(_player.get_world_3d(), Vector3(axis.x, _pole_y, axis.z) + out * (radius + 0.5), -out, _player.collision_mask, [_player.get_rid()])
		if not again.is_empty():
			_pole["top"] = maxf(float(_pole["top"]), float(again["top"]))
			_pole["bottom"] = minf(float(_pole["bottom"]), float(again["bottom"]))
		elif _pole_y > float(_pole["bottom"]) + 1.0:
			_pole["top"] = _pole_y + POLE_BODY_TOP - 0.3 # (nothing there: the top of the pole is at the hands)
	_player.global_position = ClimbMotion.pole_position(axis, radius, POLE_OFFSET, _pole_angle, _pole_y)
	face(-out, delta)
	if _pole_clip != &"":
		var ap := _player.body.anim_player
		if ap.current_animation != "moves/" + _pole_clip:
			ap.play("moves/" + _pole_clip, 0.15, 0.0)
		ap.speed_scale = 1.0
		var anim := ap.get_animation("moves/" + _pole_clip)
		if anim != null and absf(vertical) > 0.05:
			_pole_phase = fposmod(_pole_phase + vertical * delta * 1.2, anim.length * 2.0) # (back and forth through the clip: its loop would pop the body's height)
			ap.seek(_pole_phase if _pole_phase < anim.length else anim.length * 2.0 - _pole_phase, true)
	if Input.is_action_just_pressed(&"jump"):
		_end_pole(out * POLE_JUMP_OUT + Vector3.UP * POLE_JUMP_UP)
	elif Input.is_action_just_pressed(&"crouch") or _pole_y < bottom - 1.0:
		_end_pole(Vector3.ZERO)
	elif _pole_y > top - POLE_BODY_TOP + 0.3: # (past the top: it lets go and steps over it)
		_pole_y = top - POLE_BODY_TOP + 0.3
		if vertical > 0.3:
			_end_pole(-out * 2.0 + Vector3.UP * 3.0)


func _end_pole(velocity: Vector3) -> void:
	state = State.FREE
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
	if not slide_enabled or _cooldown > 0.0 or not _player.is_on_floor() or _player.body == null:
		return false
	if not (Input.is_action_just_pressed(&"crouch") and Input.is_action_pressed(&"sprint")):
		return false
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z)
	if flat.length() < SLIDE_MIN_SPEED:
		return false
	_slide_dir = flat.normalized()
	_slide_speed = flat.length()
	_slide_t = 0.0
	_player._crouched = true
	var clip := &"gvhmr_HY_SlideLow_s2" # (lying on the back, feet first: the picked variant; the first slide clip is the fallback)
	if _generated_ok and not _player.body.anim_player.has_animation("moves/" + clip):
		clip = &"gvhmr_HY_SlideFeet_s0"
	if _generated_ok and _player.body.anim_player.has_animation("moves/" + clip):
		_player.body.anim_player.play("moves/" + clip, 0.1, 1.4)
	state = State.SLIDE
	slides_made += 1
	return true


func _slide_step(delta: float) -> void:
	_slide_t += delta
	var k := clampf(_slide_t / SLIDE_TIME, 0.0, 1.0)
	var speed := ClimbMotion.slide_speed(_slide_speed, _slide_t, SLIDE_TIME)
	_player.velocity.x = _slide_dir.x * speed
	_player.velocity.z = _slide_dir.z * speed
	if not _player.is_on_floor():
		_player.velocity += _player.get_gravity() * delta
	_player.move_and_slide()
	_player._update_capsule(delta)
	face(_slide_dir, delta)
	var jump := Input.is_action_just_pressed(&"jump")
	var flat := Vector3(_player.velocity.x, 0.0, _player.velocity.z).length()
	if k >= 1.0 or flat < 0.6 or jump or not _player.is_on_floor() and _slide_t > 0.2:
		state = State.FREE
		_cooldown = 0.15
		_player._crouched = false
		if jump:
			_player.velocity.y = _player.jump_velocity
		if clips_ok:
			_clip = &""
			_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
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
	if not wall_run_enabled or _wr_cool > 0.0 or _cooldown > 0.0 or _player.is_on_floor() or _player.body == null:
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
	_wr_t += delta
	var jump := Input.is_action_just_pressed(&"jump")
	var found := ClimbProbe.find_run_wall(_player.get_world_3d(), _player.global_position, _wr_dir, _player.collision_mask, [_player.get_rid()])
	var ended := _wr_t >= WALLRUN_TIME or found.is_empty() or (found["ahead"] as float) < 0.4 or _wr_vy < -3.0 or not Input.is_action_pressed(&"sprint")
	var dist := WALLRUN_DISTANCE
	if not found.is_empty():
		_wr_normal = found["normal"]
		dist = found["distance"] # (kept at the body's distance from the wall: closer / further is eased to it)
	_wr_vy -= WALLRUN_SINK * delta
	_player.global_position += ClimbMotion.wall_run_step(_wr_dir, _wr_speed, _wr_vy, _wr_normal, dist, WALLRUN_DISTANCE, delta)
	face(_wr_dir, delta)
	if ended or jump:
		_end_wall_run(jump)


func _end_wall_run(kick: bool) -> void:
	state = State.FREE
	_cooldown = 0.2
	_wr_cool = 0.8
	if kick: # (off the wall, away from it and up)
		_player.velocity = _wr_dir * _wr_speed * 0.8 + _wr_normal * WALLRUN_KICK_OUT + Vector3.UP * WALLRUN_KICK_UP
	else:
		_player.velocity = _wr_dir * _wr_speed * 0.9 + Vector3.UP * minf(_wr_vy, 1.0)
	if clips_ok:
		_clip = &""
		_player.body.climb_exit_blend_until_msec = Time.get_ticks_msec() + 300
		_player.body._airborne = false


## The generated clips the climb plays (HY-Motion, task 109): the leaps. They are loaded into the player's animation library at setup, only these (the whole pack is off by default).
const GENERATED_CLIPS := ["HY_LeapUp_s0", "HY_LeapForward_s0", "HY_LeapSideRight_s0", "HY_LeapSideLeft_s0", "HY_VaultLow_s0", "HY_VaultWaist_s0", "HY_WallRun_s0", "HY_SlideFeet_s0", "HY_PoleUp_s0", "HY_FallCatch_s0", "HY_HardLand_s0", "HY_HangIdleA_s0", "HY_SlideLow_s2", "HY_RopeC_s0", "HY_SlipOneHand_s0", "HY_HangSwing_s0", "HY_HangTired_s0"]
var generated_clips_enabled := true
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
	_hop_from = {"point": _ledge["point"], "normal": _ledge["normal"], "top": _ledge["top"]}
	_hop_to = to
	_hop_dir = direction.normalized()
	_hop_t = 0.0
	var distance := (_hop_from["point"] as Vector3).distance_to(to["point"] as Vector3)
	_hop_len = (0.7 + 0.42 * clampf(distance, 0.4, 2.0)) * shuffle.rng.randf_range(0.88, 1.15) # (1.5 times what it was: a hop is a deliberate reach, not a flick)
	_hop_start = _player.global_position
	_hop_lead = &"right" if (direction.x > 0.2 or (absf(direction.x) <= 0.2 and shuffle.rng.randf() < 0.5)) else &"left"
	_hop_hand_lift_cache = {}
	if grip != null and grip_enabled:
		grip.call(&"spend", HOP_GRIP_COST)
	_hop_hint_k = HINT_REACH * smoothstep(0.0, 1.0, _hint_amount) # (the arm that was stretching carries on from where it was)
	_hop_hint_side = _hint_side
	_hint_amount = 0.0
	_hint_geom = {}
	state = State.HOP
	hops_made += 1
	feet.begin_glide((_hop_to["point"] as Vector3).dot((-(_hop_to["normal"] as Vector3)).cross(Vector3.UP).normalized())) # (the legs go with the body to the new hold: no jump into place when the hop ends)


## The ledge between two (the point, the wall's direction and the top, each by the share `e`).
func _lerp_ledge(a: Dictionary, b: Dictionary, e: float) -> Dictionary:
	var normal := ((a["normal"] as Vector3).slerp(b["normal"] as Vector3, e)).normalized()
	return {"point": (a["point"] as Vector3).lerp(b["point"] as Vector3, e), "normal": normal, "top": lerpf(a["top"] as float, b["top"] as float, e)}


## Where in the hop (0..1) a hand lets go of the edge it holds and takes the next: the leading hand first. Going up the hands reach in the middle, down they come last (the body drops first).
func _hop_window(side: StringName) -> Vector2:
	var lead := side == _hop_lead
	if _hop_dir.y > 0.35:
		return Vector2(0.28, 0.62) if lead else Vector2(0.45, 0.82)
	if _hop_dir.y < -0.35:
		return Vector2(0.5, 0.82) if lead else Vector2(0.62, 0.95)
	return Vector2(0.2, 0.55) if lead else Vector2(0.4, 0.8)


var _hop_hand_lift_cache := {}


func _hop_hand_lift(side: StringName) -> float:
	var w := _hop_window(side)
	var at := clampf((_hop_t - w.x) / (w.y - w.x), 0.0, 1.0)
	return HOP_HAND_LIFT * sin(PI * at) if at > 0.0 and at < 1.0 else 0.0


func _hop_step(delta: float) -> void:
	_time += delta
	_hop_t = minf(_hop_t + delta / _hop_len, 1.0)
	var p := _hop_t
	var e := smoothstep(0.0, 1.0, p)
	_ledge = _lerp_ledge(_hop_from, _hop_to, e)
	var right := (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
	var arc := 0.0 # (the body crouches and springs on the way up, drops and takes the weight on the way down, a little lift sideways)
	if _hop_dir.y > 0.35:
		arc = -HOP_DIP * sin(PI * clampf(p / 0.3, 0.0, 1.0)) + HOP_RISE * sin(PI * clampf((p - 0.35) / 0.55, 0.0, 1.0))
	elif _hop_dir.y < -0.35:
		arc = 0.04 * sin(PI * clampf(p / 0.4, 0.0, 1.0)) - HOP_DIP * sin(PI * clampf((p - 0.7) / 0.3, 0.0, 1.0))
	else:
		arc = 0.04 * sin(PI * p)
	var held := _hang_position() + Vector3.UP * arc
	_player.global_position = _hop_start.lerp(held, smoothstep(0.0, 0.18, p))
	face(-(_ledge["normal"] as Vector3), delta)
	feet.glide(e)
	feet.stance = move_toward(feet.stance, 1.0, STANCE_RATE * delta) # (the legs go from dangling to the climbing stance over the hop, and back at the hang rate after it)
	_look_aim = _aim_at((_hop_to["point"] as Vector3) + Vector3.UP * 0.05)
	_look_aim_on = true
	_look_dir = _hop_dir # (the head goes where the body goes: up, down, along the wall; it eases back as the hop lands)
	_look_amount = move_toward(_look_amount, 1.0 if p < 0.8 else 0.0, (LOOK_RISE if p < 0.8 else LOOK_BACK) * delta)
	_hang_motion(delta, 0.0, right, false)
	var hand_ledges := {}
	for side: StringName in [&"left", &"right"]:
		var w := _hop_window(side)
		var share := smoothstep(w.x, w.y, p)
		if side == _hop_hint_side:
			share = maxf(share, _hop_hint_k * (1.0 - smoothstep(0.0, 0.3, p)))
		hand_ledges[side] = _lerp_ledge(_hop_from, _hop_to, share)
	_place_hands(1.0, 1.0, 0.0, 0.0, hand_ledges)
	_animate_hang(delta)
	if _hop_t >= 1.0:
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
	state = State.FREE
	_clear_lean()
	_look_amount = 0.0
	_look_held = 0.0
	for key: String in _motion:
		_motion[key] = 0.0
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
	var normal: Vector3 = _ledge["normal"]
	var point: Vector3 = _ledge["point"]
	return Vector3(point.x, point.y - _hang_drop, point.z) + normal * _hang_back


## Standing on the top, just inside the edge.
func _top_position() -> Vector3:
	var normal: Vector3 = _ledge["normal"]
	var point: Vector3 = _ledge["point"]
	return Vector3(point.x, point.y, point.z) - normal * 0.45


## How far the hand is lifted off the ledge: a hop's arc in the hang; the pull-up starts from the lift the hand had and eases it out over 0.2 s.
func _hand_lift(side: StringName) -> float:
	if state == State.HOP:
		return _hop_hand_lift(side)
	if state == State.HANG:
		return shuffle.lift(side) + _regrip_lift(side) + (HINT_LIFT * smoothstep(0.0, 1.0, _hint_amount) if side == _hint_side else 0.0)
	return float(_lift_at_start.get(side, 0.0)) * (1.0 - smoothstep(0.0, 0.2, _time))


func _place_hands(weight: float, hook := 1.0, drop := 0.0, slide := 0.0, hand_ledges := {}) -> void:
	if hands == null:
		return
	var normal: Vector3 = _ledge["normal"]
	var right := (-normal).cross(Vector3.UP).normalized()
	var on_top := (_ledge["point"] as Vector3) - normal * HAND_BACK
	var base := on_top.dot(right)
	hands.targets = {}
	for side: StringName in [&"left", &"right"]:
		var own: Dictionary = hand_ledges.get(side, _ledge) # (a hop: each hand is between the edge it left and the one it is going to)
		var own_normal: Vector3 = own["normal"]
		var own_right := (-own_normal).cross(Vector3.UP).normalized()
		var own_top := (own["point"] as Vector3) - own_normal * HAND_BACK
		var lateral := shuffle.along(side) - base + (_regrip_shift(side) if state == State.HANG else 0.0) # (how far along the ledge from the body the hand holds)
		if hand_ledges.has(side):
			lateral = -shuffle.home if side == &"left" else shuffle.home
		if state == State.MANTLE and not _stand_grab: # (a pull-up starts with the hands wherever the shimmy left them: they come to either side of the body in its first half second, where the arms reach)
			lateral = lerpf(lateral, (-shuffle.home if side == &"left" else shuffle.home), smoothstep(0.0, 0.5, _time))
		var flat_wrist := (own_top if hand_ledges.has(side) else on_top) + (own_right if hand_ledges.has(side) else right) * lateral + Vector3.UP * PlayerHandHoldIKModifier.PALM_SKIN # (palm down on the top: the wrist bone is a palm's thickness above the surface)
		var hooked_wrist := flat_wrist + own_normal * (HAND_BACK + PlayerHandHoldIKModifier.PALM_SKIN + HOOK_GAP) + Vector3.UP * (HOOK_KNUCKLE_UP - PlayerHandHoldIKModifier.PALM_SKIN - hands.palm_length()) # (hooked: the palm against the face, the knuckles at the lip, the wrist a palm's length under it)
		hands.targets[side] = flat_wrist.lerp(hooked_wrist, hook) + Vector3.UP * _hand_lift(side) # (a hop frozen half-way when the pull-up began held the hand 7 cm above the platform the whole way up: the lift is for the hang, where the hops are advanced; the pull-up eases it out)
		_hold_targets[side] = hands.targets[side] # (where the ledge holds the hand: the reach and the lean are worked out against this, not the dropped target)
		if slide > 0.0 and hands.shoulders.has(side): # (the arms fall short of the hold: the palm slides on the platform toward the body, flat on the floor, to where it can be reached)
			var shoulder: Vector3 = hands.shoulders[side]
			var along := (shoulder - (hands.targets[side] as Vector3)).dot(-normal) # (how far the shoulder is past the hand toward the roof; negative: it is still out over the edge)
			var floor_hand: Vector3 = (hands.targets[side] as Vector3) - normal * clampf(along, 0.0, SLIDE_MAX) * slide
			hands.targets[side] = floor_hand
		_hold_targets[side] = hands.targets[side] if slide <= 0.0 else _hold_targets[side]
		if drop > 0.0 and hands.shoulders.has(side): # (the arms cannot reach the floor any more, the body is standing up over it: the hands go down to the body's sides, hanging from the shoulders)
			var down: Vector3 = (hands.shoulders[side] as Vector3) + Vector3.DOWN * hands.arm_reach() * SIDE_REACH + right * (-1.0 if side == &"left" else 1.0) * SIDE_OUT
			hands.targets[side] = (hands.targets[side] as Vector3).lerp(down, smoothstep(0.0, 1.0, drop))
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
	if state == State.HANG or state == State.MANTLE or state == State.HOP: # (a hang puts the toes on the wall face: knees bent out, one foot higher, so the legs do not dangle straight, the body has a stance and no limb is in the wall; the pull-up keeps the feet on the face until they come up to the top)
		var base_y := _player.global_position.y
		var wall_point := _ledge["point"] as Vector3
		var in_hang := state == State.HANG or state == State.HOP
		for side: StringName in [&"left", &"right"]:
			var lateral := (-0.17 if side == &"left" else 0.17)
			var hang_lift := feet.height(side) # (the raised foot is the one on the side the body goes)
			var lift := hang_lift if in_hang else lerpf(0.14, hang_lift, _hang_mix)
			var stepped := feet.along(side) - wall_point.dot(right) # (the feet stand on the wall: they are not carried with the body, they step, re-seat and sway; the pull-up keeps them where they were)
			var sway := feet.sway(side, _time, 1.0 if shuffle.phase() == ClimbHandShuffle.READY else 2.5) if in_hang else Vector3.ZERO # (the legs swing more while the body works; hanging still they swing like weights)
			var feet_y := base_y - _shimmy_lift # (the feet stay put as the body rises for the shimmy: the knees bend)
			hands.foot_targets[side] = Vector3(wall_point.x, feet_y + lift + sway.x, wall_point.z) + right * (stepped + sway.z) + normal * (HANG_FOOT_OUT + feet.out(side) + sway.y)
		hands.knee_way = (-normal * 0.3 + Vector3.UP * 0.3).normalized()
		for side: StringName in [&"left", &"right"]: # (the knee bends the way the toes point: toward the wall, so out to the side and up to keep it clear of it; the old pole put the knees out from the wall, backwards)
			var knee := feet.knee(side, _time) # (the knees drift, not parallel)
			hands.knee_ways[side] = (right * (-1.0 if side == &"left" else 1.0) * KNEE_SIDE * knee.x - normal * KNEE_INTO * (1.0 + 2.0 * (1.0 - feet.stance)) + Vector3.UP * knee.y).normalized()
		if in_hang:
			hands.foot_weight = HANG_FOOT_WEIGHT * smoothstep(0.0, 0.3, _time + _foot_head)
		elif _stand_grab: # (the reach: the toes come to the wall as the body springs up it)
			hands.foot_weight = HANG_FOOT_WEIGHT * _hang_mix
		else: # (pulling up: the feet stay on the wall face until the ankle reaches the top edge)
			var ankle_y := base_y + 0.14
			hands.foot_weight = HANG_FOOT_WEIGHT * (1.0 - smoothstep(wall_point.y - 0.35, wall_point.y + 0.05, ankle_y))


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
	_wall.update(delta, input)
	_down_time = _down_time + delta if input.y > 0.5 and _wall.pick_blocked(input) else 0.0
	if _down_time > 0.6: # nothing lower to hold: let go
		_finish(_wall.normal * 1.0)
		return
	animate(delta)


## Switches to the hang clips: the wrists sit WRIST_HANG above the capsule, the body HANG_BACK
## out from the wall face.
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
	_lean_asked = 0.0
	_slide_asked = 0.0
	_drop_asked = 0.0
	if hands != null:
		hands.lean = 0.0
		hands.hips_drop = 0.0
		hands.hinge = false


## Starts the pull-up clip (or, `reverse`, its lowering into a hang).
func _begin_clip(reverse: bool) -> void:
	_lift_at_start = {&"left": shuffle.lift(&"left"), &"right": shuffle.lift(&"right")} if not reverse else {}
	_reverse = reverse
	_mantle_pull = 0.0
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
	var dt := _last_delta
	if hands.weight < 0.3 or hands.targets.is_empty():
		_mantle_pull = move_toward(_mantle_pull, 0.0, PULL_RELAX * dt)
		_lean_asked = move_toward(_lean_asked, 0.0, LEAN_DOWN_RATE * dt)
		_drop_asked = move_toward(_drop_asked, 0.0, DROP_BACK_RATE * dt)
		_slide_asked = move_toward(_slide_asked, 0.0, SLIDE_BACK_RATE * dt)
		return
	var reach := hands.arm_reach() * 0.97
	var worst := -1.0 # (how far along the wall's normal the body has to go to reach, the most of the two hands)
	var most_excess := -1.0
	var vertical := -1.0 # (how far the shoulders are above what the arms reach from the floor, straight down)
	var shortfall := -1.0 # (how far the arms are from reaching their holds with a little slack, the most of the two)
	for side: StringName in [&"left", &"right"]:
		if not hands.shoulders.has(side) or not hands.targets.has(side):
			continue
		var gap: Vector3 = (_hold_targets.get(side, hands.targets[side]) as Vector3) - (hands.shoulders[side] as Vector3)
		var flat := Vector3(gap.x, 0.0, gap.z)
		var excess := gap.length() - reach
		most_excess = maxf(most_excess, excess)
		shortfall = maxf(shortfall, gap.length() - reach * LEAN_SLACK)
		vertical = maxf(vertical, ((hands.shoulders[side] as Vector3).y - ((_ledge["point"] as Vector3).y + PlayerHandHoldIKModifier.PALM_SKIN)) - reach * SIDE_FLOOR_REACH)
		if excess > 0.0 and flat.length() > 0.01:
			worst = maxf(worst, excess * gap.length() / flat.length() * flat.dot(-normal) / flat.length())
	if worst > 0.002:
		_mantle_pull = minf(_mantle_pull + minf(worst * PULL_FOLLOW, PULL_RATE * dt), PULL_MAX)
	elif most_excess < -PULL_SLACK:
		_mantle_pull = move_toward(_mantle_pull, 0.0, PULL_RELAX * dt)
	if shortfall > LEAN_DEAD:
		_lean_asked = minf(_lean_asked + LEAN_GAIN * shortfall * dt, LEAN_MAX)
	elif shortfall < -LEAN_SLACK_BAND:
		_lean_asked = move_toward(_lean_asked, 0.0, LEAN_DOWN_RATE * dt)
	if shortfall > SLIDE_FROM:
		_slide_asked = minf(_slide_asked + SLIDE_GAIN * (shortfall - SLIDE_FROM) * dt, 1.0)
	elif shortfall < -LEAN_SLACK_BAND:
		_slide_asked = move_toward(_slide_asked, 0.0, SLIDE_BACK_RATE * dt)
	if vertical > DROP_DEAD:
		_drop_asked = move_toward(_drop_asked, clampf(vertical / DROP_SPAN, 0.0, 1.0), DROP_RATE * dt)
	elif vertical < -DROP_SLACK_BAND:
		_drop_asked = move_toward(_drop_asked, 0.0, DROP_BACK_RATE * dt)


func _mantle_clip(delta: float) -> void:
	_time += delta
	_last_delta = delta
	feet.stance = move_toward(feet.stance, 1.0, STANCE_RATE * delta) # (the pull-up and the lowering have the feet on the wall)
	_look_aim_on = false
	var along := clampf(_time * UP_SPEED / ClimbClips.length(ClimbClips.UP), 0.0, 1.0)
	_look_dir = Vector2(0.0, -1.0 if _reverse else 1.0) # (the head goes where the body goes: up in the pull-up, down in the lowering, and eases back near the end)
	var heading := along < 0.8
	_look_amount = move_toward(_look_amount, 1.0 if heading else 0.0, (LOOK_RISE if heading else LOOK_BACK) * delta)
	_hang_motion(delta, 0.0, (-(_ledge["normal"] as Vector3)).cross(Vector3.UP).normalized(), false) # (the hang's sway eases out as the pull-up starts)
	_shimmy_lift = move_toward(_shimmy_lift, 0.0, delta * 0.5) # (the feet stay where they were as the body comes down from the shimmy's height)
	var length := ClimbClips.length(ClimbClips.UP)
	var clip_time := _time * UP_SPEED
	var at := clampf(length - clip_time if _reverse else clip_time, 0.0, length)
	var normal: Vector3 = _ledge["normal"]
	var off := ClimbClips.path(ClimbClips.UP, at)
	var held := _origin + Basis(Vector3.UP, atan2(normal.x, normal.z)) * off
	held += normal * MANTLE_BULGE * sin(PI * at / length) # (the legs swing against the wall in the clip: the body goes a little out from it between the hang and the top)
	var pos := _from.lerp(held, smoothstep(0.0, 0.25, _time))
	if not _reverse:
		_update_pull(normal)
	pos -= normal * _mantle_pull
	_player.global_position = pos.lerp(_top_position(), smoothstep(length - 0.35, length - 0.05, at))
	face(-normal, delta)
	var progress := clip_time / length
	_hang_mix = smoothstep(0.55, 0.95, progress) if _reverse else 1.0 - smoothstep(0.0, 0.3, _time)
	hands.hinge = true
	hands.lean_direction = -normal
	var upright := 1.0 - smoothstep(LEAN_OUT_FROM, LEAN_OUT_TO, at / length)
	# the lean hinges about the hips and the chest goes down toward their height: only as far as keeps the shoulders above the ledge top (cos(angle) = (top + clearance - hips) / chest at most;
	# worked from the body's height, not the leaned shoulders: no feedback)
	var hips_y := _player.global_position.y + LEAN_HIPS_HEIGHT
	var chest := maxf(hands.shoulder_height() - LEAN_HIPS_HEIGHT, 0.2)
	var room := ((_ledge["point"] as Vector3).y + LEAN_CLEARANCE - hips_y) / chest
	var allowed := acos(clampf(room, -1.0, 1.0)) if room < 1.0 else 0.0
	hands.lean = 0.0 if _reverse else minf(_lean_asked * upright, allowed) # (the lowering does not lean: the chest over a ledge it is lowering itself over took the wrists into the wall)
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

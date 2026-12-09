class_name PlayerItemHands
extends Node
## The right hand and the items: reaching for a pickup, carrying it, throwing it, eating / using it.
##
## The hand is placed by two-bone arm IK (PlayerHandHoldIKModifier, its own instance) over whatever the body animation does (the bend-down of `unarmed_pickup`, the idle):
## REACH   the wrist travels from where it is to the item (ease-in-out), the grip closes at the end (the item goes into the hand: inventory + the held model),
## RETURN  the arm lets go of the IK and settles back to the carry pose,
## WINDUP / SWING / FOLLOW  a throw: the hand goes back beside the head, whips forward and the item leaves at the release,
## EAT     the hand brings the item to the mouth, then it is used (healing) and consumed.
## Everything is measured from the eye (the first-person camera node, which sits at the head even when the third-person camera is the current one), so the same motion reads in both views.

signal grabbed(item: Item)
signal thrown(body: RigidBody3D)
signal used(item: Item)
signal struck(item: Item)
signal finished

enum Mode { IDLE, REACH, RETURN, WINDUP, SWING, FOLLOW, EAT, STRIKE, STOW, CLIP_THROW, CLIP_SWING, CLIP_EAT }

const HAND_WARM_UP_DELAY := 2.0 ## s after the player spawns: the hand IK is made then (`_warm_up_hand`)
const REACH_TIME := 0.5
const GRAB_PAUSE := 0.1
const RETURN_TIME := 0.45
const GRIP_HOLD := 0.3 ## s the hand stays where it took the item while the fingers close on it, before the return lifts it (a pickup, not the returns that follow a clip)
const WINDUP_TIME := 0.3
const SWING_TIME := 0.14
const FOLLOW_TIME := 0.3
const EAT_TIME := 1.1
const STRIKE_BACK := 0.22
const STRIKE_HIT := 0.12
const STRIKE_RECOVER := 0.32
const ELBOW_SIDE := 0.15 ## m the elbow of a reaching arm is out to the side of the shoulder, to line the hand up with the forearm
const TURN_COMFORT_DEG := 20.0 ## degrees the wrist may bend sideways before the body turns instead
const TURN_MAX_DEG := 50.0 ## degrees the torso turns at most for a reach
const TURN_RATE := 2.0 ## rad/s the torso turns back once the hand lets go of the reach
const WRIST_BACK := 0.075 ## m from the wrist to the middle of the palm: the wrist stops this short of what the hand takes
const THROW_SPEED := 9.5 ## m/s
const THROWN_DAMAGE_SHARE := 1.5 ## of the item's melee damage at the throw speed (a thrown stone hurts more than the same stone in the fist at arm's length does not: it has the whole arm and the release behind it)
const THROW_LIFT := 2.2 ## m/s upwards on top of the aim
const LEAN_MAX_FIRST_PERSON_DEG := 28.0 ## the most the spine bends for a table-high reach, in every view (the camera rides the head: a deep bend puts it into the chest and the hair; in the third-person view the head went into the table's face)
const LOW_PICKUP_BELOW := 0.45 ## m above the feet: a pickup lower than this is taken in a squat
const APPROACH_STOP_LEAD := 0.38 ## s: the body goes on for about this long (at its speed) after the walk input is let go
const STAND_SHOULDER_SHIFT := 0.17 ## m the player stands to the left of the bar's middle, so that the right shoulder is in line with it
const STAND_EXTRA_TIME := 2.0 ## s more than a plain approach: walking round to the side of a bar takes longer
const STAND_TOLERANCE := 0.12 ## m: standing this near the stand point is standing there
const STAND_YAW_TOLERANCE_DEG := 20.0
const APPROACH_STOP := 0.4 ## m (flat): the player walks up to a pickup until it is this close, then reaches
const APPROACH_SPEED_PAD := 0.6 ## m: the reach clock starts when the pickup is this close or nearer
const APPROACH_TIMEOUT := 2.5 ## s: a pickup that cannot be walked up to (a table in the way) is reached from where the player stands after this long
const LOW_PICKUP_SLOWDOWN := 1.8
const SQUAT_DROP := 0.45 ## m the hips go down in the squat (the feet stay planted, the legs bend)
const LEAN_MAX_SQUAT_DEG := 75.0
const THROW_ACTION := &"throw_item"
const USE_ACTION := &"use_item"
const THROW_CLIP := &"OverhandThrow" ## the Universal Animation Library 2's authored throw: the body plays it, the item leaves the hand at its contact point
const SWING_CLIP := &"Melee_Hook" ## ... and its authored one-handed swing
const EAT_CLIP := &"Consume" ## the Universal Animation Library 2's authored eat / drink: the hand goes to the mouth, the item is used at its contact point
const PICKUP_CLIP := &"PickUp_Table" ## the library's authored pickup from a table: the body plays it under the reach (the hand is still placed by the IK on the item)
const PICKUP_CLIP_SPEED := 0.8
const PICKUP_CLIP_ENABLED := false ## off: the authored clip moves BOTH arms, a one-handed pickup must move only the right one (the IK reach, the lean from the hips and the left arm in the idle pose)
const EAT_CLIP_ENABLED := false ## off: the library's `Consume` raises the LEFT hand to the mouth and swings the right arm back, the item in the right hand went behind the back (seen in the item lab frames)
const EAT_CLIP_CONTACT := 0.5
const PREWARM_FRAME := 20
const CLIP_RETURN_SLOWDOWN := 1.0
const CLIP_HANDOVER := 0.25 ## s: the IK carry pose of the arm fades out over this at the start of an authored clip
const EAT_ELBOW_OUT := 0.4 ## how far the elbow points sideways (vs down) while the hand is at the mouth
const BLEND_RATE := 3.5 ## 1/s: how fast the palm roll and the elbow pose blend in and out (about a third of a second)
const REACH_HOVER := 0.2 ## m the reaching hand is above its goal on the way, coming down onto it
const LOW_HOVER_SHARE := 0.0 ## the share of the hover a floor pickup has: the hand is already close to the body in the squat
const REACH_RESIDUAL := 0.010 ## m the reaching wrist stops above the exact grasp pose, so that the open hand does not touch the item on arrival (the hold brings it down)
const ROUND_REACH_RESIDUAL := 0.022 ## the same for a round item (a ball, a stone): its world model is not turned the way the held one is, so the palm needs more room on arrival
const REACH_HOVER_FROM := 0.75 ## the part of the reach after which the hand starts coming down
const LOW_PICKUP_CLEARANCE := 0.004 ## the same for an item on the floor: the hand is already close to the body in the squat
const PICKUP_CLEARANCE := 0.025 ## m the palm stops above the item it reaches for (its skin included): the hand lies on the item, not in it
const PALM_ROLL := 0.9 ## how far the carrying hand turns its palm to where the carried item wants it (1 = all the way)
const PALM_TILT := 0.5 ## rad (about 29 degrees): a ball on the palm is held with the fingers lifted, so they come up its far side
const STOW_ACTION := &"stow_item"
const STOW_TIME := 0.5

var player: Player
var mode := Mode.IDLE
var carried: Item
var modifier: PlayerHandHoldIKModifier
var wrist_error := 0.0 ## m between the wrist and its target at the grab (for the labs)
var reach_errors: Array[float] = []

var _t := 0.0
var _pickup: ItemPickup
var _from := Vector3.ZERO ## the wrist (world) where the motion began
var _roll_blend := 0.0
var _torso_turn := 0.0 ## rad: the torso's turn toward the item (a reach for one that lies off the arm's line)
var _elbow_blend := 0.0
var _elbow_base := 0.9
var _frame_delta := 0.016
var _age := 0
var _return_scale := 1.0 ## the return after an authored clip is this many times slower (the hand is far from the carry pose, a longer way round the body)
var _weight_at_begin := 0.0 ## the IK weight the motion began with: the weight does not fall below a share of it that fades out over the first 0.3 s (no snap to the idle arm)
var _grabbed := false
var _released := false
var _arm_idx := -1
var _crouched_by_hands := false
var _low_pickup := false
var _approaching := false
var _stand_wanted := false ## the approach goes to `_stand_point` and faces `_stand_yaw` (a bar to be taken across the forearm)
var _stand_point := Vector3.ZERO
var _stand_yaw := 0.0
var _approach_time := 0.0
var _clip_name := &""
var _feet: Dictionary = {} ## side -> the planted foot (world) while squatting
var _carry_weight := 0.0 ## how much of the carry pose (the hand in front of the chest holding the item) is on while nothing else is going on


func _ready() -> void:
	_warm_up_hand.call_deferred()


## The hand's IK is made a couple of seconds after the player spawns, not at the first grab: building it (the metacarpal bones, the hand's skin) takes a third of a second, which is a stutter when it happens
## in play and nothing at load.
func _warm_up_hand() -> void:
	await get_tree().create_timer(HAND_WARM_UP_DELAY).timeout
	if is_inside_tree() and not is_busy():
		_ready_skeleton()


func setup(p_player: Player) -> PlayerItemHands:
	player = p_player
	name = &"ItemHands"
	_ensure_actions()
	return self


static func _ensure_actions() -> void:
	for pair: Array in [[THROW_ACTION, KEY_G], [USE_ACTION, KEY_V], [STOW_ACTION, KEY_H]]:
		var action: StringName = pair[0]
		if not InputMap.has_action(action):
			InputMap.add_action(action)
			var key := InputEventKey.new()
			key.physical_keycode = pair[1]
			InputMap.action_add_event(action, key)


## The pickup sequence by hand (the labs' frame slider): while `scrub_active` the time along reach + grab + return is `scrub_time` (s), not the clock: the hand goes to where the pickup has it at that time.
var _grasp: Dictionary = {} ## where the wrist and the hand's direction must be for the item to lie where the hand holds it: {wrist, aim, palm} in the world, from `_grasp_pose()`
var _from_wrist := Vector3.ZERO
var _grasp_end := 0.0 ## which end of a bar the hand takes (1 or -1 along its axis), chosen at the start of the reach
var _reach_open := 0.0
var _return_from_reach := false
var scrub_active := false
var scrub_time := 0.0


## Seconds the reach (to the grab) and the return take, the pickup's whole sequence being their sum.
func pick_reach_duration() -> float:
	return (REACH_TIME + GRAB_PAUSE) * _slow()


func pick_total_duration() -> float:
	return pick_reach_duration() + (GRIP_HOLD + RETURN_TIME) * _slow()


## Where the pickup is on its timeline in seconds (reach, then return), or -1 when it is not running.
func pick_time() -> float:
	if mode == Mode.REACH:
		return _t
	if mode == Mode.RETURN and _return_from_reach:
		return pick_reach_duration() + _t
	return -1.0


func _scrub_step() -> void:
	if _approaching: # (the frame slider shows the reach where the player stands: no walk to a stand point)
		_approaching = false
		_stand_wanted = false
		player.movement_input_override = null
	var reach_total := pick_reach_duration()
	if mode == Mode.REACH:
		_t = minf(scrub_time, reach_total)
		_reach(0.0) # (at the end of the reach this takes the item and starts the return)
	elif mode == Mode.RETURN:
		_t = clampf(scrub_time - reach_total, 0.0, (GRIP_HOLD + RETURN_TIME) * _slow() - 0.0001)
		_return()


func is_busy() -> bool:	return mode != Mode.IDLE


## Starts taking `pickup`: the hand reaches for it, then it is in the hand. False when the hands are busy.
func pick_up(pickup: ItemPickup) -> bool:
	if is_busy() or pickup == null or pickup.item == null or not _ready_skeleton():
		return false
	if carried != null: # (one hand, one item: what is carried goes away - it stays in the inventory - before the hand goes for the next)
		carried = null
		player.carry_item(null)
		_carry_weight = 0.0
	_pickup = pickup
	_low_pickup = _pickup_point().y < player.global_position.y + LOW_PICKUP_BELOW
	_begin(Mode.REACH)
	_plan_stand()
	_approaching = _flat_distance_to_pickup() > APPROACH_STOP or _stand_wanted
	_approach_time = 0.0
	if not _approaching:
		_start_pickup_clip()
	return true


## Throws what is carried (one of it).
func throw_carried() -> bool:
	if is_busy() or carried == null or not _ready_skeleton():
		return false
	if _play_clip(THROW_CLIP, 1.25, 0.55, Mode.CLIP_THROW):
		return true
	_begin(Mode.WINDUP) # (no clip: the IK throw)
	return true


## Whether a blow with what is carried (a stone, a hand-held item that does damage; the staff-like weapons have the sword swing) can start.
func can_swing() -> bool:
	return not is_busy() and carried != null and (carried.held_fit == 0 or carried.held_fit == 3 or _first_person()) and carried.melee_damage > 0.0 and _ready_skeleton() # (an item in the hand's palm fit, a bar, a sword, swings with the clip as one held by hand)


## A blow with the carried item: the hand goes up and back, whips down and forward, the hit lands at the end of the whip.
func swing_carried() -> bool:
	if not can_swing():
		return false
	if (carried.held_fit == 0 or (carried.held_fit == 3 and not _first_person())) and _play_clip(SWING_CLIP, 1.3, 0.45, Mode.CLIP_SWING):
		return true
	_begin(Mode.STRIKE) # (no clip, or a staff-like item in first person: the IK swing)
	return true


## Plays an authored clip of the animation packs on the body (retargeted at the first use); `contact` is the point of the clip (0..1) where the item leaves the hand / the blow lands.
func _play_clip(clip: StringName, speed: float, contact: float, p_mode: Mode) -> bool:
	if not player.body.ensure_clip(clip):
		return false
	for arg in OS.get_cmdline_user_args(): # (labs: `--clip-speed=0.15` plays the authored clips slowly, to tell a fast move from a jump in the clip's data)
		if arg.begins_with("--clip-speed="):
			speed = float(arg.substr(13))
	if not player.body.play_action_animation(clip, speed, 0.1, contact):
		return false
	_begin(p_mode)
	_clip_name = StringName("moves/" + String(clip))
	if not player.body.action_contact.is_connected(_on_clip_contact):
		player.body.action_contact.connect(_on_clip_contact)
		player.body.action_finished.connect(_on_clip_finished)
	return true


func _on_clip_contact(animation_name: StringName) -> void:
	if animation_name != _clip_name or _released:
		return
	_released = true
	if mode == Mode.CLIP_THROW:
		_release_thrown(_stand_eye() + _aim_basis() * Vector3(0.18, -0.12, -0.45)) # (the item leaves in front of the body along the aim: at the clip's contact point the hand is still at the shoulder)
	elif mode == Mode.CLIP_SWING:
		_land_blow()
	elif mode == Mode.CLIP_EAT:
		_consume_carried()


func _on_clip_finished(animation_name: StringName) -> void:
	if animation_name == _clip_name and (mode == Mode.CLIP_THROW or mode == Mode.CLIP_SWING or mode == Mode.CLIP_EAT):
		_begin(Mode.RETURN)
		_return_scale = CLIP_RETURN_SLOWDOWN # (the IK arm is where the clip left the hand: it glides to the carry pose, or lets go while following the animation when nothing is carried)


## Puts what is carried away (it stays in the inventory): the hand takes it down to the hip, the item goes out of the hand there and the arm settles.
func stow_carried() -> bool:
	if is_busy() or carried == null or not _ready_skeleton():
		return false
	_begin(Mode.STOW)
	return true


## Eats / uses what is carried (heals by the item's heal_amount).
func use_carried() -> bool:
	if is_busy() or carried == null or carried.heal_amount <= 0 or not _ready_skeleton():
		return false
	if EAT_CLIP_ENABLED and _play_clip(EAT_CLIP, 1.0, EAT_CLIP_CONTACT, Mode.CLIP_EAT):
		return true
	_begin(Mode.EAT) # (the right hand brings it to the mouth: the authored clip is a left-handed eat that swings the right arm back)
	return true


## The fingers close round what is carried (a ball, a handle, a shaft) from the moment it is taken until it leaves the hand; the grip's geometry is the item's model as it is drawn in the hand.
func _update_grip() -> void:
	if modifier == null or not is_instance_valid(modifier):
		return
	var item := carried
	var target := 0.0
	if item != null and item.has_finger_grip() and mode != Mode.REACH:
		var model: Node3D = player.body._equipped_model
		if model != null and is_instance_valid(model):
			modifier.grip_radius = item.grip_thickness()
			modifier.item_closure = item.grip_closure
			modifier.set_item_shape(item.id, model, item.grip_hull_inside) # (the item's real surface for the fingers to close on)
			modifier.grip_local = model.transform * item.grip_point()
			modifier.grip_axis_local = model.basis.orthonormalized() * item.grip_axis_dir() if item.grip_axis_dir() != Vector3.ZERO else Vector3.ZERO
			modifier.grip_half_length = item.grip_half_len()
			target = (smoothstep(0.0, 1.0, _t / (GRIP_HOLD * _slow())) if _return_from_reach else smoothstep(0.0, 0.8, _t / (RETURN_TIME * _slow()))) if mode == Mode.RETURN else 1.0 # (the fingers close over the first part of the return: the grab is seen)
	modifier.grip_weight = target
	modifier.relax_weight = 1.0 if item == null or item.has_finger_grip() else 0.0 # (nothing in the hand, or an item the fingers will close on: the hand hangs relaxed until the grip takes over)


## The way the palm faces during a pickup: down onto the item while the hand reaches, then it turns to the way the item is carried over the return (about the player's forward axis when it has to turn all the way).
func _pickup_palm_facing() -> Vector3:
	var wanted := _palm_facing()
	if mode == Mode.REACH:
		return Vector3.DOWN
	if mode == Mode.RETURN and _return_from_reach:
		var axis := Vector3.DOWN.cross(wanted)
		if axis.length() < 0.001:
			axis = -player.global_basis.z
		return Vector3.DOWN.rotated(axis.normalized(), Vector3.DOWN.angle_to(wanted) * smoothstep(0.0, RETURN_TIME * _slow(), _lift_time()))
	return wanted


## The way the carrying palm faces: up under a ball, to the body round a handle or a stick.
func _palm_facing() -> Vector3:
	if carried != null and carried.carry_pose != 0:
		return -player.global_basis.x
	return Vector3.UP


func _begin(p_mode: Mode) -> void:
	if p_mode == Mode.REACH and _low_pickup:
		_capture_feet()
	mode = p_mode
	_return_scale = 1.0
	_t = 0.0
	_grabbed = false
	_released = false
	_from = _palm_point_world()
	_from_wrist = _wrist_world()
	if p_mode == Mode.REACH:
		_grasp = {}
		_grasp_end = 0.0
	_weight_at_begin = modifier.weight # (kept: the IK weight is not dropped for a frame at a change of motion, that showed the idle arm for one frame)
	if p_mode == Mode.CLIP_THROW or p_mode == Mode.CLIP_SWING or p_mode == Mode.CLIP_EAT: # (the clip is the whole motion: no leftover squat of the carry pose on top of it; the carry pose of the arm fades out, see `_physics_process`)
		modifier.hips_drop = 0.0
		modifier.foot_weight = 0.0


func _physics_process(delta: float) -> void:
	if player == null or player.body == null:
		return
	_frame_delta = delta
	_age += 1
	if _age == PREWARM_FRAME: # (the authored clips are retargeted a few frames after the player spawns: adding an animation to the library resets the pose for one frame, which showed as a 1 m pop in the first frame of a swing, or at a pickup)
		for clip in [THROW_CLIP, SWING_CLIP]:
			player.body.ensure_clip(clip)
	_update_grip()
	if scrub_active and (mode == Mode.REACH or mode == Mode.RETURN):
		_scrub_step()
		return
	if mode == Mode.IDLE:
		if Input.is_action_just_pressed(THROW_ACTION):
			throw_carried()
		elif Input.is_action_just_pressed(USE_ACTION):
			use_carried()
		elif Input.is_action_just_pressed(STOW_ACTION):
			stow_carried()
		elif modifier != null and is_instance_valid(modifier):
			_carry_weight = move_toward(_carry_weight, _carry_goal_weight(), delta * 3.0)
			if _carry_weight > 0.001:
				_aim_hand(_carry_point(), _carry_weight)
			else:
				modifier.weight = 0.0
				modifier.lean = 0.0
		return
	_t += delta
	if (mode == Mode.CLIP_THROW or mode == Mode.CLIP_SWING or mode == Mode.CLIP_EAT) and _t > 3.0:
		_end() # (the clip never finished: do not keep the hands busy)
		return
	if mode == Mode.CLIP_THROW or mode == Mode.CLIP_SWING or mode == Mode.CLIP_EAT: # (the IK arm goes from the carry pose to where the clip has the hand over CLIP_HANDOVER and then follows the clip's hand and elbow: it never lets go in the middle (the IK weight blends the hand's target, not the elbow: letting go popped the elbow by 0.3 m); at the clip's end it hands over to the carry pose through RETURN)
		var handover := smoothstep(0.0, CLIP_HANDOVER, _t)
		_aim_hand(_from.lerp(_animation_palm_point(), handover), 1.0)
		var clip_elbow := _animation_elbow_direction()
		if clip_elbow != Vector3.ZERO:
			modifier.elbow_out = lerpf(modifier.elbow_out, 0.0, handover)
			modifier.elbow_pull = modifier.elbow_pull.lerp(clip_elbow * 6.0, handover)
	match mode:
		Mode.REACH:
			_reach(delta)
		Mode.RETURN:
			_return()
		Mode.WINDUP, Mode.SWING, Mode.FOLLOW:
			_throw()
		Mode.EAT:
			_eat()
		Mode.STRIKE:
			_strike()
		Mode.STOW:
			_stow()


# ---------------------------------------------------------------- the motions

func _capture_feet() -> void:
	_feet = {}
	for side: StringName in [&"left", &"right"]:
		var foot := player.skeleton.find_bone(player.body.resolve_bone_name(&"LeftFoot" if side == &"left" else &"RightFoot"))
		if foot >= 0:
			_feet[side] = player.skeleton.global_transform * player.skeleton.get_bone_global_pose(foot).origin


## The authored table pickup plays on the body under the reach of a table-high item (a floor item is a squat: no clip for it): the hand is still placed by the IK, the body's bend and shoulders are the clip's.
func _start_pickup_clip() -> void:
	if not PICKUP_CLIP_ENABLED or _low_pickup or not player.body.ensure_clip(PICKUP_CLIP):
		return
	player.body.play_action_animation(PICKUP_CLIP, PICKUP_CLIP_SPEED, 0.12)


## Where to stand for a bar-like item (third person): the bar lies across the arm, so the forearm and the fingers are along one line and the wrist does not bend sideways to it. The player walks to a point
## 0.4 m from the bar on the side they are already on, the bar across their front and in line with the right shoulder, and faces along the line from there to the bar. Only when that is not where they are.
func _plan_stand() -> void:
	_stand_wanted = false
	var item := _pickup.item
	if _first_person() or item == null or not item.has_finger_grip() or item.grip_axis_dir() == Vector3.ZERO or not (item.held_fit == 0 or item.held_fit == 3):
		return
	var model := pickup_model(_pickup)
	if model == null:
		return
	var axis := model.global_basis * item.grip_axis_dir()
	axis.y = 0.0
	if axis.length() < 0.2: # (a bar standing up: no side to take it from)
		return
	var along := axis.normalized()
	var across := along.cross(Vector3.UP).normalized() # (horizontal, across the bar: the way the fingers point)
	var at := model.global_transform * item.grip_point()
	var from_item := Vector3(player.global_position.x - at.x, 0.0, player.global_position.z - at.z)
	if from_item.dot(across) > 0.0: # (the side the player is on: the fingers point from there to the bar)
		across = -across
	var right := across.cross(Vector3.UP)
	_stand_point = Vector3(at.x, player.global_position.y, at.z) - across * APPROACH_STOP - right * STAND_SHOULDER_SHIFT
	_stand_yaw = atan2(-across.x, -across.z)
	var here := Vector3(_stand_point.x - player.global_position.x, 0.0, _stand_point.z - player.global_position.z)
	_stand_wanted = here.length() > STAND_TOLERANCE or absf(angle_difference(player.rotation.y, _stand_yaw)) > deg_to_rad(STAND_YAW_TOLERANCE_DEG)


func _flat_distance_to_pickup() -> float:
	if _pickup == null or not is_instance_valid(_pickup):
		return 0.0
	var at := _pickup_point()
	return Vector2(at.x - player.global_position.x, at.z - player.global_position.z).length()


## Walks the player up to the pickup (turned towards it, with the walk animation: the player's own movement input): the reach starts when it is within arm's length.
func _approach(delta: float) -> void:
	_approach_time += delta
	var limit := APPROACH_TIMEOUT + (STAND_EXTRA_TIME if _stand_wanted else 0.0)
	var at := _pickup_point()
	if _stand_wanted:
		at = _stand_point
	var direction := Vector3(at.x - player.global_position.x, 0.0, at.z - player.global_position.z)
	var arrived := direction.length() <= (STAND_TOLERANCE if _stand_wanted else APPROACH_STOP + 0.15) and Vector2(player.velocity.x, player.velocity.z).length() < 0.25
	if arrived and _stand_wanted and absf(angle_difference(player.rotation.y, _stand_yaw)) > deg_to_rad(5.0) and _approach_time < limit: # (standing at the point: turn to face along the line to the bar before the hand goes)
		player.movement_input_override = Vector2.ZERO
		var turn := angle_difference(player.rotation.y, _stand_yaw) * minf(7.0 * delta, 1.0)
		player._look_yaw -= turn
		player.third_person_arm.rotation.y = player._look_yaw
		player.rotate_y(turn)
		_t = 0.0
		return
	if arrived or _approach_time > limit:
		player.movement_input_override = Vector2.ZERO
		_t = 0.0
		if Vector2(player.velocity.x, player.velocity.z).length() > 0.25 and _approach_time < limit + 0.6: # (let the body come to rest before the hand goes: it would carry the target away from the hand)
			return
		_approaching = false
		player.movement_input_override = null
		_start_pickup_clip()
		_from = _wrist_world()
		if _low_pickup:
			_capture_feet() # (the planted feet are where the walk ended)
		return
	var direction_length := direction.length()
	direction = direction.normalized()
	var yaw := atan2(-direction.x, -direction.z)
	var step := angle_difference(player.rotation.y, yaw) * minf(7.0 * delta, 1.0)
	player._look_yaw -= step # (the view stays where it was: the body turns, as in the climb)
	player.third_person_arm.rotation.y = player._look_yaw
	player.rotate_y(step)
	# the player's input is a direction, not an amount: the walk is let go early, by the distance the body keeps going (its speed times STOP_LEAD) so it comes to rest at arm's length
	var speed := Vector2(player.velocity.x, player.velocity.z).length()
	var braking := direction_length - speed * APPROACH_STOP_LEAD <= (STAND_TOLERANCE * 0.5 if _stand_wanted else APPROACH_STOP)
	var walk_input := Vector2(0.0, -1.0)
	if _stand_wanted: # (the walk follows the view, not the body: the input is the direction to the stand point in the view's own frame)
		var local := Basis(Vector3.UP, player.rotation.y + player._look_yaw).inverse() * direction
		walk_input = Vector2(local.x, local.z).normalized()
	player.movement_input_override = walk_input if (not braking and absf(angle_difference(player.rotation.y, yaw)) < 0.6) else Vector2.ZERO
	_t = 0.0


## A pickup from the floor is a squat and a long reach: its motions are this many times slower (the torso bends up to 75 degrees: in the table pickup's half second the arm moved 130 mm per frame).
func _slow() -> float:
	return (LOW_PICKUP_SLOWDOWN if _low_pickup else 1.0) * _return_scale


func _reach(delta: float) -> void:
	if _pickup == null or not is_instance_valid(_pickup):
		player.movement_input_override = null
		_end()
		return
	if _approaching:
		_approach(delta)
		return
	var goal := _pickup_point()
	var amount := smoothstep(0.0, REACH_TIME * _slow(), _t)
	_grasp = _grasp_pose()
	if not _grasp.is_empty() and not _first_person(): # (the torso twist is for the first-person view; in third person the player walks round to the item instead)
		_grasp["turn"] = 0.0
	var hover := Vector3.UP * REACH_HOVER * (LOW_HOVER_SHARE if _low_pickup else 1.0) * smoothstep(0.0, REACH_HOVER_FROM - 0.2, amount) * (1.0 - smoothstep(REACH_HOVER_FROM, 1.0, amount)) if _pickup.item != null and _pickup.item.has_finger_grip() else Vector3.ZERO # (the hand comes down onto the item from above: a straight line from the hip would cut through it, or through what it lies on)
	if not _grasp.is_empty(): # (the wrist goes where the held item will lie exactly as it lies now, the hand turns to that, and the hover comes down onto it)
		var residual := REACH_RESIDUAL if _pickup.item.grip_axis_dir() != Vector3.ZERO else ROUND_REACH_RESIDUAL
		var wrist := _from_wrist.lerp(_grasp["wrist"] as Vector3, amount) + hover + Vector3.UP * residual * amount
		_aim_hand(wrist + (_grasp["aim"] as Vector3) * WRIST_BACK, smoothstep(0.0, 0.25 * _slow(), _t), wrist, {"aim": _grasp["aim"], "palm": _grasp["palm"], "weight": smoothstep(0.1, 0.8, amount), "turn": (_grasp["turn"] as float) * smoothstep(0.0, 0.7, amount)})
	else:
		_aim_hand(_from.lerp(goal, amount) + hover, smoothstep(0.0, 0.25 * _slow(), _t))
	if not _grabbed and _t >= (REACH_TIME + GRAB_PAUSE) * _slow():
		_grabbed = true
		wrist_error = (modifier.debug_wrist[&"right"] as Vector3).distance_to(_wrist_target(goal)) if modifier.debug_wrist.has(&"right") else -1.0
		reach_errors.append(wrist_error)
		_take_pickup()
		_begin(Mode.RETURN)
		_return_from_reach = true # (the return that follows a reach turns the palm over from facing down)


## Seconds into the lift of the return: after a pickup the hand first stays still while the fingers close on the item (`GRIP_HOLD`).
func _lift_time() -> float:
	return maxf(_t - (GRIP_HOLD * _slow() if _return_from_reach else 0.0), 0.0)


func _return() -> void:
	var goal_weight := _carry_goal_weight()
	var blend := smoothstep(0.0, RETURN_TIME * _slow(), _lift_time())
	_carry_weight = lerpf(1.0, goal_weight, blend)
	var return_orient := {}
	if _return_from_reach and not _grasp.is_empty():
		return_orient = {"aim": _grasp["aim"], "palm": _pickup_palm_facing(), "weight": 1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time()), "turn": (_grasp["turn"] as float) * (1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time()))}
	_aim_hand(_from.lerp(_carry_point() if carried != null else _animation_palm_point(), blend), _carry_weight, null, return_orient)
	if _t >= ((GRIP_HOLD if _return_from_reach else 0.0) + RETURN_TIME) * _slow():
		_end()


func _throw() -> void:
	var eye := _eye()
	var basis := _aim_basis()
	var back := eye + basis * Vector3(0.28, 0.12, 0.12) # beside and a little behind the head
	var front := eye + basis * Vector3(0.12, 0.0, -0.62)
	var weight := 1.0
	var goal := back
	if _t < WINDUP_TIME:
		goal = _from.lerp(back, smoothstep(0.0, WINDUP_TIME, _t))
		weight = smoothstep(0.0, 0.15, _t)
		mode = Mode.WINDUP
	elif _t < WINDUP_TIME + SWING_TIME:
		goal = back.lerp(front, smoothstep(WINDUP_TIME, WINDUP_TIME + SWING_TIME, _t))
		mode = Mode.SWING
		if not _released and _t >= WINDUP_TIME + SWING_TIME * 0.7:
			_released = true
			_release_thrown(goal)
	else:
		var follow := (_t - WINDUP_TIME - SWING_TIME) / FOLLOW_TIME
		goal = front.lerp(_carry_point(), smoothstep(0.0, 1.0, follow))
		weight = lerpf(1.0, _carry_goal_weight(), smoothstep(0.4, 1.0, follow))
		mode = Mode.FOLLOW
		if follow >= 1.0:
			_end()
			return
	_aim_hand(goal, weight)


func _stow() -> void:
	var t := _t / STOW_TIME
	var hip := _eye() + _aim_basis() * Vector3(0.26, -0.75, -0.08)
	var goal := _from.lerp(hip, smoothstep(0.0, 0.7, t)) if t < 0.7 else hip
	if t >= 0.6 and not _released:
		_released = true
		carried = null
		player.carry_item(null)
	_aim_hand(goal, 1.0 - smoothstep(0.75, 1.0, t))
	if t >= 1.0:
		_end()


func _strike() -> void:
	var eye := _eye()
	var basis := _aim_basis()
	var back := eye + basis * Vector3(0.3, 0.08, -0.12)
	var front := eye + basis * Vector3(0.0, -0.3, -0.62)
	var goal := back
	var weight := 1.0
	if _t < STRIKE_BACK:
		goal = _from.lerp(back, smoothstep(0.0, STRIKE_BACK, _t))
		weight = smoothstep(0.0, 0.12, _t)
	elif _t < STRIKE_BACK + STRIKE_HIT:
		goal = back.lerp(front, smoothstep(STRIKE_BACK, STRIKE_BACK + STRIKE_HIT, _t))
	else:
		var recover := (_t - STRIKE_BACK - STRIKE_HIT) / STRIKE_RECOVER
		if not _released:
			_released = true
			_land_blow()
		goal = front.lerp(_carry_point(), smoothstep(0.0, 1.0, recover))
		weight = lerpf(1.0, _carry_goal_weight(), smoothstep(0.3, 1.0, recover))
		if recover >= 1.0:
			_end()
			return
	_aim_hand(goal, weight)


func _land_blow() -> void:
	var item := carried
	if item == null:
		return
	var aim := -_aim_basis().z
	player.melee_weapon.attack_from(player.get_world_3d(), _eye() + Vector3.DOWN * 0.1, aim, item.melee_damage, item.melee_range,
			DamageInfo.Type.BLUNT, player, item.weapon_stats)
	struck.emit(item)


func _eat() -> void:
	var mouth := _eye() + _aim_basis() * Vector3(0.04, -0.2, -0.26) if _first_person() else _stand_eye() + (player.global_basis * Basis(Vector3.UP, player._look_yaw)) * Vector3(0.02, -0.17, -0.06) # (first person: the hand stays in view; third person: at the mouth, from the head, not from the camera's socket in front of it)
	var t := _t / EAT_TIME
	var rest_point := _carry_point() if carried != null else _animation_palm_point() # (the item is gone after the bite: the arm settles to where the animation has it, not to a carry pose)
	var goal := _from.lerp(mouth, smoothstep(0.0, 0.45, t)) if t < 0.55 else mouth.lerp(rest_point, smoothstep(0.55, 1.0, t))
	_aim_hand(goal, lerpf(smoothstep(0.0, 0.2, t), _carry_goal_weight(), smoothstep(0.6, 1.0, t)))
	if not _released and t >= 0.55:
		_released = true
		_consume_carried()
	if t >= 1.0:
		_end()


# ---------------------------------------------------------------- items

func _take_pickup() -> void:
	var item := _pickup.item
	var inventory: Inventory = player.get_node_or_null(^"Inventory")
	if inventory == null:
		return
	var leftover := inventory.add_item(item, _pickup.count)
	if leftover == 0:
		_pickup.queue_free()
		_pickup = null
	else:
		_pickup.count = leftover
	carried = item
	player.carry_item(item)
	var hud: Node = get_tree().get_first_node_in_group(&"hud")
	if hud != null:
		hud.toast("Picked up " + item.display_name)
	grabbed.emit(item)


func _release_thrown(from: Vector3) -> void:
	var item := carried
	var inventory: Inventory = player.get_node_or_null(^"Inventory")
	if item == null or inventory == null:
		return
	inventory.remove_item(item, 1)
	var body := _make_projectile(item)
	player.get_parent().add_child(body)
	body.global_position = from + _aim_basis() * Vector3(0.0, 0.0, -0.08)
	var aim := -_aim_basis().z
	body.set_meta(&"launch_speed", THROW_SPEED)
	body.linear_velocity = aim * THROW_SPEED + Vector3.UP * THROW_LIFT + player.get_real_velocity() * 0.5
	body.angular_velocity = _aim_basis().x * -12.0
	if inventory.count_of(item) == 0:
		carried = null
		player.carry_item(null)
	thrown.emit(body)


func _make_projectile(item: Item) -> RigidBody3D:
	var body := RigidBody3D.new()
	body.name = "Thrown_" + String(item.id)
	body.mass = 0.4 if item.id != &"metal_bar" else 2.0
	body.collision_layer = 1
	body.collision_mask = 0b101 # the world and the damageable actors (the layer the dummies and NPCs are on)
	body.continuous_cd = true
	var shape := CollisionShape3D.new()
	var sphere := SphereShape3D.new()
	sphere.radius = 0.045
	shape.shape = sphere
	body.add_child(shape)
	if item.world_scene != null:
		var model := item.world_scene.instantiate() as Node3D
		body.add_child(model)
		model.scale = Vector3.ONE * item.world_scale
	body.add_to_group(&"thrown_items")
	body.contact_monitor = true
	body.max_contacts_reported = 2
	body.body_entered.connect(func(hit: Node) -> void: _on_thrown_hit(body, hit, item))
	return body


func _on_thrown_hit(body: RigidBody3D, hit: Node, item: Item) -> void:
	if hit == player or body.get_meta(&"hit", false):
		return
	body.set_meta(&"hit", true)
	var damage := item.melee_damage * clampf(float(body.get_meta(&"launch_speed", THROW_SPEED)) / THROW_SPEED, 0.2, 1.3) * THROWN_DAMAGE_SHARE
	if damage > 0.0 and hit.has_node(^"Health"):
		var health := hit.get_node(^"Health") as Health
		if health != null:
			health.apply_damage(damage)


func _consume_carried() -> void:
	var item := carried
	if item == null:
		return
	var inventory: Inventory = player.get_node_or_null(^"Inventory")
	if inventory != null:
		inventory.remove_item(item, 1)
	var health: Health = player.get_node_or_null(^"Health")
	if health != null and item.heal_amount > 0:
		health.heal(item.heal_amount)
	used.emit(item)
	if inventory == null or inventory.count_of(item) == 0:
		carried = null
		player.carry_item(null)


func _end() -> void:
	if _approaching:
		_approaching = false
		player.movement_input_override = null
	if _crouched_by_hands:
		_crouched_by_hands = false
		player._crouched = false
	mode = Mode.IDLE
	_return_from_reach = false
	_grasp = {}
	modifier.hips_drop = 0.0
	modifier.foot_weight = 0.0
	modifier.foot_targets = {}
	_low_pickup = false
	_carry_weight = _carry_goal_weight() if modifier.weight > 0.0 else 0.0
	_pickup = null
	finished.emit()


# ---------------------------------------------------------------- the hand

func _ready_skeleton() -> bool:
	var skeleton := player.skeleton
	if skeleton == null:
		return false
	if modifier == null or not is_instance_valid(modifier) or modifier.get_parent() != skeleton:
		modifier = PlayerHandHoldIKModifier.new()
		modifier.name = &"ItemHandIK"
		modifier.player_body = player.body
		skeleton.add_child(modifier)
		player.body._cloth_pose_taps_last()
		_arm_idx = skeleton.find_bone(player.body.resolve_bone_name(&"RightArm"))
	return true


## Puts the right wrist at `hand_point` (where the middle of the palm should be) with the IK weight `weight`.
func _aim_hand(hand_point: Vector3, weight: float, wrist_override: Variant = null, orient: Dictionary = {}) -> void:
	modifier.targets = {&"right": (wrist_override as Vector3) if wrist_override != null else _wrist_target(hand_point)}
	if carried != null and carried.held_two_handed and (mode == Mode.IDLE or mode == Mode.RETURN): # (the left hand takes the other end of a case)
		modifier.targets[&"left"] = hand_point + _aim_basis() * Vector3(-0.2, -0.05, 0.03)
	if mode != Mode.IDLE: # (the motion that follows another keeps the arm where it was: the weight it began with fades out, it does not drop)
		weight = maxf(weight, lerpf(_weight_at_begin, 0.0, smoothstep(0.0, 0.3, _t)))
	modifier.weight = weight
	var rolling := (carried != null and (mode == Mode.IDLE or mode == Mode.RETURN)) or mode == Mode.REACH # (reaching: the palm comes down onto the item)
	_roll_blend = move_toward(_roll_blend, 1.0 if rolling else 0.0, _frame_delta * BLEND_RATE) # (the roll, the elbow and the aim blend in and out: switching them on in one frame was a snap)
	var roll_factor := PALM_ROLL
	if mode == Mode.REACH:
		roll_factor = 1.0
	elif mode == Mode.RETURN and _return_from_reach:
		roll_factor = lerpf(1.0, PALM_ROLL, smoothstep(0.0, RETURN_TIME * _slow(), _lift_time())) # (the hand keeps the way it took the item until the lift turns it to the carry)
	modifier.palm_roll = roll_factor * weight * _roll_blend # (reaching: the palm all the way down, a tilted hand dips its edge into the item) # (what is carried decides which way the palm faces)
	modifier.palm_facing = _pickup_palm_facing()
	modifier.hand_aim_weight = 1.0
	_reach_open = move_toward(_reach_open, 1.0 if mode == Mode.REACH else 0.0, _frame_delta * BLEND_RATE * 1.5)
	modifier.reach_open = _reach_open # (the fingers open flat while the hand comes down onto the item, and close again as the grip takes the hand)
	modifier.palm_tilt = PALM_TILT if carried != null and carried.carry_pose == 0 else 0.0 # (a ball on the palm: the fingers come up its side)
	var hanging := carried != null and carried.carry_pose != 0 and (mode == Mode.IDLE or mode == Mode.RETURN)
	_elbow_blend = move_toward(_elbow_blend, 1.0 if hanging else 0.0, _frame_delta * BLEND_RATE)
	_elbow_base = move_toward(_elbow_base, EAT_ELBOW_OUT if mode == Mode.EAT else 0.9, _frame_delta * BLEND_RATE) # (eating: the elbow stays low, not out to the side like a reach)
	modifier.elbow_out = lerpf(_elbow_base, 0.1, _elbow_blend) # (an arm that carries at the side hangs: the elbow does not flare, it goes back)
	modifier.elbow_pull = player.global_basis.z * 1.2 * _elbow_blend
	modifier.hand_aim = (Vector3.DOWN + player.global_basis.x * 0.3).normalized() if hanging and carried.carry_pose == 1 else Vector3.ZERO
	if not orient.is_empty(): # (a reach or the hold after it: the hand turned to the way it holds the item, the fingers along `aim`, the palm to `palm`; the lift lets go of that)
		modifier.hand_aim = orient["aim"]
		modifier.palm_facing = orient["palm"]
		modifier.hand_aim_weight = orient["weight"] # (a case hangs from the hand, a little away from the leg: the fingers point down and slightly out)
	_torso_turn = (orient["turn"] as float) if orient.has("turn") else move_toward(_torso_turn, 0.0, _frame_delta * TURN_RATE)
	modifier.torso_turn = _torso_turn
	modifier.arm_limits = true
	modifier.body_forward = -player.global_basis.z
	_squat()
	_lean_towards(hand_point, weight)


## The squat for a low pickup: the hips go down, the planted feet keep their place and the legs bend (the knees point the way the body faces).
func _squat() -> void:
	var amount := 0.0
	if _low_pickup and mode == Mode.REACH:
		amount = smoothstep(0.0, 0.35 * _slow(), _t)
	elif _low_pickup and mode == Mode.RETURN:
		amount = 1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time())
	modifier.hips_drop = SQUAT_DROP * amount
	if amount > 0.001 and not _feet.is_empty():
		modifier.foot_targets = _feet
		modifier.foot_weight = amount
		var forward := -player.global_basis.z
		modifier.knee_way = Vector3(forward.x, 0.0, forward.z).normalized()
	else:
		modifier.foot_weight = 0.0
		modifier.foot_targets = {}


## The body bends from the hips towards what the hand goes for, by the least the reach needs: the smallest forward bend of the torso at which the shoulder is within the arm's length of the
## wrist's target (the chest and head go to it, the arm does not have to stretch).
func _lean_towards(hand_point: Vector3, weight: float) -> void:
	var skeleton := player.skeleton
	var hips := skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
	if hips < 0 or _arm_idx < 0:
		return
	var hip_world := skeleton.global_transform * skeleton.get_bone_global_pose(hips).origin
	var flat := Vector3(hand_point.x - hip_world.x, 0.0, hand_point.z - hip_world.z)
	if flat.length() < 0.01:
		modifier.lean = 0.0
		return
	var direction := flat.normalized()
	var torso := skeleton.get_bone_global_rest(_arm_idx).origin.y - skeleton.get_bone_global_rest(hips).origin.y
	torso *= skeleton.global_transform.basis.get_scale().y
	var reach := modifier.arm_reach() * 0.97
	var goal := _wrist_target(hand_point)
	var needed := 0.0
	for step in 16:
		var angle := deg_to_rad(float(step) * 5.0)
		var shoulder := hip_world + direction * torso * sin(angle) + Vector3.UP * torso * cos(angle)
		needed = angle
		if shoulder.distance_to(goal) <= reach:
			break
	var lean_cap := LEAN_MAX_SQUAT_DEG if _low_pickup else LEAN_MAX_FIRST_PERSON_DEG # (a table-high reach is a lean from the hips, in every view: a crouch and a deep bend put the head into the table's face in the third-person view)
	modifier.hinge = true
	modifier.lean = minf(needed, deg_to_rad(lean_cap)) * weight
	modifier.lean_direction = direction


## The palm's middle is WRIST_BACK past the wrist along the arm: the wrist stops short of the point the hand should take.
func _wrist_target(hand_point: Vector3) -> Vector3:
	var shoulder := _shoulder()
	var direction := hand_point - shoulder
	if direction.length() < 0.001:
		return hand_point
	return hand_point - direction.normalized() * WRIST_BACK


func _shoulder() -> Vector3:
	var skeleton := player.skeleton
	if _arm_idx < 0:
		return _eye() + Vector3.DOWN * 0.2
	return skeleton.global_transform * skeleton.get_bone_global_pose(_arm_idx).origin


## Where the wrist is: the IK's result of the last pass while the IK has the arm (the bone read from a script is the animation's pose, the hand at rest: a motion that starts from it jumps back to idle),
## the bone otherwise.
func _wrist_world() -> Vector3:
	if modifier != null and is_instance_valid(modifier) and modifier.weight > 0.001 and modifier.debug_wrist.has(&"right"):
		return modifier.debug_wrist[&"right"] as Vector3
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	if hand < 0:
		return _eye()
	return skeleton.global_transform * skeleton.get_bone_global_pose(hand).origin


## The middle of the palm now: WRIST_BACK past the wrist along the arm (what `_aim_hand` takes as the hand's point: a motion that began from the wrist would pull the hand back by that much).
func _palm_point_world() -> Vector3:
	var wrist := _wrist_world()
	var direction := wrist - _shoulder()
	if direction.length() < 0.001:
		return wrist
	return wrist + direction.normalized() * WRIST_BACK


## The direction from the shoulder to where the animation alone has the elbow (the pole the IK elbow is steered by during a clip's handover).
func _animation_elbow_direction() -> Vector3:
	if modifier == null or not modifier.anim_valid:
		return Vector3.ZERO
	var direction := modifier.anim_elbow - modifier.anim_shoulder
	return direction.normalized() if direction.length() > 0.001 else Vector3.ZERO


## Where the animation alone has the palm's middle (recorded by the modifier before it changes anything: the skeleton read from here is the last frame's final pose, the IK's own result included):
## what an authored clip does with the hand.
func _animation_palm_point() -> Vector3:
	if modifier == null or not modifier.anim_valid:
		return _from
	var direction := modifier.anim_wrist - modifier.anim_shoulder
	return modifier.anim_wrist + direction.normalized() * WRIST_BACK if direction.length() > 0.001 else modifier.anim_wrist


func _eye() -> Vector3:
	return player.camera.global_position


## Where the eye is standing upright (the rest pose's head, a little up and forward): the camera follows the head bone, which dips over in a throw clip, and an item released from that
## point would leave from the hip.
func _stand_eye() -> Vector3:
	var skeleton := player.skeleton
	var head := skeleton.find_bone(player.body.resolve_bone_name(&"Head"))
	if head < 0:
		return _eye()
	var forward := -player.global_basis.z
	forward.y = 0.0
	return skeleton.global_transform * skeleton.get_bone_global_rest(head).origin + Vector3.UP * 0.06 + forward.normalized() * 0.08


## The direction the player looks (yaw + pitch), as a basis (-Z forward): from the look itself, not the camera node (the camera follows the head bone, which pitches over in a throw clip).
func _aim_basis() -> Basis:
	return player.global_basis * Basis(Vector3.UP, player._look_yaw) * Basis(Vector3.RIGHT, player._look_pitch)


## Where the hand rests carrying something: in front of the chest, a little to the right, the forearm raised.
## From the upright eye and the heading, with the look pitch only a little in it: looking down at a table must not take the carried hand down with the view (the body bent over the table with the
## hand on it, found in the apple-only video), and the head's lean must not take it along either.
func _carry_point() -> Vector3:
	var yaw_basis := player.global_basis * Basis(Vector3.UP, player._look_yaw)
	var pose := carried.carry_pose if carried != null else 0
	if pose == 1: # a case by its handle: the arm hangs at the side
		return _stand_eye() + yaw_basis * Vector3(0.45, -0.95, 0.0)
	if pose == 2: # a stick / bar: in front of the hip, palm to the body, thumb up
		return _stand_eye() + yaw_basis * Vector3(0.24, -0.58, -0.3)
	var basis := yaw_basis * Basis(Vector3.RIGHT, clampf(player._look_pitch * 0.3, -0.2, 0.2))
	var drop := 0.3 if _first_person() else 0.45 # (first person: high enough to be in the lower part of the view; third person: at the chest, not in front of the face)
	return _stand_eye() + basis * Vector3(0.17, -drop, -0.38)


## The hand the item is taken in: the wrist's place and the directions of the fingers and the palm, in the world, at which the item lying where it is sits exactly where the hand holds it (the held model's place in the
## hand, `PlayerBody.held_model_in_hand`, taken back from the item's place in the world). The palm comes down, the fingers point away from the player; an item with an axis (a bar, a handle) is held along its own
## axis, the hand turned about the vertical to fit it. Empty for an item that is not held in the palm.
func _grasp_pose() -> Dictionary:
	var item := _pickup.item
	if item == null or not item.has_finger_grip() or not (item.held_fit == 0 or item.held_fit == 3):
		return {}
	var model := pickup_model(_pickup)
	if model == null:
		return {}
	var frame := PlayerHandHoldIKModifier.palm_frame_rest(player.skeleton, player.body)
	if frame.is_empty():
		return {}
	var held := player.body.held_model_in_hand(item)
	if held == Transform3D.IDENTITY:
		return {}
	var normal_hand := (frame["normal"] as Vector3).normalized()
	var fingers_hand := ((frame["fingers"] as Vector3) - normal_hand * (frame["fingers"] as Vector3).dot(normal_hand)).normalized()
	var center_world := model.global_transform * item.grip_point()
	var away := center_world - (_shoulder() + player.global_basis.x * ELBOW_SIDE) # (the fingers go on from the forearm, which runs from an elbow a hand's breadth out from the shoulder to the wrist: the wrist does not bend sideways to it)
	away.y = 0.0
	away = away.normalized() if away.length() > 0.01 else -player.global_basis.z
	var world_basis: Basis
	var hand_basis: Basis
	if item.grip_axis_dir() != Vector3.ZERO:
		var axis_world := (model.global_basis * item.grip_axis_dir()).normalized()
		axis_world.y = 0.0
		axis_world = axis_world.normalized()
		var axis_hand := (held.basis * item.grip_axis_dir()).normalized()
		axis_hand = (axis_hand - normal_hand * axis_hand.dot(normal_hand)).normalized()
		hand_basis = Basis(axis_hand, normal_hand, axis_hand.cross(normal_hand))
		world_basis = Basis(axis_world, Vector3.DOWN, axis_world.cross(Vector3.DOWN))
		var rotation := world_basis * hand_basis.inverse()
		if _grasp_end == 0.0: # (the bar has two ends: the hand takes it the way the fingers point away from the forearm's line, decided once: the body turning must not swap the ends half way)
			_grasp_end = 1.0 if (rotation * fingers_hand).dot(away) >= 0.0 else -1.0
		if _grasp_end < 0.0:
			world_basis = Basis(-axis_world, Vector3.DOWN, (-axis_world).cross(Vector3.DOWN))
	else:
		hand_basis = Basis(fingers_hand, normal_hand, fingers_hand.cross(normal_hand))
		world_basis = Basis(away, Vector3.DOWN, away.cross(Vector3.DOWN))
	var rotation_final := world_basis * hand_basis.inverse()
	var wrist := center_world - rotation_final * (held * item.grip_point())
	var aim := (rotation_final * fingers_hand).normalized()
	var aim_flat := Vector3(aim.x, 0.0, aim.z).normalized()
	var deviation := away.signed_angle_to(aim_flat, Vector3.UP) if aim_flat.length() > 0.5 else 0.0 # (how far the fingers must point off the forearm's line: the body turns by what the wrist should not)
	var turn := clampf(deviation - clampf(deviation, -deg_to_rad(TURN_COMFORT_DEG), deg_to_rad(TURN_COMFORT_DEG)), -deg_to_rad(TURN_MAX_DEG), deg_to_rad(TURN_MAX_DEG))
	return {"wrist": wrist, "aim": aim, "palm": (rotation_final * normal_hand).normalized(), "turn": turn}


## The middle of the pickup (its model's centre, a little above the floor).


## The middle of the pickup (its model's centre, a little above the floor).
func _pickup_point() -> Vector3:
	var anchor := _pickup.get_node_or_null(^"VisualAnchor") as Node3D
	var base := anchor.global_position if anchor != null else _pickup.global_position
	var model := pickup_model(_pickup)
	if _pickup.item != null and _pickup.item.has_finger_grip() and model != null:
		# the middle of the palm goes above the item's grip (its middle, or the handle), palm down: the item's radius + the palm's thickness + a few mm above it, so the hand lies on the item and never goes through it
		return model.global_transform * _pickup.item.grip_point() + Vector3.UP * (_pickup.item.grip_thickness() + PlayerHandHoldIKModifier.PALM_SKIN + (LOW_PICKUP_CLEARANCE if _low_pickup else PICKUP_CLEARANCE))
	return base + Vector3.UP * 0.04


## The drawn model of a pickup lying in the world (the fallback box is not it).
func pickup_model(pickup: ItemPickup) -> Node3D:
	var anchor := pickup.get_node_or_null(^"VisualAnchor")
	if anchor == null:
		return null
	for child in anchor.get_children():
		if child is Node3D and child.name != &"FallbackMesh":
			return child as Node3D
	return null


## The carry pose is on while something that is held in the hand (not a staff-like weapon, which hangs from the hand) is carried.
func _carry_goal_weight() -> float:
	return 0.85 if carried != null and (carried.held_fit == 0 or carried.held_fit == 3) else 0.0


## Whether the view is the first-person camera (at the eye).
func _first_person() -> bool:
	return player.camera != null and player.camera.current

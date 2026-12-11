class_name Player
extends CharacterBody3D
## First-person controller: mouse look, walk/sprint/crouch, stamina,
## jump, flashlight toggle and interaction ray.

const STAND_CAPSULE_HEIGHT := 1.8
const CROUCH_CAPSULE_HEIGHT := 1.2
## How far out to draw the FOV wireframe in the debug view - purely visual,
## does not affect the camera's actual near/far planes.
const FOV_GIZMO_DISTANCE := 2.5
## Where the eye is, in the player's frame with the character at rest: from the head bone's own
## origin, up and forward (-Z). It is turned into a fixed point in the head bone's frame
## (`_eye_socket`), so the camera rides the head mesh and never moves relative to it.
var eye_offset := Vector3(0, 0.12, -0.24)

func set_eye_offset(v: Vector3) -> void:
	eye_offset = v
	_rebuild_eye_socket()

@export_group("Look")
@export var mouse_sensitivity: float = 0.002
@export var pitch_limit_deg: float = 85.0
## How far the head can turn from the body before the body starts rotating
## to catch up - real necks don't swivel a full 180, so past this the torso
## has to turn instead.
@export var head_yaw_limit_deg: float = 60.0

@export_group("Movement")
@export var walk_speed: float = 3.2
@export var sprint_speed: float = 5.8
@export var crouch_speed: float = 1.7
@export var acceleration: float = 12.0
@export var jump_velocity: float = 5.0
@export var roll_speed: float = 7.0
@export var roll_duration: float = 0.75
@export var roll_cooldown: float = 0.4
## Clears the ~0.33m worst generated riser; taller walls still block.
@export var step_height: float = 0.4
## Spreads a step-up's rise over several frames in PlayerStairControllerNative.
@export_range(0.5, 3.0, 0.1) var step_rise_rate: float = 2.8
## Collision steps immediately; this eases only the camera presentation.
@export_range(1.0, 30.0, 0.5) var stair_hover_speed: float = 12.0
## Maximum presentation-only counter-motion applied to the upper body after
## foot IK. Hips, legs, collision, and contact timing remain authoritative.
@export_range(0.0, 0.05, 0.005) var stair_balance_limit: float = 0.03
@export_range(0.0, 0.75, 0.05) var stair_balance_strength: float = 0.75
## Walk-speed multiplier around stairs; the clip plays at speed / 0.7 (STAIR_STEP_SPEED in player_walk_pace_native.cpp) so each foot
## stays on its step (slowing body and clip alike left them sliding ~0.7 m a step). 1.0 = off.
@export_range(0.25, 1.0, 0.05) var stair_walk_speed_scale: float = 0.375
const STAIR_CLIP_MAX_RATE := 1.7 # the stair clip never plays faster than this (the game's stair design: 1.2 m/s over 0.7 m/s of steps)
@export_range(0.0, 3.0, 0.05) var punch_delay_min: float = 0.25
@export_range(0.0, 3.0, 0.05) var punch_delay_max: float = 0.75
## Prevents walking or sliding off elevated platforms/stairs into the void.
@export var ledge_safety_enabled: bool = true
## A detected landing surface within this drop is a normal short fall, not void.
@export_range(0.0, 2.0, 0.05) var ledge_short_fall_height: float = 1.0

@export_group("Stamina")
@export var sprint_duration: float = 18.0
@export var stamina_refill_time: float = 9.0
## After draining fully, sprint stays locked until stamina recovers this fraction.
@export var sprint_recover_fraction: float = 0.3

## Third-person debug camera zoom range (SpringArm3D.spring_length), and how
## much each scroll-wheel tick moves it.
const THIRD_PERSON_ZOOM_MIN := 1.5
const THIRD_PERSON_ZOOM_MAX := 8.0
const THIRD_PERSON_ZOOM_STEP := 0.4

var stamina: float
var _sprint_locked := false
var _crouched := false
const CLIMB_EYE_SHIFT := Vector3(0.0, -0.02, 0.12) ## m (body frame: the rig faces +Z): the head is pitched over in the climb clips, the eye is out in front of the head bone by more than at rest
const STUN_LIE_SECONDS := 1.0 ## s a stunned body lies on the floor before it gets up
var item_hands: PlayerItemHands ## reaches for pickups, carries, throws and eats items (the right hand's IK)
var _dead := false
var _ragdoll: PlayerRagdoll ## the body gone limp after death or a stun (player_ragdoll.gd); null otherwise
var _stun_left := 0.0 ## seconds of stun left (the body is a ragdoll meanwhile)
var _mixers_off := false ## the animation was switched off for a ragdoll (a watchdog switches it back on if no ragdoll is running)
var _ragdoll_taps_fixed := false ## the cloth solvers' pose taps were put after the ragdoll's simulator (it is rebuilt when the simulation starts)
var _get_up: PlayerGetUpModifier ## blends the lying pose into the animation after a stun
signal stunned(impulse: Vector3)
signal recovered_from_stun
signal got_up ## the get-up that follows a stun is over: the body stands again
signal staggered(velocity: Vector3) ## a small blow: the body keeps its feet (hit())
const BODY_MASS := 78.0 ## kg: a blow's impulse over this is the speed it gives the body
const STAGGER_MAX_SPEED := 2.6 ## m/s: up to this the body catches itself with a step or two
const STAGGER_FALL_SPEED := 3.8 ## m/s: up to this it tries, loses the balance and falls; past it, it falls at once
var _stagger_left := 0.0
var _stagger_total := 1.0
var _stagger_velocity := Vector3.ZERO ## horizontal, world: the speed the blow gave, it fades over the stagger
var _stagger_fall_seconds := 0.0 ## > 0: the blow was too much; after STAGGER_TRY_SECONDS the body falls (a stun this long)
var _stagger_modifier: PlayerStaggerModifier
var _inertia_lean: PlayerInertiaLeanModifier ## the chest leans the way the body accelerates (made at the first physics tick on the ground)
var inertia_lean_enabled := true
const STAGGER_TRY_SECONDS := 0.3
## seconds the body lies there before the death screen (which pauses the game) comes up
var ragdoll_death_seconds := 3.0
var climb: PlayerClimb = null # ledge climbing, opt-in (player_climb_install.gd)
var _debug_cam_active := false
var _roll_time_left := 0.0
var _roll_cooldown_left := 0.0
## See the report_on_floor comment in _physics_process(). Covers stepping up
## (is_on_floor() can flicker false around the step-up snap) and stepping
## down (each tread edge is a real few-cm drop before the next tread catches).
const AIRBORNE_ANIMATION_GRACE := 0.15
## A deliberate jump's velocity.y (jump_velocity, see @export above) is well
## past this - used to tell "just jumped, animate instantly" apart from
## "briefly airborne between stair treads, don't pop the fall pose yet".
const JUMP_VELOCITY_THRESHOLD := 0.5
## No crouching on a floor tilted this much (the 30 and 45 degree ramps): the crouch key is ignored there and a crouch ends on stepping onto it.
const NO_CROUCH_TILT_DEG := 25.0
## Landing with a heading far from the held keys (a jump turned in the air): above this speed and past this angle the clip follows the body, not the keys.
const SLIDE_ANIM_MIN_SPEED := 1.5
const SLIDE_ANIM_MAX_COS := 0.0 # (more than 90 degrees apart)
## A lower surface within this distance beyond step_height can support one
## Foot IK leg even though the capsule itself must remain on the upper ledge.
const LEDGE_FOOT_SUPPORT_MARGIN := 0.25
var _airborne_time := 0.0
var _safe_zone_descent_active := false
var _safe_zone_descent_was_airborne := false
var _roll_direction := Vector3.ZERO
var _next_punch_is_jab := true
var _punch_cooldown_left := 0.0
var _action_rng := RandomNumberGenerator.new()
var _pending_melee_animation := &""
var _pending_melee_damage := 0.0
var _pending_melee_stats: WeaponStats
var _pending_melee_range := 0.0
## Debug menu toggle: the FOV gizmo already only shows up while the third-
## person view is active (no point drawing the first-person camera's FOV
## from inside its own view) - this is a second, manual gate on top of
## that, for when it's just cluttering the third-person view too.
var show_fov_gizmo := false # the debug menu button turns it on (its label starts at OFF)

func toggle_fov_gizmo() -> void:
	show_fov_gizmo = not show_fov_gizmo

## Debug menu toggle: fly freely with no gravity and no collision, for
## inspecting generated layouts (e.g. procedural rooms) from outside/above
## without needing a valid walkable path. _physics_process() branches to
## _process_free_mode() entirely instead of the normal grounded-movement
## code while this is on; collision is zeroed rather than just skipping
## move_and_slide() so the player also can't be hit/detected by other
## collision-based systems (AI perception, hitscans) while noclipping.
@export var free_mode_speed: float = 111.1 # m/s: 400 km/h (the debug slider starts here)
@export var free_mode_sprint_multiplier: float = 3.0
var free_mode_enabled := false
## Where the ground is, for free mode: a Callable taking a world position and returning the world
## height of the ground (or the sea) under it, set by the planet. Free mode never goes lower than
## `free_mode_min_height` above that, so flying does not cut through the crust. Unset: no floor
## (the rooms and the flat world, where there is nothing to hold the camera up).
var flight_floor := Callable()
@export var free_mode_min_height: float = 3.0
## With a planet's `flight_floor`: a ray straight down measures the distance to anything under the flyer
## (the ground, a tree, a rock) and free mode keeps at least this many metres over it.
@export var free_mode_clearance: float = 50.0
var free_mode_ray_distance := INF ## what the ray measured last (INF: nothing within the ray's reach)
var _free_mode_default_collision_layer := 0
var _free_mode_default_collision_mask := 0
var movement_input_override: Variant = null
var debug_movement_input := Vector2.ZERO
var _smoothed_input_dir := Vector2.ZERO
var _ledge_direction_blocked := false
var _ledge_commit := PlayerLedgeCommit.new() # holding into a blocked drop commits to the fall
var gameplay_action_input_enabled := true
var _stair_controller = ClassDB.instantiate(&"PlayerStairControllerNative") # native (native/planet_crust/src/player_stair_controller_native.cpp)
var _walk_pace = ClassDB.instantiate(&"PlayerWalkPaceNative") # native: uphill slowdown, stair slowdown, clip playback scale
var _stair_hover_offset_y: float:
	get:
		return _stair_controller.hover_offset_y
	set(value):
		_stair_controller.hover_offset_y = value
var _body_rest_y: float:
	get:
		return _stair_controller.get_body_rest_y()

func set_free_mode(enabled: bool) -> void:
	if free_mode_enabled == enabled:
		return
	free_mode_enabled = enabled
	if enabled:
		collision_layer = 0
		collision_mask = 0
	else:
		collision_layer = _free_mode_default_collision_layer
		collision_mask = _free_mode_default_collision_mask
	velocity = Vector3.ZERO
	_reset_stair_hover()

## Debug menu toggle: a fully independent spectator camera with its own
## yaw/pitch, unlike free_mode (which flies the player's own body/first-
## person camera) or debug_camera (third-person, but still orbits using the
## same look input the body's own head-then-body yaw catch-up reads) -
## looking around here never touches the character's actual rotation, for
## inspecting things (e.g. foot IK) where the body's own pose/facing has to
## stay exactly what gameplay/animation put it at while the view moves
## independently around it. Gravity/animation on the body continue normally
## while this is active, but move_* input is deliberately ignored by the
## body's own _physics_process() while it's on (see the input_dir override
## there) - otherwise WASD, read independently by both this camera's own
## _process() and the body's normal movement code, would walk the character
## at the same time as flying the camera, which defeats the point of a
## "detached" view for inspecting a character that should hold still.
@export var detached_cam_speed: float = 6.0
@export var detached_cam_sprint_multiplier: float = 3.0
@export var detached_cam_sensitivity: float = 0.0015
## true: the game starts in third person (the debug camera key switches to first person)
@export var third_person_start := true
var detached_cam_active := false
var _detached_yaw := 0.0
var _detached_pitch := 0.0

func set_detached_camera_active(enabled: bool) -> void:
	if detached_cam_active == enabled:
		return
	detached_cam_active = enabled
	if enabled:
		var source_cam := debug_cam if _debug_cam_active else camera
		detached_cam.global_transform = source_cam.global_transform
		_detached_yaw = detached_cam.rotation.y
		_detached_pitch = detached_cam.rotation.x
		detached_cam.make_current()
		hud.set_center_dot_visible(false)
	else:
		(debug_cam if _debug_cam_active else camera).make_current()
		hud.set_center_dot_visible(not _debug_cam_active)

func _process(delta: float) -> void:
	if not detached_cam_active:
		return
	var input_dir := Input.get_vector(&"move_left", &"move_right", &"move_forward", &"move_back")
	var move_direction := detached_cam.global_transform.basis * Vector3(input_dir.x, 0.0, input_dir.y)
	if Input.is_action_pressed(&"jump"):
		move_direction.y += 1.0
	if Input.is_action_pressed(&"crouch"):
		move_direction.y -= 1.0
	if move_direction.is_zero_approx():
		return
	var speed := detached_cam_speed
	if Input.is_action_pressed(&"sprint"):
		speed *= detached_cam_sprint_multiplier
	detached_cam.global_position += move_direction.normalized() * speed * delta

var _head_bone_idx := -1
var _eye_socket := Transform3D.IDENTITY ## the eye, in the head bone's own frame
var _eye_marker: MeshInstance3D
var _fov_gizmo: MeshInstance3D
var _fov_mesh := ImmediateMesh.new()
## Pitch and head-yaw, owned here as plain floats and only ever written into
## head.rotation - never read back out of it. Godot's Euler decomposition of
## a Basis is ambiguous/unstable near the pitch extremes (gimbal lock), so
## accumulating "next value = head.rotation.x + delta" round-trips through
## that instability every event; sustained diagonal mouse movement pushed it
## into visible spin. Plain float addition has no such ambiguity.
var _look_pitch := 0.0
var _look_yaw := 0.0
## what an unarmed blow does (damage type, push, flinch, noise)
const FISTS_STATS := preload("res://items/stats/fists_stats.tres")
const MELEE_ORIGIN_HEIGHT := 1.35 ## m above the feet: where a melee blow starts (the chest, steady while the animated head swings)
var equipped_item: Item

@onready var head: Node3D = $HeadPivot
@onready var camera: Camera3D = $HeadPivot/Camera3D
@onready var flashlight: SpotLight3D = $HeadPivot/Camera3D/Flashlight
@onready var interact_ray: RayCast3D = $HeadPivot/Camera3D/InteractRay
@onready var collision: CollisionShape3D = $CollisionShape3D
@onready var capsule: CapsuleShape3D = collision.shape
@onready var uncrouch_check: ShapeCast3D = $UncrouchCheck
@onready var hud: CanvasLayer = $HUD
@onready var inventory: Inventory = $Inventory
@onready var melee_weapon: MeleeWeapon = $MeleeWeapon
@onready var health: Health = $Health
@onready var weapon: PistolWeapon = $HeadPivot/Camera3D/WeaponRig
@onready var machine_gun: PistolWeapon = $HeadPivot/Camera3D/MachineGunRig
## Every firearm rig under the camera (the pistol, the machine gun): at most one is out at a time, the rest of the weapons are held melee items.
var firearms: Array[PistolWeapon] = []
@onready var body: PlayerBody = $Body
# Not a fixed $Body/Skeleton3D path anymore - Body's own _setup_character_scene()
# instantiates its skin as a child and finds Skeleton3D dynamically underneath
# that, not as Body's own direct child, so this has to go through body's
# already-resolved reference instead (Body's _ready() runs before Player's own,
# same as every other child-before-parent case, so body.skeleton is valid here).
@onready var skeleton: Skeleton3D = body.skeleton
@onready var third_person_arm: SpringArm3D = $ThirdPersonArm
@onready var debug_cam: Camera3D = $ThirdPersonArm/DebugCam
@onready var detached_cam: Camera3D = $DetachedCam

func _ready() -> void:
	add_to_group(&"player")
	_resolve_body_bone_indices()
	_spawn_eye_marker()
	_spawn_fov_gizmo()
	stamina = sprint_duration
	hud.bind_inventory(inventory)
	hud.bind_health(health)
	firearms = [weapon, machine_gun]
	for firearm in firearms:
		firearm.setup(inventory)
		hud.bind_weapon(firearm)
		firearm.fired.connect(_on_weapon_fired.bind(firearm))
	inventory.changed.connect(_update_weapon_equip)
	body.action_finished.connect(_on_body_action_finished)
	body.action_contact.connect(_on_body_action_contact)
	body.character_changed.connect(_resolve_body_bone_indices)
	health.died.connect(_on_died)
	_action_rng.randomize()
	item_hands = PlayerItemHands.new().setup(self)
	add_child(item_hands)
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	_free_mode_default_collision_layer = collision_layer
	_free_mode_default_collision_mask = collision_mask
	_stair_controller.setup(self, body, third_person_arm)
	# Must reach at least as far as step_height, or apply_floor_snap() in
	# The stair controller can fail to find the tread it just lifted onto (the
	# gap between the lift and the actual step surface varies with each
	# step's real riser height, up to step_height) - a snap that occasionally
	# comes up short reads as is_on_floor() flicking false for a frame, which
	# is exactly what was triggering the falling animation on every step.
	floor_snap_length = step_height
	if third_person_start:
		_start_third_person.call_deferred()

## The third-person view the game starts in (the same one the debug camera key switches to).
func _start_third_person() -> void:
	debug_cam.make_current()
	_debug_cam_active = true
	hud.set_center_dot_visible(false)
	_look_pitch = deg_to_rad(OS.get_environment("PLAYER_PITCH").to_float()) # (-50: from above)
	third_person_arm.rotation.x = _look_pitch

## "Head" is a canonical role name, not necessarily this skeleton's own bone name: resolve it
## through body.resolve_bone_name() before find_bone() so this still works after
## body.swap_character() puts on a differently-prefixed skin. Re-run via body.character_changed
## whenever that happens: swap_character() replaces body.skeleton with a brand new Skeleton3D.
func _resolve_body_bone_indices() -> void:
	skeleton = body.skeleton
	_head_bone_idx = skeleton.find_bone(body.resolve_bone_name(&"Head"))
	_rebuild_eye_socket()
	if not skeleton.skeleton_updated.is_connected(_place_head):
		skeleton.skeleton_updated.connect(_place_head)


func _unhandled_input(event: InputEvent) -> void:
	if _dead:
		return
	if detached_cam_active and event is InputEventMouseMotion \
			and Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
		# bypasses _apply_yaw()/head.rotation: this camera's yaw/pitch are its own state
		var detached_motion := event as InputEventMouseMotion
		_detached_yaw -= detached_motion.relative.x * detached_cam_sensitivity
		_detached_pitch = clampf(_detached_pitch - detached_motion.relative.y * detached_cam_sensitivity,
				-1.5, 1.5)
		detached_cam.rotation = Vector3(_detached_pitch, _detached_yaw, 0.0)
		return
	if event is InputEventMouseMotion and Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
		var motion := event as InputEventMouseMotion
		_apply_yaw(-motion.relative.x * mouse_sensitivity)
		_look_pitch = clampf(_look_pitch - motion.relative.y * mouse_sensitivity,
				-deg_to_rad(pitch_limit_deg), deg_to_rad(pitch_limit_deg))
		if _debug_cam_active:
			# Third person: pitch orbits the camera itself (SpringArm3D's
			# own rotation) using the raw, uncapped pitch - the head still
			# follows it too, but only up to a natural limit (see
			# _physics_process, where body.head_pitch is fed the clamped
			# version), so the camera can keep tilting past where the neck
			# would stop.
			third_person_arm.rotation.x = _look_pitch
	elif event.is_action_pressed(&"flashlight"):
		flashlight.visible = not flashlight.visible
	elif event.is_action_pressed(&"crouch") and not detached_cam_active:
		# the detached camera also descends on "crouch" (see _process()): no body crouch then
		if climb != null and climb.wants_crouch():
			pass  # crouch drops from a ledge instead
		elif _no_crouch_here():
			pass  # a steep ramp (30 deg and up): no crouching on it
		elif _crouched and uncrouch_check.is_colliding():
			pass  # no headroom to stand up
		else:
			_crouched = not _crouched
	elif event.is_action_pressed(&"interact"):
		var target := _current_interactable()
		if target:
			if target.animation_name != &"":
				body.play_action_animation(target.animation_name, 1.35)
			target.interact(self)
	elif event.is_action_pressed(&"debug_camera"):
		# Third-person dev view: ThirdPersonArm is a plain child of the
		# player (see player.tscn), tracking body yaw through normal node
		# parenting plus _look_yaw directly (see _apply_yaw) - the same
		# head-leads-then-body-catches-up system first person uses, just
		# with the camera also picking up the head's yaw offset instead of
		# only riding on HeadPivot. No reset needed on switch: both modes
		# share the same _look_yaw/_look_pitch state continuously.
		if debug_cam.current:
			camera.make_current()
			_debug_cam_active = false
			hud.set_center_dot_visible(true)
		else:
			debug_cam.make_current()
			_debug_cam_active = true
			hud.set_center_dot_visible(false)
			# the orbit pitch has no partner to catch up with (unlike yaw): start level, no snap
			_look_pitch = 0.0
			third_person_arm.rotation.x = 0.0
	elif _debug_cam_active and event is InputEventMagnifyGesture: # a pinch on a trackpad
		var pinch := event as InputEventMagnifyGesture
		_set_third_person_zoom(third_person_arm.spring_length
				- (pinch.factor - 1.0) * 6.0 * THIRD_PERSON_ZOOM_STEP)
	elif _debug_cam_active and event is InputEventPanGesture: # two fingers moving on a trackpad
		var pan := event as InputEventPanGesture
		_set_third_person_zoom(third_person_arm.spring_length + pan.delta.y * THIRD_PERSON_ZOOM_STEP)
	elif _debug_cam_active and event.is_action_pressed(&"zoom_in"):
		_set_third_person_zoom(third_person_arm.spring_length - THIRD_PERSON_ZOOM_STEP)
	elif _debug_cam_active and event.is_action_pressed(&"zoom_out"):
		_set_third_person_zoom(third_person_arm.spring_length + THIRD_PERSON_ZOOM_STEP)
	elif event.is_action_pressed(&"inventory"):
		hud.toggle_inventory()
	# "pause" (Esc) is handled by hud.gd's own _unhandled_input (it knows which overlay is open)

## SpringArm3D repositions its children itself every frame (to spring_length,
## pulled closer via its own collision raycast when something's in the way)
## - changing spring_length is the whole job, no manual position sync needed.
func _set_third_person_zoom(length: float) -> void:
	third_person_arm.spring_length = clampf(length, THIRD_PERSON_ZOOM_MIN, THIRD_PERSON_ZOOM_MAX)

## Head and body rotate about the same (world Y) axis, so their yaws are
## simply additive - turn the head first, and once it hits the limit, any
## further input carries over 1:1 into rotating the body instead. This way
## total camera yaw always tracks the mouse exactly, whether it comes from
## the head, the body, or a mix of both mid-turn.
## What the live log records about the stair slowdown (planet recorder): which condition holds it on, the
## floor's angle and the clip's playback scale. Only plain numbers and booleans (the log is JSON).
func get_stair_debug() -> Dictionary:
	var state: Dictionary = _stair_controller.get_debug_state()
	var cam := get_viewport().get_camera_3d()
	var ahead := -cam.global_transform.basis.z if cam != null else Vector3.FORWARD
	return {
		# where the camera looks, in the lab's `--pose` convention (yaw 0 looks down -Z, positive turns left; pitch up is positive)
		"look_yaw_deg": snappedf(rad_to_deg(atan2(-ahead.x, -ahead.z)), 0.1),
		"look_pitch_deg": snappedf(rad_to_deg(asin(clampf(ahead.y, -1.0, 1.0))), 0.1),
		"slowed": _stair_controller.has_recent_transition(),
		"climbing": state["climbing"],
		"step_down_pending": is_finite(float(state["pending_step_down_y"])),
		"hover_cm": snappedf(_stair_controller.hover_offset_y * 100.0, 0.1),
		"floor_deg": snappedf(rad_to_deg(get_floor_normal().angle_to(Vector3.UP)), 0.1) if is_on_floor() else -1.0,
		"playback": snappedf(body.locomotion_playback_scale, 0.01),
	}


func _apply_yaw(delta_yaw: float) -> void:
	var limit := deg_to_rad(STAND_TURN_LIMIT_DEG if _can_turn_in_place() else head_yaw_limit_deg)
	var new_head_yaw := _look_yaw + delta_yaw
	_look_yaw = clampf(new_head_yaw, -limit, limit)
	# Third person has no HeadPivot in its parent chain (ThirdPersonArm
	# hangs off the player root, not the head), so it needs this offset
	# applied explicitly to see the same head-leads-then-body-catches-up
	# turn first person gets for free through node parenting.
	third_person_arm.rotation.y = _look_yaw
	var overflow := new_head_yaw - _look_yaw
	if overflow != 0.0:
		rotate_y(overflow)

## While actually walking, gradually turn the body to face wherever the head
## is looking - this transfers the offset from head to body (total yaw, and
## so the camera's actual look direction, is unchanged), it doesn't add to
## it. Otherwise walking toward a glanced-at direction would strafe there
## forever with the body never turning to face it.
const BODY_CATCHUP_DEG_PER_SEC := 220.0
## Turning in place with the pack's turn clips: standing still, the camera may lead the body by up to STAND_TURN_LIMIT_DEG (the head itself stops at head_yaw_limit_deg);
## at the trigger the left / right turn clip plays and the body turns after the camera at TURN_CLIP_DEG_PER_SEC (the clip's 90 degrees in about its own length).
## Off: the clips only twist the pelvis and leave the 90 degrees to the player (in-place exports), which slid the feet; the foot IK steps the turn instead (lock + stepper).
const TURN_CLIPS_ENABLED := false
const STAND_TURN_LIMIT_DEG := 100.0
const STAND_TURN_TRIGGER_DEG := 55.0
const STAND_TURN_DONE_DEG := 3.0
const TURN_CLIP_DEG_PER_SEC := 90.0

func _catch_up_body_yaw(input_dir: Vector2, sprinting: bool, delta: float) -> void:
	if input_dir.length() < 0.1:
		return
	if climb != null and climb.balance != null and climb.balance.balancing and climb.balance.turn_enabled:
		return # (on a beam the balance turns the body itself: it faces the way it goes, pivoting on the spot)
	var max_step := deg_to_rad(BODY_CATCHUP_DEG_PER_SEC) * delta
	var travel_angle := atan2(-input_dir.x, -input_dir.y)
	var target_offset := _look_yaw
	if sprinting:
		target_offset = _look_yaw + travel_angle
	elif not _crouched and PlayerTempWalkNative.turns_body(input_dir):
		target_offset = _look_yaw + PlayerTempWalkNative.body_turn(input_dir, travel_angle)
	if is_zero_approx(target_offset):
		return
	var step := clampf(target_offset, -max_step, max_step)
	if is_zero_approx(step):
		return
	_look_yaw -= step
	third_person_arm.rotation.y = _look_yaw
	rotate_y(step)


## The body turns by `angle` (rad, about the vertical) and the camera stays where it is: the balance beam's pivot.
func turn_body(angle: float) -> void:
	if is_zero_approx(angle):
		return
	_look_yaw -= angle
	third_person_arm.rotation.y = _look_yaw
	rotate_y(angle)


## The basis of where the camera looks (the body's yaw and the head's offset): the keys are relative to it.
func look_basis() -> Basis:
	return Basis(Vector3.UP, rotation.y + _look_yaw)


var _turning_in_place := false

## Stopping from a run: letting go of the keys at sprint pace plays the pack's run-to-stop clip while the body slides to a halt at RUN_STOP_DECEL (the clip is in place);
## pressing a direction again ends it at once. Needs a sprint in the last frames, so a walk or a slow-down does not trigger it.
const RUN_STOP_MIN_SPEED := 4.2
const RUN_STOP_DECEL := 7.0
const RUN_STOP_KEY_RELEASE := 0.25 ## the smoothed input below this reads as "let go"
var run_stop_enabled := true
var _run_stop_left := 0.0
var _sprint_recent := 0.0 ## seconds since the last frame that sprinted


## Starts the roll (the clip, the direction, the time); false when the body is busy with another action.
func _begin_roll(direction: Vector3) -> bool:
	if body.play_action_animation(&"unarmed_roll", 1.8, 0.16):
		_crouched = false
		_roll_direction = direction
		_roll_time_left = roll_duration
		_roll_cooldown_left = roll_duration + roll_cooldown
		return true
	return false


## A hard landing while moving rolls out of it (Assassin's Creed / Uncharted): landing after falling faster than `landing_roll_speed` with a direction held or a run on goes into the roll along it.
@export var landing_roll_enabled := true
@export var landing_roll_speed := 7.5 ## m/s of fall speed (a drop of about 3 m)
var _air_fall_speed := 0.0
var landing_rolls := 0
var hard_landings := 0


func _update_landing_roll() -> void:
	if free_mode_enabled or (climb != null and climb.is_active()):
		_air_fall_speed = 0.0
		return
	if not is_on_floor():
		_air_fall_speed = maxf(_air_fall_speed, -velocity.y)
		return
	var fell := _air_fall_speed
	_air_fall_speed = 0.0
	if not landing_roll_enabled or fell < landing_roll_speed or _roll_time_left > 0.0 or _crouched:
		return
	var flat := Vector3(velocity.x, 0.0, velocity.z)
	var way := flat if flat.length() > 1.5 else (Basis(Vector3.UP, rotation.y + _look_yaw) * Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y))
	if way.length() < 0.3: # (a hard landing standing still: the body takes it in a crouch: the generated clip)
		if body.play_action_animation(&"gvhmr_HY_HardLand_s0", 1.7, 0.08):
			hard_landings += 1
		return
	if _begin_roll(way.normalized()):
		landing_rolls += 1


func _update_run_stop(sprinting: bool, delta: float) -> void:
	_sprint_recent = 0.0 if sprinting else _sprint_recent + delta
	if _run_stop_left > 0.0:
		_run_stop_left -= delta
		if _smoothed_input_dir.length() > 0.5 or not is_on_floor() or _run_stop_left <= 0.0:
			_run_stop_left = 0.0
			if _smoothed_input_dir.length() > 0.5 or not is_on_floor():
				body.stop_action(&"unarmed_run_stop")
		return
	var flat := Vector2(velocity.x, velocity.z).length()
	if (run_stop_enabled and _smoothed_input_dir.length() < RUN_STOP_KEY_RELEASE and flat >= RUN_STOP_MIN_SPEED and _sprint_recent < 0.4
			and is_on_floor() and not _crouched and not free_mode_enabled and not detached_cam_active and _roll_time_left <= 0.0
			and not body.is_action_active() and (climb == null or not climb.is_active())):
		if body.play_action_animation(&"unarmed_run_stop", 1.0, 0.12):
			_run_stop_left = 0.8


## Standing still on the ground with no key held (the turn clips play only then; walking turns the body by the catch-up above).
func _can_turn_in_place() -> bool:
	return (TURN_CLIPS_ENABLED and is_on_floor() and not _crouched and not free_mode_enabled and not detached_cam_active
			and _smoothed_input_dir.length() < 0.1 and Vector2(velocity.x, velocity.z).length() < 0.5
			and _roll_time_left <= 0.0 and (climb == null or not climb.is_active()))


## The camera leads past the head's limit; the body turns after it with a turn clip (left or right), at the clip's pace.
func _update_turn_in_place(delta: float) -> void:
	if not _can_turn_in_place():
		if _turning_in_place:
			_turning_in_place = false
			body.stop_turn_action()
		return
	if not _turning_in_place and absf(_look_yaw) >= deg_to_rad(STAND_TURN_TRIGGER_DEG):
		_turning_in_place = true
	if not _turning_in_place:
		return
	if not body.is_action_active() and absf(_look_yaw) >= deg_to_rad(STAND_TURN_TRIGGER_DEG * 0.4):
		body.play_action_animation(&"unarmed_turn_left" if _look_yaw > 0.0 else &"unarmed_turn_right", 1.0, 0.15)
	var step := clampf(_look_yaw, -deg_to_rad(TURN_CLIP_DEG_PER_SEC) * delta, deg_to_rad(TURN_CLIP_DEG_PER_SEC) * delta)
	_look_yaw -= step
	third_person_arm.rotation.y = _look_yaw
	rotate_y(step)
	if absf(_look_yaw) <= deg_to_rad(STAND_TURN_DONE_DEG):
		_turning_in_place = false


func _physics_process(delta: float) -> void:
	if _dead:
		if _ragdoll != null:
			_ragdoll.step(delta) # (it drives the two start delays and the curl)
		_fix_cloth_taps()
		return
	if _stun_left > 0.0: # knocked down: the ragdoll plays, the controls do nothing until it is over
		if _ragdoll != null:
			_ragdoll.step(delta)
		if _ragdoll != null and _ragdoll.is_active(): # the capsule goes where the body goes, so the (third-person) camera follows it
			var lying_pelvis := _ragdoll.bodies.get("pelvis") as PhysicalBone3D
			if lying_pelvis != null:
				global_position = Vector3(lying_pelvis.global_position.x, global_position.y, lying_pelvis.global_position.z)
		_fix_cloth_taps()
		if _ragdoll != null and _ragdoll.lying_seconds() > STUN_LIE_SECONDS: # (it has lain long enough: it gets up, it does not wait out the rest of the stun)
			_stun_left = 0.0
		_stun_left -= delta
		if _stun_left <= 0.0:
			_recover_from_stun()
		return
	if _mixers_off and not _dead: # (not stunned, no ragdoll: the animation must be on; a ragdoll that ended any other way left it off)
		_activate_mixers()
	if climb != null and climb.update(delta): return
	if free_mode_enabled:
		_process_free_mode(delta)
		return
	var input_dir := Vector2.ZERO
	if movement_input_override is Vector2:
		input_dir = movement_input_override
		_smoothed_input_dir = input_dir
	elif not detached_cam_active:
		input_dir = Input.get_vector(
				&"move_left", &"move_right", &"move_forward", &"move_back")
		_smoothed_input_dir = _smoothed_input_dir.move_toward(input_dir, delta * 8.0)
	else:
		_smoothed_input_dir = Vector2.ZERO
	debug_movement_input = _smoothed_input_dir
	if _crouched and _no_crouch_here():
		_crouched = false # stepped onto a steep ramp crouched: stands up
	var sprinting := _update_stamina(delta, _smoothed_input_dir)
	_catch_up_body_yaw(_smoothed_input_dir, sprinting, delta)
	_update_turn_in_place(delta)
	_update_run_stop(sprinting, delta)
	_update_capsule(delta)
	_roll_cooldown_left = maxf(_roll_cooldown_left - delta, 0.0)
	_update_landing_roll()
	_punch_cooldown_left = maxf(_punch_cooldown_left - delta, 0.0)
	var look_basis := Basis(Vector3.UP, rotation.y + _look_yaw)
	if (gameplay_action_input_enabled and Input.is_action_just_pressed(&"roll") and is_on_floor()
			and _roll_time_left <= 0.0 and _roll_cooldown_left <= 0.0
			and not body.is_action_active()):
		var roll_input := Vector3(input_dir.x, 0.0, input_dir.y)
		var requested_direction := (look_basis * (
				roll_input.normalized() if not roll_input.is_zero_approx() else Vector3.FORWARD)
				).normalized()
		_begin_roll(requested_direction)
	elif (gameplay_action_input_enabled and Input.is_action_just_pressed(&"melee") and item_hands != null and item_hands.can_swing()):
		item_hands.swing_carried() # (a hand-held item, a stone: the hand swings it, see PlayerItemHands)
	elif (gameplay_action_input_enabled and Input.is_action_just_pressed(&"melee") and is_on_floor()
			and _roll_time_left <= 0.0 and _punch_cooldown_left <= 0.0
			and not body.is_action_active()):
		var held_melee := (equipped_item != null
				and not is_firearm_item(equipped_item)
				and equipped_item.melee_damage > 0.0)
		var attack_animation := &"weapon_sword_attack" if held_melee else (
				&"unarmed_punch_jab" if _next_punch_is_jab else &"unarmed_punch_cross")
		var contact_ratio := 0.48 if held_melee else 0.42
		if body.play_action_animation(attack_animation, 1.3, 0.08, contact_ratio):
			_pending_melee_animation = StringName("moves/" + String(attack_animation))
			_pending_melee_damage = equipped_item.melee_damage if held_melee else 8.0
			_pending_melee_range = equipped_item.melee_range if held_melee else 1.15
			_pending_melee_stats = equipped_item.weapon_stats if held_melee else FISTS_STATS
			if not held_melee:
				_next_punch_is_jab = not _next_punch_is_jab
	if (gameplay_action_input_enabled and Input.is_action_just_pressed(&"jump") and is_on_floor()
			and _roll_time_left <= 0.0 and not detached_cam_active):
		_crouched = false
		velocity.y = jump_velocity
	var speed := crouch_speed if _crouched else (sprint_speed if sprinting else walk_speed)
	# The walk slows progressively with the uphill gradient under the feet (eased, and the clip follows the ground speed). The stair slowdown stays
	# an on/off switch: easing it made the stairs' IK jerk twice as large (AGENT_TASKS/098; the clip's pace and the ground speed disagree half-way).
	var walking_pace := not _crouched and not sprinting
	# Only when a stair is close AND the character is moving there (a floor snap on natural terrain also sets the transition flag, which slowed the walk there).
	# A surface on the stair collision layer plays the stair clip (PlayerStairClips.select_walk), so it takes the stair pace too (a ramp has no step-up transition).
	var moving_here: bool = Vector2(velocity.x, velocity.z).length() > 0.2
	var on_stairs: bool = moving_here and ((_stair_controller.has_recent_transition() and _stair_controller.is_near_stairs()) or PlayerStairClips.on_staircase(self))
	var wish := look_basis * Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y) if _smoothed_input_dir.length_squared() > 0.01 else Vector3.ZERO
	# The stair clip's steps cover little ground (PlayerStairClips.ref_speed); past STAIR_CLIP_MAX_RATE times that the legs step far faster than on the flat.
	var stair_scale := stair_walk_speed_scale
	if on_stairs and PlayerStairClips.on_staircase(self): # only while the stair clip itself plays (the flat walk on other stairs keeps its pace)
		stair_scale = minf(stair_scale, STAIR_CLIP_MAX_RATE * PlayerStairClips.ref_speed(&"unarmed_stair_up") / maxf(speed, 0.1))
	var pace: PackedFloat64Array = _walk_pace.pace(speed, walking_pace, on_stairs, is_on_floor(), get_floor_normal(), wish, delta, stair_scale)
	speed = pace[0]
	# The uphill / downhill clips step slowly (PlayerSlopeClips.ref_speed): past SLOPE_CLIP_MAX_RATE times that the legs race, so the climb takes their pace.
	if walking_pace:
		speed = minf(speed, minf(body.slope_pace_cap(), body.slope_strafe_cap()))
	body.locomotion_playback_scale = pace[1]
	# Movement follows where you look (body yaw + the head offset), not the body facing:
	# otherwise glancing sideways while walking forward would strafe.
	var direction := (look_basis * Vector3(
			_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y)).normalized()
	var walk_off := _ledge_commit.update(self, delta)
	_ledge_direction_blocked = false
	if ledge_safety_enabled and not walk_off:
		direction = _clamp_direction_to_ledge(direction)
	var staggering := _stagger_left > 0.0
	if staggering:
		var elapsed := _stagger_total - _stagger_left
		_stagger_left -= delta
		var fade := clampf(_stagger_left / _stagger_total, 0.0, 1.0)
		var stagger_now := _stagger_velocity * fade # (a step or two: the speed fades out)
		velocity.x = stagger_now.x
		velocity.z = stagger_now.z
		if _stagger_fall_seconds > 0.0 and elapsed >= STAGGER_TRY_SECONDS: # (too much: it tried, and the balance is gone; the speed it has is kept by the ragdoll)
			var fall_seconds := _stagger_fall_seconds
			_stagger_left = 0.0
			_stagger_fall_seconds = 0.0
			_update_stagger_look(Vector3.ZERO, 0.0, delta)
			stun(Vector3.ZERO, fall_seconds)
			return
	_update_stagger_look(_stagger_velocity, clampf(0.5 + 0.5 * _stagger_velocity.length() / STAGGER_MAX_SPEED, 0.0, 1.0) * clampf(sin(clampf((_stagger_total - _stagger_left) / 0.18, 0.0, 1.0) * PI * 0.5) * (_stagger_left / _stagger_total), 0.0, 1.0) if staggering else 0.0, delta)
	if staggering:
		pass
	elif _roll_time_left > 0.0:
		_roll_time_left = maxf(_roll_time_left - delta, 0.0)
		if _roll_time_left > 0.0:
			velocity.x = _roll_direction.x * roll_speed
			velocity.z = _roll_direction.z * roll_speed
		else:
			# The roll owns horizontal velocity, so it must also release it (else the idle slides).
			velocity.x = direction.x * speed
			velocity.z = direction.z * speed
	elif is_on_floor() or (velocity.y <= 0.0 and _airborne_time < AIRBORNE_ANIMATION_GRACE):
		var accel := RUN_STOP_DECEL if _run_stop_left > 0.0 else acceleration
		velocity.x = move_toward(velocity.x, direction.x * speed, accel * delta)
		velocity.z = move_toward(velocity.z, direction.z * speed, accel * delta)
	if not is_on_floor():
		velocity += get_gravity() * delta
	PlayerSteepSlope.block_uphill(self) # a slope past floor_max_angle stops the walk
	var horizontal_motion := Vector3(velocity.x, 0.0, velocity.z) * delta
	var frame_start_y := global_position.y
	var frame_start_xz := Vector2(global_position.x, global_position.z)
	var preserved_horizontal_velocity := Vector2(velocity.x, velocity.z)
	_stair_controller.begin_frame()
	var stepped_up: float = _stair_controller.apply_step_up(
			horizontal_motion, delta, step_height, step_rise_rate)
	var stepped_down: float = _stair_controller.apply_step_down(
			horizontal_motion, delta, step_height, step_rise_rate,
			JUMP_VELOCITY_THRESHOLD) if stepped_up <= 0.0 else 0.0
	if _stair_controller.consumed_horizontal_motion:
		velocity.x = 0.0
		velocity.z = 0.0
	# Skip mid-climb: the stair controller already validated/applied its
	# own motion this frame; depenetration here would add an extra push.
	if not _stair_controller.is_climbing():
		move_and_slide()
		_update_inertia_lean(delta)
		if _ledge_direction_blocked:
			global_position = Vector3(frame_start_xz.x, global_position.y, frame_start_xz.y)
		if not PlayerLedgeNudge.nudge(self, delta): _nudge_to_ledge_safe_zone(delta)
	if _stair_controller.consumed_horizontal_motion:
		velocity.x = preserved_horizontal_velocity.x
		velocity.z = preserved_horizontal_velocity.y
	if stepped_up > 0.0:
		_stair_controller.record_presentation_delta(
				-stepped_up, step_height, stair_balance_strength, stair_balance_limit)
		var snap: float = stepped_up + frame_start_y - global_position.y # floor snap after the climb
		if snap > 0.0 and snap < 0.1:
			_stair_controller.camera_snap_y += snap # camera only: the body IK is sensitive
	elif stepped_down > 0.0:
		_stair_controller.record_presentation_delta(
				stepped_down, step_height, stair_balance_strength, stair_balance_limit)
	elif _stair_controller.is_short_step_down(
			frame_start_y, horizontal_motion, step_height, JUMP_VELOCITY_THRESHOLD):
		_stair_controller.record_presentation_delta(
				frame_start_y - global_position.y, step_height,
				stair_balance_strength, stair_balance_limit)
	_update_stair_hover(delta)

	# update_motion() treats any not-on-floor frame as a launch into the
	# jump/fall pose, but stairs make brief, real losses of floor contact in
	# both directions: stepping up can leave is_on_floor() flickering false
	# for a frame around the step-up snap, and stepping down means an actual
	# few-cm gap to the next tread every time. Debounce it - a jump still
	# reports instantly (clear upward velocity.y), but anything else has to
	# stay airborne past the grace window before the fall pose kicks in, so
	# neither direction pops it on every step.
	_airborne_time = 0.0 if is_on_floor() else _airborne_time + delta
	var jumped := velocity.y > JUMP_VELOCITY_THRESHOLD
	var report_on_floor := (
			is_on_floor() or (not jumped and _airborne_time < AIRBORNE_ANIMATION_GRACE))
	var floor_normal := get_floor_normal()
	# the grade ALONG the walk (positive uphill): crossing a ramp sideways is a flat walk, not the climb clip
	# (along the INPUT direction while one is held: a slide on a steep ramp adds sideways velocity, and along the velocity that read as a grade of its own)
	var grade_dir := look_basis * Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y) if _smoothed_input_dir.length_squared() > 0.01 else Vector3(velocity.x, 0.0, velocity.z)
	body.floor_slope_deg = _grade_along(floor_normal, Vector2(grade_dir.x, grade_dir.z)) if is_on_floor() else 0.0
	body.floor_tilt_deg = rad_to_deg(floor_normal.angle_to(Vector3.UP)) if is_on_floor() else 0.0
	body.ahead_slope_deg = _ahead_slope_deg(Vector2(grade_dir.x, grade_dir.z))
	# A jump turned in the air lands with the OLD heading: the body slides backward / sideways for a few tenths of a second while the keys say forward.
	# The clip follows where the body goes then, not the keys (a forward walk or sprint over a backward slide read as walking the wrong way).
	var anim_input := PlayerLedgeNudge.input(self, _smoothed_input_dir)
	var slide_mismatch := false
	var slide_velocity := Vector3(velocity.x, 0.0, velocity.z)
	if is_on_floor() and anim_input.length_squared() > 0.01 and slide_velocity.length() > SLIDE_ANIM_MIN_SPEED:
		var wish_world := look_basis * Vector3(anim_input.x, 0.0, anim_input.y)
		if slide_velocity.normalized().dot(wish_world.normalized()) < SLIDE_ANIM_MAX_COS:
			var slide_local := look_basis.inverse() * slide_velocity
			anim_input = Vector2(slide_local.x, slide_local.z).normalized()
			slide_mismatch = true
	if staggering: # the feet step the way the body is sent (the walk clip of that direction: backwards when it is shoved back)
		var stagger_flat := Vector3(velocity.x, 0.0, velocity.z)
		if stagger_flat.length() > 0.3:
			var stagger_local := look_basis.inverse() * stagger_flat
			anim_input = Vector2(stagger_local.x, stagger_local.z).normalized()
		sprinting = false
	body.update_motion(_crouched, firearm_out() != null,
			PlayerLedgeNudge.speed(self, Vector2(velocity.x, velocity.z).length()), sprinting and not slide_mismatch,
			report_on_floor, velocity.y, delta, flashlight.visible,
			anim_input,
			_safe_zone_descent_active and not is_on_floor())
	if climb != null:
		climb.balance_animate() # (a body on a beam plays the generated beam clips over the locomotion's)
	if _safe_zone_descent_active and not is_on_floor():
		_safe_zone_descent_was_airborne = true
	elif _safe_zone_descent_was_airborne and is_on_floor():
		_safe_zone_descent_active = false
		_safe_zone_descent_was_airborne = false
	# Yaw: _look_yaw is already clamped to head_yaw_limit_deg in _apply_yaw
	# (same head-leads-then-body-catches-up system in both modes now), so
	# feeding it straight through is safe in third person too.
	# Pitch: unlike yaw, the camera keeps orbiting past the neck's natural
	# range (third_person_arm.rotation.x uses the raw, uncapped
	# _look_pitch), but the head still visibly follows it up to the same
	# anatomical limit first person uses, instead of staying rigidly level -
	# it just stops following once the camera pitches further than a real
	# neck could.
	body.head_pitch = body.clamp_head_pitch(_look_pitch) if _debug_cam_active else _look_pitch
	body.head_yaw = clampf(_look_yaw, -deg_to_rad(head_yaw_limit_deg), deg_to_rad(head_yaw_limit_deg)) # (the camera may lead further while a turn in place follows)

	_place_head()


## Slope in degrees of a surface along a horizontal walk direction (+ uphill, - downhill). A walk across the tilt (along the contour) reads 0,
## straight up it reads the surface's full angle. A walk too slow to have a direction reads the surface's angle with the sign of 0 (flat).
static func _grade_along(normal: Vector3, flat_velocity: Vector2) -> float:
	var speed := flat_velocity.length()
	if speed < 0.05 or normal.y <= 0.0001:
		return 0.0
	# height gained per metre walked: the surface y(x,z) has gradient -n.xz / n.y
	var rise := -(Vector2(normal.x, normal.z).dot(flat_velocity) / speed) / normal.y
	return rad_to_deg(atan(rise))


## The slope of the ground just ahead (deg, + uphill, - downhill; 0 when it is not one smooth ramp): two floor probes ahead of the walk that agree on a tilt.
## A ramp tilts both; stair treads read flat, so the slope clips can start before the feet reach the ramp (and stairs never trip them).
func _ahead_slope_deg(walk_dir: Vector2) -> float:
	var flat := walk_dir # the direction of the input (the velocity of a slide on a steep ramp points elsewhere)
	var speed_flat := Vector2(velocity.x, velocity.z).length()
	if not is_on_floor() or speed_flat < 0.5 or flat.length() < 0.001:
		return 0.0
	var dir := Vector3(flat.x, 0.0, flat.y).normalized()
	var space := get_world_3d().direct_space_state
	var angles: Array[float] = []
	for distance: float in [0.5, 0.9]:
		var from := global_position + dir * distance + Vector3.UP * 1.0
		var query := PhysicsRayQueryParameters3D.create(from, from + Vector3.DOWN * 1.6, collision_mask, [get_rid()])
		var hit := space.intersect_ray(query)
		if hit.is_empty():
			return 0.0
		var normal: Vector3 = hit["normal"]
		var surface := rad_to_deg(acos(clampf(normal.y, -1.0, 1.0)))
		if surface < 10.0 or surface > 50.0:
			return 0.0
		# the grade along the walk: a ramp crossed sideways steps flat, only the way the feet climb matters
		angles.append(_grade_along(normal, flat))
	if absf(angles[0] - angles[1]) > 4.0:
		return 0.0
	return (angles[0] + angles[1]) * 0.5


func _update_stair_hover(delta: float) -> void:
	_stair_controller.update_presentation(delta, stair_hover_speed)
	body.stair_balance_offset = _stair_controller.balance_offset_y
func _reset_stair_hover() -> void:
	_stair_controller.reset()
	if is_instance_valid(body):
		body.stair_balance_offset = 0.0


func get_stair_debug_state() -> Dictionary:
	return _stair_controller.get_debug_state()


## Movement follows the camera's exact look direction (forward/back tilt up
## and down with pitch, unlike normal grounded movement which stays flat) -
## jump/crouch add pure world-space up/down independent of where the camera
## is looking. Moves via direct position change, not move_and_slide(), so it
## passes through every mesh regardless of collision_layer/mask.
func _process_free_mode(delta: float) -> void:
	var input_dir := Input.get_vector(
			&"move_left", &"move_right", &"move_forward", &"move_back")
	# the way the screen looks: the active camera's own axes (third person: the orbit camera, first
	# person: the head's camera), without its roll
	var view := get_viewport().get_camera_3d()
	var aim := (view if view != null else camera).global_basis
	var forward := -aim.z
	var look := Basis.looking_at(forward, Vector3.UP) if absf(forward.y) < 0.999 else aim
	var move_direction := look * Vector3(input_dir.x, 0.0, input_dir.y)
	if Input.is_action_pressed(&"jump"):
		move_direction.y += 1.0
	if Input.is_action_pressed(&"crouch"):
		move_direction.y -= 1.0
	if not move_direction.is_zero_approx():
		move_direction = move_direction.normalized()
	var current_speed := free_mode_speed
	if Input.is_action_pressed(&"sprint"):
		current_speed *= free_mode_sprint_multiplier
	velocity = move_direction * current_speed
	global_position += velocity * delta
	if flight_floor.is_valid():
		var lowest: float = float(flight_floor.call(global_position)) + free_mode_min_height
		if global_position.y < lowest:
			global_position.y = lowest
			velocity.y = maxf(velocity.y, 0.0)
		_hold_clearance(delta)

	_eye_marker.position = head.position
	_eye_marker.visible = _debug_cam_active
	_update_fov_gizmo()

	var target := _current_interactable()
	hud.set_prompt("[E] " + target.prompt if target else "")



## A ray from the flyer straight down (to twice the clearance): when something is closer than
## `free_mode_clearance` the flyer is lifted to that height over it.
func _hold_clearance(delta: float) -> void:
	var space := get_world_3d().direct_space_state
	var query := PhysicsRayQueryParameters3D.create(global_position,
			global_position + Vector3.DOWN * free_mode_clearance * 2.0)
	query.exclude = [get_rid()]
	query.collision_mask = 1
	var hit := space.intersect_ray(query)
	if hit.is_empty():
		free_mode_ray_distance = INF
		return
	free_mode_ray_distance = global_position.distance_to(hit.position)
	var missing := free_mode_clearance - free_mode_ray_distance
	if missing > 0.0:
		global_position.y += missing # (at once: 40 m is a minimum, a slope can rise faster than an eased lift)
		velocity.y = maxf(velocity.y, 0.0)


## The eye as a fixed point in the head bone's own frame: from the character at rest, the head
## bone's origin plus `eye_offset` (the player's frame), with the axes of the player's frame. The
## head turns and bends, the walk sways it, and the eye goes with it (it cannot end up inside the
## head mesh, or behind it).
func _rebuild_eye_socket() -> void:
	if _head_bone_idx < 0 or skeleton == null:
		return
	var rest := body.transform * skeleton.get_bone_global_rest(_head_bone_idx)
	_eye_socket = rest.affine_inverse() * Transform3D(Basis.IDENTITY, rest.origin + eye_offset)


## Puts the camera's pivot on the head bone as drawn this frame (called when the skeleton has
## been updated, so it is the pose on the screen, and every physics tick). The head follows the
## look up to the neck's limits; further than that only the camera turns on the spot (it does
## not move).
func _place_head() -> void:
	if _head_bone_idx < 0 or not is_instance_valid(body):
		return
	var placed := body.transform * body.get_visual_bone_global_pose(_head_bone_idx) * _eye_socket
	var climbing := climb != null and climb.state != PlayerClimb.State.FREE
	if climb != null and climb.hands != null:
		climb.hands.hide_head = climbing and camera.current
	if climbing: # (the climb clips pitch the head far over and swing it over the ledge: the eye takes the head bone's position with the offset in the body's upright frame, and only the look gives the view direction)
		placed.origin = (body.transform * body.get_visual_bone_global_pose(_head_bone_idx)).origin + body.transform.basis * (eye_offset + CLIMB_EYE_SHIFT)
	if item_hands != null and item_hands.modifier != null and is_instance_valid(item_hands.modifier): # (a reach / squat moves the head after the cached pose this reads: the eye goes with it)
		placed.origin += global_basis.inverse() * item_hands.modifier.head_shift
	var applied := PlayerLookPoseModifier.applied_look(body)
	var drawn := Basis(Vector3.UP, applied.y) * Basis(Vector3.RIGHT, applied.x)
	var wanted := Basis(Vector3.UP, _look_yaw) * Basis(Vector3.RIGHT, _look_pitch)
	placed.basis = wanted.orthonormalized() if climbing else (wanted * drawn.inverse() * placed.basis).orthonormalized()
	head.transform = placed


func _spawn_eye_marker() -> void:
	_eye_marker = MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = 0.03
	sm.height = 0.06
	_eye_marker.mesh = sm
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color(1, 0, 0)
	_eye_marker.material_override = mat
	# It's invisible from the FP camera itself (smaller than the near clip
	# distance), but shadow casting ignores camera visibility entirely - left
	# on, this shows up as a sphere-shaped blob in the player's own shadow
	# instead of a head shape, since the actual (collapsed) head casts next
	# to nothing by comparison.
	_eye_marker.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(_eye_marker)


func _spawn_fov_gizmo() -> void:
	_fov_gizmo = MeshInstance3D.new()
	_fov_gizmo.mesh = _fov_mesh
	# The mesh's vertices are written in world space each frame (see
	# _update_fov_gizmo), so this node must ignore the Player's own
	# transform rather than compose with it.
	_fov_gizmo.top_level = true
	_fov_gizmo.visible = false
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color(1, 0.25, 0.25)
	_fov_gizmo.material_override = mat
	add_child(_fov_gizmo)


## Wireframe pyramid from the camera's actual global transform/fov, out to
## FOV_GIZMO_DISTANCE - lets you see the camera's viewing cone from outside
## (debug camera) instead of just where it sits.
func _update_fov_gizmo() -> void:
	_fov_gizmo.visible = _debug_cam_active and show_fov_gizmo
	if not _fov_gizmo.visible:
		return
	var cam_t := camera.global_transform
	var half_h := tan(deg_to_rad(camera.fov * 0.5)) * FOV_GIZMO_DISTANCE
	var half_w := half_h * get_viewport().get_visible_rect().size.aspect()
	var corners: Array[Vector3] = [
		cam_t * Vector3(-half_w, half_h, -FOV_GIZMO_DISTANCE),
		cam_t * Vector3(half_w, half_h, -FOV_GIZMO_DISTANCE),
		cam_t * Vector3(half_w, -half_h, -FOV_GIZMO_DISTANCE),
		cam_t * Vector3(-half_w, -half_h, -FOV_GIZMO_DISTANCE),
	]
	_fov_mesh.clear_surfaces()
	_fov_mesh.surface_begin(Mesh.PRIMITIVE_LINES)
	for corner in corners:
		_fov_mesh.surface_add_vertex(cam_t.origin)
		_fov_mesh.surface_add_vertex(corner)
	for i in corners.size():
		_fov_mesh.surface_add_vertex(corners[i])
		_fov_mesh.surface_add_vertex(corners[(i + 1) % corners.size()])
	_fov_mesh.surface_end()

func _update_stamina(delta: float, input_dir: Vector2) -> bool:
	# Sprint only counts while actually moving forward, standing up, and not on a slope (it is walked there: the pace caps and the slope clips play).
	var wants_sprint: bool = (gameplay_action_input_enabled and Input.is_action_pressed(&"sprint")
			and not _crouched and input_dir.y < -0.1 and not body.slope_ends_sprint())
	var sprinting := wants_sprint and not _sprint_locked and stamina > 0.0
	if sprinting:
		stamina = maxf(stamina - delta, 0.0)
		if stamina == 0.0:
			_sprint_locked = true
	else:
		stamina = minf(stamina + delta * sprint_duration / stamina_refill_time,
				sprint_duration)
		if _sprint_locked and stamina >= sprint_duration * sprint_recover_fraction:
			_sprint_locked = false
	hud.set_stamina(stamina, sprint_duration)
	return sprinting


func _update_capsule(delta: float) -> void:
	var target_height := CROUCH_CAPSULE_HEIGHT if _crouched else STAND_CAPSULE_HEIGHT
	capsule.height = lerpf(capsule.height, target_height, 8.0 * delta)
	collision.position.y = capsule.height * 0.5


func _update_weapon_equip() -> void:
	if equipped_item != null and inventory.count_of(equipped_item) == 0:
		equipped_item = null
	if equipped_item == null and inventory.count_of(weapon.weapon_item) > 0:
		equipped_item = weapon.weapon_item
	_apply_equipped_item()


## Puts `item` in the right hand as the carried / held item (an apple, a stone, a bar: any item with a held model), or empties the hand with null.
func carry_item(item: Item) -> void:
	equipped_item = item
	_apply_equipped_item()


func toggle_equip_item(item: Item) -> bool:
	if item == null or item.kind != Item.Kind.WEAPON or inventory.count_of(item) == 0:
		return false
	equipped_item = null if equipped_item == item else item
	_apply_equipped_item()
	return equipped_item == item


func is_item_equipped(item: Item) -> bool:
	return equipped_item == item


func _apply_equipped_item() -> void:
	for firearm in firearms: # the rig of the equipped item (if it is a firearm) comes out, the others go away
		firearm.equipped = firearm.weapon_item == equipped_item and equipped_item != null
	body.set_equipped_item(equipped_item) # (the hand model in the third-person view: the stick, the pistol, the machine gun, the sword...)
	if equipped_item != null and firearm_out() == null:
		flashlight.visible = false


## Whether `item` is the item of one of the firearm rigs.
func is_firearm_item(item: Item) -> bool:
	for firearm in firearms:
		if item != null and firearm.weapon_item == item:
			return true
	return false


## The firearm rig that is out now (null when none is).
func firearm_out() -> PistolWeapon:
	for firearm in firearms:
		if firearm.equipped:
			return firearm
	return null


func _on_weapon_fired(firearm: PistolWeapon) -> void:
	# Recoil stays player-side: the weapon signals up, the player owns the head.
	_look_pitch = minf(_look_pitch + firearm.recoil_pitch, deg_to_rad(pitch_limit_deg))

func _on_body_action_finished(animation_name: StringName) -> void:
	if animation_name == _pending_melee_animation:
		_clear_pending_melee()
	if animation_name not in [
			&"moves/unarmed_punch_jab",
			&"moves/unarmed_punch_cross",
			&"moves/weapon_sword_attack",
	]:
		return
	var low := minf(punch_delay_min, punch_delay_max)
	var high := maxf(punch_delay_min, punch_delay_max)
	_punch_cooldown_left = _action_rng.randf_range(low, high)


func _on_body_action_contact(animation_name: StringName) -> void:
	if animation_name != _pending_melee_animation:
		return
	var aim := global_transform.basis * Basis(Vector3.UP, _look_yaw) * Basis(Vector3.RIGHT, _look_pitch)
	melee_weapon.attack_from(
		get_world_3d(),
		global_position + Vector3.UP * MELEE_ORIGIN_HEIGHT,
		-aim.z,
		_pending_melee_damage,
		_pending_melee_range,
		DamageInfo.Type.BLUNT,
		self,
		_pending_melee_stats
	)
	_clear_pending_melee()


func _clear_pending_melee() -> void:
	_pending_melee_animation = &""
	_pending_melee_damage = 0.0
	_pending_melee_stats = null
	_pending_melee_range = 0.0


## Radius (meters) at which the player's current movement noise can be
## heard by AI - crouching stays quiet, sprinting carries the farthest.
func noise_radius() -> float:
	if _crouched:
		return 2.5
	var speed := Vector2(velocity.x, velocity.z).length()
	if speed < 0.1:
		return 0.0
	return lerp(4.0, 9.0, clamp(speed / sprint_speed, 0.0, 1.0))


func _on_died() -> void:
	_dead = true
	for firearm in firearms:
		firearm.equipped = false
	hud.set_prompt("")
	if not _start_death_ragdoll():
		hud.show_death()
		return
	await get_tree().create_timer(ragdoll_death_seconds).timeout
	hud.show_death()


## The body goes limp: the animation stops, the skeleton is posed curled and handed to the physics (PlayerRagdoll). False when there is no skeleton to do it on.
func _start_death_ragdoll() -> bool:
	return _start_ragdoll(Vector3.ZERO, true)


func _start_ragdoll(impulse: Vector3 = Vector3.ZERO, p_limp: bool = false) -> bool:
	if body == null or body.skeleton == null:
		return false
	if OS.get_environment("PLAYER_NO_RAGDOLL") != "": # (a perf switch: no ragdoll is ever built, the blow does nothing)
		return false
	for mixer in body.find_children("*", "AnimationMixer", true, false):
		(mixer as AnimationMixer).active = false
	_mixers_off = true
	_ragdoll = PlayerRagdoll.new()
	var exceptions: Array[CollisionObject3D] = [self]
	if not _ragdoll.build(body.skeleton, exceptions):
		if _ragdoll != null:
			_ragdoll.dispose()
		_ragdoll = null
		_activate_mixers() # (the animation must not stay switched off with no ragdoll to replace it: a frozen mid-stride pose while the capsule moves)
		return false
	body._cloth_pose_taps_last() # (the ragdoll's simulator was just added to the skeleton: the cloth solvers' pose tap must be after it, or the clothes keep the old standing pose while the body lies)
	_ragdoll_taps_fixed = false
	_ragdoll.limp = p_limp
	_ragdoll.start(velocity, impulse)
	return true


## The ragdoll's simulator is added to the skeleton (and rebuilt when the simulation starts): the clothes' pose taps must run after it, or the clothes keep the standing pose.
func _fix_cloth_taps() -> void:
	if _ragdoll != null and _ragdoll.is_active() and not _ragdoll_taps_fixed:
		_ragdoll_taps_fixed = true
		body._cloth_pose_taps_last()


## Switches the animation back on (the ragdoll is over, or never started).
func _activate_mixers() -> void:
	_mixers_off = false
	if body == null:
		return
	for mixer in body.find_children("*", "AnimationMixer", true, false):
		(mixer as AnimationMixer).active = true

## A hit that knocks the character down for a while (a swinging bar, a shove): it goes ragdoll with `impulse` (N s) on the chest for `seconds`, then gets up where its body
## ended and plays on. Not while it is dead or already stunned. Returns whether the stun started.
func stun(impulse: Vector3, seconds: float = 3.0) -> bool:
	if _dead or _stun_left > 0.0 or not _start_ragdoll(impulse):
		return false
	_stun_left = seconds
	stunned.emit(impulse)
	return true


## A blow on the body. A small one (about 2.6 m/s of speed) is only a stagger: the body keeps its feet, takes a step or two the way it was sent and swings its arms (the
## velocity plays the matching walk clip, PlayerStaggerModifier leans the chest and throws the arms out). A bigger one (up to 3.8 m/s) is the same stagger that ends in a fall,
## and a hard one, a blow from below or one in the air is a stun at once (the ragdoll, which reaches for the ground and the wall, PlayerRagdoll). True if it hit.
func hit(impulse: Vector3, stun_seconds: float = 3.0) -> bool:
	if _dead or _stun_left > 0.0:
		return false
	var speed_given := impulse / BODY_MASS
	var flat := Vector3(speed_given.x, 0.0, speed_given.z)
	if not is_on_floor() or speed_given.y > 2.0 or flat.length() > STAGGER_FALL_SPEED or _roll_time_left > 0.0 or free_mode_enabled:
		return stun(impulse, stun_seconds)
	_stagger_velocity = (_stagger_velocity * (_stagger_left / _stagger_total) + flat) if _stagger_left > 0.0 else flat # (a second blow adds to what is left of the first)
	_stagger_total = 0.5 + 0.35 * minf(_stagger_velocity.length(), 4.0)
	_stagger_left = _stagger_total
	_stagger_fall_seconds = stun_seconds if _stagger_velocity.length() > STAGGER_MAX_SPEED else 0.0
	staggered.emit(_stagger_velocity)
	return true


func is_staggering() -> bool:
	return _stagger_left > 0.0


## The chest leans the way the body accelerates (speeding up, braking, a reversal, a turn at a run). Third person only: the first-person view follows the head, which the lean would sway.
func _update_inertia_lean(p_delta: float) -> void:
	if body == null or body.skeleton == null:
		return
	if _inertia_lean == null:
		_inertia_lean = PlayerInertiaLeanModifier.new()
		_inertia_lean.name = &"InertiaLean"
		body.skeleton.add_child(_inertia_lean)
		body.skeleton.move_child(_inertia_lean, 0) # (right after the animation, before the foot IK)
		body._cloth_pose_taps_last()
	_inertia_lean.enabled = inertia_lean_enabled and not camera.current and _stun_left <= 0.0 and _roll_time_left <= 0.0 and (climb == null or not climb.is_active())
	_inertia_lean.update(velocity, is_on_floor(), p_delta)


## The upper body's reaction (lean, arms out) for the stagger's strength now; its modifier is made at the first use.
func _update_stagger_look(p_direction: Vector3, p_amount: float, p_delta: float) -> void:
	if _stagger_modifier == null:
		if p_amount <= 0.0 or body == null or body.skeleton == null:
			return
		_stagger_modifier = PlayerStaggerModifier.new()
		_stagger_modifier.name = &"StaggerModifier"
		body.skeleton.add_child(_stagger_modifier)
		body.skeleton.move_child(_stagger_modifier, 0) # (right after the animation, before the foot IK)
		body._cloth_pose_taps_last()
	_stagger_modifier.update(p_direction, p_amount, p_delta)


func is_stunned() -> bool:
	return _stun_left > 0.0


## The stun is over: the capsule goes to where the ragdoll's pelvis lay, the ragdoll is taken down, the animation goes on, and the pose the ragdoll lay in blends into it
## (PlayerGetUpModifier) so the body rises instead of popping. There is no get-up clip: it is a blend from the lying pose to the animation.
func _recover_from_stun() -> void:
	var lying_world := {} # bone index -> the pose it had in the world (the ragdoll's)
	if _ragdoll != null:
		for bone in body.skeleton.get_bone_count():
			lying_world[bone] = body.skeleton.global_transform * _ragdoll.pose_of(bone)
		var pelvis := _ragdoll.bodies.get("pelvis") as PhysicalBone3D
		if pelvis != null:
			# the capsule goes on the floor under the pelvis: placed above it, it fell to the floor after the lying pose had been taken in its frame, and the whole pose (the body lies 0.1 m up) sank 0.1-0.2 m into the floor for the first frames of the get-up
			var query := PhysicsRayQueryParameters3D.create(pelvis.global_position + Vector3.UP * 0.3, pelvis.global_position + Vector3.DOWN * 2.0)
			query.exclude = [get_rid()]
			query.collision_mask = 1
			var ground := get_world_3d().direct_space_state.intersect_ray(query)
			var floor_y: float = (ground["position"] as Vector3).y + 0.002 if not ground.is_empty() else pelvis.global_position.y + 0.1
			global_position = Vector3(pelvis.global_position.x, floor_y, pelvis.global_position.z)
		_ragdoll.dispose()
		_ragdoll = null
	velocity = Vector3.ZERO
	_activate_mixers()
	var get_up_clip: Animation = _prepare_get_up_clip(lying_world)
	if not lying_world.is_empty():
		var to_skeleton := body.skeleton.global_transform.affine_inverse() # (the capsule has moved: the world poses are put in the skeleton's new frame)
		var globals := {}
		for bone: int in lying_world:
			globals[bone] = to_skeleton * (lying_world[bone] as Transform3D)
		var locals := {}
		for bone: int in globals:
			var parent := body.skeleton.get_bone_parent(bone)
			locals[bone] = (globals[parent] as Transform3D).affine_inverse() * (globals[bone] as Transform3D) if parent >= 0 else globals[bone]
		if _get_up == null:
			_get_up = PlayerGetUpModifier.new()
			_get_up.name = "GetUpModifier"
			_get_up.finished.connect(func() -> void: got_up.emit())
			body.skeleton.add_child(_get_up) # (last: after the foot IK)
			body._cloth_pose_taps_last() # (and the cloth taps after it)
			if body._lib != null and body._lib.has_animation(&"unarmed_crouch_idle"):
				_get_up.set_waypoint(body.skeleton, body._lib.get_animation(&"unarmed_crouch_idle")) # (it rises through a crouch)
		_get_up.begin(locals, get_up_clip)
	recovered_from_stun.emit()


const GET_UP_CLIPS := {"back": "ALS_CLF_GetUp_Back", "front": "ALS_CLF_GetUp_Front"} ## (res://assets/models/als_mannequin_standalone/full_set/): the ALS get-ups, retargeted at first use
var _get_up_clips := {}


## The get-up clip that fits the way the body lies (on its back: GetUp_Back; face down: GetUp_Front), and the body turned about its vertical axis so it lies the way the clip starts
## (the clip's head is behind the body on the back clip, ahead of it on the front one; the camera keeps looking where it looked). Null when there is no fitting clip: the pose blend.
func _prepare_get_up_clip(p_lying_world: Dictionary) -> Animation:
	var map: Dictionary = body._target_humanoid_map
	var names := [map.get("Hips", ""), map.get("Head", ""), map.get("Spine2", "")]
	var bones := []
	for bone_name in names:
		bones.append(body.skeleton.find_bone(String(bone_name)))
	if p_lying_world.is_empty() or bones.has(-1):
		return null
	var hips_world: Transform3D = p_lying_world[bones[0]]
	var head_world: Transform3D = p_lying_world[bones[1]]
	var chest_world: Transform3D = p_lying_world[bones[2]]
	var skeleton_basis := body.skeleton.global_transform.basis.orthonormalized()
	var chest_rest := skeleton_basis * body.skeleton.get_bone_global_rest(bones[2]).basis
	var chest_forward: Vector3 = (chest_world.basis * chest_rest.inverse()) * (skeleton_basis * Vector3.BACK) # (the mixamo rig faces +z)
	var on_back := chest_forward.y > 0.0
	var head_direction := head_world.origin - hips_world.origin
	head_direction.y = 0.0
	if head_direction.length() < 0.15:
		return null # (the head is not along the floor: it does not lie like a get-up clip starts)
	var key := "back" if on_back else "front"
	if not _get_up_clips.has(key):
		_get_up_clips[key] = PlayerTempWalk._als(body, PlayerTempWalk.ALS_DIR + String(GET_UP_CLIPS[key]) + ".fbx")
	var clip: Animation = _get_up_clips[key]
	if clip == null:
		return null
	var facing := (-head_direction if on_back else head_direction).normalized()
	var current := Vector3(skeleton_basis.z.x, 0.0, skeleton_basis.z.z).normalized()
	var turn := current.signed_angle_to(facing, Vector3.UP)
	rotate_y(turn)
	_look_yaw = wrapf(_look_yaw - turn, -PI, PI)
	third_person_arm.rotation.y = _look_yaw
	return clip


func _current_interactable() -> Interactable:
	var collider: Object = interact_ray.get_collider()
	if collider is Node:
		var found := (collider as Node).get_node_or_null(^"Interactable") as Interactable
		if found and found.enabled:
			return found
	return null

## Prevents walking or sliding off elevated platforms/stairs into the void.
## Probes ahead of the capsule. If the requested direction leads over a drop
## larger than a step, reject that whole input. Pure edge-parallel input still
## moves because its own forward probe remains supported, but diagonal input
## into a void must not be silently converted into a sideways edge slide.
func _clamp_direction_to_ledge(dir: Vector3) -> Vector3:
	if (not ledge_safety_enabled or not is_on_floor() or dir.is_zero_approx()
			or _stair_controller.is_climbing() or velocity.y > JUMP_VELOCITY_THRESHOLD):
		return dir
	var space := get_world_3d().direct_space_state
	if space == null:
		return dir
	var mask: int = collision_mask | (1 << 5) | 1
	var probe_dist := 0.30
	var forward := dir.normalized() * probe_dist
	var center_p := global_position + forward
	var probe_up := step_height + 0.1
	var from_p := center_p + Vector3.UP * probe_up
	var to_p := from_p + Vector3.DOWN * (probe_up + _ledge_allowed_drop())
	var q := PhysicsRayQueryParameters3D.create(from_p, to_p, mask)
	q.exclude = [get_rid()]
	var hit := space.intersect_ray(q)
	var center_is_void: bool = (hit.is_empty()
			or (hit["position"] as Vector3).y < global_position.y - _ledge_allowed_drop())
	if not center_is_void:
		return dir
	_ledge_direction_blocked = true
	velocity.x = 0.0
	velocity.z = 0.0
	return Vector3.ZERO
func _nudge_to_ledge_safe_zone(delta: float) -> void:
	if velocity.y > JUMP_VELOCITY_THRESHOLD:
		_safe_zone_descent_active = false
		_safe_zone_descent_was_airborne = false
		return
	if (not ledge_safety_enabled or not is_on_floor() or not _smoothed_input_dir.is_zero_approx()
			or _stair_controller.is_climbing()):
		return
	var space := get_world_3d().direct_space_state
	if space == null:
		return
	var mask: int = collision_mask | (1 << 5) | 1
	var probe_up := 0.2
	var probe_down := _ledge_support_probe_down(probe_up)
	if is_on_floor() and not _safe_zone_descent_was_airborne:
		_safe_zone_descent_active = false # (v1's ground sampler used to push the body to a safe root here; v2 has its own ledge nudge)
	var center_from := global_position + Vector3.UP * probe_up
	var center_q := PhysicsRayQueryParameters3D.create(
			center_from, center_from + Vector3.DOWN * probe_down, mask)
	center_q.exclude = [get_rid()]
	var center_hit := space.intersect_ray(center_q)
	if (not center_hit.is_empty()
			and (center_hit["normal"] as Vector3).dot(Vector3.UP) < 0.99):
		return
	var offsets: Array[Vector3] = [
		Vector3(0.35, 0.0, 0.0), Vector3(-0.35, 0.0, 0.0),
		Vector3(0.0, 0.0, 0.35), Vector3(0.0, 0.0, -0.35),
	]
	var nudge_dir := Vector3.ZERO
	for off: Vector3 in offsets:
		var from_p := global_position + off + Vector3.UP * probe_up
		var to_p := from_p + Vector3.DOWN * probe_down
		var q := PhysicsRayQueryParameters3D.create(from_p, to_p, mask)
		q.exclude = [get_rid()]
		if space.intersect_ray(q).is_empty():
			nudge_dir -= off
	if nudge_dir.length_squared() > 0.01:
		var dir := nudge_dir.normalized()
		var safe_p := global_position + dir * 0.25 + Vector3.UP * probe_up
		var safe_q := PhysicsRayQueryParameters3D.create(
				safe_p, safe_p + Vector3.DOWN * probe_down, mask)
		safe_q.exclude = [get_rid()]
		if not space.intersect_ray(safe_q).is_empty():
			global_position += dir * (2.0 * delta)
func _ledge_support_probe_down(origin_up: float) -> float:
	return origin_up + step_height + LEDGE_FOOT_SUPPORT_MARGIN
func _ledge_allowed_drop() -> float:
	return maxf(step_height + LEDGE_FOOT_SUPPORT_MARGIN, ledge_short_fall_height)


func _no_crouch_here() -> bool:
	return is_on_floor() and get_floor_normal().angle_to(Vector3.UP) >= deg_to_rad(NO_CROUCH_TILT_DEG)

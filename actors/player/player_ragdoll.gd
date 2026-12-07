class_name PlayerRagdoll
extends RefCounted
## A human ragdoll for the player skeleton (PhysicalBoneSimulator3D + PhysicalBone3D, 6DOF joints).
## Built so it moves like a body, not a doll: every joint has the range of the human joint (a knee bends one way to ~140 degrees, an elbow one way to ~145,
## a neck turns a little), the limbs are damped, and the bodies are light-to-heavy like a person. The joints also have a soft spring towards a curled, fetal-like
## rest pose, so a body that stops moving settles curled up on its side instead of lying in a T.
##
## Joint frame of every bone (found from the rest pose, so it does not depend on how the rig's bones are oriented):
##   y = the bone's own direction (towards its child), the TWIST axis;
##   x = y x flex_target: a rotation about x moves the bone towards flex_target (flexion), positive = flexion;
##   z = x x y: the other bend; positive moves the bone towards swing_target (flipped per side from the geometry).
## Limits are in degrees [lower, upper] on x (flex), y (twist), z (swing).

const FLEX := &"flex"
const SWING := &"swing"

## bone, child (direction + capsule length), parent bone with a body, capsule radius (m), mass (kg),
## flex target, swing target, limits x / y / z, fetal equilibrium x / y / z (deg), spring stiffness
## ("fwd" forward, "back" backward, "up", "out" away from the body's middle, "side" is symmetric)
const BONES: Array[Dictionary] = [
	{"bone": "pelvis", "child": "spine_01", "radius": 0.12, "mass": 12.0, "root": true},
	{"bone": "spine_01", "child": "spine_02", "radius": 0.11, "mass": 8.0, "flex": "fwd", "swing": "side", "x": [-12.0, 25.0], "y": [-12.0, 12.0], "z": [-14.0, 14.0], "fetal": [14.0, 0.0, 0.0], "k": 3.0},
	{"bone": "spine_02", "child": "spine_03", "radius": 0.12, "mass": 8.0, "flex": "fwd", "swing": "side", "x": [-12.0, 25.0], "y": [-12.0, 12.0], "z": [-14.0, 14.0], "fetal": [14.0, 0.0, 0.0], "k": 3.0},
	{"bone": "spine_03", "child": "neck_01", "radius": 0.13, "mass": 10.0, "flex": "fwd", "swing": "side", "x": [-10.0, 22.0], "y": [-14.0, 14.0], "z": [-12.0, 12.0], "fetal": [12.0, 0.0, 0.0], "k": 3.0},
	{"bone": "neck_01", "child": "Head", "radius": 0.05, "mass": 1.5, "flex": "fwd", "swing": "side", "x": [-30.0, 40.0], "y": [-45.0, 45.0], "z": [-30.0, 30.0], "fetal": [25.0, 0.0, 0.0], "k": 4.0},
	{"bone": "Head", "length": 0.22, "radius": 0.10, "mass": 5.0, "flex": "fwd", "swing": "side", "x": [-25.0, 30.0], "y": [-35.0, 35.0], "z": [-25.0, 25.0], "fetal": [10.0, 0.0, 0.0], "k": 3.0},
	{"bone": "upperarm_l", "child": "lowerarm_l", "radius": 0.045, "mass": 2.0, "flex": "fwd", "swing": "up", "x": [-60.0, 100.0], "y": [-70.0, 70.0], "z": [-100.0, 70.0], "fetal": [40.0, 0.0, -80.0], "k": 5.0},
	{"bone": "upperarm_r", "child": "lowerarm_r", "radius": 0.045, "mass": 2.0, "flex": "fwd", "swing": "up", "x": [-60.0, 100.0], "y": [-70.0, 70.0], "z": [-100.0, 70.0], "fetal": [40.0, 0.0, -80.0], "k": 5.0},
	{"bone": "lowerarm_l", "child": "hand_l", "radius": 0.035, "mass": 1.2, "flex": "fwd", "swing": "up", "x": [0.0, 145.0], "y": [-60.0, 60.0], "z": [-4.0, 4.0], "fetal": [105.0, 0.0, 0.0], "k": 5.0},
	{"bone": "lowerarm_r", "child": "hand_r", "radius": 0.035, "mass": 1.2, "flex": "fwd", "swing": "up", "x": [0.0, 145.0], "y": [-60.0, 60.0], "z": [-4.0, 4.0], "fetal": [105.0, 0.0, 0.0], "k": 5.0},
	{"bone": "hand_l", "length": 0.17, "radius": 0.03, "mass": 0.5, "flex": "fwd", "swing": "up", "x": [-70.0, 70.0], "y": [-8.0, 8.0], "z": [-25.0, 30.0], "fetal": [0.0, 0.0, 0.0], "k": 1.0},
	{"bone": "hand_r", "length": 0.17, "radius": 0.03, "mass": 0.5, "flex": "fwd", "swing": "up", "x": [-70.0, 70.0], "y": [-8.0, 8.0], "z": [-25.0, 30.0], "fetal": [0.0, 0.0, 0.0], "k": 1.0},
	{"bone": "thigh_l", "child": "calf_l", "radius": 0.075, "mass": 8.0, "flex": "fwd", "swing": "out", "x": [-25.0, 120.0], "y": [-35.0, 35.0], "z": [-25.0, 45.0], "fetal": [95.0, 0.0, -8.0], "k": 8.0},
	{"bone": "thigh_r", "child": "calf_r", "radius": 0.075, "mass": 8.0, "flex": "fwd", "swing": "out", "x": [-25.0, 120.0], "y": [-35.0, 35.0], "z": [-25.0, 45.0], "fetal": [95.0, 0.0, -8.0], "k": 8.0},
	{"bone": "calf_l", "child": "foot_l", "radius": 0.055, "mass": 4.0, "flex": "back", "swing": "out", "x": [0.0, 140.0], "y": [-6.0, 6.0], "z": [-4.0, 4.0], "fetal": [120.0, 0.0, 0.0], "k": 8.0},
	{"bone": "calf_r", "child": "foot_r", "radius": 0.055, "mass": 4.0, "flex": "back", "swing": "out", "x": [0.0, 140.0], "y": [-6.0, 6.0], "z": [-4.0, 4.0], "fetal": [120.0, 0.0, 0.0], "k": 8.0},
	{"bone": "foot_l", "child": "ball_l", "radius": 0.04, "mass": 1.0, "flex": "up", "swing": "out", "x": [-35.0, 25.0], "y": [-12.0, 12.0], "z": [-15.0, 15.0], "fetal": [-10.0, 0.0, 0.0], "k": 2.0},
	{"bone": "foot_r", "child": "ball_r", "radius": 0.04, "mass": 1.0, "flex": "up", "swing": "out", "x": [-35.0, 25.0], "y": [-12.0, 12.0], "z": [-15.0, 15.0], "fetal": [-10.0, 0.0, 0.0], "k": 2.0},
]

const LINEAR_DAMP := 0.15
const ANGULAR_DAMP := 3.0 ## a loose limb keeps swinging a body-like moment, not a rag-doll's minutes
const START_DELAY_FRAMES := 3 ## physics frames between posing the skeleton and starting the simulation
const REBUILD_AT_START := true ## make the bodies and joints again after the curled pose is set (the joints may remember the pose they were made in)
const SOLVER_JOINTS := true ## the joints are 6DOF with the human limits in the solver (Jolt enforces them: probe2); false = ball joints + the GDScript controller step()
const SPRING_SCALE := 8.0 ## the table's "k" (the curl) times this = the joint spring stiffness, N m per radian
const SPRING_DAMPING := 1.5
const JOINT_DAMPING := 0.5
const LIMIT_FREQUENCY := 30.0 ## rad/s: how stiff a joint is at the end of its human range (critically damped)
const JOINT_FRICTION := 3.0 ## 1/s: the damping of a joint inside its range when nothing pulls it
const CURL_DAMPING := 0.9 ## damping ratio of the pull towards the curled pose
const MAX_SPIN_CHANGE := 6.0 ## rad/s a joint may add to a body in one frame (a bound so a bad frame cannot explode the body)
const PELVIS_INERTIA := 0.35
const SETTLE_AFTER := 3.0 ## s of simulation after which the body is slowly made heavier to move (a body that has found where it lies stops swaying: a death ragdoll lies for good)
const SETTLE_RAMP := 2.0 ## s over which the extra damping comes in
const SETTLE_LINEAR_DAMP := 2.5
const SETTLE_ANGULAR_DAMP := 8.0
## The protective reflex: while it falls the arms react to HOW it falls (_update_reflex: the direction of the fall in the body's frame and how hard the blow is). A forward fall puts
## the arms out in front to catch the ground; a backward one throws them out and back; a sideways one reaches the near arm to the ground and covers the head with the far one;
## the harder the blow the more both arms go to the head (cover) instead. After GUARD_SECONDS the arms let go into the loose curl over GUARD_FADE, and as soon as the body is
## nearly still. bone kind -> [flex, twist, swing] (deg, the table's frames).
## Muscle tone: the pull towards the curled pose is full while the body falls and lands (TONE_HOLD), then eases to TONE_FLOOR over TONE_FADE, so a stunned body goes loose and lies
## the way gravity and its joint limits leave it instead of keeping one stiff pose for the whole stun; a faint slow stir (STIR_DEGREES) keeps it from being frozen.
const TONE_HOLD := 0.4 ## s
const TONE_FADE := 1.6 ## s
const TONE_FLOOR := 0.18
const LANDED_DROP := 0.7 ## m the pelvis has dropped from where the fall began: the body lies
const LIMP_FLOOR := 0.06 ## the share of the muscle pull left once the body lies on the floor
const LIMP_DROP := 0.4 ## m the pelvis has dropped: it is at the floor
const SPRAWL_TIME := 0.35 ## s after touching the floor in which the limbs are thrown open (arms out, legs nearly straight) before the muscles let go
const SPRAWL_CURL := 0.1 ## the share of the curled pose the legs and spine keep in the sprawl
const SPRAWL_FREQUENCY := 9.0 ## rad/s
const LIMP_FREE_JOINTS := ["thigh_l", "thigh_r", "upperarm_l", "upperarm_r"] ## joints whose limits are switched off once the body lies limp (a limit window offset from the real pose held the legs up)
const LIMP_TIME := 0.3 ## s over which the muscles let go after touching the floor
const LANDED_RELEASE := 0.35 ## s over which the arm reflex lets go once it lies
const ARM_LYING := {"upper": [10.0, 0.0, 55.0], "lower": [20.0, 0.0, 0.0]} ## the arm of a body that lies: out to the side, the elbow a little bent
const BREATH_DEGREES := 3.0 ## the chest rises and falls (the spine's flex target)
const BREATH_RATE := 1.9 ## rad/s
const HEAD_TURN_DEGREES := 28.0 ## the head turns to one side as the body lies (the neck's twist target)
const LOOSE_CURL := 0.3 ## the share of the curled pose the body unwinds to once it lies
const LOOSE_FREQUENCY := 3.0 ## rad/s: the pull that unwinds it
const ARM_RELAX_FREQUENCY := 6.0 ## rad/s: how firmly the arms go to the relaxed pose (the soft pull of a limp body could not move an arm off the chest)
const ARM_TONE_FLOOR := 0.5 ## the arms keep more of the pull than the rest, so they go to the relaxed pose and do not stay under the body
const STIR_DEGREES := 5.0
const STIR_RATE := 1.3 ## rad/s
const IMPULSE_SPREAD := 0.7## the share of a start impulse that goes to every body by its mass (the rest hits the chest)
const GUARD_SECONDS := 1.2
const GUARD_FADE := 0.9
const REFLEX := {
	"cover": {"upper": [90.0, 0.0, 50.0], "lower": [125.0, 0.0, 0.0]}, # (the forearms in front of the face, the elbows up)
	"forward": {"upper": [95.0, 0.0, 5.0], "lower": [20.0, 0.0, 0.0]}, # (the arms out in front: a catch)
	"back": {"upper": [-30.0, 0.0, 60.0], "lower": [35.0, 0.0, 0.0]}, # (thrown out and back)
	"near": {"upper": [30.0, 0.0, 25.0], "lower": [15.0, 0.0, 0.0]}, # (the arm on the side that is falling: down to the ground)
	"far": {"upper": [90.0, 0.0, 50.0], "lower": [125.0, 0.0, 0.0]}, # (the other arm covers the head)
}
## Holding on: while it falls towards a wall within reach (a ray from the chest along the way it goes) the hands are pulled to the wall, and a hand that arrives is pinned to the
## wall for GRAB_HOLD seconds (it lets go after that: the body slides down or drops).
const REACH_DISTANCE := 1.15 ## m from the chest
const REACH_FORCE := 45.0 ## N on each hand
const GRAB_DISTANCE := 0.16 ## m: a hand this close to the wall grabs
const GRAB_HOLD := 0.9
const GRAB_WINDOW := 1.8 ## s from the start of the fall in which it reaches
## Catching the fall with the legs (the first LEG_SECONDS while the pelvis is still high): the leg that is further along the fall steps out in front of it, the other trails bent;
## sideways the leg on the falling side goes out. And with the hands on the floor: when no wall is in the way and the chest is within an arm's reach of the floor, the hands go to
## the floor ahead and the arms stiffen once they are there (BRACE_GAIN), so they take the weight like props.
const LEG_BONES := ["thigh_l", "thigh_r", "calf_l", "calf_r"]
const LEG_SECONDS := 0.45
const LEG_FADE := 0.35
const LEG_FREQUENCY := 6.0
const LEG_MIN_PELVIS := 0.45
const LEG_REFLEX := {
	"lead_forward": {"thigh": [55.0, 0.0, 0.0], "calf": [15.0, 0.0, 0.0]},
	"trail_forward": {"thigh": [-5.0, 0.0, 0.0], "calf": [60.0, 0.0, 0.0]},
	"lead_back": {"thigh": [-20.0, 0.0, 0.0], "calf": [30.0, 0.0, 0.0]},
	"trail_back": {"thigh": [25.0, 0.0, 0.0], "calf": [50.0, 0.0, 0.0]},
	"side_near": {"thigh": [10.0, 0.0, 35.0], "calf": [10.0, 0.0, 0.0]},
	"side_far": {"thigh": [0.0, 0.0, 0.0], "calf": [40.0, 0.0, 0.0]},
}
const FLOOR_REACH_HEIGHT := 0.95 ## m: the chest this close to the floor (or closer) reaches for it
const FLOOR_REACH_FORCE := 40.0
const FLOOR_CONTACT := 0.14 ## m: a hand this close to its floor point is on the floor (the arm braces)
const BRACE_GAIN := 2.2
## Arm IK: the arm's joint angles (the upper arm's flex and swing, the forearm's flex) that put the hand on a point. The ragdoll's own joint frames give the arm's forward kinematics
## (_hand_at); a coordinate descent around the last answer finds the angles (a few evaluations a frame), and they become the arm's spring targets (_reflex_pose).
const IK_STEPS := [10.0, 4.0, 1.5] ## deg
const IK_LIMITS := {"flex": [-60.0, 100.0], "swing": [-100.0, 70.0], "elbow": [0.0, 145.0]}
const ARM_BONES := ["upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r"]
const GUARD_FREQUENCY := 8.0 ## rad/s

var skeleton: Skeleton3D
var simulator: PhysicalBoneSimulator3D
var bodies := {} ## bone name -> PhysicalBone3D
var rig := {} ## bone name -> {"joint_basis": Basis (skeleton space, rest), "parent": bone name, "spec": Dictionary, "z_sign": float}
var final_pose := {} ## bone index -> Transform3D (skeleton space) AFTER the modifiers: Skeleton3D.get_bone_global_pose only holds the animation until the modifiers have run
var curl_strength := 0.6 ## 0 = a limp body only held by its joint limits, 1 = settles curled up (the "k" column is the natural frequency, rad/s)
var curl_pose_strength := 0.45 ## how far towards the fetal pose the limbs are posed when the simulation starts (0 = as animated): a loose curl, the knees about 65 degrees at rest (0.9 was a tight tuck)
var curl_pose_strength_neck := 0.9 ## ... and the neck and head (they stay tucked: a push that finds the head straight whips it back past its limit)
var grabs := 0 ## how many times a hand has held on to a wall (a count, for the tests)
var _holds: Array[Dictionary] = [] # {"joint": PinJoint3D, "left": seconds}
var reach_enabled := true ## false: no hands to the wall or the floor (a comparison for the tests: RAG_NO_REFLEX)
var _ik := {"l": {"target": Vector3.INF, "angles": Vector3(40.0, 0.0, 30.0)}, "r": {"target": Vector3.INF, "angles": Vector3(40.0, 0.0, 30.0)}} ## per side: the point the hand goes to, and the angles (upper flex, upper swing, elbow flex) found for it
var floor_catches := 0 ## how many frames a hand was on the floor catching the fall (for the tests)
var _brace := 0.0 ## 0..1: a hand is on the floor, the arms stiffen
var _lead := "l" ## the leg that is further along the fall
var guard_strength := 1.0 ## 0 = no protective reflex
var _reflex := Vector3.ZERO ## the fall in the body's frame: x forward (+) / backward (-), y towards its right (+) / left (-), z how hard (0..1)
var _facing := Vector3(0.0, 0.0, -1.0) ## the way the character faces when the ragdoll starts (horizontal, world)
var _gate := 1.0
var limp := false ## a dead body: no muscles at all, no reflexes, no curl; it falls and lies as the physics lets it
var _limits_eased := false
var _limp_for := 0.0 ## s since the body touched the floor or came to rest
var _landed_for := 0.0 ## s since the pelvis got down to the floor (0 until it has)
var _start_pelvis_y := 0.0
var _active := false
var _pending_frames := 0
var _pending_velocity := Vector3.ZERO
var _pending_impulse := Vector3.ZERO
var _posed := {}
var _rebuilt := false
var _exceptions: Array[CollisionObject3D] = []
var _start_angles := {}
var _held_modifiers: Array[SkeletonModifier3D] = []
var _time_active := 0.0



const MIXAMO := {"pelvis": "Hips", "spine_01": "Spine", "spine_02": "Spine1", "spine_03": "Spine2", "neck_01": "Neck", "Head": "Head",
		"upperarm_l": "LeftArm", "lowerarm_l": "LeftForeArm", "hand_l": "LeftHand", "thigh_l": "LeftUpLeg", "calf_l": "LeftLeg", "foot_l": "LeftFoot", "ball_l": "LeftToeBase",
		"upperarm_r": "RightArm", "lowerarm_r": "RightForeArm", "hand_r": "RightHand", "thigh_r": "RightUpLeg", "calf_r": "RightLeg", "foot_r": "RightFoot", "ball_r": "RightToeBase"}
var _names := {} ## role (the table's names) -> the skeleton's bone name (the stock rig uses the roles themselves; the parametric humans are Mixamo rigs)
var _roles := {} ## and back


## The names the table's roles have on this skeleton (the roles themselves, else the Mixamo names with the prefix the rig uses).
func _map_names() -> void:
	_names.clear()
	_roles.clear()
	for role: String in MIXAMO:
		if skeleton.find_bone(role) >= 0:
			continue
		for prefix: String in ["mixamorig_", "mixamorig:", "mixamorig"]:
			if skeleton.find_bone(prefix + String(MIXAMO[role])) >= 0:
				_names[role] = prefix + String(MIXAMO[role])
				_roles[prefix + String(MIXAMO[role])] = role
				break


func _skeleton_name(p_role: String) -> String:
	return String(_names.get(p_role, p_role))


func _bone(p_role: String) -> int:
	return skeleton.find_bone(_skeleton_name(p_role))


func _role_of_bone(p_bone_index: int) -> String:
	var name := skeleton.get_bone_name(p_bone_index)
	return String(_roles.get(name, name))

## How much of the protective reflex is on now: 1 while the body falls, fading to 0 (earlier when the body is nearly still: a body that has landed stops reaching).
func _guard_weight() -> float:
	return guard_strength * clampf(1.0 - (_time_active - GUARD_SECONDS) / GUARD_FADE, 0.0, 1.0) * _gate * clampf(1.0 - _landed_for / LANDED_RELEASE, 0.0, 1.0)


## Seconds since the body got down to the floor (0 while it falls).
func lying_seconds() -> float:
	return _limp_for


## Works out the fall: the direction the body goes / leans in the body's frame and the blow's strength, from the bodies' own motion (smoothed).
func _update_reflex(p_delta: float) -> void:
	if not bodies.has("pelvis") or not bodies.has("Head"):
		return
	var pelvis := bodies["pelvis"] as PhysicalBone3D
	var head := bodies["Head"] as PhysicalBone3D
	var velocity := pelvis.linear_velocity
	if _time_active > 0.5 and pelvis.global_position.y < _start_pelvis_y - LANDED_DROP: # (the pelvis is down at the floor: the body has landed, the arms let go)
		_landed_for += p_delta
	if _time_active > 0.4 and (pelvis.global_position.y < _start_pelvis_y - LIMP_DROP or (_time_active > 0.8 and velocity.length() < 0.6)): # (it touches the floor, or has come to rest: the muscles let go)
		_limp_for += p_delta
	if not _limits_eased and _limp_for > SPRAWL_TIME: # (the hips' limit windows sit against the pose the body lands in, so a limp leg stays up where it fell: let the hips go free, the knees keep their limits)
		_limits_eased = true
		for joint_name: String in LIMP_FREE_JOINTS:
			if bodies.has(joint_name):
				for ax: String in ["x", "y", "z"]:
					(bodies[joint_name] as PhysicalBone3D).set("joint_constraints/%s/angular_limit_enabled" % ax, false)
	var lean := head.global_position - pelvis.global_position
	var heading := Vector3(velocity.x, 0.0, velocity.z) * 0.4 + Vector3(lean.x, 0.0, lean.z) * 3.0
	var impact := clampf(velocity.length() / 10.0, 0.0, 1.0)
	var wanted := Vector3(0.0, 0.0, impact)
	if heading.length() > 0.05:
		var direction := heading.normalized()
		wanted = Vector3(direction.dot(_facing), direction.dot(_facing.cross(Vector3.UP)), impact)
	_reflex = _reflex.lerp(wanted, 0.25)
	if bodies.has("foot_l") and bodies.has("foot_r") and heading.length() > 0.05:
		var way := heading.normalized()
		_lead = "l" if (bodies["foot_l"] as PhysicalBone3D).global_position.dot(way) >= (bodies["foot_r"] as PhysicalBone3D).global_position.dot(way) else "r"
	_gate = 1.0 if _time_active < 0.5 else clampf((velocity.length() - 0.4) / 1.0, 0.0, 1.0)


## The hands reach for a wall in the way of the fall and hold on to it (see REACH_DISTANCE).
func _update_reach(p_delta: float) -> void:
	_ik_clear() # (the targets are set again below while there is something to reach)
	for hold: Dictionary in _holds.duplicate():
		hold["left"] = float(hold["left"]) - p_delta
		if float(hold["left"]) <= 0.0 or _time_active > GRAB_WINDOW + GRAB_HOLD + 1.0:
			if is_instance_valid(hold["joint"]):
				(hold["joint"] as Node).queue_free()
			_holds.erase(hold)
	if _time_active > GRAB_WINDOW or not reach_enabled or not bodies.has("spine_03") or not bodies.has("pelvis"):
		return
	var chest := bodies["spine_03"] as PhysicalBone3D
	var velocity := (bodies["pelvis"] as PhysicalBone3D).linear_velocity
	var heading := Vector3(velocity.x, 0.0, velocity.z)
	var lean := (bodies["Head"] as PhysicalBone3D).global_position - (bodies["pelvis"] as PhysicalBone3D).global_position
	heading += Vector3(lean.x, 0.0, lean.z) * 2.0
	var falling := velocity.y < -0.8 and _height_above_ground(chest.global_position) > 0.7 # (dropping off an edge: it reaches back for the face it left)
	if (heading.length() < 0.5 and not falling) or _holds.size() >= 2:
		return
	var direction := heading.normalized() if heading.length() >= 0.5 else Vector3.ZERO
	var excluded: Array[RID] = []
	for body_name: String in bodies:
		excluded.append((bodies[body_name] as PhysicalBone3D).get_rid())
	for exception in _exceptions:
		if is_instance_valid(exception):
			excluded.append(exception.get_rid())
	var candidates: Array[Vector3] = []
	if direction != Vector3.ZERO:
		candidates.append(direction)
	if falling: # (and the faces to the sides of a straight drop)
		if direction != Vector3.ZERO:
			candidates.append(-direction)
			candidates.append((-direction + Vector3.DOWN).normalized()) # (back and down: the top of the ledge it fell off)
		else:
			candidates.append_array([Vector3.FORWARD, Vector3.BACK, Vector3.LEFT, Vector3.RIGHT])
	var found := {}
	var reach_up := 0.0
	for candidate in candidates:
		var query := PhysicsRayQueryParameters3D.create(chest.global_position, chest.global_position + candidate * (REACH_DISTANCE * 1.3 if candidate.y < 0.0 else REACH_DISTANCE), 1)
		query.exclude = excluded
		var hit := skeleton.get_world_3d().direct_space_state.intersect_ray(query)
		var is_ledge_top: bool = candidate.y < 0.0 and not hit.is_empty() and (hit["position"] as Vector3).y > chest.global_position.y - _height_above_ground(chest.global_position) + 0.5 # (a surface well above the ground under the body: a ledge, not the floor)
		if not hit.is_empty() and (absf((hit["normal"] as Vector3).y) <= 0.6 or is_ledge_top):
			found = hit
			reach_up = 0.35 if (candidate != direction and candidate.y >= 0.0) else 0.0 # (a face it is falling away from is held above the chest)
			break
	if found.is_empty():
		if direction != Vector3.ZERO:
			_reach_floor(chest, direction, excluded, p_delta)
		return
	_brace = move_toward(_brace, 0.0, p_delta * 4.0)
	var wall_point: Vector3 = (found["position"] as Vector3) + Vector3.UP * reach_up
	var wall_normal: Vector3 = found["normal"]
	var sideways := wall_normal.cross(Vector3.UP).normalized() * 0.22
	for hand_role in ["hand_l", "hand_r"]:
		var already := false
		for hold: Dictionary in _holds:
			already = already or hold["hand"] == hand_role
		if already or not bodies.has(hand_role):
			continue
		var hand := bodies[hand_role] as PhysicalBone3D
		var target := wall_point + wall_normal * 0.03 + (sideways if hand_role == "hand_l" else -sideways)
		_ik_set("l" if hand_role == "hand_l" else "r", target)
		var gap := target - hand.global_position
		if gap.length() < GRAB_DISTANCE:
			var joint := PinJoint3D.new()
			skeleton.add_child(joint)
			joint.global_position = hand.global_position
			joint.node_a = joint.get_path_to(hand)
			joint.node_b = joint.get_path_to(found["collider"] as Node)
			_holds.append({"joint": joint, "left": GRAB_HOLD, "hand": hand_role})
			grabs += 1
		else:
			hand.apply_central_impulse(gap.normalized() * REACH_FORCE * p_delta)


## The legs' catch: on for the first LEG_SECONDS while the pelvis is high.
func _leg_weight() -> float:
	if not bodies.has("pelvis") or _height_above_ground((bodies["pelvis"] as PhysicalBone3D).global_position) < LEG_MIN_PELVIS:
		return 0.0
	return guard_strength * clampf(1.0 - (_time_active - LEG_SECONDS) / LEG_FADE, 0.0, 1.0) * _gate


## How far above the ground a point is (a ray down; 99 m when there is none within 30 m).
func _height_above_ground(p_point: Vector3) -> float:
	var query := PhysicsRayQueryParameters3D.create(p_point + Vector3.UP * 0.2, p_point + Vector3.DOWN * 30.0, 1)
	var excluded: Array[RID] = []
	for body_name: String in bodies:
		excluded.append((bodies[body_name] as PhysicalBone3D).get_rid())
	for exception in _exceptions:
		if is_instance_valid(exception):
			excluded.append(exception.get_rid())
	query.exclude = excluded
	var found := skeleton.get_world_3d().direct_space_state.intersect_ray(query)
	return p_point.y - (found["position"] as Vector3).y if not found.is_empty() else 99.0


func _reflex_leg_pose(p_bone: String) -> Array:
	var kind := "thigh" if p_bone.begins_with("thigh") else "calf"
	var mine := "l" if p_bone.ends_with("_l") else "r"
	var is_lead := mine == _lead
	var forward := maxf(_reflex.x, 0.0)
	var back := maxf(-_reflex.x, 0.0)
	var sideways := absf(_reflex.y)
	var near := sideways if (_reflex.y > 0.0) == (mine == "r") else 0.0 # (the right leg is on the side of +y)
	var far := sideways - near
	var total := forward + back + sideways
	if total < 0.05:
		return LEG_REFLEX["trail_forward"][kind]
	var pose := Vector3.ZERO
	pose += _pose_vector(LEG_REFLEX["lead_forward" if is_lead else "trail_forward"][kind]) * (forward / total)
	pose += _pose_vector(LEG_REFLEX["lead_back" if is_lead else "trail_back"][kind]) * (back / total)
	pose += _pose_vector(LEG_REFLEX["side_near"][kind]) * (near / total)
	pose += _pose_vector(LEG_REFLEX["side_far"][kind]) * (far / total)
	return [pose.x, pose.y, pose.z]


func _pose_vector(p_pose: Array) -> Vector3:
	return Vector3(p_pose[0], p_pose[1], p_pose[2])


## The hands go to the floor (nothing is pinned: the arms take the weight like props): each arm whose shoulder is within an arm's length of the floor puts its hand on the floor just ahead
## of the shoulder (the arm IK finds the angles; a little impulse helps it); `_brace` stiffens the arms once a hand is down.
func _reach_floor(p_chest: PhysicalBone3D, p_direction: Vector3, p_excluded: Array[RID], p_delta: float) -> void:
	var sideways := p_direction.cross(Vector3.UP).normalized() * 0.2
	var down := 0.0
	var space := skeleton.get_world_3d().direct_space_state
	for hand_role in ["hand_l", "hand_r"]:
		if not bodies.has(hand_role):
			continue
		var side := "l" if hand_role == "hand_l" else "r"
		var upper_name := "upperarm_" + side
		var arm_reach := float(rig[upper_name]["length"]) + float(rig["lowerarm_" + side]["length"])
		var shoulder := (bodies[upper_name] as PhysicalBone3D).global_position
		var query := PhysicsRayQueryParameters3D.create(shoulder, shoulder + Vector3.DOWN * 3.0, 1)
		query.exclude = p_excluded
		var found := space.intersect_ray(query)
		if found.is_empty() or (found["normal"] as Vector3).y < 0.6 or shoulder.y - (found["position"] as Vector3).y > arm_reach * 1.8:
			continue
		var target: Vector3 = (found["position"] as Vector3) + Vector3.UP * 0.05 + p_direction * 0.2 + (sideways if side == "r" else -sideways) * 0.5
		_ik_set(side, target)
		var hand := bodies[hand_role] as PhysicalBone3D
		var gap := target - hand.global_position
		if gap.length() < FLOOR_CONTACT:
			down = 1.0
			floor_catches += 1
		else:
			hand.apply_central_impulse(gap.normalized() * FLOOR_REACH_FORCE * p_delta)
	_brace = move_toward(_brace, down, p_delta * 8.0)


## The rotation of a joint for flex `p_flex` and swing `p_swing` (deg), twist 0, as the pose code builds it.
func _joint_rotation(p_flex: float, p_swing: float, p_z_sign: float) -> Basis:
	var vector := Vector3(deg_to_rad(p_flex), 0.0, deg_to_rad(p_swing) * p_z_sign)
	return Basis(Quaternion(vector.normalized(), vector.length())) if vector.length() > 0.0001 else Basis.IDENTITY


## Where the hand of `p_side` ("l" / "r") is for these angles, from the chest's present turn (world).
func _hand_at(p_side: String, p_upper_flex: float, p_upper_swing: float, p_elbow: float) -> Vector3:
	var upper_name := "upperarm_" + p_side
	var lower_name := "lowerarm_" + p_side
	var skeleton_basis := skeleton.global_transform.basis.orthonormalized()
	var chest := bodies["spine_03"] as PhysicalBone3D
	var chest_rest := skeleton_basis * (rig["spine_03"]["rest_pose"] as Transform3D).basis
	var chest_turn := chest.global_transform.basis.orthonormalized() * chest_rest.inverse()
	var upper: Dictionary = rig[upper_name]
	var lower: Dictionary = rig[lower_name]
	var upper_joint: Basis = skeleton_basis * (upper["joint_basis"] as Basis)
	var lower_joint: Basis = skeleton_basis * (lower["joint_basis"] as Basis)
	var upper_rotation := _joint_rotation(p_upper_flex, p_upper_swing, upper["z_sign"])
	var lower_rotation := _joint_rotation(p_elbow, 0.0, lower["z_sign"])
	var shoulder := (bodies[upper_name] as PhysicalBone3D).global_position
	var upper_direction := chest_turn * (upper_joint * (upper_rotation * Vector3.UP))
	var elbow := shoulder + upper_direction * float(upper["length"])
	var lower_direction := chest_turn * ((upper_joint * upper_rotation * upper_joint.inverse()) * (lower_joint * (lower_rotation * Vector3.UP)))
	return elbow + lower_direction * float(lower["length"])


func _ik_set(p_side: String, p_target: Vector3) -> void:
	(_ik[p_side] as Dictionary)["target"] = p_target


func _ik_clear() -> void:
	for side: String in _ik:
		(_ik[side] as Dictionary)["target"] = Vector3.INF


## One coordinate-descent pass (three step sizes) for every arm that has a target.
func _ik_update() -> void:
	if not bodies.has("spine_03"):
		return
	for side: String in _ik:
		var entry: Dictionary = _ik[side]
		if entry["target"] == Vector3.INF:
			continue
		var angles: Vector3 = entry["angles"]
		var best := (_hand_at(side, angles.x, angles.y, angles.z) - (entry["target"] as Vector3)).length()
		for step: float in IK_STEPS:
			for axis in 3:
				for direction in [-1.0, 1.0]:
					var trial := angles
					trial[axis] += direction * step
					var limits: Array = IK_LIMITS["flex" if axis == 0 else ("swing" if axis == 1 else "elbow")]
					trial[axis] = clampf(trial[axis], limits[0], limits[1])
					var error := (_hand_at(side, trial.x, trial.y, trial.z) - (entry["target"] as Vector3)).length()
					if error < best:
						best = error
						angles = trial
		entry["angles"] = angles
		entry["error"] = best


## Debug: the forward kinematics against the real hand (the ragdoll's own joint angles).
func ik_check() -> String:
	var out := ""
	var angles := joint_angles()
	for side in ["l", "r"]:
		var upper: Vector3 = angles.get("upperarm_" + side, Vector3.ZERO)
		var lower: Vector3 = angles.get("lowerarm_" + side, Vector3.ZERO)
		var predicted := _hand_at(side, upper.x, upper.z, lower.x)
		var actual := (bodies["hand_" + side] as PhysicalBone3D).global_position
		out += "%s: predicted %s actual %s error %.3f; " % [side, predicted.snappedf(0.01), actual.snappedf(0.01), predicted.distance_to(actual)]
	return out


func _reflex_pose(p_bone: String) -> Array:
	var kind := "upper" if p_bone.begins_with("upperarm") else "lower"
	var ik_entry: Dictionary = _ik["r" if p_bone.ends_with("_r") else "l"]
	if ik_entry["target"] != Vector3.INF: # (a point to reach: the arm's own angles for it)
		var ik_angles: Vector3 = ik_entry["angles"]
		return [ik_angles.x, 0.0, ik_angles.y] if kind == "upper" else [ik_angles.z, 0.0, 0.0]
	var side := 1.0 if p_bone.ends_with("_r") else -1.0
	var forward := maxf(_reflex.x, 0.0)
	var back := maxf(-_reflex.x, 0.0)
	var sideways := absf(_reflex.y)
	var near := sideways if _reflex.y * side > 0.0 else 0.0
	var far := sideways if _reflex.y * side < 0.0 else 0.0
	var total := forward + back + near + far
	var cover: Array = REFLEX["cover"][kind]
	if total < 0.05:
		return cover
	var brace := Vector3.ZERO
	for entry in [[forward, "forward"], [back, "back"], [near, "near"], [far, "far"]]:
		var pose: Array = REFLEX[entry[1]][kind]
		brace += Vector3(pose[0], pose[1], pose[2]) * (float(entry[0]) / total)
	var hard := clampf(0.1 + 0.9 * _reflex.z * _reflex.z, 0.0, 1.0) # (a slow fall catches itself; only a hard blow goes all to the head)
	var mixed := brace.lerp(Vector3(cover[0], cover[1], cover[2]), hard)
	return [mixed.x, mixed.y, mixed.z]


func is_active() -> bool:
	return _active


## Builds the bodies and joints under `p_skeleton`. `p_exceptions` are the bodies the ragdoll must not collide with (the player's own capsule).
func build(p_skeleton: Skeleton3D, p_exceptions: Array[CollisionObject3D] = []) -> bool:
	skeleton = p_skeleton
	_map_names()
	_exceptions = p_exceptions
	simulator = PhysicalBoneSimulator3D.new()
	simulator.name = "RagdollSimulator"
	skeleton.add_child(simulator)
	skeleton.skeleton_updated.connect(_cache_final_pose)
	var frame := _rest_frame()
	if frame.is_empty():
		return false
	var bodied: Dictionary = {}
	for spec: Dictionary in BONES:
		var bone_index := _bone(String(spec["bone"]))
		if bone_index < 0:
			continue
		bodied[String(spec["bone"])] = true
	for spec: Dictionary in BONES:
		var bone_name := String(spec["bone"])
		var bone_index := _bone(bone_name)
		if bone_index < 0:
			continue
		var body := PhysicalBone3D.new()
		body.name = "Ragdoll_" + bone_name
		body.bone_name = _skeleton_name(bone_name)
		simulator.add_child(body)
		body.mass = float(spec["mass"])
		body.friction = 1.0
		body.bounce = 0.0
		body.linear_damp_mode = PhysicalBone3D.DAMP_MODE_REPLACE
		body.linear_damp = LINEAR_DAMP
		body.angular_damp_mode = PhysicalBone3D.DAMP_MODE_REPLACE
		body.angular_damp = ANGULAR_DAMP
		var rest: Transform3D = skeleton.get_bone_global_rest(bone_index)
		var direction := _bone_direction(bone_name, spec, rest)
		var length := _bone_length(bone_name, spec, rest)
		var shape := CollisionShape3D.new()
		var capsule := CapsuleShape3D.new()
		capsule.radius = float(spec["radius"])
		capsule.height = maxf(length, capsule.radius * 2.0 + 0.01)
		shape.shape = capsule
		var local_direction := rest.basis.inverse() * direction
		shape.transform = Transform3D(Basis(Quaternion(Vector3.UP, local_direction)), local_direction * length * 0.5)
		if spec.has("root"): # the pelvis: a wide body centred a little above the hip joint
			var box := BoxShape3D.new()
			box.size = Vector3(0.34, 0.2, 0.22)
			shape.shape = box
			shape.transform = Transform3D(Basis.IDENTITY, rest.basis.inverse() * Vector3(0.0, 0.05, 0.0))
		body.add_child(shape)
		for exception in p_exceptions:
			body.add_collision_exception_with(exception)
		if spec.has("root"):
			body.joint_type = PhysicalBone3D.JOINT_TYPE_NONE
			bodies[bone_name] = body
			continue
		_set_joint(body, spec, rest, direction, frame, bone_name, length)
		bodies[bone_name] = body
	return true


## Up / forward / left of the rig, from the rest pose (the bones' own orientation does not matter).
func _rest_frame() -> Dictionary:
	var thigh_l := _bone("thigh_l")
	var thigh_r := _bone("thigh_r")
	var foot_l := _bone("foot_l")
	var ball_l := _bone("ball_l")
	if thigh_l < 0 or thigh_r < 0 or foot_l < 0 or ball_l < 0:
		return {}
	var left: Vector3 = skeleton.get_bone_global_rest(thigh_l).origin - skeleton.get_bone_global_rest(thigh_r).origin
	left = Vector3(left.x, 0.0, left.z).normalized()
	var forward: Vector3 = skeleton.get_bone_global_rest(ball_l).origin - skeleton.get_bone_global_rest(foot_l).origin
	forward = Vector3(forward.x, 0.0, forward.z).normalized()
	return {"up": Vector3.UP, "forward": forward, "left": left}


func _bone_direction(p_bone: String, p_spec: Dictionary, p_rest: Transform3D) -> Vector3:
	if p_spec.has("child"):
		var child := _bone(String(p_spec["child"]))
		if child >= 0:
			var to_child: Vector3 = skeleton.get_bone_global_rest(child).origin - p_rest.origin
			if to_child.length() > 0.001:
				return to_child.normalized()
	if p_bone.begins_with("hand"):
		var out := Vector3.RIGHT if p_bone.ends_with("_l") else Vector3.LEFT
		return out
	return Vector3.UP


func _bone_length(_p_bone: String, p_spec: Dictionary, p_rest: Transform3D) -> float:
	if p_spec.has("child"):
		var child := _bone(String(p_spec["child"]))
		if child >= 0:
			return maxf((skeleton.get_bone_global_rest(child).origin - p_rest.origin).length(), 0.05)
	return float(p_spec.get("length", 0.15))


func _target(p_name: String, p_frame: Dictionary, p_bone: String) -> Vector3:
	var left_side := p_bone.ends_with("_l")
	match p_name:
		"fwd":
			return p_frame["forward"]
		"back":
			return -(p_frame["forward"] as Vector3)
		"up":
			return Vector3.UP
		"out":
			return p_frame["left"] if left_side else -(p_frame["left"] as Vector3)
		_:
			return p_frame["left"]


func _set_joint(p_body: PhysicalBone3D, p_spec: Dictionary, p_rest: Transform3D, p_direction: Vector3, p_frame: Dictionary, p_bone: String, p_length: float) -> void:
	p_body.joint_type = PhysicalBone3D.JOINT_TYPE_6DOF if SOLVER_JOINTS else PhysicalBone3D.JOINT_TYPE_PIN # 6DOF: the physics engine holds the limits; PIN: a ball joint held by step()
	var flex_target := _target(String(p_spec["flex"]), p_frame, p_bone)
	var swing_target := _target(String(p_spec["swing"]), p_frame, p_bone)
	var axis_x := p_direction.cross(flex_target)
	if axis_x.length() < 0.2: # the bone points along its flex target (a foot's toes, an arm held forward): bend about the sideways axis instead
		axis_x = p_direction.cross(Vector3.UP)
	axis_x = axis_x.normalized()
	var axis_z := axis_x.cross(p_direction).normalized()
	var joint_basis := Basis(axis_x, p_direction, axis_z)
	# positive z turns the bone towards -x: flip when that is away from the swing target, so that "swing" is positive towards it
	var z_sign := 1.0 if (-axis_x).dot(swing_target) >= 0.0 else -1.0
	var radius := float(p_spec["radius"])
	var inertia := float(p_spec["mass"]) * (p_length * p_length / 3.0 + radius * radius * 0.25) # a rod about its end
	var axial := float(p_spec["mass"]) * radius * radius * 0.5 # about its own axis (twist): a thin limb has little
	if SOLVER_JOINTS:
		p_body.joint_offset = Transform3D(p_rest.basis.inverse() * joint_basis, Vector3.ZERO)
		for linear in ["x", "y", "z"]: # the joints do not pull apart
			p_body.set("joint_constraints/%s/linear_limit_enabled" % linear, true)
			p_body.set("joint_constraints/%s/linear_limit_upper" % linear, 0.0)
			p_body.set("joint_constraints/%s/linear_limit_lower" % linear, 0.0)
	rig[p_bone] = {"joint_basis": joint_basis, "spec": p_spec, "z_sign": z_sign, "rest_pose": p_rest, "inertia": inertia, "axial": axial, "length": p_length}


## One physics frame of the "muscles": the joint's angles (child relative to its parent body, in the joint's frame) are pushed back inside the human range by a
## stiff spring, and pulled towards the curled rest pose by a soft one, both damped by the joint's angular velocity. Gains come from the limb's inertia
## (frequency and damping ratio), so a hand and a thigh are equally stable.
func step(p_delta: float) -> void:
	if _pending_frames > 0:
		_pending_frames -= 1
		if _pending_frames == 0:
			_begin_simulation()
		return
	if not _active:
		return
	_time_active += p_delta
	_update_reflex(p_delta)
	_update_reach(p_delta)
	_ik_update()
	if _time_active > SETTLE_AFTER:
		var settle := clampf((_time_active - SETTLE_AFTER) / SETTLE_RAMP, 0.0, 1.0)
		for settling_name: String in bodies:
			var settling := bodies[settling_name] as PhysicalBone3D
			settling.linear_damp = lerpf(LINEAR_DAMP, SETTLE_LINEAR_DAMP, settle)
			settling.angular_damp = lerpf(ANGULAR_DAMP, SETTLE_ANGULAR_DAMP, settle)
	var skeleton_basis := skeleton.global_transform.basis.orthonormalized()
	for bone_name: String in rig:
		var entry: Dictionary = rig[bone_name]
		var spec: Dictionary = entry["spec"]
		var child: PhysicalBone3D = bodies[bone_name]
		var parent_name := _body_parent_name(bone_name)
		if parent_name == "":
			continue
		var parent: PhysicalBone3D = bodies[parent_name]
		var child_rest_world := skeleton_basis * (entry["rest_pose"] as Transform3D).basis
		var parent_rest_world := skeleton_basis * (rig[parent_name]["rest_pose"] as Transform3D).basis if rig.has(parent_name) else skeleton_basis * skeleton.get_bone_global_rest(_bone(parent_name)).basis
		var child_turn := child.global_transform.basis.orthonormalized() * child_rest_world.inverse()
		var parent_turn := parent.global_transform.basis.orthonormalized() * parent_rest_world.inverse()
		var joint_world: Basis = skeleton_basis * (entry["joint_basis"] as Basis)
		var in_joint: Basis = joint_world.inverse() * (parent_turn.inverse() * child_turn) * joint_world
		var decomposed := decompose(in_joint)
		var z_sign: float = entry["z_sign"]
		var angle := Vector3(decomposed.x, decomposed.y, decomposed.z * z_sign)
		var lateral_inertia: float = entry["inertia"]
		var relative_spin: Vector3 = joint_world.inverse() * (child.angular_velocity - parent.angular_velocity)
		var change := Vector3.ZERO # rad/s added to the child's spin, in the joint frame (x flex, y twist, z raw swing)
		var limits: Array = [spec["x"], spec["y"], spec["z"]]
		var fetal: Array = spec["fetal"]
		var tone := lerpf(1.0, TONE_FLOOR, clampf(maxf(_time_active - TONE_HOLD, _landed_for) / TONE_FADE, 0.0, 1.0))
		if bone_name in ARM_BONES: # the arms do not stay curled across the chest: as the tone fades their target goes to a relaxed arm (hanging at the side, the elbow a little bent)
			var relaxed: Array = ARM_LYING["upper" if bone_name.begins_with("upperarm") else "lower"]
			var relax := clampf(maxf(_time_active - TONE_HOLD, _landed_for) / TONE_FADE, 0.0, 1.0)
			fetal = [lerpf(float(fetal[0]), float(relaxed[0]), relax), lerpf(float(fetal[1]), float(relaxed[1]), relax), lerpf(float(fetal[2]), float(relaxed[2]), relax)]
		var relax_amount := clampf(maxf(_time_active - TONE_HOLD, _landed_for) / TONE_FADE, 0.0, 1.0)
		if not bone_name in ARM_BONES: # the rest of the body unwinds from the tight ball to a loose half-curl (a ball is not how a limp body lies)
			fetal = [float(fetal[0]) * lerpf(1.0, LOOSE_CURL, relax_amount), float(fetal[1]), float(fetal[2]) * lerpf(1.0, LOOSE_CURL, relax_amount)]
		var curl := float(spec["k"]) * curl_strength * maxf(tone, ARM_TONE_FLOOR if bone_name in ARM_BONES else 0.0)
		curl = maxf(curl, (ARM_RELAX_FREQUENCY if bone_name in ARM_BONES else LOOSE_FREQUENCY) * relax_amount)
		var stir := clampf(maxf(_time_active - TONE_HOLD, _landed_for) / TONE_FADE, 0.0, 1.0) * STIR_DEGREES * sin(_time_active * STIR_RATE + float(bone_name.hash() % 628) * 0.01)
		var twist_target := 0.0
		if bone_name in ["spine_02", "spine_03"]:
			stir += clampf(_landed_for / TONE_FADE, 0.0, 1.0) * BREATH_DEGREES * sin(_time_active * BREATH_RATE)
		elif bone_name == "neck_01":
			twist_target = clampf(_landed_for / TONE_FADE, 0.0, 1.0) * HEAD_TURN_DEGREES * (1.0 if _facing.x + _facing.z >= 0.0 else -1.0)
		var guard := 0.0
		var guard_target: Array = fetal
		var guard_frequency := GUARD_FREQUENCY
		if bone_name in ARM_BONES:
			guard = _guard_weight()
			guard_frequency = GUARD_FREQUENCY * (1.0 + (BRACE_GAIN - 1.0) * _brace)
			if guard > 0.0:
				guard_target = _reflex_pose(bone_name)
		elif bone_name in LEG_BONES:
			guard = _leg_weight()
			guard_frequency = LEG_FREQUENCY
			if guard > 0.0:
				guard_target = _reflex_leg_pose(bone_name)
		if guard > 0.0:
			curl = lerpf(curl, guard_frequency, guard)
		var sprawl := 0.0 # (the body touches the floor: for a moment the limbs go to an open pose, so they do not lie folded under the body, then everything lets go)
		if _limp_for > 0.0:
			sprawl = clampf(_limp_for / 0.08, 0.0, 1.0) * (1.0 - clampf((_limp_for - SPRAWL_TIME) / 0.1, 0.0, 1.0))
		if sprawl > 0.0:
			var open: Array = fetal
			if bone_name in ARM_BONES:
				open = ARM_LYING["upper" if bone_name.begins_with("upperarm") else "lower"]
			else:
				open = [float(fetal[0]) * SPRAWL_CURL, float(fetal[1]), float(fetal[2]) * SPRAWL_CURL]
			fetal = [lerpf(float(fetal[0]), float(open[0]), sprawl), lerpf(float(fetal[1]), float(open[1]), sprawl), lerpf(float(fetal[2]), float(open[2]), sprawl)]
			guard_target = fetal
			curl = lerpf(curl, SPRAWL_FREQUENCY, sprawl)
			if guard > 0.0:
				curl = SPRAWL_FREQUENCY
		curl *= lerpf(1.0, LIMP_FLOOR, clampf((_limp_for - SPRAWL_TIME) / LIMP_TIME, 0.0, 1.0)) # (once the body touches the floor every muscle lets go: it lies limp and the limbs fall where gravity puts them)
		if limp:
			curl = 0.0
		for axis in 3:
			var lower := float((limits[axis] as Array)[0])
			var upper := float((limits[axis] as Array)[1])
			var sign_axis := z_sign if axis == 2 else 1.0
			var value := angle[axis] - (float(entry["twist_neutral"]) if axis == 1 else 0.0)
			value = wrapf(value, -180.0, 180.0) if axis == 1 else value
			var spin := relative_spin[axis] * sign_axis # rad/s in the semantic direction
			var error := 0.0
			var frequency := 0.0
			var damping_ratio := 1.0
			if SOLVER_JOINTS and (value > upper or value < lower):
				pass # the solver holds the limits
			elif value > upper:
				error = deg_to_rad(upper - value)
				frequency = LIMIT_FREQUENCY
			elif value < lower:
				error = deg_to_rad(lower - value)
				frequency = LIMIT_FREQUENCY
			elif curl > 0.0:
				error = deg_to_rad(clampf(lerpf(float(fetal[axis]), float(guard_target[axis]), guard) + (stir if axis == 0 else (twist_target if axis == 1 else 0.0)), lower, upper) - value)
				frequency = curl
				damping_ratio = CURL_DAMPING
			# an implicit spring-damper (stable at any stiffness): the new spin change for an error and the relative spin
			var stiffness := frequency * frequency
			var damping := 2.0 * damping_ratio * frequency if frequency > 0.0 else JOINT_FRICTION
			var delta := (stiffness * error - damping * spin) * p_delta / (1.0 + damping * p_delta + stiffness * p_delta * p_delta)
			change[axis] = delta * sign_axis
		var world_change: Vector3 = (joint_world * change).limit_length(MAX_SPIN_CHANGE)
		var parent_inertia: float = float(rig[parent_name]["inertia"]) if rig.has(parent_name) else PELVIS_INERTIA
		child.angular_velocity += world_change
		parent.angular_velocity -= world_change * minf(lateral_inertia / parent_inertia, 1.0) # (the reaction: what the child gained the heavier parent loses a share of)


func _body_parent_name(p_bone: String) -> String:
	var parent := skeleton.get_bone_parent(_bone(p_bone))
	while parent >= 0:
		if bodies.has(_role_of_bone(parent)):
			return _role_of_bone(parent)
		parent = skeleton.get_bone_parent(parent)
	return ""


## A torque impulse as a couple of equal and opposite impulses either side of the body's origin (PhysicalBone3D has no torque call).
func _apply_torque_impulse(p_body: PhysicalBone3D, p_angular_impulse: Vector3) -> void:
	var magnitude := p_angular_impulse.length()
	if magnitude < 0.00001:
		return
	var axis := p_angular_impulse / magnitude
	var arm := axis.cross(Vector3.UP)
	if arm.length() < 0.2:
		arm = axis.cross(Vector3.RIGHT)
	arm = arm.normalized()
	var push := axis.cross(arm)
	var lever := 0.15
	var impulse := push * (magnitude / (2.0 * lever))
	p_body.apply_impulse(impulse, arm * lever)
	p_body.apply_impulse(-impulse, -arm * lever)


## Switches the skeleton to the physics: the other modifiers (foot IK, look, grips) are paused, the bodies start from the current animated pose with
## `p_velocity` (the character's velocity) and the impulse `p_impulse` on the chest.
func start(p_velocity: Vector3 = Vector3.ZERO, p_impulse: Vector3 = Vector3.ZERO) -> void:
	if _active or _pending_frames > 0 or simulator == null:
		return
	var start_angles := joint_angles()
	for bone_name: String in rig:
		(rig[bone_name] as Dictionary)["twist_neutral"] = (start_angles.get(bone_name, Vector3.ZERO) as Vector3).y # (the standing pose is the neutral twist: the rig's rest pose has its own bone roll)
	_held_modifiers.clear()
	for child in skeleton.get_children():
		if child is SkeletonModifier3D and child != simulator and (child as SkeletonModifier3D).active and not child.has_method(&"move_last"): # (the cloth solvers' pose taps keep reading the final pose: the clothes follow the ragdoll)
			(child as SkeletonModifier3D).active = false
			_held_modifiers.append(child)
	_start_angles = start_angles
	if limp:
		curl_strength = 0.0
		curl_pose_strength = 0.0
		guard_strength = 0.0
		reach_enabled = false
	if OS.get_environment("RAG_NO_REFLEX") != "": # (the tests compare a fall with and without the reflexes)
		guard_strength = 0.0
		reach_enabled = false
	if OS.get_environment("RAG_POSE") != "": # (a sweep of how curled the body starts)
		curl_pose_strength = float(OS.get_environment("RAG_POSE"))
	if OS.get_environment("RAG_CURL") != "":
		curl_strength = float(OS.get_environment("RAG_CURL"))
	_facing = _horizontal_facing()
	var first_velocity := p_velocity + p_impulse / 78.0 # (the body's mass: the speed the blow is about to give it)
	var first_heading := Vector3(first_velocity.x, 0.0, first_velocity.z)
	_reflex = Vector3(0.0, 0.0, clampf(first_velocity.length() / 10.0, 0.0, 1.0))
	if first_heading.length() > 0.3:
		var first_direction := first_heading.normalized()
		_reflex = Vector3(first_direction.dot(_facing), first_direction.dot(_facing.cross(Vector3.UP)), _reflex.z)
	_gate = 1.0
	_landed_for = 0.0
	_limp_for = 0.0
	_limits_eased = false
	_start_pelvis_y = (bodies["pelvis"] as PhysicalBone3D).global_position.y if bodies.has("pelvis") else 1.0
	_posed = start_angles
	if curl_pose_strength > 0.0:
		_posed = _pose_curled(start_angles)
	_pending_velocity = p_velocity
	_pending_impulse = p_impulse
	_pending_frames = START_DELAY_FRAMES # (the bodies follow the skeleton once the modifiers have run: they have to be at the curled pose when the simulation starts; call step() every physics frame)


## The way the character faces, from its feet (a foot points forward): horizontal, in the world.
func _horizontal_facing() -> Vector3:
	var foot := _bone("foot_l")
	var ball := _bone("ball_l")
	var forward := skeleton.global_transform.basis.z
	if foot >= 0 and ball >= 0:
		forward = skeleton.global_transform.basis * (skeleton.get_bone_global_pose(ball).origin - skeleton.get_bone_global_pose(foot).origin)
	forward.y = 0.0
	return forward.normalized() if forward.length() > 0.001 else Vector3(0.0, 0.0, -1.0)


func _begin_simulation() -> void:
	_time_active = 0.0
	if REBUILD_AT_START and not _rebuilt:
		_rebuilt = true # the joints are made again NOW, with the skeleton in the curled pose, and the simulation starts a few frames later
		simulator.queue_free()
		bodies.clear()
		final_pose.clear()
		var saved := _posed
		var neutrals := {}
		for bone_name: String in rig:
			neutrals[bone_name] = (rig[bone_name] as Dictionary)["twist_neutral"]
		if skeleton.skeleton_updated.is_connected(_cache_final_pose):
			skeleton.skeleton_updated.disconnect(_cache_final_pose)
		rig.clear()
		build(skeleton, _exceptions)
		_posed = saved
		for bone_name: String in rig:
			(rig[bone_name] as Dictionary)["twist_neutral"] = neutrals.get(bone_name, 0.0)
		_pending_frames = START_DELAY_FRAMES
		return
	_active = true
	if SOLVER_JOINTS:
		for bone_name: String in rig:
			_apply_limits(bone_name, _posed.get(bone_name, Vector3.ZERO))
	simulator.physical_bones_start_simulation()
	for bone_name: String in bodies:
		var body: PhysicalBone3D = bodies[bone_name]
		body.linear_velocity = _pending_velocity
	if _pending_impulse != Vector3.ZERO and bodies.has("spine_03"):
		# a blow moves the whole body, not one segment (all of it on the 10 kg chest whipped the limbs at 3 times the hit's speed): IMPULSE_SPREAD of it is shared by mass
		var total_mass := 0.0
		for bone_name: String in bodies:
			total_mass += (bodies[bone_name] as PhysicalBone3D).mass
		for bone_name: String in bodies:
			var part := bodies[bone_name] as PhysicalBone3D
			part.apply_central_impulse(_pending_impulse * IMPULSE_SPREAD * part.mass / total_mass)
		(bodies["spine_03"] as PhysicalBone3D).apply_central_impulse(_pending_impulse * (1.0 - IMPULSE_SPREAD))


func stop() -> void:
	if not _active:
		return
	_active = false
	simulator.physical_bones_stop_simulation()
	for modifier in _held_modifiers:
		modifier.active = true
	_held_modifiers.clear()


## Joint angles in degrees {bone: Vector3(flex, twist, swing)} read from the current pose (child rotation relative to its parent body, in the joint's frame,
## swing in the same sign as the limits). For the tests: they must stay inside the limits.
func joint_angles() -> Dictionary:
	var out := {}
	for bone_name: String in rig:
		var entry: Dictionary = rig[bone_name]
		var spec: Dictionary = entry["spec"]
		var child_index := _bone(bone_name)
		var parent_index := _body_parent(child_index)
		if parent_index < 0:
			continue
		var child_now := pose_of(child_index).basis
		var parent_now := pose_of(parent_index).basis
		var child_rest: Basis = (entry["rest_pose"] as Transform3D).basis
		var parent_rest := skeleton.get_bone_global_rest(parent_index).basis
		var child_turn := child_now * child_rest.inverse()
		var parent_turn := parent_now * parent_rest.inverse()
		var relative := parent_turn.inverse() * child_turn # skeleton space, since the rest pose
		var joint_basis: Basis = entry["joint_basis"]
		var in_joint := joint_basis.inverse() * relative * joint_basis
		var decomposed := decompose(in_joint)
		var parts := decompose(in_joint)
		out[bone_name] = Vector3(parts.x, parts.y, parts.z * float(entry["z_sign"]))
		out[bone_name + "_limits"] = spec
	return out


func _body_parent(p_bone_index: int) -> int:
	var parent := skeleton.get_bone_parent(p_bone_index)
	while parent >= 0:
		if bodies.has(_role_of_bone(parent)):
			return parent
		parent = skeleton.get_bone_parent(parent)
	return -1




func _cache_final_pose() -> void:
	for index in skeleton.get_bone_count(): # every bone: the get-up after a stun needs the whole pose
		final_pose[index] = skeleton.get_bone_global_pose(index)


## The pose of a bone as drawn (after the simulation); the animation's before the first frame.
func pose_of(p_bone_index: int) -> Transform3D:
	return final_pose.get(p_bone_index, skeleton.get_bone_global_pose(p_bone_index))


## A rotation in a joint's frame as degrees (flex about x, twist about y, swing about z): the twist about the bone's own axis is split off first (swing-twist), so a
## half turn about the bone does not read as 180 degrees of flex and swing the way Euler angles do.
static func decompose(p_in_joint: Basis) -> Vector3:
	var q := p_in_joint.get_rotation_quaternion()
	if q.w < 0.0:
		q = -q
	var twist := 2.0 * atan2(q.y, q.w)
	var twist_q := Quaternion(Vector3.UP, twist)
	var swing := q * twist_q.inverse()
	if swing.w < 0.0:
		swing = -swing
	var swing_vector := Vector3.ZERO
	var swing_angle := 2.0 * acos(clampf(swing.w, -1.0, 1.0))
	var sine := sqrt(maxf(1.0 - swing.w * swing.w, 0.0))
	if sine > 0.0001:
		swing_vector = Vector3(swing.x, swing.y, swing.z) / sine * swing_angle
	return Vector3(rad_to_deg(swing_vector.x), rad_to_deg(wrapf(twist, -PI, PI)), rad_to_deg(swing_vector.z))


## Solver joints: the limits and the curled rest pose are anatomical (measured from the rig's rest pose), but a joint's limits count from the pose the simulation STARTS
## in (the animation's: arms down, knees a little bent), so every limit and spring target is moved by the joint's angle at that moment; the twist is also measured from the
## start pose (the rest pose has its own bone roll).
func _apply_limits(p_bone: String, p_angle: Vector3) -> void:
	var entry: Dictionary = rig[p_bone]
	var spec: Dictionary = entry["spec"]
	var body: PhysicalBone3D = bodies[p_bone]
	var z_sign: float = entry["z_sign"]
	var limits_x: Array = spec["x"]
	var limits_y: Array = spec["y"]
	var limits_z: Array = spec["z"]
	var fetal: Array = spec["fetal"]
	var stiffness := 0.0 # (Jolt's joint springs did not curl the body: the curl is step()'s)
	var twist_start := p_angle.y
	_axis(body, "x", float(limits_x[0]) - p_angle.x, float(limits_x[1]) - p_angle.x, float(fetal[0]) - p_angle.x, stiffness)
	_axis(body, "y", float(limits_y[0]), float(limits_y[1]), float(fetal[1]), stiffness * 0.5, twist_start)
	var lower_z := float(limits_z[0]) - p_angle.z
	var upper_z := float(limits_z[1]) - p_angle.z
	var rest_z := float(fetal[2]) - p_angle.z
	if z_sign > 0.0:
		_axis(body, "z", lower_z, upper_z, rest_z, stiffness)
	else:
		_axis(body, "z", -upper_z, -lower_z, -rest_z, stiffness)


func _axis(p_body: PhysicalBone3D, p_axis: String, p_lower: float, p_upper: float, p_rest: float, p_stiffness: float, p_shift: float = 0.0) -> void:
	var prefix := "joint_constraints/%s/" % p_axis
	p_body.set(prefix + "angular_limit_enabled", true)
	p_body.set(prefix + "angular_limit_lower", deg_to_rad(p_lower))
	p_body.set(prefix + "angular_limit_upper", deg_to_rad(p_upper))
	p_body.set(prefix + "angular_limit_softness", 0.9)
	p_body.set(prefix + "angular_damping", JOINT_DAMPING)
	p_body.set(prefix + "angular_spring_enabled", p_stiffness > 0.0)
	p_body.set(prefix + "angular_spring_stiffness", p_stiffness)
	p_body.set(prefix + "angular_spring_damping", SPRING_DAMPING)
	p_body.set(prefix + "angular_equilibrium_point", deg_to_rad(clampf(p_rest, p_lower, p_upper)))


## Poses the skeleton into the curled (fetal) shape right before the simulation starts: each joint goes `curl_pose_strength` of the way from its animated angles to the
## table's fetal angles (clamped to the human range; the twist is left as it is). A body that is already lying down does not curl by itself (the floor's friction eats
## the small corrections), so it has to START curled; the joint limits and the gravity then keep it so. Returns the joint angles it posed, for the limits.
func _pose_curled(p_start: Dictionary) -> Dictionary:
	var posed := {}
	for spec: Dictionary in BONES:
		var bone_name := String(spec["bone"])
		if not rig.has(bone_name):
			continue
		var entry: Dictionary = rig[bone_name]
		var current: Vector3 = p_start.get(bone_name, Vector3.ZERO)
		var limits_x: Array = spec["x"]
		var limits_z: Array = spec["z"]
		var fetal: Array = spec["fetal"]
		var pose_strength := curl_pose_strength_neck if bone_name in ["neck_01", "Head"] else curl_pose_strength
		if bone_name in ARM_BONES and guard_strength > 0.0: # (the arms start in the reflex pose for the blow that is coming: they are the part that is reacting)
			fetal = _reflex_pose(bone_name)
			pose_strength = 0.85 * guard_strength
		var flex := clampf(lerpf(current.x, float(fetal[0]), pose_strength), float(limits_x[0]), float(limits_x[1]))
		var swing := clampf(lerpf(current.z, float(fetal[2]), pose_strength), float(limits_z[0]), float(limits_z[1]))
		var twist := current.y
		posed[bone_name] = Vector3(flex, twist, swing)
		var z_sign: float = entry["z_sign"]
		var swing_vector := Vector3(deg_to_rad(flex), 0.0, deg_to_rad(swing) * z_sign)
		var swing_rotation := Quaternion(swing_vector.normalized(), swing_vector.length()) if swing_vector.length() > 0.0001 else Quaternion.IDENTITY
		var in_joint := Basis(swing_rotation * Quaternion(Vector3.UP, deg_to_rad(twist)))
		var joint_basis: Basis = entry["joint_basis"]
		var turn := joint_basis * in_joint * joint_basis.inverse() # the joint's rotation from the rest pose, in the skeleton's frame
		var child_index := _bone(bone_name)
		var body_parent := _body_parent(child_index)
		var parent_turn := Basis.IDENTITY
		if body_parent >= 0:
			parent_turn = skeleton.get_bone_global_pose(body_parent).basis * skeleton.get_bone_global_rest(body_parent).basis.inverse()
		var wanted_global: Basis = parent_turn * turn * (entry["rest_pose"] as Transform3D).basis
		var direct_parent := skeleton.get_bone_parent(child_index)
		var parent_global := skeleton.get_bone_global_pose(direct_parent).basis if direct_parent >= 0 else Basis.IDENTITY
		skeleton.set_bone_pose_rotation(child_index, Quaternion(parent_global.inverse() * wanted_global))
	return posed


## Takes the ragdoll down again (a stun that is over): the simulation stops, the other modifiers come back, the bodies and the simulator are freed. A new PlayerRagdoll is
## built for the next one.
func dispose() -> void:
	for hold: Dictionary in _holds:
		if is_instance_valid(hold["joint"]):
			(hold["joint"] as Node).queue_free()
	_holds.clear()
	stop()
	if skeleton != null and skeleton.skeleton_updated.is_connected(_cache_final_pose):
		skeleton.skeleton_updated.disconnect(_cache_final_pose)
	if simulator != null:
		simulator.queue_free()
		simulator = null
	bodies.clear()
	rig.clear()
	final_pose.clear()
	_pending_frames = 0
	_active = false

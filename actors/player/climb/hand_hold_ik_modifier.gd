class_name PlayerHandHoldIKModifier
extends SkeletonModifier3D
## Reaches the hands (and feet) to world-space hold points (a ledge, wall bricks, balance arms): the
## same two-bone solve as the legs (FootIKV2Solver) on shoulder - elbow - wrist, or hip - knee -
## ankle. `targets` / `foot_targets` map &"left" / &"right" to a world position, `weight` /
## `foot_weight` 0..1 fade them. Runs after the animation, so it works with whatever the limbs were
## doing; the elbow points out and down, the knee away from `knee_way` (a world direction).

const ARMS := {
	&"left": [&"LeftArm", &"LeftForeArm", &"LeftHand"],
	&"right": [&"RightArm", &"RightForeArm", &"RightHand"],
}
const LEGS := {
	&"left": [&"LeftUpLeg", &"LeftLeg", &"LeftFoot"],
	&"right": [&"RightUpLeg", &"RightLeg", &"RightFoot"],
}
const DEBUG_ROLES: Array[StringName] = [&"Hips", &"Spine1", &"Spine2", &"Head", &"LeftArm", &"RightArm", &"LeftForeArm", &"RightForeArm", &"LeftUpLeg", &"RightUpLeg", &"LeftLeg", &"RightLeg", &"LeftFoot", &"RightFoot"]
const FINGERS: Array[String] = ["Index", "Middle", "Ring", "Pinky", "Thumb"]
const CURL_LIMITS := {"Index": [1.5, 1.8, 1.2], "Middle": [1.5, 1.8, 1.2], "Ring": [1.5, 1.8, 1.2], "Pinky": [1.5, 1.8, 1.2], "Thumb": [1.0, 1.2, 1.2]} ## rad per joint at full curl (knuckle, middle, tip)
const MAX_FLEXION := [1.75, 2.0, 1.66] ## rad a human finger bends at its knuckle, middle joint and end joint (100, 115, 95 degrees, the passive range): the curl stops there
const GRIP_OPEN := 1.0 ## of the curl limits: how far a finger may straighten to get out of the item
const ARM_BACK_MAX := 30.0 ## degrees the upper arm may go behind the chest's front
const ARM_UP_MAX := 75.0 ## degrees above the horizontal
const ARM_OUT_MAX := 85.0 ## degrees out to the side from the chest's front-to-back plane
const ARM_ACROSS_MAX := 30.0 ## degrees across the chest
const ARM_WRIST_MAX := 30.0 ## degrees the forearm may be off the way the hand points
const ELBOW_FOLLOW := 0.5 ## how far the elbow goes toward the best place each frame (it does not jump)
const FOREARM_TWIST := 0.5 ## of a hand roll that the forearm turns (the rest is the hand's, at the wrist)
const GRIP_RATE := 10.0 ## 1/s: how fast the fingers follow the curl they should have (they close and open over about a tenth of a second)
const FINGER_SPREAD := {"Index": 0.26, "Middle": 0.0, "Ring": 0.24, "Pinky": 0.5} ## rad: how far each finger fans out from the middle one (about the palm's normal, at its knuckle) when the grip is closed; a hand round a ball opens its fingers
const RELAX_FLEXION := {"Index": [0.28, 0.30, 0.09], "Middle": [0.42, 0.23, 0.16], "Ring": [0.37, 0.24, 0.21], "Pinky": [0.33, 0.35, 0.21], "Thumb": [0.56, -0.17, 0.0]} ## rad per joint (knuckle, middle, end) of a relaxed hand, measured on the authored carry walk (UAL2 Walk_Carry: 16/17/5, 24/13/9, 21/14/12, 19/20/12 degrees, thumb 32/-10/0) with `hand_grab_lab --clip-fingers`; the idle animation holds the fingers hooked (the end joint at 73-80 degrees)
const EMPTY_FIST_FLEXION := {"Index": [1.57, 1.75, 1.05], "Middle": [1.6, 1.75, 1.05], "Ring": [1.6, 1.75, 1.05], "Pinky": [1.6, 1.7, 1.0], "Thumb": [0.8, -0.2, 0.2]} ## rad per joint (knuckle, middle, end) of the empty hand's fist, as a real one: the knuckles near 90 degrees, so the middle bones come round in front of the thumb (`FIST_FLEXION` stays the scale of the item grips' closures)
const FIST_FLEXION := {"Index": [1.45, 1.65, 1.05], "Middle": [1.5, 1.7, 1.1], "Ring": [1.5, 1.7, 1.1], "Pinky": [1.5, 1.65, 1.0], "Thumb": [0.8, -0.2, 0.2]} ## rad per joint (knuckle, middle, end) of a closed fist, inside what a hand can do (`MAX_FLEXION`); the labs close the empty hand from extended to this with `close_amount`
const RELAX_SPREAD := {"Index": 0.04, "Middle": 0.0, "Ring": 0.04, "Pinky": 0.1} ## rad: a relaxed hand's fingers lie slightly fanned, not on top of each other
const PALM_SKIN := 0.018 ## m from the bone plane (wrist and finger bases) to the palm's surface
const COVERAGE_SLICE := 0.008 ## m: the slices of a handle the grip's coverage is looked at in
const PALM_GAP := 0.0045 ## m: the handle's surface is this far above the palm's surface in the palm fit (0: lying on it)
const PALM_CUP := {"Ring": 0.3, "Pinky": 0.5} ## rad: the most the ring and little fingers' bases turn palmwards at their metacarpals on an item held in the hand (`_cup_knuckle`); how far is searched per item with the finger's bones (`_refine_joints`): until the first bone's skin meets the item
const CUP_FROM_KNUCKLE := 70.0 ## degrees: the knuckle closes on the item by itself up to this bend, then the palm's cup comes first (round a thin rod a cup at once brings the knuckle down beside it and the finger hooks over it)
const METACARPAL_BASE := 0.35 ## where the ring and little fingers' metacarpals turn: this share of the way from the wrist (level with it, on the finger's side) to the knuckle (a real metacarpal's base joint; PALM_CUP's ranges, 11 and 20 degrees, are real ones about it)
const METACARPAL_SKIN := 1.0 ## the share of the hand bone's hold on the palm's skin over the ring and little fingers' metacarpals that moves to those bones (`_add_metacarpals`)
const REFINE_BUDGET_US := 4000 ## the time the grip's search may spend in a frame, past the first finger it looks at: with more it needs it goes on the next frame (the physics ticks take longer than a tick and the game stalls: a hand closing on an item cost 40 ms a tick)
const PALM_SHIFT := 0.02 ## m the item's centre sits towards the fingers from the middle of the palm
const FINGER_RADIUS := {"Index": 0.0115, "Middle": 0.0115, "Ring": 0.011, "Pinky": 0.0095, "Thumb": 0.015} ## m: the flesh round each finger's bones (the hand mesh's skin is this far from the bone line: median 8-14 mm, p90 11-20; `hand_grab_lab --skin-radii`)
const CLOSE_LIKE_A_FIST := true ## the fingers close together like a fist until they meet the item (false: one joint after the other, the knuckle first, laying each bone on the item)
const CLOSE_CONTACT_SHARE := 1.0 ## the closing finger stops when its bone line is this share of its skin radius (plus the skin gap) from the item (1: the whole radius; less lets it press closer, but the apple then ends 2-5 mm inside)
const THUMB_WRAP_ANGLE := 65.0 ## degrees round a shaft from the far side from the palm, toward the thumb's own side: where the thumb tip meets it
const THUMB_SWING_MAX := 45.0 ## degrees: the most the thumb's base bone swings from the animation's pose
const THUMB_BEND_MAX_MCP := 60.0 ## degrees: the most the thumb's middle-of-three joints bend
const THUMB_BEND_MAX_IP := 80.0 ## degrees: the most its joint before the tip bends
const THUMB_CLEAR_GAP := 0.002 ## m: the thumb's bones are this clear of the item, the guard eases the thumb back toward where its refinement left it
const THUMB_WRAP_ANGLE_MAX := 75.0 ## degrees: the farthest toward the thumb's side the wrap point is moved
const THUMB_SHAFT_THICKNESS: Array[float] = [0.024,0.021,0.015] ## m: the thumb's flesh round each bone, where its centre line must stay outside a shaft (first, second, third)
const SHAFT_THIN_STEP := 0.0008 ## m: how much nearer to a shaft the thumb's bone is brought each frame while its skin has not met it
const SHAFT_THIN_START: Array[float] = [0.0, 0.006, 0.006] ## m per thumb bone: where the thumb's search round a shaft starts (about where a thumb lies; from 0 the thumb went through the index for a quarter second)
const SHAFT_TOUCH := 0.0005 ## m: a thumb bone this near a shaft lies on it (round a shaft a bone's skin often cannot press further in, the bones beside it hold it)
const THUMB_ROUND_CLEAR := 0.012 ## m: how far out the thumb stays (beyond where it goes) while it is still on its way round a shaft, over the fingers there
const THUMB_SEARCH_FROM := 0.85 ## the grip from which the thumb is searched onto the item (round a shaft the search takes one frame: early, it is never seen through the index)
const SHAFT_BASE_STEP := 0.002 ## m: how much wider the thumb's base bone lies round a shaft each time its first bone is found in the palm
const CONTACT_VIEW_AFTER_US := 3000 ## the labs' contact view (5 ms a look) waits for a frame in which the pass is not already this long: it showed on the frames that had the search, the closures and the thumb too, 12 ms a tick, and with the editor's debugger over it the ticks fell behind (6 fps at a grab)
const SHAFT_FRAME_BUDGET_US := 2500 ## the most the thumb search takes of one frame; what is left waits for the next frame (windowed runs)
const SHAFT_STEPS_PER_FRAME := 24 ## search steps round a shaft within one frame (the thumb is laid again after each)
const SHAFT_THIN_RESOLUTION := 0.0006 ## m: the finest the halving goes
const SHAFT_THIN_MAX := 0.012 ## m: the most a thumb bone lies nearer to a shaft than `THUMB_SHAFT_THICKNESS`
const SHAFT_THIN_MIN := 0.025 ## m: the most it lies farther
const THUMB_SHAFT_AXIAL := 0.45 ## the share of a thumb bone's length that may run along the shaft (the rest goes round it)
const THUMB_WRAP_PAST := 0.016 ## m: how far along a shaft past the index finger the thumb tip meets it
const THUMB_WRAP_MIN_HALF := 0.15 ## m: half length from which an item is a shaft the thumb wraps round (a short handle is closed on like the other items)
const THUMB_REACH_OPEN := 0.5 ## rad the thumb swings out at its base while the hand reaches for an item
const JOINT_EXTRA_STEP := 0.02 ## share of a fist: how much more a bone's joint closes each frame while its skin has not met the item
const JOINT_REFINE_FRAMES := 400 ## frames a finger's bones may be adjusted for
const JOINT_COUPLING := 0.4 ## the least share of the bend of the joint before it a finger joint keeps when it opens for a bone nearer the hand (a real finger's middle joint bends with its knuckle, its end joint with its middle one)
const JOINT_COUPLING_MIDDLE_FINGER := 0.3 ## the middle finger's middle joint against its knuckle: the longest finger, its outer bones meet a thick handle first; its middle joint gives more so its first bone comes onto the handle
const JOINT_COUPLING_END := 0.3 ## the same for the end joint against the middle one: a fingertip pressed on a handle flattens its end joint further than a free finger (its pad gives)
const JOINT_UNBLOCK_GAP := 0.003 ## m: a finger whose every bone is this far off the item has its stopped joints close again
const JOINT_REOPENS := 2 ## the most times a finger's finished bone search is taken up again because the whole finger is off the item
const JOINT_EXTRA_MAX_END := 0.9 ## the same for the end joint: a fingertip curls on round a thin handle until it touches (the joint's own limit, `MAX_FLEXION`, still holds)
const JOINT_LIMIT_ROOM := 0.06 ## rad: a joint the bone search closes stops this short of what a hand can do (`MAX_FLEXION`)
const JOINT_EXTRA_MAX := 0.5 ## share of a fist: the most a joint closes beyond its finger's closure
const THUMB_FLEX_STEP := 0.03 ## rad: how much a thumb joint closes each frame while its bone's skin has not met the item
const THUMB_REFINE_FRAMES := 200 ## frames the thumb's joints may be closed for
const REFINE_PRESS := 0.0012 ## m: how far a finger's skin may press into the item, as flesh does against a hard thing; the finger as a whole stops here
const REFINE_PRESS_MIN := 0.0008 ## m: each bone's skin is brought in at least this far, so it lies on the item and does not just touch it at a point
const REFINE_PRESS_MAX := 0.0016 ## m: a bone whose skin is in more than this opens its joint
const HELD_CHECK_EVERY := 4 ## frames between two looks at whether a held item's skin contact is still right (the refinement itself looks every frame)
const REFINE_STEP := 0.012 ## how much more a finger closes each frame while it looks for the item's surface
const REFINE_BACK_OFF := 3.0 ## steps a finger backs off by when it first goes into the item (the onset is steep: a step more can be several millimetres)
const REFINE_MAX := 0.62 ## the most a finger closes on an item (share of a fist)
const SINK_BACK_OFF := 0.004 ## m: a finger is only backed off (opened) when its skin is further into the item than this at the start; touching or near it, it closes on
const GRIP_SKIN := 0.0015 ## m: the finger's skin stops this far from the item's surface (not into it)
const ELBOW_OUT := 0.9 # how far the elbow points sideways (vs down) when the arm is reaching up

var player_body: PlayerBody
var targets: Dictionary = {}
var weight := 0.0
var foot_targets: Dictionary = {}
var foot_weight := 0.0
var knee_way := Vector3.BACK # world direction the knees point
var elbow_step := 0.0 ## m: the most an elbow (knee) may move between two passes while the IK has the limb (0: unlimited). It keeps a dragged arm from flipping its bend in one frame
var turn_step := 0.0 ## rad: the most an arm / leg bone the IK has may turn between two passes (0: unlimited): the clip's own twist can flip in a frame and the IK keeps it
var _last_basis: Dictionary = {} ## bone -> [basis last pass (skeleton space), frame]
var _last_middle: Dictionary = {} ## bone -> [the joint's place relative to its root last pass, frame]
var shoulders: Dictionary = {} ## side -> where the shoulder joint was in the last pass (world), for the climb's reach correction
var knee_ways: Dictionary = {} ## side -> world direction for that knee (overrides `knee_way`): a knee bends the way the toes point, so on a wall it goes sideways and up, not out from it
var debug_bones: Dictionary = {} # role -> bone (world) as this pass left it (labs: the skeleton is posed again after the modifiers, so it cannot be read back later)
var anim_wrist := Vector3.ZERO ## the right wrist, elbow and shoulder (world) as the animation alone has them: recorded at the start of each pass, before this modifier changes anything (a script reading the skeleton gets the last frame's final pose, this modifier's own result included)
var anim_elbow := Vector3.ZERO
var anim_shoulder := Vector3.ZERO
var anim_valid := false
var debug_wrist: Dictionary = {} # side -> wrist (world) as left by the last pass, for the labs
var debug_ankle: Dictionary = {}
var hide_head := false ## first-person climbing: the head bone is collapsed (the climb clips bypass the look modifier that normally does it), so the camera never sees the head from inside
var record_bones := false ## labs: keep `debug_bones` up to date
var hinge := false ## the lean turns the whole torso about the hips as one piece (a table-high reach: accurate); false spreads it over the three spine bones (the squat: the arm hangs clear of the chest)
var hips_drop := 0.0 ## m the hips are lowered (a squat: with foot_targets on the feet the legs bend to follow)
var lean := 0.0 ## radians the spine bends towards `lean_direction` (a reach: the chest goes to the thing before the arm stretches)
var lean_direction := Vector3.FORWARD ## world direction, horizontal
var elbow_pull := Vector3.ZERO ## world direction (length = weight) the elbow is also pulled towards: behind the body for an arm that hangs
var elbow_out := ELBOW_OUT ## 0..1: how far the elbow points sideways (vs down): wide for a reach, low for an arm that hangs (a case by its handle)
var palm_roll := 0.0 ## 0..1: the hands with a target turn about the forearm until the palm faces `palm_facing` (world direction: up for something carried on the palm, towards the body for a handle)
var palm_facing := Vector3.UP
const RELAX_SCALE_DEFAULT := 0.4 ## the share of the relaxed pose the empty hand takes: measured with `hand_grab_lab --deform-check`, the hand's skin stays within range up to about half of it, the fingers curled all the way fold at the little finger and the thumb
var relax_scale := RELAX_SCALE_DEFAULT ## 0..1: how much of the relaxed pose the empty hand takes (0: every finger fully extended, 1: the relaxed hand); the labs use it to measure the hand from straight to relaxed
const FIST_THUMB_IP_BEND := 70.0 ## degrees: how far the thumb's end joint bends in a fist (a real thumb about 40-60; 0: not used, the end joint takes all the folding)
const FIST_THUMB_PULL_PASSES := 12 ## how many times the thumb's end is drawn down onto the fingers in a fist
const FIST_THUMB_PULL_MAX := 0.03 ## m: a thumb farther than this from the fingers is not drawn onto them
const FIST_THUMB_LAY := 1.2 ## the thumb's flesh as a share of its radius, as it lies on the fingers (the room left round them while pushing it out is generous: the pull brings it onto the skin)
const FIST_THUMB_LIFT := 0.05 ## m: how far above the target the thumb's base bone aims in a fist
const FIST_THUMB_SWING := 60.0 ## degrees: the most the thumb's base bone turns from the animation's pose to lie over the fingers in a fist
const SKIN_CLIP_PAIRS: Array = [["Thumb", "Index"], ["Thumb", "Middle"], ["Thumb", "Ring"], ["Thumb", "Palm"], ["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"], ["Index", "Palm"], ["Middle", "Palm"], ["Ring", "Palm"], ["Pinky", "Palm"]] ## the pairs `skin_clipping` looks at when none are asked for
const SKIN_CLIP_SIDEWAYS := 0.004 ## m: a point counts as under another part's skin only within this of the line through the nearest vertex along its normal (`skin_clipping`)
const FIST_THUMB_START := 0.6 ## the share of a fist the fingers have closed to before the thumb starts to come over them
const FIST_THUMB_PRESS := 0.001 ## m: how far a fist's fingertip and the thumb's skin may go into each other before the finger opens
const SPREAD_PRESS := 0.0008 ## m: how far two neighbouring fingers' skin may go into each other round an item before the outer one fans out
const SPREAD_STEP := 0.02 ## rad per look
const SPREAD_MAX := 0.3 ## rad: the most a finger fans out for it
const SPREAD_CHECKS := 120 ## looks (a frame each) before the fingers' spread is left as it is
const FIST_THUMB_OFF_MAX := 0.02 ## m: the most the fist's thumb comes out of the fist for it
const FIST_THUMB_OUT := 0.5 ## the thumb's radius share (on the index's) its tip's aim stands off the fingers' middle bones in a fist, straight out of the fist (its radius is the thick base's: the tip is thinner)
const FIST_THUMB_BOW := 0.015 ## m: how far short of fully stretched the fist's thumb base and first bone stay (so its first joint bows)
const FIST_THUMB_BOW_OUT := 3.0 ## how much the bow leans out of the fist (the palm's normal) against the way the animation has the thumb
const MESH_INSIDE_CHECK := 0.002 ## m: a point called inside the item this far from its surface is checked against the mesh itself (a ray's crossings), not only its hull
const FIST_CHECK_EVERY := 3 ## frames between two looks at a closing hand's fingers against its palm
const FIST_CLIP_THUMB := 0.001 ## m: how far the thumb's skin may go into the palm holding an item
const FIST_CLIP_MIDDLE := 0.0015 ## m: how far a finger's middle bone may go into the palm in a fist (a palm is soft)
const FIST_CLIP_END := 0.0015 ## m: how far a fingertip may go into the palm in a fist (the pad presses in)
const FIST_RELIEF_STEP := 0.1 ## rad per look: how much a finger opens at a joint when its skin is in the palm
const FIST_RELIEF_MAX: Array[float] = [0.6, 0.9, 0.9] ## rad: the most each joint (knuckle, middle, end) opens for it
const THUMB_FIST_FLESH: Array[float] = [0.013, 0.012, 0.010] ## m: the thumb's flesh round its bone line at its first joint, its second joint and its tip, as it lies on the fist's fingers (the base is thicker, `FINGER_RADIUS`)
const FIST_THUMB_META_AIM := Vector3(1.0, 0.6, 0.5) ## the way a fist's thumb metacarpal points: along the fingers, out of the palm, toward the thumb's side (mixed by these)
const FIST_THUMB_META_SHARE := 0.5 ## how far from where the reach puts it the metacarpal turns that way (all the way, the tip no longer reaches across the fingers: the thumb runs up the index's side)
const FIST_THUMB_ROOM := 1.1 ## the share of the thumb's flesh radius kept between its bones and the fingers' bones in a fist
const FIST_THUMB_OVER := 1.0 ## 0..1: where over the index (0) and middle (1) fingers' middle bones the thumb's tip rests in a fist
const CLOSE_LIMIT_KNUCKLE := 0.9 ## the knuckle may close further than the other joints when gripping: a finger lies along an item from its base only if the knuckle bends about 75 degrees (`hand_grab_lab --grab-check`, the `seg_` gaps); the middle and end joints are not limited by their cap
const CLOSE_LIMIT := 1.0 ## the most the empty hand is closed by hand (the labs' slider at 1): measured with `hand_grab_lab --deform-check`, the skin stays in range up to about this much of a fist; past it the little finger and the middle fingers fold
var item_closure := 0.0 ## the share of a fist the fingers close to on the item held (`Item.grip_closure`, 0: they search for its surface instead): the hand goes from the relaxed pose to that closure as the grip comes on
var close_amount := -1.0 ## 0..1: the empty hand closed by hand from extended (0) to a fist (1), overriding the relaxed pose; negative: not used (the labs' grip slider)
var grip_scale := 1.0 ## 0..1: how much of the item grip is applied (the labs' grip slider; 1 = the whole grip)
var reach_open := 0.0 ## 0..1: the empty hand opens fully (every finger straight) as this goes to 1, whatever `relax_scale` is: a hand that reaches for an item does not droop its fingers into it
var relax_weight := 0.0 ## 0..1: the target of the relaxed hand (what the hands do when nothing is held)
var _relax_amount := 0.0
var palm_tilt := 0.0 ## rad: after the roll the hand turns about the wrist so the fingers point up this much from the palm's plane (a hand that holds a ball on its palm lifts its fingers: they come up the ball's side)
var hand_aim_weight := 1.0 ## 0..1: how much of `hand_aim` is applied, the rest being the roll about the forearm (a reach turns the hand to the way it holds the item, and lets go of that as it lifts it)
var arm_limits := false ## the right arm's elbow is placed every frame where the shoulder, the elbow and the wrist all stay inside what a body does (`_best_elbow`), not where a fixed pole puts it
var body_forward := Vector3.ZERO ## world direction the body faces (for the limits: the chest's own frame is this, turned as the chest is)
var debug_arm_cost := 0.0 ## the cost of the elbow the last frame's `_best_elbow` chose (zero: every joint inside its limits), for the labs
var _elbow_direction := Vector3.ZERO
var torso_turn := 0.0 ## rad about the vertical (positive turns to the left, seen from above): the spine twists this much (the chest and arms with it), the head keeps looking where it looked: a reach for something to the side of the arm's line
var hand_aim := Vector3.ZERO ## world direction the fingers point (zero: only the roll about the forearm): the hand turns about the wrist to it, the palm to `palm_facing`
var grip_enabled := true ## labs: false leaves the fingers as the animation has them
var grip_weight := 0.0 ## 0..1 (smoothed here): the right hand's fingers close round a ball (`grip_axis_local` zero) or a cylinder (a handle, a shaft) of `grip_radius` at `grip_local` (hand bone frame), also while an animation drives the arm
var grip_radius := 0.0
var grip_local := Vector3.ZERO
var grip_axis_local := Vector3.ZERO ## the cylinder's axis (hand bone frame), zero for a ball
var grip_half_length := 0.0 ## m: half the cylinder's length that the grip may be anywhere on
var _grip_amount := 0.0
var _grip_delta := 0.016
var _thumb_local := PackedVector3Array() ## the thumb's joints as applied, in the hand's frame (smoothed)
var _finger_angles: Dictionary = {} ## finger -> the three joint angles (rad) the grip has reached (smoothed)
var _finger_curl: Dictionary = {} ## finger -> the curl (0 = as the animation, 1 = the limits) the fingers have reached (smoothed)
var debug_palm_gap := 0.0 ## m between the palm's surface and the item's surface along the palm's normal (0 = resting on the palm)
var debug_palm_world: Dictionary = {} ## world directions as the pass left them: palm normal, fingers (wrist to knuckles), forearm
var debug_ideal_local := Vector3.ZERO ## the grip centre (hand bone frame) that rests the item on the palm, the fingers' bases behind it
var debug_hand_joints: Dictionary = {} ## labs: finger name -> world positions of hand, joint 1, 2, 3 (and the leaf) as the pass left them; "arm": shoulder, elbow, wrist
var debug_touch: Dictionary = {} ## finger name -> m between the finger's skin and the item's surface at the nearest point of the finger (about 0 = touching)
var debug_clip: Dictionary = {} ## finger name -> m the finger's skin is inside the item (0 = not; the worst point along the finger)
var debug_tip_up: Dictionary = {} ## finger name -> m the fingertip is above the item's centre along the palm's normal (positive = the finger has wrapped up past the item's middle, negative = still under it)
var item_collider: ItemCollider ## the item's real surface (its own triangles) for the grip, a child of this modifier; null: the sphere / cylinder stand-in is used
var item_model_local := Transform3D.IDENTITY ## the held model's transform in the hand bone's frame (the hands set it every frame)
var use_real_item_shape := true ## the labs' `--proxy-shape` turns it off, to compare with the stand-in
var _item_shape_id: StringName = &""
var _solve_cache: Dictionary = {}
var _closures_for: StringName = &""
var _joint_extra: Dictionary = {} ## finger -> the share of a fist each of its three joints closes beyond the finger's closure, found so that the skin of each of its bones touches the item
var _joint_blocked: Dictionary = {} ## finger -> [bool x3]: a joint that was opened because it pushed a bone into the item does not close again
var _joint_last_closed: Dictionary = {} ## finger -> the joint that was closed last (the first to blame when a bone ends up in the item)
var _joint_stage: Dictionary = {} ## finger -> the joint whose bone is being brought to the item (0..2; 3: all three have met it)
var debug_seg_skin: Dictionary = {} ## finger -> [nearest skin of its first, second, third bone to the item's mesh, m] (the labs read it)
var _finger_done: Dictionary = {} ## finger -> true once its closure has met the item
var only_digit := "" ## the labs' single-digit mode: only this finger ("Index" ... "Thumb") closes on the item, the others stay in the relaxed hand, so one digit can be got right alone
var contact_view_touch := 0.0 ## > 0: every few frames the contact report (`debug_contacts`) is made with this as the distance of touching (the labs' contact view)
var debug_contacts: Dictionary = {}
var debug_coverage: Dictionary = {} ## `grip_coverage`: along a handle, how close the hand's skin (palm, fingers, thumb) is to it, every few frames while `palm_check_on`
var _grip_center := Vector3.ZERO ## the grip point and half axis of the last grip pass, in the skeleton's space (the labs' contact view reads them)
var _grip_half_axis := Vector3.ZERO
var _shaft_thin: Array[float] = [0.0, 0.0, 0.0] ## m: how much thinner than `THUMB_SHAFT_THICKNESS` each of the thumb's bones lies round a shaft, found so that the skin of each touches it
var _shaft_ok: Array[float] = [-SHAFT_THIN_MIN, -SHAFT_THIN_MIN, -SHAFT_THIN_MIN] ## m: the thinnest each bone is known to lie round a shaft without being in it
var _shaft_hi: Array[float] = [0.013, 0.013, 0.013] ## m: the thinnest it is known to be in it
var _shaft_settled: Array[bool] = [false, false, false]
var _shaft_wait := 0
var _shaft_inputs: Array = [] ## the thumb's chain, its joints before the wrap, its bone lengths and the palm's normal, as `_thumb_to_surface` last laid it round a shaft
var _shaft_found: Dictionary = {} ## item shape id -> `_shaft_thin` as it was found for it: a second pickup starts from there
var _thumb_on_shaft := false ## the thumb is laid round a shaft (not searched by its joints)
var _thumb_flex: Array[float] = [0.0, 0.0] ## how far the thumb's two outer joints close (rad), found so that the skin of each of their bones touches the item
var _thumb_blocked: Array[bool] = [false, false] ## a joint that was opened because it pushed a bone into the item does not close again
var _thumb_spent := 0
var _thumb_item_for: StringName = &"" ## the item the thumb's refinement is for
var _thumb_wrap_angle := THUMB_WRAP_ANGLE ## degrees round the item, from the side away from the palm, where the thumb wraps: nearer the thumb's own side when the way to the first point goes through the item
var _thumb_found: Array[float] = [] ## [wrap angle, swing share, first joint, second joint] where the thumb's refinement ended: the guard eases back toward it as the skin clears the item
var _thumb_way := 1.0 ## the sign of the thumb's closing turn about its hinge, kept while the geometry is nearly a tie
var _thumb_swing_share := 1.0 ## how much of the turn toward the wrap point the thumb's base bone makes: less when the thumb would pass through the item to get there
var _thumb_refining := false ## the refinement is still moving the thumb: its solution is taken at once, not smoothed (the smoothing would lag behind the steps)
var _refine_idle := 0 ## frames the closures have not changed: the refinement stops after a few
var _hand_skin_retry_at := 0
var _palm_skin: Array = [] ## the hand's own skin (the vertices of the hand bone): [vertex, normal, influences]; the palm check reads it
var _fist_relief: Dictionary = {}
var _fist_thumb_off := 0.0 ## m: how far out of the fist the thumb lies beyond its aim, found so that its outer bones rest on the fingers and do not go into them (`_relieve_fist`)
var _spread_extra: Dictionary = {} ## finger -> rad: how much more it fans out at its knuckle round the item held, found so that it does not go into its neighbour (`_spread_apart`)
var _spread_checks := 0
var _no_cup := OS.get_environment("NOCUP") != "" ## the labs: no palm cup, to tell what it does
var _metacarpals: Dictionary = {} ## finger -> {"bone", "knuckle", "hinge"}: the ring and little fingers' metacarpal bones added to the rig (`_add_metacarpals`)
var _metacarpals_tried := false
var hand_mesh_version := 0 ## goes up when the hand's skinned meshes were rebuilt with the metacarpals' weights (the labs read their copies again)
var _index_thumb_blocked := false ## the index's outer joints were stopped for the thumb (`_spread_apart`)
var _knuckle_in_hand: Dictionary = {} ## knuckle bone -> its rest place in the hand bone's frame (`_knuckle_at`)
var _refine_budget_on := DisplayServer.get_name() != "headless" and OS.get_environment("NOBUDGET") == "" ## the grip's search stops for the frame when `REFINE_BUDGET_US` is spent (not in the headless checks: they take every step, as the search does)
var _refine_turn := 0 ## the finger the next frame's search starts with
var _deadline_us := 0 ## when this frame's search time is spent
var _cmp_points := 0
var _cmp_distance_worst := 0.0
var _cmp_hull_flips := 0
var _cmp_mesh_flips := 0
var _surface_cmp_calls := 0
var _surface_cmp_worst := 0.0
var _surface_cmp_missing := 0
var _cup: Dictionary = {} ## finger -> rad its base is turned palmwards at the metacarpal (`PALM_CUP`), found by its bone search
var _cup_blocked: Dictionary = {} ## finger -> the cup pushed the first bone into the item and was opened: it does not close again
var _cup_last: Dictionary = {} ## finger -> the cup was what the bone search closed last
var _joint_reopens: Dictionary = {} ## finger -> how many times its finished bone search was taken up again (`_refine_joints`)
var _fist_spread: Dictionary = {} ## finger -> rad: the same for the empty hand's fist ## finger -> [rad x3]: how much less each joint of a finger closes in a fist, found so that its skin stays out of the palm
var palm_check_on := false ## the labs: every few frames `debug_palm_clip` is measured, how far the fingers' skin has gone into the palm
var debug_fist_thumb: Dictionary = {} ## the labs: the fist's thumb solve (`_close_thumb`), in mm in the hand's frame from the knuckles' middle: x along the fingers, y out of the palm, z across toward the little finger
var debug_bends: Dictionary = {} ## the labs: finger -> its three joints' bends (degrees) as the bone search last saw them
var debug_meta: Dictionary = {} ## the labs: finger -> [its metacarpal's turn (rad), how far its knuckle moved in the hand (mm), the cup asked, the blend]
var debug_fist_gap: Dictionary = {} ## the labs (FISTGAP): the fist's thumb skin's nearest to the index and middle fingers' skin, mm, per thumb bone
var debug_palm_clip: Dictionary = {}
var skin_clip_on := false ## the labs' clip sweep: every few frames `debug_skin_clip` is measured, the hand's skin against itself (`skin_clipping`)
var debug_skin_clip: Dictionary = {}
var _contact_native: RefCounted = null ## `HandContactNative` (native/planet_crust) when it is built: the skinning of the hand's vertices and the nearest per bone; null: the script does it
var _contact_bones: PackedInt32Array = [] ## the bones the native skinning reads (their poses are handed over each look)
var _hand_skin: Dictionary = {} ## finger -> its skin vertices for the closure refinement ([position, influences, in the tip region]); built once
var _closures: Dictionary = {} ## finger -> the share of a fist it closes to on the item (solved from its skin, cached)
var _collider_born := 0 ## the physics frame the item's collider was made in: the physics server only sees a body from a frame later
var _surface_real := false
var debug_segments: Dictionary = {} ## finger name -> the gap (m) between each of the three bones of the finger and the item's surface: the nearest of its samples to the item, minus the item's radius and the finger's skin (about 0 = on the item, negative = inside it)
var debug_grip: Dictionary = {} ## finger name -> m between the fingertip and the item's surface after the pass (about 0 = touching, negative = into it)
var _bones: Dictionary = {}
var head_shift := Vector3.ZERO ## world metres the lean / squat moved the head this pass (the first-person camera adds it: it reads a cached head pose from before this modifier)
var _spine: Array[int] = []
var _head_idx := -2
var _neck: Array[int] = []
var _leg_bones: Dictionary = {}


## From the wrist to the middle of the finger bases, in the rest pose (m, world): how far the knuckles are above the wrist when the fingers point up.
func palm_length() -> float:
	_find_bones()
	var skel := get_skeleton()
	if skel == null or not _bones.has(&"left") or player_body == null:
		return 0.09
	var sum := Vector3.ZERO
	var count := 0
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName("LeftHand" + finger + "1")))
		if base_bone >= 0:
			sum += skel.get_bone_global_rest(base_bone).origin
			count += 1
	if count == 0:
		return 0.09
	return (skel.global_transform.basis * (sum / count - skel.get_bone_global_rest(_bones[&"left"][2]).origin)).length()


func arm_reach() -> float:
	_find_bones()
	var skel := get_skeleton()
	if skel == null or not _bones.has(&"left"):
		return 0.0
	var bones: Array = _bones[&"left"]
	return (skel.get_bone_global_rest(bones[0]).origin.distance_to(
			skel.get_bone_global_rest(bones[1]).origin)
			+ skel.get_bone_global_rest(bones[1]).origin.distance_to(
			skel.get_bone_global_rest(bones[2]).origin))


## Height of the shoulders above the skeleton origin in the rest pose.
func shoulder_height() -> float:
	_find_bones()
	var skel := get_skeleton()
	if skel == null or not _bones.has(&"left"):
		return 0.0
	return skel.get_bone_global_rest((_bones[&"left"] as Array)[0]).origin.y


func _find_bones() -> void:
	var skel := get_skeleton()
	if skel == null or player_body == null or not _bones.is_empty():
		return
	for pair: Array in [[ARMS, _bones], [LEGS, _leg_bones]]:
		for side: StringName in pair[0]:
			var found: Array[int] = []
			for role: StringName in (pair[0] as Dictionary)[side]:
				found.append(skel.find_bone(player_body.resolve_bone_name(role)))
			if not found.has(-1):
				(pair[1] as Dictionary)[side] = found


var _contact_view_late := false ## the contact view was due and waits for a shorter pass
var _pass_start_us := 0 ## when this modification pass began
var pass_us := 0 ## the labs' timing: the microseconds the last modification pass took
var pass_us_max := 0 ## ...the longest since the lab last reset it
var phase_now := {} ## the labs' timing: microseconds by phase in this pass
var phase_worst := {} ## ...in the longest pass


func _process_modification_with_delta(delta: float) -> void:
	var started := Time.get_ticks_usec()
	_pass_start_us = started
	phase_now = {}
	_modify(delta)
	pass_us = Time.get_ticks_usec() - started
	if pass_us > pass_us_max:
		pass_us_max = pass_us
		phase_worst = phase_now


func _modify(delta: float) -> void:
	var skel := get_skeleton()
	if skel == null:
		return
	_grip_amount = lerpf(_grip_amount, grip_weight * grip_scale if grip_enabled else 0.0, 1.0 - exp(-GRIP_RATE * delta))
	if _grip_amount < 0.003:
		_grip_amount = 0.0
	_grip_delta = delta
	if _grip_amount <= 0.0:
		if not debug_contacts.is_empty():
			debug_contacts = {} # (the hand is open: the labs' contact view has nothing to show)
		if not _closures.is_empty():
			_closures = {} # (the item is let go: the next grasp searches the fingers again, the hand may lie differently on it)
			_thumb_item_for = &""
	if hide_head and player_body != null:
		var head_bone := skel.find_bone(player_body.resolve_bone_name(&"Head"))
		if head_bone >= 0:
			skel.set_bone_pose_scale(head_bone, Vector3.ONE * 0.0001)
	_find_bones()
	if not _metacarpals_tried and _bones.has(&"right"):
		_metacarpals_tried = true
		_warm_up.call_deferred() # (the rig is changed outside the modification pass)
	for finger in _metacarpals: # (the knuckle stays where it is on its metacarpal, whatever the animation keys for it in the hand's space)
		var knuckle: int = (_metacarpals[finger] as Dictionary)["knuckle"]
		skel.set_bone_pose_position(knuckle, skel.get_bone_rest(knuckle).origin)
	_relax_amount = lerpf(_relax_amount, relax_weight, 1.0 - exp(-4.0 * delta)) # (slower than the grip: the hand settles)
	if _relax_amount < 0.003:
		_relax_amount = 0.0
	for relax_side: StringName in [&"right", &"left"]:
		if _relax_amount > 0.0 and _bones.has(relax_side) and (_grip_amount < 1.0 or (relax_side == &"right" and grip_radius > 0.0 and close_amount < 0.0 and item_closure > 0.0)): # (with a closure the relax pass IS the grip: it keeps running at full grip, or the hand reopens)
			var phase_t := Time.get_ticks_usec()
			var closures: Dictionary = _item_closures(skel, relax_side) if (relax_side == &"right" and grip_radius > 0.0 and close_amount < 0.0) else {} # (an item to grip: the fingers close on it by the closure each one has found)
			phase_now["closures"] = Time.get_ticks_usec() - phase_t
			phase_t = Time.get_ticks_usec()
			_relax_hand(skel, relax_side, _relax_amount * (1.0 if grip_radius > 0.0 else 1.0 - _grip_amount), closures)
			phase_now["relax_hand"] = Time.get_ticks_usec() - phase_t
			if close_amount > 0.0 and closures.is_empty():
				_close_thumb(skel, relax_side, clampf((close_amount - FIST_THUMB_START) / (1.0 - FIST_THUMB_START), 0.0, 1.0) * _relax_amount * (1.0 - _grip_amount)) # (the fingers curl first, then the thumb comes over them: it is never inside their curl)
			if relax_side == &"right" and close_amount > 0.0 and closures.is_empty() and Engine.get_physics_frames() % FIST_CHECK_EVERY == 0:
				_relieve_fist(skel)
			elif relax_side == &"right" and close_amount < 0.0:
				_fist_relief = {}
				_fist_thumb_off = 0.0
			if palm_check_on and relax_side == &"right" and Engine.get_physics_frames() % 6 == 0 and _grip_amount < 0.5:
				debug_palm_clip = palm_clipping(skel)
	if _bones.has(&"right"):
		anim_shoulder = skel.global_transform * skel.get_bone_global_pose(_bones[&"right"][0]).origin
		anim_elbow = skel.global_transform * skel.get_bone_global_pose(_bones[&"right"][1]).origin
		anim_wrist = skel.global_transform * skel.get_bone_global_pose(_bones[&"right"][2]).origin
		anim_valid = true
	if weight <= 0.0 and foot_weight <= 0.0 and lean <= 0.0 and hips_drop <= 0.0 and _grip_amount <= 0.0:
		head_shift = Vector3.ZERO
		if skin_clip_on and Engine.get_physics_frames() % 6 == 1:
			debug_skin_clip = skin_clipping(skel)
		return
	if _head_idx == -2 and player_body != null:
		_head_idx = skel.find_bone(player_body.resolve_bone_name(&"Head"))
	var head_before := skel.get_bone_global_pose(_head_idx).origin if _head_idx >= 0 else Vector3.ZERO
	_drop_hips(skel)
	_turn_spine(skel)
	_lean_spine(skel)
	if _head_idx >= 0:
		head_shift = skel.global_transform.basis * (skel.get_bone_global_pose(_head_idx).origin - head_before)
	var to_local := skel.global_transform.affine_inverse()
	for side: StringName in targets:
		if weight > 0.0 and _bones.has(side):
			var outward := Vector3(signf(skel.get_bone_global_pose(_bones[side][0]).origin.x), 0.0, 0.0)
			if is_zero_approx(outward.x):
				outward.x = 1.0 if side == &"right" else -1.0
			shoulders[side] = skel.global_transform * skel.get_bone_global_pose(_bones[side][0]).origin
			var way := (outward * elbow_out + Vector3.DOWN * (1.0 - elbow_out) + skel.global_transform.basis.inverse() * elbow_pull).normalized()
			debug_wrist[side] = _reach(skel, _bones[side], to_local * (targets[side] as Vector3),
					weight, way, outward + Vector3.DOWN * 0.2, side == &"right" and arm_limits)
			_turn_palm_to(skel, side)
	if _grip_amount > 0.0 and _bones.has(&"right"): # (the fingers close whether the IK or an animation has the arm)
		var grip_t := Time.get_ticks_usec()
		_grip_fingers(skel, &"right")
		phase_now["grip_fingers"] = Time.get_ticks_usec() - grip_t
	for side: StringName in foot_targets:
		if foot_weight > 0.0 and _leg_bones.has(side):
			var way := (to_local.basis * (knee_ways.get(side, knee_way) as Vector3)).normalized()
			debug_ankle[side] = _reach(skel, _leg_bones[side],
					to_local * (foot_targets[side] as Vector3), foot_weight, way, way)
	if skin_clip_on and Engine.get_physics_frames() % 6 == 1:
		debug_skin_clip = skin_clipping(skel)
	if record_bones:
		for role in DEBUG_ROLES:
			var index := skel.find_bone(player_body.resolve_bone_name(role))
			if index >= 0:
				debug_bones[role] = skel.global_transform * skel.get_bone_global_pose(index).origin


## Two-bone reach of `bones` (root, mid, end) toward `target` (skeleton space); the mid joint
## bends toward `way`. Returns the end joint's world position afterwards.
func _reach(skel: Skeleton3D, bones: Array, target: Vector3, amount: float, way: Vector3,
		rest_pole: Vector3, limited := false) -> Vector3:
	var root := skel.get_bone_global_pose(bones[0]).origin
	var mid := skel.get_bone_global_pose(bones[1]).origin
	var end := skel.get_bone_global_pose(bones[2]).origin
	var solved := FootIKV2Solver.solve(root, root + way, end.lerp(target, amount),
			root.distance_to(mid), mid.distance_to(end), rest_pole)
	if limited and body_forward != Vector3.ZERO:
		var elbow := _best_elbow(skel, root, end.lerp(target, amount), root.distance_to(mid), mid.distance_to(end), way, solved["knee"] as Vector3)
		solved["knee"] = elbow
	# the elbow (knee) is blended with where the animation has it by the same weight as the hand's target: only the target was, and the elbow went to the IK's place as soon as the weight was above
	# zero (and back to the animation's when it was zero again): a 0.27 m jump in one frame every time the IK took over or let go
	var middle: Vector3 = mid.lerp(solved["knee"] as Vector3, clampf(amount, 0.0, 1.0))
	if elbow_step > 0.0:
		var last: Array = _last_middle.get(bones[1], [])
		if not last.is_empty() and Engine.get_physics_frames() - int(last[1]) <= 2:
			var offset := middle - root
			var before: Vector3 = last[0]
			if offset.distance_to(before) > elbow_step:
				middle = root + before + (offset - before).normalized() * elbow_step
		_last_middle[bones[1]] = [middle - root, Engine.get_physics_frames()]
	_aim(skel, bones[0], bones[1], middle)
	_limit_turn(skel, bones[0])
	_aim(skel, bones[1], bones[2], solved["ankle"] as Vector3)
	_limit_turn(skel, bones[1])
	return skel.global_transform * skel.get_bone_global_pose(bones[2]).origin


## The elbow, every frame: of all the places it can be for the wrist to be where it is (a circle round the line from the shoulder to the wrist), the one that costs least. A cost is how far a joint is past
## what a body does: the upper arm more than ARM_BACK_MAX behind the chest's own front, more than ARM_UP_MAX above the horizontal, more than ARM_OUT_MAX out to the side or ARM_ACROSS_MAX across the chest,
## the forearm more than ARM_WRIST_MAX off the way the hand points; plus a little for being away from the pole the arm usually has (`way`) and from where the elbow was last frame, so that it does not jump.
func _best_elbow(skel: Skeleton3D, root: Vector3, wrist: Vector3, upper_length: float, lower_length: float, way: Vector3, solver_elbow: Vector3) -> Vector3:
	var to_wrist := wrist - root
	var distance := clampf(to_wrist.length(), absf(upper_length - lower_length) + 0.001, upper_length + lower_length - 0.001)
	if to_wrist.length() < 0.0001:
		return solver_elbow
	var u := to_wrist.normalized()
	var along := (upper_length * upper_length - lower_length * lower_length + distance * distance) / (2.0 * distance)
	var radius := sqrt(maxf(upper_length * upper_length - along * along, 0.0))
	var center := root + u * along
	var reference := way - u * way.dot(u)
	if reference.length_squared() < 0.0001:
		reference = solver_elbow - center
	reference = reference.normalized()
	var q := u.cross(reference).normalized()
	var skeleton_basis := skel.global_transform.basis.orthonormalized()
	var forward_rest := (skeleton_basis.inverse() * Vector3(body_forward.x, 0.0, body_forward.z)).normalized()
	var up_rest := skeleton_basis.inverse() * Vector3.UP
	var chest := skel.find_bone(player_body.resolve_bone_name(&"Spine2")) if player_body != null else -1
	var delta := Basis.IDENTITY
	if chest >= 0:
		delta = skel.get_bone_global_pose(chest).basis.orthonormalized() * skel.get_bone_global_rest(chest).basis.orthonormalized().inverse()
	var front := (delta * forward_rest).normalized()
	var up := (delta * up_rest).normalized()
	var right := front.cross(up).normalized()
	var aim_local := (skeleton_basis.inverse() * hand_aim).normalized() if hand_aim != Vector3.ZERO else Vector3.ZERO
	var best := INF
	var best_direction := reference
	for step in 72:
		var angle := TAU * float(step) / 72.0
		var direction := reference * cos(angle) + q * sin(angle)
		var elbow := center + direction * radius
		var arm := (elbow - root).normalized()
		var behind := rad_to_deg(asin(clampf(-arm.dot(front), -1.0, 1.0)))
		var raised := rad_to_deg(asin(clampf(arm.dot(up), -1.0, 1.0)))
		var out := rad_to_deg(asin(clampf(arm.dot(right), -1.0, 1.0)))
		var cost := 0.0
		cost += pow(maxf(behind - ARM_BACK_MAX, 0.0), 2.0)
		cost += pow(maxf(raised - ARM_UP_MAX, 0.0), 2.0)
		cost += pow(maxf(out - ARM_OUT_MAX, 0.0), 2.0)
		cost += pow(maxf(-out - ARM_ACROSS_MAX, 0.0), 2.0)
		if aim_local != Vector3.ZERO:
			var forearm := (wrist - elbow).normalized()
			cost += pow(maxf(rad_to_deg(forearm.angle_to(aim_local)) - ARM_WRIST_MAX, 0.0), 2.0)
		cost += 0.004 * pow(rad_to_deg(absf(angle) if angle <= PI else TAU - angle), 2.0) # (away from the usual pole)
		if _elbow_direction.length_squared() > 0.5:
			cost += 0.01 * pow(rad_to_deg(direction.angle_to(_elbow_direction)), 2.0) # (away from last frame's)
		if cost < best:
			best = cost
			best_direction = direction
	if _elbow_direction.length_squared() > 0.5:
		best_direction = _elbow_direction.slerp(best_direction, ELBOW_FOLLOW).normalized() if _elbow_direction.dot(best_direction) < 0.9999 else best_direction
	_elbow_direction = best_direction
	debug_arm_cost = best
	return center + best_direction * radius


## Turns the hand about the forearm so its palm faces `palm_facing` (by `palm_roll`).
func _turn_palm_to(skel: Skeleton3D, side: StringName) -> void:
	if palm_roll <= 0.0 or player_body == null:
		return
	var aim_share := hand_aim_weight if hand_aim != Vector3.ZERO else 0.0
	if aim_share < 1.0:
		_roll_palm(skel, side, palm_roll * (1.0 - aim_share))
	if aim_share > 0.0:
		_aim_palm(skel, side, palm_roll * aim_share)


## The whole hand: fingers along `hand_aim`, palm to `palm_facing` (rotated about the wrist), by `amount`.
func _aim_palm(skel: Skeleton3D, side: StringName, amount: float) -> void:
	var hand: int = _bones[side][2]
	var normal := _palm_normal(skel, side)
	var fingers := _fingers_direction(skel, side)
	if normal == Vector3.ZERO or fingers == Vector3.ZERO:
		return
	var pose := skel.get_bone_global_pose(hand)
	var to_skeleton := skel.global_transform.basis.inverse()
	var facing := (to_skeleton * palm_facing).normalized()
	var aim := (to_skeleton * hand_aim).normalized()
	var palm_now := (normal - fingers * normal.dot(fingers)).normalized()
	var palm_wanted := (facing - aim * facing.dot(aim)).normalized()
	if palm_now.length_squared() < 0.5 or palm_wanted.length_squared() < 0.5:
		return
	var turn := Basis(palm_wanted, aim, palm_wanted.cross(aim)) * Basis(palm_now, fingers, palm_now.cross(fingers)).inverse()
	pose.basis = Basis(Quaternion.IDENTITY.slerp(turn.get_rotation_quaternion(), amount)) * pose.basis
	skel.set_bone_global_pose(hand, pose)


## The palm turned about the forearm to face `palm_facing`, by `amount` (the forearm takes a share of the twist), then lifted by `palm_tilt`.
func _roll_palm(skel: Skeleton3D, side: StringName, amount: float) -> void:
	var hand: int = _bones[side][2]
	var normal := _palm_normal(skel, side)
	if normal == Vector3.ZERO:
		return
	var pose := skel.get_bone_global_pose(hand)
	var to_skeleton := skel.global_transform.basis.inverse()
	var facing := (to_skeleton * palm_facing).normalized()
	var axis := (pose.origin - skel.get_bone_global_pose(_bones[side][1]).origin).normalized()
	var from := (normal - axis * normal.dot(axis)).normalized()
	var to := (facing - axis * facing.dot(axis)).normalized()
	if from.length_squared() < 0.5 or to.length_squared() < 0.5:
		return
	var roll := from.signed_angle_to(to, axis) * amount
	var forearm_roll := roll * FOREARM_TWIST # (the forearm takes a share of the twist, so the skin does not collapse at the wrist)
	var forearm: int = _bones[side][1]
	var forearm_pose := skel.get_bone_global_pose(forearm)
	forearm_pose.basis = Basis(axis, forearm_roll) * forearm_pose.basis
	skel.set_bone_global_pose(forearm, forearm_pose)
	pose = skel.get_bone_global_pose(hand) # (it turned with the forearm)
	pose.basis = Basis(axis, roll - forearm_roll) * pose.basis
	skel.set_bone_global_pose(hand, pose)
	if palm_tilt != 0.0:
		var fingers_now := _fingers_direction(skel, side)
		var normal_now := _palm_normal(skel, side)
		if fingers_now != Vector3.ZERO and normal_now != Vector3.ZERO:
			pose = skel.get_bone_global_pose(hand)
			pose.basis = Basis(fingers_now.cross(normal_now).normalized(), palm_tilt * amount) * pose.basis
			skel.set_bone_global_pose(hand, pose)


## Wrist to the middle of the finger bases (skeleton space), the way the fingers point.
func _fingers_direction(skel: Skeleton3D, side: StringName) -> Vector3:
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var sum := Vector3.ZERO
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "1")))
		if base_bone < 0:
			return Vector3.ZERO
		sum += _knuckle_at(skel, base_bone, _bones[side][2])
	return (sum * 0.25 - skel.get_bone_global_pose(_bones[side][2]).origin).normalized()


## Where a finger's knuckle is as the hand bone carries it (skeleton space): its rest place in the hand's frame, so the palm's frame does not move with the palm's cup (`_cup_knuckle`), only with the hand.
func _knuckle_at(skel: Skeleton3D, knuckle: int, hand: int) -> Vector3:
	if not _knuckle_in_hand.has(knuckle): # (its rest place in the hand's frame, worked out once: asked for many times a frame, and the skeleton's rest transforms are not cheap to read)
		_knuckle_in_hand[knuckle] = skel.get_bone_global_rest(hand).affine_inverse() * skel.get_bone_global_rest(knuckle).origin
	return skel.get_bone_global_pose(hand) * (_knuckle_in_hand[knuckle] as Vector3)


## The palm of the right hand in the rest pose, in the hand bone's own frame (what an item held in the hand is placed by): `surface` (the middle of the palm's surface), `normal` (out of the palm),
## `fingers` (wrist to knuckles) and `bend` (the axis the fingers curl about: fingers x normal, along a handle the fingers close round). Empty when the rig has no finger bones.
static func palm_frame_rest(skel: Skeleton3D, body: PlayerBody) -> Dictionary:
	var hand := skel.find_bone(body.resolve_bone_name(&"RightHand"))
	if hand < 0:
		return {}
	var rest_hand := skel.get_bone_global_rest(hand)
	var bases: Array[Vector3] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(body.resolve_bone_name(StringName("RightHand" + finger + "1")))
		if base_bone < 0:
			return {}
		bases.append(skel.get_bone_global_rest(base_bone).origin)
	var wrist := rest_hand.origin
	var knuckles := (bases[0] + bases[1] + bases[2] + bases[3]) * 0.25
	var normal := (bases[0] - wrist).cross(bases[3] - wrist).normalized()
	if normal.dot(Vector3.DOWN) < 0.0: # (the rigs rest with the palms down)
		normal = -normal
	var to_local := rest_hand.basis.orthonormalized().inverse()
	var fingers := (to_local * (knuckles - wrist)).normalized()
	var normal_local := to_local * normal
	return {
		"surface": rest_hand.affine_inverse() * ((wrist + knuckles) * 0.5 + normal * PALM_SKIN),
		"normal": normal_local,
		"fingers": fingers,
		"bend": fingers.cross(normal_local).normalized(),
	}


## The palm's outward normal (skeleton space): the cross product of the index and pinky bases seen from the wrist, signed to point down in the rest pose.
func _palm_normal(skel: Skeleton3D, side: StringName) -> Vector3:
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var index := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "Index1")))
	var pinky := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "Pinky1")))
	var hand: int = _bones[side][2]
	if index < 0 or pinky < 0:
		return Vector3.ZERO
	var rest_origin := skel.get_bone_global_rest(hand).origin
	var rest_normal := (skel.get_bone_global_rest(index).origin - rest_origin).cross(skel.get_bone_global_rest(pinky).origin - rest_origin)
	var palm_sign := 1.0 if rest_normal.dot(Vector3.DOWN) > 0.0 else -1.0
	var origin := skel.get_bone_global_pose(hand).origin
	return (_knuckle_at(skel, index, hand) - origin).cross(_knuckle_at(skel, pinky, hand) - origin).normalized() * palm_sign


## Closes the fingers round the item: each finger bends about its own axis (the finger's direction x the palm's normal: towards the palm) over its three joints, by the least that brings the knuckle joints or the
## tip to the item's surface (a bisection on forward kinematics of the chain), so every finger ends touching the item whatever its size, and the thumb comes across the other way. The item is a ball, or a
## cylinder (a handle, a shaft) when `grip_axis_local` is set. The curl each finger has follows the curl it should have (`GRIP_RATE`), so the hand closes and opens over a few frames, not in one.
func _grip_fingers(skel: Skeleton3D, side: StringName) -> void:
	if grip_radius <= 0.0 or player_body == null:
		return
	_deadline_us = Time.get_ticks_usec() + REFINE_BUDGET_US
	var hand: int = _bones[side][2]
	var normal := _palm_normal(skel, side)
	if normal == Vector3.ZERO:
		return
	var hand_pose := skel.get_bone_global_pose(hand)
	_surface_real = use_real_item_shape and item_collider != null and item_collider.is_inside_tree() and Engine.get_physics_frames() - _collider_born >= 3 # (a new collider answers "far" to every query for the first frames: the stand-in is used until it is there)
	if _surface_real:
		item_collider.place(skel.global_transform * hand_pose * item_model_local) # (the item where the hand has it in this pass, for the shape queries)
	var center := hand_pose * grip_local
	var half_axis := (hand_pose.basis.orthonormalized() * grip_axis_local) * grip_half_length if grip_axis_local != Vector3.ZERO else Vector3.ZERO
	_grip_center = center
	_grip_half_axis = half_axis
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var bases: Array[Vector3] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "1")))
		if base_bone >= 0:
			bases.append(_knuckle_at(skel, base_bone, hand))
	if bases.size() == 4:
		var wrist := hand_pose.origin
		var knuckles := (bases[0] + bases[1] + bases[2] + bases[3]) * 0.25
		var palm_surface := (wrist + knuckles) * 0.5 + normal * PALM_SKIN
		debug_palm_gap = (center - palm_surface).dot(normal) - grip_radius
		var to_world := skel.global_transform.basis
		debug_palm_world = {"normal": (to_world * normal).normalized(), "fingers": (to_world * (knuckles - wrist)).normalized(), "forearm": (to_world * (wrist - skel.get_bone_global_pose(_bones[side][1]).origin)).normalized()}
		debug_ideal_local = hand_pose.affine_inverse() * (palm_surface + normal * (grip_radius + 0.004) + (knuckles - wrist).normalized() * PALM_SHIFT)
	for finger in FINGERS:
		if only_digit != "" and finger != only_digit:
			continue # (single-digit lab: the others stay as the relaxed hand has them)
		var chain: Array[int] = []
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + str(joint + 1))))
			if bone >= 0:
				chain.append(bone)
		if chain.size() < 3:
			continue
		if FINGER_SPREAD.has(finger) and bases.size() == 4: # (fan the finger out from the middle one, away from its neighbour, before it curls: the fingers do not lie on top of each other)
			_spread_finger(skel, chain[0], chain[1], normal, (bases[3] - bases[0]).normalized(), (FINGER_SPREAD[finger] as float) * clampf(grip_radius / 0.04, 0.6, 1.4) * _grip_amount)
		var points: Array[Vector3] = []
		for bone in chain:
			points.append(skel.get_bone_global_pose(bone).origin)
		if chain.size() == 3: # (no leaf bone: the tip is a little past the last joint)
			points.append(_virtual_tip(skel, chain))
		if finger == "Thumb": # (the thumb opposes the fingers: a few passes of CCD put its tip on the item's surface, nearest point first)
			var _p_thumb_surface := Time.get_ticks_usec()
			_thumb_to_surface(skel, chain, center, half_axis, skel.get_bone_global_pose(hand))
			phase_now["thumb_surface"] = phase_now.get("thumb_surface", 0) + Time.get_ticks_usec() - _p_thumb_surface
			for joint in points.size():
				if joint < chain.size():
					points[joint] = skel.get_bone_global_pose(chain[joint]).origin
			if chain.size() == 3:
				points[3] = _virtual_tip(skel, chain)
		if finger == "Thumb": # (the CCD is the thumb's whole pose: the finger bend below would open it again to get its middle joint out of the item)
			debug_grip[finger] = _shape_distance(_thumb_tip(skel, chain), center, half_axis) - grip_radius
			_record_finger(skel, hand, chain, finger)
			debug_clip[finger] = _skin_penetration(skel, chain, finger, center, half_axis)
			continue
		if not _closures.is_empty(): # (the fingers close on the item in the relax pass, each by the closure its own skin found: here only what the labs read is recorded)
			var tip_here := _thumb_tip(skel, chain)
			debug_tip_up[finger] = (tip_here - center).dot(normal)
			debug_grip[finger] = _surface(tip_here, center, half_axis)
			_record_finger(skel, hand, chain, finger)
			debug_clip[finger] = _skin_penetration(skel, chain, finger, center, half_axis)
			debug_segments[finger] = _segment_gaps(skel, chain, finger, center, half_axis)
			continue
		var axis := (points[1] - points[0]).normalized().cross(normal).normalized()
		var limits: Array = CURL_LIMITS[finger]
		var contact := (FINGER_RADIUS[finger] as float) + GRIP_SKIN # (how far from the item's surface the finger's bones are when its skin touches it)
		var caps: Array[float] = [] # (what each joint may still bend before it passes what a hand can do, from the angles the finger has now)
		var before: Array[Vector3] = [hand_pose.origin, points[0], points[1], points[2], points[3]]
		var bends: Array[float] = []
		var fist: Array = FIST_FLEXION[finger]
		for k in 3:
			var now := _hinge_angle(before[k + 1] - before[k], before[k + 2] - before[k + 1], axis)
			bends.append(now)
			caps.append(minf((MAX_FLEXION[k] as float), (fist[k] as float) * (CLOSE_LIMIT_KNUCKLE if k == 0 else CLOSE_LIMIT)) - now) # (a finger never closes past what the hand's skin takes: `CLOSE_LIMIT` of a fist, and not past what a hand can do)
		var wanted_angles: Array[float] = [0.0, 0.0, 0.0]
		var solve_key := [_item_shape_id, item_model_local, grip_radius, _surface_real, snappedf(relax_scale, 0.01), snappedf(reach_open, 0.05), snappedf(_relax_amount, 0.05), caps]
		var cached: Dictionary = _solve_cache.get(finger, {})
		if cached.get("key", []) == solve_key: # (the item is fixed in the hand and the finger starts from the same pose: the same solution as the last frame, not worth thousands of shape queries)
			wanted_angles = cached["angles"]
		elif CLOSE_LIKE_A_FIST or _chain_gap(points, axis, limits, 0.0, center, half_axis, caps) >= contact - SINK_BACK_OFF: # (closing like a fist never opens a finger: one that already touches stays where it is) # (not sunk into the item: the joints close one after the other, the knuckle first, each until the rest of the finger touches: the finger lies along the item's side and the tip wraps over it)
			var lows: Array[float] = [0.0, 0.0, 0.0] # (a finger that already touches stays as it is at that joint: it is not opened, only closed until it meets the item)
			wanted_angles = _close_until_contact(points, axis, caps, FIST_FLEXION[finger], center, half_axis, (FINGER_RADIUS[finger] as float) * CLOSE_CONTACT_SHARE + GRIP_SKIN) if CLOSE_LIKE_A_FIST else _wrap_angles(points, axis, caps, lows, center, half_axis, contact)
		else: # (the relaxed fingers are inside the item: open them out until they touch)
			var low := -GRIP_OPEN
			var high := 0.0
			for step in 12:
				var mid := (low + high) * 0.5
				if _chain_gap(points, axis, limits, mid, center, half_axis, caps) <= contact:
					high = mid
				else:
					low = mid
			for joint in 3:
				wanted_angles[joint] = maxf((limits[joint] as float) * high, -bends[joint]) # (opening stops at the straight finger, never bends it backwards)
		_solve_cache[finger] = {"key": solve_key, "angles": wanted_angles}
		var smooth := 1.0 - exp(-GRIP_RATE * _grip_delta)
		var held: Array = _finger_angles.get(finger, [0.0, 0.0, 0.0]) as Array
		var angles: Array[float] = []
		for joint in 3:
			var angle: float = lerpf(held[joint] as float, wanted_angles[joint], smooth) if _finger_angles.has(finger) and _grip_amount > 0.05 else wanted_angles[joint] * _grip_amount
			angles.append(angle)
		_finger_angles[finger] = angles.duplicate()
		_finger_curl[finger] = angles[0] / maxf(limits[0] as float, 0.001) # (the knuckle's share of its limit, for the labs)
		for joint in 3:
			var pose := skel.get_bone_global_pose(chain[joint])
			pose.basis = Basis(axis, angles[joint] * _grip_amount) * pose.basis
			skel.set_bone_global_pose(chain[joint], pose)
		var tip := _thumb_tip(skel, chain)
		debug_tip_up[finger] = (tip - center).dot(normal)
		debug_grip[finger] = _surface(tip, center, half_axis)
		_record_finger(skel, hand, chain, finger)
		debug_clip[finger] = _skin_penetration(skel, chain, finger, center, half_axis)
		debug_segments[finger] = _segment_gaps(skel, chain, finger, center, half_axis)
	if not _closures.is_empty():
		var _p_refine_closures := Time.get_ticks_usec()
		_refine_closures(skel, center, half_axis)
		phase_now["refine_closures"] = phase_now.get("refine_closures", 0) + Time.get_ticks_usec() - _p_refine_closures
	var _p_thumb_step := Time.get_ticks_usec()
	_thumb_step(skel, center, half_axis)
	phase_now["thumb_step"] = phase_now.get("thumb_step", 0) + Time.get_ticks_usec() - _p_thumb_step
	var _p_spread_apart := Time.get_ticks_usec()
	_spread_apart(skel)
	phase_now["spread_apart"] = phase_now.get("spread_apart", 0) + Time.get_ticks_usec() - _p_spread_apart
	if palm_check_on and Engine.get_physics_frames() % 6 == 0:
		var _p_palm_clipping := Time.get_ticks_usec()
		debug_palm_clip = palm_clipping(skel) # (the hand holding an item)
		phase_now["palm_clipping"] = phase_now.get("palm_clipping", 0) + Time.get_ticks_usec() - _p_palm_clipping
	if palm_check_on and Engine.get_physics_frames() % 6 == 3:
		var _p_grip_coverage := Time.get_ticks_usec()
		debug_coverage = grip_coverage(skel, center, half_axis)
		phase_now["grip_coverage"] = phase_now.get("grip_coverage", 0) + Time.get_ticks_usec() - _p_grip_coverage
	if contact_view_touch > 0.0 and (Engine.get_physics_frames() % 10 == 0 or _contact_view_late): # (the labs' contact view: measured here, where the pose is final; a frame whose pass is long already leaves it to the next one)
		if _refine_budget_on and Time.get_ticks_usec() - _pass_start_us > CONTACT_VIEW_AFTER_US:
			_contact_view_late = true
		else:
			_contact_view_late = false
			var _p_contact_report := Time.get_ticks_usec()
			debug_contacts = contact_report(skel, contact_view_touch)
			phase_now["contact_report"] = phase_now.get("contact_report", 0) + Time.get_ticks_usec() - _p_contact_report


## The share of a fist each finger closes to on the item in the hand. It starts from the item's own closure (`Item.grip_closure`, the largest at which the hand's real skin touches the item's real mesh without
## going in, all four fingers alike: `hand_grab_lab --grab-check` with `CLOSURE=<share>`) and is then refined per finger (`_refine_closures`); the thumb follows the others. Zero: the fingers search for the surface.
## Neighbouring fingers do not go into each other round an item: once the grip is on, every few frames each pair's skin is looked at (`skin_clipping`), and where two are in each other the outer one
## (the index away from the middle finger, the ring and the little finger towards the little finger's side) fans out at its knuckle a little more (`_spread_extra`, used by `_relax_hand`), until the
## grip has settled (`SPREAD_CHECKS` looks: the fingers are still closing on the item for the first of them).
func _spread_apart(skel: Skeleton3D) -> void:
	if _grip_amount < 0.5 or _spread_checks >= SPREAD_CHECKS:
		return
	if _refine_budget_on and Time.get_ticks_usec() > _deadline_us:
		return # (out of this frame's time: the look waits for the next one)
	_spread_checks += 1
	var clip := skin_clipping(skel, 0.012, [["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"], ["Thumb", "Index"]])
	var thumb_depth := maxf(clip.get("Thumb>Index", 0.0) as float, clip.get("Index>Thumb", 0.0) as float) * 0.001
	if _logic_available() and OS.get_environment("NONATIVESPREAD") == "": # (the look's decision in C++; the script's below is the same, kept as the fallback)
		_spread_apart_native(clip, thumb_depth)
		return
	if thumb_depth > SPREAD_PRESS: # (the index's tip and the thumb round the item: the index's end joint opens and stays so, the bone stops where it meets the thumb)
		if not _joint_extra.has("Index"):
			_joint_extra["Index"] = [0.0, 0.0, 0.0]
		var extra: Array = _joint_extra["Index"]
		var blocked: Array = _joint_blocked.get("Index", [false, false, false])
		for joint in [2, 1]: # (the end joint first, then the middle one once the end joint is as open as it goes; round an item the thumb is laid by the item, not by the index, so it does not follow)
			if (extra[joint] as float) > -JOINT_EXTRA_MAX:
				extra[joint] = maxf((extra[joint] as float) - SPREAD_STEP * minf(thumb_depth / SPREAD_PRESS, 10.0), -JOINT_EXTRA_MAX) # (a deep one at once: it is seen)
				blocked[joint] = true
				_index_thumb_blocked = true
				break
		_joint_blocked["Index"] = blocked
	for pair in [["Index", "Middle", "Index"], ["Middle", "Ring", "Ring"], ["Ring", "Pinky", "Pinky"]]:
		var depth := maxf(clip.get("%s>%s" % [pair[0], pair[1]], 0.0) as float, clip.get("%s>%s" % [pair[1], pair[0]], 0.0) as float) * 0.001
		if depth > SPREAD_PRESS:
			var mover: String = pair[2]
			_spread_extra[mover] = minf((_spread_extra.get(mover, 0.0) as float) + SPREAD_STEP * minf(depth / SPREAD_PRESS, 3.0), SPREAD_MAX)
			if (_cup.get(mover, 0.0) as float) > 0.0: # (a cupped finger lies lower than its neighbour, its tip curls in under it: the cup gives way too, and does not close again)
				_cup[mover] = maxf((_cup[mover] as float) - SPREAD_STEP * minf(depth / SPREAD_PRESS, 3.0), 0.0)
				_cup_blocked[mover] = true


## `_spread_apart`'s decision from the depths `clip` found, in C++ (`GripLogicNative.spread_step`), applied to the state the script keeps.
func _spread_apart_native(clip: Dictionary, thumb_depth: float) -> void:
	var movers := ["Index", "Ring", "Pinky"]
	var pair_depths := PackedFloat64Array()
	for pair in [["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"]]:
		pair_depths.append(maxf(clip.get("%s>%s" % [pair[0], pair[1]], 0.0) as float, clip.get("%s>%s" % [pair[1], pair[0]], 0.0) as float) * 0.001)
	var cups := PackedFloat64Array()
	var spreads := PackedFloat64Array()
	for mover in movers:
		cups.append(_cup.get(mover, 0.0))
		spreads.append(_spread_extra.get(mover, 0.0))
	var index_extra: Array = _joint_extra.get("Index", [0.0, 0.0, 0.0])
	var index_blocked: Array = _joint_blocked.get("Index", [false, false, false])
	var answer: Dictionary = _logic_native.call("spread_step", {"consts": _logic_constants(), "thumb_depth": thumb_depth, "pair_depths": pair_depths, "cup": cups, "spread_extra": spreads,
		"index_extra": PackedFloat64Array(index_extra), "index_blocked": PackedInt32Array([1 if index_blocked[0] else 0, 1 if index_blocked[1] else 0, 1 if index_blocked[2] else 0])})
	if answer["thumb_branch"]:
		if not _joint_extra.has("Index"):
			_joint_extra["Index"] = [0.0, 0.0, 0.0]
		var extra: Array = _joint_extra["Index"]
		var native_extra: PackedFloat64Array = answer["index_extra"]
		var native_blocked: PackedInt32Array = answer["index_blocked"]
		var blocked_out: Array = _joint_blocked.get("Index", [false, false, false])
		for k in 3:
			extra[k] = native_extra[k]
			blocked_out[k] = native_blocked[k] != 0
		_joint_blocked["Index"] = blocked_out
		if answer["index_thumb_blocked"]:
			_index_thumb_blocked = true
	var spread_out: PackedFloat64Array = answer["spread_extra"]
	var cup_out: PackedFloat64Array = answer["cup"]
	var cup_blocked: PackedInt32Array = answer["cup_blocked"]
	for i in 3:
		if pair_depths[i] > SPREAD_PRESS:
			_spread_extra[movers[i]] = spread_out[i]
			if cups[i] > 0.0:
				_cup[movers[i]] = cup_out[i]
				if cup_blocked[i] != 0:
					_cup_blocked[movers[i]] = true


func _item_closures(_skel: Skeleton3D, _side: StringName) -> Dictionary:
	if item_closure <= 0.0:
		_closures = {}
		_closures_for = &""
		return _closures
	if _closures.is_empty() or _closures_for != _item_shape_id:
		_closures = {"Index": item_closure, "Middle": item_closure, "Ring": item_closure, "Pinky": item_closure}
		_closures_for = _item_shape_id
		_spread_extra = {}
		_spread_checks = 0
		_joint_reopens = {}
		_refine_idle = 0
		_finger_done = {}
		_joint_extra = {}
		_joint_stage = {}
		_joint_blocked = {}
		_joint_last_closed = {}
		_cup = {}
		_index_thumb_blocked = false
		_cup_blocked = {}
		_cup_last = {}
		_thumb_flex = [0.0, 0.0]
		_shaft_thin = SHAFT_THIN_START.duplicate()
		_shaft_ok = [-SHAFT_THIN_MIN, -SHAFT_THIN_MIN, -SHAFT_THIN_MIN]
		_shaft_hi = [0.013, 0.013, 0.013]
		_shaft_settled = [false, false, false]
		_shaft_wait = 0
		_thumb_blocked = [false, false]
		_thumb_spent = 0
		_thumb_swing_share = 1.0
		_thumb_way = 1.0
		_thumb_wrap_angle = THUMB_WRAP_ANGLE
		_thumb_found = []
	var total := 0.0
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		total += _closures[finger] as float
	_closures["Thumb"] = total / 4.0 * 0.9
	return _closures


## While the grip is on the item and the item sits in the hand, each finger closes a little more every frame until some of its real skinned skin goes into the item's real mesh, then steps back and stays: each finger
## ends at its own largest closure that does not sink in, which is where it meets the mesh. The item is fixed in the hand, so the result is kept; a new item starts it again.
func _refine_closures(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> void:
	if not _surface_real or _grip_amount < 0.97:
		return
	if _refine_idle >= 4: # (the closures have settled: the bones are still kept out of the item as the hand moves, looked at every few frames: it costs about a millisecond a look)
		if Engine.get_physics_frames() % HELD_CHECK_EVERY != 0:
			return
		for n in 4:
			var finger: String = FINGERS[(n + _refine_turn) % 4]
			if n > 0 and _refine_budget_on and Time.get_ticks_usec() > _deadline_us: # (out of this frame's time: the rest next time, from where this one stopped)
				_refine_turn = (n + _refine_turn) % 4
				break
			if _finger_done.get(finger, false) and (only_digit == "" or finger == only_digit):
				_refine_joints(skel, finger, center, half_axis)
		return
	_ensure_hand_skin(skel)
	if _hand_skin.is_empty():
		_refine_idle = 0 # (the hand's skin is not known yet: look again, do not call the fingers done)
		return
	var changed := false
	var out_of_time := false
	for n in 4:
		var finger: String = FINGERS[(n + _refine_turn) % 4]
		if n > 0 and _refine_budget_on and Time.get_ticks_usec() > _deadline_us: # (out of this frame's time: the fingers not yet looked at wait for the next frame, which starts with them)
			_refine_turn = (n + _refine_turn) % 4
			out_of_time = true
			break
		if only_digit != "" and finger != only_digit:
			continue
		if _finger_done.get(finger, false):
			if _refine_joints(skel, finger, center, half_axis):
				changed = true
			continue
		var records: Array = _hand_skin.get(finger, [])
		if records.is_empty():
			_finger_done[finger] = true
			continue
		var nearest := INF
		if item_collider != null and item_collider.native != null and _contact_native != null: # (the finger's skin against the item in C++: its nearest point is the nearest of its three bones')
			for gap in _bone_gaps(skel, finger, center, half_axis):
				nearest = minf(nearest, gap)
		else:
			for record in records:
				var position := Vector3.ZERO
				var weight_sum := 0.0
				for influence in record[1]:
					position += (skel.get_bone_global_pose(influence[0] as int) * (influence[1] as Transform3D) * (record[0] as Vector3)) * (influence[2] as float)
					weight_sum += influence[2] as float
				if weight_sum >= 0.5:
					var distance := _surface(position / weight_sum, center, half_axis)
					nearest = minf(nearest, distance)
		if _logic_available() and OS.get_environment("NONATIVECLOSURE") == "": # (the closing step in C++)
			var closing: Dictionary = _logic_native.call("closure_step", {"consts": _logic_constants(), "nearest": nearest, "closure": _closures[finger]})
			_closures[finger] = closing["closure"]
			if closing["done"]:
				_finger_done[finger] = true
		elif nearest < -REFINE_PRESS: # (its skin has pressed in a little, as flesh does: back off and stop)
			_closures[finger] = maxf((_closures[finger] as float) - REFINE_STEP * REFINE_BACK_OFF, 0.0)
			_finger_done[finger] = true
		elif (_closures[finger] as float) >= REFINE_MAX:
			_finger_done[finger] = true
		else:
			_closures[finger] = minf((_closures[finger] as float) + REFINE_STEP, REFINE_MAX)
		changed = true
	if _refine_budget_on and not out_of_time:
		_refine_turn = (_refine_turn + 1) % 4 # (the next frame starts with another finger: none is always last)
	_refine_idle = 0 if changed or out_of_time else _refine_idle + 1


## After a finger has met the item as a whole, each of its bones gets its own extra closing (`_joint_extra`, the share of a fist beyond the finger's closure, one value per joint): every frame a bone whose skin is in
## the item opens its joint a little, and otherwise the first bone from the knuckle whose skin has not met the item closes its joint a little, with steps that shrink, until every bone touches or the steps are spent.
## True while it still changes something.
func _refine_joints(skel: Skeleton3D, finger: String, center: Vector3, half_axis: Vector3) -> bool:
	var near := _bone_gaps(skel, finger, center, half_axis)
	if finger == "Index" and _index_thumb_blocked: # (the index gave way to the thumb while the thumb was still finding its place: once the thumb is out of it, its joints may close again (the search stops them where the thumb is, as anything else))
		var thumb_clip := skin_clipping(skel, 0.012, [["Thumb", "Index"]])
		if maxf(thumb_clip.get("Thumb>Index", 0.0) as float, thumb_clip.get("Index>Thumb", 0.0) as float) <= 0.0:
			_index_thumb_blocked = false
			var unblocked: Array = _joint_blocked.get("Index", [false, false, false])
			unblocked[1] = false
			unblocked[2] = false
			_joint_blocked["Index"] = unblocked
			_joint_stage["Index"] = mini(_joint_stage.get("Index", 0) as int, JOINT_REFINE_FRAMES - 60)
	var palm := palm_clipping(skel, [finger]) # (the palm is in the way too: a fingertip that wraps round a handle meets it, and stops there as on the item)
	var in_palm: Array = palm.get(finger + "_bones", [0.0, 0.0, 0.0])
	var native_step := _refine_joints_native(skel, finger, near, in_palm) if OS.get_environment("NONATIVEJOINTS") == "" else {}
	var cup_before: float = _cup.get(finger, 0.0)
	if not native_step.is_empty() and OS.get_environment("LOGICCMP") == "":
		var palm_adjusted := native_step["near"] as PackedFloat64Array
		for k in 3:
			near[k] = palm_adjusted[k] # (`near` is the array `_bone_gaps` keeps for the labs' readout: the script's version adjusts it in place for the palm, so this does too)
		return _refine_joints_apply(skel, finger, native_step)
	for k in range(1, 3):
		var depth: float = (in_palm[k] as float) * 0.001
		if depth > 0.0 and near[k] != INF:
			near[k] = minf(near[k], -depth - (REFINE_PRESS_MAX - FIST_CLIP_END)) # (as deep in as the palm allows, `FIST_CLIP_END`, counts as pressed in as far as the item allows)
	var spent: int = _joint_stage.get(finger, 0) # (frames this finger's bones have been closed for)
	var step := JOINT_EXTRA_STEP * (1.0 - minf(float(spent) / JOINT_REFINE_FRAMES, 1.0)) + 0.002
	var extra: Array = _joint_extra.get(finger, [0.0, 0.0, 0.0])
	var blocked: Array = _joint_blocked.get(finger, [false, false, false])
	var last_closed: int = _joint_last_closed.get(finger, -1)
	var changed := false
	if (_cup.get(finger, 0.0) as float) > 0.0 and _under_neighbour(skel, finger): # (the cup has brought this finger in under its neighbour: it gives way at once, whatever else the finger is doing, and does not close again)
		_cup[finger] = maxf((_cup[finger] as float) - 0.05, 0.0)
		_cup_blocked[finger] = true
		changed = true
	for k in 3: # (a bone whose skin is in the item opens a joint, whatever the budget: nothing may stay inside)
		if near[k] != INF and near[k] < -REFINE_PRESS_MAX:
			if k == 0 and _cup_last.get(finger, false) and (_cup.get(finger, 0.0) as float) > 0.0: # (the cup brought the first bone in: it opens, and does not close again)
				_cup[finger] = maxf((_cup[finger] as float) - maxf(step, 0.01), 0.0)
				_cup_blocked[finger] = true
				changed = true
				continue
			var culprit := k # (the joint that was closed last, if it is at or before this bone: that is what pushed the bone in; else the one at or before it that is closed the most beyond the finger's closure)
			if last_closed >= 0 and last_closed < k and near[last_closed] != INF and (near[last_closed] as float) > -REFINE_PRESS_MIN: # (a joint nearer the hand is still bringing its bone onto the item: this bone, already on it, opens its own joint (or, at its limit, the one behind it, down to the joint after the closing one) and keeps lying on it, so the finger wraps; the nearer joint is not stopped)
				var giver := -1
				for j in range(k, last_closed, -1):
					var bend_after := _joint_bend(skel, finger, j) - ((FIST_FLEXION[finger] as Array)[j] as float) * maxf(step, 0.01)
					if (extra[j] as float) > -JOINT_EXTRA_MAX and bend_after >= (JOINT_COUPLING_END if j == 2 else (JOINT_COUPLING_MIDDLE_FINGER if finger == "Middle" else JOINT_COUPLING)) * _joint_bend(skel, finger, j - 1): # (a finger curls at all its joints together: a joint does not open below a share of the one before it, or the finger lies flat on the item like a plank)
						giver = j
						break
				if giver >= 0:
					extra[giver] = maxf((extra[giver] as float) - maxf(step, 0.01), -JOINT_EXTRA_MAX)
					changed = true
					continue
			if last_closed >= 0 and last_closed <= k and (extra[last_closed] as float) > -JOINT_EXTRA_MAX:
				culprit = last_closed
			else:
				for j in k + 1:
					if (extra[j] as float) > (extra[culprit] as float):
						culprit = j
			var opened := maxf((extra[culprit] as float) - maxf(step, 0.01), -JOINT_EXTRA_MAX)
			blocked[culprit] = true
			if not is_equal_approx(opened, extra[culprit] as float): # (nothing left to open: that is not a change, or the search would never end)
				extra[culprit] = opened
				changed = true
	var all_clear := true # (the whole finger clearly off the item (it settled in the hand after the finger was stopped): its stopped joints close again, its search goes on a while; at most `JOINT_REOPENS` times)
	for k in 3:
		if near[k] == INF or (near[k] as float) <= JOINT_UNBLOCK_GAP:
			all_clear = false
	if all_clear and not changed and (_joint_reopens.get(finger, 0) as int) < JOINT_REOPENS and (spent >= JOINT_REFINE_FRAMES or (blocked[0] and blocked[1] and blocked[2])):
		blocked = [false, false, false]
		_cup_blocked[finger] = false
		spent = mini(spent, JOINT_REFINE_FRAMES - 60)
		_joint_reopens[finger] = (_joint_reopens.get(finger, 0) as int) + 1
	elif not changed and near[0] != INF and (near[0] as float) > JOINT_UNBLOCK_GAP and blocked[0] and (_joint_reopens.get(finger, 0) as int) < JOINT_REOPENS and spent >= JOINT_REFINE_FRAMES: # (the first bone clearly off the item while the others lie on it: the knuckle closes again (it was stopped when another bone went in), the outer joints give for it as it does)
		blocked[0] = false
		spent = JOINT_REFINE_FRAMES - 60
		_joint_reopens[finger] = (_joint_reopens.get(finger, 0) as int) + 1
	if not changed and spent < JOINT_REFINE_FRAMES:
		for k in 3:
			var bend_after := _joint_bend(skel, finger, k) + ((FIST_FLEXION[finger] as Array)[k] as float) * step # (the joint's bend as the bones make it, once closed by this step)
			var cup_now := k == 0 and PALM_CUP.has(finger) and not _no_cup and bend_after > deg_to_rad(CUP_FROM_KNUCKLE) # (past this the knuckle waits for the cup: a little finger bent all the way at its knuckle turns in under the ring finger)
			if near[k] != INF and near[k] > -REFINE_PRESS_MIN and (extra[k] as float) < (JOINT_EXTRA_MAX_END if k == 2 else JOINT_EXTRA_MAX) and not (blocked[k] as bool) and bend_after <= (MAX_FLEXION[k] as float) - JOINT_LIMIT_ROOM and not (cup_now and (_cup.get(finger, 0.0) as float) < (PALM_CUP[finger] as float) and not _cup_blocked.get(finger, false)):
				extra[k] = (extra[k] as float) + step
				_joint_last_closed[finger] = k
				_cup_last[finger] = false
				changed = true
				spent += 1
				break
			if k == 0 and near[0] != INF and near[0] > -REFINE_PRESS_MIN and PALM_CUP.has(finger) and not _no_cup and (_cup.get(finger, 0.0) as float) < (PALM_CUP[finger] as float) and not _cup_blocked.get(finger, false): # (the knuckle can close no further and the first bone is still off: the palm's cup brings it on, as a real hand's little-finger side wraps a handle at the metacarpals; the knuckle first: cupped first, round a thin rod the knuckle came down beside it and the finger hooked over it)
				_cup[finger] = minf((_cup.get(finger, 0.0) as float) + step, PALM_CUP[finger] as float)
				_cup_last[finger] = true
				_joint_last_closed[finger] = 0
				changed = true
				spent += 1
				break
		if not changed:
			spent = JOINT_REFINE_FRAMES
	if OS.get_environment("JOINTTRACE") == finger and changed:
		print("JT %d near=%s extra=%s blocked=%s cup=%s last=%d spent=%d" % [Engine.get_physics_frames(), str(near.map(func(v): return snappedf((v as float) * 1000.0, 0.1) if v != INF else 99.0)), str(extra.map(func(v): return snappedf(v as float, 0.01))), str(blocked), str(_cup.get(finger, 0.0)), _joint_last_closed.get(finger, -1), spent])
	_joint_extra[finger] = extra
	_joint_blocked[finger] = blocked
	_joint_stage[finger] = spent
	debug_bends[finger] = [rad_to_deg(_joint_bend(skel, finger, 0)), rad_to_deg(_joint_bend(skel, finger, 1)), rad_to_deg(_joint_bend(skel, finger, 2))]
	if not native_step.is_empty(): # (the labs, LOGICCMP: the native step was worked out from the same state before the script's, and must have come to the same)
		_compare_logic(finger, native_step, extra, blocked, spent, changed, cup_before)
	return changed


var _logic_native: RefCounted
var _logic_consts: Dictionary = {}
var _logic_cmp_calls := 0
var _logic_cmp_off := 0


## The constants the native decision logic reads, from the same constants the script uses.
func _logic_constants() -> Dictionary:
	if _logic_consts.is_empty():
		_logic_consts = {"REFINE_PRESS_MAX": REFINE_PRESS_MAX, "REFINE_PRESS_MIN": REFINE_PRESS_MIN, "FIST_CLIP_END": FIST_CLIP_END, "FIST_CLIP_THUMB": FIST_CLIP_THUMB, "JOINT_EXTRA_STEP": JOINT_EXTRA_STEP,
			"JOINT_REFINE_FRAMES": JOINT_REFINE_FRAMES, "JOINT_EXTRA_MAX": JOINT_EXTRA_MAX, "JOINT_EXTRA_MAX_END": JOINT_EXTRA_MAX_END, "JOINT_COUPLING": JOINT_COUPLING,
			"JOINT_COUPLING_MIDDLE_FINGER": JOINT_COUPLING_MIDDLE_FINGER, "JOINT_COUPLING_END": JOINT_COUPLING_END, "JOINT_UNBLOCK_GAP": JOINT_UNBLOCK_GAP, "JOINT_REOPENS": JOINT_REOPENS,
			"JOINT_LIMIT_ROOM": JOINT_LIMIT_ROOM, "CUP_FROM_KNUCKLE": CUP_FROM_KNUCKLE, "MAX_FLEXION": PackedFloat64Array(MAX_FLEXION), "SPREAD_PRESS": SPREAD_PRESS,
			"SHAFT_BASE_STEP": SHAFT_BASE_STEP, "SHAFT_THIN_MIN": SHAFT_THIN_MIN, "SHAFT_THIN_MAX": SHAFT_THIN_MAX, "SHAFT_THIN_STEP": SHAFT_THIN_STEP,
			"SHAFT_THIN_RESOLUTION": SHAFT_THIN_RESOLUTION, "SHAFT_TOUCH": SHAFT_TOUCH, "THUMB_REFINE_FRAMES": THUMB_REFINE_FRAMES,
			"REFINE_PRESS": REFINE_PRESS, "REFINE_STEP": REFINE_STEP, "REFINE_BACK_OFF": REFINE_BACK_OFF, "REFINE_MAX": REFINE_MAX, "SPREAD_STEP": SPREAD_STEP, "SPREAD_MAX": SPREAD_MAX, "THUMB_FLEX_STEP": THUMB_FLEX_STEP, "THUMB_WRAP_ANGLE_MAX": THUMB_WRAP_ANGLE_MAX, "THUMB_CLEAR_GAP": THUMB_CLEAR_GAP, "THUMB_BEND_MAX_MCP": THUMB_BEND_MAX_MCP, "THUMB_BEND_MAX_IP": THUMB_BEND_MAX_IP}
	return _logic_consts


func _thumb_logic_available() -> bool:
	return _logic_available() and OS.get_environment("NONATIVETHUMBLOGIC") == ""


func _logic_available() -> bool:
	if _logic_native == null and ClassDB.class_exists(&"GripLogicNative") and OS.get_environment("NONATIVELOGIC") == "":
		_logic_native = ClassDB.instantiate(&"GripLogicNative")
	return _logic_native != null


## One step of a finger's joints worked out in C++ (`GripLogicNative.refine_joints`) from the state the script keeps. Empty: not available (the script's own version runs). Changes nothing.
func _refine_joints_native(skel: Skeleton3D, finger: String, near: Array[float], in_palm: Array) -> Dictionary:
	if not _logic_available():
		return {}
	var cup_now: float = _cup.get(finger, 0.0)
	var input := {
		"consts": _logic_constants(),
		"near": PackedFloat64Array(near),
		"in_palm": PackedFloat64Array([(in_palm[0] as float) * 0.001, (in_palm[1] as float) * 0.001, (in_palm[2] as float) * 0.001]),
		"spent": _joint_stage.get(finger, 0),
		"extra": PackedFloat64Array(_joint_extra.get(finger, [0.0, 0.0, 0.0])),
		"blocked": PackedInt32Array([1 if bool(_joint_blocked.get(finger, [false, false, false])[0]) else 0, 1 if bool(_joint_blocked.get(finger, [false, false, false])[1]) else 0, 1 if bool(_joint_blocked.get(finger, [false, false, false])[2]) else 0]),
		"last_closed": _joint_last_closed.get(finger, -1),
		"cup": cup_now,
		"cup_max": PALM_CUP[finger] if PALM_CUP.has(finger) else -1.0,
		"no_cup": _no_cup,
		"cup_blocked": _cup_blocked.get(finger, false),
		"cup_last": _cup_last.get(finger, false),
		"reopens": _joint_reopens.get(finger, 0),
		"under_neighbour": cup_now > 0.0 and _under_neighbour(skel, finger),
		"bends": PackedFloat64Array([_joint_bend(skel, finger, 0), _joint_bend(skel, finger, 1), _joint_bend(skel, finger, 2)]),
		"flexion": PackedFloat64Array(FIST_FLEXION[finger] as Array),
		"is_middle": finger == "Middle",
	}
	return _logic_native.call("refine_joints", input)


## Puts a native step's answer where the script keeps its state, as the script's own version does, and returns whether it changed anything.
func _refine_joints_apply(skel: Skeleton3D, finger: String, step: Dictionary) -> bool:
	var extra := Array(step["extra"] as PackedFloat64Array)
	var blocked: Array = []
	for flag in step["blocked"] as PackedInt32Array:
		blocked.append(flag != 0)
	var spent: int = step["spent"]
	var changed: bool = step["changed"]
	if step["has_cup"]:
		_cup[finger] = step["cup"]
	if step["has_cup_blocked"]:
		_cup_blocked[finger] = step["cup_blocked"]
	if step["has_cup_last"]:
		_cup_last[finger] = step["cup_last"]
	if step["has_last_closed"]:
		_joint_last_closed[finger] = step["last_closed"]
	if step["has_reopens"]:
		_joint_reopens[finger] = step["reopens"]
	if OS.get_environment("JOINTTRACE") == finger and changed:
		print("JT %d near=%s extra=%s blocked=%s cup=%s last=%d spent=%d" % [Engine.get_physics_frames(), str((Array(step["near"] as PackedFloat64Array)).map(func(v): return snappedf((v as float) * 1000.0, 0.1) if v != INF else 99.0)), str(extra.map(func(v): return snappedf(v as float, 0.01))), str(blocked), str(_cup.get(finger, 0.0)), _joint_last_closed.get(finger, -1), spent])
	_joint_extra[finger] = extra
	_joint_blocked[finger] = blocked
	_joint_stage[finger] = spent
	debug_bends[finger] = [rad_to_deg(_joint_bend(skel, finger, 0)), rad_to_deg(_joint_bend(skel, finger, 1)), rad_to_deg(_joint_bend(skel, finger, 2))]
	return changed


func _compare_logic(finger: String, step: Dictionary, extra: Array, blocked: Array, spent: int, changed: bool, cup_script_before: float = 0.0) -> void:
	var off := 0
	var native_extra: PackedFloat64Array = step["extra"]
	for k in 3:
		if absf(native_extra[k] - (extra[k] as float)) > 0.0000001:
			off += 1
		if ((step["blocked"] as PackedInt32Array)[k] != 0) != (blocked[k] as bool):
			off += 1
	if (step["spent"] as int) != spent or (step["changed"] as bool) != changed:
		off += 1
	var cup_script: float = _cup.get(finger, 0.0)
	var cup_native: float = step["cup"] if step["has_cup"] else cup_script_before
	if absf(cup_script - cup_native) > 0.0000001:
		off += 1
		print("LOGICCMP ", finger, " cup differs: native ", cup_native, " script ", cup_script)
	if step["has_last_closed"] and (step["last_closed"] as int) != (_joint_last_closed.get(finger, -1) as int):
		off += 1
		print("LOGICCMP ", finger, " last_closed differs: native ", step["last_closed"], " script ", _joint_last_closed.get(finger, -1))
	if step["has_cup_blocked"] and (step["cup_blocked"] as bool) != (_cup_blocked.get(finger, false) as bool):
		off += 1
		print("LOGICCMP ", finger, " cup_blocked differs")
	if step["has_cup_last"] and (step["cup_last"] as bool) != (_cup_last.get(finger, false) as bool):
		off += 1
		print("LOGICCMP ", finger, " cup_last differs")
	if step["has_reopens"] and (step["reopens"] as int) != (_joint_reopens.get(finger, 0) as int):
		off += 1
		print("LOGICCMP ", finger, " reopens differs")
	_logic_cmp_calls += 1
	_logic_cmp_off += off
	if off > 0:
		print("LOGICCMP ", finger, " differs: native extra ", native_extra, " script ", extra, " spent ", step["spent"], "/", spent, " changed ", step["changed"], "/", changed)
	if _logic_cmp_calls % 200 == 0:
		print("LOGICCMP joints native against script: ", _logic_cmp_calls, " steps, differences ", _logic_cmp_off)


const FINGER_INDEX := {"Index": 0, "Middle": 1, "Ring": 2, "Pinky": 3, "Thumb": 4}


## How far a finger's joint is bent as its bones lie now (rad): the angle between the bone before it (the hand's, from the wrist, for the knuckle) and the bone after it, as the labs measure it.
func _joint_bend(skel: Skeleton3D, finger: String, k: int) -> float:
	var points: Array[Vector3] = [skel.get_bone_global_pose(_bones[&"right"][2]).origin]
	var chain: Array[int] = []
	for joint in 3:
		var bone := skel.find_bone(player_body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
		if bone < 0:
			return 0.0
		chain.append(bone)
		points.append(skel.get_bone_global_pose(bone).origin)
	points.append(_virtual_tip(skel, chain))
	return (points[k + 1] - points[k]).angle_to(points[k + 2] - points[k + 1])


## The hand's skin as the flat arrays `HandContactNative.setup` takes (the same records `_hand_skin` holds, finger by finger).
func contact_arrays() -> Dictionary:
	var vertices := PackedVector3Array()
	var finger_of := PackedInt32Array()
	var joint_of := PackedInt32Array()
	var start := PackedInt32Array([0])
	var bone := PackedInt32Array()
	var bind := PackedFloat32Array()
	var weight := PackedFloat32Array()
	var normals := PackedVector3Array()
	for finger: String in FINGER_INDEX:
		for record in _hand_skin.get(finger, []):
			vertices.append(record[0] as Vector3)
			normals.append(record[4] as Vector3 if (record as Array).size() > 4 else Vector3.ZERO)
			finger_of.append(FINGER_INDEX[finger] as int)
			joint_of.append(record[3] as int)
			for influence in record[1]:
				bone.append(influence[0] as int)
				var t: Transform3D = influence[1]
				bind.append_array(PackedFloat32Array([t.basis.x.x, t.basis.x.y, t.basis.x.z, t.basis.y.x, t.basis.y.y, t.basis.y.z, t.basis.z.x, t.basis.z.y, t.basis.z.z, t.origin.x, t.origin.y, t.origin.z]))
				weight.append(influence[2] as float)
			start.append(bone.size())
	return {"vertices": vertices, "finger_of": finger_of, "joint_of": joint_of, "influence_start": start, "influence_bone": bone, "influence_bind": bind, "influence_weight": weight, "normals": normals}


func has_native_contact() -> bool:
	return _contact_native != null


func _build_native_contact() -> void:
	_contact_native = null
	if _hand_skin.is_empty() or not ClassDB.class_exists(&"HandContactNative") or not OS.get_environment("HAND_NO_NATIVE").is_empty():
		return
	var arrays := contact_arrays()
	var contact: RefCounted = ClassDB.instantiate(&"HandContactNative")
	if contact.has_method("skinned_normals"): # (a library built before the normals existed takes seven arrays, and has neither the normals nor the clip search: the script does those)
		contact.call("setup", arrays["vertices"], arrays["finger_of"], arrays["joint_of"], arrays["influence_start"], arrays["influence_bone"], arrays["influence_bind"], arrays["influence_weight"], arrays["normals"])
	else:
		contact.call("setup", arrays["vertices"], arrays["finger_of"], arrays["joint_of"], arrays["influence_start"], arrays["influence_bone"], arrays["influence_bind"], arrays["influence_weight"])
	var seen := {}
	for bone in arrays["influence_bone"] as PackedInt32Array:
		seen[bone] = true
	_contact_bones = PackedInt32Array(seen.keys())
	_contact_native = contact


## The global poses of the bones the native skinning reads, in an array by bone index (the other entries are never read).
func _contact_poses(skel: Skeleton3D) -> Array:
	if _contact_native != null and _contact_native.has_method("poses_from") and OS.get_environment("NONATIVEPOSES") == "": # (collected in C++)
		return _contact_native.call("poses_from", skel, _contact_bones)
	var poses := []
	poses.resize(skel.get_bone_count())
	poses.fill(Transform3D.IDENTITY)
	for bone in _contact_bones:
		poses[bone] = skel.get_bone_global_pose(bone)
	return poses


## The skin vertices of a finger in the current pose, skeleton space, in the order of `_hand_skin` (only those whose weights add up to a half), and the bone (0..2) each is on. The native class when it is built.
func skinned_finger(skel: Skeleton3D, finger: String, skinning_of: Dictionary = {}) -> Array:
	if _contact_native != null:
		var index: int = FINGER_INDEX[finger]
		return [_contact_native.call("skinned", index, _contact_poses(skel)), _contact_native.call("bones", index)]
	return skinned_finger_script(skel, finger, skinning_of)


## `skinned_finger` in script: the reference the native class is checked against (`hand_grab_lab --native-check`).
func skinned_finger_script(skel: Skeleton3D, finger: String, skinning_of: Dictionary = {}) -> Array:
	var positions := PackedVector3Array()
	var bones := PackedInt32Array()
	for record in _hand_skin.get(finger, []):
		var position := Vector3.ZERO
		var weight_sum := 0.0
		for influence in record[1]:
			position += (_bone_skinning(skel, influence, skinning_of) * (record[0] as Vector3)) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum >= 0.5:
			positions.append(position / weight_sum)
			bones.append(mini(record[3] as int, 2))
	return [positions, bones]


## A fist closes no further than the palm lets it: every few frames each finger's skin is looked at against the palm's (`palm_clipping`), and a finger whose skin is more than `FIST_CLIP_THUMB` into it opens a
## little more at its end joint first, then its middle one, then its knuckle (`_fist_relief`, used by `_relax_hand`). A finger that is clear of the palm by `FIST_CLIP_CLEAR` closes again by a little.
func _relieve_fist(skel: Skeleton3D) -> void:
	if OS.get_environment("NORELIEF") != "":
		return
	var clip := palm_clipping(skel)
	if clip.is_empty():
		return
	var thumb_clip := skin_clipping(skel, 0.012, [["Thumb", "Index"], ["Thumb", "Middle"], ["Thumb", "Ring"], ["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"]]) # (the thumb lies over the curled fingers: a finger stops on it too; and neighbours fan apart)
	for pair in [["Index", "Middle", "Middle"], ["Middle", "Ring", "Ring"], ["Ring", "Pinky", "Pinky"]]: # (in a fist the index has the thumb over it: the middle finger moves off it, toward the little finger)
		var depth := maxf(thumb_clip.get("%s>%s" % [pair[0], pair[1]], 0.0) as float, thumb_clip.get("%s>%s" % [pair[1], pair[0]], 0.0) as float) * 0.001
		var mover: String = pair[2]
		if depth > SPREAD_PRESS:
			_fist_spread[mover] = minf((_fist_spread.get(mover, 0.0) as float) + SPREAD_STEP * minf(depth / SPREAD_PRESS, 3.0), SPREAD_MAX)
		elif depth <= 0.0:
			_fist_spread[mover] = maxf((_fist_spread.get(mover, 0.0) as float) - SPREAD_STEP * 0.1, 0.0) # (back while they do not touch)
	var thumb_outer := 0.0 # (the thumb's outer bones in a finger, either way: the thumb is the one that moves, out of the fist; it lies on the fingers)
	for finger in ["Index", "Middle", "Ring"]:
		for key in [finger + ">Thumb", "Thumb>" + finger]:
			var where: Array = thumb_clip.get(key + "@", [])
			if where.size() == 2 and (where[1] if key.begins_with(finger) else where[0]) >= 1 and not _tip_under_thumb(key, where, finger):
				thumb_outer = maxf(thumb_outer, (thumb_clip.get(key, 0.0) as float) * 0.001)
	if thumb_outer > FIST_THUMB_PRESS:
		_fist_thumb_off = minf(_fist_thumb_off + minf(thumb_outer, 0.004) * 0.5, FIST_THUMB_OFF_MAX)
	elif thumb_outer <= 0.0:
		_fist_thumb_off = maxf(_fist_thumb_off - 0.0002, 0.0) # (back onto the fingers while it does not touch them)
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var relief: Array = _fist_relief.get(finger, [0.0, 0.0, 0.0])
		var per_bone: Array = clip.get(finger + "_bones", [0.0, 0.0, 0.0])
		var over := maxf((per_bone[1] as float) * 0.001 / FIST_CLIP_MIDDLE, (per_bone[2] as float) * 0.001 / FIST_CLIP_END) # (1: the most the middle bone and the fingertip may go into the palm)
		var in_ball := 0.0 # (m: the finger's skin and the ball of the thumb (its base bone) in each other, either way)
		var under_thumb := 0.0 # (m: the fingertip and the thumb's outer bones lying over it)
		for key in [finger + ">Thumb", "Thumb>" + finger]:
			var where: Array = thumb_clip.get(key + "@", [])
			if where.size() == 2 and (where[1] if key.begins_with(finger) else where[0]) == 0:
				in_ball = maxf(in_ball, (thumb_clip.get(key, 0.0) as float) * 0.001)
			elif where.size() == 2 and _tip_under_thumb(key, where, finger):
				under_thumb = maxf(under_thumb, (thumb_clip.get(key, 0.0) as float) * 0.001)
		over = maxf(over, in_ball / FIST_THUMB_PRESS) # (the ball of the thumb is the palm's: a fingertip gives on it as on the palm)
		var thumb_over := maxf(in_ball, under_thumb) / FIST_THUMB_PRESS
		var tip_only := over <= 1.0 # (only under the thumb's outer bones, not in the palm: the end joint alone gives, the finger keeps its curl under the thumb; in the palm too, the middle joint and the knuckle give after it)
		over = maxf(over, under_thumb / FIST_THUMB_PRESS)
		if over > 1.0: # (in the palm: the end joint gives first, then the middle one, the knuckle last: a fist keeps its knuckles bent)
			var step := FIST_RELIEF_STEP * minf(over, 3.0)
			for joint in ([2] if tip_only else [2, 1, 0]):
				var room: float = (FIST_RELIEF_MAX[joint] as float) - (relief[joint] as float)
				if room > 0.0:
					relief[joint] = (relief[joint] as float) + minf(step, room)
					break
		elif over < 0.75 and thumb_over < 0.5: # (room to close again)
			for joint in [2, 1, 0]:
				if (relief[joint] as float) > 0.0:
					relief[joint] = maxf((relief[joint] as float) - FIST_RELIEF_STEP * 0.25, 0.0)
					break
		_fist_relief[finger] = relief


## In a `skin_clipping` contact between `finger` and the thumb (`key` and its bones `where`, the first part's first): the finger's end bone against the thumb's outer bones. In a fist the thumb lies over the curled
## fingertip, which gives under it as on the palm (the thumb does not lift for it).
func _tip_under_thumb(key: String, where: Array, finger: String) -> bool:
	var finger_bone: int = where[0] if key.begins_with(finger) else where[1]
	var thumb_bone: int = where[1] if key.begins_with(finger) else where[0]
	return finger_bone == 2 and thumb_bone >= 1


## How far the fingers' skin has gone into the palm (the labs' palm check): for every skin vertex of the middle and end bones of the four fingers and the thumb, the nearest vertex of the hand's own skin on the palm side
## (its normal toward the palm's normal); the finger vertex is in the palm when it is below that surface (along its normal) and within 2 cm of it. Per digit: [deepest mm, vertices deeper than 1 mm, deeper than 3 mm],
## and `points` the deeper than 1 mm (skeleton space). Empty before the skin is known.
func palm_clipping(skel: Skeleton3D, digits: Array = ["Index", "Middle", "Ring", "Pinky", "Thumb"]) -> Dictionary:
	_ensure_hand_skin(skel)
	if _palm_skin.is_empty() or _hand_skin.is_empty():
		return {}
	var palm_n := _palm_normal(skel, &"right")
	if palm_n == Vector3.ZERO:
		return {}
	var skinning_of := {} # bone -> its pose x its bind pose, as this call found it (`_bone_skinning`)
	var surface := _palm_surface(skel, palm_n, skinning_of)
	var surface_points: PackedVector3Array = surface[0]
	var surface_normals: PackedVector3Array = surface[1]
	var result := {"palm_vertices": surface_points.size()}
	var deep_points := PackedVector3Array()
	for finger in digits:
		var skin := skinned_finger(skel, finger, skinning_of)
		var positions: PackedVector3Array = skin[0]
		var bones: PackedInt32Array = skin[1]
		var deepest := 0.0
		var over_one := 0
		var over_three := 0
		var per_bone: Array[float] = [0.0, 0.0, 0.0]
		if _contact_native != null and _contact_native.has_method("palm_depths") and OS.get_environment("NONATIVECLIP") == "": # (the same search in C++)
			var found: Dictionary = _contact_native.call("palm_depths", positions, bones, surface_points, surface_normals)
			var found_bones: PackedFloat32Array = found["per_bone"]
			result[finger] = [(found["deepest"] as float) * 1000.0, found["over_one"], found["over_three"]]
			result[finger + "_bones"] = [found_bones[0], found_bones[1], found_bones[2]]
			deep_points.append_array(found["points"] as PackedVector3Array)
			if OS.get_environment("CLIPCMP") != "": # (the labs: the script's answer too)
				_compare_palm_depths(positions, bones, surface_points, surface_normals, found)
			continue
		for i in positions.size():
			if bones[i] < 1: # (the base bone lies in the hand by itself)
				continue
			var nearest := INF
			var at := -1
			for j in surface_points.size():
				var d := positions[i].distance_squared_to(surface_points[j])
				if d < nearest:
					nearest = d
					at = j
			if at < 0 or nearest > 0.0004: # (more than 2 cm from the palm: not in it)
				continue
			var height := (positions[i] - surface_points[at]).dot(surface_normals[at])
			if height < 0.0:
				deepest = maxf(deepest, -height)
				per_bone[bones[i]] = maxf(per_bone[bones[i]], -height * 1000.0)
				if -height > 0.001:
					over_one += 1
					deep_points.append(positions[i])
				if -height > 0.003:
					over_three += 1
		result[finger] = [deepest * 1000.0, over_one, over_three]
		result[finger + "_bones"] = per_bone
	result["points"] = deep_points
	if digits.has("Thumb"): # (the thumb against the other fingers: only when the thumb is asked for, not for one finger's palm contact (the bone search asks four times a frame))
		result["thumb_in_fingers"] = thumb_into_fingers(skel)
	return result


## The palm's surface points and normals (palm side only) as the hand's bones lie now. The same while the bones that skin the palm have not moved (the thumb search moves the thumb's bones, not these: it asks dozens of times), so it is kept.
func _palm_surface(skel: Skeleton3D, palm_n: Vector3, skinning_of: Dictionary) -> Array:
	if _palm_skin_bones_for != _palm_skin.size() or _palm_skin_bones.is_empty():
		_palm_skin_bones_for = _palm_skin.size()
		_palm_skin_bones = []
		var seen := {}
		for record in _palm_skin:
			for influence in record[2]:
				if not seen.has(influence[0]):
					seen[influence[0]] = influence
					_palm_skin_bones.append(influence)
		_palm_surface_key = []
	var key: Array = [palm_n]
	for influence in _palm_skin_bones:
		key.append(_bone_skinning(skel, influence, skinning_of))
	if key == _palm_surface_key and not _palm_surface_cache.is_empty():
		return _palm_surface_cache
	var surface_points := PackedVector3Array()
	var surface_normals := PackedVector3Array()
	for record in _palm_skin:
		var position := Vector3.ZERO
		var weight_sum := 0.0
		var normal := Vector3.ZERO
		for influence in record[2]:
			var skinning := _bone_skinning(skel, influence, skinning_of)
			position += (skinning * (record[0] as Vector3)) * (influence[2] as float)
			normal += (skinning.basis * (record[1] as Vector3)) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum < 0.5:
			continue
		normal = normal.normalized()
		if normal.dot(palm_n) > 0.4: # (the palm side of the hand, not its back or its edge)
			surface_points.append(position / weight_sum)
			surface_normals.append(normal)
	_palm_surface_key = key
	_palm_surface_cache = [surface_points, surface_normals]
	return _palm_surface_cache


var _palm_skin_bones: Array = []
var _palm_skin_bones_for := -1
var _palm_surface_key: Array = []
var _palm_surface_cache: Array = []


## The labs (`CLIPCMP`): the palm search in script on the same data as the native answer `found`, and the difference.
func _compare_palm_depths(positions: PackedVector3Array, bones: PackedInt32Array, surface_points: PackedVector3Array, surface_normals: PackedVector3Array, found: Dictionary) -> void:
	var deepest := 0.0
	var over_one := 0
	var over_three := 0
	for i in positions.size():
		if bones[i] < 1:
			continue
		var nearest := INF
		var at := -1
		for j in surface_points.size():
			var d := positions[i].distance_squared_to(surface_points[j])
			if d < nearest:
				nearest = d
				at = j
		if at < 0 or nearest > 0.0004:
			continue
		var height := (positions[i] - surface_points[at]).dot(surface_normals[at])
		if height < 0.0:
			deepest = maxf(deepest, -height)
			if -height > 0.001:
				over_one += 1
			if -height > 0.003:
				over_three += 1
	_palm_cmp_calls += 1
	_palm_cmp_worst = maxf(_palm_cmp_worst, absf(deepest - (found["deepest"] as float)))
	_palm_cmp_counts += absi(over_one - (found["over_one"] as int)) + absi(over_three - (found["over_three"] as int))
	if _palm_cmp_calls % 200 == 0:
		print("CLIPCMP palm native against script: ", _palm_cmp_calls, " digits, worst depth difference ", _palm_cmp_worst * 1000.0, " mm, count differences ", _palm_cmp_counts)


var _palm_cmp_calls := 0
var _palm_cmp_worst := 0.0
var _palm_cmp_counts := 0


## How far the thumb's skin has gone into the other fingers (the labs' palm check): every thumb skin vertex against the bones of the index, middle, ring and little fingers taken as capsules of the finger's
## flesh radius (`FINGER_RADIUS`); the depth is the radius less the distance to the nearest bone line. Returns [deepest mm, vertices deeper than 1.5 mm, the finger it is in], and the points.
func thumb_into_fingers(skel: Skeleton3D) -> Dictionary:
	_ensure_hand_skin(skel)
	if _hand_skin.is_empty() or player_body == null:
		return {}
	var segments: Array = [] # [from, to, radius, finger]
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var joints: Array[Vector3] = []
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
			if bone >= 0:
				joints.append(skel.get_bone_global_pose(bone).origin)
		for k in joints.size() - 1:
			segments.append([joints[k], joints[k + 1], FINGER_RADIUS[finger] as float, finger])
	var skin := skinned_finger(skel, "Thumb")
	var positions: PackedVector3Array = skin[0]
	var deepest := 0.0
	var which := ""
	var count := 0
	var bones_of_thumb: PackedInt32Array = skin[1]
	var per_bone: Array[float] = [0.0, 0.0, 0.0]
	var points := PackedVector3Array()
	for i in positions.size():
		for segment in segments:
			var nearest := Geometry3D.get_closest_point_to_segment(positions[i], segment[0] as Vector3, segment[1] as Vector3)
			var depth: float = (segment[2] as float) - positions[i].distance_to(nearest)
			if depth > 0.0015:
				count += 1
				points.append(positions[i])
			if depth > deepest:
				deepest = depth
				which = segment[3] as String
			per_bone[bones_of_thumb[i]] = maxf(per_bone[bones_of_thumb[i]], depth * 1000.0)
	return {"deepest": deepest * 1000.0, "count": count, "finger": which, "points": points, "per_bone": per_bone}


## The hand's real skin against itself (the labs' clip sweep): the skin of every digit (and the palm) skinned with its normals, then for each pair of parts that can meet, every vertex of one against the
## nearest vertex of the other (within `reach`): it is inside when it lies behind that vertex's surface and the two surfaces face each other. The skin round each knuckle (bone 0 of a digit, and the palm) is skipped
## against its neighbour where they join in the rest pose. Returns {"pair": deepest mm} per pair ("Thumb>Index": the thumb's skin in the index), and "worst", "worst_pair".
func skin_clipping(skel: Skeleton3D, reach: float = 0.012, only_pairs: Array = []) -> Dictionary:
	return _skin_clip_pairs(_skin_parts(skel, only_pairs), reach, only_pairs)


## The hand's skin as `skin_clipping` looks at it: for each part the pairs ask for (a finger or "Palm"), [positions, normals, joints] (skeleton space). Reads the skeleton: main thread only.
func _skin_parts(skel: Skeleton3D, only_pairs: Array = []) -> Dictionary:
	var parts := _skin_parts_now(skel, only_pairs)
	if OS.get_environment("CLIPCMP") != "" and _contact_native != null and OS.get_environment("NONATIVECLIP") == "": # (the labs: the same parts skinned in script, and how far the native ones are from them)
		OS.set_environment("NONATIVECLIP", "1")
		var script_parts := _skin_parts_now(skel, only_pairs)
		OS.unset_environment("NONATIVECLIP")
		for part in parts:
			if part == "Palm" or not script_parts.has(part):
				continue
			var native_part: Array = parts[part]
			var script_part: Array = script_parts[part]
			if (native_part[0] as PackedVector3Array).size() != (script_part[0] as PackedVector3Array).size() or native_part[2] != script_part[2]:
				_native_parts_off += 1000
				continue
			for i in (native_part[0] as PackedVector3Array).size():
				_native_parts_off_worst = maxf(_native_parts_off_worst, ((native_part[0] as PackedVector3Array)[i] - (script_part[0] as PackedVector3Array)[i]).length())
				_native_parts_normal_worst = maxf(_native_parts_normal_worst, ((native_part[1] as PackedVector3Array)[i] - (script_part[1] as PackedVector3Array)[i]).length())
		_native_parts_calls += 1
		if _native_parts_calls % 100 == 0:
			print("CLIPCMP skinning native against script: ", _native_parts_calls, " calls, worst position difference ", _native_parts_off_worst * 1000.0, " mm, normal ", _native_parts_normal_worst, ", size/bone differences ", _native_parts_off)
	return parts


var _native_parts_calls := 0
var _native_parts_off := 0
var _native_parts_off_worst := 0.0
var _native_parts_normal_worst := 0.0


func _skin_parts_now(skel: Skeleton3D, only_pairs: Array = []) -> Dictionary:
	_ensure_hand_skin(skel)
	var needed := {} # (the parts the pairs ask for: skinning the others is wasted)
	for pair in (only_pairs if not only_pairs.is_empty() else [["Thumb", "Index"], ["Thumb", "Middle"], ["Thumb", "Ring"], ["Thumb", "Palm"], ["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"], ["Index", "Palm"], ["Middle", "Palm"], ["Ring", "Palm"], ["Pinky", "Palm"]]):
		needed[pair[0]] = true
		needed[pair[1]] = true
	var parts := {}
	var skinning_of := {} # bone -> its pose x its bind pose, as this call found it
	var native_poses: Array = _contact_poses(skel) if _contact_native != null and _contact_native.has_method("skinned_normals") and OS.get_environment("NONATIVECLIP") == "" else [] # (the native class skins the fingers' positions, normals and bones itself)
	for finger in ["Thumb", "Index", "Middle", "Ring", "Pinky"]:
		if not needed.has(finger):
			continue
		if not native_poses.is_empty():
			var finger_index: int = FINGER_INDEX[finger]
			parts[finger] = [_contact_native.call("skinned", finger_index, native_poses), _contact_native.call("skinned_normals", finger_index, native_poses), _contact_native.call("bones", finger_index)]
			continue
		var positions := PackedVector3Array()
		var normals := PackedVector3Array()
		var joints := PackedInt32Array()
		for record in _hand_skin.get(finger, []):
			if (record as Array).size() < 5:
				continue
			var position := Vector3.ZERO
			var normal := Vector3.ZERO
			var weight_sum := 0.0
			for influence in record[1]:
				var skinning := _bone_skinning(skel, influence, skinning_of) # (the bone's pose x its bind pose, worked out once for all the vertices)
				position += (skinning * (record[0] as Vector3)) * (influence[2] as float)
				normal += (skinning.basis * (record[4] as Vector3)) * (influence[2] as float)
				weight_sum += influence[2] as float
			if weight_sum < 0.5:
				continue
			positions.append(position / weight_sum)
			normals.append(normal.normalized())
			joints.append(mini(record[3] as int, 2))
		parts[finger] = [positions, normals, joints]
	var palm_positions := PackedVector3Array()
	var palm_normals := PackedVector3Array()
	var palm_joints := PackedInt32Array()
	for record in (_palm_skin if needed.has("Palm") else []):
		var position := Vector3.ZERO
		var normal := Vector3.ZERO
		var weight_sum := 0.0
		for influence in record[2]:
			var skinning := _bone_skinning(skel, influence, skinning_of)
			position += (skinning * (record[0] as Vector3)) * (influence[2] as float)
			normal += (skinning.basis * (record[1] as Vector3)) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum < 0.5:
			continue
		palm_positions.append(position / weight_sum)
		palm_normals.append(normal.normalized())
		palm_joints.append(-1)
	parts["Palm"] = [palm_positions, palm_normals, palm_joints]
	return parts


## `skin_clipping`'s search over `parts` (from `_skin_parts`): `HandContactNative.clip_pairs` when the library is built (the same search in C++, a few hundred times faster), else the script below, which is the reference
## (`hand_grab_lab --native-check` compares the two; `NONATIVECLIP=1` forces the script).
func _skin_clip_pairs(parts: Dictionary, reach: float, only_pairs: Array = []) -> Dictionary:
	if _contact_native != null and _contact_native.has_method("clip_pairs") and OS.get_environment("NONATIVECLIP") == "":
		var native: Dictionary = _contact_native.call("clip_pairs", parts, (only_pairs if not only_pairs.is_empty() else SKIN_CLIP_PAIRS), reach, SKIN_CLIP_SIDEWAYS)
		if OS.get_environment("CLIPCMP") != "": # (the labs: the script's answer too, and how far the two are apart)
			var script_result := _skin_clip_pairs_script(parts, reach, only_pairs)
			var worst := 0.0
			var arrays_differ := 0
			for key in script_result:
				if script_result[key] is float:
					worst = maxf(worst, absf((script_result[key] as float) - (native.get(key, -1.0) as float)))
				elif script_result[key] is Array and (script_result[key] as Array) != (native.get(key, []) as Array):
					arrays_differ += 1
				elif script_result[key] is Vector3 and (script_result[key] as Vector3).distance_to(native.get(key, Vector3.INF) as Vector3) > 0.00001:
					arrays_differ += 1
			_native_cmp_calls += 1
			_native_cmp_worst = maxf(_native_cmp_worst, worst)
			_native_cmp_arrays += arrays_differ
			if _native_cmp_calls % 50 == 0:
				print("CLIPCMP native against script: ", _native_cmp_calls, " calls, worst difference ", _native_cmp_worst, " mm, bone/direction differences ", _native_cmp_arrays)
		return native
	return _skin_clip_pairs_script(parts, reach, only_pairs)


var _native_cmp_calls := 0
var _native_cmp_worst := 0.0
var _native_cmp_arrays := 0


## The script search `_skin_clip_pairs` falls back on, and the reference for the native one.
func _skin_clip_pairs_script(parts: Dictionary, reach: float, only_pairs: Array = []) -> Dictionary:
	var grids := {} # (each part's points by cell of `reach`: a point's neighbours within `reach` are in the 27 cells round its own)
	var pairs := [["Thumb", "Index"], ["Thumb", "Middle"], ["Thumb", "Ring"], ["Thumb", "Palm"], ["Index", "Middle"], ["Middle", "Ring"], ["Ring", "Pinky"],
		["Index", "Palm"], ["Middle", "Palm"], ["Ring", "Palm"], ["Pinky", "Palm"]]
	if not only_pairs.is_empty():
		pairs = only_pairs
	var result := {"worst": 0.0, "worst_pair": ""}
	var reach_sq := reach * reach
	for pair in pairs:
		for flip in 2:
			var a_name: String = pair[flip]
			var b_name: String = pair[1 - flip]
			if a_name == "Palm":
				continue # (the palm is the surface the fingers are measured against)
			var a: Array = parts[a_name]
			var b: Array = parts[b_name]
			var a_pos: PackedVector3Array = a[0]
			var a_joint: PackedInt32Array = a[2]
			var b_pos: PackedVector3Array = b[0]
			var b_nrm: PackedVector3Array = b[1]
			var b_joint: PackedInt32Array = b[2]
			var a_nrm: PackedVector3Array = a[1]
			if not grids.has(b_name):
				var grid := {}
				for j in b_pos.size():
					var cell := Vector3i((b_pos[j] / reach).floor())
					var members: PackedInt32Array = grid.get(cell, PackedInt32Array()) # (a packed array is a copy: appended to, then put back)
					members.append(j)
					grid[cell] = members
				grids[b_name] = grid
			var b_grid: Dictionary = grids[b_name]
			var deepest := 0.0
			var where := [-1, -1]
			var out := Vector3.ZERO
			for i in a_pos.size():
				if a_joint[i] < 1 and a_name != "Thumb": # (a finger's base bone lies in the hand and against its neighbours by itself)
					continue
				var nearest := reach_sq
				var at := -1
				var home := Vector3i((a_pos[i] / reach).floor())
				for dx in range(-1, 2):
					for dy in range(-1, 2):
						for dz in range(-1, 2):
							var near_cell: Variant = b_grid.get(home + Vector3i(dx, dy, dz))
							if near_cell == null:
								continue
							for j in (near_cell as PackedInt32Array):
								if b_joint[j] == 0 and b_name != "Thumb" and b_name != "Palm":
									continue
								var d := a_pos[i].distance_squared_to(b_pos[j])
								if d < nearest or (d == nearest and at >= 0 and j < at):
									nearest = d
									at = j
				if at < 0:
					continue
				if a_nrm[i].dot(b_nrm[at]) > -0.2: # (the two surfaces must face each other: side by side is not inside)
					continue
				var height := (a_pos[i] - b_pos[at]).dot(b_nrm[at])
				if height < 0.0 and nearest - height * height > SKIN_CLIP_SIDEWAYS * SKIN_CLIP_SIDEWAYS:
					continue # (off to the side of that vertex rather than under it: the nearest vertex is at an edge of the skin, not over the point)
				if height < 0.0 and -height > deepest:
					deepest = -height
					where = [a_joint[i], b_joint[at]]
					out = b_nrm[at] # (the way out of b for a's skin)
			var key := "%s>%s" % [a_name, b_name]
			result[key] = deepest * 1000.0
			result[key + "@"] = where
			result[key + "^"] = out
			if deepest * 1000.0 > (result["worst"] as float):
				result["worst"] = deepest * 1000.0
				result["worst_pair"] = key
	return result


## The nearest skin of each of a finger's three bones (the first, second, third; the tip belongs to the third) to the item's mesh, m (INF where the finger has none).
func _bone_gaps(skel: Skeleton3D, finger: String, center: Vector3, half_axis: Vector3) -> Array[float]:
	var near: Array[float] = [INF, INF, INF]
	var skin := skinned_finger(skel, finger)
	var positions: PackedVector3Array = skin[0]
	var bones: PackedInt32Array = skin[1]
	if _surface_real and item_collider.native != null: # (the native surface answers for the whole finger at once: the same as `_surface` for each of its points)
		var gaps: PackedFloat32Array = item_collider.native.call("bone_gaps", skel.global_transform, positions, bones, center, half_axis, grip_radius, ItemCollider.MARGIN, MESH_INSIDE_CHECK)
		for bone in 3:
			near[bone] = gaps[bone]
		if OS.get_environment("SURFCMP") != "": # (the labs: the script's own answer too, and how far the two are apart)
			var script_near: Array[float] = [INF, INF, INF]
			var native_surface: RefCounted = item_collider.native
			item_collider.native = null # (the physics bodies answer for these)
			for i in positions.size():
				var gap := _surface(positions[i], center, half_axis)
				if gap < script_near[bones[i]]:
					script_near[bones[i]] = gap
			item_collider.native = native_surface
			for i in positions.size(): # (each part on its own: the distance, the hull test, the ray parity)
				var world := skel.global_transform * positions[i]
				var native_real: float = native_surface.call("distance", world, ItemCollider.MARGIN)
				if native_real > 0.03:
					continue
				item_collider.native = null
				var physics_real := item_collider.distance(world)
				var physics_hull := item_collider.is_inside(world)
				var physics_mesh := item_collider.is_inside_mesh(world)
				item_collider.native = native_surface
				_cmp_distance_worst = maxf(_cmp_distance_worst, absf(native_real - physics_real))
				if bool(native_surface.call("is_inside_hull", world)) != physics_hull and item_collider.hull_body != null:
					_cmp_hull_flips += 1
				if bool(native_surface.call("is_inside_mesh", world, 16, 1.0)) != physics_mesh:
					_cmp_mesh_flips += 1
				_cmp_points += 1
			if _surface_cmp_calls % 100 == 99:
				print("SURFCMP parts: ", _cmp_points, " points near the item, distance worst ", _cmp_distance_worst * 1000.0, " mm, hull flips ", _cmp_hull_flips, ", mesh parity flips ", _cmp_mesh_flips)
			for bone in 3:
				if script_near[bone] != INF and near[bone] != INF:
					_surface_cmp_worst = maxf(_surface_cmp_worst, absf(script_near[bone] - near[bone]))
				elif (script_near[bone] == INF) != (near[bone] == INF):
					_surface_cmp_missing += 1
			_surface_cmp_calls += 1
			if _surface_cmp_calls % 100 == 0:
				print("SURFCMP native against physics: ", _surface_cmp_calls, " fingers, worst difference ", _surface_cmp_worst * 1000.0, " mm, missing ", _surface_cmp_missing)
		debug_seg_skin[finger] = near
		return near
	for i in positions.size():
		var gap := _surface(positions[i], center, half_axis)
		if gap < near[bones[i]]:
			near[bones[i]] = gap
	debug_seg_skin[finger] = near
	return near


## Every frame of the grip: the thumb's refinement (or, once that is over, its guard), for every item, whether the fingers close by a set closure or search for the surface.
func _thumb_step(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> void:
	if _refine_budget_on and Time.get_ticks_usec() > _deadline_us and Engine.get_physics_frames() % 2 != 0:
		return # (the fingers took this frame's time: the thumb goes on the next frame, at least every other one)
	_thumb_refining = false
	if not _surface_real:
		_thumb_item_for = &"" # (no real mesh now: whatever was found is for another item)
		return
	if _grip_amount < (THUMB_SEARCH_FROM if _thumb_on_shaft else 0.97) or (only_digit != "" and only_digit != "Thumb"): # (round a shaft the search takes a frame: early; round anything else it takes frames and needs the hand closed)
		return
	_ensure_hand_skin(skel)
	if _thumb_item_for != _item_shape_id: # (a new item: the thumb starts again)
		_thumb_item_for = _item_shape_id
		_thumb_flex = [0.0, 0.0]
		_shaft_thin = SHAFT_THIN_START.duplicate() # (where a thumb usually lies round a shaft: the search starts near it, not with the thumb through the index)
		_shaft_ok = [-SHAFT_THIN_MIN, -SHAFT_THIN_MIN, -SHAFT_THIN_MIN]
		_shaft_hi = [0.013, 0.013, 0.013]
		_shaft_settled = [false, false, false]
		if _shaft_found.has(_item_shape_id): # (this item was held before: the thumb lies as it was found then)
			_shaft_thin = (_shaft_found[_item_shape_id] as Array[float]).duplicate()
			_shaft_settled = [true, true, true]
		_shaft_wait = 0
		_thumb_blocked = [false, false]
		_thumb_spent = 0
		_thumb_swing_share = 1.0
		_thumb_way = 1.0
		_thumb_wrap_angle = THUMB_WRAP_ANGLE
		_thumb_found = []
		_finger_done.erase("Thumb")
	if _finger_done.get("Thumb", false):
		if Engine.get_physics_frames() % HELD_CHECK_EVERY == 0:
			_guard_thumb(skel, center, half_axis)
	else:
		_refine_thumb(skel, center, half_axis)


## The thumb's skin against the palm's while it holds an item: when more than `FIST_CLIP_THUMB` of it is in the palm, its second joint opens, then its first (the joint that did it does not close again).
## True when it opened something.
func _thumb_out_of_palm(skel: Skeleton3D, near: Array[float]) -> bool:
	var clip := palm_clipping(skel, ["Thumb"])
	if clip.is_empty():
		return false
	var deepest: float = (clip.get("Thumb", [0.0, 0, 0]) as Array)[0] * 0.001
	if deepest <= FIST_CLIP_THUMB:
		return false
	if _thumb_logic_available():
		return _apply_thumb_state(_logic_native.call("thumb_out_of_palm", _thumb_state_input({"near": PackedFloat64Array(near), "deepest": deepest, "on_shaft": _thumb_on_shaft})))
	var step := THUMB_FLEX_STEP * minf(deepest / FIST_CLIP_THUMB, 4.0)
	if _thumb_flex[1] > 0.05:
		_thumb_flex[1] = maxf(_thumb_flex[1] - step, 0.0)
		_thumb_blocked[1] = true
	elif _thumb_flex[0] > 0.0:
		_thumb_flex[0] = maxf(_thumb_flex[0] - step, 0.0)
		_thumb_blocked[0] = true
	elif _thumb_swing_share > 0.0 and not _thumb_on_shaft and (near[1] == INF or near[1] > THUMB_CLEAR_GAP) and (near[2] == INF or near[2] > THUMB_CLEAR_GAP): # (both joints open and still in the palm: the base bone swings back toward where the animation has it, out of the palm, while the thumb is clear of the item (toward the animation's pose it may go into it); round a shaft the search lays the base wider instead)
		_thumb_swing_share = maxf(_thumb_swing_share - 0.04 * minf(deepest / FIST_CLIP_THUMB, 4.0), 0.0)
		if _thumb_found.size() == 4:
			_thumb_found[1] = minf(_thumb_found[1] as float, _thumb_swing_share) # (the guard does not swing it back in)
	else:
		return false
	return true


## A thumb bone whose skin is in the item: the joint that moves it opens (the first outer one for the middle bone, the second for the tip bone, the first when the second is open already); when no joint is left to
## open, the base bone turns back toward where the animation has it. True when something was opened.
## The thumb's state as `GripLogicNative`'s thumb functions take it, with `extra` (what each call adds).
func _thumb_state_input(extra: Dictionary) -> Dictionary:
	var input := {"consts": _logic_constants(), "flex": PackedFloat64Array(_thumb_flex), "blocked": PackedInt32Array([1 if _thumb_blocked[0] else 0, 1 if _thumb_blocked[1] else 0]),
		"wrap_angle": _thumb_wrap_angle, "swing_share": _thumb_swing_share, "found": PackedFloat64Array(_thumb_found)}
	input.merge(extra)
	return input


## Puts a native thumb answer back where the script keeps the thumb's state; returns whether it changed anything.
func _apply_thumb_state(answer: Dictionary) -> bool:
	var flex := answer["flex"] as PackedFloat64Array
	var blocked := answer["blocked"] as PackedInt32Array
	_thumb_flex[0] = flex[0]
	_thumb_flex[1] = flex[1]
	_thumb_blocked[0] = blocked[0] != 0
	_thumb_blocked[1] = blocked[1] != 0
	_thumb_wrap_angle = answer["wrap_angle"]
	_thumb_swing_share = answer["swing_share"]
	var found := answer["found"] as PackedFloat64Array
	for i in found.size():
		_thumb_found[i] = found[i]
	return answer["changed"]


func _thumb_open_sunk(near: Array[float], speed: float) -> bool:
	if _thumb_logic_available(): # (the same state machine in C++)
		return _apply_thumb_state(_logic_native.call("thumb_open_sunk", _thumb_state_input({"near": PackedFloat64Array(near), "speed": speed})))
	var sunk_first: bool = near[1] != INF and near[1] < -REFINE_PRESS_MAX
	var sunk_second: bool = near[2] != INF and near[2] < -REFINE_PRESS_MAX
	var sunk_base: bool = near[0] != INF and near[0] < -REFINE_PRESS_MAX
	if not (sunk_first or sunk_second or sunk_base):
		return false
	if sunk_first and _thumb_flex[0] > 0.0:
		_thumb_flex[0] = maxf(_thumb_flex[0] - THUMB_FLEX_STEP * speed, 0.0)
		_thumb_blocked[0] = true
	elif sunk_second and _thumb_flex[1] > 0.05:
		_thumb_flex[1] = maxf(_thumb_flex[1] - THUMB_FLEX_STEP * speed, 0.0)
		_thumb_blocked[1] = true
	elif sunk_second and _thumb_flex[0] > 0.0:
		_thumb_flex[0] = maxf(_thumb_flex[0] - THUMB_FLEX_STEP * speed, 0.0)
		_thumb_blocked[0] = true
	elif _thumb_wrap_angle < THUMB_WRAP_ANGLE_MAX: # (the way to the wrap point goes through the item: wrap nearer the thumb's own side of it first)
		_thumb_wrap_angle = minf(_thumb_wrap_angle + 3.0 * speed, THUMB_WRAP_ANGLE_MAX)
	elif _thumb_swing_share > 0.0:
		_thumb_swing_share = maxf(_thumb_swing_share - 0.04 * speed, 0.0)
	else:
		return false
	return true


## The thumb as the fingers are done: its first outer joint closes until the skin of the bone it moves touches the item, then the second, each stopping where some skin would go in; a joint that pushed a later
## bone into the item opens and stays. True while it still changes something.
func _refine_thumb(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> bool:
	var near := _bone_gaps(skel, "Thumb", center, half_axis)
	if _thumb_on_shaft: # (round a shaft each bone's distance from it is found by halving: nearer while its skin has not met the shaft, farther when it is in; a bone is settled before the next one is looked at, as the next one hangs on it)
		var search_start := Time.get_ticks_usec()
		for step_index in SHAFT_STEPS_PER_FRAME: # (the search runs within the frame, the thumb laid round the shaft again after each step: it is settled before it is drawn, never seen through the index)
			if step_index > 0 and _refine_budget_on and Time.get_ticks_usec() - search_start > SHAFT_FRAME_BUDGET_US: # (a long search is shared out over a few frames rather than one long one; headless runs are not limited)
				break
			var state := _shaft_search_step(skel, center, half_axis)
			if state == 0:
				_thumb_refining = false
				_finger_done["Thumb"] = true
				_shaft_found[_item_shape_id] = _shaft_thin.duplicate()
				return false
			_lay_thumb_on_shaft(skel, center, half_axis)
		_thumb_refining = true
		return true
	return _refine_thumb_hinge(skel, near)


## One step of the search round a shaft (`_refine_thumb`): 0 when every bone is settled, 1 when a bone's distance from the shaft was changed.
func _shaft_search_step(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> int:
	var near := _bone_gaps(skel, "Thumb", center, half_axis)
	var in_index: Array[float] = [0.0, 0.0, 0.0] # (m per thumb bone: its skin and the index's in each other. The index lies on the shaft beside the thumb: a thumb bone in it is too near the shaft, it goes out over the index)
	var index_clip := skin_clipping(skel, 0.012, [["Thumb", "Index"]])
	var thumb_palm: Array = palm_clipping(skel, ["Thumb"]).get("Thumb_bones", [0.0, 0.0, 0.0]) # (mm per thumb bone in the palm: in the palm is in, as in the shaft)
	for key in ["Thumb>Index", "Index>Thumb"]:
		var where: Array = index_clip.get(key + "@", [])
		if where.size() == 2:
			var bone: int = where[0] if key.begins_with("Thumb") else where[1]
			if bone >= 0:
				in_index[bone] = maxf(in_index[bone], (index_clip.get(key, 0.0) as float) * 0.001)
	if _logic_available(): # (the decision in C++, from the same state)
		var input := {"consts": _logic_constants(), "near": PackedFloat64Array(near), "in_index": PackedFloat64Array(in_index), "thumb_palm": PackedFloat64Array([thumb_palm[0] as float, thumb_palm[1] as float, thumb_palm[2] as float]),
			"thin": PackedFloat64Array(_shaft_thin), "ok": PackedFloat64Array(_shaft_ok), "hi": PackedFloat64Array(_shaft_hi),
			"settled": PackedInt32Array([1 if _shaft_settled[0] else 0, 1 if _shaft_settled[1] else 0, 1 if _shaft_settled[2] else 0]), "thumb_spent": _thumb_spent}
		var answer: Dictionary = _logic_native.call("shaft_search_step", input)
		if OS.get_environment("LOGICCMP") == "":
			_apply_shaft_answer(answer)
			return answer["state"]
		var script_state := _shaft_search_decide(near, in_index, thumb_palm) # (the labs: the script's own, from the same state, and the two compared)
		var shaft_off := int(script_state != (answer["state"] as int)) + int(_thumb_spent != (answer["thumb_spent"] as int))
		for k in 3:
			shaft_off += int(absf(_shaft_thin[k] - (answer["thin"] as PackedFloat64Array)[k]) > 0.0000001) + int(absf(_shaft_ok[k] - (answer["ok"] as PackedFloat64Array)[k]) > 0.0000001) + int(absf(_shaft_hi[k] - (answer["hi"] as PackedFloat64Array)[k]) > 0.0000001) + int(_shaft_settled[k] != ((answer["settled"] as PackedInt32Array)[k] != 0))
		_logic_cmp_calls += 1
		_logic_cmp_off += shaft_off
		if shaft_off > 0:
			print("LOGICCMP shaft step differs: ", shaft_off)
		return script_state
	return _shaft_search_decide(near, in_index, thumb_palm)


func _apply_shaft_answer(answer: Dictionary) -> void:
	var thin := answer["thin"] as PackedFloat64Array
	var ok := answer["ok"] as PackedFloat64Array
	var hi := answer["hi"] as PackedFloat64Array
	var settled := answer["settled"] as PackedInt32Array
	for k in 3:
		_shaft_thin[k] = thin[k]
		_shaft_ok[k] = ok[k]
		_shaft_hi[k] = hi[k]
		_shaft_settled[k] = settled[k] != 0
	_thumb_spent = answer["thumb_spent"]


## The decision of `_shaft_search_step` in script, from the gaps found: 0 when every bone is settled, 1 when a bone's distance from the shaft was changed.
func _shaft_search_decide(near: Array[float], in_index: Array[float], thumb_palm: Array) -> int:
	if (thumb_palm[1] as float) * 0.001 > FIST_CLIP_THUMB and _shaft_thin[0] > -SHAFT_THIN_MIN: # (the first bone in the palm: the base bone, the wrap's first turn, lies wider round the shaft; the outer bones are searched again from there)
		_shaft_thin[0] = maxf(_shaft_thin[0] - SHAFT_BASE_STEP, -SHAFT_THIN_MIN)
		for later in [1, 2]:
			_shaft_ok[later] = -SHAFT_THIN_MIN
			_shaft_hi[later] = SHAFT_THIN_MAX + 0.001
			_shaft_settled[later] = false
		return 1
	if true:
		for k in range(1, 3): # (the base bone lies in the palm and stays where the wrap puts it)
			if near[k] == INF or _shaft_settled[k]:
				continue
			if near[k] < -REFINE_PRESS_MAX or in_index[k] > SPREAD_PRESS or (thumb_palm[k] as float) * 0.001 > FIST_CLIP_THUMB:
				_shaft_hi[k] = minf(_shaft_hi[k], _shaft_thin[k])
			elif near[k] > SHAFT_TOUCH:
				_shaft_ok[k] = maxf(_shaft_ok[k], _shaft_thin[k])
			else:
				_shaft_settled[k] = true # (its skin is on the shaft (pressing in no deeper than the flesh's share): this is it)
				continue
			if _shaft_hi[k] - _shaft_ok[k] < SHAFT_THIN_RESOLUTION or _thumb_spent >= THUMB_REFINE_FRAMES:
				_shaft_thin[k] = _shaft_ok[k] # (nearest it can go without being in)
				_shaft_settled[k] = true
			elif _shaft_hi[k] > SHAFT_THIN_MAX:
				_shaft_thin[k] = minf(_shaft_thin[k] + SHAFT_THIN_STEP, SHAFT_THIN_MAX)
				if _shaft_thin[k] >= SHAFT_THIN_MAX:
					_shaft_ok[k] = SHAFT_THIN_MAX
					_shaft_settled[k] = true
			else:
				_shaft_thin[k] = (_shaft_ok[k] + _shaft_hi[k]) * 0.5
			_thumb_spent += 1
			for later in range(k + 1, 3):
				_shaft_ok[later] = -SHAFT_THIN_MIN
				_shaft_hi[later] = SHAFT_THIN_MAX + 0.001
				_shaft_settled[later] = false
			return 1
	return 0


## The thumb laid round the shaft again with the search's present distances (`_thumb_wrap_shaft`), its bones turned to it as `_thumb_to_surface` turns them (the grip is full while the search runs).
func _lay_thumb_on_shaft(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> void:
	if _shaft_inputs.size() < 4:
		return
	if _thumb_pose != null and OS.get_environment("THUMBCMP") == "":
		var inputs := _thumb_constants()
		inputs.merge({"chain": PackedInt32Array(_shaft_inputs[0] as Array), "shaft_original": _shaft_inputs[1], "shaft_lengths": PackedFloat64Array(_shaft_inputs[2] as Array), "palm": _shaft_inputs[3],
			"center": center, "half_axis": half_axis, "grip_radius": grip_radius, "shaft_thin": PackedFloat64Array(_shaft_thin), "hand": _bones[&"right"][2], "thumb_local": _thumb_local})
		var laid: Dictionary = _thumb_pose.call("lay_on_shaft", skel, inputs)
		if laid["ok"]:
			_thumb_local = laid["thumb_local"]
		return
	var chain: Array[int] = _shaft_inputs[0]
	var p := _thumb_wrap_shaft(_shaft_inputs[1] as PackedVector3Array, _shaft_inputs[2] as Array, center, half_axis, _shaft_inputs[3] as Vector3)
	if p.size() < 4:
		return
	for k in 3:
		var joint_pose := skel.get_bone_global_pose(chain[k])
		var from := (skel.get_bone_global_pose(chain[k + 1]).origin - joint_pose.origin) if k + 1 < chain.size() else (_virtual_tip(skel, chain) - joint_pose.origin)
		var to := p[k + 1] - joint_pose.origin
		var axis := from.cross(to)
		if from.length_squared() > 0.0000001 and to.length_squared() > 0.0000001 and axis.length_squared() > 0.000000001:
			joint_pose.basis = Basis(axis.normalized(), from.angle_to(to)) * joint_pose.basis
			skel.set_bone_global_pose(chain[k], joint_pose)
	var hand_pose := skel.get_bone_global_pose(_bones[&"right"][2])
	var to_hand := hand_pose.affine_inverse()
	if _thumb_local.size() >= 4:
		for k in range(1, 4):
			_thumb_local[k] = to_hand * p[k] # (the smoothing next frame starts from here)


## The thumb round an item that is not a shaft: its joints close in turn until each bone's skin touches (`_refine_thumb`). True while it still changes something.
func _refine_thumb_hinge(skel: Skeleton3D, near: Array[float]) -> bool:
	var changed := false
	if _thumb_open_sunk(near, 2.0) or _thumb_out_of_palm(skel, near):
		changed = true
	elif _thumb_spent < THUMB_REFINE_FRAMES and _logic_available() and OS.get_environment("NONATIVEHINGE") == "": # (the close step in C++)
		var closed: Dictionary = _logic_native.call("thumb_hinge_close", {"consts": _logic_constants(), "near": PackedFloat64Array(near), "flex0": _thumb_flex[0], "flex1": _thumb_flex[1], "blocked0": _thumb_blocked[0], "blocked1": _thumb_blocked[1], "spent": _thumb_spent})
		_thumb_flex[0] = closed["flex0"]
		_thumb_flex[1] = closed["flex1"]
		_thumb_spent = closed["spent"]
		changed = closed["changed"]
	elif _thumb_spent < THUMB_REFINE_FRAMES:
		if near[1] != INF and near[1] > -REFINE_PRESS_MIN and _thumb_flex[0] < deg_to_rad(THUMB_BEND_MAX_MCP) and not _thumb_blocked[0]:
			_thumb_flex[0] += THUMB_FLEX_STEP
			_thumb_spent += 1
			changed = true
		elif near[2] != INF and near[2] > -REFINE_PRESS_MIN and _thumb_flex[1] < deg_to_rad(THUMB_BEND_MAX_IP) and not _thumb_blocked[1]:
			_thumb_flex[1] += THUMB_FLEX_STEP
			_thumb_spent += 1
			changed = true
	_thumb_refining = changed # (no smoothing while it is being found, so the next frame measures what was asked)
	if not changed:
		_finger_done["Thumb"] = true
		_thumb_found = [_thumb_wrap_angle, _thumb_swing_share, _thumb_flex[0], _thumb_flex[1]]
	return changed


## After the refinement the hand still moves (the arm swings, the body breathes): every frame the thumb's two bones are looked at, and a bone whose skin is in the item has its joint opened at once.
func _guard_thumb(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> void:
	_ensure_hand_skin(skel)
	var near := _bone_gaps(skel, "Thumb", center, half_axis)
	if _thumb_open_sunk(near, 1.0) or _thumb_out_of_palm(skel, near):
		_thumb_refining = true
	elif _thumb_logic_available():
		if _apply_thumb_state(_logic_native.call("thumb_guard_clear", _thumb_state_input({"near": PackedFloat64Array(near)}))):
			_thumb_refining = true
	elif _thumb_found.size() == 4 and (near[1] == INF or near[1] > THUMB_CLEAR_GAP) and (near[2] == INF or near[2] > THUMB_CLEAR_GAP): # (clear of the item: back toward where the refinement left it)
		_thumb_wrap_angle = maxf(_thumb_wrap_angle - 0.5, _thumb_found[0])
		_thumb_swing_share = minf(_thumb_swing_share + 0.01, _thumb_found[1])
		_thumb_flex[0] = minf(_thumb_flex[0] + 0.01, _thumb_found[2])
		_thumb_flex[1] = minf(_thumb_flex[1] + 0.01, _thumb_found[3])
		_thumb_refining = true


## For the labs' contact view: where the hand's skin meets the item, in the skeleton's space. Every skin vertex within `touch` of the item's mesh is a contact (`"touching"`), and for each bone of each finger
## (the first, second, third; the tip belongs to the third) the nearest vertex is listed with its gap (`"nearest"`; a negative gap is inside the item). Empty when no item is in the hand or its mesh is not known yet.
func contact_report(skel: Skeleton3D, touch: float) -> Dictionary:
	if not _surface_real or _grip_amount < 0.5:
		return {}
	_ensure_hand_skin(skel)
	var touching: Array = []
	var nearest: Array = []
	for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
		if only_digit != "" and finger != only_digit:
			continue # (single-digit lab: only that digit's contacts are shown)
		var best_gap: Array[float] = [INF, INF, INF]
		var best_at: Array[Vector3] = [Vector3.ZERO, Vector3.ZERO, Vector3.ZERO]
		var counts: Array[int] = [0, 0, 0]
		var skin := skinned_finger(skel, finger)
		var positions: PackedVector3Array = skin[0]
		var bone_of: PackedInt32Array = skin[1]
		for i in positions.size():
			var gap := _surface(positions[i], _grip_center, _grip_half_axis)
			var segment := bone_of[i]
			if absf(gap) <= touch or gap < 0.0:
				touching.append(positions[i])
				counts[segment] += 1
			if gap < best_gap[segment]:
				best_gap[segment] = gap
				best_at[segment] = positions[i]
		for segment in 3:
			if best_gap[segment] != INF:
				nearest.append({"finger": finger, "bone": segment, "at": best_at[segment], "gap": best_gap[segment], "contacts": counts[segment]})
	return {"touching": touching, "nearest": nearest}


## Along a handle the hand holds: the hand's skin (the palm and the four fingers and the thumb) against the item's real shape, in slices of `COVERAGE_SLICE` along the handle's axis, over the length the hand covers.
## For each slice the smallest gap of any skin point (negative: inside). `gaps` are the slices where nothing is within `touch`; the hand should leave none inside the stretch it holds.
func grip_coverage(skel: Skeleton3D, center: Vector3, half_axis: Vector3, touch: float = 0.002) -> Dictionary:
	if not _surface_real or half_axis == Vector3.ZERO:
		return {}
	_ensure_hand_skin(skel)
	var palm_n := _palm_normal(skel, &"right")
	if _palm_skin.is_empty() or palm_n == Vector3.ZERO:
		return {}
	var axis := half_axis.normalized()
	var points := PackedVector3Array()
	var owners: Array[String] = []
	for record in _palm_skin:
		var position := Vector3.ZERO
		var weight_sum := 0.0
		var normal := Vector3.ZERO
		for influence in record[2]:
			var pose := skel.get_bone_global_pose(influence[0] as int)
			var bind: Transform3D = influence[1]
			position += (pose * bind * (record[0] as Vector3)) * (influence[2] as float)
			normal += (pose.basis * bind.basis * (record[1] as Vector3)) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum >= 0.5 and normal.normalized().dot(palm_n) > 0.4:
			points.append(position / weight_sum)
			owners.append("Palm")
	for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
		var skin := skinned_finger(skel, finger)
		var positions: PackedVector3Array = skin[0]
		for i in positions.size():
			points.append(positions[i])
			owners.append(finger)
	var first := INF
	var last := -INF
	var gaps_at: Array[float] = []
	var thumb_bones: Array[float] = [INF, INF, INF] # (the thumb's three bones: the nearest skin of each to the item)
	var thumb_skin := skinned_finger(skel, "Thumb")
	for i in (thumb_skin[0] as PackedVector3Array).size():
		var b: int = (thumb_skin[1] as PackedInt32Array)[i]
		thumb_bones[b] = minf(thumb_bones[b], _surface((thumb_skin[0] as PackedVector3Array)[i], center, half_axis))
	for i in points.size():
		var gap := _surface(points[i], center, half_axis)
		gaps_at.append(gap)
		if gap < 0.012:
			var along := (points[i] - center).dot(axis)
			first = minf(first, along)
			last = maxf(last, along)
	if first == INF:
		return {}
	var slices := maxi(int(ceil((last - first) / COVERAGE_SLICE)), 1)
	var best: Array[float] = []
	var who: Array[String] = []
	best.resize(slices)
	who.resize(slices)
	best.fill(INF)
	who.fill("")
	for i in points.size():
		var along := (points[i] - center).dot(axis)
		var k := clampi(int((along - first) / COVERAGE_SLICE), 0, slices - 1)
		if gaps_at[i] < best[k]:
			best[k] = gaps_at[i]
			who[k] = owners[i]
	var palm_best: Array[float] = []
	palm_best.resize(slices)
	palm_best.fill(INF)
	for i in points.size():
		if owners[i] == "Palm":
			var k := clampi(int(((points[i] - center).dot(axis) - first) / COVERAGE_SLICE), 0, slices - 1)
			palm_best[k] = minf(palm_best[k], gaps_at[i])
	var side_a := axis.cross(Vector3.UP if absf(axis.dot(Vector3.UP)) < 0.9 else Vector3.RIGHT).normalized()
	var side_b := axis.cross(side_a)
	if OS.get_environment("COVDUMP") != "" and grip_radius > 0.0 and _grip_amount >= 0.99:
		var dump := []
		for i in points.size():
			var rel := points[i] - center
			dump.append([snappedf(rel.dot(axis) * 1000.0, 0.1), snappedf(rel.dot(side_a) * 1000.0, 0.1), snappedf(rel.dot(side_b) * 1000.0, 0.1), owners[i], snappedf(gaps_at[i] * 1000.0, 0.1)])
		var out := FileAccess.open(OS.get_environment("COVDUMP") + str(int(grip_radius * 1000.0)) + ".json", FileAccess.WRITE)
		out.store_string(JSON.stringify({"radius": grip_radius * 1000.0, "points": dump, "first": first * 1000.0, "last": last * 1000.0}))
		out.close()
	var rows: Array[String] = [] # (the handle's surface unrolled: a row per slice, a character per 15 degrees round it: # skin within 2.5 mm, + within 8 mm, . farther)
	for k in slices:
		var row := ""
		var along := first + (k + 0.5) * COVERAGE_SLICE
		for step in 24:
			var angle := TAU * step / 24.0
			var on_surface := center + axis * along + (side_a * cos(angle) + side_b * sin(angle)) * grip_radius
			var nearest := INF
			for i in points.size():
				nearest = minf(nearest, on_surface.distance_squared_to(points[i]))
			nearest = sqrt(nearest)
			row += "#" if nearest <= 0.0025 else ("+" if nearest <= 0.008 else ".")
		rows.append(row)
	var bad := 0
	for k in slices:
		if best[k] > touch:
			bad += 1
	return {"thumb_bones": thumb_bones, "slices": best, "map": rows, "who": who, "palm": palm_best, "first": first, "last": last, "bad": bad}


## The hand's finger skin for the refinement, once: for each finger the vertices of the body mesh whose strongest bone is one of its bones, each with its bone influences and whether it is in the
## finger's tip region (its last two bones). The same data the labs measure the hand with.
func _ensure_hand_skin(skel: Skeleton3D) -> void:
	if not _hand_skin.is_empty() or player_body == null or Engine.get_physics_frames() < _hand_skin_retry_at: # (when nothing matched, the mesh is read again only after a couple of seconds, not every frame)
		return
	_hand_skin_retry_at = Engine.get_physics_frames() + 120
	var bone_of := {}
	for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
			if bone >= 0:
				bone_of[bone] = [finger, joint >= 2, joint]
	for node in skel.get_children():
		var mesh_node := node as MeshInstance3D
		if mesh_node == null or mesh_node.skin == null or not (mesh_node.mesh is ArrayMesh):
			continue
		var skin := mesh_node.skin
		var bind_bone: Array[int] = []
		for bind in skin.get_bind_count():
			var bone := skin.get_bind_bone(bind)
			if bone < 0:
				bone = skel.find_bone(skin.get_bind_name(bind))
			bind_bone.append(bone)
		var mesh := mesh_node.mesh as ArrayMesh
		for surface in mesh.get_surface_count():
			var arrays := mesh.surface_get_arrays(surface)
			var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var bones = arrays[Mesh.ARRAY_BONES]
			var weights = arrays[Mesh.ARRAY_WEIGHTS]
			if vertices.is_empty() or bones == null or weights == null:
				continue
			var normals = arrays[Mesh.ARRAY_NORMAL]
			var hand_bone := skel.find_bone(player_body.resolve_bone_name(&"RightHand"))
			var per_vertex: int = bones.size() / vertices.size()
			for v in vertices.size():
				var influences: Array = []
				var strongest := 0.0
				var strongest_bone := -1
				for k in per_vertex:
					var weight: float = weights[v * per_vertex + k]
					if weight <= 0.0:
						continue
					var bind: int = bones[v * per_vertex + k]
					if bind < 0 or bind >= bind_bone.size() or bind_bone[bind] < 0:
						continue
					influences.append([bind_bone[bind], skin.get_bind_pose(bind), weight])
					if weight > strongest:
						strongest = weight
						strongest_bone = bind_bone[bind]
				if strongest_bone >= 0 and (strongest_bone == hand_bone or _is_metacarpal(strongest_bone)) and normals != null: # (the metacarpals' skin is the palm's)
					_palm_skin.append([vertices[v], (normals as PackedVector3Array)[v], influences])
				if strongest_bone < 0 or not bone_of.has(strongest_bone):
					continue
				var entry: Array = bone_of[strongest_bone]
				if not _hand_skin.has(entry[0]):
					_hand_skin[entry[0]] = []
				(_hand_skin[entry[0]] as Array).append([vertices[v], influences, entry[1], entry[2], (normals as PackedVector3Array)[v] if normals != null else Vector3.ZERO])
	_build_native_contact()


## The empty hand, built on the skeleton's rest pose (every finger straight and flat: the extended hand): each finger joint bends from its rest rotation by the angles of the relaxed hand (`RELAX_FLEXION` x
## `relax_scale`) or, when `close_amount` is set, of a fist (`FIST_FLEXION` x `close_amount`), about the finger's own hinge (the finger's direction x the palm's normal, at rest), and the fingers fan out a little.
## The animation's fingers are blended towards that by `amount`. Nothing of the animation's own finger twist is kept, so an extended hand is exactly the rest pose and cannot be tangled.
func _relax_hand(skel: Skeleton3D, side: StringName, amount: float, held_closures: Dictionary = {}) -> void:
	if _pose_native == null and ClassDB.class_exists(&"HandPoseNative") and OS.get_environment("NONATIVEPOSE") == "":
		_pose_native = ClassDB.instantiate(&"HandPoseNative")
	var inputs := _relax_inputs(skel, side, amount, held_closures) if _pose_native != null else {}
	if inputs.is_empty():
		_relax_hand_script(skel, side, amount, held_closures)
		return
	if OS.get_environment("RELAXCMP") == "":
		debug_meta.merge((_pose_native.call("relax_hand", skel, inputs) as Dictionary)["debug_meta"], true)
		return
	var before := _all_bone_poses(skel) # (the labs, RELAXCMP: the script's own pose, then the native one from the same start, and how far apart they are)
	_relax_hand_script(skel, side, amount, held_closures)
	var script_poses := _all_bone_poses(skel)
	_restore_bone_poses(skel, before)
	_pose_native.call("relax_hand", skel, inputs)
	var native_poses := _all_bone_poses(skel)
	var worst := 0.0
	for i in native_poses.size():
		worst = maxf(worst, ((native_poses[i][0] as Quaternion) - (script_poses[i][0] as Quaternion)).length())
		worst = maxf(worst, ((native_poses[i][1] as Vector3) - (script_poses[i][1] as Vector3)).length())
	var moved := 0.0
	for i in native_poses.size():
		moved = maxf(moved, ((script_poses[i][0] as Quaternion) - (before[i][0] as Quaternion)).length())
	_pose_cmp_moved = maxf(_pose_cmp_moved, moved)
	_pose_cmp_calls += 1
	_pose_cmp_worst = maxf(_pose_cmp_worst, worst)
	if _pose_cmp_calls % 200 == 0:
		print("RELAXCMP pose native against script: ", _pose_cmp_calls, " calls, worst difference ", _pose_cmp_worst, " (the script moved bones by up to ", _pose_cmp_moved, ")")


var _pose_native: RefCounted
var _pose_cmp_calls := 0
var _pose_cmp_worst := 0.0
var _pose_cmp_moved := 0.0


func _all_bone_poses(skel: Skeleton3D) -> Array:
	var poses: Array = []
	for bone in skel.get_bone_count():
		poses.append([skel.get_bone_pose_rotation(bone), skel.get_bone_pose_position(bone)])
	return poses


func _restore_bone_poses(skel: Skeleton3D, poses: Array) -> void:
	for bone in poses.size():
		skel.set_bone_pose_rotation(bone, poses[bone][0] as Quaternion)
		skel.set_bone_pose_position(bone, poses[bone][1] as Vector3)


## What `HandPoseNative.relax_hand` takes, from the state the script keeps. Empty when the hand's bones are not all found (the script's version returns without doing anything then).
func _relax_inputs(skel: Skeleton3D, side: StringName, amount: float, held_closures: Dictionary) -> Dictionary:
	if player_body == null:
		return {}
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var bases := PackedInt32Array()
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "1")))
		if base_bone < 0:
			return {}
		bases.append(base_bone)
	var chains := {}
	for finger in RELAX_FLEXION:
		var chain := PackedInt32Array()
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + str(joint + 1))))
			if bone >= 0:
				chain.append(bone)
		chains[finger] = chain
	return {"order": RELAX_FLEXION.keys(), "chains": chains, "bases": bases, "hand": _bones[side][2], "side_right": side == &"right", "amount": amount, "close_amount": close_amount, "relax_scale": relax_scale,
		"reach_open": reach_open, "grip_amount": _grip_amount, "only_digit": only_digit, "held_closures": held_closures, "relax_flexion": RELAX_FLEXION, "empty_fist": EMPTY_FIST_FLEXION,
		"fist_flexion": FIST_FLEXION, "relax_spread": RELAX_SPREAD, "palm_cup": PALM_CUP, "fist_relief": _fist_relief, "fist_spread": _fist_spread, "spread_extra": _spread_extra, "cup": _cup,
		"joint_extra": _joint_extra, "metacarpals": _metacarpals, "thumb_reach_open": THUMB_REACH_OPEN}


func _relax_hand_script(skel: Skeleton3D, side: StringName, amount: float, held_closures: Dictionary = {}) -> void:
	var hand: int = _bones[side][2]
	if player_body == null:
		return
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var rest_hand := skel.get_bone_global_rest(hand)
	var bases: Array[Vector3] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "1")))
		if base_bone < 0:
			return
		bases.append(skel.get_bone_global_rest(base_bone).origin)
	var rest_normal := (bases[0] - rest_hand.origin).cross(bases[3] - rest_hand.origin).normalized()
	if rest_normal.dot(Vector3.DOWN) < 0.0:
		rest_normal = -rest_normal # (the palm side, as `_palm_normal`: the rest pose has the palms down)
	var across := (bases[3] - bases[0]).normalized()
	var closing := close_amount >= 0.0
	var holding := not held_closures.is_empty() and not closing # (an item in the hand: from the relaxed pose to its closure as the grip comes on)
	for finger in RELAX_FLEXION:
		var chain: Array[int] = []
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + str(joint + 1))))
			if bone >= 0:
				chain.append(bone)
		if chain.size() < 3:
			continue
		var along := (skel.get_bone_global_rest(chain[1]).origin - skel.get_bone_global_rest(chain[0]).origin).normalized()
		var hinge := along.cross(rest_normal).normalized() # (positive turns close the finger, as in the grip)
		var wanted: Array = EMPTY_FIST_FLEXION[finger] if closing else RELAX_FLEXION[finger]
		var wanted_scale := close_amount if closing else relax_scale * (1.0 - reach_open)
		var fist_wanted: Array = FIST_FLEXION[finger]
		var held_closure: float = held_closures.get(finger, 0.0)
		var holding_here: bool = holding and (only_digit == "" or finger == only_digit) # (single-digit lab: the others are not closed on the item)
		var joint_extra: Array = _joint_extra.get(finger, [0.0, 0.0, 0.0]) # (each bone's own extra closing, found so that its skin touches the item)
		for joint in 3:
			var bone_rest := skel.get_bone_global_rest(chain[joint])
			var hinge_local := (bone_rest.basis.orthonormalized().inverse() * hinge).normalized()
			var joint_angle := (wanted[joint] as float) * wanted_scale
			if closing and _fist_relief.has(finger):
				joint_angle = maxf(joint_angle - (_fist_relief[finger] as Array)[joint] as float, 0.0) # (a fist closes no further than the palm lets it)
			if finger == "Thumb" and joint == 0 and not closing: # (a hand closed by hand keeps its thumb: the swing out is for the hand that comes down onto an item)
				joint_angle -= THUMB_REACH_OPEN * reach_open # (a reaching hand swings the thumb out, away from the item it comes down onto)
			if holding_here and finger != "Thumb": # (the relaxed bend goes to the item's closure as the grip comes on; the thumb is posed by its own solver from where it is)
				joint_angle = lerpf(joint_angle, (fist_wanted[joint] as float) * (held_closure + (joint_extra[joint] as float)), clampf(_grip_amount, 0.0, 1.0))
			var target := skel.get_bone_rest(chain[joint]).basis.get_rotation_quaternion() * Quaternion(hinge_local, joint_angle)
			if joint == 0 and RELAX_SPREAD.has(finger): # (the knuckle also fans the finger out, about the palm's normal, away from the middle finger)
				var spread := (RELAX_SPREAD[finger] as float) * ((1.0 - close_amount) if closing else maxf(relax_scale, reach_open))
				if closing:
					spread -= _fist_spread.get(finger, 0.0) as float # (a fist's finger fanned off its neighbour where their skin met (`_relieve_fist`); taken off, as round an item)
				if holding_here:
					spread = lerpf(spread, (RELAX_SPREAD[finger] as float) * (1.0 - held_closure) - (_spread_extra.get(finger, 0.0) as float), clampf(_grip_amount, 0.0, 1.0)) # (the extra is taken off: on a curled finger that is the turn that takes it away from its neighbour, as the clip sweep shows)
				var toward_little := signf(rest_normal.cross(along).dot(across))
				var away := -1.0 if finger == "Index" else 1.0
				var parent_rest := skel.get_bone_global_rest(skel.get_bone_parent(chain[0]))
				var normal_parent := (parent_rest.basis.orthonormalized().inverse() * rest_normal).normalized()
				target = Quaternion(normal_parent, spread * toward_little * away) * target
			if joint == 0 and PALM_CUP.has(finger):
				var cup := (_cup.get(finger, 0.0) as float) * clampf(_grip_amount, 0.0, 1.0) if holding_here else 0.0
				if side == &"right" and _metacarpals.has(finger): # (the metacarpal turns, and the palm's skin on it with it; the right hand's only)
					var meta: Dictionary = _metacarpals[finger]
					skel.set_bone_pose_rotation(meta["bone"] as int, skel.get_bone_pose_rotation(meta["bone"] as int).slerp(Quaternion(meta["hinge"] as Vector3, cup), amount))
					var hand_now := skel.get_bone_global_pose(hand)
					debug_meta[finger] = [snappedf(skel.get_bone_pose_rotation(meta["bone"] as int).get_angle(), 0.001), snappedf((hand_now.affine_inverse() * skel.get_bone_global_pose(chain[0]).origin - rest_hand.affine_inverse() * skel.get_bone_global_rest(chain[0]).origin).length() * 1000.0, 0.1), snappedf(cup, 0.001), snappedf(amount, 0.01)]
				else:
					target = _cup_knuckle(skel, chain[0], rest_hand.origin, rest_normal, across, cup, amount) * target
			skel.set_bone_pose_rotation(chain[joint], skel.get_bone_pose_rotation(chain[joint]).slerp(target, amount))


## What the first grip would otherwise do in the middle of the game (about 350 ms): the metacarpals and the rebuilt body mesh, the hand's skin records and the native class. `PlayerItemHands` makes this
## modifier a moment after the player spawns, so it happens at load.
func _warm_up() -> void:
	if OS.get_environment("NOMETA") == "":
		_add_metacarpals()
	_ensure_hand_skin(get_skeleton())


## The ring and little fingers' metacarpals, which the rig lacks: a bone for each between the hand bone and the finger's knuckle bone, from the wrist's end of the metacarpal (on the finger's side, level with the
## wrist), and the hand's skin on that side of the palm partly moved onto them (a vertex's share of the hand bone goes to the metacarpal under it: none at the wrist, all of it from half way to the knuckle, split
## between the ring and little fingers by where across the hand it lies). The palm's cup then turns these bones: the palm's little-finger side folds round a handle as a real one does. The skinned meshes under the
## skeleton are rebuilt with the new weights (`hand_mesh_version`).
func _add_metacarpals() -> void:
	var skel := get_skeleton()
	if skel == null or not _bones.has(&"right"):
		return
	var hand: int = _bones[&"right"][2]
	var hand_rest := skel.get_bone_global_rest(hand)
	var bases: Array[Vector3] = []
	var knuckles: Array[int] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var bone := skel.find_bone(player_body.resolve_bone_name(StringName("RightHand" + finger + "1")))
		if bone < 0:
			return
		knuckles.append(bone)
		bases.append(skel.get_bone_global_rest(bone).origin)
	var rest_normal := (bases[0] - hand_rest.origin).cross(bases[3] - hand_rest.origin).normalized()
	if rest_normal.dot(Vector3.DOWN) < 0.0:
		rest_normal = -rest_normal
	var across := (bases[3] - bases[0]).normalized()
	var line_at: Array[float] = [] # (where across the hand each finger's metacarpal lies, from the wrist)
	for base in bases:
		line_at.append((base - hand_rest.origin).dot(across))
	var lines := {}
	for index in [2, 3]:
		var finger: String = ["Index", "Middle", "Ring", "Pinky"][index]
		var knuckle := knuckles[index]
		if skel.get_bone_parent(knuckle) != hand:
			continue
		var pivot := (hand_rest.origin + across * line_at[index]).lerp(bases[index], METACARPAL_BASE) # (the metacarpal's base joint, a little up the hand from the wrist)
		var meta_local := Transform3D(Basis.IDENTITY, hand_rest.affine_inverse() * pivot)
		var meta := skel.add_bone("RightHand%sMetacarpal" % finger)
		skel.set_bone_parent(meta, hand)
		skel.set_bone_rest(meta, meta_local)
		skel.set_bone_pose_position(meta, meta_local.origin)
		skel.set_bone_pose_rotation(meta, Quaternion.IDENTITY)
		skel.set_bone_pose_scale(meta, Vector3.ONE)
		var knuckle_local := meta_local.affine_inverse() * skel.get_bone_rest(knuckle)
		skel.set_bone_parent(knuckle, meta)
		skel.set_bone_rest(knuckle, knuckle_local)
		skel.set_bone_pose_position(knuckle, knuckle_local.origin)
		var hinge := (bases[index] - pivot).normalized().cross(rest_normal).normalized() # (positive turns close, as the finger's joints)
		_metacarpals[finger] = {"bone": meta, "knuckle": knuckle, "hinge": (hand_rest.basis.orthonormalized().inverse() * hinge).normalized()}
		lines[finger] = [pivot, bases[index], meta]
	if _metacarpals.is_empty():
		return
	var hand_name := skel.get_bone_name(hand)
	for node in skel.get_children():
		var mesh_node := node as MeshInstance3D
		if mesh_node == null or mesh_node.skin == null or not (mesh_node.mesh is ArrayMesh):
			continue
		var skin := mesh_node.skin.duplicate() as Skin
		var hand_bind := -1
		for bind in skin.get_bind_count():
			if skin.get_bind_bone(bind) == hand or skin.get_bind_name(bind) == StringName(hand_name):
				hand_bind = bind
		if hand_bind < 0:
			continue
		var bind_hand := skin.get_bind_pose(hand_bind)
		var meta_bind := {}
		for finger in _metacarpals:
			var meta: int = (_metacarpals[finger] as Dictionary)["bone"]
			meta_bind[finger] = skin.get_bind_count()
			skin.add_named_bind(skel.get_bone_name(meta), skel.get_bone_global_rest(meta).affine_inverse() * hand_rest * bind_hand)
		var mesh := mesh_node.mesh as ArrayMesh
		var rebuilt := ArrayMesh.new()
		for shape in mesh.get_blend_shape_count():
			rebuilt.add_blend_shape(mesh.get_blend_shape_name(shape))
		rebuilt.blend_shape_mode = mesh.blend_shape_mode
		var moved_any := false
		for surface in mesh.get_surface_count():
			var arrays := mesh.surface_get_arrays(surface)
			var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			if arrays[Mesh.ARRAY_BONES] != null and arrays[Mesh.ARRAY_WEIGHTS] != null and not vertices.is_empty():
				var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
				var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
				var per_vertex := bones.size() / vertices.size()
				for v in vertices.size():
					var slot := -1
					for k in per_vertex:
						if bones[v * per_vertex + k] == hand_bind and weights[v * per_vertex + k] > 0.0:
							slot = v * per_vertex + k
					if slot < 0:
						continue
					var at := hand_rest * bind_hand * vertices[v]
					var shares := {}
					var total := 0.0
					for finger in lines:
						var line: Array = lines[finger]
						var axis: Vector3 = (line[1] as Vector3) - (line[0] as Vector3)
						var along := (at - (line[0] as Vector3)).dot(axis) / axis.length_squared()
						var lengthwise := smoothstep(0.0, 0.5, along) * (1.0 - smoothstep(1.1, 1.3, along))
						var place := (at - hand_rest.origin).dot(across)
						var crosswise := 0.0
						if finger == "Pinky":
							crosswise = smoothstep(line_at[2], line_at[3], place)
						else:
							crosswise = clampf(1.0 - absf(place - line_at[2]) / maxf(line_at[2] - line_at[1], 0.001), 0.0, 1.0) * (1.0 - smoothstep(line_at[2], line_at[3], place))
						var share := lengthwise * crosswise * METACARPAL_SKIN
						if share > 0.001:
							shares[finger] = share
							total += share
					if shares.is_empty():
						continue
					var free: Array[int] = []
					for k in per_vertex:
						if weights[v * per_vertex + k] <= 0.0:
							free.append(v * per_vertex + k)
					if free.size() < shares.size():
						continue
					var hand_weight := weights[slot]
					weights[slot] = hand_weight * (1.0 - minf(total, 1.0))
					var n := 0
					for finger in shares:
						bones[free[n]] = meta_bind[finger]
						weights[free[n]] = hand_weight * (shares[finger] as float) / maxf(total, 1.0)
						n += 1
					moved_any = true
				arrays[Mesh.ARRAY_BONES] = bones
				arrays[Mesh.ARRAY_WEIGHTS] = weights
			var flags := mesh.surface_get_format(surface) & (Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS | Mesh.ARRAY_FLAG_USE_DYNAMIC_UPDATE)
			rebuilt.add_surface_from_arrays(mesh.surface_get_primitive_type(surface), arrays, mesh.surface_get_blend_shape_arrays(surface), {}, flags)
			rebuilt.surface_set_material(surface, mesh.surface_get_material(surface))
			rebuilt.surface_set_name(surface, mesh.surface_get_name(surface))
		if not moved_any:
			continue
		rebuilt.custom_aabb = mesh.custom_aabb
		mesh_node.mesh = rebuilt
		mesh_node.skin = skin
	_hand_skin = {} # (read again from the new weights)
	_palm_skin = []
	_palm_skin_bones_for = -1
	_palm_surface_cache = []
	_hand_skin_retry_at = 0
	hand_mesh_version += 1


## A cupped finger's skin in its neighbour's toward the middle finger (the little finger in the ring finger, the ring finger in the middle one), more than `SPREAD_PRESS`.
func _under_neighbour(skel: Skeleton3D, finger: String) -> bool:
	var neighbour: String = {"Pinky": "Ring", "Ring": "Middle"}.get(finger, "")
	if neighbour == "":
		return false
	var clip := skin_clipping(skel, 0.012, [[finger, neighbour]])
	return maxf(clip.get("%s>%s" % [finger, neighbour], 0.0) as float, clip.get("%s>%s" % [neighbour, finger], 0.0) as float) * 0.001 > SPREAD_PRESS


## A bone's pose x the bind pose of an influence `[bone, bind pose, weight]`, kept in `cache` (bone -> transform) for the rest of the call: a skinned vertex is the sum of these over its bones.
func _bone_skinning(skel: Skeleton3D, influence: Array, cache: Dictionary) -> Transform3D:
	var bone: int = influence[0]
	if not cache.has(bone):
		cache[bone] = skel.get_bone_global_pose(bone) * (influence[1] as Transform3D)
	return cache[bone]


func _is_metacarpal(bone: int) -> bool:
	for finger in _metacarpals:
		if ((_metacarpals[finger] as Dictionary)["bone"] as int) == bone:
			return true
	return false


## The palm's cup at a finger's base: the ring and little fingers' metacarpals flex at the wrist (a real hand's do, 10-20 degrees, so the palm's little-finger side wraps a handle), which this rig has no bones for. The finger's
## knuckle bone turns by `angle` (rad, palmwards) about an axis across the palm through the wrist's end of its metacarpal, moving with it: its position is set here (`amount` of the way from the rest), the turn
## (in its parent's frame) is returned to go before the knuckle's own rotation.
func _cup_knuckle(skel: Skeleton3D, knuckle: int, wrist_rest: Vector3, rest_normal: Vector3, across: Vector3, angle: float, amount: float) -> Quaternion:
	var parent := skel.get_bone_parent(knuckle)
	var rest_local := skel.get_bone_rest(knuckle).origin
	if parent < 0 or is_zero_approx(angle):
		skel.set_bone_pose_position(knuckle, skel.get_bone_pose_position(knuckle).lerp(rest_local, amount))
		return Quaternion.IDENTITY
	var knuckle_rest := skel.get_bone_global_rest(knuckle).origin
	var metacarpal := knuckle_rest - wrist_rest
	var pivot := wrist_rest + across * metacarpal.dot(across) # (the wrist's end of the metacarpal, on the finger's side)
	var hinge := (knuckle_rest - pivot).normalized().cross(rest_normal).normalized() # (positive turns close, as the finger's own joints)
	var parent_basis := skel.get_bone_global_rest(parent).basis.orthonormalized()
	var turn := Quaternion((parent_basis.inverse() * hinge).normalized(), angle)
	var parent_inverse := skel.get_bone_global_rest(parent).affine_inverse()
	var pivot_local := parent_inverse * pivot
	var moved := pivot_local + Basis(turn) * (rest_local - pivot_local)
	skel.set_bone_pose_position(knuckle, skel.get_bone_pose_position(knuckle).lerp(moved, amount))
	return turn


## The thumb of a hand closed by hand (`close_amount`): its tip goes from where it is to the outside of the index and middle fingers (the middle of their middle bones, a thumb and a finger thick away), as a thumb
## opposes the fingers round a cylinder or over a fist. A three-bone FABRIK keeps the bone lengths, then each bone turns to point at the next joint.
func _close_thumb(skel: Skeleton3D, side: StringName, weight: float) -> void:
	if OS.get_environment("NOFISTTHUMB") != "": # (the labs: the fist without its thumb, to tell what the thumb does)
		return
	if weight <= 0.0 or player_body == null:
		return
	var prefix := "RightHand" if side == &"right" else "LeftHand"
	var normal := _palm_normal(skel, side)
	var chain: Array[int] = []
	for joint in 4:
		var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + "Thumb" + str(joint + 1))))
		if bone >= 0:
			chain.append(bone)
	var middle_points: Array[Vector3] = []
	for finger in ["Index", "Middle"]:
		var second := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "2")))
		var third := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "3")))
		if second < 0 or third < 0:
			return
		middle_points.append((skel.get_bone_global_pose(second).origin + skel.get_bone_global_pose(third).origin) * 0.5)
	if chain.size() < 3 or normal == Vector3.ZERO:
		return
	var original := PackedVector3Array()
	for bone in chain:
		original.append(skel.get_bone_global_pose(bone).origin)
	if chain.size() == 3:
		original.append(_virtual_tip(skel, chain))
	var palm_centre := skel.get_bone_global_pose(chain[0]).origin
	var base_points: Array[Vector3] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var base_bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "1")))
		if base_bone >= 0:
			base_points.append(skel.get_bone_global_pose(base_bone).origin)
	if base_points.size() == 4:
		palm_centre = (base_points[0] + base_points[1] + base_points[2] + base_points[3]) * 0.25 # (the knuckles' middle)
	var over := middle_points[0].lerp(middle_points[1], FIST_THUMB_OVER)
	var outward := normal # (a fist: the thumb pad rests on the outer face of the curled index and middle fingers' middle bones: the side that faces out of the fist, away from the knuckles' middle, across the bones)
	var bone_dirs := Vector3.ZERO
	for finger in ["Index", "Middle"]:
		var second := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "2")))
		var third := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + "3")))
		bone_dirs += (skel.get_bone_global_pose(third).origin - skel.get_bone_global_pose(second).origin).normalized()
	var along_bones := bone_dirs.normalized()
	var out_of_fist := over - palm_centre
	out_of_fist -= along_bones * out_of_fist.dot(along_bones)
	if base_points.size() == 4: # (straight out of the fist: not toward the thumb's side, which the knuckles' middle, across the hand from the index and middle fingers, would lean it to)
		var across_fist := (base_points[3] - base_points[0]).normalized()
		out_of_fist -= across_fist * out_of_fist.dot(across_fist)
	if out_of_fist.length() > 0.005:
		outward = out_of_fist.normalized()
	var target_point := over + outward * ((FINGER_RADIUS["Index"] as float) + (FINGER_RADIUS["Thumb"] as float) * FIST_THUMB_OUT + _fist_thumb_off)
	var lengths := [original[0].distance_to(original[1]), original[1].distance_to(original[2]), original[2].distance_to(original[3])]
	var p := original.duplicate()
	var first_was := (original[1] - original[0]).normalized() # (the base bone turns toward the finger it lies over, by at most a thumb's turn; the other two bones bend in the plane that holds the target, arching away from the palm)
	var toward := (target_point + normal * FIST_THUMB_LIFT - original[0]).normalized() # (the base bone aims above the target: the thumb's metacarpal lifts out of the palm, so that the thumb lies on the fingers, not arches over them)
	var angle := first_was.angle_to(toward)
	var first := first_was if angle < 0.0001 else first_was.slerp(toward, minf(deg_to_rad(FIST_THUMB_SWING) / angle, 1.0)).normalized()
	var knuckle := original[0] + first * (lengths[0] as float)
	if FIST_THUMB_IP_BEND > 0.0: # (the thumb's two joints share the folding: the base joint is put where the end joint bends by about `FIST_THUMB_IP_BEND`, nearest to where the animation has it, instead of letting the end joint fold alone)
		var to_goal := target_point - original[0]
		var c := to_goal.length()
		var l0 := lengths[0] as float
		var l1 := lengths[1] as float
		var l2 := lengths[2] as float
		var wanted_reach := sqrt(l1 * l1 + l2 * l2 + 2.0 * l1 * l2 * cos(deg_to_rad(FIST_THUMB_IP_BEND)))
		wanted_reach = clampf(wanted_reach, absf(c - l0) + 0.002, c + l0 - FIST_THUMB_BOW) # (never stretched straight: the first joint bows out over the index's tip, which lies under it in a fist)
		if c > 0.001:
			var u := to_goal / c
			var x := (l0 * l0 + c * c - wanted_reach * wanted_reach) / (2.0 * c)
			var h := sqrt(maxf(l0 * l0 - x * x, 0.0))
			var bend_way := (first_was + normal * FIST_THUMB_BOW_OUT).normalized() # (the bow goes out of the fist, away from the palm)
			var sideways := bend_way - u * bend_way.dot(u)
			if sideways.length_squared() > 0.000001:
				knuckle = original[0] + u * x + sideways.normalized() * h
				first = (knuckle - original[0]).normalized()
	if base_points.size() == 4: # (the metacarpal turned part way toward where a real one lies in a fist: forward along the fingers, out of the palm, toward the thumb's own side; from the reach alone it stood up behind its base)
		var along_hand := _fingers_direction(skel, side)
		var thumb_side := -(base_points[3] - base_points[0]).normalized()
		var aim := (along_hand * FIST_THUMB_META_AIM.x + normal * FIST_THUMB_META_AIM.y + thumb_side * FIST_THUMB_META_AIM.z).normalized()
		knuckle = original[0] + (knuckle - original[0]).normalized().slerp(aim, FIST_THUMB_META_SHARE).normalized() * (lengths[0] as float)
		first = (knuckle - original[0]).normalized()
	if _fist_thumb_off > 0.0 and side == &"right": # (the thumb's first joint comes out of the fist with it, its base bone keeping its length)
		knuckle = original[0] + (knuckle + outward * _fist_thumb_off - original[0]).normalized() * (lengths[0] as float)
	var to_target := target_point - knuckle
	var reach := clampf(to_target.length(), absf((lengths[1] as float) - (lengths[2] as float)) + 0.001, (lengths[1] as float) + (lengths[2] as float) - 0.001)
	var direction := to_target.normalized()
	var along := ((lengths[1] as float) * (lengths[1] as float) + reach * reach - (lengths[2] as float) * (lengths[2] as float)) / (2.0 * reach)
	var arch := sqrt(maxf((lengths[1] as float) * (lengths[1] as float) - along * along, 0.0))
	var away := (knuckle - palm_centre) # (the thumb's joints arch away from the knuckles' middle, toward the thumb's own side, not into the fingers)
	var bulge := away - direction * away.dot(direction)
	bulge = bulge.normalized() if bulge.length_squared() > 0.000001 else normal
	p[1] = knuckle
	p[2] = knuckle + direction * along + bulge * arch
	p[3] = p[2] + (target_point - p[2]).normalized() * (lengths[2] as float)
	var finger_lines: Array = [] # (the four fingers' bones as lines with the room the thumb's flesh needs round them: it lies on them, not in them)
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		var joints: Array[Vector3] = []
		var finger_chain: Array[int] = []
		for joint in 4:
			var bone := skel.find_bone(player_body.resolve_bone_name(StringName(prefix + finger + str(joint + 1))))
			if bone >= 0:
				joints.append(skel.get_bone_global_pose(bone).origin)
				finger_chain.append(bone)
		if finger_chain.size() == 3: # (no leaf bone: the end bone runs to the tip a little past its joint, as everywhere else; without it the thumb never saw the fingertips, and the pull's lines below were the wrong bones)
			joints.append(_virtual_tip(skel, finger_chain))
		for k in joints.size() - 1:
			finger_lines.append([joints[k], joints[k + 1], (FINGER_RADIUS[finger] as float) + (FINGER_RADIUS["Thumb"] as float) * FIST_THUMB_ROOM])
	for pass_index in 4:
		_push_thumb_off_fingers(p, lengths, finger_lines)
	for pass_index in FIST_THUMB_PULL_PASSES: # (the thumb lies on the fingers: its end joint and tip are drawn down onto the nearest finger bone until they touch it, no gap is left between the flesh)
		for joint in [2, 3]:
			var best_gap := 1.0 # (the signed gap to the nearest finger: a joint already touching a finger is not drawn to another one, that would make the thumb jump between two)
			var best_push := Vector3.ZERO
			for line_index in [1, 2, 4, 5]: # (the middle and end bones of the index and middle fingers: the ones the thumb lies on)
				var line: Array = finger_lines[line_index]
				var nearest := Geometry3D.get_closest_point_to_segment(p[joint], line[0] as Vector3, line[1] as Vector3)
				var gap := p[joint].distance_to(nearest) - (line[2] as float) + (FINGER_RADIUS["Thumb"] as float) * FIST_THUMB_ROOM - _thumb_flesh(joint) * FIST_THUMB_LAY - _fist_thumb_off
				if gap < best_gap:
					best_gap = gap
					best_push = (nearest - p[joint]).normalized() * gap
			if best_gap > 0.0 and best_gap < FIST_THUMB_PULL_MAX:
				p[joint] += best_push
			p[2] = p[1] + (p[2] - p[1]).normalized() * (lengths[1] as float)
			p[3] = p[2] + (p[3] - p[2]).normalized() * (lengths[2] as float)
	if base_points.size() == 4:
		var along_fingers := _fingers_direction(skel, side)
		var across_hand := normal.cross(along_fingers).normalized()
		across_hand *= signf(across_hand.dot(base_points[3] - base_points[0]))
		var in_hand := func(point: Vector3) -> Vector3:
			var d := point - palm_centre
			return (Vector3(d.dot(along_fingers), d.dot(normal), d.dot(across_hand)) * 1000.0).snapped(Vector3.ONE)
		debug_fist_thumb = {"target": in_hand.call(target_point), "over": in_hand.call(over), "index_mid": in_hand.call(middle_points[0]), "middle_mid": in_hand.call(middle_points[1]), "base": in_hand.call(p[0]), "j1": in_hand.call(p[1]), "j2": in_hand.call(p[2]), "tip": in_hand.call(p[3]), "off": snappedf(_fist_thumb_off * 1000.0, 0.1)}
	for pass_index in 2: # (the pull may draw the first bone down onto a curled fingertip under it: it is pushed off again, the thumb lies on it)
		_push_thumb_off_fingers(p, lengths, finger_lines)
	for k in range(1, 4):
		p[k] = original[k].lerp(p[k], clampf(weight, 0.0, 1.0))
	for k in 3:
		var joint_pose := skel.get_bone_global_pose(chain[k])
		var from := (skel.get_bone_global_pose(chain[k + 1]).origin - joint_pose.origin) if k + 1 < chain.size() else (_virtual_tip(skel, chain) - joint_pose.origin)
		var to := p[k + 1] - joint_pose.origin
		var axis := from.cross(to)
		if from.length_squared() > 0.0000001 and to.length_squared() > 0.0000001 and axis.length_squared() > 0.000000001:
			joint_pose.basis = Basis(axis.normalized(), from.angle_to(to)) * joint_pose.basis
			skel.set_bone_global_pose(chain[k], joint_pose)
	if OS.get_environment("FISTGAP") != "" and side == &"right" and weight > 0.99 and Engine.get_physics_frames() % 30 == 0: # (the labs: how far the thumb's outer bones' skin is from the index and middle fingers' skin, vertex to vertex)
		_ensure_hand_skin(skel)
		var thumb_skin := skinned_finger(skel, "Thumb")
		var gaps := {}
		for finger in ["Index", "Middle"]:
			var other: PackedVector3Array = skinned_finger(skel, finger)[0]
			for bone in [1, 2]:
				var nearest := INF
				for i in (thumb_skin[0] as PackedVector3Array).size():
					if (thumb_skin[1] as PackedInt32Array)[i] != bone:
						continue
					for o in other:
						nearest = minf(nearest, (thumb_skin[0] as PackedVector3Array)[i].distance_to(o))
				gaps["%s_t%d" % [finger, bone]] = snappedf(nearest * 1000.0, 0.1)
		debug_fist_gap = gaps


## The thumb's flesh round its bone line (m) at `along` (1 its first joint, 2 its second, 3 its tip; between them in between): thick at the base, thin at the tip (`THUMB_FIST_FLESH`; the push and the pull took the base's all along, which held the tip 16-20 mm out of the fist).
func _thumb_flesh(along: float) -> float:
	var at := clampf(along - 1.0, 0.0, 2.0)
	var low := floori(minf(at, 1.999))
	return lerpf(THUMB_FIST_FLESH[low] as float, THUMB_FIST_FLESH[low + 1] as float, at - low)


## One pass of pushing the fist's thumb (joints `p`, base first) off the fingers' bones (`finger_lines`: from, to, the room the thumb's flesh needs round it): points along its bones are moved out to that room, the
## bones keep their `lengths`.
func _push_thumb_off_fingers(p: PackedVector3Array, lengths: Array, finger_lines: Array) -> void:
	var first_moves: Array = [1, 2]
	var samples: Array = [[p[2], [2], 2.0], [(p[1] + p[2]) * 0.5, first_moves, 1.5], [(p[2] + p[3]) * 0.5, [2, 3], 2.5], [p[3], [3], 3.0]] # (point, the joints it moves, where along the thumb: 1 its first joint .. 3 its tip)
	samples.append([p[1].lerp(p[2], 0.25), first_moves, 1.25]) # (the first bone along its length: it lies over a curled fingertip)
	samples.append([p[1].lerp(p[2], 0.75), [2], 1.75])
	for sample in samples:
		var at: Vector3 = sample[0]
		for line in finger_lines:
			var nearest := Geometry3D.get_closest_point_to_segment(at, line[0] as Vector3, line[1] as Vector3)
			var gap := at.distance_to(nearest)
			var room: float = (line[2] as float) - (FINGER_RADIUS["Thumb"] as float) * FIST_THUMB_ROOM + _thumb_flesh(sample[2] as float) * FIST_THUMB_ROOM
			if gap < room and gap > 0.0001:
				var push := (at - nearest) / gap * (room - gap)
				for index in sample[1] as Array:
					p[index as int] += push
				at += push
	p[2] = p[1] + (p[2] - p[1]).normalized() * (lengths[1] as float) # (the bones keep their lengths)
	p[3] = p[2] + (p[3] - p[2]).normalized() * (lengths[2] as float)


## The angle from `from` to `to` about `axis` seen in the plane the axis is the normal of: the part of a bone's direction that lies along the hinge does not count.
func _hinge_angle(from: Vector3, to: Vector3, axis: Vector3) -> float:
	var flat_from := from - axis * from.dot(axis)
	var flat_to := to - axis * to.dot(axis)
	if flat_from.length_squared() < 0.000001 or flat_to.length_squared() < 0.000001:
		return 0.0
	return flat_from.signed_angle_to(flat_to, axis)


## Turns the finger about the palm's normal at its knuckle by `angle`, away from the middle finger: towards the index side for the index, towards the little finger for the ring and the little finger
## (`across` is the direction from the index knuckle to the little finger's).
func _spread_finger(skel: Skeleton3D, knuckle: int, next_joint: int, normal: Vector3, across: Vector3, angle: float) -> void:
	if absf(angle) < 0.0001:
		return
	var pose := skel.get_bone_global_pose(knuckle)
	var along := (skel.get_bone_global_pose(next_joint).origin - pose.origin).normalized() # (the finger's own direction: the second joint)
	var toward_little := signf((normal.cross(along)).dot(across)) # (the way a positive turn about the normal moves the finger)
	var sign_away := -1.0 if skel.get_bone_name(knuckle).contains("Index") else 1.0
	pose.basis = Basis(normal, angle * toward_little * sign_away) * pose.basis
	skel.set_bone_global_pose(knuckle, pose)


## Makes the item's real surface the one the fingers close on: built from the drawn model's triangles the first time an item is held (cached per item), moved with the hand every frame.
func set_item_shape(item_id: StringName, model: Node3D, hull_inside: bool = true) -> void:
	if item_collider == null or _item_shape_id != item_id:
		if item_collider != null:
			item_collider.queue_free()
			item_collider = null
		item_collider = ItemCollider.build(model, StringName("held_" + String(item_id)), hull_inside)
		add_child(item_collider)
		_collider_born = Engine.get_physics_frames()
		_item_shape_id = item_id
	var moved := model.transform.origin.distance_to(item_model_local.origin) > 0.001 or (model.transform.basis.orthonormalized().get_rotation_quaternion().angle_to(item_model_local.basis.orthonormalized().get_rotation_quaternion()) > 0.01)
	if moved and _grip_amount < 0.5: # (the item lies differently in the hand: the closures and the thumb are searched again; not while the grip is on, or a model that sways would restart the search every frame)
		_closures = {}
		_thumb_item_for = &""
	item_model_local = model.transform


## The distance from a point (skeleton space) to the item's surface: the real mesh when there is one (its sign from the stand-in), else the stand-in (a ball, or a cylinder along `half_axis`) minus its radius.
func _surface(point: Vector3, center: Vector3, half_axis: Vector3) -> float:
	if _surface_real:
		var real := absf(item_collider.distance(get_skeleton().global_transform * point)) # (only the size of it: a triangle mesh's own sign is which side of one triangle the point is)
		var inside := _shape_distance(point, center, half_axis) - grip_radius < 0.0 # (inside the stand-in...)
		if inside and item_collider.hull_body != null: # (...and, for an item with a hull, inside that too: each is wrong in a different place, a point both call inside is inside)
			inside = item_collider.is_inside(get_skeleton().global_transform * point)
		if inside and real > MESH_INSIDE_CHECK: # (well away from the surface yet called inside by both: in a hollow the hull fills (the apple's dimple round its stalk)? the mesh's own triangles say)
			inside = item_collider.is_inside_mesh(get_skeleton().global_transform * point)
		return -real if inside else real
	return _shape_distance(point, center, half_axis) - grip_radius


## The gap of each bone of the finger to the item: the nearest of its samples (three along the bone, the far joint included) to the item's core, minus the item's radius and the finger's skin.
func _segment_gaps(skel: Skeleton3D, chain: Array[int], finger: String, center: Vector3, half_axis: Vector3) -> Array[float]:
	var joints: Array[Vector3] = []
	for bone in chain:
		joints.append(skel.get_bone_global_pose(bone).origin)
	if chain.size() == 3:
		joints.append(_thumb_tip(skel, chain))
	var gaps: Array[float] = []
	for k in 3:
		var nearest := INF
		for sample in [0.33, 0.5, 0.67, 1.0]:
			nearest = minf(nearest, _surface(joints[k].lerp(joints[k + 1], sample), center, half_axis))
		gaps.append(nearest - (FINGER_RADIUS[finger] as float))
	return gaps


## How far the finger's skin is inside the item at its worst point (joints, tip and three points along each phalanx of the posed finger), m; 0 when it is not.
func _skin_penetration(skel: Skeleton3D, chain: Array[int], finger: String, center: Vector3, half_axis: Vector3) -> float:
	var joints: Array[Vector3] = []
	for bone in chain:
		joints.append(skel.get_bone_global_pose(bone).origin)
	if chain.size() == 3:
		joints.append(_thumb_tip(skel, chain))
	var worst := 0.0
	var nearest := INF
	for k in joints.size() - 1:
		for sample in [0.0, 0.33, 0.67, 1.0]:
			var point: Vector3 = joints[k].lerp(joints[k + 1], sample)
			var distance := _surface(point, center, half_axis) - (FINGER_RADIUS[finger] as float) # (the skin's gap: negative = into the item)
			worst = maxf(worst, -distance)
			nearest = minf(nearest, distance)
	debug_touch[finger] = nearest
	return worst


func _record_finger(skel: Skeleton3D, hand: int, chain: Array[int], finger: String) -> void:
	var line := PackedVector3Array([skel.global_transform * skel.get_bone_global_pose(hand).origin])
	for bone in chain:
		line.append(skel.global_transform * skel.get_bone_global_pose(bone).origin)
	debug_hand_joints[finger] = line
	if _bones.has(&"right"):
		debug_hand_joints["arm"] = PackedVector3Array([skel.global_transform * skel.get_bone_global_pose(_bones[&"right"][0]).origin, skel.global_transform * skel.get_bone_global_pose(_bones[&"right"][1]).origin, skel.global_transform * skel.get_bone_global_pose(hand).origin])


## Distance from `point` to the item's core: its centre for a ball, the segment centre +- half_axis for a cylinder.
func _shape_distance(point: Vector3, center: Vector3, half_axis: Vector3) -> float:
	if half_axis == Vector3.ZERO:
		return point.distance_to(center)
	return point.distance_to(Geometry3D.get_closest_point_to_segment(point, center - half_axis, center + half_axis))


## The whole finger closing the way a fist does (the three joints together, in the ratio of a fist's bends, each stopping at what a hand can do): from the open finger the closure grows until a bone meets the
## item, or the joints reach their limits. A part of the finger that is already within `contact` of the item at the start (near a knuckle, where the item may lie right under the base of the finger) only stops
## the closing when closing brings it closer; a part that moves away or stays where it is does not.
func _close_until_contact(points: Array[Vector3], axis: Vector3, caps: Array[float], fist: Array, center: Vector3, half_axis: Vector3, contact: float) -> Array[float]:
	var steps := 28
	var most := 0.0 # (the largest closure any joint can still go to: its cap over its share of a fist)
	for joint in 3:
		most = maxf(most, maxf(caps[joint], 0.0) / maxf(fist[joint] as float, 0.001))
	var angles_at := func(closure: float) -> Array[float]:
		var result: Array[float] = []
		for joint in 3:
			result.append(minf((fist[joint] as float) * closure, maxf(caps[joint], 0.0)))
		return result
	var start := _wrap_distances(points, axis, angles_at.call(0.0), center, half_axis)
	var blocked := func(closure: float) -> bool:
		var now := _wrap_distances(points, axis, angles_at.call(closure), center, half_axis)
		for i in now.size():
			if now[i] <= contact and now[i] < start[i] - 0.0005:
				return true
		return false
	var previous := 0.0
	for i in steps + 1:
		var closure := most * float(i) / float(steps)
		if blocked.call(closure):
			var clear := previous
			var touching := closure
			for bisect in 8:
				var mid := (clear + touching) * 0.5
				if blocked.call(mid):
					touching = mid
				else:
					clear = mid
			return angles_at.call(clear)
		previous = closure
	return angles_at.call(most)


## The distances from the item's surface of the samples along the finger's bones (four per bone) with its joints bent by `angles`: what `_wrap_gap` takes the smallest of, kept apart.
func _wrap_distances(points: Array[Vector3], axis: Vector3, angles: Array[float], center: Vector3, half_axis: Vector3) -> PackedFloat32Array:
	var result := PackedFloat32Array()
	var position := points[0]
	var cumulative := 0.0
	for joint in 3:
		cumulative += angles[joint]
		var segment := Basis(axis, cumulative) * (points[joint + 1] - points[joint])
		for sample in ([0.67, 1.0] if joint == 0 else [0.33, 0.5, 0.67, 1.0]): # (the base of the finger, next to its knuckle, hardly moves as it closes: it lies where it lies)
			result.append(_surface(position + segment * sample, center, half_axis))
		position += segment
	return result


## The finger laid on the item from the knuckle to the tip: the joints go one after the other (knuckle first), each bending until the joint after it reaches the item's offset surface (the item's radius + the
## finger's skin), the tip last, on the surface itself. A bone is a chord of the curve the finger follows, so its middle would sink into the item by the chord's sagitta: the joints are held that much further out
## (`margin`), and the smallest margin at which no bone's samples are inside the item is the one kept. Every bone then lies on the item and none of it is inside; a joint stops at what a hand can do (`caps`) and
## never goes back past a straight finger (`lows`).
func _wrap_angles(points: Array[Vector3], axis: Vector3, caps: Array[float], lows: Array[float], center: Vector3, half_axis: Vector3, contact: float) -> Array[float]:
	var longest := maxf(points[0].distance_to(points[1]), maxf(points[1].distance_to(points[2]), points[2].distance_to(points[3])))
	var best: Array[float] = [0.0, 0.0, 0.0]
	var best_gap := -INF
	for margin in [0.0, 0.0015, 0.003, 0.0045, 0.006, 0.008, 0.010]:
		var radius: float = grip_radius + contact + margin # (the curve the finger follows: the item's radius, as far as it is round, and the finger's skin)
		var joint_distance := sqrt(radius * radius + longest * longest * 0.25) - grip_radius # (the joints of a chord whose middle touches the surface, from the surface)
		var angles: Array[float] = [0.0, 0.0, 0.0]
		for joint in 3:
			var wanted := joint_distance if joint < 2 else contact # (the tip is on the surface itself)
			angles[joint] = _reach_angle(points, axis, angles, joint, lows[joint], maxf(caps[joint], lows[joint]), wanted, center, half_axis)
		var gap := _wrap_gap(points, axis, angles, 0, center, half_axis)
		if gap > best_gap:
			best_gap = gap
			best = angles.duplicate()
		if gap >= contact - 0.0006:
			return angles # (no bone is inside the item)
	return best


## The smallest angle in [`low`, `high`] at which joint `joint` brings the joint after it to `wanted` from the item's core (the first crossing from the open side, then a bisection).
func _reach_angle(points: Array[Vector3], axis: Vector3, angles: Array[float], joint: int, low: float, high: float, wanted: float, center: Vector3, half_axis: Vector3) -> float:
	var steps := 24
	var previous := low
	for i in steps + 1:
		var angle := lerpf(low, high, float(i) / float(steps))
		angles[joint] = angle
		if _joint_distance(points, axis, angles, joint, center, half_axis) <= wanted:
			if i == 0:
				return low
			var below := previous
			var above := angle
			for bisect in 8:
				var mid := (below + above) * 0.5
				angles[joint] = mid
				if _joint_distance(points, axis, angles, joint, center, half_axis) <= wanted:
					above = mid
				else:
					below = mid
			return above
		previous = angle
	return high


## Distance from the item's core to the joint after `joint`, with the joints up to `joint` bent by `angles` about `axis`.
func _joint_distance(points: Array[Vector3], axis: Vector3, angles: Array[float], joint: int, center: Vector3, half_axis: Vector3) -> float:
	var position := points[0]
	var cumulative := 0.0
	for j in joint + 1:
		cumulative += angles[j]
		position += Basis(axis, cumulative) * (points[j + 1] - points[j])
	return _surface(position, center, half_axis)


## Smallest distance from the item's core to the finger's bones from `first` on (joints, tip, three points along each bone) bent by `angles` (rad, the joints after `first` as they are in `angles`) about `axis`.
func _wrap_gap(points: Array[Vector3], axis: Vector3, angles: Array[float], first: int, center: Vector3, half_axis: Vector3) -> float:
	var position := points[0]
	var cumulative := 0.0
	var nearest := INF
	for joint in 3:
		cumulative += angles[joint]
		var segment := Basis(axis, cumulative) * (points[joint + 1] - points[joint])
		if joint >= first:
			for sample in [0.33, 0.5, 0.67, 1.0]:
				nearest = minf(nearest, _surface(position + segment * sample, center, half_axis))
		position += segment
	return nearest


## The angle joint `joint` bends at curl `amount`: its limit x the curl, but not more than its cap (what a hand can still do) when closing.
func _joint_angle(limits: Array, caps: Array, joint: int, amount: float) -> float:
	var angle: float = (limits[joint] as float) * amount
	if amount > 0.0 and not caps.is_empty():
		angle = minf(angle, maxf(caps[joint] as float, 0.0))
	return angle


## Smallest distance from the item's core to the chain (the joints after the first, the tip and three points along each phalanx) with the finger bent by `amount` of its limits about `axis` (forward
## kinematics: the rotations share the axis): the finger's skin touches the item when this is `grip_radius` + the finger's radius.
func _chain_gap(points: Array[Vector3], axis: Vector3, limits: Array, amount: float, center: Vector3, half_axis: Vector3, caps: Array = []) -> float:
	var position := points[0]
	var cumulative := 0.0
	var nearest := INF
	for joint in 3:
		cumulative += _joint_angle(limits, caps, joint, amount)
		var segment := Basis(axis, cumulative) * (points[joint + 1] - points[joint])
		for sample in [0.33, 0.67, 1.0]:
			nearest = minf(nearest, _surface(position + segment * sample, center, half_axis))
		position += segment
	return nearest


## The thumb: its base bone turns toward where the thumb wraps round the item (`_thumb_wrap_start`, by at most `THUMB_SWING_MAX`), the two bones after it only close about one axis, by the angles `_refine_thumb` found so
## that each bone's real skin touches the item (as the fingers do), then each bone turned to point at the next joint. The target joints are smoothed in the hand's own frame (`GRIP_RATE`), so the thumb does not jump from one frame to
## the next, and blended in by the grip.
func _thumb_to_surface(skel: Skeleton3D, chain: Array[int], center: Vector3, half_axis: Vector3, hand_pose: Transform3D) -> void:
	if _thumb_pose == null and ClassDB.class_exists(&"ThumbPoseNative") and OS.get_environment("NONATIVEPOSE") == "":
		_thumb_pose = ClassDB.instantiate(&"ThumbPoseNative")
	if _thumb_pose == null or player_body == null:
		_thumb_to_surface_script(skel, chain, center, half_axis, hand_pose)
		return
	var inputs := _thumb_inputs(skel, chain, center, half_axis, hand_pose)
	if OS.get_environment("THUMBCMP") == "":
		_thumb_apply(chain, _thumb_pose.call("thumb_to_surface", skel, inputs))
		return
	var before := _all_bone_poses(skel) # (the labs, THUMBCMP: the script's own pose, then the native one from the same start, and how far apart they are)
	var saved := [_thumb_on_shaft, _thumb_way, _thumb_local.duplicate(), _shaft_inputs.duplicate()]
	_thumb_to_surface_script(skel, chain, center, half_axis, hand_pose)
	var script_poses := _all_bone_poses(skel)
	var script_state := [_thumb_on_shaft, _thumb_way, _thumb_local.duplicate()]
	_restore_bone_poses(skel, before)
	_thumb_on_shaft = saved[0]
	_thumb_way = saved[1]
	_thumb_local = saved[2]
	_shaft_inputs = saved[3]
	_thumb_apply(chain, _thumb_pose.call("thumb_to_surface", skel, inputs))
	var native_poses := _all_bone_poses(skel)
	var worst := 0.0
	for i in native_poses.size():
		var quaternion_a: Quaternion = native_poses[i][0]
		var quaternion_b: Quaternion = script_poses[i][0]
		worst = maxf(worst, minf((quaternion_a - quaternion_b).length(), (quaternion_a + quaternion_b).length())) # (q and -q are the same rotation)
	if script_state[0] != _thumb_on_shaft or not is_equal_approx(script_state[1], _thumb_way):
		worst += 1.0
	for k in 4:
		worst = maxf(worst, ((script_state[2] as PackedVector3Array)[k] - _thumb_local[k]).length())
	if worst > 0.001 and _thumb_cmp_reports < 6:
		_thumb_cmp_reports += 1
		var local_worst := 0.0
		for k in 4:
			local_worst = maxf(local_worst, ((script_state[2] as PackedVector3Array)[k] - _thumb_local[k]).length())
		print("THUMBCMP local script ", script_state[2], " native ", _thumb_local, " saved before ", saved[2], " flex ", _thumb_flex, " share ", _thumb_swing_share, " wrap angle ", _thumb_wrap_angle, " delta ", _grip_delta)
		print("THUMBCMP off by ", worst, " (local ", local_worst, ") item ", _item_shape_id, " frame ", Engine.get_physics_frames(), " on_shaft ", _thumb_on_shaft, "/", script_state[0], " way ", _thumb_way, "/", script_state[1], " refining ", _thumb_refining, " grip ", _grip_amount, " fresh_local ", _thumb_local.size())
	_thumb_cmp_calls += 1
	_thumb_cmp_worst = maxf(_thumb_cmp_worst, worst)
	if _thumb_cmp_calls % 100 == 0:
		print("THUMBCMP thumb native against script: ", _thumb_cmp_calls, " calls, worst difference ", _thumb_cmp_worst)


var _thumb_pose: RefCounted
var _thumb_cmp_calls := 0
var _thumb_cmp_worst := 0.0
var _thumb_cmp_reports := 0


func _thumb_constants() -> Dictionary:
	return {"THUMB_SHAFT_THICKNESS": PackedFloat64Array(THUMB_SHAFT_THICKNESS), "THUMB_SHAFT_AXIAL": THUMB_SHAFT_AXIAL, "THUMB_ROUND_CLEAR": THUMB_ROUND_CLEAR, "THUMB_SWING_MAX": THUMB_SWING_MAX,
		"THUMB_WRAP_MIN_HALF": THUMB_WRAP_MIN_HALF, "THUMB_WRAP_PAST": THUMB_WRAP_PAST, "GRIP_RATE": GRIP_RATE}


func _thumb_inputs(skel: Skeleton3D, chain: Array[int], center: Vector3, half_axis: Vector3, hand_pose: Transform3D) -> Dictionary:
	var inputs := _thumb_constants()
	_palm_normal_cached = _palm_normal(skel, &"right")
	inputs.merge({"chain": PackedInt32Array(chain), "center": center, "half_axis": half_axis, "hand_pose": hand_pose, "palm": _palm_normal_cached, "surface_real": _surface_real,
		"thumb_swing_share": _thumb_swing_share, "thumb_way": _thumb_way, "grip_amount": _grip_amount, "grip_delta": _grip_delta, "thumb_refining": _thumb_refining, "grip_radius": grip_radius,
		"thumb_local": _thumb_local.duplicate(), "shaft_thin": PackedFloat64Array(_shaft_thin), "thumb_flex": PackedFloat64Array(_thumb_flex), "thumb_wrap_angle": _thumb_wrap_angle,
		"index_mid": skel.find_bone(player_body.resolve_bone_name(&"RightHandIndex2")), "index_base": skel.find_bone(player_body.resolve_bone_name(&"RightHandIndex1")),
		"pinky_base": skel.find_bone(player_body.resolve_bone_name(&"RightHandPinky1")), "thumb_base": skel.find_bone(player_body.resolve_bone_name(&"RightHandThumb1"))})
	return inputs


func _thumb_apply(chain: Array[int], answer: Dictionary) -> void:
	_thumb_way = answer["thumb_way"]
	_thumb_on_shaft = answer["thumb_on_shaft"]
	_thumb_local = answer["thumb_local"]
	if _thumb_on_shaft:
		_shaft_inputs = [chain, answer["shaft_original"], Array(answer["shaft_lengths"] as PackedFloat64Array), _palm_normal_cached]


var _palm_normal_cached := Vector3.ZERO


func _thumb_to_surface_script(skel: Skeleton3D, chain: Array[int], center: Vector3, half_axis: Vector3, hand_pose: Transform3D) -> void:
	var original := PackedVector3Array()
	for bone in chain:
		original.append(skel.get_bone_global_pose(bone).origin)
	if chain.size() == 3: # (no leaf bone: the tip is a point just past the last joint, on the line of the bone before)
		original.append(_virtual_tip(skel, chain))
	var lengths := [original[0].distance_to(original[1]), original[1].distance_to(original[2]), original[2].distance_to(original[3])]
	var palm := _palm_normal(skel, &"right")
	var first_was := (original[1] - original[0]).normalized()
	var first := first_was # (the base bone turns toward where the thumb wraps round the item, by no more than a thumb's base turns)
	var aim := _thumb_wrap_start(skel, center, half_axis)
	if aim != Vector3.ZERO:
		var toward := (aim - original[0]).normalized()
		var angle := first_was.angle_to(toward)
		if angle > 0.0001:
			first = first_was.slerp(toward, minf(deg_to_rad(THUMB_SWING_MAX) / angle, 1.0) * _thumb_swing_share).normalized()
	var turn := Quaternion(first_was, first) if first_was.angle_to(first) > 0.0001 else Quaternion.IDENTITY
	var second_dir := turn * (original[2] - original[1]).normalized()
	var third_dir := turn * (original[3] - original[2]).normalized()
	var knuckle := original[0] + first * (lengths[0] as float)
	var core := center if half_axis == Vector3.ZERO else Geometry3D.get_closest_point_to_segment(knuckle, center - half_axis, center + half_axis)
	var toward_aim := (core - knuckle) if _surface_real else ((aim - knuckle) if aim != Vector3.ZERO else palm) # (the side the thumb closes toward: the item's core, so the bones wrap round it, not toward a point on its far side)
	var toward_dir := toward_aim.normalized() if toward_aim.length() > 0.002 else Vector3.ZERO
	_thumb_on_shaft = false
	var hinge := Vector3.ZERO # (the two outer bones only close, each about this one axis: they never swing sideways; the base bone rolls so that their plane holds the direction above)
	if toward_dir != Vector3.ZERO:
		hinge = first.cross(toward_dir)
	if hinge.length_squared() < 0.0025: # (the base bone points almost straight at it: sin of the angle under 0.05, the plane would spin)
		hinge = first_was.cross(palm)
	if hinge.length_squared() < 0.0025:
		hinge = first_was.cross(Vector3.UP)
	if hinge.length_squared() < 0.0025:
		hinge = first_was.cross(Vector3.RIGHT)
	hinge = hinge.normalized()
	var turning := hinge.cross(second_dir).dot(toward_dir) # (which way a positive turn about the hinge moves the second bone: toward the item or away)
	if absf(turning) > 0.02:
		_thumb_way = 1.0 if turning > 0.0 else -1.0
	var way := _thumb_way # (kept from the last frame where it is a tie, so the thumb does not swing to the other side)
	var bend_one: float = _thumb_flex[0]
	var bend_two: float = _thumb_flex[1] # (found by `_refine_thumb`: how far each joint has to close for its bone's skin to touch the item)
	var p := PackedVector3Array([original[0], knuckle, Vector3.ZERO, Vector3.ZERO])
	p[2] = p[1] + second_dir.rotated(hinge, way * bend_one) * (lengths[1] as float)
	p[3] = p[2] + third_dir.rotated(hinge, way * (bend_one + bend_two)) * (lengths[2] as float)
	if _surface_real and half_axis.length() >= THUMB_WRAP_MIN_HALF: # (a shaft: the thumb is not searched but laid round it, each bone along a line tangent to the shaft seen end on)
		var wrapped := _thumb_wrap_shaft(original, lengths, center, half_axis, palm)
		if wrapped.size() == 4:
			p = wrapped
			_thumb_on_shaft = true
			_shaft_inputs = [chain, original, lengths, palm] # (for the search to lay the thumb round again within the frame)
	var to_hand := hand_pose.affine_inverse()
	var amount := _grip_amount
	var fresh := _thumb_local.size() < 4 or _grip_amount <= 0.05 # (no history yet: start from the solution)
	if _thumb_local.size() < 4:
		_thumb_local.resize(4)
	var axis_hand := (to_hand.basis * half_axis).normalized() if (_thumb_on_shaft and half_axis.length() > 0.0001) else Vector3.ZERO
	var core_hand := to_hand * center
	for k in range(1, 4):
		var wanted: Vector3 = to_hand * p[k]
		var smoothed := wanted if (fresh or _thumb_refining) else (_thumb_local[k] as Vector3).lerp(wanted, 1.0 - exp(-GRIP_RATE * _grip_delta))
		if axis_hand != Vector3.ZERO and not fresh: # (round a shaft the thumb comes round it, not across it: a joint on its way is never nearer the shaft's axis than where it goes, so it passes over the fingers on the shaft, not through them)
			var radial := smoothed - core_hand
			radial -= axis_hand * radial.dot(axis_hand)
			var wanted_radial := wanted - core_hand
			wanted_radial -= axis_hand * wanted_radial.dot(axis_hand)
			var least := wanted_radial.length() + THUMB_ROUND_CLEAR * clampf(smoothed.distance_to(wanted) / 0.01, 0.0, 1.0)
			if radial.length() > 0.0001 and radial.length() < least:
				smoothed += radial.normalized() * (least - radial.length())
		_thumb_local[k] = smoothed
		p[k] = hand_pose * (to_hand * original[k]).lerp(smoothed, amount)
	for k in 3: # (each bone turned to point at the next joint, base first: the children follow)
		var joint_pose := skel.get_bone_global_pose(chain[k])
		var from := (skel.get_bone_global_pose(chain[k + 1]).origin - joint_pose.origin) if k + 1 < chain.size() else (_virtual_tip(skel, chain) - joint_pose.origin)
		var to := p[k + 1] - joint_pose.origin
		var axis := from.cross(to)
		if from.length_squared() > 0.0000001 and to.length_squared() > 0.0000001 and axis.length_squared() > 0.000000001:
			joint_pose.basis = Basis(axis.normalized(), from.angle_to(to)) * joint_pose.basis
			skel.set_bone_global_pose(chain[k], joint_pose)


## The thumb laid round a shaft: look along the shaft and it is a circle (its radius and the thumb's thickness); from the thumb's base each bone in turn runs along the line from its start that is tangent to
## that circle, going round toward the side away from the palm, so every bone touches the shaft and bends no more than the circle makes it. Each bone keeps a little of the way it points along the shaft (at most
## `THUMB_SHAFT_AXIAL` of its length), a helix. Empty when the base is inside the circle or the palm gives no direction.
func _thumb_wrap_shaft(original: PackedVector3Array, lengths: Array, center: Vector3, half_axis: Vector3, palm: Vector3) -> PackedVector3Array:
	var ax := half_axis.normalized()
	var e1 := palm - ax * palm.dot(ax)
	if e1.length() < 0.001:
		return PackedVector3Array()
	e1 = e1.normalized()
	var e2 := ax.cross(e1)
	var thickness: Array[float] = THUMB_SHAFT_THICKNESS # (the thumb's flesh round each of its three bones: the last is thinner)
	var start := original[0] - center
	var advance := -1.0 if atan2(start.dot(e2), start.dot(e1)) > 0.0 else 1.0 # (toward the angle 0: the side away from the palm)
	var points := PackedVector3Array([original[0]])
	for k in 3:
		var radius := grip_radius + thickness[k] - _shaft_thin[k]
		var rel := points[k] - center
		var q := Vector2(rel.dot(e1), rel.dot(e2))
		var axial_share := clampf((original[k + 1] - original[k]).normalized().dot(ax), -THUMB_SHAFT_AXIAL, THUMB_SHAFT_AXIAL)
		var plane_length := (lengths[k] as float) * sqrt(1.0 - axial_share * axial_share) # (the part of the bone that goes round the shaft)
		var distance := q.length()
		var d: Vector2
		if distance < radius * 0.98 and distance > 0.0 and radius - distance < plane_length: # (nearer the shaft than this bone is to lie (a bone lifted over the fingers on the shaft): it goes on round and out, ending at its own distance)
			var u_in := q / distance
			var x_in := (distance * distance + radius * radius - plane_length * plane_length) / (2.0 * distance)
			var h_in := sqrt(maxf(radius * radius - x_in * x_in, 0.0))
			var around_in := Vector2(-u_in.y, u_in.x)
			var end_in_a := u_in * x_in + around_in * h_in
			var end_in_b := u_in * x_in - around_in * h_in
			var end_in := end_in_a if angle_difference(q.angle(), end_in_a.angle()) * advance > 0.0 else end_in_b
			d = (end_in - q).normalized()
		elif distance <= radius * 1.02: # (already as near the shaft as that: it goes on round it, not toward it)
			d = Vector2(-q.y, q.x).normalized() * (advance if distance > 0.0 else 1.0)
		else:
			var beta := acos(radius / distance)
			var tangent_at := q.angle() + advance * beta
			var tangent_point := Vector2(cos(tangent_at), sin(tangent_at)) * radius
			d = (tangent_point - q).normalized()
			if (tangent_point - q).length() > plane_length: # (the bone ends before the tangent point: it ends on the circle instead, so it still touches)
				if distance - radius >= plane_length:
					d = -q / distance
				else:
					var u := q / distance
					var x := (distance * distance + radius * radius - plane_length * plane_length) / (2.0 * distance)
					var h := sqrt(maxf(radius * radius - x * x, 0.0))
					var around := Vector2(-u.y, u.x)
					var end_a := u * x + around * h
					var end_b := u * x - around * h
					var angle_a := angle_difference(q.angle(), end_a.angle())
					var end := end_a if angle_a * advance > 0.0 else end_b
					d = (end - q).normalized()
		var q_next := q + d * plane_length
		points.append(center + e1 * q_next.x + e2 * q_next.y + ax * (rel.dot(ax) + axial_share * (lengths[k] as float)))
	return points


## Where the thumb wraps round the item, which its base bone turns toward: round the shaft (for a ball or a short handle, round the line of the fingers' bases) by `THUMB_WRAP_ANGLE` from the side away from the
## palm toward the thumb's own side, along it a little past the index finger, at the item's radius and a centimetre. Zero vector when the bones are not found.
func _thumb_wrap_start(skel: Skeleton3D, center: Vector3, half_axis: Vector3) -> Vector3:
	if player_body == null:
		return Vector3.ZERO
	var along := half_axis.normalized() if half_axis.length() >= THUMB_WRAP_MIN_HALF else Vector3.ZERO
	var index_mid := skel.find_bone(player_body.resolve_bone_name(&"RightHandIndex2"))
	var index_base := skel.find_bone(player_body.resolve_bone_name(&"RightHandIndex1"))
	var pinky_base := skel.find_bone(player_body.resolve_bone_name(&"RightHandPinky1"))
	if index_mid < 0 or index_base < 0 or pinky_base < 0:
		return Vector3.ZERO
	if along == Vector3.ZERO: # (a ball or a short handle: the fingers stack along the line from the little finger's base to the index finger's, which the thumb wraps round)
		along = (skel.get_bone_global_pose(index_base).origin - skel.get_bone_global_pose(pinky_base).origin).normalized()
	var mid := skel.get_bone_global_pose(index_mid).origin - center
	var palm := _palm_normal(skel, &"right") # (the thumb goes round to the far side of the shaft from the palm, where the fingers' tips meet it: the thumb's own side of the shaft, not the index finger's middle joint's, which it cannot reach)
	var ref := (palm - along * palm.dot(along)).normalized()
	var side := along.cross(ref)
	var thumb_base := skel.find_bone(player_body.resolve_bone_name(&"RightHandThumb1"))
	if thumb_base < 0:
		return Vector3.ZERO
	var base_at := skel.get_bone_global_pose(thumb_base).origin - center
	var thumb_side := signf(base_at.dot(side)) # (the thumb comes from one side of the palm, the fingers from the other: it wraps round the way that is its own)
	var radial := ref * cos(deg_to_rad(_thumb_wrap_angle)) + side * thumb_side * sin(deg_to_rad(_thumb_wrap_angle))
	if radial.length_squared() < 0.000001:
		return Vector3.ZERO
	var toward_index := signf((skel.get_bone_global_pose(index_base).origin - skel.get_bone_global_pose(pinky_base).origin).dot(along))
	var at := mid.dot(along) + toward_index * THUMB_WRAP_PAST
	return center + along * at + radial.normalized() * (grip_radius + 0.01)


## The tip of a chain with no leaf bone: a point past the last joint along that bone's own direction (taken from the rest pose, so it turns with the bone, not with the one before it).
func _virtual_tip(skel: Skeleton3D, chain: Array[int]) -> Vector3:
	var last := chain[chain.size() - 1]
	var rest_last := skel.get_bone_global_rest(last)
	var rest_before := skel.get_bone_global_rest(chain[chain.size() - 2])
	var local_offset := rest_last.basis.inverse() * ((rest_last.origin - rest_before.origin) * 0.7)
	var pose := skel.get_bone_global_pose(last)
	return pose.origin + pose.basis * local_offset


func _thumb_tip(skel: Skeleton3D, chain: Array[int]) -> Vector3:
	if chain.size() == 4:
		return skel.get_bone_global_pose(chain[3]).origin
	return _virtual_tip(skel, chain)


## The bone's orientation held within `turn_step` of where this pass left it last time (its children follow it).
func _limit_turn(skel: Skeleton3D, bone: int) -> void:
	if turn_step <= 0.0:
		return
	var pose := skel.get_bone_global_pose(bone)
	var last: Array = _last_basis.get(bone, [])
	if not last.is_empty() and Engine.get_physics_frames() - int(last[1]) <= 2:
		var before: Quaternion = (last[0] as Basis).get_rotation_quaternion()
		var wanted := pose.basis.get_rotation_quaternion()
		var angle := before.angle_to(wanted)
		if angle > turn_step:
			pose.basis = Basis(before.slerp(wanted, turn_step / angle))
			skel.set_bone_global_pose(bone, pose)
	_last_basis[bone] = [pose.basis, Engine.get_physics_frames()]


func _aim(skel: Skeleton3D, bone: int, child: int, target: Vector3) -> void:
	var pose := skel.get_bone_global_pose(bone)
	var from := skel.get_bone_global_pose(child).origin - pose.origin
	var to := target - pose.origin
	if from.length_squared() < 0.0000001 or to.length_squared() < 0.0000001:
		return
	pose.basis = Basis(Quaternion(from.normalized(), to.normalized())) * pose.basis
	skel.set_bone_global_pose(bone, pose)


## Twists the spine bones about the vertical (the three of them share the turn), the neck and head turning back by the same total so the view does not turn with the chest.
func _turn_spine(skel: Skeleton3D) -> void:
	if absf(torso_turn) < 0.001 or player_body == null:
		return
	if _spine.is_empty():
		for role: StringName in [&"Spine", &"Spine1", &"Spine2"]:
			var index := skel.find_bone(player_body.resolve_bone_name(role))
			if index >= 0:
				_spine.append(index)
		for role: StringName in [&"Neck", &"Head"]:
			var index := skel.find_bone(player_body.resolve_bone_name(role))
			if index >= 0:
				_neck.append(index)
	if _spine.is_empty():
		return
	var up := (skel.global_transform.basis.orthonormalized().inverse() * Vector3.UP).normalized()
	for bone in _spine:
		var parent := skel.get_bone_parent(bone)
		var parent_basis := skel.get_bone_global_pose(parent).basis.orthonormalized() if parent >= 0 else Basis.IDENTITY
		var current := skel.get_bone_global_pose(bone).basis.orthonormalized()
		skel.set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(up, torso_turn / float(_spine.size())) * current)).get_rotation_quaternion())
	for bone in _neck:
		var parent := skel.get_bone_parent(bone)
		var parent_basis := skel.get_bone_global_pose(parent).basis.orthonormalized()
		var current := skel.get_bone_global_pose(bone).basis.orthonormalized()
		skel.set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(up, -torso_turn / float(_neck.size())) * current)).get_rotation_quaternion())


## Bends the spine bones (the three of them share the lean) towards `lean_direction`, the head staying a little level against it.
func _lean_spine(skel: Skeleton3D) -> void:
	if lean <= 0.001 or player_body == null:
		return
	if _spine.is_empty():
		for role: StringName in [&"Spine", &"Spine1", &"Spine2"]:
			var index := skel.find_bone(player_body.resolve_bone_name(role))
			if index >= 0:
				_spine.append(index)
		for role: StringName in [&"Neck", &"Head"]:
			var index := skel.find_bone(player_body.resolve_bone_name(role))
			if index >= 0:
				_neck.append(index)
	var to_skeleton := skel.global_transform.basis.orthonormalized().inverse()
	var direction := (to_skeleton * lean_direction).normalized()
	var axis := Vector3.UP.cross(direction)
	if axis.length() < 0.001 or _spine.is_empty():
		return
	axis = axis.normalized()
	var hips := skel.find_bone(player_body.resolve_bone_name(&"Hips"))
	if hinge and hips >= 0 and not _spine.is_empty(): # a hip hinge: the whole torso turns about the hips as one piece (the reach is worked out that way: the shoulder goes forward and down by the radius from the hips), the first spine bone carries the other two
		var pivot := skel.get_bone_global_pose(hips).origin
		var turn := Basis(axis, lean)
		var first := _spine[0]
		var pose := skel.get_bone_global_pose(first)
		pose.origin = pivot + turn * (pose.origin - pivot)
		pose.basis = (turn * pose.basis).orthonormalized()
		skel.set_bone_global_pose(first, pose)
	else:
		for bone in _spine:
			var parent := skel.get_bone_parent(bone)
			var parent_basis := skel.get_bone_global_pose(parent).basis.orthonormalized() if parent >= 0 else Basis.IDENTITY
			var current := skel.get_bone_global_pose(bone).basis.orthonormalized()
			skel.set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(axis, lean / float(_spine.size())) * current)).get_rotation_quaternion())
	for bone in _neck: # (the head stays level against the lean: the eye moves with the chest but keeps looking where it looked)
		var parent := skel.get_bone_parent(bone)
		var parent_basis := skel.get_bone_global_pose(parent).basis.orthonormalized()
		var current := skel.get_bone_global_pose(bone).basis.orthonormalized()
		skel.set_bone_pose_rotation(bone, (parent_basis.inverse() * (Basis(axis, -lean / float(_neck.size())) * current)).get_rotation_quaternion())


func _drop_hips(skel: Skeleton3D) -> void:
	if hips_drop <= 0.001 or player_body == null:
		return
	var hips := skel.find_bone(player_body.resolve_bone_name(&"Hips"))
	if hips < 0:
		return
	var pose := skel.get_bone_global_pose(hips)
	pose.origin.y -= hips_drop / maxf(skel.global_transform.basis.get_scale().y, 0.001)
	skel.set_bone_global_pose(hips, pose)

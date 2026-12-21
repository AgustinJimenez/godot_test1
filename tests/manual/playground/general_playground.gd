extends Node3D
## Acceptance scene for v2 foot IK: flat, ramps 15/30/45 deg, three staircases. F6 toggles it.
## Headless `-- --foot-ik-v2-check` (and other flags below) walk / replay it and grade it.
const SIDES: Array[StringName] = [&"left", &"right"]
const BODY_ROLES: Array[StringName] = [&"Hips", &"Spine", &"Spine1", &"Spine2", &"LeftShoulder", &"RightShoulder", &"LeftArm", &"RightArm"]
const SESSION := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_session.gd")
const POSE_DUMP := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_pose_dump.gd")
const TURN_CHECK := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_turn_check.gd")
const SPAWN := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_spawn.gd")
const STUN_COURSE := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_stun_course.gd")
const DUMMY_DROPS := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_dummy_drops.gd")
const HIT_REACTIONS := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_hit_reactions.gd")
const TELEPORT_PAD := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_teleport_pad.gd")
const STAIRS_WALK := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_stairs_walk.gd")
const PERF_PROBE := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_perf_probe.gd")
const JOINT_FLASH := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_joint_flash.gd")
const TRACE_WRITER := preload("res://tests/manual/foot_ik/foot_ik_trace_writer.gd")
const TRACE_PATH := "user://foot_ik_v2.jsonl"
## Headless checks write here so they can never overwrite a live session's trace.
const CHECK_TRACE_PATH := "user://foot_ik_v2_check.jsonl"
const TRACE_MAX_LINES := 2000
const SETTLE_FRAMES := 20
## Long enough to climb every surface (~96 frames), no longer - past that it walks off and falls.
const WALK_FRAMES := 90
## Toe tip / heel must not float more than this above the real surface on a foot meant to be down.
const FORWARD_FLOAT_LIMIT := 0.21 # one 0.20 m riser plus a cm
## ...only a handful of frames may exceed TIP_FLOAT_TOLERANCE (a foot that stays up must fail).
const FORWARD_FLOAT_FRAMES := 12
## Ankle error is only graded for feet at least this planted (see the modifier's plant weight).
const PLANT_GRADED_MIN := 0.95
## How far a corrected foot may end from its final target; a clamped foot is not graded.
const ANKLE_TOLERANCE := 0.06
const TILT_TOLERANCE_DEG := 12.0
## The user's scenario: stand on the closest ramp and strafe left/right along the cross-slope.
const LATERAL_LANE := 1        # ramp15
## Live session replayed: on ramp15 across the slope (yaw ~99 deg), strafing DOWN/UPhill in passes.
const REPLAY_START_X_OFFSET := 1.7
const REPLAY_START_Z := -0.6
const REPLAY_YAW_DEG := 99.0
## Regression: idle across a ramp, downhill foot out of reach (hung ~7 cm); run, JUMP, walk/stop.
const IDLE_START_X_OFFSET := 4.9 # root x -3.1 (on the floor) relative to the ramp lane's x
const IDLE_START_Z := 0.19
const IDLE_YAW_DEG := 89.0
const IDLE_FROM_FLOOR := true
const IDLE_REPLAY := [
	{"name": "approach", "input": Vector2(0.0, -1.0), "frames": 12, "grade": false},
	{"name": "jump", "input": Vector2(0.0, -1.0), "frames": 50, "jump": true, "grade": false},
	{"name": "land_walk", "input": Vector2(0.0, -1.0), "frames": 16, "grade": false},
	{"name": "idle_a", "input": Vector2.ZERO, "frames": 10, "grade": true},
	{"name": "walk_a", "input": Vector2(0.0, -1.0), "frames": 31, "grade": false},
	{"name": "idle_b", "input": Vector2.ZERO, "frames": 85, "grade": true},
	{"name": "walk_b", "input": Vector2(0.0, -1.0), "frames": 34, "yaw": 95.1, "grade": false},
	{"name": "idle_end", "input": Vector2.ZERO, "frames": 450, "grade": true},
]
## The same history for the session videos (`--hop-ramp2`): the walk after the fall is stopped by the side of the next ramp, so the player is teleported onto the second and the third ramp, and walks across each.
const IDLE_REPLAY_HOP := [
	{"name": "approach", "input": Vector2(0.0, -1.0), "frames": 12, "grade": false},
	{"name": "jump", "input": Vector2(0.0, -1.0), "frames": 50, "jump": true, "grade": false},
	{"name": "land_walk", "input": Vector2(0.0, -1.0), "frames": 16, "grade": false},
	{"name": "idle_a", "input": Vector2.ZERO, "frames": 10, "grade": true},
	{"name": "walk_a", "input": Vector2(0.0, -1.0), "frames": 10, "grade": false},
	{"name": "tp_ramp2", "input": Vector2.ZERO, "frames": 30, "teleport": Vector3(-13.6, 1.19, 0.0), "grade": false},
	{"name": "idle_b", "input": Vector2.ZERO, "frames": 85, "grade": true},
	{"name": "walk_b", "input": Vector2(0.0, -1.0), "frames": 34, "yaw": 95.1, "grade": false},
	{"name": "walk_off2", "input": Vector2(0.0, -1.0), "frames": 70, "grade": false},
	{"name": "tp_ramp3", "input": Vector2.ZERO, "frames": 30, "teleport": Vector3(-21.6, 1.7, 0.0), "grade": false},
	{"name": "walk_ramp3", "input": Vector2(0.0, -1.0), "frames": 60, "yaw": 95.1, "grade": false},
	{"name": "idle_end", "input": Vector2.ZERO, "frames": 450, "grade": true},
]
## Walking up and down while looking to the sides (`--look-sides`, on a ramp; add `--on-floor` for the flat floor beside it, to compare): yaw +-90 deg, strafing along the slope both ways, with a stop between.
const LOOK_FRAMES := 30
const LOOK_PLANTED_MIN := 0.95 # plant weight: a foot at least this planted must lie on the surface
const LOOK_PLANTED_LIMIT := 0.04
const LOOK_SETTLE := 45 # frames of the landing at the start are not graded
const LOOK_PLANTED_FAIL := 0.08 # the planted foot may not hang higher than this while walking up and down looking to the sides
const LOOK_SIDES_REPLAY := [
	{"name": "idle_start", "input": Vector2.ZERO, "frames": 30, "yaw": 90.0, "grade": true},
	{"name": "left_up", "input": Vector2(1.0, 0.0), "frames": 2 * LOOK_FRAMES, "grade": true, "settle": 10},
	{"name": "left_stop_a", "input": Vector2.ZERO, "frames": 30, "grade": true},
	{"name": "left_down", "input": Vector2(-1.0, 0.0), "frames": LOOK_FRAMES * 3 / 5, "grade": true, "settle": 10},
	{"name": "left_stop_b", "input": Vector2.ZERO, "frames": 30, "grade": true},
	{"name": "right_up", "input": Vector2(-1.0, 0.0), "frames": 2 * LOOK_FRAMES, "yaw": -90.0, "grade": true, "settle": 10},
	{"name": "right_stop_a", "input": Vector2.ZERO, "frames": 30, "grade": true},
	{"name": "right_down", "input": Vector2(1.0, 0.0), "frames": LOOK_FRAMES * 3 / 5, "grade": true, "settle": 10},
	{"name": "idle_end", "input": Vector2.ZERO, "frames": 90, "grade": true},
]
## Run, jump, turn in the air (`--jump-turn`): on landing the feet must not stand fixed while the body slides.
const JUMP_TURN_REPLAY := [
	{"name": "jt_idle", "input": Vector2.ZERO, "frames": 20, "grade": false},
	{"name": "jt_run", "input": Vector2(0.0, -1.0), "frames": 50, "grade": false},
	{"name": "jt_air", "input": Vector2(0.0, -1.0), "frames": 40, "jump": true, "yaw_rate": 5.8, "grade": false},
	{"name": "jt_land", "input": Vector2(0.0, -1.0), "frames": 60, "grade": false},
	{"name": "jt_stop", "input": Vector2.ZERO, "frames": 60, "grade": false},
]
## Sprinting up a slope (`--sprint-slope`, ramp 30 deg unless `--ramp-index`): the sprint ends, the pace falls to the climb's and the slope clip plays.
const SPRINT_SLOPE_REPLAY := [
	{"name": "sl_idle", "input": Vector2.ZERO, "frames": 20, "yaw": 0.0, "grade": false},
	{"name": "sl_run", "input": Vector2(0.0, -1.0), "frames": 70, "sprint": true, "grade": false},
	{"name": "sl_stop", "input": Vector2.ZERO, "frames": 40, "grade": false},
]
const SPRINT_SLOPE_SETTLE := 45 # frames of the run before the pace and clip are graded
const SPRINT_SLOPE_MAX_SPEED := 2.2 # m/s: the slope clips' pace cap at 30 deg is about 1.3
## Pressing crouch (`--crouch-ramp`, ramp 45 deg unless `--ramp-index`; `--on-floor` on the flat floor): refused on the steep ramp, taken on the floor.
const CROUCH_REPLAY := [
	{"name": "cr_idle", "input": Vector2.ZERO, "frames": 25, "grade": false},
	{"name": "cr_press", "input": Vector2.ZERO, "frames": 40, "crouch_press": true, "grade": false},
]
## Turning in place on a ramp with the mouse (`--turn-ramp`, ramp 30 deg unless `--ramp-index`; `--on-floor` for the flat floor): the planted feet stay where they are until a twist limit, then step; they must not slide.
const TURN_RAMP_REPLAY := [
	{"name": "tr_idle", "input": Vector2.ZERO, "frames": 40, "yaw": 0.0, "grade": false},
	{"name": "tr_left", "input": Vector2.ZERO, "frames": 150, "mouse_yaw_rate": 1.5, "grade": false},
	{"name": "tr_hold", "input": Vector2.ZERO, "frames": 40, "grade": false},
	{"name": "tr_right", "input": Vector2.ZERO, "frames": 150, "mouse_yaw_rate": -1.5, "grade": false},
	{"name": "tr_end", "input": Vector2.ZERO, "frames": 40, "grade": false},
]
## Turn in place crouched (`--turn-crouch`, with `--turn-ramp --on-floor`): the same slow mouse turn, after the crouch key.
const TURN_CROUCH_REPLAY := [
	{"name": "tr_idle", "input": Vector2.ZERO, "frames": 40, "yaw": 0.0, "grade": false},
	{"name": "tr_press", "input": Vector2.ZERO, "frames": 60, "crouch_press": true, "grade": false},
	{"name": "tr_left", "input": Vector2.ZERO, "frames": 150, "mouse_yaw_rate": 1.5, "grade": false},
	{"name": "tr_hold", "input": Vector2.ZERO, "frames": 40, "grade": false},
	{"name": "tr_right", "input": Vector2.ZERO, "frames": 150, "mouse_yaw_rate": -1.5, "grade": false},
	{"name": "tr_end", "input": Vector2.ZERO, "frames": 40, "grade": false},
]
## A fast flick (`--turn-fast`, with `--turn-ramp`): 360 deg/s for a full circle each way, the mouse as fast as a player flicks it.
const TURN_FAST_REPLAY := [
	{"name": "tr_idle", "input": Vector2.ZERO, "frames": 40, "yaw": 0.0, "grade": false},
	{"name": "tr_left", "input": Vector2.ZERO, "frames": 60, "mouse_yaw_rate": 6.0, "grade": false},
	{"name": "tr_hold", "input": Vector2.ZERO, "frames": 60, "grade": false},
	{"name": "tr_right", "input": Vector2.ZERO, "frames": 60, "mouse_yaw_rate": -6.0, "grade": false},
	{"name": "tr_end", "input": Vector2.ZERO, "frames": 60, "grade": false},
]
## The Action Adventure pack's turn clips on the character (`--turn-clips`, on the flat floor; `--ramp-index=N` puts it on a ramp): left, then right, one shot each, with the foot IK on. Preview.
const TURN_CLIPS_REPLAY := [
	{"name": "tc_idle", "input": Vector2.ZERO, "frames": 50, "yaw": 0.0, "grade": false},
	{"name": "tc_left", "input": Vector2.ZERO, "frames": 120, "action": "unarmed_turn_left", "grade": false},
	{"name": "tc_pause", "input": Vector2.ZERO, "frames": 40, "grade": false},
	{"name": "tc_right", "input": Vector2.ZERO, "frames": 120, "action": "unarmed_turn_right", "grade": false},
	{"name": "tc_end", "input": Vector2.ZERO, "frames": 50, "grade": false},
]
## A mouse turn started right after a run stops (`--turn-after-stop`, flat floor): the feet are not pinned yet for the first 0.3 s, so they slide with the body then.
const TURN_AFTER_STOP_REPLAY := [
	{"name": "tr_idle", "input": Vector2.ZERO, "frames": 20, "yaw": 0.0, "grade": false},
	{"name": "tr_run", "input": Vector2(0.0, -1.0), "frames": 40, "grade": false},
	{"name": "tr_left", "input": Vector2.ZERO, "frames": 60, "mouse_yaw_rate": 4.0, "grade": false},
	{"name": "tr_end", "input": Vector2.ZERO, "frames": 40, "grade": false},
]
## Jumping on the 45 deg ramp: pelvis drop within `pelvis_limit` after PELVIS_GRACE_FRAMES.
const PELVIS_GRACE_FRAMES := 30
const JUMP_REPLAY := [
	{"name": "idle_settle", "input": Vector2.ZERO, "frames": 30, "grade": false},
	{"name": "jump", "input": Vector2.ZERO, "frames": 90, "jump": true, "grade": false,
			"pelvis_limit": 0.10, "max_drift": 0.10},
	{"name": "idle_after", "input": Vector2.ZERO, "frames": 60, "grade": false},
]
## Stricter than the walking replay: at rest both tips on the floor (the tip reads ~+1 cm planted).
const IDLE_FLOAT_LIMIT := 0.04
const IDLE_SETTLE_FRAMES := 40 # idle is graded only after the walk-to-idle transition settles
const STAIRS_EDGE_FLOAT_LIMIT := 0.04 # stairs edge, foot over a drop: slides to a safe zone
const RAMP_REPLAY := [
	{"name": "downhill1", "input": Vector2(-1.0, 0.0), "frames": 75},
	{"name": "pause1", "input": Vector2.ZERO, "frames": 5},
	{"name": "uphill1", "input": Vector2(1.0, 0.0), "frames": 100},
	{"name": "pause2", "input": Vector2.ZERO, "frames": 5},
	{"name": "downhill2", "input": Vector2(-1.0, 0.0), "frames": 112},
	{"name": "pause3", "input": Vector2.ZERO, "frames": 5},
	{"name": "uphill2", "input": Vector2(1.0, 0.0), "frames": 111},
	{"name": "end_idle", "input": Vector2.ZERO, "frames": 60},
]
## Pass limits for the toe-tip sphere against the real ramp on a foot that is meant to be down.
const TIP_CLIP_LIMIT := 0.02
const SURFACE_TIP_CLIP_LIMIT := 0.12 ## the all-surfaces walk: a toe may sink this far into a ramp at its base for a few frames, because the foot's rise is a spring (AGENT_TASKS/098; UE allows about 10 cm for the same reason). Measured 0.113 (3 frames). Idle checks keep 0.02.
const TIP_FLOAT_LIMIT := 0.08
## Ignore the drop-onto-the-ramp settle; grade the steady strafe only.
const MEASURE_AFTER := 0
const CLIP_TOLERANCE := 0.01
const REAL_WALK_CLIP_TOLERANCE := 0.06 ## (0.05 until 2026-11-30: the native stair controller now climbs the 0.20 m stair in this lane; the first frame of the step-up, when the body is lifted 18 cm in 4 frames, measures 0.053; it measured 0.184 before the toe-clear lift, and the old lane never climbed it) with the Mixamo walk (--temp-walk) the sole may sink this far into a riser for a few frames: the foot's rise is a spring (UP_HALF_LIFE), measured 0.032-0.046 (stair010, ramp30)
const TOE_TIP_MARGIN := 0.06
## Tip / heel grading: a grounded foot this far under / over the real surface is a TIP_CLIP / FLOAT.
const TIP_CLIP_TOLERANCE := 0.01
const TIP_FLOAT_TOLERANCE := 0.06
const HEEL_CLIP_TOLERANCE := 0.02
## A heel whose surface is this much lower than the foot's own is overhanging an edge.
const HEEL_OVERHANG_DROP := 0.07
## The tip touches the floor within this band around the surface (a resting toe sits ~1 cm up).
const TOUCH_BELOW := 0.015
const TOUCH_ABOVE := 0.022
const TIP_EVENT_LIMIT := 3 # printed per surface; the counts in the summary are complete

const RAMP_ANGLES := [15.0, 30.0, 45.0]
const STAIR_HEIGHTS := [0.10, 0.20, 0.35]
const RAMP_RUN := 4.2 # same run as the staircases (12 treads x 0.35)
const TREAD := 0.35
const RAMP_LIP := 0.2 # half the ramp box's thickness
const STAIR_STEPS := 12
const LANE_SPACING := 8.0
const STAIR_FIRST_LANE := 4
const STAIR_LANE_X := 5.0
const STAIR_LANE_SPACING := 5.0
const START_BACKOFF := 0.9
const LOOP_BACKOFF := 5.0 ## the looped view starts this far before the surface: a longer walk on the floor first
const LOOP_EXTRA_FRAMES := 420
## One lane per surface: flat, then the three ramps, then the three staircases.
const SPOTS := [
	{"name": "flat", "lane": 0, "kind": &"flat"},
	{"name": "ramp15", "lane": 1, "kind": &"ramp", "index": 0},
	{"name": "ramp30", "lane": 2, "kind": &"ramp", "index": 1},
	{"name": "ramp45", "lane": 3, "kind": &"ramp", "index": 2},
	{"name": "stair010", "lane": 4, "kind": &"stair", "index": 0},
	{"name": "stair020", "lane": 5, "kind": &"stair", "index": 1},
	# stair035 (lane 6) is not walked: at stair speed the player stops at its first 0.35 m riser.
]

@onready var player: Player = $Player

var _v2: FootIKV2Modifier
var _trace: FootIkTraceWriter
var _label: Label
var _run_id := ""
var _mode := "live"
var _last_tip_event := {}
var _tip_by_spot := {}
var _segment := ""
var _grade_now := true
var _from_floor := false
var _stairs_start := false
var _walk_frames := WALK_FRAMES ## --check-frames=N: walk each surface N frames (for a video: with it each surface is walked until the character is past its far end, N is the cap; the limits are tuned for 90)
var _stairs_x := 0.5
var _stairs_z := 1.36
var _foot_step_limit := 9.0 # a pose fault reads 9.9; `--stairs-turn` tightens it to a step size
var _pose_faults := 0 # graded frames with an impossible leg pose (knee behind, past a cap)
var _fuzz := false
var _foot_step_max := 0.0
var _look_sides := false
var _wrong_way_frames := 0
var _jump_air_frames := 0 ## --jump-stairs: frames of the "jump" segment the body is off the floor (0 = the jump never happened and the test graded a plain walk)
var _look_limit := LOOK_PLANTED_FAIL
var _sprint_slope_bad := 0
var _crouch_bad := 0
var _turn_slide_frames := 0
var _tl_prev := {}
var _topdown: Array = []
var _turn_prev_foot := {}
var _turn_prev_stepping := {}
const TURN_SLIDE_PER_FRAME := 0.003 # m a frame: a foot that stays where it is moves less; sliding with the turn moves 4 to 8 mm
const TURN_SLIDE_LIMIT := 25 # frames of sliding allowed over both 135 degree turns
const WRONG_WAY_LIMIT := 5 # frames the clip may disagree with the way the body moves (8 without the fix, 3 with it)
var _look_stats := {} # segment -> [planted clearance max, frames over the limit, frames planted]
var _turn_prev := {}
var _stairs_walk_lane := -1
var _pelvis_limit := INF
var _frames_in_segment := 0
var _drift_limit := INF
var _drift_excess := 0.0
var _segment_start_xz := Vector2.ZERO
var _pelvis_excess := 0.0
var _ramp_index := 0
var _ramp_index_given := false
var _jump_pressed_at := -100
var _toe_spheres := {}
var _heel_spheres := {}
var _tip_clip_max := 0.0
const HEEL_PUSH_OFF_PLANT := 0.9 ## plant weight under which the heel may rise (the push-off)
var _ledge_push_frames := 0
var _still_frames := 0 # frames the walk stood still at the end of a ramp (the ledge safety holds a walk into a drop for 0.5 s before it commits to the fall)
var _tip_float_max := 0.0
var _tip_clip_events := 0
var _tip_float_events := 0
var _tip_events_printed := {}
var _tip_material_touch: StandardMaterial3D
var _tip_material_air: StandardMaterial3D
var _sole_lines: ImmediateMesh
var _sole_line_material: StandardMaterial3D
var _side_material := {} # per foot: left blue, right orange (the sole line, the perpendicular ray, the ankle tag)
var _mid_ray := {} # per foot: Dictionary {origin, end, distance} of the ray from the middle of the sole along its normal
var _side_tags := {}
var _ray_bars := {}
var _marker_base := {} # per foot: each marker's height over the floor while the shoe's real bottom stands on it (the markers sit 1-3 cm above the sole: toe spring, the heel marker's raise)
var _checking := false
var _ramp_checking := false
var _idle_checking := false
var _finished := false ## the check has reported (a session keeps the process alive, so the lab stops here)
var _replay: Array = []
var _start := Vector3.ZERO # x offset from the ramp lane, z, yaw degrees
var _float_limit := TIP_FLOAT_LIMIT
var _spot := 0
var _only_spot := -1
var _spot_loop := false
var _spot_down := false ## --spot-down: walk the ramp downhill
var _step_log := false ## --log-steps: print every foot plant (see _log_steps)
var _step_planted := {}
var _step_last_frame := -1
var _step_last_pos := Vector3.ZERO
var _step_count := 0
var _settle := 0
var _walk := 0
var _worst_ankle := 0.0
var _worst_ankle_spot := ""
var _worst_tilt := 0.0
var _worst_tilt_spot := ""
var _worst_clip := 0.0
var _worst_clip_spot := ""
var _prev_foot := {}
var _worst_step := 0.0
var _worst_step_spot := ""


## The game plays the experiment walk (PlayerTempWalk, the Mixamo clip) in a window but the real UAL walk headless; `--temp-walk` makes a headless run use
## the walk the player actually sees (found by recording the suite in a window: the left leg shook there and every headless check passed).
func _enter_tree() -> void:
	PlayerTempWalk.set_use_in_headless("--temp-walk" in SESSION.user_args())
	_use_parametric_human()


## Run by hand (no check flag), the player is the parametric human the game uses (task 106): the character saved by the editor (the profile's, else the first one
## in user://characters, else the editor's default male), so the foot IK is tuned on that rig. The checks keep the stock character (their numbers were measured on it);
## `--stock-character` keeps it by hand too. The player is built in its own _ready, after this.
func _use_parametric_human() -> void:
	var args: PackedStringArray = SESSION.user_args()
	if "--stock-character" in args:
		return
	for arg: String in args:
		if arg.contains("check") and not "--saved-character" in args: # (--saved-character: watch a check with the saved character instead of the stock one; the numbers are only comparable on the stock one)
			return
	var saved: String = PlayerProfile.human_character
	if saved.is_empty():
		var names: PackedStringArray = CharacterStore.list_characters("user://characters")
		saved = names[0] if not names.is_empty() else ""
	if not saved.is_empty():
		_profile_character_before = PlayerProfile.human_character
		PlayerProfile.human_character = saved # (the variable only: nothing is written to the profile file)
		_restore_profile_character = true
		return
	var body: Node = find_child("Player", true, false)
	var player_body: Node = body.find_child("PlayerBody", true, false) if body != null else null
	if player_body == null and body != null and body.get_script() != null and "_avatar" in body:
		player_body = body
	if player_body != null and "_avatar" in player_body:
		player_body._avatar = HumanAvatar.build({"gender": "male", "clothes": "villager"}, 1, player_body.simulate_avatar_cloth) # (the editor's default: the villager clothes, simulated)


## The comparison row's ~20 players are stock dummies (each avatar costs about 8 s to build): only the lab's own Player is the parametric human. Its _ready has run
## by the time the lab's does, so the profile's character is put back here, before the row spawns its players.
## The ragdoll stations sit far out on the big floor (the floor is 340 x 240 m) so their ragdolls cost nothing where the foot IK is being tuned; a station only starts a
## fall or a hit while the lab character is within its radius (see `watch`, `active_radius` in the stations).
const STUN_POS := Vector3(62.0, 0.0, 55.0)
const DROPS_POS := Vector3(100.0, 0.0, 70.0)
const HITS_POS := Vector3(100.0, 0.0, 10.0)
const MAIN_PAD_POS := Vector3(3.0, 0.0, 9.0) ## the pad in the main area that takes the character to the ragdoll area: 8 m straight ahead of the spawn point
const RAGDOLL_PAD_POS := Vector3(90.0, 0.0, 42.0) ## the pad in the ragdoll area (between the hit reactions, the dummy drops and the stun course) that brings it back
var _ragdoll_stations: Array[Node] = []
## The stations are built (their dummies are whole characters, a few seconds each) only when the lab character comes within STATION_BUILD_RADIUS of one: until then they wait here.
const STATION_BUILD_RADIUS := 80.0
const STATION_CENTRE := Vector3(25.0, 0.0, 0.0) ## (from a station's origin: about the middle of its dummies)
var _pending_stations: Array[Node] = []
var _lab_player: Node3D


## The ragdoll stations are switched off (no animation, IK or physics, nothing drawn) while the character is far from them, and on when it comes near (10 m of margin
## before they switch off again, so standing at the edge does not flicker). A station in the middle of a fall or a hit is let finish.
## The checks build a station at once; the lab builds it when the character comes near.
func _add_station(p_station: Node3D) -> void:
	if p_station.staggered:
		_pending_stations.append(p_station)
	else:
		add_child(p_station)
		_ragdoll_stations.append(p_station)


func _update_station_activity() -> void:
	for pending: Node3D in _pending_stations.duplicate():
		if _lab_player != null and _lab_player.global_position.distance_to(pending.position + STATION_CENTRE) <= STATION_BUILD_RADIUS:
			_pending_stations.erase(pending)
			add_child(pending) # (its dummies are made one after the other from here: staggered)
			pending.watch = _lab_player
			_ragdoll_stations.append(pending)
	for station: Node in _ragdoll_stations:
		if station.watch == null:
			continue
		var awake: bool = station.process_mode != Node.PROCESS_MODE_DISABLED
		if not awake and station._watched_near():
			station.set_active(true)
		elif awake and not station._watched_near(10.0) and not station.is_busy():
			station.set_active(false)


## Two pads to walk between the main area and the ragdoll area (not in the checks: they put the character where they need it).
func _add_teleport_pads() -> void:
	for arg: String in SESSION.user_args():
		if arg.contains("check"):
			return
	var to_ragdoll: Node3D = TELEPORT_PAD.new()
	to_ragdoll.label_text = "RAGDOLL AREA  >>"
	to_ragdoll.color = Color(1.0, 0.45, 0.2)
	to_ragdoll.position = MAIN_PAD_POS
	var back: Node3D = TELEPORT_PAD.new()
	back.label_text = "<<  BACK TO THE MAIN AREA"
	back.color = Color(0.2, 0.85, 1.0)
	back.position = RAGDOLL_PAD_POS
	to_ragdoll.target = back
	back.target = to_ragdoll
	add_child(to_ragdoll)
	add_child(back)
var _restore_profile_character := false
var _profile_character_before := ""


func _ready() -> void:
	if "--ik-tune" in SESSION.user_args():
		get_tree().create_timer(0.0).timeout.connect(func() -> void: add_child(preload("res://tests/manual/foot_ik_v2/ik_tune_panel.gd").new())) # (after the lab has built its nodes: the panel is the last node, its tick runs last)
	var lab_character: String = PlayerProfile.human_character # (the character the lab's own player was built as: the dummies are built as the same one)
	if _restore_profile_character:
		PlayerProfile.human_character = _profile_character_before
	_build_terrain()
	_stun_course = STUN_COURSE.new() # platforms with sliding pillars and a sweeper bar at x = 30, z = 28: a hit stuns the character (ragdoll), then it gets up (--spawn=stun, --stun-check); z = 28 keeps it clear of the comparison row
	_stun_course.position = STUN_POS
	_stun_course.checking = "--stun-check" in SESSION.user_args()
	add_child(_stun_course)
	var other_check := false # (the other checks must not share the lab with four falling dummies: each Player records its own trace and the knee-vibration numbers would count them)
	for arg: String in SESSION.user_args():
		if arg.contains("check") and arg != "--dummy-check" and arg != "--hit-check":
			other_check = true
	var hit_only := "--hit-check" in SESSION.user_args() # (the hit-reaction check runs the lab without the dummy drops, and the dummy-drop check without the hit reactions)
	if not other_check and not hit_only:
		var dummy_drops := DUMMY_DROPS.new() # four stations where dummy characters fall in a loop (stairs, a ramp, a 3 m and a 5.5 m ledge) to show the ragdoll: x = 46, z = 30; --dummy-check judges it
		dummy_drops.position = DROPS_POS
		dummy_drops.checking = "--dummy-check" in SESSION.user_args()
		dummy_drops.character = lab_character
		dummy_drops.staggered = not dummy_drops.checking # (the dummies are built one per frame while you already play)
		_add_station(dummy_drops)
	if not other_check and "--dummy-check" not in SESSION.user_args():
		var hit_reactions := HIT_REACTIONS.new() # boxes, cars and big enemies hit dummies at different speeds, and a launch pad throws one into crates: x = 14, z = -40; --hit-check judges it
		hit_reactions.position = HITS_POS
		hit_reactions.checking = "--hit-check" in SESSION.user_args()
		hit_reactions.character = lab_character
		hit_reactions.staggered = not hit_reactions.checking
		_add_station(hit_reactions)
	_add_teleport_pads()
	Engine.physics_ticks_per_second = 60
	for arg: String in SESSION.user_args(): # physics tick rate other than the project's 60 (AGENT_TASKS/098: the "60" in the rates)
		if arg.begins_with("--ticks="):
			Engine.physics_ticks_per_second = arg.trim_prefix("--ticks=").to_int()
	_checking = "--foot-ik-v2-check" in SESSION.user_args()
	for arg: String in SESSION.user_args():
		if arg.begins_with("--check-frames="):
			_walk_frames = maxi(arg.trim_prefix("--check-frames=").to_int(), 1)
	for arg: String in SESSION.user_args(): # --spot=N: walk only that surface of the flat/ramp/stair check; --spot-loop: again and again (to watch it)
		if arg.begins_with("--spot="):
			_only_spot = clampi(arg.trim_prefix("--spot=").to_int(), 0, SPOTS.size() - 1)
			_spot = _only_spot
	_spot_loop = "--spot-loop" in SESSION.user_args()
	_spot_down = "--spot-down" in SESSION.user_args()
	_step_log = "--log-steps" in SESSION.user_args()
	for arg: String in SESSION.user_args():
		if arg.begins_with("--ramp-index="):
			_ramp_index_given = true
			_ramp_index = clampi(arg.trim_prefix("--ramp-index=").to_int(), 0, RAMP_ANGLES.size() - 1)
	_idle_checking = "--foot-ik-v2-idle-check" in SESSION.user_args()
	_ramp_checking = _idle_checking or "--foot-ik-v2-ramp-check" in SESSION.user_args()
	if _idle_checking:
		_replay = IDLE_REPLAY_HOP if "--hop-ramp2" in SESSION.user_args() else IDLE_REPLAY
		_start = Vector3(IDLE_START_X_OFFSET, IDLE_START_Z, IDLE_YAW_DEG)
		_float_limit = IDLE_FLOAT_LIMIT
		_from_floor = IDLE_FROM_FLOOR
		if "--start-on-ramp" in SESSION.user_args():
			# A steep ramp cannot be jumped onto from the floor: start on it (x -5.6, z -0.134).
			_from_floor = false
			_start = Vector3(2.4, IDLE_START_Z, IDLE_YAW_DEG)
		for arg: String in SESSION.user_args():
			if arg.begins_with("--start-yaw="): # face another way at the start (across or up the ramp)
				_start.z = arg.trim_prefix("--start-yaw=").to_float()
		if "--uphill" in SESSION.user_args():
			# Facing UP the slope: the rear foot's floor is far below the flat-ground stance.
			_from_floor = false
			_start = Vector3(2.4, IDLE_START_Z, -7.9)
			_replay = [{"name": "idle_uphill", "input": Vector2.ZERO, "frames": 450, "grade": true}]
		if "--jump-turn" in SESSION.user_args():
			_replay = JUMP_TURN_REPLAY
			_from_floor = true
			_start = Vector3(IDLE_START_X_OFFSET, 6.0, 0.0)
		if "--sprint-slope" in SESSION.user_args():
			_replay = SPRINT_SLOPE_REPLAY
			_from_floor = false
			if not _ramp_index_given:
				_ramp_index = 1
			_start = Vector3(2.4, 1.8, 0.0)
		if "--crouch-ramp" in SESSION.user_args():
			_replay = CROUCH_REPLAY
			_from_floor = "--on-floor" in SESSION.user_args()
			if not _ramp_index_given:
				_ramp_index = 2
			_start = Vector3(IDLE_START_X_OFFSET if _from_floor else 2.4, 0.4, 0.0)
		if "--turn-ramp" in SESSION.user_args():
			_replay = TURN_FAST_REPLAY if "--turn-fast" in SESSION.user_args() else (TURN_CROUCH_REPLAY if "--turn-crouch" in SESSION.user_args() else TURN_RAMP_REPLAY)
			_from_floor = "--on-floor" in SESSION.user_args()
			if not _ramp_index_given:
				_ramp_index = 1
			_start = Vector3(4.0 if _from_floor else 0.0, 0.4, 0.0) # (the middle of the ramp, or of the floor between two ramps: the pin wants flat ground all round)
		if "--turn-clips" in SESSION.user_args():
			_replay = TURN_CLIPS_REPLAY
			_from_floor = not _ramp_index_given
			_start = Vector3(IDLE_START_X_OFFSET if _from_floor else 2.4, 0.4, 0.0)
		if "--turn-after-stop" in SESSION.user_args():
			_replay = TURN_AFTER_STOP_REPLAY
			_from_floor = true
			_ramp_index = 1
			_start = Vector3(4.0, 3.0, 0.0)
		if "--look-sides" in SESSION.user_args():
			for look_arg: String in SESSION.user_args():
				if look_arg.begins_with("--look-limit="): # the strafe checks of the suite: the measured worst, so it cannot get worse (the target stays LOOK_PLANTED_FAIL)
					_look_limit = look_arg.trim_prefix("--look-limit=").to_float()
			_replay = LOOK_SIDES_REPLAY
			var diagonal := -0.7071 if "--look-diag" in SESSION.user_args() else (0.7071 if "--look-diag-back" in SESSION.user_args() else 0.0)
			if diagonal != 0.0: # the same replay with every sideways step walked as a diagonal (forward or backward component)
				var diag_replay: Array = []
				for look_step: Dictionary in LOOK_SIDES_REPLAY:
					var diag_step: Dictionary = look_step.duplicate()
					var step_input: Vector2 = look_step["input"]
					if step_input.x != 0.0:
						diag_step["input"] = Vector2(signf(step_input.x) * 0.7071, diagonal)
					diag_replay.append(diag_step)
				_replay = diag_replay
			_look_sides = true
			_float_limit = INF # (the planted-foot hang below is this test's criterion; the generic toe-float limit would judge the same frames twice)
			_from_floor = "--on-floor" in SESSION.user_args()
			_start = Vector3(IDLE_START_X_OFFSET if _from_floor else 2.4, 0.9, 90.0)
		if "--jump45" in SESSION.user_args():
			if not _ramp_index_given:
				_ramp_index = 2 # 45 degrees unless a ramp was asked for
			_from_floor = false
			_start = Vector3(2.4, IDLE_START_Z, 95.1)
			_replay = JUMP_REPLAY
		if "--stairs" in SESSION.user_args():
			# idle on the 0.10 m stairs, shoe tip against the next riser (heel used to float)
			_stairs_start = true
			_replay = [{"name": "idle_stairs", "input": Vector2.ZERO, "frames": 300, "grade": true}]
		if "--jump-stairs" in SESSION.user_args():
			# jump forward from step 3 of the 0.10 m stairs and land higher up (live log: the pose re-adjusted slowly after such a landing); the standing pose after it is graded
			_stairs_start = true
			_replay = [
				{"name": "idle_settle", "input": Vector2.ZERO, "frames": 30, "grade": false},
				{"name": "jump", "input": Vector2(0.0, -1.0), "frames": 60, "jump": true, "grade": false},
				{"name": "idle_after", "input": Vector2.ZERO, "frames": 240, "grade": true},
			]
		for arg: String in SESSION.user_args():
			if arg.begins_with("--stairs-walk="):
				# one continuous walk up a staircase (0 = 0.10 m, 1 = 0.20 m, 2 = 0.35 m)
				_stairs_walk_lane = 4 + arg.trim_prefix("--stairs-walk=").to_int()
				_replay = STAIRS_WALK.replay(arg.get_slice(":", 1), arg.get_slice(":", 2).to_float())
			if arg.begins_with("--walk-frames=") and _stairs_walk_lane >= 0: # longer walk (for a video)
				_replay[_replay.size() - 1]["frames"] = arg.trim_prefix("--walk-frames=").to_int()
			if arg.begins_with("--walk-speed="): # walk at X m/s, clip at normal playback
				player.stair_walk_speed_scale = 1.0
				player.walk_speed = arg.trim_prefix("--walk-speed=").to_float()
			if arg.begins_with("--stairs-turn="): # yaw sweep in place: `=dz` m along the treads, `:x`
				_stairs_start = true
				var at := arg.trim_prefix("--stairs-turn=").split(":")
				_stairs_z += at[0].to_float()
				_stairs_x = at[1].to_float() if at.size() > 1 else _stairs_x
				var yaw: float = at[2].to_float() if at.size() > 2 else TURN_CHECK.START_YAW_DEG
				_foot_step_limit = TURN_CHECK.FOOT_STEP_LIMIT
				var mode: String = at[3] if at.size() > 3 else "" # :quick = fuzz, :hold = stand
				_fuzz = mode == "quick"
				_replay = TURN_CHECK.replay(yaw, mode)
		if "--stairs-edge" in SESSION.user_args():
			# stairs' right edge, one foot on step 3, the other off the side over the floor 0.38 m down
			_stairs_start = true
			_stairs_x = 1.42
			_float_limit = STAIRS_EDGE_FLOAT_LIMIT
			_replay = [{"name": "idle_edge", "input": Vector2.ZERO, "frames": 300, "grade": true}]
	else:
		_replay = RAMP_REPLAY
		_start = Vector3(REPLAY_START_X_OFFSET, REPLAY_START_Z, REPLAY_YAW_DEG)
	# Bisect switch: `--disable-modifier=<NodeName>` turns one existing skeleton modifier off.
	for child: Node in player.skeleton.get_children():
		if child is SkeletonModifier3D:
			print("[modifier] %s %s active=%s" % [child.name, child.get_class(), child.active])
			if ("--disable-modifier=%s" % child.name) in SESSION.user_args():
				child.active = false
	_v2 = FootIKV2InstallNative.install(player.body, player.skeleton)
	add_child(JOINT_FLASH.new().setup(_v2, player.skeleton)) # red flash on a joint snap
	for arg: String in SESSION.user_args(): # (`--joint-log`: every joint of the final pose watched for a snap, `--joint-log=trace` also writes user://skeleton_joints.jsonl: tests/manual/animation/skeleton_joint_recorder.gd)
		if arg == "--joint-log" or arg == "--joint-log=trace":
			add_child(preload("res://tests/manual/animation/skeleton_joint_recorder.gd").new().setup(player.skeleton, "foot_ik_v2_lab", arg == "--joint-log=trace", player.body.anim_player))
	_v2.enabled = not ("--foot-ik-v2-off" in SESSION.user_args())
	if "--foot-lock" in SESSION.user_args():
		_v2.foot_lock = true
	if "--foot-ik-v2-no-pelvis-drop" in SESSION.user_args():
		_v2.max_pelvis_drop = 0.0
	if "--foot-ik-v2-jump-not-moving" in SESSION.user_args():
		_v2.jump_counts_as_moving = false
	if "--foot-ik-v2-no-reach-when-still" in SESSION.user_args():
		_v2.reach_when_still = false
	if "--foot-ik-v2-no-support-snap" in SESSION.user_args():
		_v2.support_snap = false
	if "--foot-ik-v2-no-body-smooth" in SESSION.user_args():
		_v2.body_smooth = false
	if "--foot-ik-v2-no-ground-filter" in SESSION.user_args():
		_v2.ground_filter = false
	if "--foot-ik-v2-no-plant-fade" in SESSION.user_args():
		_v2.plant_fade = false
	if "--foot-ik-v2-no-reach-when-moving" in SESSION.user_args():
		_v2.reach_when_moving = false
	if "--foot-ik-v2-perf" in SESSION.user_args():
		FootIKV2Debug.set_enabled(true)
	add_child(PERF_PROBE.new()) # no-op unless FOOT_IK_V2_PERF_LOG=1 or --foot-ik-v2-perf
	_mode = "ramp_check" if _ramp_checking else ("forward_check" if _checking else "live")
	_run_id = "%s_%d" % [Time.get_datetime_string_from_system(false, true).replace(" ", "T"),
			Time.get_ticks_msec()]
	# a headless run must never overwrite a real live session's trace
	var live := _mode == "live" and DisplayServer.get_name() != "headless"
	_trace = TRACE_WRITER.new(TRACE_PATH if live else CHECK_TRACE_PATH, TRACE_MAX_LINES)
	player.floor_max_angle = deg_to_rad(60.0) # 45 deg sits on the steepest test ramp
	for body_arg: String in SESSION.user_args(): # --body-scale=1.15: a taller (or 0.85: a shorter) character, to see the IK on other leg lengths
		if body_arg.begins_with("--body-scale="):
			player.body.scale = Vector3.ONE * body_arg.trim_prefix("--body-scale=").to_float()
	if _ramp_checking:
		_place_on_ramp()
		return
	if _checking:
		_move_to_spot(_spot)
		if DisplayServer.get_name() != "headless":
			_build_toe_spheres() # watched in a window: a green/red sphere on each heel and toe tip (green = touching the surface)
		return
	_stun_course.player = player
	var any_check := false
	for arg: String in SESSION.user_args():
		any_check = any_check or arg.contains("check")
	if not any_check: # (the checks run every station whatever the character does)
		for station: Node in _ragdoll_stations:
			station.watch = player # (the stations only start a fall or a hit while the character is near)
		_lab_player = player
		_update_station_activity()
	SPAWN.place(player)
	_build_toe_spheres()
	_start_third_person.call_deferred()
	var layer := CanvasLayer.new()
	add_child(layer)
	_label = Label.new()
	_label.position = Vector2(16, 12)
	layer.add_child(_label)
	_update_label()


func _process(_delta: float) -> void:
	if _finished:
		return
	_capture()
	_update_toe_spheres()
	_update_side_cam()


## --cam-side (for recordings that someone, or a video model, must judge): a camera at the character's side, close and a little above, that follows its position but does not
## turn with it (the side is taken from the way it faces at the first frame), so the feet and the surface under them are seen. Switches the lab's own cameras off.
var _side_cam: Camera3D
var _side_cam_offset := Vector3.ZERO
var _side_cam_y := 0.0


var _follow_pos := Vector3.INF


func _update_side_cam() -> void:
	var args := SESSION.user_args()
	var edge_cam: bool = "--cam-edge" in args or "--cam-edge-flip" in args # (an edge: seen from in front and above, on the side of the drop, so both feet and the drop are in view)
	var feet_cam: bool = "--cam-feet" in args or "--cam-feet-flip" in args # (the feet: close and low at the side, aimed at the feet; its height follows the floor smoothly, so a stair's rise is seen but the body's own bounce is not cancelled)
	if not ("--cam-side" in args or "--cam-side-flip" in args or edge_cam or feet_cam) or player == null or not is_instance_valid(player):
		return
	if feet_cam and _toe_spheres.is_empty() and _v2 != null:
		_build_toe_spheres() # tip, heel and the two sole edges of each foot, green = on the surface, red = off it (the recording shows them)
	if _side_cam == null:
		_side_cam = Camera3D.new()
		_side_cam.fov = 40.0 if feet_cam else (50.0 if edge_cam else 45.0)
		add_child(_side_cam)
		_side_cam_y = player.global_position.y
		var basis_x := player.global_transform.basis.x.normalized()
		if feet_cam:
			_side_cam_offset = basis_x * (-1.0 if "--cam-feet-flip" in args else 1.0)
		elif edge_cam:
			_side_cam_offset = basis_x * (-2.4 if "--cam-edge-flip" in args else 2.4) - player.global_transform.basis.z.normalized() * 1.8 + Vector3(0.0, 0.9, 0.0)
		else:
			_side_cam_offset = basis_x * (-3.3 if "--cam-side-flip" in args else 3.3) + Vector3(0.0, 0.8, 0.0)
		_side_cam.make_current()
	var target := player.global_position + Vector3(0.0, 0.35 if edge_cam else 0.8, 0.0)
	var look_at_point := Vector3.INF
	if feet_cam:
		_side_cam_y = lerpf(_side_cam_y, player.global_position.y, 0.08)
		target = Vector3(player.global_position.x, _side_cam_y + 0.15,player.global_position.z)
		if "--ik-tune" in args and IK_TUNE_PANEL.follow > 0: # (the tuning lab's camera toggle: look at one foot, the left or the right)
			var foot_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"LeftFoot" if IK_TUNE_PANEL.follow == 1 else &"RightFoot"))
			if foot_bone >= 0:
				var foot_pos := _pub(foot_bone).origin
				var toe_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"LeftToeBase" if IK_TUNE_PANEL.follow == 1 else &"RightToeBase"))
				var foot_goal := foot_pos # (the middle of the shoe: halfway between the ankle bone and the ball of the foot, at the height of the sole)
				if toe_bone >= 0:
					foot_goal = foot_pos.lerp(_pub(toe_bone).origin, 0.6) - Vector3(0.0, 0.02, 0.0)
				_follow_pos = _follow_pos.lerp(foot_goal, 0.35) if _follow_pos != Vector3.INF else foot_goal
				target = Vector3(_follow_pos.x, target.y, _follow_pos.z) # (the camera stays at the floor-following height, so it never ends up inside a step; it only looks at the shoe)
				look_at_point = _follow_pos
		else:
			_follow_pos = Vector3.INF
	var cam_offset := _side_cam_offset
	if "--ik-tune" in args: # (the tuning lab: drag the mouse to orbit the feet, wheel to zoom)
		cam_offset = (cam_offset * IK_TUNE_PANEL.orbit_zoom).rotated(Vector3.UP, IK_TUNE_PANEL.orbit_yaw)
		cam_offset = cam_offset.rotated(cam_offset.cross(Vector3.UP).normalized(), IK_TUNE_PANEL.orbit_pitch)
	_side_cam.global_position = target + cam_offset
	_side_cam.look_at(target if look_at_point == Vector3.INF else look_at_point, Vector3.UP)
	# What the recording must show for a viewer (or a video model) to check the test is doing what the code says: the clip, the speed, the pelvis height, the slope and the keys held.
	var hips_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
	var hips_h := _pub(hips_bone).origin.y - player.global_position.y if hips_bone >= 0 else 0.0
	var keys := ""
	for action: StringName in [&"sprint", &"jump", &"crouch"]:
		if InputMap.has_action(action) and Input.is_action_pressed(action):
			keys += " " + String(action).to_upper()
	var local_v := player.global_transform.basis.inverse() * player.velocity
	var overlay := ""
	if feet_cam and _v2 != null:
		var root_dy := player.global_position.y - _overlay_prev_y
		_overlay_prev_y = player.global_position.y
		overlay = "\nroot dy %+.1f cm/frame | climbing %s | hover %.3f m | cam snap %.3f m" % [
				root_dy * 100.0, "YES" if player._stair_controller.is_climbing() else "no",
				float(player.get("_stair_hover_offset_y")), player._stair_controller.camera_snap_y]
		for side: StringName in SIDES:
			overlay += "\n" + _foot_overlay_line(side)
	SESSION.detail = "f%d clip %s | speed %.1f (fwd %+.1f side %+.1f) m/s | hips %.2f m | floor %.0f deg | keys:%s" % [
			Engine.get_physics_frames(), String(player.body.anim_player.current_animation).get_file(), Vector2(player.velocity.x, player.velocity.z).length(),
			-local_v.z, local_v.x, hips_h,
			rad_to_deg(player.get_floor_normal().angle_to(Vector3.UP)) if player.is_on_floor() else -1.0, keys if keys != "" else " -"] + overlay


const IK_TUNE_PANEL := preload("res://tests/manual/foot_ik_v2/ik_tune_panel.gd")
var _overlay_prev_y := 0.0


## One foot's numbers for the recording's overlay (--cam-feet): how far the sole, the toe tip and the heel are from the surface (CLIP below -1 cm, FLOAT above 3 cm on a planted foot),
## the IK's plant weight, toe lift and state, and the leg's angles from the live joints.
func _foot_overlay_line(side: StringName) -> String:
	var leg: Dictionary = _v2._legs.get(side, {})
	if leg.is_empty():
		return String(side)
	var hip := _pub(int(leg["hip"])).origin
	var knee := _pub(int(leg["knee"])).origin
	var foot := _pub(int(leg["foot"])).origin
	var knee_deg := rad_to_deg((hip - knee).angle_to(foot - knee)) # 180 = straight
	var tip := _tip_state(side)
	var tip_c: Variant = tip["clearance"]
	var heel_c: Variant = _heel_clearance(side)
	if tip_c != null:
		tip_c = _rel(side, "tip", float(tip_c)) # (the overlay reads against the flat-standing reference: 0 = resting on the surface)
	if heel_c != null:
		heel_c = _rel(side, "heel", float(heel_c))
	var target: Vector3 = _v2.debug_target.get(side, foot)
	var normal: Vector3 = _v2.debug_ground_normal.get(side, Vector3.UP)
	var sole_c := _pub(int(leg["foot"])).origin.y - _v2.ankle_height - (target - normal * _v2.ankle_height).y
	var plant: float = _v2.debug_plant_weight.get(side, 1.0)
	var edges := _edge_points(side)
	var edge_a := _edge_clearance(edges[0])
	var edge_b := _edge_clearance(edges[1])
	if not is_nan(edge_a):
		edge_a = _rel(side, "edge0", edge_a)
	if not is_nan(edge_b):
		edge_b = _rel(side, "edge1", edge_b)
	var low := minf(float(tip_c) if tip_c != null else 9.0, float(heel_c) if heel_c != null else 9.0)
	var mesh_c := _mesh_clearance(side) # (the lowest real shoe vertex over the surface under it: the markers above sit on the sole's plane line, the rounded toe of a toe-down foot goes below it)
	if not is_nan(mesh_c):
		low = minf(low, mesh_c)
	for edge_c: float in [edge_a, edge_b]:
		if not is_nan(edge_c):
			low = minf(low, edge_c)
	# CLIP: a marker more than 1 cm into the surface. FLOAT: every marker that has a surface under it is more than 3 cm above it and the IK still counts the foot as down
	# (plant weight 0.5 or more). AIR: the same with the foot let go (a swing, legitimately off the ground).
	var tag := "CLIP" if low < -0.01 else ("ok" if low >= 9.0 or low <= 0.03 else ("FLOAT" if plant >= 0.5 else "AIR"))
	return "%s %-5s tip %s heel %s sides %s %s sole %+.3f ray %.3f | plant %.2f toe_lift %.3f | knee %.0f deg | foot above root %+.3f | %s" % [
			("L(blue)" if side == &"left" else "R(orange)"), tag,
			("%+.3f" % float(tip_c)) if tip_c != null else "  --  ", ("%+.3f" % float(heel_c)) if heel_c != null else "  --  ",
			"%+.3f" % edge_a if not is_nan(edge_a) else " -- ", "%+.3f" % edge_b if not is_nan(edge_b) else " -- ", sole_c, float((_mid_ray.get(side, {"distance": 0.3}) as Dictionary)["distance"]),
			plant, float(_v2.debug_toe_lift.get(side, 0.0)), knee_deg, foot.y - _overlay_prev_y, String(_v2.debug_state.get(side, ""))] + (" | mesh %+.3f" % mesh_c if not is_nan(mesh_c) else "")


## Sphere on each toe tip (v1's definition: toe bone + TOE_TIP_MARGIN forward). Interactive only.
func _build_toe_spheres() -> void:
	var mesh := SphereMesh.new()
	mesh.radius = 0.0075
	mesh.height = 0.015
	_tip_material_touch = _tip_material(Color(0.0, 0.9, 0.2))
	_tip_material_air = _tip_material(Color(1.0, 0.0, 0.0))
	for side: StringName in SIDES:
		var sphere := MeshInstance3D.new()
		sphere.mesh = mesh
		sphere.top_level = true
		add_child(sphere)
		_toe_spheres[side] = sphere
		var heel := MeshInstance3D.new()
		heel.mesh = mesh
		heel.top_level = true
		add_child(heel)
		_heel_spheres[side] = heel
		var edges: Array[MeshInstance3D] = []
		for _edge in 2: # the two sides of the sole at the ball of the foot, on the shoe mesh's edge
			var edge := MeshInstance3D.new()
			edge.mesh = mesh
			edge.top_level = true
			add_child(edge)
			edges.append(edge)
		_edge_spheres[side] = edges
	_sole_lines = ImmediateMesh.new() # heel-to-tip line per foot (procedural_walk_lab's technique)
	_sole_line_material = _tip_material(Color(1.0, 1.0, 1.0))
	_side_material[&"left"] = _tip_material(Color(0.15, 0.55, 1.0))
	_side_material[&"right"] = _tip_material(Color(1.0, 0.6, 0.05))
	var tag_mesh := SphereMesh.new()
	tag_mesh.radius = 0.03
	tag_mesh.height = 0.06
	for side: StringName in SIDES:
		var tag := MeshInstance3D.new()
		tag.mesh = tag_mesh
		tag.top_level = true
		tag.material_override = _side_material[side]
		add_child(tag)
		_side_tags[side] = tag
	var lines := MeshInstance3D.new()
	lines.mesh = _sole_lines
	add_child(lines)


## Start in third person (this scene is about watching the feet) via the V-key action.
func _start_third_person() -> void:
	if player._debug_cam_active: # the player starts in third person now: the key below TOGGLES, it put the lab back into the first-person view
		return
	for pressed: bool in [true, false]:
		var press := InputEventAction.new()
		press.action = &"debug_camera"
		press.pressed = pressed
		Input.parse_input_event(press)


func _tip_material(color: Color) -> StandardMaterial3D:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = color
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.no_depth_test = true
	return mat


## What a marker reads when its foot stands flat on the floor (captured once per foot, while the real shoe bottom is within 3 mm of the surface under it): the contact reference.
func _capture_marker_base(side: StringName) -> void:
	if _marker_base.has(side) or float(_v2.debug_plant_weight.get(side, 1.0)) < 0.99 or player.velocity.length() > 0.25:
		return
	var low := _sole_lowest_point(side)
	if is_nan(low.y):
		return
	var under := _surface_above(low + Vector3.UP * 0.02)
	if is_nan(under) or absf(low.y - under) > 0.003:
		return
	var tip_point := _tip_point(side)
	var tip_surface := _surface_above(tip_point)
	var heel_c: Variant = _heel_clearance(side)
	var edges := _edge_points(side)
	var e0 := _edge_clearance(edges[0])
	var e1 := _edge_clearance(edges[1])
	if is_nan(tip_surface) or heel_c == null or is_nan(e0) or is_nan(e1):
		return
	_marker_base[side] = {"tip": tip_point.y - tip_surface, "heel": float(heel_c), "edge0": e0, "edge1": e1}


## A marker's clearance with its standing-flat reference taken off (0 = resting on the surface).
func _rel(side: StringName, key: String, raw: float) -> float:
	var base: Dictionary = _marker_base.get(side, {})
	return raw - float(base.get(key, 0.0))


func _update_toe_spheres() -> void:
	if _v2 == null:
		return
	for side: StringName in _toe_spheres:
		if not _v2._legs.has(side):
			continue
		_capture_marker_base(side)
		var sphere: MeshInstance3D = _toe_spheres[side]
		var tip := _tip_point(side)
		sphere.global_position = tip
		# Green = the tip touches the real surface under it, red = floating above or sunk below it.
		var surface := _surface_above(tip)
		var touching := (not is_nan(surface) and (_overhangs(side, surface)
				or (_rel(side, "tip", tip.y - surface) >= -TOUCH_BELOW and _rel(side, "tip", tip.y - surface) <= TOUCH_ABOVE)))
		var material := _tip_material_touch if touching else _tip_material_air
		sphere.material_override = material
		# Same rule for the heel sphere on the back of the shoe.
		var heel: MeshInstance3D = _heel_spheres[side]
		var heel_point := _heel_point(side)
		heel.global_position = heel_point
		var heel_clearance: Variant = _heel_clearance(side)
		var heel_touching: bool = (heel_clearance == null
				or (_rel(side, "heel", float(heel_clearance)) >= -TOUCH_BELOW and _rel(side, "heel", float(heel_clearance)) <= TOUCH_ABOVE))
		heel.material_override = _tip_material_touch if heel_touching else _tip_material_air
		var edge_points := _edge_points(side)
		for i in 2:
			var edge_sphere: MeshInstance3D = _edge_spheres[side][i]
			edge_sphere.global_position = edge_points[i]
			var edge_clearance := _edge_clearance(edge_points[i])
			if not is_nan(edge_clearance):
				edge_clearance = _rel(side, "edge%d" % i, edge_clearance)
			edge_sphere.material_override = _tip_material_touch if (is_nan(edge_clearance) or (edge_clearance >= -TOUCH_BELOW and edge_clearance <= TOUCH_ABOVE)) else _tip_material_air
	if _step_log and Engine.get_physics_frames() % 6 == 0:
		var parts := PackedStringArray()
		for side: StringName in _toe_spheres:
			var tip_c := _tip_point(side)
			var tip_surface := _surface_above(tip_c)
			var heel_c: Variant = _heel_clearance(side)
			var align: Dictionary = _v2.debug_align.get(side, {})
			parts.append("%s st=%s/%s res=%.3f tip=%s heel=%s sole_off=%.0f/%s pw=%.2f" % [side, str(_v2.debug_state.get(side, "")), str(_v2.debug_skip_reason.get(side, "")), float(_v2.debug_solve.get(side, {}).get("residual", -1.0)), "%+.3f" % (tip_c.y - tip_surface) if not is_nan(tip_surface) else "n/a", "%+.3f" % float(heel_c) if heel_c != null else "n/a",
					float(align.get("after_deg", -1.0)), str(align.get("reason", "")), float(_v2.debug_plant_weight.get(side, 1.0))])
		var hips_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
		var hips_y: float = (player.skeleton.global_transform * player.skeleton.get_bone_global_pose(hips_bone).origin).y - player.global_position.y
		print("CONTACT t=%.2f clip=%s hips_above_root=%.2f root_y=%.2f pd=%.3f lag=%.3f %s" % [float(Engine.get_physics_frames()) / float(Engine.physics_ticks_per_second), player.body.anim_player.current_animation.trim_prefix("moves/"), hips_y, player.global_position.y, float(_v2.get("debug_pelvis_drop")), float(_v2.get("debug_body_lag")), " | ".join(parts)])
	_update_sole_lines()


var _edge_spheres := {}


## The sole's two side edges around the ball of the foot (between 35% and 85% of the heel-to-tip length): the sole-level mesh vertices farthest to each side, in world space.
## The lowest real shoe vertex over the surface under it (NAN without a sole; negative = in the surface). The sole's vertices at rest (within 10 cm of the sole, the toe cap included), the part ahead of the
## toe bone carried by the PUBLISHED toe pose and the rest by the published foot pose; about 400 of them (every n-th) are checked.
func _mesh_clearance(side: StringName) -> float:
	var sole: Object = _v2._sole.get(side)
	if sole == null:
		return NAN
	var rest_points: PackedVector3Array = sole.call("points", player.skeleton, false)
	if rest_points.is_empty():
		return NAN
	var foot_bone := int(_v2._legs[side]["foot"])
	var toe_bone := int(_v2._legs[side]["toe"])
	var foot_carry := _pub(foot_bone) * player.skeleton.get_bone_global_rest(foot_bone).affine_inverse()
	var toe_carry := _pub(toe_bone) * player.skeleton.get_bone_global_rest(toe_bone).affine_inverse()
	var toe_rest := player.skeleton.get_bone_global_rest(toe_bone).origin
	var forward := toe_rest - player.skeleton.get_bone_global_rest(foot_bone).origin
	forward.y = 0.0
	forward = forward.normalized()
	var stride := maxi(rest_points.size() / 400, 1)
	var lowest := NAN
	for index in range(0, rest_points.size(), stride):
		var point := rest_points[index]
		var carry := toe_carry if (point - toe_rest).dot(forward) > 0.0 else foot_carry
		var world: Vector3 = carry * point
		var surface := _surface_above(world)
		if is_nan(surface):
			continue
		var clearance := world.y - surface
		if clearance < 0.0:
			# Inside the surface under it. A vertex a millimetre past a riser's plane is under the whole TOP of the step above (10-20 cm of vertical depth) but only a millimetre
			# into the riser: the depth is the smaller of the way out upwards and the way out backwards (a ray from behind the vertex to the vertex meets the riser face first).
			var behind := world - forward * 0.15
			var query := PhysicsRayQueryParameters3D.create(behind, world, _v2.ground_mask)
			query.exclude = [(player as CollisionObject3D).get_rid()]
			var hit := get_world_3d().direct_space_state.intersect_ray(query)
			if not hit.is_empty():
				clearance = maxf(clearance, -(0.15 - behind.distance_to(hit["position"] as Vector3)))
		if is_nan(lowest) or clearance < lowest:
			lowest = clearance
	return lowest


func _edge_points(side: StringName) -> Array[Vector3]:
	var fallback: Array[Vector3] = [_tip_point(side), _tip_point(side)]
	var sole: Object = _v2._sole.get(side)
	if sole == null:
		return fallback
	# (the sole's vertices at rest, within 1.2 cm of the lowest, carried by the PUBLISHED foot pose: the same pose the tip and heel spheres use)
	var rest_points: PackedVector3Array = sole.call("points", player.skeleton, false)
	var foot_bone := int(_v2._legs[side]["foot"])
	var carry := _pub(foot_bone) * player.skeleton.get_bone_global_rest(foot_bone).affine_inverse()
	var rest_low := INF
	for point: Vector3 in rest_points:
		rest_low = minf(rest_low, point.y)
	var level := PackedVector3Array()
	for point: Vector3 in rest_points:
		if point.y <= rest_low + 0.012:
			level.append(carry * point)
	var heel := _heel_point(side)
	var tip := _tip_point(side)
	var forward := tip - heel
	forward.y = 0.0
	var length := forward.length()
	if level.is_empty() or length < 0.05:
		return fallback
	forward /= length
	var lateral := Vector3.UP.cross(forward)
	var best_left := fallback[0]
	var best_right := fallback[1]
	var most_left := INF
	var most_right := -INF
	for point: Vector3 in level:
		var along := (point - heel).dot(forward) / length
		if along < 0.35 or along > 0.85:
			continue
		var across := (point - heel).dot(lateral)
		if across < most_left:
			most_left = across
			best_left = point
		if across > most_right:
			most_right = across
			best_right = point
	var result: Array[Vector3] = [best_left, best_right]
	return result


## A side-edge point's height above the real surface under it (NAN when there is none).
func _edge_clearance(point: Vector3) -> float:
	var surface := _surface_above(point)
	return NAN if is_nan(surface) else point.y - surface


## One straight line per foot, heel sphere to tip sphere (a bend between them is a mismatch).
func _update_sole_lines() -> void:
	if _sole_lines == null:
		return
	_sole_lines.clear_surfaces()
	for side: StringName in _toe_spheres:
		var material: StandardMaterial3D = _side_material.get(side, _sole_line_material)
		_sole_lines.surface_begin(Mesh.PRIMITIVE_LINES, material)
		var heel_pos: Vector3 = _heel_spheres[side].global_position
		var tip_pos: Vector3 = _toe_spheres[side].global_position
		_sole_lines.surface_add_vertex(heel_pos)
		_sole_lines.surface_add_vertex(tip_pos)
		# The ray from the middle of the sole, perpendicular to it (the sole's own normal, pointing down), to the first surface it meets (30 cm at most).
		var ray := _mid_sole_ray(side, heel_pos, tip_pos)
		_mid_ray[side] = ray
		_sole_lines.surface_end()
		_draw_thick_ray(side, ray)
		var tag: MeshInstance3D = _side_tags.get(side)
		if tag != null:
			tag.global_position = heel_pos.lerp(tip_pos, 0.5) + Vector3.UP * 0.22


## The mid-sole ray as a 2 cm thick bar in the foot's colour; hidden when the sole is pressed on the surface (under 5 mm), so a visible bar means the foot is off it.
func _draw_thick_ray(side: StringName, ray: Dictionary) -> void:
	var bar: MeshInstance3D = _ray_bars.get(side)
	if bar == null:
		var mesh := CylinderMesh.new()
		mesh.top_radius = 0.01
		mesh.bottom_radius = 0.01
		mesh.height = 1.0
		mesh.radial_segments = 8
		bar = MeshInstance3D.new()
		bar.mesh = mesh
		bar.top_level = true
		bar.material_override = _side_material[side]
		add_child(bar)
		_ray_bars[side] = bar
	var origin: Vector3 = ray["origin"]
	var end: Vector3 = ray["end"]
	var length := origin.distance_to(end)
	if length < 0.005:
		bar.visible = false
		return
	bar.visible = true
	var up_axis := (end - origin).normalized()
	var helper := Vector3.RIGHT if absf(up_axis.dot(Vector3.RIGHT)) < 0.9 else Vector3.FORWARD
	var x_axis := helper.cross(up_axis).normalized()
	var z_axis := x_axis.cross(up_axis).normalized()
	bar.global_transform = Transform3D(Basis(x_axis, up_axis * length, z_axis), origin.lerp(end, 0.5))


## Ray from the middle of the sole along the sole's normal (down), as {origin, end, distance, hit}.
func _mid_sole_ray(side: StringName, heel_pos: Vector3, tip_pos: Vector3) -> Dictionary:
	var origin := heel_pos.lerp(tip_pos, 0.5)
	var edges := _edge_points(side)
	var along := (tip_pos - heel_pos).normalized()
	var across := (edges[1] - edges[0])
	var normal := along.cross(across)
	if normal.length_squared() < 0.000001:
		normal = Vector3.UP
	normal = normal.normalized()
	if normal.y < 0.0:
		normal = -normal # up out of the sole...
	var low := _sole_lowest_point(side)
	if not is_nan(low.y):
		var drop: float = maxf(0.0, origin.y - low.y) # (the markers sit above the shoe's bottom: the ray starts on the plane of the real sole)
		origin.y -= drop
	var direction := -normal # ...so the ray points down through the sole
	var end := origin + direction * 0.30
	var distance := 0.30
	var hit := false
	var space := get_world_3d().direct_space_state
	if space != null and _v2 != null:
		var query := PhysicsRayQueryParameters3D.create(origin + normal * 0.01, end, _v2.ground_mask)
		query.exclude = [(player as CollisionObject3D).get_rid()]
		var result := space.intersect_ray(query)
		if not result.is_empty():
			end = result["position"]
			distance = origin.distance_to(end)
			hit = true
	return {"origin": origin, "end": end, "distance": distance, "hit": hit}


## The mesh-measured rearmost sole point, raised so a flat foot has heel and tip spheres level.
func _heel_point(side: StringName) -> Vector3:
	var leg: Dictionary = _v2._legs[side]
	return _pub(int(leg["foot"])) * (leg["heel_local"] as Vector3) + Vector3.UP * 0.015


## Heel height above the real surface under it (null when there is none).
func _heel_clearance(side: StringName) -> Variant:
	var heel := _heel_point(side)
	var surface := _surface_above(heel)
	if is_nan(surface):
		return null
	if _overhangs(side, surface):
		return null # a heel hanging over an edge is an overhang, not a float
	return heel.y - surface


## Worst clearance along the WHOLE sole line (heel -> tip, 9 samples), ignoring samples over a
## lower surface. The heel and tip probes alone miss a tread edge cutting the middle of the shoe.
func _sole_line_min(side: StringName) -> Variant:
	if not _v2._legs.has(side):
		return null
	var heel := _heel_point(side)
	var tip := _tip_point(side)
	var worst: Variant = null
	for i in range(9):
		var p := heel.lerp(tip, float(i) / 8.0)
		var surface := _surface_above(p)
		if is_nan(surface) or _overhangs(side, surface):
			continue
		var c := p.y - surface
		if worst == null or c < float(worst):
			worst = c
	return worst


## The lowest vertex of the posed shoe mesh in world space (the true bottom of the shoe, whatever the markers say).
func _sole_lowest_y(side: StringName) -> float:
	return _sole_lowest_point(side).y


## The lowest vertex of the posed shoe mesh, world space (NAN vector when there is no sole).
func _sole_lowest_point(side: StringName) -> Vector3:
	var sole: Object = _v2._sole.get(side) if _v2 != null else null
	if sole == null:
		return Vector3(NAN, NAN, NAN)
	# the rest vertices carried by the PUBLISHED foot pose (as _edge_points does), the lowest in world space
	var rest_points: PackedVector3Array = sole.call("points", player.skeleton, false)
	var foot_bone := int(_v2._legs[side]["foot"])
	var carry := _pub(foot_bone) * player.skeleton.get_bone_global_rest(foot_bone).affine_inverse()
	var to_world := player.skeleton.global_transform
	var lowest := Vector3(0.0, INF, 0.0)
	for point: Vector3 in rest_points:
		var world := to_world * (carry * point)
		if world.y < lowest.y:
			lowest = world
	return lowest


## The lowest vertex of the posed shoe (foot AND toe bone, the live skeleton pose) as [y, height over the surface under it]: how far the real toe cap is into / above what it stands on.
func _sole_lowest_live(side: StringName) -> Array:
	var sole: Object = _v2._sole.get(side) if _v2 != null else null
	if sole == null:
		return [NAN, NAN]
	var live: PackedVector3Array = sole.call("points", player.skeleton, true)
	var to_world := player.skeleton.global_transform
	var lowest := Vector3(0.0, INF, 0.0)
	var clearance := INF
	for point: Vector3 in live:
		var world := to_world * point
		if world.y < lowest.y:
			lowest = world
		var surface := _surface_above(world + Vector3.UP * 0.05)
		if not is_nan(surface):
			clearance = minf(clearance, world.y - surface)
	return [lowest.y, clearance]


## The share of the sole (9 samples heel to tip) that has a surface within 3.5 cm under it: a foot half hanging off a tread edge scores low.
func _sole_supported(side: StringName) -> float:
	if not _v2._legs.has(side):
		return 1.0
	var heel := _heel_point(side)
	var tip := _tip_point(side)
	var held := 0
	for i in range(9):
		var p := heel.lerp(tip, float(i) / 8.0)
		var surface := _surface_above(p)
		if not is_nan(surface) and p.y - surface < 0.035:
			held += 1
	return float(held) / 9.0


## How far the toe tip is inside a WALL (a riser): a horizontal ray from 15 cm behind the tip, 1 cm
## above the sole, to the tip; the distance left after the hit. 0 when nothing is in the way.
## (the vertical probes cannot see a toe pushed into the front of the next step)
func _toe_wall_depth(side: StringName) -> float:
	if not _v2._legs.has(side):
		return 0.0
	var space := get_world_3d().direct_space_state
	if space == null:
		return 0.0
	var tip := _tip_point(side)
	var heel := _heel_point(side)
	var flat := Vector3(tip.x - heel.x, 0.0, tip.z - heel.z)
	if flat.length_squared() < 0.0001:
		return 0.0
	var forward := flat.normalized()
	var start := tip - forward * 0.15 + Vector3.UP * 0.01
	var end := tip + Vector3.UP * 0.01
	var query := PhysicsRayQueryParameters3D.create(start, end, _v2.ground_mask)
	query.exclude = [(player as CollisionObject3D).get_rid()]
	var hit := space.intersect_ray(query)
	return 0.0 if hit.is_empty() else end.distance_to(hit["position"] as Vector3)


## Free distance from the toe tip to the wall ahead (a horizontal ray 1 cm above the sole, 0.30 m long); 9 when nothing is there.
func _toe_gap_ahead(side: StringName) -> float:
	if not _v2._legs.has(side):
		return 9.0
	var space := get_world_3d().direct_space_state
	if space == null:
		return 9.0
	var tip := _tip_point(side)
	var heel := _heel_point(side)
	var flat := Vector3(tip.x - heel.x, 0.0, tip.z - heel.z)
	if flat.length_squared() < 0.0001:
		return 9.0
	var start := tip + Vector3.UP * 0.01
	var query := PhysicsRayQueryParameters3D.create(start, start + flat.normalized() * 0.30, _v2.ground_mask)
	query.exclude = [(player as CollisionObject3D).get_rid()]
	var hit := space.intersect_ray(query)
	return 9.0 if hit.is_empty() else start.distance_to(hit["position"] as Vector3)


## The toe tip in world space: v1's definition (foot_ik_toe_tip_clearance.gd).
func _tip_point(side: StringName) -> Vector3:
	var leg: Dictionary = _v2._legs[side]
	var to_world := player.skeleton.global_transform
	var foot: Transform3D = _pub(int(leg["foot"]))
	var toe: Transform3D = _pub(int(leg["toe"]))
	return toe.origin + (toe.origin - foot.origin).normalized() * TOE_TIP_MARGIN


## A foot meant to be down (ankle near the surface); a swing foot's tip is never graded.
func _foot_is_grounded(side: StringName, surface_under_tip: float) -> bool:
	var leg: Dictionary = _v2._legs[side]
	var foot: Transform3D = _pub(int(leg["foot"]))
	var surface_here := _surface_above(foot.origin)
	if is_nan(surface_here):
		surface_here = surface_under_tip
	var expected_y := surface_here + _v2.ankle_height
	var animated_y: float = _v2.debug_animated_ankle.get(side, Vector2.ZERO).y
	return (absf(foot.origin.y - expected_y) <= 0.05
			or absf(animated_y - expected_y) <= 0.05)


## The tip sphere against the real surface under it: point, clearance, whether meant to be down.
func _tip_state(side: StringName) -> Dictionary:
	var out := {"point": Vector3.ZERO, "surface": null, "clearance": null,
			"grounded": false, "event": ""}
	if not _v2._legs.has(side):
		return out
	var tip := _tip_point(side)
	out["point"] = tip
	var surface := _surface_above(tip)
	if is_nan(surface):
		return out
	out["surface"] = surface
	if _overhangs(side, surface):
		return out # the toe hangs over an edge (ramp end, tread edge): not a float
	out["clearance"] = tip.y - surface
	out["grounded"] = _foot_is_grounded(side, surface)
	if out["grounded"]:
		if tip.y - surface < -TIP_CLIP_TOLERANCE:
			out["event"] = "TIP_CLIP"
		elif tip.y - surface > TIP_FLOAT_TOLERANCE:
			out["event"] = "TIP_FLOAT"
	return out


func _overhangs(side: StringName, point_surface: float) -> bool:
	var leg: Dictionary = _v2._legs[side]
	var foot_surface := _surface_above(_pub(int(leg["foot"])).origin)
	return not is_nan(foot_surface) and point_surface < foot_surface - HEEL_OVERHANG_DROP


## Interactive runs: one line per clip / float episode (when it starts), not one per frame.
func _report_live_tip_event(side: StringName, tip: Dictionary) -> void:
	if _mode != "live":
		return
	var event: String = tip["event"]
	if event != "" and event != _last_tip_event.get(side, ""):
		print("%s frame=%d side=%s clearance=%+.3f surface=%s state=%s skip=%s" % [
				event, Engine.get_physics_frames(), side, float(tip["clearance"]),
				_v2.debug_surface.get(side, ""), _v2.debug_state.get(side, ""),
				_v2.debug_skip_reason.get(side, "")])
	_last_tip_event[side] = event


## Headless checks: grade every walked frame and print the first few events per surface.
func _grade_tip(side: StringName, spot: String) -> void:
	var tip := _tip_state(side)
	# At rest BOTH feet are on the floor: an idle segment grades every foot ("mid-swing" hid a bug).
	var at_rest := _idle_checking and spot.begins_with("idle")
	if tip["clearance"] == null or not (tip["grounded"] or at_rest):
		return
	var clearance: float = tip["clearance"]
	_tip_clip_max = maxf(_tip_clip_max, -clearance)
	_tip_float_max = maxf(_tip_float_max, 0.0 if _pitch_animated(side) else clearance)
	var spot_stats: Array = _tip_by_spot.get(spot, [0.0, 0.0, 0, 0])
	spot_stats[0] = maxf(float(spot_stats[0]), -clearance)
	spot_stats[1] = maxf(float(spot_stats[1]), clearance)
	spot_stats[2] = int(spot_stats[2]) + (1 if clearance < -TIP_CLIP_TOLERANCE else 0)
	spot_stats[3] = int(spot_stats[3]) + (1 if clearance > TIP_FLOAT_TOLERANCE else 0)
	_tip_by_spot[spot] = spot_stats
	var kind: String = tip["event"]
	if kind == "" and at_rest:
		kind = ("TIP_CLIP" if clearance < -TIP_CLIP_TOLERANCE
				else ("TIP_FLOAT" if clearance > TIP_FLOAT_TOLERANCE and not _pitch_animated(side)
						else ""))
	if kind == "TIP_CLIP":
		_tip_clip_events += 1
	elif kind == "TIP_FLOAT" and not _pitch_animated(side):
		_tip_float_events += 1
	if kind == "TIP_FLOAT" and _pitch_animated(side):
		kind = "" # the clip's own heel-strike / rock-back pitch with the heel down: not a float (and not counted above), so not printed either
	if kind != "" and int(_tip_events_printed.get(spot, 0)) < (100000 if _spot_loop else TIP_EVENT_LIMIT):
		_tip_events_printed[spot] = int(_tip_events_printed.get(spot, 0)) + 1
		print("%s frame=%d spot=%s side=%s clearance=%+.3f surface=%s state=%s skip=%s" % [
				kind, Engine.get_physics_frames(), spot, side, clearance,
				_v2.debug_surface.get(side, ""), _v2.debug_state.get(side, ""),
				_v2.debug_skip_reason.get(side, "")])


## (Walking up takes twice the frames of walking down: it is half as fast on a slope.)
## `--look-sides`: how far a foot that is planted (plant weight >= LOOK_PLANTED_MIN) hangs over the surface, toe tip and heel, per segment.
var _lift_max := {} ## segment -> highest the lowest point of a swinging foot got over the ground (info: how far the foot is lifted in a step)


func _grade_lift(side: StringName) -> void:
	if _walk < LOOK_SETTLE or not (float((_v2.debug_plant_weight as Dictionary).get(side, 1.0)) <= 0.3 or bool(_v2.debug_stepping.get(side, false))) or Vector2(player.velocity.x, player.velocity.z).length() < 0.15:
		return
	var tip: Variant = _tip_state(side)["clearance"]
	var heel: Variant = _heel_clearance(side)
	if tip == null or heel == null:
		return
	_lift_max[_segment] = maxf(float(_lift_max.get(_segment, 0.0)), minf(float(tip), float(heel) + 0.01))


func _grade_planted(side: StringName) -> void:
	_grade_lift(side)
	if _walk < LOOK_SETTLE or float((_v2.debug_plant_weight as Dictionary).get(side, 0.0)) < LOOK_PLANTED_MIN:
		return
	var worst := -INF
	var tip: Variant = _tip_state(side)["clearance"]
	if tip != null:
		worst = float(tip)
	var heel: Variant = _heel_clearance(side)
	if heel != null:
		worst = float(heel) + 0.01 if worst == -INF else minf(worst, float(heel) + 0.01) # a planted heel reads ~-1 cm; a foot touches when its toe OR its heel is down
	if worst == -INF:
		return
	var stats: Array = _look_stats.get(_segment, [0.0, 0, 0])
	stats[0] = maxf(float(stats[0]), worst)
	stats[1] = int(stats[1]) + (1 if worst > LOOK_PLANTED_LIMIT else 0)
	stats[2] = int(stats[2]) + 1
	_look_stats[_segment] = stats


## The heel is graded like the toe tip; a planted heel reads ~-1 cm (HEEL_CLIP_TOLERANCE).
func _grade_heel(side: StringName, spot: String) -> void:
	var measured: Variant = _heel_clearance(side)
	if measured == null:
		return
	var at_rest := _idle_checking and spot.begins_with("idle")
	if not (_tip_state(side)["grounded"] or at_rest):
		return
	var clearance: float = measured
	# A foot that is leaving the ground (the plant weight fading) pivots on its toe and the heel rises 10-15 cm: that is the push-off, not a float
	# (traced on the ramp strafe: the toe tip stays 1-2 cm over the ramp, the sole tilts 0 -> 36 degrees over 7 frames).
	var toeing_off: bool = float((_v2.debug_plant_weight as Dictionary).get(side, 1.0)) < HEEL_PUSH_OFF_PLANT
	_tip_clip_max = maxf(_tip_clip_max, -clearance)
	_tip_float_max = maxf(_tip_float_max, 0.0 if (_pitch_animated(side) or toeing_off) else clearance)
	var stats: Array = _tip_by_spot.get(spot, [0.0, 0.0, 0, 0])
	stats[0] = maxf(float(stats[0]), -clearance)
	stats[1] = maxf(float(stats[1]), clearance)
	var kind := ""
	if clearance < -HEEL_CLIP_TOLERANCE:
		kind = "HEEL_CLIP"
		_tip_clip_events += 1
		stats[2] = int(stats[2]) + 1
	elif clearance > TIP_FLOAT_TOLERANCE and not _pitch_animated(side) and not toeing_off:
		kind = "HEEL_FLOAT"
		_tip_float_events += 1
		stats[3] = int(stats[3]) + 1
	_tip_by_spot[spot] = stats
	var key := "heel_" + spot
	if kind != "" and int(_tip_events_printed.get(key, 0)) < (100000 if _spot_loop else TIP_EVENT_LIMIT):
		_tip_events_printed[key] = int(_tip_events_printed.get(key, 0)) + 1
		print("%s frame=%d spot=%s side=%s clearance=%+.3f state=%s skip=%s" % [kind,
				Engine.get_physics_frames(), spot, side, clearance,
				_v2.debug_state.get(side, ""), _v2.debug_skip_reason.get(side, "")])


func _tip_summary() -> String:
	return ("tip_clip_max=%.3f tip_float_max=%.3f tip_clip_frames=%d tip_float_frames=%d "
			+ "pelvis_excess=%.3f drift_excess=%.3f") % [_tip_clip_max, _tip_float_max,
			_tip_clip_events, _tip_float_events, _pelvis_excess, _drift_excess]


## World transform of a bone as published by the modifier at the end of its last pass.
func _pub(bone: int) -> Transform3D:
	if _v2.final_pose.has(bone) and not IK_TUNE_PANEL.replaying: # (a recording of the ik-tune lab is shown: the skeleton holds the recorded pose, the IK's live one is of the last live tick)
		return _v2.final_pose[bone]
	return player.skeleton.global_transform * player.skeleton.get_bone_global_pose(bone)


func _physics_process(_delta: float) -> void:
	if Engine.get_physics_frames() % 10 == 0:
		_update_station_activity()
	if _step_log:
		_log_steps()
	if _finished:
		return
	if _ramp_checking:
		_run_ramp_check()
		return
	if _checking:
		_run_check()
		return


## Prints a STEP line each time a foot lands: the foot (relative to the body) stops moving forward and starts back (a plant), with the time since
## the previous step of either foot, steps per minute that gives, the clip and the ground speed; and a CLIP line whenever the playing clip changes.
func _log_steps() -> void:
	if player == null or player.skeleton == null or player.body.anim_player == null:
		return
	var tick := float(Engine.physics_ticks_per_second)
	var frame := Engine.get_physics_frames()
	var clip := String(player.body.anim_player.current_animation)
	if clip != String(_step_planted.get("clip", "")):
		print("CLIP t=%.2f z=%.2f %s -> %s gs=%.2f" % [float(frame) / tick, player.global_position.z, _step_planted.get("clip", ""), clip,
				Vector2(player.velocity.x, player.velocity.z).length()])
		_step_planted["clip"] = clip
	for side: String in ["Left", "Right"]:
		var bone := player.skeleton.find_bone(player.body.resolve_bone_name(StringName(side + "Foot")))
		if bone < 0:
			continue
		var pos: Vector3 = player.skeleton.global_transform * player.skeleton.get_bone_global_pose(bone).origin
		var forward := -(player.global_transform.affine_inverse() * pos).z
		var last := float(_step_planted.get(side + "_f", forward))
		var top := float(_step_planted.get(side + "_top", forward)) # extreme in the current direction
		var rising := bool(_step_planted.get(side + "_rise", true))
		_step_planted[side + "_f"] = forward
		if rising:
			top = maxf(top, forward)
			if forward < top - 0.04:
				rising = false
				if Vector2(player.velocity.x, player.velocity.z).length() > 0.3:
					var dt := float(frame - _step_last_frame) / tick if _step_last_frame >= 0 else 0.0
					_step_count += 1
					print("STEP #%d %s t=%.2f z=%.2f dt=%.2fs rate=%.0f/min clip=%s gs=%.2f" % [_step_count, side, float(frame) / tick,
							player.global_position.z, dt, 60.0 / dt if dt > 0.0 else 0.0, clip.trim_prefix("moves/"),
							Vector2(player.velocity.x, player.velocity.z).length()])
					_step_last_frame = frame
				top = forward
		else:
			top = minf(top, forward)
			if forward > top + 0.04:
				rising = true
				top = forward
		_step_planted[side + "_top"] = top
		_step_planted[side + "_rise"] = rising
		last = forward


## F6 toggles v2. Not the `debug_camera` action: that is the player's own V camera key.
func _unhandled_key_input(event: InputEvent) -> void:
	var key := event as InputEventKey
	if key != null and key.pressed and not key.echo and key.keycode == KEY_F6 and _label != null:
		_v2.enabled = not _v2.enabled
		_update_label()


func _update_label() -> void:
	_label.text = ("Foot IK v2 (flat / ramps 15-45 / stairs 0.10 / 0.20; the 0.35 m one is not walkable): %s   [F6]\n"
			+ "weight=%.2f  ankle_height=%.3f  max_lift=%.3f") % [
			"ON" if _v2.enabled else "OFF", _v2.weight, _v2.ankle_height, _v2.max_lift]


## One trace frame per physics tick: the modifier's real correction target, landed pose, sole fit.
func _capture() -> void:
	if _trace == null or _v2 == null or _v2._legs.is_empty():
		return
	var frame := {
		"frame": Engine.get_physics_frames(),
		"kind": "foot_ik_v2",
		"run_id": _run_id,
		"mode": _mode,
		"time": Time.get_datetime_string_from_system(false, true),
		"run_seconds": Time.get_ticks_msec() / 1000.0,
		"root": _v3(player.global_position),
		"velocity": _v3(player.velocity),
		"v2_enabled": _v2.enabled,
		"v2_last_frame": _v2.debug_last_frame,
		"v2_passes": _v2.debug_passes,
		"pose_frame": _v2.final_frame,
		"feet": {},
	}
	frame.merge(_motion_fields())
	frame["body"] = _body_fields()
	frame["body"]["node_offset"] = _v3(player.body.position)
	frame["body"]["pelvis_drop"] = _v2.debug_pelvis_drop
	frame["body"]["body_lag"] = _v2.debug_body_lag
	frame["body"]["skeleton_origin"] = _v3(player.skeleton.global_transform.origin)
	frame["body"]["skeleton_scale"] = _v3(player.skeleton.global_transform.basis.get_scale())
	frame["body"]["stair_hover_y"] = float(player.get("_stair_hover_offset_y"))
	frame["body"]["camera_snap_y"] = player._stair_controller.camera_snap_y
	for side: StringName in SIDES:
		var leg: Dictionary = _v2._legs.get(side, {})
		if leg.is_empty():
			continue
		var to_world := player.skeleton.global_transform
		var foot: Transform3D = _pub(int(leg["foot"]))
		var toe: Transform3D = _pub(int(leg["toe"]))
		var sole := (foot.basis * (leg["sole_local"] as Vector3)).normalized()
		var has_target: bool = _v2.debug_target.has(side)
		var target: Vector3 = (_v2.debug_target.get(side, foot.origin) as Vector3)
		var normal: Vector3 = _v2.debug_ground_normal.get(side, Vector3.UP)
		# The target is the ANKLE (ground + normal * ankle_height); the sole point is that far down.
		var sole_point := foot.origin + sole * _v2.ankle_height
		# v2's stored target is the ankle position; pull it back along the normal for the ground.
		var ground_y := (target - normal * _v2.ankle_height).y
		var joints := {}
		for role: String in ["hip", "knee", "foot", "toe"]:
			var bone := int(leg[role])
			if bone < 0:
				continue
			var pose: Transform3D = _pub(bone)
			joints[role] = {
				"position": _v3(pose.origin),
				"rotation_quaternion": _q(pose.basis.get_rotation_quaternion()),
			}
		var tip := _tip_state(side)
		_report_live_tip_event(side, tip)
		frame["feet"][String(side)] = {
			"foot_pos": _v3(foot.origin),
			"toe_pos": _v3(toe.origin),
			"tip": _v3(tip["point"]),
			"tip_surface_y": tip["surface"],
			"tip_clearance": tip["clearance"],
			"tip_event": tip["event"],
			"heel": _v3(_heel_point(side)),
			"heel_clearance": _heel_clearance(side),
			"sole_line_min": _sole_line_min(side),
			"toe_wall": _toe_wall_depth(side),
			"toe_gap": _toe_gap_ahead(side),
			"sole_supported": _sole_supported(side),
			"sole_low_y": _sole_lowest_y(side),
			"sole_low_live": _sole_lowest_live(side),
			"mid_ray": float(_mid_sole_ray(side, _heel_point(side), _tip_point(side))["distance"]),
			"look_lift": _v2.debug_look_lift.get(side, 0.0),			"grounded": tip["grounded"],
			"surface": _v2.debug_surface.get(side, ""),
			"toe_tip_y": toe.origin.y,
			"smoothed_target": _v3(target),
			"target_corrected": has_target,
			"skip_reason": _v2.debug_skip_reason.get(side, ""),
			"gap": _v2.debug_solve.get(side, {}).get("residual", -1.0),
			"sole_clearance": sole_point.y - ground_y,
			"sole_tilt_deg": _v2.debug_align.get(side, {}).get("after_deg", -1.0),
			"ground_normal": _v3(normal),
			"animated_ankle": _v3(_v2.debug_animated_ankle.get(side, foot.origin)),
			"ground": _v3(_v2.debug_ground.get(side, target - normal * _v2.ankle_height)),
			"reach": _solve_fields(side),
			"reach_check": _v2.debug_reach_check.get(side, {}),
			"stance_shift": _v2.debug_stance_shift.get(side, 0.0),
			"plant_weight": _v2.debug_plant_weight.get(side, 1.0),
			"support_shift": _v2.debug_support_shift.get(side, 0.0),
			"toe_lift": _v2.debug_toe_lift.get(side, 0.0),
			"stance_plan": _v2.debug_stance_plan.get(side, []),
			"state": _v2.debug_state.get(side, ""),
			"align": _v2.debug_align.get(side, {}),
			"joints": joints,
			"pose": POSE_DUMP.describe(_v2, player.skeleton, side, -player.global_basis.z),
		}
	_trace.capture(JSON.stringify(frame))


## Animation and heading; travel direction RELATIVE to facing (move_angle_deg 0 fwd, +90 right).
func _motion_fields() -> Dictionary:
	var anim := player.body.anim_player
	var facing := -player.global_basis.z
	var local_velocity := player.global_basis.inverse() * player.velocity
	var horizontal := Vector2(local_velocity.x, -local_velocity.z)
	return {
		"animation": String(anim.current_animation) if anim != null else "",
		"animation_time": anim.current_animation_position if anim != null else 0.0,
		"facing": _v3(facing),
		"facing_yaw_deg": rad_to_deg(atan2(-facing.x, -facing.z)),
		"local_velocity": _v3(local_velocity),
		"move_angle_deg": (rad_to_deg(atan2(horizontal.x, horizontal.y))
				if horizontal.length() > 0.1 else null),
	}


## Pelvis and spine as published: position, rotation, and the pelvis's height above the root.
func _body_fields() -> Dictionary:
	var out := {}
	for role: StringName in BODY_ROLES:
		var bone := player.skeleton.find_bone(player.body.resolve_bone_name(role))
		if bone < 0:
			continue
		var pose := _pub(bone)
		out[String(role).to_lower()] = {"position": _v3(pose.origin),
				"rotation_quaternion": _q(pose.basis.get_rotation_quaternion())}
	var hips_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
	if hips_bone >= 0:
		out["hips_local_pose"] = _v3(player.skeleton.get_bone_pose(hips_bone).origin)
		out["hips_rest"] = _v3(player.skeleton.get_bone_rest(hips_bone).origin)
		out["hips_global_pose_now"] = _v3(player.skeleton.get_bone_global_pose(hips_bone).origin)
		var hips_parent := player.skeleton.get_bone_parent(hips_bone)
		out["hips_parent"] = String(player.skeleton.get_bone_name(hips_parent)) if hips_parent >= 0 else "" # (the parametric human's hips are the root)
	var modifiers := {}
	for child: Node in player.skeleton.get_children():
		if child is SkeletonModifier3D:
			modifiers[String(child.name)] = (child as SkeletonModifier3D).active
	out["modifiers_active"] = modifiers
	if out.has("hips"):
		out["hips_above_root"] = (out["hips"]["position"][1] as float) - player.global_position.y
	return out


## JSON has no Vector3: [x, y, z] arrays, as v1's traces (the solver/reach dict, converted).
func _solve_fields(side: StringName) -> Dictionary:
	var out := {}
	for key: String in _v2.debug_solve.get(side, {}):
		var value: Variant = _v2.debug_solve[side][key]
		out[key] = _v3(value) if value is Vector3 else value
	return out


static func _v3(value: Vector3) -> Array:
	return [value.x, value.y, value.z]


static func _q(value: Quaternion) -> Array:
	return [value.x, value.y, value.z, value.w]


## Flat + ramps (lanes 0-3) run left of the spawn; the staircases (4-6) are just right of it.
func _lane_x(lane: int) -> float:
	if lane >= STAIR_FIRST_LANE:
		return STAIR_LANE_X + float(lane - STAIR_FIRST_LANE) * STAIR_LANE_SPACING
	return -float(lane) * LANE_SPACING


## Ramps climb toward -Z (the character's default forward), so walking forward ascends them.
func _build_terrain() -> void:
	for index in RAMP_ANGLES.size():
		var angle: float = RAMP_ANGLES[index]
		# Wide enough that the cross-slope strafe test stays on the ramp.
		var body := _add_box(Vector3.ZERO, Vector3(6.0, 0.4, RAMP_RUN))
		body.name = "Ramp%d" % int(angle)
		if int(angle) == 45 and "--ramp45-stair-clips" in SESSION.user_args():
			body.collision_layer |= PlayerStairClips.stair_contact_layer() # only with --ramp45-stair-clips: the 45 degree ramp counts as a staircase and the player plays the authored stair clips on it (the game's ramps are not, they play the uphill/downhill slope clips)
		body.rotation = Vector3(deg_to_rad(angle), 0.0, 0.0)
		# Sunk by the lip the 0.4 m thick box would have: the low end's top corner meets the floor, as a real ramp does
		# (before, a 19 cm vertical face stood at the foot of the 15 degree ramp and the character stopped at it).
		body.position = Vector3(_lane_x(1 + index),
				RAMP_RUN * 0.5 * sin(deg_to_rad(angle)) - RAMP_LIP * cos(deg_to_rad(angle)), 0.0)
	for index in STAIR_HEIGHTS.size():
		var step_height: float = STAIR_HEIGHTS[index]
		for step in STAIR_STEPS:
			var top := step_height * float(step + 1)
			var tread := _add_box(Vector3(_lane_x(4 + index), top * 0.5 - 0.1,
					RAMP_RUN * 0.5 - TREAD * float(step)),
					Vector3(3.0, top + 0.2, TREAD))
			tread.name = "Stair%03d_step%d" % [int(step_height * 100.0), step + 1]


func _add_box(box_position: Vector3, size: Vector3, color: Color = Color(0.55, 0.78, 1.0)) -> StaticBody3D:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box_shape := BoxShape3D.new()
	box_shape.size = size
	shape.shape = box_shape
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = size
	mesh.mesh = box_mesh
	var paint := StandardMaterial3D.new() # light blue: the ramps and stairs stand out from the floor
	paint.albedo_color = color
	mesh.material_override = paint
	body.add_child(mesh)
	add_child(body)
	body.position = box_position
	return body


## Stand the character just before the surface's low end, facing up it.
var _stun_course: Node3D
var _slip_prev := {}
var _slip_log := {}
var _slip_ep := {}
var _slip_prev_body := {}


## DBG_SLIP=1: the world speed of a foot the animation holds planted (plant weight 1) along the walking direction; 0 = still, negative = dragged backward.
func _slip_probe(name: String) -> void:
	if not player.skeleton.skeleton_updated.is_connected(_slip_sample.bind(name)):
		player.skeleton.skeleton_updated.connect(_slip_sample.bind(name))


func _slip_sample(name: String) -> void: # (after the modifiers ran: the pose and the skeleton transform of one moment)
	for side: StringName in SIDES:
		var leg: Dictionary = _v2._legs.get(side, {})
		if leg.is_empty():
			continue
		var world: Vector3 = _pub(int(leg["foot"])).origin # (already a world pose)
		var weight := float(_v2.debug_plant_weight.get(side, 1.0))
		var key := name + str(side)
		var body_z := player.global_position.z
		if weight >= 0.999 and _walk > 50:
			if not _slip_ep.has(key):
				_slip_ep[key] = [world.z, body_z, 0]
			(_slip_ep[key] as Array)[2] += 1
			(_slip_ep[key] as Array)[3 - 1] = (_slip_ep[key] as Array)[2]
		elif _slip_ep.has(key):
			var ep: Array = _slip_ep[key]
			if int(ep[2]) >= 15:
				if not _slip_log.has(key):
					_slip_log[key] = []
				(_slip_log[key] as Array).append([-(float(_slip_prev[key]) - float(ep[0])), -(float(_slip_prev_body.get(key, body_z)) - float(ep[1])), int(ep[2])])
			_slip_ep.erase(key)
		_slip_prev_body[key] = body_z
		if side == &"left" and _walk >= 100 and _walk < 190 and OS.get_environment("DBG_SLIP") == "2":
			var g: Vector3 = _v2.debug_ground.get(side, world)
			var aa: Vector3 = _v2.debug_animated_ankle.get(side, Vector3.ZERO)
			var fin: Vector3 = _pub(int(leg["foot"])).origin
			print("DBG_SLIPF ", _walk, " anim_ankle_z=%.3f final_z=%.3f w=%.2f apos=%.2f v=%.3f stepping=%s body=%.3f" % [aa.z, fin.z, weight, player.body.anim_player.current_animation_position, -(world.z - float(_slip_prev.get(key, world.z))) * 60.0, _v2.debug_stepping.get(side, false), -player.velocity.z])
		_slip_prev[key] = world.z
		if OS.get_environment("DBG_KNEE") != "" and _walk > 40:
			var hip_w: Vector3 = _pub(int(leg["hip"])).origin
			var knee_w: Vector3 = _pub(int(leg["knee"])).origin
			var line: Vector3 = _pub(int(leg["foot"])).origin - hip_w
			var off := (knee_w - hip_w) - line * ((knee_w - hip_w).dot(line) / maxf(line.length_squared(), 0.0001))
			var right := player.global_transform.basis.x
			var lat := off.dot(right)
			var prev_lat: float = float(_slip_prev.get(key + "lat", lat))
			_slip_prev[key + "lat"] = lat
			var reach: float = float(_v2.debug_solve.get(side, {}).get("reach", 1.0))
			if absf(lat - prev_lat) > 0.012 or (_walk % 15 == 0):
				print("DBG_KNEE ", name, " ", _walk, " ", side, " pf=", Engine.get_physics_frames(), " lat=%.3f dlat=%+.3f stretch=%.2f w=%.2f" % [lat, lat - prev_lat, line.length() / reach, weight])


func _slip_report(name: String) -> void:
	for side: StringName in SIDES:
		var arr: Array = _slip_log.get(name + str(side), [])
		if arr.is_empty():
			continue
		var line := ""
		for ep: Array in arr:
			line += " [%df foot %+.3f body %+.3f]" % [int(ep[2]), float(ep[0]), float(ep[1])]
		print("DBG_SLIP ", name, " ", side, " planted episodes (world z travel forward+ of the foot vs of the body):", line)

## DBG_STANCE=1: per slope clip, how fast the planted foot travels in the clip itself (skeleton space) against the ground speed the game walks it at.
func _probe_stance() -> void:
	var body: PlayerBody = player.body
	var skeleton: Skeleton3D = body.skeleton
	var anim: AnimationPlayer = body.anim_player
	var hips := skeleton.find_bone(body.resolve_bone_name(&"Hips"))
	var feet: Array[int] = [skeleton.find_bone(body.resolve_bone_name(&"LeftFoot")), skeleton.find_bone(body.resolve_bone_name(&"RightFoot"))]
	var toe := skeleton.find_bone(body.resolve_bone_name(&"LeftToeBase"))
	var fwd_sign := 1.0
	for direction: String in ["uphill", "downhill"]:
		for angle: int in PlayerSlopeClips.angles():
			var clip := "moves/" + String(PlayerSlopeClips.clip_name(StringName(direction), angle))
			if not anim.has_animation(clip):
				continue
			anim.play(clip)
			anim.pause()
			var length := anim.current_animation_length
			var steps := 120
			var tilt := deg_to_rad(float(angle) * (1.0 if direction == "uphill" else -1.0))
			var pos: Array = [[], []]
			var heights: Array = [[], []]
			for i in steps + 1:
				anim.seek(length * float(i) / float(steps), true)
				skeleton.force_update_all_bone_transforms()
				if i == 0:
					fwd_sign = signf(skeleton.get_bone_global_pose(toe).origin.z - skeleton.get_bone_global_pose(feet[0]).origin.z)
				for side in 2:
					var p := skeleton.get_bone_global_pose(feet[side]).origin
					var f := p.z * fwd_sign
					pos[side].append(f)
					heights[side].append((p.y - f * tan(tilt)) * cos(tilt))
			var dt := length / float(steps)
			var speeds: PackedFloat64Array = PackedFloat64Array()
			for side in 2:
				var low := INF
				for h: float in heights[side]:
					low = minf(low, h)
				for i in range(1, steps + 1):
					if heights[side][i] < low + 0.02 and heights[side][i - 1] < low + 0.02:
						speeds.append(absf(float(pos[side][i]) - float(pos[side][i - 1])) / dt)
			speeds.sort()
			var med := speeds[speeds.size() / 2] if speeds.size() > 0 else -1.0
			var ref := PlayerSlopeClips.ref_speed(StringName(clip.trim_prefix("moves/")))
			print("DBG_STANCE ", clip.trim_prefix("moves/"), " stance_foot_speed(median, horizontal)=%.3f n=%d ref_speed=%.3f cap(0.85*ref)=%.3f ratio_stance/ref=%.3f ratio_stance/cap=%.3f" % [med, speeds.size(), ref, ref * 0.85, med / ref, med / (ref * 0.85)])
	anim.stop()


func _move_to_spot(index: int) -> void:
	if OS.get_environment("DBG_STANCE") != "" and index == 1:
		_probe_stance()
	var spot: Dictionary = SPOTS[index]
	if SESSION.active:
		SESSION.detail = "surface %d of %d: %s" % [index + 1, SPOTS.size(), spot["name"]]
	if _spot_down and spot["kind"] == &"ramp": # --spot-down: start near the ramp's top, facing down it
		var theta := deg_to_rad(float(RAMP_ANGLES[int(spot["index"])]))
		var start_z := -RAMP_RUN * 0.5 + 0.9
		var along := (start_z - 0.2 * sin(theta)) / cos(theta) # distance along the ramp from its centre
		var ramp_y := RAMP_RUN * 0.5 * sin(theta) - RAMP_LIP * cos(theta) + 0.2 * cos(theta) - along * sin(theta)
		player.global_position = Vector3(_lane_x(int(spot["lane"])), ramp_y + 0.05, start_z)
		player.rotation = Vector3(0.0, PI, 0.0) # forward is now +Z, down the ramp
		player.velocity = Vector3.ZERO
		_settle = 0
		_walk = 0
		return
	# The looped view starts standing on the floor: a 0.35 m drop plays the landing clip (knees bent) for over a second of every pass.
	player.global_position = Vector3(_lane_x(int(spot["lane"])), 0.02 if _spot_loop else 0.35,
			RAMP_RUN * 0.5 + (LOOP_BACKOFF if _spot_loop else START_BACKOFF))
	player.rotation = Vector3.ZERO # model forward is -Z, the ramps' climb direction
	player.velocity = Vector3.ZERO
	_settle = 0
	_walk = 0


func _run_check() -> void:
	if _settle < SETTLE_FRAMES:
		_settle += 1
		return
	var spot: Dictionary = SPOTS[_spot]
	_still_frames = _still_frames + 1 if _walk > 100 and Vector2(player.velocity.x, player.velocity.z).length() < 0.05 else 0
	var at_edge := _walk_frames != WALK_FRAMES and _still_frames >= 6 # (a video run stops at the top edge instead of waiting there and falling off it)
	var past_top := _walk_frames != WALK_FRAMES and (at_edge or player.global_position.z < -RAMP_RUN * 0.5 - 0.4) # (a video run: each surface is walked to its far end, --check-frames is the most it takes)
	if _walk < _walk_frames + (LOOP_EXTRA_FRAMES if _spot_loop else 0) and not past_top: # the looped view walks longer (its longer approach, and the ramp)
		_walk += 1
		player.movement_input_override = Vector2(0.0, -1.0) # walk forward, up the surface
		_measure(str(spot["name"]))
		if OS.get_environment("DBG_SLIP") != "":
			_slip_probe(str(spot["name"]))
		if (_walk % 10 == 0 or (_walk <= 70 and _walk % 3 == 0)) and OS.get_environment("DBG_PACE") != "":
			var clip_name: StringName = StringName(String(player.body.anim_player.current_animation).trim_prefix("moves/"))
			var is_slope: bool = PlayerSlopeClips.is_slope_clip(clip_name)
			print("DBG_PACE ", spot["name"], " ", _walk, " ", clip_name, " hspeed=%.3f scale=%.3f ref=%.3f floor_deg=%.1f pos=%.3f len=%.3f" % [Vector2(player.velocity.x, player.velocity.z).length(), player.body.anim_player.speed_scale, PlayerSlopeClips.ref_speed(clip_name) if is_slope else -1.0, player.body.floor_slope_deg, player.body.anim_player.current_animation_position, player.body.anim_player.current_animation_length])
		if _walk % (4 if OS.get_environment("DBG_SLOPE") == "2" else 20) == 0 and OS.get_environment("DBG_SLOPE") != "":
			print("DBG_SLOPE ", _walk, " anim=", player.body.anim_player.current_animation, " floor_deg=%.1f ahead=%.1f on_floor=%s speed=%.2f y=%.2f z=%.2f" % [player.body.floor_slope_deg, player.body.ahead_slope_deg, player.is_on_floor(), Vector2(player.velocity.x, player.velocity.z).length(), player.global_position.y, player.global_position.z])
		return
	if OS.get_environment("DBG_SLIP") != "":
		_slip_report(str(spot["name"]))
	print("SPOT_END ", spot["name"], " y=%.2f z=%.2f" % [player.global_position.y, player.global_position.z], " (ramp top y=%.2f at z=%.2f)" % [RAMP_RUN * 0.5 * sin(deg_to_rad(float(RAMP_ANGLES[int(spot.get("index", 0))]))), -RAMP_RUN * 0.5] if spot["kind"] == &"ramp" else "")
	player.movement_input_override = Vector2.ZERO
	if _only_spot >= 0:
		if _spot_loop:
			# The same surface again: the foot IK forgets the ramp's top first (a bare teleport made contact events of its own), and the
			# scene is NOT reloaded (loading the player again froze the window for about 9 s every pass).
			_v2.reset_state()
			_move_to_spot(_spot)
			_settle = -IDLE_SETTLE_FRAMES # the walk-to-idle blend settles before the next walk starts (as a first pass starts from idle)
			return
	else:
		_spot += 1
		if _spot < SPOTS.size():
			_move_to_spot(_spot)
			return
	var passed := (_worst_ankle <= ANKLE_TOLERANCE and _worst_tilt <= TILT_TOLERANCE_DEG
			and _worst_clip <= (REAL_WALK_CLIP_TOLERANCE if (PlayerTempWalk.get_use_in_headless() or DisplayServer.get_name() != "headless") else CLIP_TOLERANCE) and _tip_clip_max <= SURFACE_TIP_CLIP_LIMIT
			and _tip_float_events <= FORWARD_FLOAT_FRAMES and _tip_float_max <= FORWARD_FLOAT_LIMIT
			and _pose_faults == 0)
	print(("FOOT_IK_V2_CHECK %s surfaces=%d frames=%d ankle_err=%.4f@%s tilt=%.1f@%s "
			+ "clip=%.4f@%s limits=%.3f/%.1f/%.3f foot_step=%.3f@%s faults=%d %s") % [
			"PASS" if passed else "FAIL", SPOTS.size(), _walk_frames, _worst_ankle,
			_worst_ankle_spot, _worst_tilt, _worst_tilt_spot, _worst_clip, _worst_clip_spot,
			ANKLE_TOLERANCE, TILT_TOLERANCE_DEG, CLIP_TOLERANCE, _worst_step,
			_worst_step_spot, _pose_faults, _tip_summary()])
	_finished = true
	SESSION.finish(get_tree(), passed)


## Largest single-frame foot movement per surface (a snap shows even when every pose is clean).
func _track_foot_step(side: StringName, spot: String, foot_world: Vector3) -> void:
	_pose_faults += 1 if POSE_DUMP.pose_fault(_v2, side) > 0.0 else 0
	var previous: Variant = _prev_foot.get(side)
	_prev_foot[side] = foot_world
	if previous == null or _walk <= 2:
		return
	var step := (foot_world as Vector3).distance_to(previous as Vector3)
	if step > _worst_step:
		_worst_step = step
		_worst_step_spot = "%s_%s" % [side, spot]


## Per-frame grade for both feet: ankle error, sole tilt and toe / heel clipping.
func _measure(name: String) -> void:
	for side: StringName in SIDES:
		var leg: Dictionary = _v2._legs.get(side, {})
		if leg.is_empty():
			continue
		_grade_tip(side, name)
		_track_foot_step(side, name, _pub(int(leg["foot"])).origin)
		# Grade against the surface the modifier ACTUALLY sampled, not a second restated ray cast.
		if not _v2.debug_target.has(side) or _v2.debug_stepping.get(side, false):
			continue # skipped by design (mid-swing / out of reach) or walking a step
		var to_world := player.skeleton.global_transform
		var foot: Transform3D = _pub(int(leg["foot"]))
		var ground: Vector3 = _v2.debug_ground.get(side, foot.origin)
		var normal: Vector3 = _v2.debug_ground_normal.get(side, Vector3.UP)
		# Grade a foot that is down (animation OR result), so a bad correction is still measured.
		var expected_y := ground.y + _v2.ankle_height
		var animated_y: float = _v2.debug_animated_ankle.get(side, Vector2.ZERO).y
		if absf(foot.origin.y - expected_y) > 0.05 and absf(animated_y - expected_y) > 0.05:
			continue
		# Authoritative values from the modifier itself: recomputing these in world space disagreed
		# with its own skeleton-space result and made a correctly-aligned foot read 60-127 deg off.
		var solved: Dictionary = _v2.debug_solve.get(side, {})
		# A clamped foot is short of its floor by design (graded by tip/heel clearance instead).
		# A foot the animation is lifting (plant weight < 1) is only partly pulled to its floor.
		var faded := float(_v2.debug_plant_weight.get(side, 1.0)) < PLANT_GRADED_MIN
		var ankle_error := (0.0 if bool(solved.get("clamped", false)) or faded or solved.has("eased")
				else absf(float(solved.get("residual", 999.0))))
		if ankle_error > _worst_ankle:
			_worst_ankle = ankle_error
			_worst_ankle_spot = name
		var sole := (foot.basis * (leg["sole_local"] as Vector3)).normalized()
		# The sole is laid on the surface at the plant weight too, so a fading foot is partly tilted.
		var tilt := (0.0 if faded or _pitch_animated(side)
				else absf(float(_v2.debug_align.get(side, {}).get("after_deg", 999.0))))
		if tilt > _worst_tilt:
			_worst_tilt = tilt
			_worst_tilt_spot = name
		# The sole's contact points: the ankle and the toe, projected onto the sole plane.
		var toe: Transform3D = _pub(int(leg["toe"]))
		for point: Vector3 in [foot.origin - sole * _v2.ankle_height,
				toe.origin + sole * float(leg["toe_depth"])]:
			var under := _ground_height_under(point)
			if is_nan(under):
				continue
			var clip := under - point.y
			if clip > _worst_clip:
				_worst_clip = clip
				_worst_clip_spot = name


## --- user scenario: replay of the live session on the closest ramp ------------------------
func _place_on_ramp() -> void:
	if _stairs_walk_lane >= 0:
		STAIRS_WALK.place(player, _lane_x(_stairs_walk_lane), _replay[0], STAIR_HEIGHTS[0] * STAIR_STEPS,
				RAMP_RUN * 0.5, TREAD, STAIR_STEPS)
		_settle = 0
		_walk = 0
		return
	if _stairs_start:
		# Fixed tests: 0.6 m drop onto step 3 of the 0.10 m stairs. The fuzz drops it 0.3 m above the
		# tread under (x, z) (0.35 m deep, the first at z 2.1).
		var tread := clampi(roundi((RAMP_RUN * 0.5 - _stairs_z) / TREAD), 0, STAIR_STEPS - 1)
		var drop := STAIR_HEIGHTS[0] * float(tread + 1) + 0.3 if _fuzz else 0.6
		player.global_position = Vector3(_lane_x(4) + _stairs_x, drop, _stairs_z)
		player.rotation = Vector3(0.0, deg_to_rad(13.2), 0.0)
		player.velocity = Vector3.ZERO
		_settle = 0
		_walk = 0
		return
	var angle := deg_to_rad(RAMP_ANGLES[_ramp_index] as float)
	# Top surface of the tilted 0.4 m slab at this z, plus a small drop so it settles onto it.
	var surface_y := RAMP_RUN * 0.5 * sin(angle) - _start.y * tan(angle) + 0.2 / cos(angle) - RAMP_LIP * cos(angle)
	if _from_floor:
		surface_y = 0.0 # start on the floor beside the ramp, as the live session did
	player.global_position = Vector3(_lane_x(LATERAL_LANE + _ramp_index) + _start.x,
			surface_y + 0.3, _start.y)
	player.rotation = Vector3(0.0, deg_to_rad(_start.z), 0.0)
	player.velocity = Vector3.ZERO
	_settle = 0
	_walk = 0


func _run_ramp_check() -> void:
	if _settle < SETTLE_FRAMES:
		_settle += 1
		return
	var frames_left := _walk
	var step: Dictionary = {}
	for candidate: Dictionary in _replay:
		var length := int(candidate["frames"])
		if "--hop-ramp2" in SESSION.user_args(): # (the video replay: the segments are in 60 Hz frames, so at 30 Hz the walk covered twice the ground and the character fell off the ramp; AGENT_TASKS/113)
			length = maxi(roundi(float(length) * float(Engine.physics_ticks_per_second) / 60.0), 1)
		if frames_left < length:
			step = candidate
			break
		frames_left -= length
	if step.is_empty():
		_finish_ramp_check()
		return
	if str(step["name"]) != _segment and step.has("yaw"):
		player.rotation.y = deg_to_rad(float(step["yaw"]))
	player.rotation.y += deg_to_rad(float(step.get("yaw_rate", 0.0))) # a smooth turn, per frame
	if step.has("mouse_yaw_rate"):
		player._apply_yaw(deg_to_rad(float(step["mouse_yaw_rate"]))) # the mouse: the head leads, then the body (or a turn clip) follows
	if str(step["name"]) != _segment and OS.get_environment("DBG_POS") != "":
		print("DBG_POS ", step["name"], " pos=", player.global_position, " yaw=%.0f" % rad_to_deg(player.rotation.y))
	if str(step["name"]) != _segment and step.has("teleport"): # a video run: put the player on the next ramp instead of walking and jumping to it
		_v2.reset_state() # the held feet, springs and pelvis of the old place are forgotten
		player.global_position = step["teleport"]
		player.velocity = Vector3.ZERO
	if str(step["name"]) != _segment and bool(step.get("crouch_press", false)):
		var press := InputEventAction.new()
		press.action = &"crouch"
		press.pressed = true
		Input.parse_input_event(press)
	if str(step["name"]) != _segment and step.has("action"):
		var clip_ok: bool = player.body.play_action_animation(StringName(step["action"]), 1.0, 0.15)
		print("TURN_CLIP ", step["action"], " played=", clip_ok, " length=", player.body._lib.get_animation(StringName(step["action"])).length if player.body._lib.has_animation(StringName(step["action"])) else -1.0, " yaw_before=%.1f" % rad_to_deg(player.rotation.y))
	if "--cam-fixed" in SESSION.user_args() and str(step["name"]) == "tr_idle" and frames_left == 0:
		# a camera that does NOT turn with the character: the feet are seen staying put, then stepping (from the side of the ramp, a little above)
		var cam := Camera3D.new()
		add_child(cam)
		var target := player.global_position + Vector3(0.0, 0.7, 0.0)
		cam.global_position = target + Vector3(2.7, 1.4, 2.3)
		cam.look_at(target, Vector3.UP)
		cam.fov = 42.0
		cam.make_current()
	if bool(step.get("sprint", false)):
		Input.action_press(&"sprint")
	else:
		Input.action_release(&"sprint")
	if str(step["name"]) != _segment and bool(step.get("jump", false)):
		Input.action_press(&"jump")
		_jump_pressed_at = _walk
	elif Input.is_action_pressed(&"jump") and _walk > _jump_pressed_at + 2:
		Input.action_release(&"jump")
	if OS.get_environment("DBG_REPLAY") != "" and (frames_left % int(OS.get_environment("DBG_REPLAY")) == 0 or frames_left == 0):
		print("DBG_REPLAY ", _walk, " ", step["name"], " ", frames_left, " pos=", player.global_position, " floor=", player.is_on_floor(), " n=", player.get_floor_normal(), " v=", player.velocity)
	_segment = str(step["name"])
	if OS.get_environment("DBG_FEETPOS") != "" and (_segment.begins_with("jt_") or _segment.begins_with("tr_")):
		var lf: Vector3 = _pub(int(_v2._legs[&"left"]["foot"])).origin
		var rf: Vector3 = _pub(int(_v2._legs[&"right"]["foot"])).origin
		print("DBG_FEETPOS pf=", Engine.get_physics_frames(), " ", _segment, " body=(%.2f,%.2f) L=(%.2f,%.2f) R=(%.2f,%.2f) v=%.2f plantL=%.2f plantR=%.2f floor=%s anim=%s" % [player.global_position.x, player.global_position.z, lf.x, lf.z, rf.x, rf.z, Vector2(player.velocity.x, player.velocity.z).length(), float(_v2.debug_plant_weight.get(&"left", -1)), float(_v2.debug_plant_weight.get(&"right", -1)), player.is_on_floor(), player.body.anim_player.current_animation])
	if OS.get_environment("DBG_TURNCLIP") != "" and (_segment.begins_with("tc_") or _segment.begins_with("tr_")) and Engine.get_physics_frames() % 6 == 0:
		var hips_i: int = player.skeleton.find_bone(String(player.body._target_humanoid_map.get(&"Hips", "Hips")))
		var hb: Basis = player.skeleton.get_bone_global_pose(hips_i).basis
		var fwd: Vector3 = hb * Vector3(0, 0, 1)
		print("DBG_TURNCLIP pf=", Engine.get_physics_frames(), " ", _segment, " hips_yaw=%.1f" % rad_to_deg(atan2(fwd.x, fwd.z)), " pos=", player.skeleton.get_bone_global_pose(hips_i).origin, " t=%.2f" % player.body.anim_player.current_animation_position, " anim=", player.body.anim_player.current_animation, " body_yaw=%.0f look=%.0f" % [rad_to_deg(player.rotation.y), rad_to_deg(player._look_yaw)])
	if OS.get_environment("DBG_WALKFEET") != "" and (_segment == "walk_b" or _segment == "walk_ramp3" or _segment.begins_with("jt_") or _segment.ends_with("_up") or _segment.ends_with("_down") or _segment.ends_with("_stop_a") or _segment.ends_with("_stop_b")) and Engine.get_physics_frames() % maxi(int(OS.get_environment("DBG_WALKFEET")), 1) == 0:
		var tl: Dictionary = _tip_state(&"left")
		var tr: Dictionary = _tip_state(&"right")
		print("DBG_WALKFEET cap=%.2f st=%.2f slope=%.0f v=%.2f pd=%.3f yaw=%.0f pf=" % [player.body.slope_strafe_cap(), player.body._strafe_tilt_time, player.body.floor_slope_deg, Vector2(player.velocity.x, player.velocity.z).length(), _v2.debug_pelvis_drop, rad_to_deg(player.rotation.y)], Engine.get_physics_frames(), " ", _segment, " L ", _v2.debug_state.get(&"left", ""), "/", _v2.debug_skip_reason.get(&"left", ""), " clr=", tl.get("clearance"), " gr=", tl.get("grounded"), " plant=%.2f" % float(_v2.debug_plant_weight.get(&"left", -1)), "  R ", _v2.debug_state.get(&"right", ""), "/", _v2.debug_skip_reason.get(&"right", ""), " clr=", tr.get("clearance"), " gr=", tr.get("grounded"), " plant=%.2f" % float(_v2.debug_plant_weight.get(&"right", -1)))
	_frames_in_segment = frames_left
	_pelvis_limit = float(step.get("pelvis_limit", INF))
	_drift_limit = float(step.get("max_drift", INF))
	if frames_left == 0:
		_segment_start_xz = Vector2(player.global_position.x, player.global_position.z)
	_grade_now = bool(step.get("grade", true)) and (
			not _idle_checking or frames_left >= int(step.get("settle", IDLE_SETTLE_FRAMES)))
	player.movement_input_override = step["input"]
	_walk += 1
	_measure_ramp()


func _finish_ramp_check() -> void:
	_save_topdown()
	player.movement_input_override = Vector2.ZERO
	var look_worst := 0.0
	for segment_name: String in _look_stats:
		var look: Array = _look_stats[segment_name]
		look_worst = maxf(look_worst, float(look[0]))
		print("  planted %-12s clearance_max=%.3f frames_over_%.0fcm=%d of %d" % [segment_name, look[0], LOOK_PLANTED_LIMIT * 100.0, look[1], look[2]])
	if "--sprint-slope" in SESSION.user_args():
		print("SPRINT_SLOPE bad_frames=%d (limit 3)" % _sprint_slope_bad)
	if "--crouch-ramp" in SESSION.user_args():
		print("CROUCH_RAMP bad_frames=%d (limit 0)" % _crouch_bad)
	if "--turn-ramp" in SESSION.user_args() or "--turn-after-stop" in SESSION.user_args():
		print("TURN_RAMP slide_frames=%d limit=%d" % [_turn_slide_frames, TURN_SLIDE_LIMIT])
	if "--jump-turn" in SESSION.user_args():
		print("JUMP_TURN wrong_way_frames=%d limit=%d" % [_wrong_way_frames, WRONG_WAY_LIMIT])
	var jump_happened := _jump_air_frames >= 5 or not "--jump-stairs" in SESSION.user_args() # (the claim of --jump-stairs: the body really leaves the floor)
	if "--jump-stairs" in SESSION.user_args():
		print("JUMP_STAIRS air_frames=%d (needs >= 5)" % _jump_air_frames)
	if _look_sides:
		for segment_name: String in _lift_max:
			print("  swing lift %-12s max=%.3f" % [segment_name, _lift_max[segment_name]])
		print("LOOK_SIDES planted_clearance_max=%.3f limit=%.3f (target %.3f)" % [look_worst, _look_limit, LOOK_PLANTED_FAIL])
	var passed := (_tip_clip_max <= TIP_CLIP_LIMIT and _tip_float_max <= _float_limit
			and _pelvis_excess <= 0.0 and _drift_excess <= 0.0 and _foot_step_max <= _foot_step_limit and look_worst <= _look_limit and _wrong_way_frames <= WRONG_WAY_LIMIT and _sprint_slope_bad <= 3 and _crouch_bad == 0 and _turn_slide_frames <= TURN_SLIDE_LIMIT and jump_happened)
	for segment: Dictionary in _replay:
		var stats: Array = _tip_by_spot.get(str(segment["name"]), [0.0, 0.0, 0, 0])
		print(("  segment %-10s frames=%3d tip_clip_max=%.3f tip_float_max=%.3f "
				+ "clip_frames=%d float_frames=%d") % [segment["name"], segment["frames"],
				stats[0], stats[1], stats[2], stats[3]])
	print("LEDGE_PUSH_FRAMES ", _ledge_push_frames)
	print("FOOT_IK_V2_%s %s frames=%d %s foot_step_max=%.3f limits=clip<=%.3f,float<=%.3f" % [
			"IDLE_CHECK" if _idle_checking else "RAMP_CHECK", "PASS" if passed else "FAIL",
			_walk, _tip_summary(), _foot_step_max, TIP_CLIP_LIMIT, _float_limit])
	_finished = true
	SESSION.finish(get_tree(), passed)


## Independent of the modifier: casts its own ray from high above and compares the sole to that.
func _measure_ramp() -> void:
	if OS.get_environment("DBG_REL") != "" and Engine.get_physics_frames() >= int(OS.get_environment("DBG_REL_FROM") if OS.get_environment("DBG_REL_FROM") != "" else "285") and Engine.get_physics_frames() <= int(OS.get_environment("DBG_REL_TO") if OS.get_environment("DBG_REL_TO") != "" else "298"):
		var rside: StringName = StringName(OS.get_environment("DBG_REL_SIDE") if OS.get_environment("DBG_REL_SIDE") != "" else "right")
		var rel_v: Vector3 = _v2.final_basis.inverse() * (_pub(int(_v2._legs[rside]["foot"])).origin - (_v2.debug_animated_ankle.get(rside, Vector3.ZERO) as Vector3))
		print("DBG_REL vel=%.2f anim_in=" % Vector2(player.velocity.x, player.velocity.z).length(), player.body._anim_input_smoothed, " clip=", player.body.get("_current_motion"), " pf=", Engine.get_physics_frames(), " rel=", rel_v, " step=", _v2.debug_stepping.get(rside, false), " state=", _v2.debug_state.get(rside), "/", _v2.debug_skip_reason.get(rside), " plant=%.2f" % float(_v2.debug_plant_weight.get(rside, -1)), " fault=", POSE_DUMP.pose_fault(_v2, rside), " anim=", _v2.debug_animated_ankle.get(rside), " ground=", _v2.debug_ground.get(rside), " target=", _v2.debug_target.get(rside), " foot=", _pub(int(_v2._legs[rside]["foot"])).origin, " surf=", _v2.debug_surface.get(rside))
	if OS.get_environment("DBG_TOPDOWN") != "" and (_segment == "tr_left" or _segment == "tr_hold" or _segment == "tr_right"):
		var sample: Array = [player.global_position.x, player.global_position.z, player.rotation.y]
		for td_side: StringName in SIDES:
			var td_foot: Vector3 = _pub(int(_v2._legs[td_side]["foot"])).origin
			sample.append(td_foot.x)
			sample.append(td_foot.z)
			sample.append(1 if bool(_v2.debug_stepping.get(td_side, false)) else 0)
		_topdown.append(sample)
	if OS.get_environment("DBG_TIMELINE") != "" and (_segment == "tr_left" or _segment == "tr_right" or _segment == "tr_hold"):
		for tl_side: StringName in SIDES:
			var tl_foot: Vector3 = _pub(int(_v2._legs[tl_side]["foot"])).origin
			if _tl_prev.has(tl_side):
				print("DBG_TL ", Engine.get_physics_frames(), " ", tl_side, " d=%.4f" % tl_foot.distance_to(_tl_prev[tl_side] as Vector3), " step=", int(bool(_v2.debug_stepping.get(tl_side, false))), " yaw=%.0f" % rad_to_deg(player.rotation.y), " plant=%.2f" % float(_v2.debug_plant_weight.get(tl_side, -1)))
			_tl_prev[tl_side] = tl_foot
	if (_segment == "tr_left" or _segment == "tr_right") and _frames_in_segment > 5:
		for turn_side: StringName in SIDES:
			var turn_foot: Vector3 = _pub(int(_v2._legs[turn_side]["foot"])).origin
			if _turn_prev_foot.has(turn_side) and not _v2.debug_stepping.get(turn_side, false) and not _turn_prev_stepping.get(turn_side, false):
				if turn_foot.distance_to(_turn_prev_foot[turn_side] as Vector3) > TURN_SLIDE_PER_FRAME and float(_v2.debug_plant_weight.get(turn_side, 0.0)) >= 0.95:
					_turn_slide_frames += 1 # a planted foot that is not stepping moves with the turning body
					if OS.get_environment("DBG_SLIDE") != "":
						print("DBG_SLIDE pf=", Engine.get_physics_frames(), " ", turn_side, " d=%.4f" % turn_foot.distance_to(_turn_prev_foot[turn_side] as Vector3), " state=", _v2.debug_state.get(turn_side), "/", _v2.debug_skip_reason.get(turn_side), " plant=%.2f" % float(_v2.debug_plant_weight.get(turn_side, -1)))
			_turn_prev_foot[turn_side] = turn_foot
			_turn_prev_stepping[turn_side] = _v2.debug_stepping.get(turn_side, false)
	if _segment == "jump" and not player.is_on_floor():
		_jump_air_frames += 1
	if _segment == "cr_press" and _frames_in_segment >= 20 and bool(player._crouched) != ("--on-floor" in SESSION.user_args()):
		_crouch_bad += 1 # crouched on the steep ramp, or not crouched on the floor
	if _segment == "sl_run" and _frames_in_segment >= SPRINT_SLOPE_SETTLE:
		var ground_speed := Vector2(player.velocity.x, player.velocity.z).length()
		if ground_speed > SPRINT_SLOPE_MAX_SPEED or player.body._slope_clip == &"":
			_sprint_slope_bad += 1 # still sprinting up the slope: too fast, or not the slope clip
	if _segment.begins_with("jt_") and player.is_on_floor():
		var slide := Vector2(player.velocity.x, player.velocity.z)
		if slide.length() > 1.5:
			var local := Basis(Vector3.UP, player.rotation.y).inverse() * Vector3(slide.x, 0.0, slide.y)
			if Vector2(local.x, local.z).normalized().dot((player.body._anim_input_smoothed as Vector2).normalized()) < 0.0:
				_wrong_way_frames += 1 # the clip walks one way and the body goes the opposite way
	if _drift_limit < INF:
		var drift := Vector2(player.global_position.x, player.global_position.z).distance_to(
				_segment_start_xz)
		_drift_excess = maxf(_drift_excess, drift - _drift_limit)
	if _frames_in_segment >= PELVIS_GRACE_FRAMES and _v2.debug_pelvis_drop > _pelvis_limit:
		_pelvis_excess = maxf(_pelvis_excess, _v2.debug_pelvis_drop - _pelvis_limit)
	if _walk >= MEASURE_AFTER and not _v2.ledge_push().is_zero_approx():
		_ledge_push_frames += 1 # the safe-zone nudge would walk the body this frame
	if _walk < MEASURE_AFTER:
		return
	for side: StringName in SIDES:
		var leg: Dictionary = _v2._legs.get(side, {})
		if leg.is_empty():
			continue
		# the IK's CORRECTION (final foot minus the animated ankle) in the published frame: the body
		# turning, swaying or lagging moves both alike and is not a pop; a re-seat is
		var rel: Vector3 = _v2.final_basis.inverse() * (_pub(int(leg["foot"])).origin
				- (_v2.debug_animated_ankle.get(side, Vector3.ZERO) as Vector3))
		_foot_step_max = maxf(_foot_step_max, TURN_CHECK.step(_turn_prev, side, rel, _grade_now,
				_v2.debug_stepping.get(side, false), POSE_DUMP.pose_fault(_v2, side)))
		if _look_sides:
			_grade_planted(side)
		if _grade_now and not _v2.debug_stepping.get(side, false): # a step floats by design
			_grade_tip(side, _segment)
			_grade_heel(side, _segment)


func _surface_above(point: Vector3) -> float:
	var space := get_world_3d().direct_space_state
	if space == null:
		return NAN
	var top := Vector3(point.x, player.global_position.y + 1.0, point.z)
	var query := PhysicsRayQueryParameters3D.create(top, point - Vector3.UP * 1.0,
			_v2.ground_mask)
	query.exclude = [(player as CollisionObject3D).get_rid()]
	var hit := space.intersect_ray(query)
	return NAN if hit.is_empty() else (hit["position"] as Vector3).y


func _ground_hit(ankle: Vector3) -> Dictionary:
	var space := get_world_3d().direct_space_state
	if space == null:
		return {}
	var query := PhysicsRayQueryParameters3D.create(
			ankle + Vector3.UP * _v2.ray_up, ankle - Vector3.UP * _v2.ray_down, _v2.ground_mask)
	query.exclude = [(player as CollisionObject3D).get_rid()]
	return space.intersect_ray(query)


func _ground_height_under(point: Vector3) -> float:
	var space := get_world_3d().direct_space_state
	if space == null:
		return NAN
	var query := PhysicsRayQueryParameters3D.create(
			point + Vector3.UP * 0.5, point - Vector3.UP * 0.3, _v2.ground_mask)
	query.exclude = [(player as CollisionObject3D).get_rid()]
	var hit := space.intersect_ray(query)
	return NAN if hit.is_empty() else (hit["position"] as Vector3).y


## A flat floor leaves the foot pitch to the animation (heel strike, toe-off): the toe or heel is
## then legitimately off the floor, and only clipping is graded.
func _pitch_animated(side: StringName) -> bool:
	# (a swing foot raised over a LOWER tread for the riser ahead is above it on purpose: no float)
	return _v2.debug_align.get(side, {}).get("reason", "") == "animated" or float(_v2.debug_look_lift.get(side, 0.0)) > 0.01


## DBG_TOPDOWN=<png path>: the turn seen from above: body outline and heading every few frames, each foot's path (dots: planted gray-blue / red, stepping bright), start and end of every step ringed.
func _save_topdown() -> void:
	if _topdown.is_empty():
		return
	var size := 900
	var per_m := 520.0
	var img := Image.create(size, size, false, Image.FORMAT_RGB8)
	img.fill(Color(0.97, 0.97, 0.97))
	var center := Vector2(float(_topdown[0][0]), float(_topdown[0][1]))
	var to_px := func(x: float, z: float) -> Vector2i:
		return Vector2i(int(size * 0.5 + (x - center.x) * per_m), int(size * 0.5 + (z - center.y) * per_m))
	var disc := func(p: Vector2i, r: int, c: Color) -> void:
		for dx in range(-r, r + 1):
			for dy in range(-r, r + 1):
				if dx * dx + dy * dy <= r * r and p.x + dx >= 0 and p.x + dx < size and p.y + dy >= 0 and p.y + dy < size:
					img.set_pixel(p.x + dx, p.y + dy, c)
	var ring := func(p: Vector2i, r: int, c: Color) -> void:
		for a in range(0, 360, 3):
			var q := Vector2i(p.x + int(cos(deg_to_rad(a)) * r), p.y + int(sin(deg_to_rad(a)) * r))
			if q.x >= 0 and q.x < size and q.y >= 0 and q.y < size:
				img.set_pixel(q.x, q.y, c)
	for i in range(0, _topdown.size(), 6): # body heading (faint): where the character faces
		var s: Array = _topdown[i]
		var p: Vector2i = to_px.call(float(s[0]), float(s[1]))
		var yaw := float(s[2])
		var shade := 0.82 - 0.0 * i
		for t in range(0, 70):
			var fwd := Vector2(-sin(yaw), -cos(yaw)) # facing -Z at yaw 0
			var q := Vector2i(p.x + int(fwd.x * t), p.y + int(fwd.y * t))
			if q.x >= 0 and q.x < size and q.y >= 0 and q.y < size:
				img.set_pixel(q.x, q.y, Color(shade, shade, 0.9))
	# per foot: a filled disc where it RESTS (radius grows with the frames it stays: a hold), a line along every move
	for side_index in 2:
		var base: Color = Color(0.1, 0.35, 0.95) if side_index == 0 else Color(0.95, 0.15, 0.15)
		var rest_from := 0
		var last_px := Vector2i.ZERO
		for i in _topdown.size():
			var s: Array = _topdown[i]
			var fx := float(s[3 + side_index * 3])
			var fz := float(s[4 + side_index * 3])
			var px: Vector2i = to_px.call(fx, fz)
			if i > 0:
				var before: Array = _topdown[i - 1]
				var moved := Vector2(fx - float(before[3 + side_index * 3]), fz - float(before[4 + side_index * 3])).length()
				if moved > 0.004: # moving: a line segment
					for t in range(0, 11):
						var q: Vector2 = Vector2(last_px).lerp(Vector2(px), t / 10.0)
						disc.call(Vector2i(int(q.x), int(q.y)), 1, base)
					if i - rest_from > 3:
						disc.call(last_px, mini(6 + (i - rest_from) / 3, 26), base.lightened(0.55)) # the hold that just ended
						ring.call(last_px, mini(6 + (i - rest_from) / 3, 26), base)
					rest_from = i
			last_px = px
		disc.call(last_px, 10, base.lightened(0.55))
		ring.call(last_px, 10, base)
	var body: Vector2i = to_px.call(center.x, center.y)
	ring.call(body, 8, Color(0, 0, 0))
	img.save_png(OS.get_environment("DBG_TOPDOWN"))
	var closest := INF
	var closest_at := 0
	for i in _topdown.size():
		var s2: Array = _topdown[i]
		var apart := Vector2(float(s2[3]) - float(s2[6]), float(s2[4]) - float(s2[7])).length()
		if apart < closest:
			closest = apart
			closest_at = i
	# how far each step carries a foot (straight line from where it rested to where it rests next), per foot
	var step_lengths: Array = []
	for side_index2 in 2:
		var rest_pos := Vector2.ZERO
		var have_rest := false
		var moving_now := false
		for i2 in _topdown.size():
			var s3: Array = _topdown[i2]
			var p2 := Vector2(float(s3[3 + side_index2 * 3]), float(s3[4 + side_index2 * 3]))
			var moved2 := 0.0
			if i2 > 0:
				var b2: Array = _topdown[i2 - 1]
				moved2 = p2.distance_to(Vector2(float(b2[3 + side_index2 * 3]), float(b2[4 + side_index2 * 3])))
			if moved2 > 0.004:
				if not moving_now and i2 > 0:
					var b3: Array = _topdown[i2 - 1]
					rest_pos = Vector2(float(b3[3 + side_index2 * 3]), float(b3[4 + side_index2 * 3]))
					have_rest = true
				moving_now = true
			elif moving_now:
				if have_rest and p2.distance_to(rest_pos) > 0.03:
					step_lengths.append(snappedf(p2.distance_to(rest_pos), 0.01))
				moving_now = false
	var step_total := 0.0
	for length in step_lengths:
		step_total += float(length)
	print("STEP_LENGTHS n=%d mean=%.3f list=%s" % [step_lengths.size(), step_total / maxf(step_lengths.size(), 1), step_lengths])
	print("TOPDOWN saved ", OS.get_environment("DBG_TOPDOWN"), " samples=", _topdown.size(), " feet_closest=%.3f at sample %d" % [closest, closest_at])

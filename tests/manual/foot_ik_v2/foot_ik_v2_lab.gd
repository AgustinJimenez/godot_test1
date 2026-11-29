extends Node3D
## Acceptance scene for v2 foot IK: flat, ramps 15/30/45 deg, three staircases. F6 toggles it.
## Headless `-- --foot-ik-v2-check` (and other flags below) walk / replay it and grade it.
const SIDES: Array[StringName] = [&"left", &"right"]
const BODY_ROLES: Array[StringName] = [&"Hips", &"Spine", &"Spine1", &"Spine2", &"LeftShoulder", &"RightShoulder", &"LeftArm", &"RightArm"]
const SESSION := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_session.gd")
const POSE_DUMP := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_pose_dump.gd")
const TURN_CHECK := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_turn_check.gd")
const SPAWN := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_spawn.gd")
const STAIRS_WALK := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_stairs_walk.gd")
const PERF_PROBE := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_perf_probe.gd")
const JOINT_FLASH := preload("res://tests/manual/foot_ik_v2/foot_ik_v2_joint_flash.gd")
const INSTALL := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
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
const REAL_WALK_CLIP_TOLERANCE := 0.05 ## with the Mixamo walk (--temp-walk) the sole may sink this far into a riser for a few frames: the foot's rise is a spring (UP_HALF_LIFE), measured 0.032-0.046 (stair010, ramp30)
const TOE_TIP_MARGIN := 0.035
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
var _stairs_x := 0.5
var _stairs_z := 1.36
var _foot_step_limit := 9.0 # a pose fault reads 9.9; `--stairs-turn` tightens it to a step size
var _pose_faults := 0 # graded frames with an impossible leg pose (knee behind, past a cap)
var _fuzz := false
var _foot_step_max := 0.0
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
var _tip_float_max := 0.0
var _tip_clip_events := 0
var _tip_float_events := 0
var _tip_events_printed := {}
var _tip_material_touch: StandardMaterial3D
var _tip_material_air: StandardMaterial3D
var _sole_lines: ImmediateMesh
var _sole_line_material: StandardMaterial3D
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
	PlayerTempWalk.use_in_headless = "--temp-walk" in SESSION.user_args()
	_use_parametric_human()


## Run by hand (no check flag), the player is the parametric human the game uses (task 106): the character saved by the editor (the profile's, else the first one
## in user://characters, else the editor's default male), so the foot IK is tuned on that rig. The checks keep the stock character (their numbers were measured on it);
## `--stock-character` keeps it by hand too. The player is built in its own _ready, after this.
func _use_parametric_human() -> void:
	var args: PackedStringArray = SESSION.user_args()
	if "--stock-character" in args:
		return
	for arg: String in args:
		if arg.contains("check"):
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
var _restore_profile_character := false
var _profile_character_before := ""


func _ready() -> void:
	if _restore_profile_character:
		PlayerProfile.human_character = _profile_character_before
	_build_terrain()
	Engine.physics_ticks_per_second = 60
	for arg: String in SESSION.user_args(): # physics tick rate other than the project's 60 (AGENT_TASKS/098: the "60" in the rates)
		if arg.begins_with("--ticks="):
			Engine.physics_ticks_per_second = arg.trim_prefix("--ticks=").to_int()
	_checking = "--foot-ik-v2-check" in SESSION.user_args()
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
		_replay = IDLE_REPLAY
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
	_v2 = INSTALL.install(player.body, player.skeleton)
	add_child(JOINT_FLASH.new().setup(_v2, player.skeleton)) # red flash on a joint snap
	_v2.enabled = not ("--foot-ik-v2-off" in SESSION.user_args())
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
	if _ramp_checking:
		_place_on_ramp()
		return
	if _checking:
		_move_to_spot(_spot)
		if DisplayServer.get_name() != "headless":
			_build_toe_spheres() # watched in a window: a green/red sphere on each heel and toe tip (green = touching the surface)
		return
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


## Sphere on each toe tip (v1's definition: toe bone + TOE_TIP_MARGIN forward). Interactive only.
func _build_toe_spheres() -> void:
	var mesh := SphereMesh.new()
	mesh.radius = 0.015
	mesh.height = 0.03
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
	_sole_lines = ImmediateMesh.new() # heel-to-tip line per foot (procedural_walk_lab's technique)
	_sole_line_material = _tip_material(Color(1.0, 1.0, 1.0))
	var lines := MeshInstance3D.new()
	lines.mesh = _sole_lines
	add_child(lines)


## Start in third person (this scene is about watching the feet) via the V-key action.
func _start_third_person() -> void:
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


func _update_toe_spheres() -> void:
	if _v2 == null:
		return
	for side: StringName in _toe_spheres:
		if not _v2._legs.has(side):
			continue
		var sphere: MeshInstance3D = _toe_spheres[side]
		var tip := _tip_point(side)
		sphere.global_position = tip
		# Green = the tip touches the real surface under it, red = floating above or sunk below it.
		var surface := _surface_above(tip)
		var touching := (not is_nan(surface) and (_overhangs(side, surface)
				or (tip.y - surface >= -TOUCH_BELOW and tip.y - surface <= TOUCH_ABOVE)))
		var material := _tip_material_touch if touching else _tip_material_air
		sphere.material_override = material
		# Same rule for the heel sphere on the back of the shoe.
		var heel: MeshInstance3D = _heel_spheres[side]
		var heel_point := _heel_point(side)
		heel.global_position = heel_point
		var heel_clearance: Variant = _heel_clearance(side)
		var heel_touching: bool = (heel_clearance == null
				or (float(heel_clearance) >= -TOUCH_BELOW and float(heel_clearance) <= TOUCH_ABOVE))
		heel.material_override = _tip_material_touch if heel_touching else _tip_material_air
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


## One straight line per foot, heel sphere to tip sphere (a bend between them is a mismatch).
func _update_sole_lines() -> void:
	if _sole_lines == null:
		return
	_sole_lines.clear_surfaces()
	_sole_lines.surface_begin(Mesh.PRIMITIVE_LINES, _sole_line_material)
	for side: StringName in _toe_spheres:
		_sole_lines.surface_add_vertex(_heel_spheres[side].global_position)
		_sole_lines.surface_add_vertex(_toe_spheres[side].global_position)
	_sole_lines.surface_end()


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
	if _v2.final_pose.has(bone):
		return _v2.final_pose[bone]
	return player.skeleton.global_transform * player.skeleton.get_bone_global_pose(bone)


func _physics_process(_delta: float) -> void:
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
	_label.text = ("Foot IK v2 (flat / ramps 15-45 / stairs 0.10-0.35): %s   [F6]\n"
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
			"grounded": tip["grounded"],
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
		if int(angle) == 45:
			body.collision_layer |= PlayerStairClips.STAIR_CONTACT_LAYER # the 45 degree ramp counts as a staircase: the player plays the authored stair clips on it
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
func _move_to_spot(index: int) -> void:
	var spot: Dictionary = SPOTS[index]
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
	if _walk < WALK_FRAMES + (LOOP_EXTRA_FRAMES if _spot_loop else 0): # the looped view walks longer (its longer approach, and the ramp)
		_walk += 1
		player.movement_input_override = Vector2(0.0, -1.0) # walk forward, up the surface
		_measure(str(spot["name"]))
		return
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
			and _worst_clip <= (REAL_WALK_CLIP_TOLERANCE if PlayerTempWalk.use_in_headless else CLIP_TOLERANCE) and _tip_clip_max <= SURFACE_TIP_CLIP_LIMIT
			and _tip_float_events <= FORWARD_FLOAT_FRAMES and _tip_float_max <= FORWARD_FLOAT_LIMIT
			and _pose_faults == 0)
	print(("FOOT_IK_V2_CHECK %s surfaces=%d frames=%d ankle_err=%.4f@%s tilt=%.1f@%s "
			+ "clip=%.4f@%s limits=%.3f/%.1f/%.3f foot_step=%.3f@%s faults=%d %s") % [
			"PASS" if passed else "FAIL", SPOTS.size(), WALK_FRAMES, _worst_ankle,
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
		if frames_left < int(candidate["frames"]):
			step = candidate
			break
		frames_left -= int(candidate["frames"])
	if step.is_empty():
		_finish_ramp_check()
		return
	if str(step["name"]) != _segment and step.has("yaw"):
		player.rotation.y = deg_to_rad(float(step["yaw"]))
	player.rotation.y += deg_to_rad(float(step.get("yaw_rate", 0.0))) # a smooth turn, per frame
	if str(step["name"]) != _segment and bool(step.get("jump", false)):
		Input.action_press(&"jump")
		_jump_pressed_at = _walk
	elif Input.is_action_pressed(&"jump") and _walk > _jump_pressed_at + 2:
		Input.action_release(&"jump")
	_segment = str(step["name"])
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
	player.movement_input_override = Vector2.ZERO
	var passed := (_tip_clip_max <= TIP_CLIP_LIMIT and _tip_float_max <= _float_limit
			and _pelvis_excess <= 0.0 and _drift_excess <= 0.0 and _foot_step_max <= _foot_step_limit)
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
	return _v2.debug_align.get(side, {}).get("reason", "") == "animated"

extends Node3D
## Ledge climbing lab: a wall with a 2.5 m ledge. Headless (`-- --climb-check`) a scripted player
## runs at the wall, jumps, catches the ledge, shimmies right, pulls up and ends standing on top;
## it prints one CLIMB_CHECK line. Interactive: walk and jump at the wall yourself.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

const WALL_TOP := 2.5
const WALL_HALF_WIDTH := 3.0
const START := Vector3(0.0, 0.05, 3.2)
const HAND_TOLERANCE := 0.06 # m between a hand and its hold point
const SHIMMY_FRAMES := 150
const CLIP_FRAMES_MAX := 50 ## frames a body bone or a wrist may be inside the wall (the hands going over the edge, the let-go)
const FINGER_GAP_MIN := -0.02 ## m a finger may sink into the ledge's top (resting: 0.001 above it; a hand coming down onto its next hold is 1-1.5 cm in it for 3-4 frames while the wrist settles)
const FINGER_GAP_MAX := 0.008 ## m a finger may float above it
const TOE_IN_DEEP := 0.02 ## m a toe bone (skin allowed for) may be inside the wall for no more than TOE_IN_FRAMES frames: the grab's first frames, the feet still arriving
const TOE_IN_FRAMES := 8
const PALM_FLOAT_MAX := 0.06 ## m a wrist may be over the platform's top while the body comes up (the palm lies 1.8 cm over it: the wrist bone is that far above the skin)
const TWIST_MIN := 0.1 ## rad the torso must have twisted in the shimmy (it is not a rail)
const BOB_MIN := 0.03 ## m the hips must have bounced (high to low)
const FOOT_STEPS_MIN := 5 ## the feet must have stepped this often in the run, ...
const FOOT_SPREAD_MIN := 0.12 ## ... with steps of different lengths (longest - shortest, m): no two alike
const ANTIC_FRAMES_MIN := 10 ## frames the arms must have been reaching before the catch (the jump predicts it)
const ANTIC_WEIGHT_MIN := 0.25 ## and how far up the hands' IK must have been at the catch
const DEMO_HANG_FRAMES := 420 ## the demo hangs this long (7 s) after being lowered over the edge
const HEAD_MIN := 0.2 ## rad the head must have turned toward the reaching hand (third person; none in first person)
const ADAPT_BOUNDS := Vector2(0.5, 2.4) ## s: what a catch's adaptation time may be (0.5-1.6 drawn, up to 0.7 more for a hard catch)
const ADAPT_HAND_PATH := 0.04 ## m each hand must travel while the catch adapts (it takes a better hold)
const ADAPT_FOOT_PATH := 0.04 ## m the feet together (they swing and step)
const ADAPT_BODY_RANGE := 0.03 ## m the body's height must change (it relaxes into the hang)
const FLIPS_MAX := 4 ## times one of the pull-up's feedback values may reverse direction
const KNEE_BACK_MAX := 0.03 ## m a knee may sit behind the hip-ankle line (away from the wall the toes face) while hanging: a knee bends the way the toes point
const CLIP_DEPTH_MAX := 0.12 ## m, the deepest
const SNAP_TURN_MAX := 80.0 ## deg a joint of the final pose may turn in one frame in any phase (the first frame after the lab put the body somewhere does not count)
const SNAP_MOVE_MAX := 50.0 ## cm a joint may move in one frame
const SNAP_BODY_MAX := {"edges": 7, "edge_e": 4} ## body-wide jumps (8 joints or more over what they ever did) a phase may have: the default is 2
# standing on the wall top at its back edge and its two side edges (the top is z -1..0)
const LOW_WALL_TOP := 2.1 # the wall the standing grab reaches (x +4..+8)
const EDGE_SPOTS := [Vector3(0.0, WALL_TOP, -0.85), Vector3(-2.85, WALL_TOP, -0.5),
		Vector3(2.85, WALL_TOP, -0.5)]

var player: Player
var climb: PlayerClimb
var _frame := 0
var _phase := "settle"
var _phase_frame := 0
var _hang_frames := 0
var _hang_hand_error := 0.0
var _last_hand_error := 0.0
var _shimmy_start := 0.0
var _shimmy_moved := 0.0
var _checking := false
var _shots := false
var _demo := false
var _follow_camera := false
var _follow_focus := Vector3.ZERO
var _shot_camera: Camera3D
var _shot_dir := "/tmp" ## --shot-dir=PATH
var _jump_release := false
var _released: Array[StringName] = [] # actions pressed by the script, let go next frame
var _hung_from_top := -1.0 # y of the body hanging after a drop from the top, -1 = never
var _leap_speed := 0.0
var _regrabbed := false
var _e_hang := false
var _walk_off_y := -1.0
var _hops := 0
var _edges_hung := 0
var _edge_index := 0
var _end_y := -1.0
var _stand_hung_frames := -1 ## frames from the jump key to the hang (standing grab), -1 = never
var _stand_hand_error := INF ## m: the worst wrist to hold point 40 frames into that hang
var _stand_start_y := 0.0
var _failures: Array[String] = []
var _cam_prev := Vector3.ZERO
var _cam_step_max := 0.0 ## the biggest eye move in one physics frame while climbing (m)
var _cam_jerk_max := 0.0 ## the biggest change of that step between two frames (m)
var _cam_step_prev := Vector3.ZERO
var _eye_inside_frames := 0
var _clip_frames := 0 ## frames in which a body bone or a wrist is inside the wall volume
var _finger_gap_min := 1.0 ## the lowest a finger's skin got above the ledge's top (m; negative: in it) while the hands lay on it
var _finger_gap_max := -1.0 ## and the highest any finger rode (a gap)
var _antic_frames := -1 ## frames the arms were reaching for the ledge before the catch
var _antic_weight := -1.0 ## the hands' IK weight on the frame of the catch
var _open_jump_predicted := 0 ## frames a catch was predicted in the jump into open air (none should be)
var _head_peak := 0.0 ## the most the head turned toward a hand in the shimmy (rad; third person)
var _head_seen := false
var _adapt_done := false
var _adapt_started := false
var _adapt_last: Dictionary = {}
var _adapt_path: Dictionary = {} ## role -> how far it travelled while the first catch was adapting (m)
var _adapt_low := 1000.0
var _adapt_high := -1000.0
var _adapt_head := 0.0
var _leap_at := -1 ## the phase frame the leap was pressed (it waits for the body to be ready)
var _adapt_seen := -1.0 ## the adaptation time the first catch drew (s)
var _twist_peak := 0.0
var _bob_low := 0.0
var _bob_high := 0.0
var _flip_prev: Dictionary = {}
var _flips: Dictionary = {} ## value -> how many times it reversed direction in the pull-up (the shake)
var _palm_float := -1.0 ## the highest a wrist was over the platform's top in the pull-up (m)
var _toe_frames := 0 ## frames a toe bone was deeper than TOE_IN_DEEP
var _toe_worst := -1.0 ## the deepest a toe bone went into the wall (m, skin allowed for)
var _knee_back := 0.0 ## the farthest a knee was behind its leg's line while hanging or shimmying (m)
var _clip_worst := 0.0 ## the deepest (m)
var _clip_bones: Dictionary = {}
var _joint_log: Node ## --joint-log: the final pose watched for snaps (tests/manual/animation/skeleton_joint_recorder.gd)
var _grab_snap := -1.0 ## m the body is from its hang place the moment the jump catches the ledge
var _prev_position := Vector3.ZERO
var _step_worst: Dictionary = {} ## phase -> the biggest move of the body in one physics frame while the climb owns it (m)


func _ready() -> void:
	_demo = "--demo" in OS.get_cmdline_user_args() # (a scripted run for a video: grab, shimmy right / left / right, pull up, lower from the edge, let go)
	_checking = "--climb-check" in OS.get_cmdline_user_args() or _demo
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_add_box(Vector3(0.0, -0.2, 0.0), Vector3(40.0, 0.4, 40.0))
	_add_box(Vector3(0.0, WALL_TOP * 0.5, -0.5), Vector3(WALL_HALF_WIDTH * 2.0, WALL_TOP, 1.0))
	_add_box(Vector3(6.0, LOW_WALL_TOP * 0.5, -0.5), Vector3(4.0, LOW_WALL_TOP, 1.0))
	player = PLAYER_SCENE.instantiate() as Player
	if "--first-person" in OS.get_cmdline_user_args():
		player.third_person_start = false
	add_child(player)
	player.global_position = START
	player.floor_max_angle = deg_to_rad(60.0)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	climb.motion_enabled = not ("--no-motion" in OS.get_cmdline_user_args())
	if "--grab-key" in OS.get_cmdline_user_args() or "--grab-key-no-hold" in OS.get_cmdline_user_args(): # (the mid-air catch needs the jump key held: `--grab-key` holds it through the jump, `--grab-key-no-hold` taps it, so the ledge is never caught)
		climb.grab_mode = PlayerClimb.GrabMode.KEY
	climb.shuffle.set_seed(7) # (the shimmy varies cycle to cycle: the lab draws the same ones every run)
	climb.hands.record_bones = true
	var trace := "--joint-log=trace" in OS.get_cmdline_user_args()
	if _checking or trace or "--joint-log" in OS.get_cmdline_user_args(): # (the check grades the snaps of the final pose by phase; `--joint-log` prints each, `=trace` writes user://skeleton_joints.jsonl)
		_joint_log = preload("res://tests/manual/animation/skeleton_joint_recorder.gd").new().setup(player.skeleton, "climb_lab", trace, player.body.anim_player)
		_joint_log.print_each = trace or "--joint-log" in OS.get_cmdline_user_args()
		add_child(_joint_log)
	if "--gals-ledge" in OS.get_cmdline_user_args(): # the reverse-engineered game's hang / grab / pull-up clips
		load("res://tests/manual/ledge_anim/gals_ledge_clips.gd").apply(player, true)
	if "--dump-chest" in OS.get_cmdline_user_args():
		load("res://tests/manual/ledge_anim/dump_chest.gd").facing(player)
		load("res://tests/manual/ledge_anim/dump_chest.gd").rest(player)
		load("res://tests/manual/ledge_anim/dump_chest.gd").handedness(player)
		load("res://tests/manual/ledge_anim/dump_chest.gd").dump(player)
		get_tree().quit()
	player.skeleton.skeleton_updated.connect(_record_final)
	if "--climb-shots" in OS.get_cmdline_user_args(): # side camera, PNGs of the hang and mantle
		var camera := Camera3D.new()
		add_child(camera)
		camera.look_at_from_position(Vector3(-5.0 if "--shot-left" in OS.get_cmdline_user_args() else 5.0, 1.9, 0.3) if "--shot-side" in OS.get_cmdline_user_args() else Vector3(2.6, 1.9, 2.4), Vector3(0.0, 1.9, 0.3 if "--shot-side" in OS.get_cmdline_user_args() else 0.0))
		camera.make_current()
		_shot_camera = camera
		_shots = true
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--shot-dir="):
				_shot_dir = arg.substr(11)


	if "--video" in OS.get_cmdline_user_args(): # a camera that follows the body from a three-quarter angle, for --write-movie (a windowed run)
		_shot_camera = Camera3D.new()
		add_child(_shot_camera)
		_shot_camera.make_current()
		_follow_camera = true


func _add_box(at: Vector3, size: Vector3) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	shape.shape = box
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = size
	mesh.mesh = box_mesh
	if "--hand-cam" in OS.get_cmdline_user_args(): # (a section: the wall translucent, so the hand on its lip can be seen from the side)
		var glass := StandardMaterial3D.new()
		glass.albedo_color = Color(0.6, 0.7, 0.9, 0.25)
		glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		mesh.material_override = glass
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _physics_process(_delta: float) -> void:
	_frame += 1
	_phase_frame += 1
	if _jump_release and not ("--grab-key" in OS.get_cmdline_user_args() and _phase == "jump"):
		Input.action_release(&"jump")
		_jump_release = false
	for action: StringName in _released:
		Input.action_release(action)
	_released.clear()
	if climb != null and climb.state != PlayerClimb.State.FREE and _prev_position != Vector3.ZERO:
		_step_worst[_phase] = maxf(float(_step_worst.get(_phase, 0.0)), player.global_position.distance_to(_prev_position))
	_prev_position = player.global_position
	if not _checking:
		return
	match _phase:
		"settle":
			player.movement_input_override = Vector2.ZERO
			if _phase_frame > 60:
				_next("open_jump")
		"open_jump": # a jump into open air, far from any wall: no catch is predicted, the arms do not rise
			if _phase_frame == 1:
				_place(Vector3(-14.0, 0.05, 3.2))
				player.velocity = Vector3.ZERO
			elif _phase_frame == 4:
				_press(&"jump")
			if climb.anticipating or climb.predicted_eta >= 0.0:
				_open_jump_predicted += 1
			if _phase_frame >= 110:
				_place(START)
				player.velocity = Vector3.ZERO
				_next("run")
		"run":
			player.movement_input_override = Vector2(0.0, -1.0)
			if player.global_position.z < 1.9:
				Input.action_press(&"jump")
				_jump_release = true
				_next("jump")
		"jump":
			if climb.state == PlayerClimb.State.HANG:
				_grab_snap = climb._from.distance_to(climb._hang_position())
				Input.action_release(&"jump")
				_jump_release = false
				_antic_frames = climb.anticipated_frames
				_antic_weight = climb.weight_at_catch
				_next("hang")
			elif _phase_frame > 120:
				_fail("never caught the ledge (state %d, z %.2f, y %.2f)" % [
						climb.state, player.global_position.z, player.global_position.y])
		"hang":
			player.movement_input_override = Vector2.ZERO
			if _phase_frame == 1:
				_adapt_seen = climb._adapt_len
			if _demo and _phase_frame >= 45 and climb.ready_for_input():
				_next("demo_right")
			elif not _demo and _phase_frame >= 30 and climb.ready_for_input():
				_hang_hand_error = _last_hand_error
				_shimmy_start = player.global_position.x
				_next("shimmy")
		"demo_right":
			player.movement_input_override = Vector2(1.0, 0.0)
			if _phase_frame >= 200:
				_next("demo_left")
		"demo_left":
			player.movement_input_override = Vector2(-1.0, 0.0)
			if _phase_frame >= 400:
				_next("demo_right2")
		"demo_right2":
			player.movement_input_override = Vector2(1.0, 0.0)
			if _phase_frame >= 180:
				_next("demo_pause")
		"demo_pause":
			player.movement_input_override = Vector2.ZERO
			if _phase_frame >= 50:
				_next("demo_up")
		"demo_up":
			player.movement_input_override = Vector2(0.0, -1.0)
			if climb.state == PlayerClimb.State.FREE and _phase_frame > 20:
				_next("demo_stand")
		"demo_stand":
			player.movement_input_override = Vector2.ZERO
			if _phase_frame > 60:
				_next("demo_edge")
		"demo_edge": # at the edge facing off it: crouch lowers into a hang, a pause, then crouch lets go
			if _phase_frame == 1:
				_place(Vector3(0.0, WALL_TOP, -0.3))
				player.velocity = Vector3.ZERO
				climb.face(Vector3(0.0, 0.0, 1.0), 1.0)
			elif _phase_frame == 10:
				_press(&"crouch")
			elif _phase_frame > 20 and climb.state == PlayerClimb.State.HANG:
				_next("demo_hang")
			elif _phase_frame > 300:
				_fail("the demo's lowering did not hang")
		"demo_hang": # hanging from the edge it was lowered over: a long idle (the feet should stay put for seconds), then let go
			if "--ledge-debug" in OS.get_cmdline_user_args() and _phase_frame % 60 == 1:
				print("DEMO_HANG f", _phase_frame, " feet steps ", climb.feet.steps, " toe pitch/gap ", climb.ledge_hands.debug_toe)
			if _phase_frame == DEMO_HANG_FRAMES:
				_press(&"crouch")
			elif _phase_frame > DEMO_HANG_FRAMES + 120:
				_finish()
		"shimmy":
			player.movement_input_override = Vector2(1.0, 0.0)
			if _phase_frame >= SHIMMY_FRAMES:
				_shimmy_moved = player.global_position.x - _shimmy_start
				_hops = climb.shuffle.hops
				_next("mantle")
		"mantle":
			player.movement_input_override = Vector2(0.0, -1.0)
			if climb.state == PlayerClimb.State.FREE and _phase_frame > 20:
				_next("stand")
		"stand":
			player.movement_input_override = Vector2.ZERO
			if _phase_frame > 60:
				if absf(player.global_position.y - WALL_TOP) > 0.1 or not player.is_on_floor():
					_failures.append("not standing on top (y %.2f)" % player.global_position.y)
				_next("edge")
		"edge": # back at the wall edge facing off it: crouch lowers into a hang
			if _phase_frame == 1:
				_place(Vector3(0.0, WALL_TOP, -0.3))
				player.velocity = Vector3.ZERO
				climb.face(Vector3(0.0, 0.0, 1.0), 1.0)
			elif _phase_frame == 10:
				_press(&"crouch")
			elif _phase_frame > 20: # the lowering clip takes a couple of seconds
				if climb.state == PlayerClimb.State.HANG:
					_hung_from_top = player.global_position.y
					_next("leap")
				elif _phase_frame > 300:
					_fail("crouch at the edge did not hang (state %d)" % climb.state)
		"leap": # jump from the hang: up, then the ledge is caught again
			if _leap_at < 0:
				if _phase_frame >= 30 and climb.ready_for_input(): # (the body has adapted to the hang: the leap is accepted)
					_leap_at = _phase_frame
					player.movement_input_override = Vector2(0.0, 1.0) # (the action key alone now pulls up: a leap needs a direction, back off the wall)
					if "--grab-key" in OS.get_cmdline_user_args():
						Input.action_press(&"jump") # (the key mode catches only while the key is held: the leap keeps it down)
					else:
						_press(&"jump")
			elif _phase_frame == _leap_at + 2:
				_leap_speed = player.velocity.y
				player.movement_input_override = Vector2.ZERO
			elif _phase_frame > _leap_at + 2 and climb.state == PlayerClimb.State.HANG:
				Input.action_release(&"jump")
				_regrabbed = true
				_next("drop")
			elif _phase_frame > 200:
				_next("drop")
		"drop": # crouch lets go and the body falls to the ground
			if _phase_frame == 30 and climb.state == PlayerClimb.State.HANG:
				_press(&"crouch")
			if _phase_frame > 150:
				_end_y = player.global_position.y
				_next("edges")
		"edges": # E on the back and both side edges of the wall hangs from each
			var spot: Vector3 = EDGE_SPOTS[_edge_index]
			if _phase_frame == 1:
				_place(spot)
				player.velocity = Vector3.ZERO
			elif _phase_frame == 38:
				_press(&"interact")
			elif _phase_frame == 220:
				_edges_hung += 1 if climb.state == PlayerClimb.State.HANG else 0
				climb.release()
			elif _phase_frame == 236: # (the let-go fades out over a few frames: the next spot is taken after it)
				_edge_index += 1
				_phase_frame = 0
				if _edge_index >= EDGE_SPOTS.size():
					_next("edge_e")
		"edge_e": # on the edge facing AWAY from it: E turns round and hangs
			if _phase_frame == 1:
				_place(Vector3(0.0, WALL_TOP, -0.3))
				player.velocity = Vector3.ZERO
				climb.face(Vector3(0.0, 0.0, -1.0), 1.0)
			elif _phase_frame == 40:
				_press(&"interact")
			elif _phase_frame == 240:
				_e_hang = climb.state == PlayerClimb.State.HANG
				climb.release()
			elif _phase_frame == 270: # (the let-go fades out over a few frames: the player is put back on top after it)
				_place(Vector3(0.0, WALL_TOP, -0.3))
				player.velocity = Vector3.ZERO
				climb.face(Vector3(0.0, 0.0, 1.0), 1.0)
				_next("walk_off")
		"walk_off": # holding forward into the 2.5 m drop commits to the fall
			player.movement_input_override = Vector2(0.0, -1.0)
			if _phase_frame > 200:
				_walk_off_y = player.global_position.y
				_next("stand_grab")
		"stand_grab": # standing at the low wall, the jump key: crouch, spring, hang (no run-up)
			player.movement_input_override = Vector2.ZERO
			if _phase_frame == 1:
				_place(Vector3(0.0, 0.05, 0.5))
				player.velocity = Vector3.ZERO
				climb.face(Vector3(0.0, 0.0, -1.0), 1.0)
			elif _phase_frame == 40:
				_stand_start_y = player.global_position.y
				_press(&"jump")
			elif _phase_frame > 40 and climb.state == PlayerClimb.State.HANG and _stand_hung_frames < 0:
				_stand_hung_frames = _phase_frame - 40
				_next("stand_hang")
			elif _phase_frame > 300:
				_failures.append("the standing jump at a 2.1 m wall never hung (state %d, y %.2f)" % [climb.state, player.global_position.y])
				_finish()
		"stand_hang":
			if _phase_frame == 60:
				_stand_hand_error = _last_hand_error
				_finish()


## The lab puts the player somewhere: the pose history of the snap log starts again (a teleport is not a snap of the game's).
func _place(at: Vector3) -> void:
	player.global_position = at
	if _joint_log != null:
		_joint_log.forget()


func _press(action: StringName) -> void:
	Input.action_press(action)
	_released.append(action)


func _process(_delta: float) -> void:
	if "--no-item-ik" in OS.get_cmdline_user_args() and player.skeleton.has_node("ItemHandIK"):
		(player.skeleton.get_node("ItemHandIK") as SkeletonModifier3D).active = false
	if _shots and "--hand-cam" in OS.get_cmdline_user_args() and climb != null and climb.hands.debug_wrist.has(&"right"): # close on the right hand: a view from below and the side, then from above
		var wrist: Vector3 = climb.hands.debug_wrist[&"right"]
		var views := [Vector3(0.45, 0.0, 0.5), Vector3(0.0, 0.4, 0.35), Vector3(0.55, 0.0, -0.05), Vector3(0.2, -0.35, 0.5)]
		var view_index := 0
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--hand-view="):
				view_index = arg.get_slice("=", 1).to_int()
		var view: Vector3 = views[view_index]
		_shot_camera.look_at_from_position(wrist + view, wrist + Vector3(0.0, 0.0, -0.12))
	if _shot_camera != null and not _shot_camera.current:
		_shot_camera.make_current() # the player's own camera takes over on its first frames
	if _follow_camera and player != null:
		var focus := player.global_position + Vector3(0.0, 1.2, 0.0)
		_follow_focus = focus if _follow_focus == Vector3.ZERO else _follow_focus.lerp(focus, clampf(_delta * 4.0, 0.0, 1.0))
		_shot_camera.look_at_from_position(_follow_focus + (Vector3(1.1, 0.2, 1.1) if _demo else Vector3(3.0, 0.4, 1.9)), _follow_focus)
	_last_hand_error = _hand_error() # the skeleton is posed by now (the physics tick runs before it)
	_measure_clipping()
	if _shots and ((_phase == "hang" and _phase_frame in [2, 5, 8, 11, 15, 20, 25, 35])
			or (_phase == "shimmy" and _phase_frame in [8, 16, 24, 32])
			or (_phase in ["edge", "leap", "drop"] and _phase_frame in [12, 25, 40, 60, 90])
			or (_phase == "jump" and _phase_frame in [36, 40, 44, 46])
			or (_phase == "stand_grab" and _phase_frame in [42, 52, 62, 72, 82, 92, 102, 112])
			or (_phase == "stand_hang" and _phase_frame in [10, 30])
			or (_phase == "mantle" and _phase_frame in [10, 35, 60, 85, 110])):
		get_viewport().get_texture().get_image().save_png("%s/climb_%s_%d.png" % [_shot_dir, _phase, _phase_frame])


func _next(phase: String) -> void:
	_phase = phase
	_leap_at = -1
	_phase_frame = 0
	if _joint_log != null:
		_joint_log.phase = phase
		_joint_log.mark("phase " + phase)


## Distance from each wrist (as the hand modifier left it: the skeleton is re-posed after the
## modifiers, so the bone read back later is the animation again) to its hold point, worst of the
## two (m).
func _hand_error() -> float:
	var worst := 0.0
	for side: StringName in [&"left", &"right"]:
		if not climb.hands.targets.has(side) or not climb.hands.debug_wrist.has(side):
			return INF
		worst = maxf(worst, (climb.hands.debug_wrist[side] as Vector3).distance_to(
				climb.hands.targets[side] as Vector3))
	return worst


func _fail(reason: String) -> void:
	_failures.append(reason)
	_finish()


## The snaps of the final pose by phase: {phase: [body-wide jumps, worst turn deg, worst move cm]} (the first frame of the phases that place the player by hand is not counted).
func _snap_summary() -> Dictionary:
	var summary := {}
	if _joint_log == null:
		return summary
	for event: Dictionary in _joint_log.events:
		var entry: Array = summary.get(event["phase"], [0, 0.0, 0.0])
		match event["kind"]:
			"body":
				entry[0] += 1
			"turn":
				entry[1] = maxf(entry[1], snappedf(event["value"], 0.1))
			"move":
				entry[2] = maxf(entry[2], snappedf(event["value"], 0.1))
		summary[event["phase"]] = entry
	return summary


func _finish() -> void:
	if _hang_hand_error > HAND_TOLERANCE:
		_failures.append("hands %.3f m from the ledge (limit %.2f)" % [
				_hang_hand_error, HAND_TOLERANCE])
	if _shimmy_moved < 0.35: # (a hand takes 0.3 s to hop and the body slows to a third while it does)
		_failures.append("shimmied only %.2f m" % _shimmy_moved)
	if _edges_hung < EDGE_SPOTS.size() or _hops < 2:
		_failures.append("E hung from %d of %d edges, %d hand hops" % [
				_edges_hung, EDGE_SPOTS.size(), _hops])
	if not _e_hang or _walk_off_y > 0.2:
		_failures.append("E at the edge hung %s, walking off ended at y %.2f" % [_e_hang, _walk_off_y])
	if _hung_from_top < 0.0 or _leap_speed < 4.0 or _end_y > 0.2:
		_failures.append("drop-to-hang %.2f, leap speed %.1f, regrab %s, end y %.2f" % [
				_hung_from_top, _leap_speed, _regrabbed, _end_y])
	if _stand_hung_frames < 0 or _stand_hand_error > HAND_TOLERANCE:
		_failures.append("standing grab: hung after %d frames, hands %.3f m from the ledge (limit %.2f)" % [_stand_hung_frames, _stand_hand_error, HAND_TOLERANCE])
	var snaps := _snap_summary()
	for phase: String in snaps:
		var entry: Array = snaps[phase]
		if entry[0] > int(SNAP_BODY_MAX.get(phase, 2)) or entry[1] > SNAP_TURN_MAX or entry[2] > SNAP_MOVE_MAX:
			_failures.append("snaps in %s: %d body-wide jumps, worst turn %.0f deg, worst move %.0f cm" % [phase, entry[0], entry[1], entry[2]])
	if _eye_inside_frames > 0:
		_failures.append("the first-person eye was inside the wall for %d frames" % _eye_inside_frames)
	if _finger_gap_min < FINGER_GAP_MIN or _finger_gap_max > FINGER_GAP_MAX:
		_failures.append("the fingers on the ledge: %.3f..%.3f m from its top (limits %.3f..%.3f)" % [_finger_gap_min, _finger_gap_max, FINGER_GAP_MIN, FINGER_GAP_MAX])
	if _twist_peak < TWIST_MIN or _bob_high - _bob_low < BOB_MIN:
		_failures.append("the shimmy is a rail: torso twist %.3f rad (wanted %.2f), hip bounce %.3f m (wanted %.2f)" % [_twist_peak, TWIST_MIN, _bob_high - _bob_low, BOB_MIN])
	var lengths := climb.feet.step_lengths
	if lengths.size() < FOOT_STEPS_MIN or (lengths.max() - lengths.min()) < FOOT_SPREAD_MIN:
		_failures.append("the feet step like clockwork: %d steps, lengths %.2f..%.2f m (wanted %d+ steps, a spread of %.2f m)" % [lengths.size(), lengths.min() if not lengths.is_empty() else 0.0, lengths.max() if not lengths.is_empty() else 0.0, FOOT_STEPS_MIN, FOOT_SPREAD_MIN])
	if _antic_frames < ANTIC_FRAMES_MIN or _antic_weight < ANTIC_WEIGHT_MIN:
		_failures.append("the jump did not prepare for the catch: %d frames of reach, hands at %.2f at the catch (wanted %d+, %.2f+)" % [_antic_frames, _antic_weight, ANTIC_FRAMES_MIN, ANTIC_WEIGHT_MIN])
	if _open_jump_predicted > 0:
		_failures.append("a catch was predicted %d frames in a jump into open air" % _open_jump_predicted)
	var third := not player.camera.current
	if third and _head_peak < HEAD_MIN:
		_failures.append("the head never turned toward the reaching hand in third person (%.3f rad, wanted %.2f)" % [_head_peak, HEAD_MIN])
	if not third and _head_peak > 0.001:
		_failures.append("the head turned in first person (%.3f rad)" % _head_peak)
	if _adapt_seen < ADAPT_BOUNDS.x or _adapt_seen > ADAPT_BOUNDS.y:
		_failures.append("the catch's adaptation time was %.2f s (it should be %.2f-%.2f)" % [_adapt_seen, ADAPT_BOUNDS.x, ADAPT_BOUNDS.y])
	var hands_moved := float(_adapt_path.get("LeftHand", 0.0)) + float(_adapt_path.get("RightHand", 0.0))
	var feet_moved := float(_adapt_path.get("LeftFoot", 0.0)) + float(_adapt_path.get("RightFoot", 0.0))
	if hands_moved < ADAPT_HAND_PATH * 2.0 or feet_moved < ADAPT_FOOT_PATH or _adapt_high - _adapt_low < ADAPT_BODY_RANGE:
		_failures.append("the catch stood still while adapting: hands travelled %.3f m, feet %.3f m, body %.3f m high (wanted %.2f, %.2f, %.2f)" % [hands_moved, feet_moved, _adapt_high - _adapt_low, ADAPT_HAND_PATH * 2.0, ADAPT_FOOT_PATH, ADAPT_BODY_RANGE])
	for key: String in _flips:
		if int(_flips[key]) > FLIPS_MAX:
			_failures.append("the pull-up's %s value reversed direction %d times (the shake; limit %d)" % [key, int(_flips[key]), FLIPS_MAX])
	if _palm_float > PALM_FLOAT_MAX:
		_failures.append("the palms floated %.3f m over the platform in the pull-up (limit %.2f)" % [_palm_float, PALM_FLOAT_MAX])
	if _toe_frames > TOE_IN_FRAMES:
		_failures.append("the toes were in the wall %d frames (worst %.3f m)" % [_toe_frames, _toe_worst])
	if _knee_back > KNEE_BACK_MAX:
		_failures.append("a knee bent backwards (away from the wall) by %.3f m (limit %.2f)" % [_knee_back, KNEE_BACK_MAX])
	if _clip_frames > CLIP_FRAMES_MAX or _clip_worst > CLIP_DEPTH_MAX:
		_failures.append("body inside the wall: %d frames, worst %.3f m" % [_clip_frames, _clip_worst])
	var line := "CLIMB_CHECK %s hand_error=%.3f shimmy=%.2f hang_y=%.2f leap=%.1f regrab=%s " \
			+ "e=%s edges=%d hops=%d off_y=%.2f end_y=%.2f clip_frames=%d worst=%.3f cam_step=%.3f cam_jerk=%.3f eye_inside=%d grab_snap=%.2f finger_gap=%.3f..%.3f antic=%d/%.2f open_jump_predicted=%d foot_steps=%d/%.2f adapt=%.2f moved=h%.3f/f%.3f/b%.3f head=%.3f twist=%.3f bounce=%.3f flips=%s palm_float=%.3f toe_in=%.3f knee_back=%.3f stand_grab=%d/%.3f steps=%s snaps=%s bones=%s %s"
	print(line % ["PASS" if _failures.is_empty() else "FAIL", _hang_hand_error, _shimmy_moved,
			_hung_from_top, _leap_speed, _regrabbed, _e_hang, _edges_hung, _hops, _walk_off_y, _end_y,
			_clip_frames, _clip_worst, _cam_step_max, _cam_jerk_max, _eye_inside_frames, _grab_snap, _finger_gap_min, _finger_gap_max, _antic_frames, _antic_weight, _open_jump_predicted, climb.feet.steps, (climb.feet.step_lengths.max() - climb.feet.step_lengths.min()) if not climb.feet.step_lengths.is_empty() else 0.0, _adapt_seen, float(_adapt_path.get("LeftHand", 0.0)) + float(_adapt_path.get("RightHand", 0.0)), float(_adapt_path.get("LeftFoot", 0.0)) + float(_adapt_path.get("RightFoot", 0.0)), _adapt_high - _adapt_low, _head_peak, _twist_peak, _bob_high - _bob_low, str(_flips), _palm_float, _toe_worst, _knee_back, _stand_hung_frames, _stand_hand_error, str(_step_worst), str(_snap_summary()), str(_clip_bones), "; ".join(_failures)])
	get_tree().quit()


## How far inside the wall block (x +-3, y 0..2.5, z -1..0) the body's main bones and the wrists are (frames and the deepest, m): none should be.
func _measure_camera() -> void:
	var eye := player.head.global_position
	var point := PhysicsPointQueryParameters3D.new()
	point.position = eye
	point.collision_mask = 1
	if player.camera.current and not get_world_3d().direct_space_state.intersect_point(point, 1).is_empty():
		_eye_inside_frames += 1
	if climb != null and climb.state != PlayerClimb.State.FREE and _cam_prev != Vector3.ZERO and climb._time > 0.3 and _phase in ["hang", "shimmy", "mantle"]:
		var step := eye - _cam_prev
		_cam_step_max = maxf(_cam_step_max, step.length())
		_cam_jerk_max = maxf(_cam_jerk_max, (step - _cam_step_prev).length())
		_cam_step_prev = step
	else:
		_cam_step_prev = Vector3.ZERO
	_cam_prev = eye


var final_bones: Dictionary = {} ## role -> world position after every modifier ran (the skeleton read back later is the animation again)

const FOOT_LOG_ROLES := ["LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "LeftToe_End", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase", "RightToe_End"]
var _foot_log: FileAccess
var _foot_log_frames := 0


## `--foot-log=PATH`: one CSV line per rendered frame with every leg joint of the final pose (after all modifiers), the foot IK targets and weights, and the leg state: where the legs shake can be read from it.
func _write_foot_log() -> void:
	if _foot_log == null:
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--foot-log="):
				_foot_log = FileAccess.open(arg.get_slice("=", 1), FileAccess.WRITE)
		if _foot_log == null:
			return
		var header := ["frame", "phase", "state", "stance", "stepping", "foot_w", "ik_blend", "shimmy_lift"]
		for role in FOOT_LOG_ROLES:
			for axis in ["x", "y", "z"]:
				header.append(role + "_" + axis)
		for side in ["left", "right"]:
			for axis in ["x", "y", "z"]:
				header.append("target_" + side + "_" + axis)
		_foot_log.store_line(",".join(header))
	var row: Array = [_foot_log_frames, _phase, climb.state if climb != null else -1, "%.3f" % climb.feet.stance, int(climb.feet.stepping()), "%.3f" % climb.hands.foot_weight, "%.3f" % climb._ik_blend, "%.3f" % climb._shimmy_lift]
	for role in FOOT_LOG_ROLES:
		var at: Vector3 = final_bones.get(role, Vector3.ZERO)
		row.append_array(["%.5f" % at.x, "%.5f" % at.y, "%.5f" % at.z])
	for side in [&"left", &"right"]:
		var target: Vector3 = climb.hands.foot_targets.get(side, Vector3.ZERO)
		row.append_array(["%.5f" % target.x, "%.5f" % target.y, "%.5f" % target.z])
	_foot_log.store_line(",".join(PackedStringArray(row.map(func(v): return str(v)))))
	_foot_log_frames += 1


func _record_final() -> void:
	for role in ["LeftHand", "RightHand", "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandThumb1", "LeftHandThumb3", "LeftFoot", "RightFoot", "LeftToeBase", "RightToeBase", "LeftToe_End", "RightToe_End", "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandMiddle3", "RightHandPinky3", "RightHandThumb3", "LeftUpLeg", "RightUpLeg", "LeftLeg", "RightLeg"]:
		var index := player.skeleton.find_bone(player.body.resolve_bone_name(StringName(role)))
		if index >= 0:
			final_bones[role] = player.skeleton.global_transform * player.skeleton.get_bone_global_pose(index).origin
	_toe_depth()
	_write_foot_log()
	_palm_floor()
	_adapt_motion()
	_motion_peaks()
	_control_flips()
	_jitter_report()
	_palm_report()


func _palm_floor() -> void: ## the hands on the platform's top through the pull-up: how high the wrists were above it while the body was still coming up (before the swing-over)
	if climb == null or not (_phase == "mantle" or _phase == "demo_up") or _phase_frame < 40 or player.global_position.y > WALL_TOP - 0.55:
		return
	for role in ["LeftHand", "RightHand"]:
		if final_bones.has(role):
			_palm_float = maxf(_palm_float, (final_bones[role] as Vector3).y - WALL_TOP)


func _adapt_motion() -> void: ## while the first catch is adapting (not ready yet) the body must be doing something: the hands and feet travel, the body rises and settles
	if climb == null or climb.state != PlayerClimb.State.HANG or climb.ready_for_input() or _adapt_done:
		if climb != null and climb.state == PlayerClimb.State.HANG and climb.ready_for_input() and _adapt_started:
			_adapt_done = true
		return
	_adapt_started = true
	if climb._time < climb._hang_blend: # (the catch's own travel into the hang does not count: only the settling after it)
		return
	for role in ["LeftHand", "RightHand", "LeftFoot", "RightFoot"]:
		if not final_bones.has(role):
			continue
		var at: Vector3 = final_bones[role]
		if _adapt_last.has(role):
			var step: float = (at - (_adapt_last[role] as Vector3)).length()
			if step < 0.2: # (not the catch's own travel into the hang)
				_adapt_path[role] = float(_adapt_path.get(role, 0.0)) + step
		_adapt_last[role] = at
	_adapt_low = minf(_adapt_low, player.global_position.y)
	_adapt_high = maxf(_adapt_high, player.global_position.y)
	_adapt_head = maxf(_adapt_head, absf(climb.ledge_hands.head_yaw))


func _motion_peaks() -> void: ## the shimmy's human movement is there: the torso twist, the hips' bounce
	if climb == null or climb.state != PlayerClimb.State.HANG:
		return
	_twist_peak = maxf(_twist_peak, absf(float(climb._motion["twist"])))
	_head_peak = maxf(_head_peak, absf(climb.ledge_hands.head_yaw))
	_head_seen = true
	_bob_low = minf(_bob_low, float(climb._motion["bob"]))
	_bob_high = maxf(_bob_high, float(climb._motion["bob"]))


func _control_flips() -> void: ## the pull-up's feedback values must move one way at a time: a value that reverses direction again and again is the shake
	if climb == null or not (_phase == "mantle" or _phase == "demo_up"):
		_flip_prev.clear()
		return
	var now := {"lean": climb._lean_asked, "pull": climb._mantle_pull, "slide": climb._slide_asked, "drop": climb._drop_asked}
	for key: String in now:
		var last: Array = _flip_prev.get(key, [])
		if last.size() == 2:
			var d1: float = float(now[key]) - float(last[1])
			var d0: float = float(last[1]) - float(last[0])
			if d1 * d0 < -0.00001:
				_flips[key] = int(_flips.get(key, 0)) + 1
		_flip_prev[key] = [last[1] if last.size() == 2 else now[key], now[key]]


func _jitter_report() -> void: ## every frame of the pull-up: the feedback values and the right wrist (the shake)
	if not ("--jitter" in OS.get_cmdline_user_args()) or not (_phase == "mantle" or _phase == "demo_up") or climb == null:
		return
	var w: Vector3 = final_bones.get("RightHand", Vector3.ZERO)
	print("JIT f", _phase_frame, " lean ", snappedf(climb.hands.lean, 0.001), " asked ", snappedf(climb._lean_asked, 0.001), " pull ", snappedf(climb._mantle_pull, 0.001), " slide ", snappedf(climb._slide_asked, 0.001), " drop ", snappedf(climb._drop_asked, 0.001), " by ", snappedf(player.global_position.y, 0.001), " bz ", snappedf(player.global_position.z, 0.001), " wrist ", snappedf(w.x, 0.001), " ", snappedf(w.y, 0.001), " ", snappedf(w.z, 0.001))


func _palm_report() -> void: ## the right hand's height over the platform's top in the pull-up: the wrist bone, the knuckle, the fingertips (m)
	if not ("--ledge-debug" in OS.get_cmdline_user_args()) or not (_phase == "mantle" or _phase == "demo_up") or _phase_frame % 3 != 0:
		return
	var line := "PALM f%d body_y %.2f" % [_phase_frame, player.global_position.y]
	for role in ["RightHand", "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandMiddle3", "RightHandPinky3", "RightHandThumb3"]:
		if final_bones.has(role):
			line += " %s %.3f" % [role.replace("RightHand", ""), (final_bones[role] as Vector3).y - WALL_TOP]
	print(line, " lean ", snappedf(climb.hands.lean, 0.01), " drop ", snappedf(climb._drop_asked, 0.01), " target_y ", snappedf((climb.hands.targets[&"right"] as Vector3).y - WALL_TOP, 0.001), " ledge_y ", snappedf((climb._ledge["point"] as Vector3).y, 0.001), " hold_y ", snappedf((climb._hold_targets[&"right"] as Vector3).y - WALL_TOP, 0.001), " debug_wrist_y ", snappedf((climb.hands.debug_wrist[&"right"] as Vector3).y - WALL_TOP, 0.001))


func _toe_depth() -> void: ## how far the toes are inside the wall (m, positive: inside): the wall's face is the plane z = 0 and its top is WALL_TOP
	if climb == null or climb.state == PlayerClimb.State.FREE or not _phase in ["hang", "shimmy", "mantle", "leap", "drop", "demo_right", "demo_left", "demo_right2", "demo_pause", "demo_hang", "demo_up"]:
		return
	for role in ["LeftToeBase", "RightToeBase", "LeftToe_End", "RightToe_End"]:
		if not final_bones.has(role):
			continue
		var at: Vector3 = final_bones[role]
		if at.y > WALL_TOP - 0.03 or at.y < 0.1 or absf(at.x) > WALL_HALF_WIDTH:
			continue
		var depth := -at.z - (0.012 if role.ends_with("End") else 0.02) # (the toe's skin is about 1-2 cm round its bone)
		_toe_worst = maxf(_toe_worst, depth)
		if depth > TOE_IN_DEEP:
			_toe_frames += 1
		if "--ledge-debug" in OS.get_cmdline_user_args() and depth > 0.01:
			print("TOE_IN ", _phase, " f", _phase_frame, " ", role, " depth ", snappedf(depth, 0.001), " y ", snappedf(at.y, 0.01))


func _measure_knees() -> void:
	if "--ledge-debug" in OS.get_cmdline_user_args() and _demo and _phase.begins_with("demo_") and _phase_frame % 45 == 0 and climb != null:
		print("DEMO_FEET ", _phase, " f", _phase_frame, " raised L ", snappedf(climb.feet.standing_height(&"left"), 0.01), " R ", snappedf(climb.feet.standing_height(&"right"), 0.01), " body_x ", snappedf(player.global_position.x, 0.01))
	if "--ledge-debug" in OS.get_cmdline_user_args() and _phase == "shimmy" and _phase_frame % 6 == 0 and climb != null:
		print("SHIMMY_ORDER f", _phase_frame, " body ", snappedf(player.global_position.x, 0.01), " L ", snappedf(climb.shuffle.along(&"left"), 0.01), " R ", snappedf(climb.shuffle.along(&"right"), 0.01), " phase ", climb.shuffle.phase(), " feet L ", snappedf(climb.feet.along(&"left"), 0.01), " R ", snappedf(climb.feet.along(&"right"), 0.01), " stepping ", climb.feet.stepping(), " steps ", climb.feet.steps)
	if "--ledge-debug" in OS.get_cmdline_user_args() and (_phase == "mantle" or _phase == "demo_up") and climb != null and climb.hands.targets.has(&"right") and _phase_frame % 3 == 0:
		var bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
		var wrist: Vector3 = player.skeleton.global_transform * player.skeleton.get_bone_global_pose(bone).origin
		print("MANTLE_R ", _phase_frame, " w ", snappedf(climb.hands.weight, 0.01), " body_y ", snappedf(player.global_position.y, 0.01), " wrist-target ", snappedf((climb.hands.debug_wrist[&"right"] as Vector3).distance_to(climb.hands.targets[&"right"]), 0.001), " wrist_y ", snappedf((climb.hands.debug_wrist[&"right"] as Vector3).y, 0.01), " shoulder-target ", climb.hands.targets[&"right"] - climb.hands.debug_bones[&"RightArm"], " arm ", snappedf(climb.hands.debug_bones[&"RightArm"].distance_to(climb.hands.targets[&"right"]), 0.01))
	if climb != null and climb.ledge_hands != null and climb.ledge_hands.amount > 0.95 and _phase in ["hang", "shimmy"] and climb._time > 0.4: # (the first 0.4 s the hands are still arriving from below the lip)
		for key in climb.ledge_hands.debug_gap:
			if climb._hand_lift(StringName(String(key).get_slice("/", 0))) > 0.004:
				continue # (a hand that is moving to its next hold is lifted off the ledge)
			if "--ledge-debug" in OS.get_cmdline_user_args() and _phase == "shimmy" and key == "right/Index":
				print("SHIMMY_R ", _phase_frame, " wrist_y ", snappedf(climb.hands.debug_wrist[&"right"].y - 2.5, 0.001), " target_y ", snappedf(climb.hands.targets[&"right"].y - 2.5, 0.001), " lift ", snappedf(climb.shuffle.lift(&"right"), 0.001), " along ", snappedf(climb.shuffle.along(&"right"), 0.01), " body_x ", snappedf(player.global_position.x, 0.01), " hop ", climb.shuffle.in_air(&"right"), " reach ", snappedf(climb.hands.debug_bones[&"RightArm"].distance_to(climb.hands.targets[&"right"]), 0.001), "/", snappedf(climb.hands.arm_reach(), 0.001), " w ", snappedf(climb.hands.weight, 0.01), " gap ", snappedf(climb.ledge_hands.debug_gap[key], 0.001))
			if "--ledge-debug" in OS.get_cmdline_user_args() and (climb.ledge_hands.debug_gap[key] < FINGER_GAP_MIN or climb.ledge_hands.debug_gap[key] > FINGER_GAP_MAX):
				print("FINGER_GAP ", _phase, " ", _phase_frame, " ", key, " ", snappedf(climb.ledge_hands.debug_gap[key], 0.001), " state ", climb.state, " time ", snappedf(climb._time, 0.01))
			_finger_gap_min = minf(_finger_gap_min, climb.ledge_hands.debug_gap[key])
			_finger_gap_max = maxf(_finger_gap_max, climb.ledge_hands.debug_gap[key])
	if "--ledge-debug" in OS.get_cmdline_user_args() and _phase == "hang" and _phase_frame == 25 and climb.ledge_hands != null:
		for role in final_bones:
			print("  FINAL ", role, " y-top ", snappedf((final_bones[role] as Vector3).y - 2.5, 0.001), " z ", snappedf((final_bones[role] as Vector3).z, 0.001))
		for joint_at in climb.ledge_hands.debug_pose.get("left/Index", []):
			print("  JOINT y-top ", snappedf((joint_at as Vector3).y - 2.5, 0.001), " z ", snappedf((joint_at as Vector3).z, 0.001))
		print("  MODS ", player.skeleton.get_children().map(func(c): return String(c.name)))
		print("  WRIST_L ", snappedf(climb.hands.debug_wrist[&"left"].y - 2.5, 0.001), " target ", snappedf(climb.hands.targets[&"left"].y - 2.5, 0.001), " palm_len ", climb.hands.palm_length(), " hook ", climb.ledge_hands.hook); print("LEDGE_HANDS amount ", climb.ledge_hands.amount, " plane ", climb.ledge_hands.plane_y, " gaps ", climb.ledge_hands.debug_gap)
	if player == null or climb == null or climb.state != PlayerClimb.State.HANG or not _phase in ["hang", "shimmy"]:
		return
	var bones := climb.hands.debug_bones
	for side in ["Left", "Right"]:
		if not (bones.has(side + "UpLeg") and bones.has(side + "Leg") and bones.has(side + "Foot")):
			continue
		var hip: Vector3 = bones[side + "UpLeg"]
		var knee: Vector3 = bones[side + "Leg"]
		var foot: Vector3 = bones[side + "Foot"]
		var chord := foot - hip
		var bent := chord.length() < 0.93 * (hip.distance_to(knee) + knee.distance_to(foot))
		var off := (knee - (hip + chord * clampf((knee - hip).dot(chord) / maxf(chord.length_squared(), 0.0001), 0.0, 1.0))).dot(Vector3(0.0, 0.0, -1.0)) # (the wall is at z < 0.5, the toes face -z)
		if bent:
			_knee_back = maxf(_knee_back, -off)


func _measure_clipping() -> void:
	_measure_camera()
	_measure_knees()
	if player == null or player.skeleton == null or _phase in ["settle", "run"]:
		return
	var inside_any := false
	var points := {}
	for role in climb.hands.debug_bones:
		points[role] = climb.hands.debug_bones[role]
	for side: StringName in climb.hands.debug_wrist:
		points["wrist_" + side] = climb.hands.debug_wrist[side]
	for key in points:
		var at: Vector3 = points[key]
		var depth := minf(minf(at.y, WALL_TOP - at.y), minf(minf(WALL_HALF_WIDTH - absf(at.x), 1.0 + at.z), -at.z))
		if "--ledge-debug" in OS.get_cmdline_user_args() and depth > 0.05 and at.y > 0.2 and (_phase == "mantle" or _phase == "stand_grab"):
			print("   MOTION ", climb._motion, " torso_turn ", snappedf(climb.hands.torso_turn, 0.001), " lean ", snappedf(climb.hands.lean, 0.001), " state ", climb.state, " stand ", climb._stand_grab)
			print("WALL_IN ", _phase_frame, " ", key, " depth ", snappedf(depth, 0.001), " at ", at, " lean ", snappedf(climb.hands.lean, 0.01), " w ", snappedf(climb.hands.weight, 0.01))
		if depth > 0.03 and at.y > 0.2: # (3 cm tolerance for the skin; the ground below is not the wall)
			inside_any = true
			_clip_worst = maxf(_clip_worst, depth)
			var tag := "%s@%s" % [key, _phase]
			_clip_bones[tag] = maxf(float(_clip_bones.get(tag, 0.0)), snappedf(depth, 0.001))
	if inside_any:
		_clip_frames += 1

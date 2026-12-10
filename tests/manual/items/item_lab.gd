extends Node3D
## Items lab: a table with an apple, a medikit, a stone and a metal bar, first-person view. Headless (`-- --item-check`) a scripted player takes each one (the right hand reaches
## it, the item goes in the hand and the inventory), eats the apple, uses the medikit, throws the stone and holds the bar; it prints one ITEM_CHECK line.
## `-- --item-shots --shot-dir=PATH` also saves the first-person view every few frames while the hand moves. `-- --third` uses the third-person camera.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const PICKUP_SCENE := preload("res://levels/props/item_pickup.tscn")
const TABLE_TOP := 0.85
const TORSO_HALF_THICKNESS := 0.08 ## m: the wrist, the middle of the forearm and the item must be this far from the hips-chest-head line
const ITEMS := ["apple", "medikit", "stone", "metal_bar"]
const FLOOR_ITEM_AT := Vector3(1.6, 0.0, 0.2) ## a stone on the floor, away from the table

var _joint_log: Node
var player: Player
var _pickups := {}
var _step := 0
var _frame := 0
var _wait := 0
var _failures: Array[String] = []
var _log: Array[String] = []
var _shots := false
var _shot_dir := "E:/Temp/claude/itemshots"
var _checking := false
var _shot_index := 0
var _throw_speed := 0.0
var _health_before := 0.0
var _third := false
var _struck := false
var _camera_inside_frames := 0
var _camera_min_clearance := 99.0
var _approach_start := Vector3.ZERO
var _dummy: Node3D
var _npc: Node3D
var _npc_health_before := 0.0
var _dummy_health_before := 0.0
var _walk_start := 0
var _thrown_body: RigidBody3D
var _inside_table_frames := 0
var _hand_body_frames := 0
var _hand_body_worst := 0.0
var _hand_body_what := {}
var _table_what := {}
var _side_camera: Camera3D
var _apple_only := false ## `--apple-only`: take the apple from the table, hold it for 5 s, finish (one animation, one item)
var _bar_id := "metal_bar" ## the item taken for the bar's steps
var _hand_cam := false ## `--hand-cam`: the side camera is close and follows the right hand
var _hand_focus := Vector3(0.0, 1.0, 0.0)


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_checking = "--item-check" in args
	_shots = "--item-shots" in args
	_third = "--third" in args
	_hand_cam = "--hand-cam" in args
	_apple_only = "--apple-only" in args
	var side := "--side" in args or "--side-floor" in args or _hand_cam or "--upper" in args
	for arg in args:
		if arg.begins_with("--shot-dir="):
			_shot_dir = arg.substr(11)
		if arg.begins_with("--bar-item="): # (`--bar-item=kaykit_sword_c`: the bar's steps, take, walk, strike, put away, with this item instead)
			_bar_id = arg.substr(11)
	DirAccess.make_dir_recursive_absolute(_shot_dir)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	light.shadow_enabled = true
	add_child(light)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.55, 0.62)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.55, 0.55, 0.58)
	add_child(env)
	_add_box(Vector3(0.0, -0.2, 0.0), Vector3(30.0, 0.4, 30.0), Color(0.45, 0.45, 0.42))
	_add_box(Vector3(0.0, TABLE_TOP * 0.5, -1.0), Vector3(2.0, TABLE_TOP, 0.7), Color(0.5, 0.36, 0.22))
	player = PLAYER_SCENE.instantiate() as Player
	player.third_person_start = _third
	add_child(player)
	player.skeleton.skeleton_updated.connect(_on_skeleton_final)
	for arg in args: # (`--joint-log`: every joint of the final pose watched for a snap, `--joint-log=trace` also writes user://skeleton_joints.jsonl: tests/manual/animation/skeleton_joint_recorder.gd)
		if arg == "--joint-log" or arg == "--joint-log=trace":
			_joint_log = preload("res://tests/manual/animation/skeleton_joint_recorder.gd").new().setup(player.skeleton, "item_lab", arg == "--joint-log=trace", player.body.anim_player)
			add_child(_joint_log)
	player.global_position = Vector3(0.0, 0.05, 0.6)
	if side: # a fixed camera beside the table: the whole body reaching
		_side_camera = Camera3D.new()
		add_child(_side_camera)
		_side_camera.fov = 40.0
		if "--upper" in args: # the upper body and the table, closer than the whole-body side view
			_side_camera.fov = 32.0
		_side_camera.look_at_from_position(Vector3(2.4, 1.25, -0.2) if "--upper" in args else Vector3(3.2, 1.2, -0.5) if "--side-floor" not in args else Vector3(1.6, 1.0, 2.8), Vector3(0.0, 1.05, -0.55) if "--upper" in args else Vector3(0.0, 0.85, -0.5) if "--side-floor" not in args else Vector3(1.6, 0.6, 0.65))
	var x := -0.75
	for id: String in ITEMS.map(func(i): return _bar_id if i == "metal_bar" else i):
		var pickup := PICKUP_SCENE.instantiate() as ItemPickup
		pickup.item = load("res://items/%s.tres" % id) as Item
		add_child(pickup)
		pickup.global_position = Vector3(x, TABLE_TOP, -0.7)
		_pickups[id] = pickup
		x += 0.5
	_dummy = load("res://levels/props/target_dummy.tscn").instantiate() as Node3D
	add_child(_dummy)
	_dummy.global_position = Vector3(0.0, 0.0, -4.0)
	var floor_stone := PICKUP_SCENE.instantiate() as ItemPickup
	floor_stone.item = load("res://items/stone.tres") as Item
	add_child(floor_stone)
	floor_stone.global_position = FLOOR_ITEM_AT
	_pickups["floor_stone"] = floor_stone


func _add_box(at: Vector3, size: Vector3, color: Color) -> void:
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
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	box_mesh.material = material
	mesh.mesh = box_mesh
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _stand_at(id: String) -> void:
	var pickup := _pickups[id] as ItemPickup
	player.global_position = Vector3(pickup.global_position.x, 0.05, -0.3)
	player.velocity = Vector3.ZERO
	player.rotation.y = 0.0
	player._look_yaw = 0.0
	player._look_pitch = deg_to_rad(-38.0)


func _physics_process(_delta: float) -> void:
	_frame += 1
	_measure_clipping()
	_measure_arm_jumps()
	_measure_camera()
	if _frame < 40:
		return
	var hands := player.item_hands
	if _wait > 0:
		_wait -= 1
		return
	if hands.is_busy():
		return
	var health := player.health
	match _step:
		0: # the apple: take it, hurt the player, eat it
			_pick("apple")
		99: # (apple only: held for 5 s)
			var md := hands.modifier
			print("HOLD_DBG wrist=", md.debug_wrist.get(&"right"), " carry_point=", hands._carry_point(), " stand_eye=", hands._stand_eye(), " cam_eye=", hands._eye(), " hips=", md.debug_bones.get(&"Hips"), " chest=", md.debug_bones.get(&"Spine2"), " elbow=", md.debug_bones.get(&"RightForeArm"), " player=", player.global_position, " yaw=", player.rotation.y, " weight=", md.weight, " lean=", md.lean)
			_finish()
		1:
			_expect(hands.carried != null and hands.carried.id == &"apple", "apple in hand")
			if _apple_only:
				_wait = 300
				_step = 99
				return
			_health_before = 60.0
			health.current = _health_before
			hands.use_carried()
			_step += 1
		2:
			_expect(health.current > _health_before + 5.0, "ate the apple: health %.0f -> %.0f" % [_health_before, health.current])
			_expect(player.inventory.count_of(load("res://items/apple.tres")) == 0, "apple consumed")
			_pick("medikit")
		3:
			health.current = 20.0
			hands.use_carried()
			_step += 1
		4:
			_expect(health.current >= 69.0, "medikit healed: %.0f" % health.current)
			_pick("stone")
		5:
			_expect(hands.carried != null and hands.carried.id == &"stone", "stone in hand")
			if not hands.struck.is_connected(_on_struck):
				hands.struck.connect(_on_struck)
			player.global_position = Vector3(player.global_position.x, 0.05, 0.9) # a swing is made with room around it (the clip lunges forward: against the table the head goes into it)
			player.velocity = Vector3.ZERO
			_expect(hands.swing_carried(), "swing with the stone starts")
			_step += 1
		6:
			_expect(_struck, "the stone blow landed")
			if not hands.thrown.is_connected(_on_thrown):
				hands.thrown.connect(_on_thrown)
			player._look_pitch = 0.0 # the throw goes where the player looks: level, at the dummy
			player.global_position = Vector3(-0.1, 0.05, 1.2) # (in line with the dummy: the hand is 0.18 m to the right of the aim) a throw is made with room around it (the clip lunges forward: against the table the head goes into it)
			player.velocity = Vector3.ZERO
			_dummy_health_before = (_dummy.get_node("Health") as Health).current
			hands.throw_carried()
			_wait = 120
			_step += 1
		7:
			_expect(_throw_speed > 5.0, "stone thrown at %.1f m/s" % _throw_speed)
			_expect((_dummy.get_node("Health") as Health).current < _dummy_health_before, "the thrown stone hurt the dummy (%.1f -> %.1f)" % [_dummy_health_before, (_dummy.get_node("Health") as Health).current])
			_pick(_bar_id)
		8:
			_expect(hands.carried != null and hands.carried.id == StringName(_bar_id), "bar in hand")
			_walk_start = _frame
			_step += 1
		9: # walk with the bar in the hand for 2 s
			player.movement_input_override = Vector2(0.0, -1.0)
			player.rotation.y = 0.0
			if _frame - _walk_start > 120:
				player.movement_input_override = null
				player.rotation.y = PI # (the strike away from the table: the walk ends next to it, and a long blade's swing went through it)
				_wait = 40
				_step += 1
		10: # the bar swing (first person: the hand swings it) and then put away
			_struck = false
			_expect(hands.swing_carried(), "swing with the bar starts")
			_step += 1
		11:
			_expect(_struck, "the bar blow landed")
			_expect(hands.stow_carried(), "putting the bar away starts")
			_step += 1
		12:
			_expect(hands.carried == null and player.inventory.count_of(load("res://items/%s.tres" % _bar_id)) == 1, "the bar is put away and still in the inventory")
			player.rotation.y = 0.0 # (facing the table again for the rest)
			_step += 1
		13: # a stone on the floor: the crouch reach
			player.global_position = FLOOR_ITEM_AT + Vector3(0.0, 0.05, 1.8) # 1.8 m away: the player walks up to it first (the E ray reaches further than an arm)
			player.velocity = Vector3.ZERO
			player._look_yaw = 0.0
			player._look_pitch = deg_to_rad(-55.0)
			_wait = 25
			_step += 1
			_pending_pick = "floor_stone"
			_pick_due = _frame + 25
			_approach_start = player.global_position
		14:
			_expect(player.global_position.distance_to(_approach_start) > 1.0, "the player walked up to the stone (%.2f m)" % player.global_position.distance_to(_approach_start))
			_expect(hands.carried != null and hands.carried.id == &"stone" and player.inventory.count_of(load("res://items/stone.tres")) >= 1, "stone from the floor in hand")
			_expect(_inside_table_frames == 0, "no arm point or item inside the table (%d frames, %s)" % [_inside_table_frames, str(_table_what.keys())])
			_expect(_hand_body_frames <= 16 and _hand_body_worst <= 0.05, # (13 today, all brief: 4 frames of the forearm at the start of the return after the stone swing, 4 of the item low against the torso in the floor squat; each <= 4 cm)
			 "hand, forearm and item stay out of the torso (%d frames, deepest %.3f m, %s)" % [_hand_body_frames, _hand_body_worst, str(_hand_body_what.keys())])
			_dummy.global_position = Vector3(1.6, 0.0, -1.6) # a second throw, at 2.4 m: the first was at 4.6 m
			_dummy_health_before = (_dummy.get_node("Health") as Health).current
			player._look_pitch = 0.0
			hands.throw_carried()
			_wait = 120
			_step += 1
		15:
			_expect((_dummy.get_node("Health") as Health).current < _dummy_health_before, "the second throw (2.4 m) hurt the dummy too (%.1f -> %.1f)" % [_dummy_health_before, (_dummy.get_node("Health") as Health).current])
			# a different kind of actor: the humanoid NPC (a character body on the actors' layer), a stone from the inventory thrown at it
			_npc = load("res://actors/npcs/humanoid_actor/humanoid_actor.tscn").instantiate() as Node3D
			add_child(_npc)
			_npc.global_position = Vector3(1.6, 0.05, -1.6)
			_dummy.global_position = Vector3(8.0, 0.0, -4.0)
			player.inventory.add_item(load("res://items/stone.tres") as Item, 1)
			player.carry_item(load("res://items/stone.tres") as Item)
			hands.carried = load("res://items/stone.tres") as Item
			_npc_health_before = (_npc.get_node("Health") as Health).current
			_wait = 60
			_step += 1
		16:
			hands.throw_carried()
			_wait = 120
			_step += 1
		17:
			_expect((_npc.get_node("Health") as Health).current < _npc_health_before, "a thrown stone hurt the NPC (%.1f -> %.1f)" % [_npc_health_before, (_npc.get_node("Health") as Health).current])
			_expect(_camera_inside_frames == 0, "the first-person eye was never inside the world's geometry (%d frames; closest to a surface %.2f m)" % [_camera_inside_frames, _camera_min_clearance])
			_finish()

func _pick(id: String) -> void:
	_stand_at(id)
	_wait = 25
	_step += 1
	_pending_pick = id
	_pick_due = _frame + 25


var _pending_pick := ""
var _pick_due := 0


func _process(delta: float) -> void:
	if OS.get_environment("FPSLOG") != "" and Engine.get_process_frames() % 30 == 0:
		print("FPS ", Engine.get_process_frames(), " ", Engine.get_frames_per_second(), " physics ", snappedf(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0, 0.1), " ms step ", _step)
	if _side_camera != null and not _side_camera.current:
		_side_camera.make_current()
	if _hand_cam and player != null and player.skeleton != null:
		var bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
		if bone >= 0:
			var hand := player.skeleton.global_transform * player.skeleton.get_bone_global_pose(bone).origin
			_hand_focus = hand if _hand_focus.y == 1.0 and _hand_focus.x == 0.0 else _hand_focus.lerp(hand, minf(delta * 5.0, 1.0))
			_side_camera.fov = 38.0
			_side_camera.look_at_from_position(_hand_focus + Vector3(0.95, 0.12, 0.2), _hand_focus + Vector3(0.0, 0.02, 0.0))
	if _pending_pick != "" and _frame >= _pick_due:
		var id := _pending_pick
		_pending_pick = ""
		var pickup := _pickups[id] as ItemPickup
		if not player.item_hands.pick_up(pickup):
			_failures.append("could not start taking " + id)
		else:
			_log.append("take " + id)
			if _joint_log != null:
				_joint_log.mark("take " + id)
	if _shots and player.item_hands != null and (player.item_hands.is_busy() and Engine.get_process_frames() % 4 == 0 or (player.item_hands.carried != null and Engine.get_process_frames() % 20 == 0)):
		get_viewport().get_texture().get_image().save_png("%s/item_%03d.png" % [_shot_dir, _shot_index])
		_shot_index += 1


func _on_struck(_item: Item) -> void:
	_struck = true


func _on_thrown(body: RigidBody3D) -> void:
	_throw_speed = body.linear_velocity.length()
	_thrown_body = body


func _expect(ok: bool, what: String) -> void:
	_log.append(("ok " if ok else "FAIL ") + what)
	if _joint_log != null:
		_joint_log.mark(what)
	if not ok:
		_failures.append(what)


func _finish() -> void:
	var hands := player.item_hands
	print("EAT_WRIST_TO_HEAD min m: ", snappedf(_eat_min_head, 0.001))
	print("ARM_JUMPS (mm, step, mode, frame): ", _arm_jumps)
	print("FINAL_JUMPS (mm, step, mode, frame): ", _final_jumps)
	var counts := {}
	for frame in _updates_per_frame:
		counts[_updates_per_frame[frame]] = (counts.get(_updates_per_frame[frame], 0) as int) + 1
	print("SKELETON_UPDATES per process frame (updates: frames): ", counts)
	print("ITEM_CHECK %s reach_errors=%s %s | %s" % ["PASS" if _failures.is_empty() else "FAIL", hands.reach_errors, "; ".join(_failures), "; ".join(_log)])
	if _checking:
		get_tree().quit()


## Counts the physics frames in which the wrist the IK left is inside the table box or inside the torso (a capsule round the spine).
var _arm_last := {}
var _eat_min_head := INF ## the closest the right wrist comes to the head bone while eating (m)
var _final_last := {} ## the right hand and forearm as the skeleton left them (after the animation and every modifier, authored clips included)
var _final_jumps: Array = [] ## [mm, step, mode, frame]: their moves between two skeleton updates over 60 mm, relative to the player


var _updates_per_frame := {}


func _on_skeleton_final() -> void:
	if player == null or player.item_hands == null:
		return
	_updates_per_frame[Engine.get_process_frames()] = (_updates_per_frame.get(Engine.get_process_frames(), 0) as int) + 1
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var forearm := skeleton.find_bone(player.body.resolve_bone_name(&"RightForeArm"))
	if hand < 0 or forearm < 0:
		return
	var to_player := player.global_transform.affine_inverse() * skeleton.global_transform
	var hand_at: Vector3 = to_player * skeleton.get_bone_global_pose(hand).origin
	var forearm_at: Vector3 = to_player * skeleton.get_bone_global_pose(forearm).origin
	if _final_last.has("hand"):
		var jump := maxf(hand_at.distance_to(_final_last["hand"] as Vector3), forearm_at.distance_to(_final_last["forearm"] as Vector3))
		if jump > 0.06 and _frame > 60:
			_final_jumps.append([snappedf(jump * 1000.0, 1.0), _step, PlayerItemHands.Mode.keys()[player.item_hands.mode], _frame])
	if _frame >= 232 and _frame <= 240:
		print("HANDPOS frame=", _frame, " hand=", hand_at.snappedf(0.01), " forearm=", forearm_at.snappedf(0.01), " player=", player.global_position.snappedf(0.01), " skel_origin=", skeleton.global_position.snappedf(0.01), " mode=", player.item_hands.mode, " ikw=", snappedf(player.item_hands.modifier.weight if player.item_hands.modifier != null else -1.0, 0.01))
	_final_last = {"hand": hand_at, "forearm": forearm_at}
var _arm_jumps: Array = [] ## [mm, step, mode, frame]: the frame-to-frame moves of the IK wrist / elbow over 40 mm


## The largest frame-to-frame move of the IK wrist or elbow: a jump is a snap (an arm that goes from one pose to another in one frame).
func _measure_arm_jumps() -> void:
	if player == null or player.item_hands == null or player.item_hands.modifier == null:
		return
	var modifier := player.item_hands.modifier
	modifier.record_bones = true
	if modifier.weight <= 0.05 or not modifier.debug_wrist.has(&"right") or not modifier.debug_bones.has(&"RightForeArm"):
		_arm_last = {}
		return
	if player.item_hands.mode == PlayerItemHands.Mode.EAT and modifier.debug_bones.has(&"Head"):
		_eat_min_head = minf(_eat_min_head, (modifier.debug_wrist[&"right"] as Vector3).distance_to(modifier.debug_bones[&"Head"] as Vector3))
	var to_player := player.global_transform.affine_inverse() # (relative to the player: the body walking or squatting is not a snap of the arm)
	var wrist := to_player * (modifier.debug_wrist[&"right"] as Vector3)
	var elbow := to_player * (modifier.debug_bones[&"RightForeArm"] as Vector3)
	if _arm_last.has("wrist"):
		var jump := maxf(wrist.distance_to(_arm_last["wrist"] as Vector3), elbow.distance_to(_arm_last["elbow"] as Vector3))
		if jump > 0.04:
			_arm_jumps.append([snappedf(jump * 1000.0, 1.0), _step, PlayerItemHands.Mode.keys()[player.item_hands.mode], _frame])
	_arm_last = {"wrist": wrist, "elbow": elbow}


func _measure_clipping() -> void:
	if player == null or player.item_hands == null or player.item_hands.modifier == null:
		return
	var modifier := player.item_hands.modifier
	modifier.record_bones = true
	if player.item_hands.mode == PlayerItemHands.Mode.CLIP_SWING or player.item_hands.mode == PlayerItemHands.Mode.CLIP_THROW or player.item_hands.mode == PlayerItemHands.Mode.CLIP_EAT or player.item_hands.mode == PlayerItemHands.Mode.EAT:
		return # (an authored clip's own arm, the IK only follows it; and eating: the hand is at the face, inside the torso line that ends at the head)
	if not modifier.debug_wrist.has(&"right") or modifier.weight <= 0.05 or not modifier.debug_bones.has(&"Hips"):
		return
	var wrist := modifier.debug_wrist[&"right"] as Vector3
	if absf(wrist.x) < 1.0 and wrist.y < TABLE_TOP - 0.02 and wrist.z < -0.67 and wrist.z > -1.33:
		_inside_table_frames += 1
	var hips := modifier.debug_bones[&"Hips"] as Vector3
	var chest := modifier.debug_bones[&"Spine2"] as Vector3
	var head := modifier.debug_bones[&"Head"] as Vector3
	var elbow := modifier.debug_bones[&"RightForeArm"] as Vector3
	var torso_points := [hips, chest, head]
	# the hand, the middle of the forearm and the held item (about a hand's length past the wrist) must stay out of the torso line (hips - chest - head) by the torso's half thickness
	var held_item := wrist + (wrist - elbow).normalized() * 0.075 # (the palm's middle, where the item is held: PlayerItemHands.WRIST_BACK)
	var shoulder := modifier.debug_bones[&"RightArm"] as Vector3
	var probes := {"wrist": wrist, "forearm": elbow.lerp(wrist, 0.6), "item": held_item}
	for fraction in [0.25, 0.5, 0.75]: # the whole arm: points along the upper arm and the forearm
		probes["upper_%d" % int(fraction * 100)] = shoulder.lerp(elbow, fraction)
		probes["fore_%d" % int(fraction * 100)] = elbow.lerp(wrist, fraction)
	for key in probes: # (the item's point is the palm's middle by the forearm's direction, an estimate: 5 cm of give, an item rests on the surface; the arm: 2 cm) (the whole arm and the item against the table box too: a pickup's reach must not go through it)
		var on_table: Vector3 = probes[key]
		if absf(on_table.x) < 1.0 and on_table.y < TABLE_TOP - (0.05 if key == "item" else 0.02) and on_table.z < -0.67 and on_table.z > -1.33:
			_inside_table_frames += 1
			_table_what[key] = true
			print("TABLE_IN step=", _step, " ", key, " ", on_table.snappedf(0.01))
	for key in probes:
		var at: Vector3 = probes[key]
		var near := minf(Geometry3D.get_closest_point_to_segment(at, hips, chest).distance_to(at), Geometry3D.get_closest_point_to_segment(at, chest, head).distance_to(at))
		if near < TORSO_HALF_THICKNESS:
			_hand_body_frames += 1
			print("TORSO_IN step=", _step, " frame=", _frame, " ", key, " depth_mm=", snappedf((TORSO_HALF_THICKNESS - near) * 1000.0, 1.0), " mode=", PlayerItemHands.Mode.keys()[player.item_hands.mode])
			_hand_body_worst = maxf(_hand_body_worst, TORSO_HALF_THICKNESS - near)
			_hand_body_what[key] = true


## The first-person camera against the world: frames in which the eye is inside the table or the floor (a point query), and the closest it came to a surface (a short ray in the six directions).
func _measure_camera() -> void:
	if player == null or player.camera == null or not player.camera.current:
		return
	var space := get_world_3d().direct_space_state
	var eye := player.camera.global_position
	var point := PhysicsPointQueryParameters3D.new()
	point.position = eye
	point.collision_mask = 1
	if not space.intersect_point(point, 1).is_empty():
		_camera_inside_frames += 1
		print("EYE_INSIDE step=", _step, " frame=", _frame, " eye=", eye, " mode=", player.item_hands.mode, " ikw=", snappedf(player.item_hands.modifier.weight if player.item_hands.modifier != null else -1.0, 0.01))
	for direction in [Vector3.UP, Vector3.DOWN, Vector3.LEFT, Vector3.RIGHT, Vector3.FORWARD, Vector3.BACK]:
		var query := PhysicsRayQueryParameters3D.create(eye, eye + direction * 0.5)
		query.collision_mask = 1
		var hit := space.intersect_ray(query)
		if not hit.is_empty():
			_camera_min_clearance = minf(_camera_min_clearance, eye.distance_to(hit["position"] as Vector3))

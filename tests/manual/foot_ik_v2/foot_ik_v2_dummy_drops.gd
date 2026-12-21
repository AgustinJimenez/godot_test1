extends Node3D
## The dummy drops of the IK v2 lab (a node the lab adds at x = 100, z = 70, far from the foot IK lanes: it only acts when the character is within 40 m): four stations where a dummy
## character falls again and again to show the ragdoll: down a staircase, down a ramp, off a 3 m ledge, off a 5.5 m tower. Each dummy is a real Player (the stock
## character, no input, its camera and HUD off); it stands for a moment, is shoved (Player.stun: the ragdoll starts with an impulse), lies for a few seconds, gets up
## (PlayerGetUpModifier) and is put back at its start to do it again.
## Live: `godot --path . res://tests/manual/playground/general_playground.tscn -- --spawn=dummies` puts the character in front of the stations (or walk to x = 100, z = 60).
## Check: `godot --headless --fixed-fps 60 --quit-after 3000 --path . res://tests/manual/playground/general_playground.tscn -- --dummy-check` (DUMMY_RESULT PASS / FAIL):
## every dummy got knocked down and got up at least once, no NaN, no body faster than MAX_BODY_SPEED, no dummy below the floor.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const STUN_SECONDS := 4.5
const STAND_SECONDS := 1.4 ## the dummy stands here before the shove
const REST_SECONDS := 1.5 ## ... and after it has stood up again (Player.got_up), before it is put back: it waits on idle
const MAX_BODY_SPEED := 30.0 ## m/s: the 5.5 m tower makes about 10 m/s on landing; faster is an explosion
const CHECK_FRAMES := 2700
const STATION_SPACING := 7.0

var checking := false
## The lab character: a fall only starts while it is within `active_radius` of the stations (a ragdoll costs a lot of physics, and these are far out of the way). Null = always (the checks).
var watch: Node3D
var active_radius := 40.0
var character := "" ## the saved human character the dummies are built as (the lab's own player's); empty = the stock character
var _stations: Array[Dictionary] = []
var _frame := 0
var _nan := false
var _fastest := 0.0
var _lowest := INF
var _verdict := ""
var _label: Label


## Build one lane / station per frame instead of all in `_ready` (the playground opens at once and the dummies appear over the next seconds; the checks build everything first).
var staggered := false


func _stagger() -> void:
	if staggered and is_inside_tree():
		await get_tree().create_timer(0.35).timeout # (a pause between dummies: each one takes a moment to build, so the hitches are spread out and play runs smoothly between them)


func _ready() -> void:
	_add_hud()
	await _stagger()
	_add_stairs(0)
	await _stagger()
	_add_ramp(1)
	await _stagger()
	_add_ledge(2, 3.0)
	await _stagger()
	_add_ledge(3, 5.5)


func _add_hud() -> void:
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(16.0, 128.0)
	_label.add_theme_font_size_override("font_size", 20)
	_label.add_theme_color_override("font_color", Color(0.6, 0.95, 1.0))
	_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_label.add_theme_constant_override("outline_size", 5)
	layer.add_child(_label)
	add_child(layer)


func _box(p_size: Vector3, p_position: Vector3, p_color: Color, p_rotation := Vector3.ZERO) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = p_size
	shape.shape = box
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = p_size
	mesh.mesh = box_mesh
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	mesh.material_override = material
	body.add_child(mesh)
	body.position = p_position
	body.rotation = p_rotation
	add_child(body)


## Every station falls towards +z; the dummy starts on the high end facing +z (a Player faces -z at yaw 0, so yaw 180).
func _station(p_index: int, p_start: Vector3, p_push: float, p_name: String) -> void:
	var origin := Vector3(float(p_index) * STATION_SPACING, 0.0, 0.0)
	var profile_before: String = PlayerProfile.human_character
	PlayerBody.set_share_clips(true) # (the dummies of one character share their clips)
	HumanAvatar.set_build_without_head_hair(true) # (16 dummies with strand hair cost seconds per frame)
	PlayerProfile.human_character = character # (the body builds its avatar from the profile when it is ready, i.e. when it is added below)
	var dummy := PLAYER_SCENE.instantiate() as Player
	dummy.get_node("Body").simulate_avatar_cloth = false # (four simulated cloths would cost more than the lab can spare)
	dummy.third_person_start = false # (or its third-person camera would take the view from the lab character)
	# (add_child below builds the avatar)
	var view_camera := get_viewport().get_camera_3d() # (a dummy built later must not take the view from the lab character)
	add_child(dummy)
	PlayerProfile.human_character = profile_before
	HumanAvatar.set_build_without_head_hair(false)
	PlayerBody.set_share_clips(false)
	dummy.camera.current = false
	dummy.debug_cam.current = false
	if view_camera != null and is_instance_valid(view_camera):
		view_camera.make_current()
	dummy.hud.visible = false
	dummy.movement_input_override = Vector2.ZERO
	dummy.set_process_input(false)
	dummy.set_process_unhandled_input(false)
	var entry := {"dummy": dummy, "start": global_position + origin + p_start, "push": p_push, "name": p_name, "state": "stand", "timer": STAND_SECONDS + float(p_index) * 0.7,
			"stuns": 0, "recoveries": 0, "lowest": INF, "travel": 0.0}
	dummy.stunned.connect(func(_impulse: Vector3) -> void: entry["stuns"] += 1)
	dummy.recovered_from_stun.connect(func() -> void:
		entry["recoveries"] += 1
		entry["state"] = "getting_up"
		entry["timer"] = 99.0)
	dummy.got_up.connect(func() -> void:
		entry["state"] = "rest"
		entry["timer"] = REST_SECONDS)
	_stations.append(entry)
	_reset(entry)


func _reset(p_entry: Dictionary) -> void:
	var dummy: Player = p_entry["dummy"]
	dummy.global_position = p_entry["start"]
	dummy.rotation = Vector3(0.0, PI, 0.0)
	dummy.velocity = Vector3.ZERO
	p_entry["state"] = "stand"
	p_entry["timer"] = STAND_SECONDS


func _add_stairs(p_index: int) -> void:
	var x := float(p_index) * STATION_SPACING
	var top := 1.8
	_box(Vector3(3.0, top, 2.6), Vector3(x, top * 0.5, -1.3), Color(0.5, 0.52, 0.6))
	for step in 10: # 10 steps 0.18 m high, 0.32 m deep
		var height := top - 0.18 * float(step + 1)
		_box(Vector3(3.0, maxf(height, 0.02), 0.32), Vector3(x, maxf(height, 0.02) * 0.5, 0.16 + 0.32 * float(step)), Color(0.5, 0.52, 0.6) if step % 2 == 0 else Color(0.44, 0.46, 0.54))
	_station(p_index, Vector3(0.0, top + 0.05, -0.35), 330.0, "stairs")


func _add_ramp(p_index: int) -> void:
	var x := float(p_index) * STATION_SPACING
	var angle := deg_to_rad(32.0)
	var run := 7.0
	var top := run * sin(angle)
	_box(Vector3(3.0, top, 2.6), Vector3(x, top * 0.5, -1.3), Color(0.55, 0.5, 0.6))
	_box(Vector3(3.0, 0.3, run), Vector3(x, top * 0.5 - 0.15 * cos(angle), run * 0.5 * cos(angle)), Color(0.6, 0.55, 0.65), Vector3(angle, 0.0, 0.0))
	_station(p_index, Vector3(0.0, top + 0.05, -0.35), 420.0, "ramp")


func _add_ledge(p_index: int, p_height: float) -> void:
	var x := float(p_index) * STATION_SPACING
	_box(Vector3(3.0, p_height, 3.0), Vector3(x, p_height * 0.5, -1.5), Color(0.5, 0.58, 0.55) if p_height < 4.0 else Color(0.58, 0.5, 0.5))
	_station(p_index, Vector3(0.0, p_height + 0.05, -0.6), 240.0, "ledge %.1f m" % p_height)


func _physics_process(p_delta: float) -> void:
	_update_view_camera()
	_frame += 1
	var text := PackedStringArray()
	for entry: Dictionary in _stations:
		var dummy: Player = entry["dummy"]
		entry["timer"] = float(entry["timer"]) - p_delta
		match entry["state"]:
			"stand":
				if float(entry["timer"]) <= 0.0 and _watched_near():
					dummy.stun(Vector3(0.0, 40.0, float(entry["push"])), STUN_SECONDS)
					entry["state"] = "down"
			"rest":
				if float(entry["timer"]) <= 0.0:
					_reset(entry)
		_measure(dummy)
		entry["lowest"] = minf(float(entry["lowest"]), dummy.global_position.y)
		entry["travel"] = maxf(float(entry["travel"]), Vector2(dummy.global_position.x - (entry["start"] as Vector3).x, dummy.global_position.z - (entry["start"] as Vector3).z).length())
		text.append("%s %d/%d" % [entry["name"], entry["recoveries"], entry["stuns"]])
	_label.text = "DUMMY DROPS (x = 100, z = 70)   falls (got up / knocked down): " + "   ".join(text)
	if checking:
		_judge()


## Switched off while the character is far (the lab calls this): the dummies stop animating, running their foot IK and falling (they stay in place, drawn, so the station can be looked at from far).
func set_active(p_on: bool) -> void:
	process_mode = Node.PROCESS_MODE_INHERIT if p_on else Node.PROCESS_MODE_DISABLED
	(_label.get_parent() as CanvasLayer).visible = p_on


## A fall is going on (the station is not switched off in the middle of one).
func is_busy() -> bool:
	for entry: Dictionary in _stations:
		if (entry["dummy"] as Player).is_stunned() or String(entry["state"]) == "down":
			return true
	return false


func _watched_near(p_margin := 0.0) -> bool:
	return watch == null or watch.global_position.distance_to(global_position + Vector3(10.5, 0.0, 0.0)) <= active_radius + p_margin


func _measure(p_dummy: Player) -> void:
	if not p_dummy.global_position.is_finite():
		_nan = true
		return
	_lowest = minf(_lowest, p_dummy.global_position.y)
	if p_dummy._ragdoll != null and p_dummy._ragdoll.is_active():
		for bone_name: String in p_dummy._ragdoll.bodies:
			var ragdoll_body: PhysicalBone3D = p_dummy._ragdoll.bodies[bone_name]
			if not ragdoll_body.global_position.is_finite():
				_nan = true
				return
			_fastest = maxf(_fastest, ragdoll_body.linear_velocity.length())


func _judge() -> void:
	if _verdict != "" or _frame < CHECK_FRAMES:
		return
	var problems: PackedStringArray = []
	for entry: Dictionary in _stations:
		if float(entry["lowest"]) > 0.3 * (entry["start"] as Vector3).y or float(entry["travel"]) < 0.8: # (the dummy must really come down from its station, at least 70% of its start height: it once stood far from the stations and the check passed; the ramp ends in a lip a dummy can rest on)
			problems.append("%s: the dummy did not fall from its station (lowest y %.2f, travelled %.2f m)" % [entry["name"], entry["lowest"], entry["travel"]])
		if int(entry["recoveries"]) < 1:
			problems.append("%s: knocked down %d, got up %d" % [entry["name"], entry["stuns"], entry["recoveries"]])
	if _nan:
		problems.append("NaN")
	if _fastest > MAX_BODY_SPEED:
		problems.append("explosion %.1f m/s" % _fastest)
	if _lowest < -1.0:
		problems.append("a dummy went through the floor (y=%.1f)" % _lowest)
	_verdict = "PASS" if problems.is_empty() else "FAIL"
	print("DUMMY_DETAIL fastest_body=%.1f m/s lowest=%.2f" % [_fastest, _lowest])
	print("DUMMY_RESULT %s %s" % [_verdict, "; ".join(problems)])
	get_tree().quit(0 if problems.is_empty() else 1)


## `-- --dummy-shots --spawn=dummies`: saves PNGs of the lab view (E:/Temp/claude/ikvideo/dummy_drops_N.png) at some frames (run windowed with --fixed-fps 60).

const SHOT_FRAMES := [100, 120, 140, 170, 210, 260, 330]


func _process(_delta: float) -> void:
	if not "--dummy-shots" in OS.get_cmdline_user_args():
		return
	if _frame in SHOT_FRAMES:
		get_viewport().get_texture().get_image().save_png("E:/Temp/claude/ikvideo/dummy_drops_%d.png" % _frame)
		if _frame == SHOT_FRAMES[-1]:
			get_tree().quit()


## `-- --dummy-cam`: a camera of its own looks at the four stations from the south (the lab's camera follows the lab character and shows the falls too small), for the recordings.
var _view_camera: Camera3D


func _update_view_camera() -> void:
	if not "--dummy-cam" in OS.get_cmdline_user_args():
		return
	if _view_camera == null:
		_view_camera = Camera3D.new()
		_view_camera.top_level = true
		_view_camera.fov = 62.0
		add_child(_view_camera)
		_view_camera.global_position = global_position + Vector3(10.5, 3.2, 17.0)
		_view_camera.look_at(global_position + Vector3(10.5, 1.8, 3.0))
	_view_camera.make_current()

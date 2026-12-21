extends Node3D
## The hit reactions of the IK v2 lab (a node the lab adds at x = 14, z = -40): how the ragdoll reacts to being hit at different speeds and to being thrown into things.
## LANES: five dummy characters stand side by side (facing -z); a box comes at each one along +z, at 1.5, 3, 5, 8 and 12 m/s (the boxes start at different distances so all five arrive
## together, to compare). A hit is Player.stun with an impulse proportional to the box's speed. Every CYCLE seconds the dummies are put back and the boxes come again.
## CARS (x = +30): three cars hit three dummies at 5, 10 and 18 m/s (18, 36, 65 km/h): heavy, low, they lift the body onto the bonnet's line and throw it.
## BRUTES (x = +48): a big enemy (2.6 m tall): two charge a dummy at 4 and 8 m/s (a shoulder charge), a third stands in front of its dummy and swings an arm sideways at the head height.
## LAUNCH PAD (x = +16): a round pad; whoever stands on it for CHARGE seconds (it glows) is thrown away towards +z, into a heap of crates and a wall. Works for the lab's character too.
## Live: `godot --path . res://tests/manual/playground/general_playground.tscn -- --spawn=hits` (or walk to x = 100, z = 10; it only acts when the character is within 70 m).
## Check: `... -- --hit-check` (HIT_RESULT PASS / FAIL): every lane's dummy knocked down and up again, the faster the box the farther the dummy goes (never much less than a slower one),
## the pad throws its dummy at least 3 m, no NaN, no body above MAX_BODY_SPEED, nothing under the floor. `--hit-cam=lanes|cars|brutes|pad` = a camera of its own (for the recordings).

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const SPEEDS: Array[float] = [1.5, 3.0, 5.0, 8.0, 12.0]
const CAR_SPEEDS: Array[float] = [5.0, 10.0, 18.0]
const BRUTE_SPEEDS: Array[float] = [4.0, 8.0]
const CAR_X := 30.0
const BRUTE_X := 48.0
const SWING_SECONDS := 0.5 ## the brute's arm turns 160 degrees (100 degrees out to 60 degrees across) in this time; it passes straight ahead at HIT_TIME
const ARM_REACH := 1.5
const LANE_SPACING := 3.0
const HIT_TIME := 1.8 ## s after the start of a cycle at which every box reaches its dummy
const CYCLE := 10.5
const IMPULSE_PER_MS := 45.0 ## N s per m/s of the box (a ~45 kg moving mass)
const LIFT_BASE := 30.0
const LIFT_PER_MS := 4.0
const PAD_X := 16.0
const CHARGE := 1.2 ## s on the pad before it throws
const LAUNCH := Vector3(0.0, 450.0, 900.0) ## N s: up and towards +z (the crates)
const MAX_BODY_SPEED := 35.0
const CHECK_FRAMES := 1500
const MIN_PAD_TRAVEL := 3.0
const MONOTONIC_SLACK := 0.5 ## m a faster hit may fall short of a slower one (the bodies land differently)

var checking := false
## The lab character: the hits only run while it is within `active_radius` of the stations (a ragdoll costs a lot of physics, and these are far out of the way). Null = always (the checks).
var watch: Node3D
var active_radius := 70.0
var character := "" ## the saved human character the dummies are built as; empty = the stock character
var _lanes: Array[Dictionary] = []
var _pad := {}
var _crates: Array[Dictionary] = []
var _cycle_t := 0.0
var _started := false ## the cycle has run: a contact before that is the hitters and dummies being built on top of each other, not a hit
var _frame := 0
var _nan := false
var _fastest := 0.0
var _lowest := INF
var _verdict := ""
var _label: Label
var _view_camera: Camera3D


## Build one lane / station per frame instead of all in `_ready` (the playground opens at once and the dummies appear over the next seconds; the checks build everything first).
var staggered := false


func _stagger() -> void:
	if staggered and is_inside_tree():
		await get_tree().create_timer(0.35).timeout # (a pause between dummies: each one takes a moment to build, so the hitches are spread out and play runs smoothly between them)


func _ready() -> void:
	_add_hud()
	for index in SPEEDS.size():
		await _stagger()
		_add_lane("box", (float(index) - float(SPEEDS.size() - 1) * 0.5) * LANE_SPACING, SPEEDS[index])
	for index in CAR_SPEEDS.size():
		await _stagger()
		_add_lane("car", CAR_X + (float(index) - 1.0) * 5.0, CAR_SPEEDS[index])
	for index in BRUTE_SPEEDS.size():
		await _stagger()
		_add_lane("brute", BRUTE_X + (float(index) - 1.0) * 5.0, BRUTE_SPEEDS[index])
	await _stagger()
	_add_lane("swing", BRUTE_X + 5.0, 0.0)
	_add_pad()


func _add_hud() -> void:
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(16.0, 160.0)
	_label.add_theme_font_size_override("font_size", 20)
	_label.add_theme_color_override("font_color", Color(1.0, 0.8, 0.6))
	_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_label.add_theme_constant_override("outline_size", 5)
	layer.add_child(_label)
	add_child(layer)


func _static_box(p_size: Vector3, p_position: Vector3, p_color: Color) -> StaticBody3D:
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
	add_child(body)
	return body


func _text3d(p_text: String, p_position: Vector3, p_color: Color) -> void:
	var label := Label3D.new()
	label.text = p_text
	label.font_size = 56
	label.pixel_size = 0.006
	label.modulate = p_color
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.position = p_position
	add_child(label)


func _make_dummy(p_start: Vector3) -> Player:
	var profile_before: String = PlayerProfile.human_character
	PlayerBody.set_share_clips(true) # (the dummies of one character share their clips)
	HumanAvatar.set_build_without_head_hair(true) # (16 dummies with strand hair cost seconds per frame)
	PlayerProfile.human_character = character # (the body builds its avatar from the profile when it is ready, i.e. when it is added below)
	var dummy := PLAYER_SCENE.instantiate() as Player
	dummy.get_node("Body").simulate_avatar_cloth = false
	dummy.third_person_start = false # (or its camera would take the view from the lab character)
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
	dummy.global_position = global_position + p_start
	dummy.rotation = Vector3.ZERO # (faces -z: towards the boxes)
	return dummy


func _mesh_box(p_parent: Node3D, p_size: Vector3, p_position: Vector3, p_color: Color) -> MeshInstance3D:
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = p_size
	mesh.mesh = box_mesh
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	mesh.material_override = material
	mesh.position = p_position
	p_parent.add_child(mesh)
	return mesh


func _car_visual(p_parent: Node3D) -> void:
	_mesh_box(p_parent, Vector3(1.8, 0.7, 4.2), Vector3(0.0, 0.7, 0.0), Color(0.75, 0.1, 0.1))
	_mesh_box(p_parent, Vector3(1.6, 0.6, 2.0), Vector3(0.0, 1.3, -0.3), Color(0.55, 0.7, 0.85))
	_mesh_box(p_parent, Vector3(1.5, 0.15, 0.1), Vector3(0.0, 0.8, 2.1), Color(1.0, 1.0, 0.7)) # (the headlights, at the front: +z)
	for wheel_x in [-0.95, 0.95]:
		for wheel_z in [-1.4, 1.4]:
			var wheel := MeshInstance3D.new()
			var cylinder := CylinderMesh.new()
			cylinder.top_radius = 0.35
			cylinder.bottom_radius = 0.35
			cylinder.height = 0.25
			wheel.mesh = cylinder
			wheel.rotation_degrees.z = 90.0
			wheel.position = Vector3(wheel_x, 0.35, wheel_z)
			p_parent.add_child(wheel)


func _brute_visual(p_parent: Node3D, p_color: Color) -> void: # 2.6 m tall, faces +z
	_mesh_box(p_parent, Vector3(1.3, 1.1, 0.7), Vector3(0.0, 1.75, 0.0), p_color)
	_mesh_box(p_parent, Vector3(0.6, 0.55, 0.55), Vector3(0.0, 2.55, 0.05), p_color.lightened(0.15))
	_mesh_box(p_parent, Vector3(0.4, 1.2, 0.45), Vector3(-0.35, 0.6, 0.0), p_color.darkened(0.2))
	_mesh_box(p_parent, Vector3(0.4, 1.2, 0.45), Vector3(0.35, 0.6, 0.0), p_color.darkened(0.2))
	_mesh_box(p_parent, Vector3(0.38, 1.0, 0.38), Vector3(0.9, 1.7, 0.1), p_color.lightened(0.05)) # (the far arm hangs)


## kinds: "box" (a box), "car", "brute" (a charging big enemy), "swing" (a big enemy standing in front of its dummy that swings an arm; its speed is the fist's, about 8 m/s).
func _add_lane(p_kind: String, p_x: float, p_speed: float) -> void:
	var dummy := _make_dummy(Vector3(p_x, 0.3, 0.0))
	var body := AnimatableBody3D.new()
	body.sync_to_physics = true
	var shapes: Array[CollisionShape3D] = []
	var area := Area3D.new() # a little bigger than what hits: the hit
	area.collision_mask = 2
	var title := ""
	var config := {"impulse_per_ms": IMPULSE_PER_MS, "lift_base": LIFT_BASE, "lift_per_ms": LIFT_PER_MS, "direction": Vector3(0.0, 0.0, 1.0), "stun": 0.0, "offset_z": 0.0}
	var shape := CollisionShape3D.new()
	var area_shape := CollisionShape3D.new()
	match p_kind:
		"box":
			var box := BoxShape3D.new()
			box.size = Vector3(0.9, 0.9, 0.9)
			shape.shape = box
			var area_box := BoxShape3D.new()
			area_box.size = box.size + Vector3(0.2, 0.2, 0.2)
			area_shape.shape = area_box
			_mesh_box(body, box.size, Vector3.ZERO, Color(0.95, 0.5, 0.1).lerp(Color(0.85, 0.1, 0.1), clampf(p_speed / 12.0, 0.0, 1.0)))
			body.position = Vector3(p_x, 0.45, 0.0)
			title = "%.1f m/s" % p_speed
		"car":
			var box := BoxShape3D.new()
			box.size = Vector3(1.8, 1.0, 4.2)
			shape.shape = box
			shape.position = Vector3(0.0, 0.7, 0.0)
			var area_box := BoxShape3D.new()
			area_box.size = box.size + Vector3(0.3, 0.2, 0.3)
			area_shape.shape = area_box
			area_shape.position = shape.position
			_car_visual(body)
			body.position = Vector3(p_x, 0.0, 0.0)
			config["impulse_per_ms"] = 70.0
			config["lift_base"] = 60.0
			config["lift_per_ms"] = 8.0
			config["offset_z"] = -2.1 # (the body's centre is half a car behind its bumper)
			title = "CAR %.0f km/h" % (p_speed * 3.6)
		"brute":
			var capsule := CapsuleShape3D.new()
			capsule.radius = 0.55
			capsule.height = 2.5
			shape.shape = capsule
			shape.position = Vector3(0.0, 1.25, 0.0)
			var area_capsule := CapsuleShape3D.new()
			area_capsule.radius = 0.75
			area_capsule.height = 2.6
			area_shape.shape = area_capsule
			area_shape.position = shape.position
			_brute_visual(body, Color(0.35, 0.45, 0.3))
			body.position = Vector3(p_x, 0.0, 0.0)
			config["impulse_per_ms"] = 80.0
			config["lift_base"] = 70.0
			config["lift_per_ms"] = 10.0
			config["offset_z"] = -0.7
			title = "BRUTE charge %.0f m/s" % p_speed
		_: # "swing"
			var capsule := CapsuleShape3D.new()
			capsule.radius = 0.55
			capsule.height = 2.5
			shape.shape = capsule
			shape.position = Vector3(0.0, 1.25, 0.0)
			_brute_visual(body, Color(0.5, 0.3, 0.3))
			body.rotation.y = deg_to_rad(-90.0) # (faces -x: the dummy is at its left; the fist throws it along +z, the way every hit goes)
			body.position = Vector3(p_x + 1.7, 0.0, 0.0)
			var arm := Node3D.new() # the arm: pivots at the shoulder, turns about y; its area is the fist
			arm.name = "Arm"
			arm.position = Vector3(0.0, 2.0, 0.0)
			_mesh_box(arm, Vector3(0.4, 0.4, ARM_REACH), Vector3(0.0, 0.0, ARM_REACH * 0.5), Color(0.6, 0.35, 0.35))
			var fist_box := BoxShape3D.new()
			fist_box.size = Vector3(0.7, 0.9, 0.8)
			area_shape.shape = fist_box
			area_shape.position = Vector3(0.0, -0.2, ARM_REACH - 0.1)
			arm.add_child(area)
			body.add_child(arm)
			config["impulse_per_ms"] = 60.0
			config["lift_base"] = 100.0
			config["lift_per_ms"] = 0.0
			config["direction"] = Vector3(0.0, 0.0, 1.0)
			title = "BRUTE swings an arm"
	if p_kind != "swing":
		body.add_child(area)
	area.add_child(area_shape)
	if p_kind == "swing": # (the standing brute is solid; the moving hitters are only a hit area: a solid box that arrives overlapping the ragdoll's limbs throws them out of it like an explosion)
		body.add_child(shape)
	shapes.append(area_shape)
	add_child(body)
	_text3d(title, Vector3(p_x, 3.3 if p_kind in ["brute", "swing"] else 2.5, 0.0), Color(1.0, 0.85, 0.5))
	var lane := {"dummy": dummy, "kind": p_kind, "start": global_position + Vector3(p_x, 0.3, 0.0), "speed": p_speed if p_kind != "swing" else 8.4, "body": body, "shapes": shapes, "area": area, "x": p_x,
			"config": config, "spent": false, "pending_reset": false, "stuns": 0, "staggers": 0, "recoveries": 0, "travel": 0.0, "peak": 0.0}
	area.body_entered.connect(_on_box_touched.bind(lane))
	dummy.stunned.connect(func(_impulse: Vector3) -> void: lane["stuns"] += 1)
	dummy.staggered.connect(func(_velocity: Vector3) -> void: lane["staggers"] += 1)
	dummy.recovered_from_stun.connect(func() -> void: lane["recoveries"] += 1)
	_lanes.append(lane)
	_place_hitter(lane)


## Where the hitter is at this moment of the cycle (analytic: a sync_to_physics body's position lags, so velocities are not taken from it).
func _place_hitter(p_lane: Dictionary) -> void:
	var body: AnimatableBody3D = p_lane["body"]
	var config: Dictionary = p_lane["config"]
	if p_lane["kind"] == "swing":
		var arm := body.get_node("Arm") as Node3D
		var progress := clampf((_cycle_t - (HIT_TIME - SWING_SECONDS * 100.0 / 160.0)) / SWING_SECONDS, 0.0, 1.0)
		arm.rotation.y = deg_to_rad(lerpf(-100.0, 60.0, progress))
		return
	var z := -float(p_lane["speed"]) * (HIT_TIME - _cycle_t) + float(config["offset_z"])
	body.position.z = z


func _on_box_touched(p_body: Node, p_lane: Dictionary) -> void:
	var dummy: Player = p_lane["dummy"]
	if not _started:
		return
	if p_body != dummy or dummy.is_stunned() or bool(p_lane["spent"]):
		return
	p_lane["spent"] = true
	var config: Dictionary = p_lane["config"]
	var speed: float = p_lane["speed"]
	var direction: Vector3 = config["direction"]
	var impulse := direction * speed * float(config["impulse_per_ms"]) + Vector3(0.0, float(config["lift_base"]) + float(config["lift_per_ms"]) * speed, 0.0)
	dummy.hit(impulse, clampf(1.5 + speed * 0.25, 1.5, 4.5)) # (a small blow only staggers it, a hard one is the ragdoll)
	for shape: CollisionShape3D in p_lane["shapes"]:
		shape.set_deferred("disabled", true) # (the hitter goes on through: a kinematic body that stopped would be a wall)


func _add_pad() -> void:
	var x := PAD_X
	var slab := _static_box(Vector3(1.8, 0.12, 1.8), Vector3(x, 0.06, 0.0), Color(0.15, 0.7, 0.8))
	var material := (slab.get_child(1) as MeshInstance3D).material_override as StandardMaterial3D
	material.emission_enabled = true
	material.emission = Color(1.0, 0.45, 0.1)
	material.emission_energy_multiplier = 0.0
	var area := Area3D.new()
	area.collision_mask = 2
	var area_shape := CollisionShape3D.new()
	var area_box := BoxShape3D.new()
	area_box.size = Vector3(1.6, 0.8, 1.6)
	area_shape.shape = area_box
	area.add_child(area_shape)
	area.position = Vector3(x, 0.5, 0.0)
	add_child(area)
	_text3d("LAUNCH PAD: stand here", Vector3(x, 2.6, 0.0), Color(0.5, 0.95, 1.0))
	# the targets: a heap of crates and a wall
	_static_box(Vector3(6.0, 3.0, 0.4), Vector3(x, 1.5, 12.0), Color(0.5, 0.5, 0.58))
	for row in 3:
		for column in 4 - row:
			var crate := RigidBody3D.new()
			crate.mass = 6.0
			crate.collision_layer = 1
			var shape := CollisionShape3D.new()
			var box := BoxShape3D.new()
			box.size = Vector3(0.55, 0.55, 0.55)
			shape.shape = box
			crate.add_child(shape)
			var mesh := MeshInstance3D.new()
			var box_mesh := BoxMesh.new()
			box_mesh.size = box.size
			mesh.mesh = box_mesh
			var crate_material := StandardMaterial3D.new()
			crate_material.albedo_color = Color(0.72, 0.52, 0.3) if (row + column) % 2 == 0 else Color(0.62, 0.44, 0.26)
			mesh.material_override = crate_material
			crate.add_child(mesh)
			crate.position = Vector3(x + (float(column) - float(3 - row) * 0.5) * 0.6, 0.28 + 0.57 * float(row), 8.5)
			add_child(crate)
			_crates.append({"body": crate, "home": crate.global_transform, "moved": 0.0})
	var dummy := _make_dummy(Vector3(x, 0.2, 0.0))
	_pad = {"dummy": dummy, "start": global_position + Vector3(x, 0.2, 0.0), "area": area, "material": material, "time": 0.0, "state": "stand", "timer": 0.0, "stuns": 0, "recoveries": 0,
			"travel": 0.0, "peak_height": 0.0}
	dummy.stunned.connect(func(_impulse: Vector3) -> void: _pad["stuns"] += 1)
	dummy.recovered_from_stun.connect(func() -> void:
		_pad["recoveries"] += 1
		_pad["state"] = "getting_up"
		_pad["timer"] = 99.0)
	dummy.got_up.connect(func() -> void:
		_pad["state"] = "rest"
		_pad["timer"] = 1.5)


func _reset_crates() -> void:
	for crate: Dictionary in _crates:
		var rid := (crate["body"] as RigidBody3D).get_rid()
		PhysicsServer3D.body_set_state(rid, PhysicsServer3D.BODY_STATE_TRANSFORM, crate["home"])
		PhysicsServer3D.body_set_state(rid, PhysicsServer3D.BODY_STATE_LINEAR_VELOCITY, Vector3.ZERO)
		PhysicsServer3D.body_set_state(rid, PhysicsServer3D.BODY_STATE_ANGULAR_VELOCITY, Vector3.ZERO)
		crate["moved"] = 0.0


func _put_back(p_dummy: Player, p_start: Vector3) -> void:
	p_dummy.global_position = p_start
	p_dummy.rotation = Vector3.ZERO
	p_dummy.velocity = Vector3.ZERO


func _physics_process(p_delta: float) -> void:
	if not _pad.has("dummy"): # (still being built one lane per frame)
		return
	_update_view_camera()
	if not _watched_near() and not _any_stunned(): # (nobody is near: the cycle waits until the character comes back; a fall that has started is let finish)
		return
	_started = true
	_frame += 1
	_cycle_t += p_delta
	if _cycle_t >= CYCLE:
		_cycle_t -= CYCLE
		for lane: Dictionary in _lanes:
			lane["spent"] = false
			lane["pending_reset"] = true
			for lane_shape: CollisionShape3D in lane["shapes"]:
				lane_shape.disabled = false
	var text := PackedStringArray()
	for lane: Dictionary in _lanes:
		var dummy: Player = lane["dummy"]
		_place_hitter(lane)
		if bool(lane["pending_reset"]) and not dummy.is_stunned():
			lane["pending_reset"] = false
			_put_back(dummy, lane["start"])
			lane["travel"] = 0.0
			lane["peak"] = 0.0
		_measure(dummy)
		lane["travel"] = maxf(float(lane["travel"]), Vector2(dummy.global_position.x - (lane["start"] as Vector3).x, dummy.global_position.z - (lane["start"] as Vector3).z).length())
		lane["peak"] = maxf(float(lane["peak"]), _body_speed(dummy))
		text.append("%s %.1f: %.1f m" % [lane["kind"], lane["speed"], lane["travel"]])
	_step_pad(p_delta)
	text.append("pad: %.1f m" % float(_pad["travel"]))
	_label.text = "HIT REACTIONS (x = 100, z = 10)   how far each hit throws the dummy:   " + "   ".join(text)
	if checking:
		_judge()


## Switched off while the character is far (the lab calls this): the dummies stop animating, running their foot IK and falling (they stay in place, drawn, so the station can be looked at from far).
func set_active(p_on: bool) -> void:
	process_mode = Node.PROCESS_MODE_INHERIT if p_on else Node.PROCESS_MODE_DISABLED
	(_label.get_parent() as CanvasLayer).visible = p_on


## A hit is going on (the station is not switched off in the middle of one).
func is_busy() -> bool:
	return _any_stunned()


func _watched_near(p_margin := 0.0) -> bool:
	return watch == null or watch.global_position.distance_to(global_position + Vector3(25.0, 0.0, -10.0)) <= active_radius + p_margin


func _any_stunned() -> bool:
	for lane: Dictionary in _lanes:
		if (lane["dummy"] as Player).is_stunned():
			return true
	return (_pad["dummy"] as Player).is_stunned() if _pad.has("dummy") else false


func _step_pad(p_delta: float) -> void:
	var dummy: Player = _pad["dummy"]
	var on_pad: Player = null
	for body in (_pad["area"] as Area3D).get_overlapping_bodies():
		if body is Player and not (body as Player).is_stunned():
			on_pad = body
	if float(_pad["time"]) < 0.0:
		_pad["time"] = minf(float(_pad["time"]) + p_delta, 0.0)
	elif on_pad != null:
		_pad["time"] = float(_pad["time"]) + p_delta
		if float(_pad["time"]) >= CHARGE:
			on_pad.stun(LAUNCH, 4.5)
			_pad["time"] = -1.0
	else:
		_pad["time"] = maxf(float(_pad["time"]) - 2.0 * p_delta, 0.0)
	(_pad["material"] as StandardMaterial3D).emission_energy_multiplier = clampf(float(_pad["time"]) / CHARGE, 0.0, 1.0) * 3.0
	if _pad["state"] == "rest":
		_pad["timer"] = float(_pad["timer"]) - p_delta
		if float(_pad["timer"]) <= 0.0:
			_put_back(dummy, _pad["start"])
			_reset_crates()
			_pad["state"] = "stand"
			_pad["travel"] = 0.0
			_pad["peak_height"] = 0.0
	_measure(dummy)
	_pad["travel"] = maxf(float(_pad["travel"]), Vector2(dummy.global_position.x - (_pad["start"] as Vector3).x, dummy.global_position.z - (_pad["start"] as Vector3).z).length())
	_pad["peak_height"] = maxf(float(_pad["peak_height"]), dummy.global_position.y)
	for crate: Dictionary in _crates:
		var home: Transform3D = crate["home"]
		crate["moved"] = maxf(float(crate["moved"]), ((crate["body"] as RigidBody3D).global_position - home.origin).length())


func _body_speed(p_dummy: Player) -> float:
	var fastest := 0.0
	if p_dummy._ragdoll != null and p_dummy._ragdoll.is_active():
		for bone_name: String in p_dummy._ragdoll.bodies:
			fastest = maxf(fastest, (p_dummy._ragdoll.bodies[bone_name] as PhysicalBone3D).linear_velocity.length())
	return fastest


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


## The farthest each lane's dummy went in each cycle is kept (the label shows the current cycle's); the check compares the best of the cycles after the first.
var _best_travel: Array[float] = []
var _best_peak: Array[float] = []
var _best_pad := 0.0
var _best_crate := 0.0


func _judge() -> void:
	while _best_travel.size() < _lanes.size():
		_best_travel.append(0.0)
	for index in _lanes.size():
		_best_travel[index] = maxf(_best_travel[index], float(_lanes[index]["travel"]))
	_best_pad = maxf(_best_pad, float(_pad["travel"]))
	while _best_peak.size() < _lanes.size():
		_best_peak.append(0.0)
	for index in _lanes.size():
		_best_peak[index] = maxf(_best_peak[index], float(_lanes[index]["peak"]))
	for crate: Dictionary in _crates:
		_best_crate = maxf(_best_crate, float(crate["moved"]))
	if _verdict != "" or _frame < CHECK_FRAMES:
		return
	var problems: PackedStringArray = []
	var previous := {} # kind -> index of the previous (slower) lane of that kind: the faster the hit, the farther the dummy goes
	for index in _lanes.size():
		var lane: Dictionary = _lanes[index]
		var kind: String = lane["kind"]
		if int(lane["stuns"]) == 0 and int(lane["staggers"]) > 0: # (a small blow: it staggered and kept its feet)
			pass
		elif int(lane["recoveries"]) < 1:
			problems.append("%s %.1f: knocked down %d, got up %d, staggered %d" % [kind, lane["speed"], lane["stuns"], lane["recoveries"], lane["staggers"]])
		if kind != "swing":
			if previous.has(kind) and _best_travel[index] < _best_travel[previous[kind]] - MONOTONIC_SLACK:
				problems.append("%s at %.1f m/s threw the dummy %.1f m, less than the %.1f m/s one (%.1f m)" % [kind, lane["speed"], _best_travel[index], _lanes[previous[kind]]["speed"], _best_travel[previous[kind]]])
			previous[kind] = index
		elif _best_travel[index] < 1.0:
			problems.append("the arm swing threw its dummy only %.1f m" % _best_travel[index])
	if _best_travel[SPEEDS.size() - 1] < 2.0:
		problems.append("the fastest box threw its dummy only %.1f m" % _best_travel[SPEEDS.size() - 1])
	if _best_pad < MIN_PAD_TRAVEL or int(_pad["stuns"]) < 1:
		problems.append("the launch pad threw its dummy %.1f m (stuns %d)" % [_best_pad, _pad["stuns"]])
	if _nan:
		problems.append("NaN")
	if _fastest > MAX_BODY_SPEED:
		problems.append("explosion %.1f m/s" % _fastest)
	if _lowest < -1.0:
		problems.append("a dummy went through the floor (y=%.1f)" % _lowest)
	_verdict = "PASS" if problems.is_empty() else "FAIL"
	print("HIT_PEAK_SPEEDS ", _best_peak)
	print("HIT_DETAIL travel=%s pad=%.1f m crate_moved=%.1f m fastest_body=%.1f m/s" % [_best_travel, _best_pad, _best_crate, _fastest])
	print("HIT_RESULT %s %s" % [_verdict, "; ".join(problems)])
	get_tree().quit(0 if problems.is_empty() else 1)


## `-- --hit-cam=lanes|pad`: a camera of its own (the lab's follows the lab character), for the recordings.
func _update_view_camera() -> void:
	var mode := ""
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--hit-cam="):
			mode = arg.trim_prefix("--hit-cam=")
	if mode == "":
		return
	if _view_camera == null:
		_view_camera = Camera3D.new()
		_view_camera.top_level = true
		_view_camera.fov = 62.0
		add_child(_view_camera)
		var target := Vector3(0.0, 1.0, 4.0)
		var eye := Vector3(-9.0, 3.4, -4.5)
		match mode:
			"pad":
				eye = Vector3(PAD_X + 9.5, 2.6, 5.5)
				target = Vector3(PAD_X, 1.3, 5.5)
			"cars":
				eye = Vector3(CAR_X - 10.0, 3.8, -5.0)
				target = Vector3(CAR_X, 1.0, 5.0)
			"brutes":
				eye = Vector3(BRUTE_X - 10.0, 4.0, -5.0)
				target = Vector3(BRUTE_X + 2.0, 1.2, 4.0)
		_view_camera.global_position = global_position + eye
		_view_camera.look_at(global_position + target)
	_view_camera.make_current()

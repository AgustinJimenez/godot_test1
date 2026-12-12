extends Node3D
## The stun course of the IK v2 lab (a node the lab adds at x = 62, z = 55, far from the foot IK lanes): two platforms with pillars that slide across them and a bar that sweeps round.
## A cylinder that hits the character stuns it (Player.stun): the body goes ragdoll for a few seconds, then gets up (PlayerGetUpModifier). The lab's own third-person camera follows the
## character the whole time (the capsule follows the ragdoll's pelvis while it is stunned).
## Live: `godot --path . res://tests/manual/playground/general_playground.tscn -- --spawn=stun` puts the character at the start of the course (or just walk to x = 62, z = 55).
## Check: `godot --headless --fixed-fps 60 --quit-after 3000 --path . res://tests/manual/playground/general_playground.tscn -- --stun-check` puts the character on the sweeper's platform; the bar comes round and hits it, and the check judges the stun,
## the ragdoll and the recovery (STUN_RESULT PASS / FAIL).

const HIT_IMPULSE_PER_MS := 60.0 ## N s on the chest per m/s of the cylinder's speed at the contact
const HIT_LIFT := 30.0 ## N s straight up, so a hit lifts the body a little
const STUN_SECONDS := 3.0
const MAX_BODY_SPEED := 25.0 ## m/s: faster is an explosion
const START := Vector3(0.0, 0.3, 9.0) ## where --spawn=stun / --stun-check put the character, relative to the course
const CHECK_START := Vector3(0.0, 0.3, -13.0) ## where --stun-check puts the character: standing on the sweeper's platform, where the bar comes round to it (nothing to walk into)
const IMMUNE_SECONDS := 6.3 ## (the get-up takes 2.3 s of it) after getting up the cylinders cannot stun the character again for this long: the sweeper comes round every 1.85 s, and stun (3 s) + get-up (0.9 s) is longer, so it was knocked down again and again for ever

var player: Node ## set by the lab
var checking := false
var _cylinders: Array[Dictionary] = []
var _time := 0.0
var _frame := 0
var _label: Label
var _stuns := 0
var _recoveries := 0
var _fastest := 0.0
var _nan := false
var _recovered_frame := -1
var _verdict := ""
var _connected := false
var _immune_until := 0.0


func _ready() -> void:
	_box(Vector3(9.0, 0.2, 9.0), Vector3(0.0, 0.1, -2.0), Color(0.38, 0.42, 0.5)) # a platform with two sliding pillars
	_box(Vector3(9.0, 0.2, 9.0), Vector3(0.0, 0.1, -15.0), Color(0.42, 0.38, 0.5)) # a platform with the sweeper
	_cylinder("slide", Vector3(0.0, 1.1, 0.0), 3.4, 1.9, 0.0)
	_cylinder("slide", Vector3(0.0, 1.1, -4.0), 3.4, 2.3, 2.0)
	_cylinder("sweep", Vector3(0.0, 0.9, -15.0), 0.0, 1.7, 0.0)
	for post in 8: # marker posts along the walkway, to see how fast things move
		_box(Vector3(0.12, 0.7, 0.12), Vector3(5.5, 0.35, 8.0 - post * 4.0), Color(0.8, 0.8, 0.8))
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(16.0, 96.0)
	_label.add_theme_font_size_override("font_size", 20)
	_label.add_theme_color_override("font_color", Color(1.0, 0.95, 0.4))
	_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_label.add_theme_constant_override("outline_size", 5)
	layer.add_child(_label)
	add_child(layer)


func _box(p_size: Vector3, p_position: Vector3, p_color: Color) -> void:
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


## kind "slide": a vertical pillar moving along x; "sweep": a horizontal bar turning round y.
func _cylinder(p_kind: String, p_origin: Vector3, p_amplitude: float, p_speed: float, p_phase: float) -> void:
	var body := AnimatableBody3D.new()
	body.sync_to_physics = true
	var shape := CollisionShape3D.new()
	var cylinder := CylinderShape3D.new()
	var mesh := MeshInstance3D.new()
	var cylinder_mesh := CylinderMesh.new()
	var material := StandardMaterial3D.new()
	if p_kind == "slide":
		cylinder.radius = 0.3
		cylinder.height = 1.8
		cylinder_mesh.top_radius = 0.3
		cylinder_mesh.bottom_radius = 0.3
		cylinder_mesh.height = 1.8
		material.albedo_color = Color(0.95, 0.5, 0.1)
	else:
		cylinder.radius = 0.14
		cylinder.height = 3.8
		cylinder_mesh.top_radius = 0.14
		cylinder_mesh.bottom_radius = 0.14
		cylinder_mesh.height = 3.8
		material.albedo_color = Color(0.85, 0.15, 0.15)
		shape.rotation_degrees.z = 90.0
		mesh.rotation_degrees.z = 90.0
	shape.shape = cylinder
	mesh.mesh = cylinder_mesh
	mesh.material_override = material
	body.add_child(shape)
	body.add_child(mesh)
	var area := Area3D.new() # a little bigger than the cylinder: the hit
	area.collision_mask = 2 # the player lives on layer 2
	var area_shape := CollisionShape3D.new()
	var area_cylinder := CylinderShape3D.new()
	area_cylinder.radius = cylinder.radius + 0.1
	area_cylinder.height = cylinder.height + 0.1
	area_shape.shape = area_cylinder
	area_shape.rotation = shape.rotation
	area.add_child(area_shape)
	body.add_child(area)
	body.position = p_origin
	add_child(body)
	var entry := {"body": body, "kind": p_kind, "origin": p_origin, "amplitude": p_amplitude, "speed": p_speed, "phase": p_phase, "velocity": Vector3.ZERO, "omega": 0.0}
	_cylinders.append(entry)
	area.body_entered.connect(_on_cylinder_touched.bind(entry))


func _physics_process(delta: float) -> void:
	_frame += 1
	_time += delta
	for entry: Dictionary in _cylinders:
		var body: AnimatableBody3D = entry["body"]
		var before := body.global_position
		if entry["kind"] == "slide":
			var offset := sin(_time * float(entry["speed"]) + float(entry["phase"])) * float(entry["amplitude"])
			body.position = (entry["origin"] as Vector3) + Vector3(offset, 0.0, 0.0)
			entry["velocity"] = Vector3(cos(_time * float(entry["speed"]) + float(entry["phase"])) * float(entry["amplitude"]) * float(entry["speed"]), 0.0, 0.0) # (analytic: a sync_to_physics body's global_position lags, so the difference of positions was 0 and no hit ever registered)
			continue
		else:
			body.rotation.y = _time * float(entry["speed"])
			entry["omega"] = float(entry["speed"])
		entry["velocity"] = (body.global_position - before) / maxf(delta, 0.0001)
	if player == null:
		return
	if not _connected:
		_connected = true
		player.stunned.connect(_on_stunned)
		player.recovered_from_stun.connect(_on_recovered)
	if checking and _frame == 40: # the check: the character stands still where the sweeper bar comes round and hits it
		player.global_position = global_position + (Vector3(0.5, 0.3, 0.0) if "--stun-pillar" in OS.get_cmdline_user_args() else CHECK_START) # (--stun-pillar: where a sliding pillar passes through)
		player.velocity = Vector3.ZERO
		player.rotation = Vector3.ZERO
		player.movement_input_override = Vector2.ZERO
	_measure()
	_update_label()
	if checking:
		_judge()


func _on_cylinder_touched(p_body: Node, p_entry: Dictionary) -> void:
	if p_body != player or player.is_stunned() or _time < _immune_until:
		return
	var body: AnimatableBody3D = p_entry["body"]
	var velocity: Vector3 = p_entry["velocity"]
	if OS.get_environment("DBG_STUN") != "":
		print("STUN_TOUCH kind=%s speed=%.2f" % [p_entry["kind"], velocity.length()])
	if p_entry["kind"] == "sweep": # the bar's speed where it meets the character: omega x r
		var arm: Vector3 = (player.global_position + Vector3(0.0, 0.9, 0.0)) - body.global_position
		velocity = Vector3(0.0, float(p_entry["omega"]), 0.0).cross(arm)
	if velocity.length() < 0.2:
		return
	player.stun(velocity * HIT_IMPULSE_PER_MS + Vector3(0.0, HIT_LIFT, 0.0), STUN_SECONDS)


func _on_stunned(_impulse: Vector3) -> void:
	_stuns += 1
	player.movement_input_override = null if not checking else Vector2.ZERO
	print("STUN hit #%d at t=%.1f s" % [_stuns, _time])


func _on_recovered() -> void:
	_recoveries += 1
	_recovered_frame = _frame
	_immune_until = _time + IMMUNE_SECONDS
	print("STUN recovered #%d at t=%.1f s, the character stands at %s" % [_recoveries, _time, player.global_position.snappedf(0.1)])


func _measure() -> void:
	if not player.global_position.is_finite():
		_nan = true
		return
	if player._ragdoll != null and player._ragdoll.is_active():
		for bone_name: String in player._ragdoll.bodies:
			var ragdoll_body: PhysicalBone3D = player._ragdoll.bodies[bone_name]
			if not ragdoll_body.global_position.is_finite():
				_nan = true
				return
			_fastest = maxf(_fastest, ragdoll_body.linear_velocity.length())


func _update_label() -> void:
	var state := "STUNNED %.1f s" % player._stun_left if player.is_stunned() else ("up again: safe for %.1f s" % (_immune_until - _time) if _time < _immune_until else "walk into the cylinders")
	_label.text = "STUN COURSE (x = 62, z = 55)   hits %d   recoveries %d   %s" % [_stuns, _recoveries, state]


## After the get-up the character must walk and its legs must move (the bug: the pose froze mid-stride while the capsule kept moving): the immunity is waited out, the
## character walks forward 1.2 s and the animation must be on and the feet must travel in the skeleton's space.
const WALK_START_AFTER := 90 ## frames after the recovery (the get-up blend is over)
const WALK_FRAMES := 72
const MIN_FOOT_TRAVEL := 0.12 ## m the foot moves in the body's frame while walking (a walk stride is ~0.5 m)

var _foot_min := Vector3(INF, INF, INF)
var _foot_max := Vector3(-INF, -INF, -INF)


func _judge() -> void:
	if _verdict != "":
		return
	var problems: PackedStringArray = []
	var since := _frame - _recovered_frame
	if _recoveries >= 1 and since >= WALK_START_AFTER and since < WALK_START_AFTER + WALK_FRAMES:
		player.movement_input_override = Vector2(0.0, 1.0) # (away from the course's bar: +z, the way the lab's floor is clear)
		var skeleton: Skeleton3D = player.body.skeleton
		var foot := -1
		for bone in skeleton.get_bone_count(): # the left foot, by its name on the stock rig (foot_l) or a Mixamo one (mixamorig_LeftFoot)
			var bone_name := skeleton.get_bone_name(bone)
			if bone_name == "foot_l" or bone_name.ends_with("LeftFoot"):
				foot = bone
				break
		if foot >= 0 and since >= WALK_START_AFTER + 12:
			var at: Vector3 = skeleton.get_bone_global_pose(foot).origin
			_foot_min = _foot_min.min(at)
			_foot_max = _foot_max.max(at)
	elif _recoveries >= 1 and since >= WALK_START_AFTER + WALK_FRAMES:
		player.movement_input_override = Vector2.ZERO
		if _nan:
			problems.append("NaN")
		if _fastest > MAX_BODY_SPEED:
			problems.append("explosion %.1f m/s" % _fastest)
		if player.global_position.y < -1.0 or player.global_position.y > 3.0:
			problems.append("the character is at y=%.1f" % player.global_position.y)
		var travel := (_foot_max - _foot_min).length() if _foot_min.is_finite() else 0.0
		if not player.body.anim_player.active or not player.body.anim_player.is_playing():
			problems.append("the animation is off after the get-up")
		if travel < MIN_FOOT_TRAVEL:
			problems.append("the feet did not move while walking after the get-up (travel %.2f m)" % travel)
		print("STUN_WALK foot_travel=%.2f m anim=%s active=%s" % [travel, player.body.anim_player.current_animation, player.body.anim_player.active])
		_finish(problems)
	elif _frame > 2400:
		problems.append("no stun and recovery (hits %d, recoveries %d)" % [_stuns, _recoveries])
		_finish(problems)


func _finish(p_problems: PackedStringArray) -> void:
	_verdict = "PASS" if p_problems.is_empty() else "FAIL"
	print("STUN_DETAIL hits=%d recoveries=%d fastest_body=%.1f m/s final_position=%s" % [_stuns, _recoveries, _fastest, player.global_position.snappedf(0.1)])
	print("STUN_RESULT %s %s" % [_verdict, "; ".join(p_problems)])
	get_tree().quit(0 if p_problems.is_empty() else 1)

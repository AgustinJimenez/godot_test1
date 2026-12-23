extends Node3D
## Ragdoll lab (`res://tests/manual/ragdoll/ragdoll_lab.tscn`): the player is knocked down on a flat floor and must go limp like a person: no explosion, no joint outside the human
## range, no limb through the floor, at rest in a while, and curled up (fetal) instead of lying in a T.
## Run: godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/ragdoll_lab.tscn -- [--scenario=fall|push|jump] [--no-fetal]
## Prints RAGDOLL_RESULT PASS / FAIL with the numbers.

const PLAYER := preload("res://actors/player/player.tscn")
const SETTLE_FRAMES := 40
const SIM_FRAMES := 540
const LIMIT_TOLERANCE_DEG := 30.0 ## the solver's limits are soft: for a few frames after an impact a joint leans past its range
const MAX_SPEED := 14.0 ## m/s of any body: faster is an explosion
const FLOOR_TOLERANCE := 0.05
const REST_SPEED := 0.25 ## m/s of the fastest body at the end
const REST_PELVIS_HEIGHT := 0.38 ## the pelvis of a body on the floor (a body kneeling folded over its arms is 0.32-0.34)
const FETAL_KNEE_MIN := 45.0 ## mean knee flexion at the end
const FETAL_HIP_MIN := 25.0

var player: Node
var skeleton: Skeleton3D
var ragdoll: PlayerRagdoll
var _frame := 0
var _worst_speed := 0.0
var _worst_excess := 0.0
var _worst_excess_name := ""
var _lowest := INF
var _nan := false
var _head_impact := 0.0 ## the fastest the head moves while it is within 0.25 m of the floor (how hard it hits)
var _head_height_min := INF
var _scenario := "fall"
var _real := false
var _end := {} ## the body as last seen simulating (the game's own path takes the ragdoll down when the character gets up, before the lab's time is over)


func _ready() -> void:
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--scenario="):
			_scenario = arg.trim_prefix("--scenario=")
	var ground := StaticBody3D.new()
	var ground_shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(40.0, 1.0, 40.0)
	ground_shape.shape = box
	ground_shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(ground_shape)
	add_child(ground)
	if "--wall" in OS.get_cmdline_user_args() or _scenario == "wall": # a wall in front of the character (it faces -z), 1.6 m away
		var wall := StaticBody3D.new()
		var wall_shape := CollisionShape3D.new()
		var wall_box := BoxShape3D.new()
		wall_box.size = Vector3(6.0, 3.0, 0.4)
		wall_shape.shape = wall_box
		wall.add_child(wall_shape)
		var wall_mesh := MeshInstance3D.new()
		var wall_visual := BoxMesh.new()
		wall_visual.size = wall_box.size
		wall_mesh.mesh = wall_visual
		wall.add_child(wall_mesh)
		wall.position = Vector3(0.0, 1.5, -1.9)
		add_child(wall)
	if _scenario == "ledge": # a 1.8 m platform; the character stands at its edge (facing -z) and is shoved off it
		var platform := StaticBody3D.new()
		var platform_shape := CollisionShape3D.new()
		var platform_box := BoxShape3D.new()
		platform_box.size = Vector3(5.0, 1.8, 4.0)
		platform_shape.shape = platform_box
		platform.add_child(platform_shape)
		var platform_mesh := MeshInstance3D.new()
		var platform_visual := BoxMesh.new()
		platform_visual.size = platform_box.size
		platform_mesh.mesh = platform_visual
		var platform_paint := StandardMaterial3D.new()
		platform_paint.albedo_color = Color(0.35, 0.45, 0.7)
		platform_mesh.material_override = platform_paint
		platform.add_child(platform_mesh)
		platform.position = Vector3(0.0, 0.9, 2.1)
		add_child(platform)
	var mesh := MeshInstance3D.new()
	var plane := BoxMesh.new()
	plane.size = Vector3(40.0, 0.02, 40.0)
	mesh.mesh = plane
	mesh.position = Vector3(0.0, -0.01, 0.0)
	add_child(mesh)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	add_child(light)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.08, 0.09, 0.11)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.6, 0.62, 0.68)
	add_child(environment)
	var camera := Camera3D.new()
	camera.position = Vector3(2.8, 1.5, 2.8)
	add_child(camera)
	camera.look_at(Vector3(0.0, 0.5, 0.0))
	camera.current = true
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 1.85, 0.3) if _scenario == "ledge" else Vector3(0.0, 0.05, 0.0)
	if OS.get_environment("RAG_SHOT") != "": # pictures from the side, not the player's own camera
		camera.position = Vector3(2.2, 1.3, -1.6)
		camera.look_at(Vector3(0.0, 0.7, 0.0))


func _physics_process(_delta: float) -> void:
	_frame += 1
	if _frame == SETTLE_FRAMES:
		skeleton = player.body.skeleton
		if _scenario == "die": # the real path: the player's health runs out, Player._on_died() hands the body to the ragdoll (which Player steps itself)
			player.ragdoll_death_seconds = 120.0
			player.health.apply_damage(1.0e9)
			ragdoll = player._ragdoll
			if ragdoll == null:
				print("RAGDOLL_RESULT FAIL the player did not start a ragdoll when it died")
				get_tree().quit(1)
				return
			print("RAGDOLL_STARTED bodies=%d scenario=die" % ragdoll.bodies.size())
			return
		if OS.get_environment("RAG_REAL") != "" or "--real" in OS.get_cmdline_user_args(): # (the recordings use it: the lab's bare ragdoll does not re-order the cloth taps, so the clothes of the saved character stayed in the standing pose while the body flew)
		# the game's own path: Player.stun (the cloth taps, the capsule following the pelvis, the get-up), not the lab's bare ragdoll
			var real_impulse := Vector3.ZERO
			match _scenario:
				"push": real_impulse = Vector3(0.0, 40.0, -260.0)
				"pushback": real_impulse = Vector3(0.0, 40.0, 260.0)
				"pushside": real_impulse = Vector3(260.0, 40.0, 0.0)
				"fast": real_impulse = Vector3(0.0, 60.0, -900.0) # a car's blow
				"jump": player.velocity = Vector3(0.0, 3.0, 0.0)
				"stagger1": real_impulse = Vector3(0.0, 0.0, -100.0) # small blows through Player.hit: a stagger, no ragdoll
				"stagger2": real_impulse = Vector3(0.0, 0.0, -190.0)
				"stagger3": real_impulse = Vector3(0.0, 0.0, -280.0) # a stagger that ends in a fall
				"getup": real_impulse = Vector3(0.0, 30.0, -260.0) # a short stun: the get-up is what is looked at (RAG_SHOT_FRAMES)
				"ledge": real_impulse = Vector3(0.0, 0.0, -110.0)
				"wall": real_impulse = Vector3(0.0, 30.0, -330.0) # towards the wall
				"stagger_side": real_impulse = Vector3(200.0, 0.0, 0.0)
			if OS.get_environment("RAG_IMPULSE") != "":
				real_impulse *= float(OS.get_environment("RAG_IMPULSE"))
			if _scenario.begins_with("stagger"):
				player.hit(real_impulse, 20.0)
			else:
				player.stun(real_impulse, 2.0 if _scenario == "getup" else 20.0)
			ragdoll = player._ragdoll
			_real = true
			print("RAGDOLL_STARTED real scenario=%s" % _scenario)
			return
		player.set_physics_process(false)
		ragdoll = PlayerRagdoll.new()
		var exceptions: Array[CollisionObject3D] = [player as CollisionObject3D]
		if not ragdoll.build(skeleton, exceptions):
			print("RAGDOLL_RESULT FAIL build")
			get_tree().quit(1)
			return
		var velocity := Vector3.ZERO
		var impulse := Vector3.ZERO
		match _scenario:
			"push":
				impulse = Vector3(0.0, 0.0, -260.0)
			"pushback": # from the front: the character (facing -z) falls on its back
				impulse = Vector3(0.0, 0.0, 260.0)
			"pushside": # from its left: it falls towards its right (+x)
				impulse = Vector3(260.0, 0.0, 0.0)
			"jump":
				velocity = Vector3(0.0, 3.0, 0.0)
		for mixer in player.find_children("*", "AnimationMixer", true, false):
			(mixer as AnimationMixer).active = false
		print("RAGDOLL_MIXERS ", player.find_children("*", "AnimationMixer", true, false).size())
		if OS.get_environment("RAG_CURL") != "":
			ragdoll.curl_strength = float(OS.get_environment("RAG_CURL"))
		if OS.get_environment("RAG_POSE") != "": # (how far the body is posed towards the fetal shape when the simulation starts; the default is the ragdoll's own)
			ragdoll.curl_pose_strength = float(OS.get_environment("RAG_POSE"))
		ragdoll.start(velocity, impulse)
		if OS.get_environment("RAG_IDLE") != "":
			skeleton.modifier_callback_mode_process = Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_IDLE
		print("RAGDOLL_STARTED bodies=%d scenario=%s" % [ragdoll.bodies.size(), _scenario])
	if OS.get_environment("DBG_IK") != "" and ragdoll != null and ragdoll.is_active() and _frame % 15 == 0:
		print("IK_CHECK f=%d %s" % [_frame - SETTLE_FRAMES, ragdoll.ik_check()])
	if ragdoll == null and _real and player._ragdoll != null:
		ragdoll = player._ragdoll # (a stagger that ended in a fall)
	if OS.get_environment("DBG_RAG") != "" and ragdoll != null and (_frame == SETTLE_FRAMES + 2 or _frame == SETTLE_FRAMES + 20):
		print("RAGDOLL_EARLY f=", _frame)
		_dump()
	if OS.get_environment("DBG_RAG") != "" and ragdoll != null and _frame % 60 == 0:
		print("RAGDOLL_STATE f=", _frame, " ", _state())
	if ragdoll != null and _scenario != "die" and not _real:
		ragdoll.step(_delta)
	if _frame > SETTLE_FRAMES and ragdoll != null and ragdoll.is_active():
		_measure()
	if _real and not _end.is_empty() and not ragdoll.is_active(): # (it has lain long enough and got up: the verdict is on the body as it lay)
		_finish()
		return
	if OS.get_environment("RAG_SHOT") != "" or "--real" in OS.get_cmdline_user_args():
		for lab_camera in find_children("*", "Camera3D", false, false):
			(lab_camera as Camera3D).make_current() # (the player's own camera takes over otherwise)
			if _frame > SETTLE_FRAMES: # (and follows the body: a hard blow throws it far)
				var at: Vector3 = player.global_position + Vector3(0.0, 0.7, 0.0)
				if ragdoll != null and ragdoll.bodies.has("pelvis"):
					at = (ragdoll.bodies["pelvis"] as PhysicalBone3D).global_position
				(lab_camera as Camera3D).global_position = at + Vector3(2.4, 1.2, 2.2 if _scenario == "wall" else (2.4 if _scenario == "ledge" else -2.2))
				(lab_camera as Camera3D).look_at(at + Vector3(0.0, 0.2, 0.0))
	var shot_dir := OS.get_environment("RAG_SHOT") # windowed: pictures of the fall at these frames after the start (RAG_SHOT=dir)
	var shot_frames: Array = [6, 14, 22, 30, 40, 52, 66, 90, 130, 200]
	if OS.get_environment("RAG_SHOT_FRAMES") != "":
		shot_frames = []
		for entry in OS.get_environment("RAG_SHOT_FRAMES").split(","):
			shot_frames.append(int(entry))
	if shot_dir != "" and _frame - SETTLE_FRAMES in shot_frames:
		get_viewport().get_texture().get_image().save_png("%s/rag_%s_%03d.png" % [shot_dir, _scenario, _frame - SETTLE_FRAMES])
	if _frame >= SETTLE_FRAMES + SIM_FRAMES:
		_finish()


func _measure() -> void:
	var fastest := 0.0
	for bone_name: String in ragdoll.bodies:
		var body: PhysicalBone3D = ragdoll.bodies[bone_name]
		var position := body.global_position
		if is_nan(position.x) or is_nan(position.y) or is_nan(position.z):
			_nan = true
			return
		fastest = maxf(fastest, body.linear_velocity.length())
		_lowest = minf(_lowest, position.y)
		if bone_name == "Head":
			_head_height_min = minf(_head_height_min, position.y)
			if position.y < 0.25 + 0.1:
				_head_impact = maxf(_head_impact, body.linear_velocity.length())
	_worst_speed = maxf(_worst_speed, fastest)
	var angles := ragdoll.joint_angles()
	for bone_name: String in ragdoll.rig:
		var angle: Vector3 = angles.get(bone_name, Vector3.ZERO)
		var spec: Dictionary = ragdoll.rig[bone_name]["spec"]
		for axis in 3:
			var limits: Array = spec[["x", "y", "z"][axis]]
			var lower := float(limits[0])
			var upper := float(limits[1])
			var value := angle[axis]
			if axis == 1:
				value = wrapf(value - float(ragdoll.rig[bone_name].get("twist_neutral", 0.0)), -180.0, 180.0)
			var excess := maxf(lower - value, value - upper)
			if excess > _worst_excess:
				_worst_excess = excess
				_worst_excess_name = "f%d %s.%s=%.0f [%.0f,%.0f]" % [_frame - SETTLE_FRAMES, bone_name, ["flex", "twist", "swing"][axis], value, lower, upper]
	_end = {
		"fastest": fastest,
		"knee": (float((angles.get("calf_l", Vector3.ZERO) as Vector3).x) + float((angles.get("calf_r", Vector3.ZERO) as Vector3).x)) * 0.5,
		"hip": (float((angles.get("thigh_l", Vector3.ZERO) as Vector3).x) + float((angles.get("thigh_r", Vector3.ZERO) as Vector3).x)) * 0.5,
		"pelvis": (ragdoll.bodies["pelvis"] as PhysicalBone3D).global_position.y,
	}


func _finish() -> void:
	if ragdoll == null: # (a small blow that only staggers: it has to have stayed on its feet. Any other scenario without a ragdoll has tested nothing)
		var stayed: bool = _scenario.begins_with("stagger") and not player.is_stunned()
		print("RAGDOLL_RESULT %s" % ("PASS stagger only" if stayed else "FAIL no ragdoll was started"))
		get_tree().quit(0 if stayed else 1)
		return
	if _end.is_empty():
		print("RAGDOLL_RESULT FAIL the ragdoll never simulated")
		get_tree().quit(1)
		return
	var fastest: float = _end["fastest"]
	var knee: float = _end["knee"]
	var hip: float = _end["hip"]
	var pelvis_height: float = _end["pelvis"]
	var problems: PackedStringArray = []
	if _nan:
		problems.append("NaN")
	var hard_blow := _scenario in ["fast", "wall", "ledge"] # (a car: it is meant to be fast and to whip the joints)
	if _worst_speed > (25.0 if hard_blow else MAX_SPEED):
		problems.append("explosion %.1f m/s" % _worst_speed)
	if _worst_excess > (70.0 if hard_blow else LIMIT_TOLERANCE_DEG):
		problems.append("joint past its limit by %.0f deg (%s)" % [_worst_excess, _worst_excess_name])
	if _lowest < -(0.08 if hard_blow else FLOOR_TOLERANCE):
		problems.append("a bone %.3f m under the floor" % _lowest)
	if fastest > REST_SPEED:
		problems.append("still moving %.2f m/s" % fastest)
	if pelvis_height > REST_PELVIS_HEIGHT:
		problems.append("pelvis %.2f m up (not lying)" % pelvis_height)
	if not "--no-fetal" in OS.get_cmdline_user_args():
		if knee < FETAL_KNEE_MIN or hip < FETAL_HIP_MIN:
			problems.append("not curled: knee %.0f hip %.0f deg" % [knee, hip])
	if OS.get_environment("DBG_RAG") != "":
		_dump()
		print("RAGDOLL_BODIES ", _bodies_bend())
	print("RAGDOLL_HEAD head_impact_speed=%.2f head_lowest=%.2f reflex=%s" % [_head_impact, _head_height_min, OS.get_environment("RAG_NO_REFLEX") == ""])
	print("RAGDOLL_GRABS ", ragdoll.grabs, " floor_catch_frames ", ragdoll.floor_catches)
	print("RAGDOLL_DETAIL worst_speed=%.1f worst_excess=%.0f (%s) lowest=%.3f rest_speed=%.2f pelvis=%.2f knee=%.0f hip=%.0f" % [_worst_speed, _worst_excess, _worst_excess_name, _lowest, fastest, pelvis_height, knee, hip])
	print("RAGDOLL_RESULT %s %s" % ["PASS" if problems.is_empty() else "FAIL", "; ".join(problems)])
	get_tree().quit(0 if problems.is_empty() else 1)


## Debug: every joint's measured angles, and the plain geometric angle between a limb and the next one.
func _dump() -> void:
	var angles := ragdoll.joint_angles()
	for bone_name: String in ragdoll.rig:
		var angle: Vector3 = angles.get(bone_name, Vector3.ZERO)
		print("RAGDOLL_JOINT %-11s flex=%6.1f twist=%6.1f swing=%6.1f" % [bone_name, angle.x, angle.y, angle.z])
	for pair: Array in [["thigh_l", "calf_l", "foot_l"], ["upperarm_l", "lowerarm_l", "hand_l"]]:
		var a := ragdoll.pose_of(skeleton.find_bone(pair[0])).origin
		var b := ragdoll.pose_of(skeleton.find_bone(pair[1])).origin
		var c := ragdoll.pose_of(skeleton.find_bone(pair[2])).origin
		print("RAGDOLL_GEOM %s bend=%.0f deg" % [pair[1], rad_to_deg((b - a).angle_to(c - b))])


## Debug: the knee bend from the BODIES' positions (the physics) next to the skeleton's (what is drawn).
func _bodies_bend() -> String:
	var a: Vector3 = (ragdoll.bodies["thigh_l"] as PhysicalBone3D).global_position
	var b: Vector3 = (ragdoll.bodies["calf_l"] as PhysicalBone3D).global_position
	var c: Vector3 = (ragdoll.bodies["foot_l"] as PhysicalBone3D).global_position
	var skel_b: Vector3 = skeleton.global_transform * ragdoll.pose_of(skeleton.find_bone("calf_l")).origin
	return "bodies bend=%.0f deg  calf body at %s, skeleton calf at %s" % [rad_to_deg((b - a).angle_to(c - b)), b, skel_b]


func _state() -> String:
	var calf := skeleton.find_bone("calf_l")
	return "sim=%s active=%s influence=%.1f parent_ok=%s mode=%d skel_calf=%s body_calf=%s" % [ragdoll.simulator.is_simulating_physics(), ragdoll.simulator.active, ragdoll.simulator.influence, ragdoll.simulator.get_parent() == skeleton, skeleton.modifier_callback_mode_process, (skeleton.global_transform * ragdoll.pose_of(calf).origin).snappedf(0.01), (ragdoll.bodies["calf_l"] as PhysicalBone3D).global_position.snappedf(0.01)]

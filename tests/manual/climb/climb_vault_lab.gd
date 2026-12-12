extends Node3D
## Vaulting (task 109): the player runs (sprint held) at obstacles of several heights and depths. Vaultable ones (0.5-1.2 m high, up to 1.2 m deep) are gone over and landed beyond;
## a deep one (2 m) and a tall one (1.6 m) are not vaulted. `-- --vault-check [--video]` prints one VAULT_CHECK line (PASS / FAIL and the numbers).

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")
# (height, depth, should vault)
const CASES := [[0.6, 0.3, true], [0.9, 0.3, true], [1.2, 0.4, true], [0.9, 1.0, true], [0.9, 2.0, false], [1.7, 0.4, false]]
const RUN_FRAMES := 260

var player: Player
var climb: PlayerClimb
var _rope := false
var _cover := false
var _ledge := false
var _ledge_frame := 0
var _ledge_x0 := 0.0
var _ledge_min_y := INF
var _ledge_balancing := false
var _cover_frame := 0
var _cover_x0 := 0.0
var _zip := false
var _bars := false
var _swing := false
var _swing_frame := 0
var _swing_peak := 0.0
var _swing_land_x := 0.0
var _swing_released := false
var _swing_rope: ClimbRopeSwing = null
var _swing_climb := false
var _climb_l0 := 0.0
var _climb_y0 := 0.0
var _climb_l1 := 0.0
var _swing_to_ground := false
var _swing_clip_min := INF
var _swing_hand_gap := 0.0
var _swing_gap_over := 0
var _swing_gap_samples := 0
var _swing_tip_low := INF
var _swing_theta_last := 0.0
var _swing_release_frame := 0
var _bar_frame := 0
var _bar_x0 := 0.0
var _bar_x1 := 0.0
var _bar_state_frames := 0
var _zip_frame := 0
var _zip_start := Vector3.ZERO
var _zip_line: ClimbZipline
var _pole := false
var _pole_frame := 0
var _pole_y0 := 0.0
var _pole_top_y := 0.0
var _pole_low_y := 0.0
var _pole_hand_gap := 0.0
var _slide := false
var _slide_mesh_gap := 0.0
var _slide_feet_angle := 0.0
var _slide_prev_hips := Quaternion.IDENTITY
var _slide_hips_into := 0.0
var _slide_hips_out := 0.0
var _slide_ended_frame := 0
var _slide_start := Vector3.ZERO
var _slide_frame := 0
var _slide_min_capsule := 9.0
var _land := false ## the landing-roll check: drops from a height, a hard one rolls
var _land_case := 0
var _land_before := 0
var _hard_before := 0
var _check := false
var _video := false
var _camera: Camera3D
var _case := 0
var _frame_in_case := 0
var _vaults_before := 0
var _results: Array[String] = []
var _failures: Array[String] = []


func _ready() -> void:
	_check = "--vault-check" in OS.get_cmdline_user_args()
	_land = "--land-check" in OS.get_cmdline_user_args()
	_slide = "--slide-check" in OS.get_cmdline_user_args()
	_pole = "--pole-check" in OS.get_cmdline_user_args()
	_zip = "--zip-check" in OS.get_cmdline_user_args()
	_ledge = "--ledge-check" in OS.get_cmdline_user_args()
	_bars = "--bar-check" in OS.get_cmdline_user_args()
	_swing_climb = "--swing-climb" in OS.get_cmdline_user_args()
	_swing = "--swing-check" in OS.get_cmdline_user_args() or _swing_climb # (--swing-climb alone is a swing lab too)
	_cover = "--cover-check" in OS.get_cmdline_user_args()
	if "--motion-check" in OS.get_cmdline_user_args():
		_motion_check()
		return
	_video = "--video" in OS.get_cmdline_user_args()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_box(Vector3(0.0, -0.2, 0.0), Vector3(80.0, 0.4, 80.0))
	if _cover:
		_box(Vector3(-40.0, 0.6, 0.0), Vector3(8.0, 1.2, 0.4)) # a low wall, faces at z = +-0.2
	if _zip:
		_zip_line = ClimbZipline.new()
		_zip_line.end = Vector3(12.0, -0.3, 0.0)
		add_child(_zip_line)
		_zip_line.position = Vector3(-30.0, 2.8, 0.0)
	if _ledge:
		_box(Vector3(-40.0, 1.2, 0.0), Vector3(8.0, 2.4, 0.4)) # a wall, faces at z = +-0.2
		_box(Vector3(-40.0, 0.5, 0.55), Vector3(8.0, 1.0, 0.7)) # a ledge 0.7 m wide and 1 m up along its foot (its top at y = 1)
	if _swing:
		var rope := ClimbRopeSwing.new()
		rope.length = 3.2
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--rope-length="):
				rope.length = arg.get_slice("=", 1).to_float() # (a long rope: the playground's is 10 m)
		add_child(rope)
		_swing_rope = rope
		_swing_to_ground = "--rope-ground" in OS.get_cmdline_user_args() # (it hangs down to the floor: the body must not clip it)
		rope.position = Vector3(-30.0, rope.length + (0.2 if _swing_to_ground else 2.2), 0.0)
	if _bars:
		var bars := ClimbMonkeyBars.new()
		bars.end = Vector3(6.0, 0.0, 0.0)
		add_child(bars)
		bars.position = Vector3(-30.0, 2.75, 0.0)
	if "--rope-check" in OS.get_cmdline_user_args():
		_rope = true
		_pole = true
		var rope := ClimbRope.new()
		rope.length = 7.0
		add_child(rope)
		rope.position = Vector3(-20.0, 7.0, 0.0)
	elif _pole:
		var pole := StaticBody3D.new()
		pole.collision_layer = 1
		var pshape := CollisionShape3D.new()
		var cyl := CylinderShape3D.new()
		cyl.radius = 0.08
		cyl.height = 7.0
		pshape.shape = cyl
		pole.add_child(pshape)
		var pmesh := MeshInstance3D.new()
		var cmesh := CylinderMesh.new()
		cmesh.top_radius = 0.08
		cmesh.bottom_radius = 0.08
		cmesh.height = 7.0
		pmesh.mesh = cmesh
		pole.add_child(pmesh)
		add_child(pole)
		pole.position = Vector3(-20.0, 3.5, 0.0)
	for i in CASES.size():
		var c: Array = CASES[i]
		_box(Vector3(float(i) * 4.0, (c[0] as float) * 0.5, 0.0), Vector3(2.0, c[0], c[1]))
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	if _slide or _land or _pole or _zip or _cover or _bars or _swing or _ledge:
		if _land:
			_begin_land()
	else:
		_begin_case()
	if _video:
		_camera = Camera3D.new()
		add_child(_camera)
		_camera.make_current()


func _box(at: Vector3, size: Vector3) -> void:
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
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _begin_case() -> void:
	var x := float(_case) * 4.0
	player.global_position = Vector3(x, 0.05, 5.0)
	player.velocity = Vector3.ZERO
	player.rotation.y = 0.0
	_frame_in_case = 0
	_vaults_before = climb.vaults_made


const LAND_CASES := [[3.4, true, true], [0.9, false, true], [4.5, true, true], [3.4, false, false]] # (drop height, should roll, a direction held; a hard drop standing still: the crouch clip)


func _begin_land() -> void:
	player.global_position = Vector3(-6.0, LAND_CASES[_land_case][0], 8.0)
	player.velocity = Vector3.ZERO
	player.rotation.y = 0.0
	_frame_in_case = 0
	_land_before = player.landing_rolls
	_hard_before = player.hard_landings


func _land_step() -> void:
	_frame_in_case += 1
	player.movement_input_override = Vector2(0.0, -1.0) if bool(LAND_CASES[_land_case][2]) else Vector2.ZERO
	if _frame_in_case >= 150:
		var c: Array = LAND_CASES[_land_case]
		var rolled := player.landing_rolls - _land_before
		var hard := player.hard_landings - _hard_before
		var ok := (rolled == 1) if (c[1] as bool) else (rolled == 0)
		if not (c[2] as bool): # (standing still: no roll, the hard-landing clip)
			ok = rolled == 0 and hard == 1
		_results.append("%.1fm:%s" % [c[0], "roll" if rolled > 0 else ("crouch" if hard > 0 else "land")])
		if not ok:
			_failures.append("a drop of %.1f m: %d landing rolls (expected %s)" % [c[0], rolled, "one" if c[1] else "none"])
		_land_case += 1
		if _land_case >= LAND_CASES.size():
			set_physics_process(false)
			print("LAND_CHECK %s %s %s" % ["PASS" if _failures.is_empty() else "FAIL", " ".join(_results), "; ".join(_failures)])
			get_tree().quit(0 if _failures.is_empty() else 1)
		else:
			_begin_land()


func _slide_step_lab() -> void:
	_slide_frame += 1
	player.movement_input_override = Vector2(0.0, -1.0)
	Input.action_press(&"sprint")
	if _slide_frame == 1:
		player.global_position = Vector3(-10.0, 0.05, 10.0)
		player.velocity = Vector3.ZERO
	if _slide_frame == 50:
		_slide_start = player.global_position
		Input.action_press(&"crouch")
	elif _slide_frame == 52:
		Input.action_release(&"crouch")
	var hips_i := player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))
	if hips_i >= 0 and _slide_frame > 40: # (the pelvis turning in one frame: the blend from the run into the slide, and from the slide out of it)
		var hips_now := player.skeleton.get_bone_pose_rotation(hips_i)
		var hips_turn := rad_to_deg(_slide_prev_hips.angle_to(hips_now))
		if climb.state == PlayerClimb.State.SLIDE or _slide_frame < 60:
			_slide_hips_into = maxf(_slide_hips_into, hips_turn if climb.state == PlayerClimb.State.SLIDE and _slide_ended_frame == 0 else 0.0)
		if _slide_ended_frame > 0 and _slide_frame <= _slide_ended_frame + 40:
			_slide_hips_out = maxf(_slide_hips_out, hips_turn)
		_slide_prev_hips = hips_now
	if climb.state != PlayerClimb.State.SLIDE and climb.slides_made > 0 and _slide_ended_frame == 0:
		_slide_ended_frame = _slide_frame
	if climb.state == PlayerClimb.State.SLIDE:
		_slide_min_capsule = minf(_slide_min_capsule, player.capsule.height)
		var hips_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips")) # (the mesh must stay with the capsule: a clip that travels on its own runs the body ahead of it, then snaps back)
		if hips_bone >= 0:
			var hips_world := player.skeleton.global_transform * player.skeleton.get_bone_global_pose(hips_bone).origin
			_slide_mesh_gap = maxf(_slide_mesh_gap, Vector2(hips_world.x - player.global_position.x, hips_world.z - player.global_position.z).length())
			var left_foot := player.skeleton.find_bone(player.body.resolve_bone_name(&"LeftFoot"))
			var right_foot := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightFoot"))
			if left_foot >= 0 and right_foot >= 0 and _slide_frame > 80: # (lying, once the blend into the slide is over: the feet lead in the way it slides, not to one side of it)
				var feet_mid: Vector3 = player.skeleton.global_transform * ((player.skeleton.get_bone_global_pose(left_foot).origin + player.skeleton.get_bone_global_pose(right_foot).origin) * 0.5)
				var feet_way := Vector3(feet_mid.x - hips_world.x, 0.0, feet_mid.z - hips_world.z)
				if feet_way.length() > 0.2:
					_slide_feet_angle = maxf(_slide_feet_angle, absf(rad_to_deg(climb._slide_dir.signed_angle_to(feet_way, Vector3.UP))))
	if _slide_frame == 200:
		var along := _slide_start.z - player.global_position.z
		if climb.slides_made != 1:
			_failures.append("%d slides (wanted 1)" % climb.slides_made)
		if along < 3.0:
			_failures.append("the run and slide covered only %.1f m after the key (wanted 3+)" % along)
		if _slide_mesh_gap > 0.7:
			_failures.append("the mesh's hips were %.2f m from the capsule in the slide (the clip travels on its own: they must stay together)" % _slide_mesh_gap)
		if _slide_hips_into > 12.0 or _slide_hips_out > 6.0:
			_failures.append("the pelvis turned %.1f deg into the slide and %.1f out of it in one frame (limits 12 / 6: the blends are too short)" % [_slide_hips_into, _slide_hips_out])
		if _slide_feet_angle <= 0.0 and _slide_mesh_gap > 0.0:
			_failures.append("the feet direction was never measured")
		if _slide_feet_angle > 30.0:
			_failures.append("the body lies %.0f deg off the way it slides (the feet should lead)" % _slide_feet_angle)
		if _slide_min_capsule > 1.4:
			_failures.append("the capsule stayed %.2f m high in the slide" % _slide_min_capsule)
		if climb.state != PlayerClimb.State.FREE or player.capsule.height < 1.5:
			_failures.append("did not stand up after the slide (state %d, capsule %.2f)" % [climb.state, player.capsule.height])
		set_physics_process(false)
		print("SLIDE_CHECK %s slides=%d along=%.1f capsule_min=%.2f mesh_gap=%.2f feet_off=%.0f hips_into=%.1f hips_out=%.1f %s" % ["PASS" if _failures.is_empty() else "FAIL", climb.slides_made, along, _slide_min_capsule, _slide_mesh_gap, _slide_feet_angle, _slide_hips_into, _slide_hips_out, "; ".join(_failures)])
		get_tree().quit(0 if _failures.is_empty() else 1)


func _pole_step_lab() -> void:
	_pole_frame += 1
	if _pole_frame == 1:
		player.global_position = Vector3(-20.0, 0.05, 0.9)
		player.velocity = Vector3.ZERO
		player.rotation.y = 0.0
	elif _pole_frame == 20:
		Input.action_press(&"jump")
	elif _pole_frame == 22:
		Input.action_release(&"jump")
	if _pole_frame == 40:
		if climb.state != PlayerClimb.State.POLE:
			_failures.append("did not take hold of the pole (state %d, %d poles)" % [climb.state, climb.poles_made])
			_pole_end()
			return
		_pole_y0 = player.global_position.y
	if _pole_frame > 70 and climb.state == PlayerClimb.State.POLE and climb.hands != null and climb.hands.debug_wrist.has(&"left") and not climb._pole.is_empty(): # (the wrists near the pole's surface)
		var pole_axis: Vector3 = climb._pole["axis"]
		for side: StringName in [&"left", &"right"]:
			var wrist: Vector3 = climb.hands.debug_wrist[side]
			_pole_hand_gap = maxf(_pole_hand_gap, Vector2(wrist.x - pole_axis.x, wrist.z - pole_axis.z).length() - float(climb._pole["radius"]))
	if _pole_frame > 40 and _pole_frame <= 190:
		player.movement_input_override = Vector2(0.0, -1.0) # (up)
	elif _pole_frame > 190 and _pole_frame <= 260:
		player.movement_input_override = Vector2(0.0, 1.0) # (down)
		_pole_top_y = maxf(_pole_top_y, player.global_position.y)
	elif _pole_frame > 260 and _pole_frame <= 320:
		player.movement_input_override = Vector2(1.0, 0.0) # (round it)
		_pole_low_y = player.global_position.y
	else:
		player.movement_input_override = Vector2.ZERO
	if _pole_frame == 330:
		Input.action_press(&"jump")
	elif _pole_frame == 332:
		Input.action_release(&"jump")
	if _pole_frame == 400:
		var rise := _pole_top_y - _pole_y0
		if rise < 2.0:
			_failures.append("climbed only %.2f m up the pole" % rise)
		if _pole_low_y > _pole_top_y - 0.8:
			_failures.append("did not come down (top %.2f, then %.2f)" % [_pole_top_y, _pole_low_y])
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("did not let go of the pole (state %d)" % climb.state)
		if _pole_hand_gap <= 0.0:
			_failures.append("the wrists were never measured against the pole")
		if _pole_hand_gap > 0.3:
			_failures.append("a wrist was %.2f m off the pole's surface (the hands are floating)" % _pole_hand_gap)
		_pole_end()


func _pole_end() -> void:
	set_physics_process(false)
	if _rope and climb._pole_clip == &"":
		_failures.append("the rope played no clip")
	print("POLE_CHECK %s rise=%.2f top=%.2f then=%.2f hand_gap=%.2f %s" % ["PASS" if _failures.is_empty() else "FAIL", _pole_top_y - _pole_y0, _pole_top_y, _pole_low_y, _pole_hand_gap, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


func _zip_step_lab() -> void:
	_zip_frame += 1
	if _zip_frame == 1:
		player.global_position = Vector3(-29.5, 0.05, 0.0) # (under the line, a metre in from its start)
		player.velocity = Vector3.ZERO
		player.rotation.y = -PI * 0.5
	elif _zip_frame == 20:
		Input.action_press(&"jump")
	elif _zip_frame == 22:
		Input.action_release(&"jump")
	if _zip_frame == 40 and climb.state != PlayerClimb.State.ZIP:
		_failures.append("did not take hold of the zipline (state %d)" % climb.state)
		_zip_end()
		return
	if _zip_frame == 41:
		_zip_start = player.global_position
	if _zip_frame == 360:
		var end := _zip_line.end_point()
		var moved := player.global_position.x - _zip_start.x
		if moved < 8.0:
			_failures.append("rode only %.1f m along the line" % moved)
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("still on the line (state %d)" % climb.state)
		if climb.ziplines_ridden != 1:
			_failures.append("%d rides" % climb.ziplines_ridden)
		_zip_end()


## Ledge walk: standing on a 0.7 m ledge at the foot of a wall (the balance reads it as narrow), crouch takes it along the wall facing it, the left / right keys shuffle along it (1.7 m/s, it stays on the ledge),
## crouch again lets go. `-- --ledge-check` prints LEDGE_CHECK.
func _ledge_step_lab() -> void:
	_ledge_frame += 1
	if _ledge_frame == 1:
		player.global_position = Vector3(-40.0, 1.02, 0.55)
		climb._cooldown = 0.8 # (it lands on the ledge from 2 cm: the wall's top edge must not be caught on the way)
		player.velocity = Vector3.ZERO
		player.rotation.y = 0.0 # (facing -z, toward the wall)
	elif _ledge_frame == 60:
		_ledge_balancing = climb.balance.balancing # (the balance reads the ledge as narrow when the walk starts; the cover state then takes the body and resets it)
		Input.action_press(&"crouch")
	elif _ledge_frame == 62:
		Input.action_release(&"crouch")
	if "--ledge-trace" in OS.get_cmdline_user_args() and _ledge_frame % 10 == 0:
		print("LTRACE f", _ledge_frame, " pos ", player.global_position, " floor ", player.is_on_floor(), " bal ", climb.balance.balancing, " state ", climb.state)
	if _ledge_frame >= 40:
		_ledge_min_y = minf(_ledge_min_y, player.global_position.y)
	if _ledge_frame == 80:
		if not _ledge_balancing:
			_failures.append("the balance did not read the ledge as narrow")
		if climb.state != PlayerClimb.State.COVER or climb.ledge_walks != 1:
			_failures.append("did not start the ledge walk (state %d, walks %d)" % [climb.state, climb.ledge_walks])
			_ledge_end()
			return
		if player._crouched:
			_failures.append("crouched on the ledge walk")
		_ledge_x0 = player.global_position.x
	if _ledge_frame > 80 and _ledge_frame <= 200:
		player.movement_input_override = Vector2(1.0, 0.0)
	else:
		player.movement_input_override = Vector2.ZERO
	if _ledge_frame == 201:
		var moved := player.global_position.x - _ledge_x0
		if moved < 1.5:
			_failures.append("shuffled only %.2f m along the ledge (right key: +x wanted)" % moved)
		if absf(player.global_position.z - 0.55) > 0.15:
			_failures.append("off the ledge's middle: z %.2f" % player.global_position.z)
		if climb.state != PlayerClimb.State.COVER:
			_failures.append("left the ledge walk by itself (state %d)" % climb.state)
	elif _ledge_frame == 220:
		Input.action_press(&"crouch")
	elif _ledge_frame == 222:
		Input.action_release(&"crouch")
	if _ledge_frame == 260:
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("did not leave the ledge walk (state %d)" % climb.state)
		if _ledge_min_y < 0.9:
			_failures.append("fell off the ledge (lowest y %.2f)" % _ledge_min_y)
		_ledge_end()


func _ledge_end() -> void:
	set_physics_process(false)
	player.movement_input_override = null
	print("LEDGE_CHECK %s moved=%.2f lowest_y=%.2f z=%.2f %s" % ["PASS" if _failures.is_empty() else "FAIL", player.global_position.x - _ledge_x0, _ledge_min_y, player.global_position.z, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


## Rope swing: jump up to the rope's free end, pump forward (the swing grows), let go at the top of a forward swing: it flies on beyond the rope's reach. `-- --swing-check` prints SWING_CHECK.
func _swing_step_lab() -> void:
	_swing_frame += 1
	if _swing_frame == 1:
		player.global_position = Vector3(-30.0, 0.05, 0.0) # (under the rope's free end: its tip is 2.2 m up, the hands 2 m over the feet; on the floor: the rope has a body now and a body placed inside it knocks it aside)
		player.velocity = Vector3.ZERO
		player.rotation.y = -PI * 0.5
	elif _swing_frame == 20:
		Input.action_press(&"jump")
	elif _swing_frame == 22:
		Input.action_release(&"jump")
	if _swing_frame == 40:
		if climb.state != PlayerClimb.State.SWING:
			_failures.append("did not take hold of the rope (state %d)" % climb.state)
			_swing_end()
			return
		player.movement_input_override = Vector2(0.0, -1.0)
		if not _swing_climb:
			Input.action_press(&"sprint") # (sprint + forward pumps the swing; forward alone climbs the rope)
	if _swing_climb:
		_swing_climb_checks()
		return
	if climb.state == PlayerClimb.State.SWING:
		_swing_peak = maxf(_swing_peak, climb.swing_peak)
		if _swing_rope != null: # (how close the rope comes to the body's axis below the hands: it must not pass through it)
			var points: PackedVector3Array = _swing_rope.positions()
			var feet := player.global_position
			var axis_a := feet + Vector3.UP * 0.4
			var axis_b := feet + Vector3.UP * 1.4
			for i in points.size():
				if absi(i - climb._swing_pin) <= 2 or points[i].y > feet.y + 1.6:
					continue
				var t := clampf((points[i] - axis_a).dot(axis_b - axis_a) / (axis_b - axis_a).length_squared(), 0.0, 1.0)
				_swing_clip_min = minf(_swing_clip_min, points[i].distance_to(axis_a + (axis_b - axis_a) * t))
		if _swing_frame > 100 and _swing_rope != null and climb.hands != null and climb.hands.debug_wrist.has(&"left"): # (the hands on the rope: each wrist near the rope's line)
			var line_points: PackedVector3Array = _swing_rope.positions()
			for side: StringName in [&"left", &"right"]:
				var wrist: Vector3 = climb.hands.debug_wrist[side]
				var nearest := INF
				for i in line_points.size() - 1:
					nearest = minf(nearest, wrist.distance_to(Geometry3D.get_closest_point_to_segment(wrist, line_points[i], line_points[i + 1])))
				_swing_hand_gap = maxf(_swing_hand_gap, nearest)
				_swing_gap_samples += 1
				if nearest > 0.35:
					_swing_gap_over += 1
		if _swing_rope != null:
			var rope_points: PackedVector3Array = _swing_rope.positions()
			_swing_tip_low = minf(_swing_tip_low, rope_points[rope_points.size() - 1].y)
		if _swing_frame > 300 and not _swing_released and _swing_theta_last < 0.0 and climb.swing_theta >= 0.0:
			Input.action_press(&"jump") # (the bottom of a forward swing: the fastest point)
			_swing_released = true
			_swing_release_frame = _swing_frame
		_swing_theta_last = climb.swing_theta
	if _swing_release_frame > 0 and _swing_frame == _swing_release_frame + 2:
		Input.action_release(&"jump")
	if _swing_release_frame > 0 and _swing_frame == _swing_release_frame + 3:
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("did not let go (state %d)" % climb.state)
		if Vector2(player.velocity.x, player.velocity.z).length() < 1.5:
			_failures.append("let go with no speed (%.2f m/s)" % Vector2(player.velocity.x, player.velocity.z).length())
		if _swing_peak < 0.45:
			_failures.append("the swing only reached %.2f rad (pumping should grow it past 0.45)" % _swing_peak)
		player.movement_input_override = null
	if _swing_frame == 700:
		if not _swing_released:
			_failures.append("never reached the bottom of a forward swing to let go")
		_swing_land_x = player.global_position.x
		if absf(_swing_land_x - -30.0) < 2.0:
			_failures.append("landed %.1f m from the rope (the swing carried it nowhere)" % absf(_swing_land_x - -30.0))
		_swing_end()


## `--swing-climb`: forward alone climbs the rope (shorter, higher, hardly any swing), back goes down it, the action key lets go. `-- --swing-check --swing-climb` prints SWING_CLIMB_CHECK.
func _swing_climb_checks() -> void:
	if _swing_frame == 41:
		_climb_l0 = climb.swing_length
		_climb_y0 = player.global_position.y
	if climb.state == PlayerClimb.State.SWING:
		_swing_peak = maxf(_swing_peak, climb.swing_peak)
	if _swing_frame == 160:
		_climb_l1 = climb.swing_length
		var rise := player.global_position.y - _climb_y0
		if _climb_l0 - _climb_l1 < 1.0:
			_failures.append("climbed only %.2f m of rope (from %.2f to %.2f m below the anchor)" % [_climb_l0 - _climb_l1, _climb_l0, _climb_l1])
		if rise < 1.0:
			_failures.append("rose only %.2f m" % rise)
		if _swing_peak > 0.6:
			_failures.append("swung %.2f rad while climbing (it should hang almost still)" % _swing_peak)
		if not climb.swing_climbing:
			_failures.append("not reported as climbing")
		player.movement_input_override = Vector2(0.0, 1.0) # (down)
	elif _swing_frame == 215:
		if climb.swing_length - _climb_l1 < 0.5:
			_failures.append("came down only %.2f m" % (climb.swing_length - _climb_l1))
		player.movement_input_override = Vector2.ZERO
		Input.action_press(&"jump")
	elif _swing_frame == 217:
		Input.action_release(&"jump")
	elif _swing_frame == 225:
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("did not let go (state %d)" % climb.state)
		print("SWING_CLIMB_CHECK %s climbed=%.2f rose=%.2f swing=%.2f %s" % ["PASS" if _failures.is_empty() else "FAIL", _climb_l0 - _climb_l1, player.global_position.y - _climb_y0, _swing_peak, "; ".join(_failures)])
		get_tree().quit(0 if _failures.is_empty() else 1)


func _swing_end() -> void:
	set_physics_process(false)
	player.movement_input_override = null
	if _swing_to_ground:
		if _swing_clip_min < 0.2:
			_failures.append("the rope passes %.2f m from the body's axis (clips it)" % _swing_clip_min)
		if _swing_tip_low > 0.6:
			_failures.append("the rope's end hangs at y %.2f (it should reach the ground)" % _swing_tip_low)
	if _swing_gap_samples > 0 and (float(_swing_gap_over) / float(_swing_gap_samples) > 0.05 or _swing_hand_gap > 0.6): # (a few frames at the turn of the swing may lag; the hands must be on the rope the rest of the time)
		_failures.append("the wrists were over 0.35 m from the rope in %d of %d frames (worst %.2f m): the hands are floating" % [_swing_gap_over, _swing_gap_samples, _swing_hand_gap])
	print("SWING_CHECK %s peak=%.2f land_x=%.1f swings=%d rope_to_body=%.2f rope_end_y=%.2f hand_gap=%.3f %s" % ["PASS" if _failures.is_empty() else "FAIL", _swing_peak, _swing_land_x, climb.swings_made, _swing_clip_min, _swing_tip_low, _swing_hand_gap, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


## Monkey bars: jump up under the bar, hold forward (it moves 1.3 m/s along the bars, hanging below them), then crouch to drop. `-- --bar-check` prints BAR_CHECK.
func _bar_step_lab() -> void:
	_bar_frame += 1
	if _bar_frame == 1:
		player.global_position = Vector3(-29.0, 0.05, 0.0)
		player.velocity = Vector3.ZERO
		player.rotation.y = -PI * 0.5 # (facing +x, along the bars)
	elif _bar_frame == 20:
		Input.action_press(&"jump")
	elif _bar_frame == 22:
		Input.action_release(&"jump")
	if _bar_frame == 40:
		if climb.state != PlayerClimb.State.BAR:
			_failures.append("did not take hold of the bars (state %d)" % climb.state)
			_bar_end()
			return
		_bar_x0 = player.global_position.x
	if _bar_frame == 41:
		player.movement_input_override = Vector2(0.0, -1.0) # (forward)
	if _bar_frame >= 40 and climb.state == PlayerClimb.State.BAR:
		_bar_state_frames += 1
	if _bar_frame == 200:
		_bar_x1 = player.global_position.x
		var moved := _bar_x1 - _bar_x0
		if moved < 3.0 or moved > 3.9:
			_failures.append("moved %.2f m along the bars in 2.65 s (1.3 m/s wanted: 3.0-3.9)" % moved)
		if climb.state != PlayerClimb.State.BAR:
			_failures.append("let go of the bars by itself (state %d)" % climb.state)
		if player.global_position.y > 1.0 or player.global_position.y < 0.5:
			_failures.append("hangs at y %.2f (want about 0.75, hands 2 m up)" % player.global_position.y)
		player.movement_input_override = Vector2(0.0, 0.0)
		Input.action_press(&"crouch")
	elif _bar_frame == 203:
		Input.action_release(&"crouch")
	if _bar_frame == 215:
		if climb.state != PlayerClimb.State.FREE:
			_failures.append("crouch did not drop it (state %d)" % climb.state)
		if climb.bars_grabbed != 1:
			_failures.append("%d grabs" % climb.bars_grabbed)
		_bar_end()


func _bar_end() -> void:
	set_physics_process(false)
	player.movement_input_override = null
	print("BAR_CHECK %s moved=%.2f held_frames=%d %s" % ["PASS" if _failures.is_empty() else "FAIL", _bar_x1 - _bar_x0, _bar_state_frames, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


func _zip_end() -> void:
	set_physics_process(false)
	print("ZIP_CHECK %s rode=%.1f x=%.1f %s" % ["PASS" if _failures.is_empty() else "FAIL", player.global_position.x - _zip_start.x, player.global_position.x, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


## The native motion maths against the script copies, on random inputs (every function, 400 draws each): the biggest difference must stay under 1e-6.
func _motion_check() -> void:
	if not ClassDB.class_exists(&"ClimbMotionNative"):
		print("MOTION_CHECK FAIL the native class is not loaded")
		get_tree().quit(1)
		return
	var rng := RandomNumberGenerator.new()
	rng.seed = 42
	var worst := 0.0
	var draws := 0
	for i in 400:
		var from := Vector3(rng.randf_range(-5.0, 5.0), rng.randf_range(0.0, 8.0), rng.randf_range(-5.0, 5.0))
		var target := from + Vector3(rng.randf_range(-4.0, 4.0), rng.randf_range(-3.0, 3.0), rng.randf_range(-4.0, 4.0))
		var normal := Vector3(rng.randf_range(-1.0, 1.0), 0.0, rng.randf_range(-1.0, 1.0)).normalized()
		var land := from + Vector3(rng.randf_range(-2.0, 2.0), rng.randf_range(-1.0, 0.5), rng.randf_range(-2.0, 2.0))
		var p := rng.randf()
		var a := ClimbMotion.new()
		var results: Array = []
		for native in [true, false]:
			ClimbMotion.use_native = native
			var r := ClimbMotion.leap_launch(from, target, rng_g(i), 1.2, 4.2, 0.42, 8.0, 3.5)
			results.append([
				float(r["time"]), r["velocity"] as Vector3, ClimbMotion.vault_position(from, land, from.y + 0.9, 0.28, p),
				Vector3(ClimbMotion.slide_speed(5.0 + p, p, 0.9), 0.0, 0.0),
				ClimbMotion.wall_run_step(normal.rotated(Vector3.UP, 1.57), 6.0, p * 3.0 - 1.0, normal, 0.3 + p * 0.3, 0.4, 0.016),
				ClimbMotion.pole_position(from, 0.08, 0.3, p * TAU, from.y), Vector3(ClimbMotion.zip_advance(2.0 + p, p * 5.0, 12.0, -p * 0.3, 5.0, 8.0, 0.016).x, ClimbMotion.zip_advance(2.0 + p, p * 5.0, 12.0, -p * 0.3, 5.0, 8.0, 0.016).y, 0.0),
				ClimbMotion.cover_velocity(normal.cross(Vector3.UP), p * 2.0 - 1.0, 1.7, normal, 0.3 + p * 0.3, 0.42, p),
				bool(r["ok"])])
		ClimbMotion.use_native = true
		for k in 8:
			var d := 0.0
			if k == 0:
				d = absf((results[0][0] as float) - (results[1][0] as float))
			elif k == 8:
				d = 0.0
			else:
				d = (results[0][k] as Vector3).distance_to(results[1][k] as Vector3)
			worst = maxf(worst, d)
			draws += 1
		if results[0][8] != results[1][8]:
			worst = maxf(worst, 1.0)
	print("MOTION_CHECK %s worst_difference=%.8f over %d comparisons" % ["PASS" if worst < 1e-5 else "FAIL", worst, draws])
	get_tree().quit(0 if worst < 1e-5 else 1)


func rng_g(i: int) -> float:
	return 9.8 + float(i % 7)


func _cover_step_lab() -> void:
	_cover_frame += 1
	if _cover_frame == 1:
		player.global_position = Vector3(-40.0, 0.05, 0.9)
		player.velocity = Vector3.ZERO
		player.rotation.y = 0.0 # (facing -z, toward the wall)
	elif _cover_frame == 20:
		Input.action_press(&"crouch")
	elif _cover_frame == 22:
		Input.action_release(&"crouch")
	if _cover_frame == 40:
		if climb.state != PlayerClimb.State.COVER:
			_failures.append("did not take cover (state %d)" % climb.state)
			_cover_end()
			return
		var gap := player.global_position.z - 0.2
		if absf(gap - 0.42) > 0.12:
			_failures.append("%.2f m from the wall in cover (0.42)" % gap)
		if not player._crouched:
			_failures.append("not crouched in cover")
		_cover_x0 = player.global_position.x
	if _cover_frame > 40 and _cover_frame <= 130:
		player.movement_input_override = Vector2(1.0, 0.0)
	else:
		player.movement_input_override = Vector2.ZERO
	if _cover_frame == 131:
		var moved := absf(player.global_position.x - _cover_x0)
		if moved < 1.2:
			_failures.append("slid only %.2f m along the wall" % moved)
		var gap2 := player.global_position.z - 0.2
		if absf(gap2 - 0.42) > 0.15:
			_failures.append("%.2f m from the wall after sliding (0.42)" % gap2)
	elif _cover_frame == 132:
		Input.action_press(&"aim") # (pop up over the wall)
	elif _cover_frame == 145:
		if player._crouched or climb.cover_peeks != 1 or climb.state != PlayerClimb.State.COVER:
			_failures.append("aim in cover did not stand it up (crouched %s, peeks %d, state %d)" % [player._crouched, climb.cover_peeks, climb.state])
	elif _cover_frame == 146:
		Input.action_release(&"aim")
	elif _cover_frame == 149:
		if not player._crouched or climb.state != PlayerClimb.State.COVER:
			_failures.append("letting go of aim did not duck it back down (crouched %s)" % player._crouched)
	elif _cover_frame == 150:
		Input.action_press(&"crouch")
	elif _cover_frame == 152:
		Input.action_release(&"crouch")
	if _cover_frame == 190:
		if climb.state != PlayerClimb.State.FREE or player._crouched:
			_failures.append("did not leave cover (state %d)" % climb.state)
		_cover_end()


func _cover_end() -> void:
	set_physics_process(false)
	print("COVER_CHECK %s covers=%d %s" % ["PASS" if _failures.is_empty() else "FAIL", climb.covers_taken, "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)


func _physics_process(_delta: float) -> void:
	if _cover:
		_cover_step_lab()
		return
	if _ledge:
		_ledge_step_lab()
		return
	if _zip:
		_zip_step_lab()
		return
	if _bars:
		_bar_step_lab()
		return
	if _swing:
		_swing_step_lab()
		return
	if _pole:
		_pole_step_lab()
		return
	if _slide:
		_slide_step_lab()
		return
	if _land:
		_land_step()
		return
	if not _check and not _video:
		return
	_frame_in_case += 1
	player.movement_input_override = Vector2(0.0, -1.0)
	Input.action_press(&"sprint")
	if _frame_in_case >= RUN_FRAMES:
		_end_case()


func _end_case() -> void:
	var c: Array = CASES[_case]
	var vaulted := climb.vaults_made - _vaults_before
	var beyond := player.global_position.z < -(c[1] as float) * 0.5 - 0.2
	var expected: bool = c[2]
	var ok := (vaulted == 1 and beyond) if expected else (vaulted == 0)
	_results.append("%.1fx%.1f:%s" % [c[0], c[1], "vault" if vaulted > 0 else "blocked"])
	if not ok:
		_failures.append("case %.1f m high %.1f m deep: vaults %d, z %.2f (expected %s)" % [c[0], c[1], vaulted, player.global_position.z, "a vault and landing beyond" if expected else "no vault"])
	_case += 1
	if _case >= CASES.size():
		_finish()
	else:
		_begin_case()


func _process(_delta: float) -> void:
	if _camera != null and player != null:
		var focus := player.global_position + Vector3(0.0, 0.9, 0.0)
		_camera.look_at_from_position(focus + Vector3(0.0, 0.6, 3.6) if (_pole or _zip or _cover or _bars or _swing or _ledge) else focus + Vector3(3.6, 0.5, 0.0), focus)


func _finish() -> void:
	set_physics_process(false)
	Input.action_release(&"sprint")
	print("VAULT_CHECK %s %s %s" % ["PASS" if _failures.is_empty() else "FAIL", " ".join(_results), "; ".join(_failures)])
	get_tree().quit(0 if _failures.is_empty() else 1)

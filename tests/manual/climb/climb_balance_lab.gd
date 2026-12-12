extends Node3D
## Narrow platform lab: a wide start platform, a 0.3 m beam 1 m above the floor, a wide end
## platform. Headless (`-- --balance-check`) a scripted player walks the whole way; it prints one
## BALANCE_CHECK line: slow on the beam, arms out, never fell, full speed again at the end.
## `-- --balance-check --beam-turn`: it walks to the middle of the beam, the keys turn round, and the body has to pivot on the spot (BEAM_TURN_CHECK: standing while it turns, the turn's rate and
## length, not off the beam) and walk back to the start platform.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

const HEIGHT := 1.0
const BEAM_WIDTH := 0.3
const BEAM_FROM := -1.0 # z where the beam starts (it runs to -6)
const BEAM_TO := -6.0
const SLOW_LIMIT := 1.3 # m/s on the beam
const FAST_MIN := 2.5 # m/s on the end platform

var player: Player
var climb: PlayerClimb
var _checking := false
var _beam_speed := 0.0
var _end_speed := 0.0
var _arm_weight := 0.0
var _arm_spread := 0.0
var _lowest_y := INF
var _frame := 0
var _shots := false
var _turn_mode := false
var _push_mode := false
var _push_lowest := INF
var _push_short := false
var _push_start := -1
var _push_on_beam := false
var _push_arm_motion := 0.0
var _push_last_left := Vector3.ZERO
var _turn_phase := 0 # 0 walking out, 1 pivoting / walking back, 2 done
var _turn_start_frame := 0
var _turn_end_frame := 0
var _turn_yaw_last := 0.0
var _turn_yaw_rate := 0.0
var _turn_yaw_total := 0.0
var _turn_drift := 0.0
var _turn_from := Vector3.ZERO
var _turn_speed_end := -1.0
var _turn_arrived_z := -INF


func _ready() -> void:
	_checking = "--balance-check" in OS.get_cmdline_user_args()
	_turn_mode = "--beam-turn" in OS.get_cmdline_user_args()
	_push_mode = "--beam-push" in OS.get_cmdline_user_args()
	_push_short = "--short" in OS.get_cmdline_user_args()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_add_box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0))
	_add_box(Vector3(0.0, HEIGHT * 0.5, 1.5), Vector3(4.0, HEIGHT, 5.0)) # start
	_add_box(Vector3(0.0, HEIGHT * 0.5, (BEAM_FROM + BEAM_TO) * 0.5),
			Vector3(BEAM_WIDTH, HEIGHT, BEAM_FROM - BEAM_TO)) # beam
	_add_box(Vector3(0.0, HEIGHT * 0.5, BEAM_TO - 2.5), Vector3(4.0, HEIGHT, 5.0)) # end
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	player.global_position = Vector3(0.0, HEIGHT + 0.05, 2.5)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	if "--balance-shots" in OS.get_cmdline_user_args():
		var camera := Camera3D.new()
		add_child(camera)
		camera.look_at_from_position(Vector3(3.0, 2.2, -3.5), Vector3(0.0, 1.5, -3.5))
		camera.make_current()
		_shots = true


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
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _process(_delta: float) -> void:
	if _shots and _frame % 60 == 30 and player.global_position.z < -1.5:
		get_viewport().get_texture().get_image().save_png("/tmp/balance_%d.png" % _frame)


func _physics_process(_delta: float) -> void:
	_frame += 1
	if not _checking:
		return
	if _turn_mode:
		_turn_step()
		return
	if _push_mode:
		_push_step()
		return
	player.movement_input_override = Vector2(0.0, -1.0) if _frame > 60 else Vector2.ZERO
	var z := player.global_position.z
	var speed := Vector2(player.velocity.x, player.velocity.z).length()
	_lowest_y = minf(_lowest_y, player.global_position.y)
	if z < BEAM_FROM - 1.2 and z > BEAM_TO + 0.5: # on the beam, after the arms had time
		_beam_speed = maxf(_beam_speed, speed)
		if z < BEAM_FROM - 2.0 and climb.hands.targets.has(&"left"):
			_arm_weight = maxf(_arm_weight, climb.hands.weight)
			_arm_spread = maxf(_arm_spread, ((climb.hands.targets[&"right"] as Vector3)
					- (climb.hands.targets[&"left"] as Vector3)).length())
	if z < BEAM_TO - 1.5:
		_end_speed = maxf(_end_speed, speed)
	if z < BEAM_TO - 3.0 or _frame > 1500:
		_finish()


## `--beam-push [--short]`: it walks onto the beam, then the keys push it sideways (off the beam) for 1.5 s (`--short`: 0.3 s). The ledge safety holds it back for half a second before it commits to the fall, and the
## body fights for its balance meanwhile (the arms flail): BEAM_PUSH_CHECK wants that, a fall for the held push and none for the short one.
func _pushed_until() -> int:
	if _push_start < 0:
		_push_start = _frame
		climb.balance.wobble_peak = 0.0 # (the peak that counts is the push's own, not one from walking onto the beam)
		_push_on_beam = climb.balance.balancing and player.global_position.y > HEIGHT - 0.1
	return _push_start + (18 if _push_short else 90)


func _push_step() -> void:
	var z := player.global_position.z
	_push_lowest = minf(_push_lowest, player.global_position.y)
	if _frame < 60:
		player.movement_input_override = Vector2.ZERO
	elif z > (BEAM_FROM + BEAM_TO) * 0.5 and _frame < 600:
		player.movement_input_override = Vector2(0.0, -1.0)
	elif _frame < (_pushed_until()):
		player.movement_input_override = Vector2(1.0, 0.0) # (sideways: off the beam)
		if climb.hands.targets.has(&"left"):
			var left: Vector3 = climb.hands.targets[&"left"]
			_push_arm_motion = maxf(_push_arm_motion, absf(left.y - _push_last_left.y) if _push_last_left != Vector3.ZERO else 0.0)
			_push_last_left = left
	elif _frame < _push_start + 240:
		player.movement_input_override = Vector2.ZERO
	else:
		var failures: Array[String] = []
		if not _push_on_beam:
			failures.append("the push did not start on the beam")
		var stayed := _push_lowest > HEIGHT - 0.2
		if _push_short and not stayed:
			failures.append("a short push fell")
		if not _push_short and stayed:
			failures.append("a held push did not fall (the commit to the drop is gone)")
		if climb.balance.wobble_peak < 0.5:
			failures.append("the body did not fight for its balance (wobble peak %.2f)" % climb.balance.wobble_peak)
		if _push_arm_motion < 0.02:
			failures.append("the arms did not flail (biggest step %.3f m a frame)" % _push_arm_motion)
		print("BEAM_PUSH_CHECK %s %s lowest_y=%.2f wobble=%.2f arm_step=%.3f wobbles=%d %s" % ["PASS" if failures.is_empty() else "FAIL", "short" if _push_short else "held", _push_lowest, climb.balance.wobble_peak, _push_arm_motion, climb.balance.wobbles_made, "; ".join(failures)])
		get_tree().quit(0 if failures.is_empty() else 1)


func _turn_step() -> void:
	var yaw := player.rotation.y
	_lowest_y = minf(_lowest_y, player.global_position.y)
	var z := player.global_position.z
	if _turn_phase == 0:
		player.movement_input_override = Vector2(0.0, -1.0) if _frame > 60 else Vector2.ZERO
		_turn_yaw_last = yaw
		if z < (BEAM_FROM + BEAM_TO) * 0.5 and climb.balance.balancing:
			_turn_phase = 1
			_turn_start_frame = _frame
			_turn_from = player.global_position
		return
	player.movement_input_override = Vector2(0.0, 1.0) # (back toward the start: the camera has not moved, the keys point the other way)
	var step := absf(wrapf(yaw - _turn_yaw_last, -PI, PI))
	_turn_yaw_last = yaw
	if climb.balance.balancing: # (off the beam the walk's own body catch-up turns the body: that is not the pivot)
		_turn_yaw_rate = maxf(_turn_yaw_rate, step * 60.0)
		_turn_yaw_total += step
	if climb.balance.turning:
		_turn_end_frame = _frame
		_turn_drift = maxf(_turn_drift, Vector2(player.global_position.x - _turn_from.x, player.global_position.z - _turn_from.z).length())
	elif _turn_speed_end < 0.0 and _turn_end_frame > 0:
		_turn_speed_end = Vector2(player.velocity.x, player.velocity.z).length()
	_turn_arrived_z = maxf(_turn_arrived_z, z)
	if "--balance-trace" in OS.get_cmdline_user_args() and (_frame - _turn_start_frame) % 6 == 0:
		print("TRACE f", _frame - _turn_start_frame, " yaw ", snappedf(rad_to_deg(yaw), 0.1), " look ", snappedf(rad_to_deg(player.look_basis().get_euler().y), 0.1), " turning ", climb.balance.turning, " walk ", snappedf(player.walk_speed, 0.01), " speed ", snappedf(Vector2(player.velocity.x, player.velocity.z).length(), 0.01), " z ", snappedf(z, 0.01), " in ", player.debug_movement_input)
	if z > BEAM_FROM + 0.8 or _frame > 1800:
		_finish_turn()


func _finish_turn() -> void:
	var failures: Array[String] = []
	if _lowest_y < HEIGHT - 0.2:
		failures.append("fell off (lowest y %.2f)" % _lowest_y)
	if climb.balance.turns_made != 1:
		failures.append("%d pivots (wanted 1)" % climb.balance.turns_made)
	var seconds := float(_turn_end_frame - _turn_start_frame) / 60.0
	if _turn_yaw_total < deg_to_rad(150.0):
		failures.append("turned only %.0f deg" % rad_to_deg(_turn_yaw_total))
	if _turn_yaw_total > deg_to_rad(260.0):
		failures.append("turned %.0f deg for a half turn (it wobbled)" % rad_to_deg(_turn_yaw_total))
	if _turn_yaw_rate > PlayerBalance.TURN_RATE * 1.15:
		failures.append("turn rate %.0f deg/s (limit %.0f)" % [rad_to_deg(_turn_yaw_rate), rad_to_deg(PlayerBalance.TURN_RATE)])
	if seconds > 2.5:
		failures.append("the pivot took %.1f s" % seconds)
	if _turn_drift > 0.6:
		failures.append("it walked %.2f m while pivoting (it should stand)" % _turn_drift)
	if _turn_arrived_z <= BEAM_FROM + 0.8:
		failures.append("it did not walk back (z %.2f)" % _turn_arrived_z)
	print("BEAM_TURN_CHECK %s pivots=%d turn=%.0fdeg rate=%.0fdeg/s pivot=%.2fs drift=%.2fm speed_after=%.2f %s" % ["PASS" if failures.is_empty() else "FAIL", climb.balance.turns_made,
			rad_to_deg(_turn_yaw_total), rad_to_deg(_turn_yaw_rate), seconds, _turn_drift, _turn_speed_end, "; ".join(failures)])
	get_tree().quit(0 if failures.is_empty() else 1)


func _finish() -> void:
	var failures: Array[String] = []
	if _lowest_y < HEIGHT - 0.2:
		failures.append("fell off (lowest y %.2f)" % _lowest_y)
	if _beam_speed > SLOW_LIMIT or _beam_speed <= 0.0:
		failures.append("beam speed %.2f (limit %.1f)" % [_beam_speed, SLOW_LIMIT])
	if _arm_weight < 0.9 or _arm_spread < 1.2:
		failures.append("arms not out (weight %.2f, spread %.2f)" % [_arm_weight, _arm_spread])
	if _end_speed < FAST_MIN:
		failures.append("end platform speed %.2f (min %.1f)" % [_end_speed, FAST_MIN])
	print("BALANCE_CHECK %s beam_speed=%.2f arm_weight=%.2f arm_spread=%.2f end_speed=%.2f %s" % [
			"PASS" if failures.is_empty() else "FAIL", _beam_speed, _arm_weight, _arm_spread,
			_end_speed, "; ".join(failures)])
	get_tree().quit(0 if failures.is_empty() else 1)

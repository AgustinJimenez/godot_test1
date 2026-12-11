extends Node3D
## Free climbing on a tall wall of small ledges. A 14 m wall with tiles (0.55 m wide, 0.14 high, 0.22 deep) scattered over its face, none of them marked as a hold: the climb finds each edge by ray
## casts alone (ClimbProbe.find_next). A scripted player catches the lowest tile, climbs to the top with the action key and "up", shimmies along a tile, hops sideways, climbs back down with the
## action key and "down", and drops. `-- --tall-check` prints one TALL_CHECK line (PASS / FAIL and the numbers); `--video` makes the camera follow, for `--write-movie`.
## godot --headless --fixed-fps 60 --path . res://tests/manual/climb/climb_tall_wall_lab.tscn -- --tall-check

const RECORDER := preload("res://tests/manual/animation/skeleton_joint_recorder.gd")
const SNAP_TURN_MAX := 100.0 ## deg a joint of the final pose may turn in one frame during the climb
const SNAP_BODY_MAX := 15 ## body-wide jumps (8 joints at once) the whole climb may have: mostly the fingers of a hand flicking 20-27 degrees as it lets go of an edge, and (since the hang variants, 2026-12-11) a few small ones where the body goes into or out of a generated hang clip during a long idle (it was 9; the climb itself has 8)
const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

const WALL_HEIGHT := 14.0
const WALL_HALF_WIDTH := 5.0
const TILE_SIZE := Vector3(0.55, 0.14, 0.22)
const ROW_GAP := 1.2 ## m between two rows of tiles
const FIRST_ROW := 2.3 ## m: the lowest tile's top
const START := Vector3(0.0, 0.05, 3.2)
const TOP_GOAL := 12.0 ## the body must hang at least this high (the wall top is at 14: the body hangs 1.8 m under it)
const TIMEOUT_FRAMES := 20000

var player: Player
var _world_root: Node3D ## the wall and its tiles hang under it: `--yaw=DEG` turns the whole wall (the climb finds edges whatever way the wall faces)
var _yaw := 0.0
var climb: PlayerClimb
var _phase := "settle"
var _phase_frame := 0
var _frame := 0
var _check := false
var _video := false
var _human := false ## `--human`: up and down are driven by looking at where the tiles are (never the climb's own edge search): the direction a player would pick, held with the keys, and the action key
var _junk := false ## `--junk`: the tiles are props of every size (0.4-1.0 m wide, 0.1-0.35 high, 0.12-0.45 deep) instead of identical tiles
var _keys := false ## `--keys`: the keys themselves: InputEventKey events built from the project's own bindings of each action are fed through the engine's input path (Input.parse_input_event)
var _pace_up_start := 0
var _pace_up_end := 0
var _pace_up_y := 0.0
var _pace_down_start := 0
var _pace_down_end := 0
var _pace_down_y := 0.0
var _pace_down_y_end := 0.0
var _in_hop := false
var _feet_before: Array = []
var _feet_jump := 0.0 ## the biggest jump of a foot (m, or of the stance) between the last frame of a hop and the first after it
var _hop_head_up := 0.0 ## the head lifted while hopping up (rad)
var _look_up_peak := 0.0 ## the head lifted for up (rad)
var _look_right_peak := 0.0 ## the head turned to the right for up-right (rad)
var _look_mult_a := 0.0
var _look_mult_b := 0.0
var _cont_run := 0
var _hold_hops0 := 0
var _hold_hops := 0
var _hold_y0 := 0.0
var _hold_rise := 0.0
var _gaps := false ## a sparse wall: the next tile is beyond a hop's reach, so the climb has to leap
var _compared := false
var _native_checked := 0
var _native_diffs := 0
var _hint_stage := 0
var _hint_frames := 0
var _hint_peak := 0.0
var _hint_rise := -1000.0
var _hint_after := 1.0
var _held_keys := {} # action -> true while its key is down
var _real_input := false ## `--real-input`: the climb is driven through the real input actions, not the override
var _camera: Camera3D
var _focus := Vector3.ZERO
var _failures: Array[String] = []
var _hops_up := 0
var _hops_down := 0
var _hops_side := 0
var _highest := 0.0
var _lowest_after_top := 1000.0
var _falls := 0 ## times the climb let go when it should not have
var _tiles: Array[Vector3] = [] # the tops of the tiles (x, y, z of the front-face lip)
var _released: Array[StringName] = []
var _last_hang_y := 0.0
var _hold_frames := 0
var _hop_pending := false
var _mantled_top := false
var _pull_up_frames := 0
var _hand_error_worst := 0.0
var _hang_frames := 0
var _joint_log: Node


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_check = "--tall-check" in args
	_video = "--video" in args
	_keys = "--keys" in args
	_real_input = "--real-input" in args or "--human" in args or _keys
	_human = "--human" in args
	_junk = "--junk" in args
	_gaps = "--gaps" in args
	for arg in args:
		if arg.begins_with("--yaw="):
			_yaw = deg_to_rad(arg.get_slice("=", 1).to_float())
	_world_root = Node3D.new()
	add_child(_world_root)
	_world_root.rotation.y = _yaw
	_build_world()
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	var start := START
	var best := 1000.0
	for tile in _tiles: # (the player starts in front of the lowest tile nearest the middle of the wall)
		if tile.y < FIRST_ROW + 0.5 and absf(tile.x) < best:
			best = absf(tile.x)
			start.x = tile.x
	player.global_position = _world_root.transform * start
	player.rotation.y = _yaw
	player.floor_max_angle = deg_to_rad(60.0)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	climb.shuffle.set_seed(11)
	climb.hands.record_bones = true
	_joint_log = RECORDER.new().setup(player.skeleton, "tall", "--joint-log=trace" in args, player.body.anim_player)
	_joint_log.print_each = "--joint-log" in args
	add_child(_joint_log)
	if "--probe-debug" in OS.get_cmdline_user_args():
		for tile in _tiles:
			if tile.y < 3.0 and absf(tile.x) < 2.0:
				print("TILE ", tile)
	if not _check and not _video: # (played by hand: a reminder of the controls)
		var layer := CanvasLayer.new()
		var label := Label.new()
		label.text = "Tall wall of small ledges (play it by hand)
Run at the wall (W) and jump (Space) to catch the lowest ledge.
Hanging: hold a direction (W up, S down, A / D along, or two for a diagonal) and press Space to hop to the next edge that way.
W alone at the wall's top pulls up. Ctrl / crouch lets go. E at the top edge lowers you over it."
		label.position = Vector2(16.0, 16.0)
		layer.add_child(label)
		add_child(layer)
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
	_world_root.add_child(body)
	body.position = at


func _build_world() -> void:
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	_box(Vector3(0.0, -0.2, 0.0), Vector3(60.0, 0.4, 60.0))
	_box(Vector3(0.0, WALL_HEIGHT * 0.5, -0.5), Vector3(WALL_HALF_WIDTH * 2.0, WALL_HEIGHT, 1.0))
	# the tiles: staggered rows, each a little off its grid place, from a fixed seed so every run is the same wall
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	var row := 0
	var top := FIRST_ROW
	while top < WALL_HEIGHT - 0.9:
		var offset := 0.0 if row % 2 == 0 else (1.5 if _gaps else 0.7)
		var x := -WALL_HALF_WIDTH + 0.9 + offset
		while x < WALL_HALF_WIDTH - 0.8:
			var step_x := 3.0 if _gaps else 1.45
			var jitter_x := rng.randf_range(-0.2, 0.2)
			var jitter_y := rng.randf_range(-0.1, 0.1)
			if row == 0 or rng.randf() > 0.15: # (a few missing, none on the first row)
				var tile_top := top + jitter_y
				var size := TILE_SIZE
				if _junk:
					size = Vector3(rng.randf_range(0.4, 1.0), rng.randf_range(0.1, 0.35), rng.randf_range(0.12, 0.45))
				_box(Vector3(x + jitter_x, tile_top - size.y * 0.5, size.z * 0.5), size)
				_tiles.append(Vector3(x + jitter_x, tile_top, size.z))
			x += step_x
		top += (2.2 if _gaps else ROW_GAP)
		row += 1


func _physics_process(_delta: float) -> void:
	_frame += 1
	_phase_frame += 1
	for action: StringName in _released:
		if _keys:
			_key(action, false)
		else:
			Input.action_release(action)
	_released.clear()
	var feet_now := [climb.feet.along(&"left"), climb.feet.along(&"right"), climb.feet.height(&"left"), climb.feet.height(&"right"), climb.feet.stance]
	if climb.state == PlayerClimb.State.HOP: # (every mode: the legs and the head through a hop)
		_in_hop = true
		if climb._hop_dir.y > 0.35 and climb._hop_t > 0.3:
			_hop_head_up = maxf(_hop_head_up, climb.ledge_hands.head_pitch)
	elif _in_hop:
		_in_hop = false
		for i in 5:
			_feet_jump = maxf(_feet_jump, absf(float(feet_now[i]) - float(_feet_before[i])))
	_feet_before = feet_now
	if climb.state == PlayerClimb.State.HANG:
		_hang_frames += 1
		_highest = maxf(_highest, player.global_position.y)
		var err := 0.0
		for side: StringName in [&"left", &"right"]:
			if climb.hands.targets.has(side) and climb.hands.debug_wrist.has(side) and climb.hands.weight > 0.9 and not (side == climb._hint_side and climb._hint_amount > 0.02): # (the hand that stretches toward the next edge is out of reach of its target on purpose)
				err = maxf(err, (climb.hands.debug_wrist[side] as Vector3).distance_to(climb.hands.targets[side] as Vector3))
		if climb._time > 0.5:
			_hand_error_worst = maxf(_hand_error_worst, err)
	if not _check:
		return
	if _frame > TIMEOUT_FRAMES:
		_fail("timed out in %s (y %.2f, state %d)" % [_phase, player.global_position.y, climb.state])
		return
	match _phase:
		"settle":
			_set_move(Vector2.ZERO)
			if _phase_frame > 60:
				_next("run")
		"run":
			_set_move(Vector2(0.0, -1.0))
			if false:
				var res := ClimbProbe.find(player.get_world_3d(), player.global_position, Vector3(0.0, 0.0, -1.0), player.collision_mask, [player.get_rid()])
				print("PROBE z ", snappedf(player.global_position.z, 0.01), " y ", snappedf(player.global_position.y, 0.01), " -> ", res, " last reason ", ClimbProbe.debug_reason)
			if (_world_root.global_transform.affine_inverse() * player.global_position).z < 1.9:
				_press(&"jump")
				_next("jump")
		"jump":
			if "--probe-debug" in OS.get_cmdline_user_args() and _phase_frame % 4 == 0:
				var res := ClimbProbe.find(player.get_world_3d(), player.global_position, Vector3(0.0, 0.0, -1.0), player.collision_mask, [player.get_rid()])
				print("PROBE z ", snappedf(player.global_position.z, 0.01), " y ", snappedf(player.global_position.y, 0.01), " vy ", snappedf(player.velocity.y, 0.1), " -> ", res.get("top", "none"), " reason ", ClimbProbe.debug_reason, " cooldown ", climb._cooldown, " on_floor ", player.is_on_floor())
			if climb.state == PlayerClimb.State.HANG:
				_next("up" if _gaps else "hint")
			elif _phase_frame > 150:
				_fail("never caught the first tile (z %.2f y %.2f)" % [player.global_position.z, player.global_position.y])
		"hint": # holding a direction with an edge there, without the action key: the nearer arm stretches toward it (and nothing hops); letting go, it comes back
			if not climb.ready_for_input():
				return
			if _hint_stage == 0 and not _compared:
				_compared = true
				_compare_native()
			if _hint_stage == 0:
				_set_move(Vector2(0.0, -1.0))
				_hint_frames += 1
				var rest_target: Vector3 = climb._hold_targets.get(climb._hint_side, Vector3.ZERO)
				if _hint_frames > 6:
					_hint_peak = maxf(_hint_peak, climb._hint_amount)
					_look_up_peak = maxf(_look_up_peak, climb.ledge_hands.head_pitch)
					if climb.hands.targets.has(climb._hint_side):
						_hint_rise = maxf(_hint_rise, (climb.hands.targets[climb._hint_side] as Vector3).y - ((climb._ledge["point"] as Vector3).y - 0.1))
				if climb.state != PlayerClimb.State.HANG:
					_failures.append("the hint (a direction held without the action key) started a hop or a pull-up")
					_finish()
					return
				if _hint_frames > 60:
					_look_mult_a = climb._look_mult
					_hint_stage = 1
					_hint_frames = 0
			elif _hint_stage == 1: # (the direction let go, then up-right held: the head faces right (a turn to the right is negative), with a different strength this time)
				_set_move(Vector2.ZERO)
				_hint_frames += 1
				if _hint_frames > 40:
					_hint_stage = 2
					_hint_frames = 0
			elif _hint_stage == 2:
				_set_move(Vector2(1.0, -1.0))
				_hint_frames += 1
				if _hint_frames > 8:
					_look_right_peak = maxf(_look_right_peak, -climb.ledge_hands.head_yaw)
				if _hint_frames > 70:
					_look_mult_b = climb._look_mult
					_hint_stage = 3
					_hint_frames = 0
			else:
				_set_move(Vector2.ZERO)
				_hint_frames += 1
				if _hint_frames > 40:
					_hint_after = climb._hint_amount
					_next("hold")
		"hold": # the action key and forward held down together, never let go: the hops follow one another by themselves (continuous climbing)
			if _cont_run == 0:
				_hold_hops0 = climb.hops_made
				_hold_y0 = player.global_position.y
			_cont_run += 1
			_set_move(Vector2(0.0, -1.0))
			if _keys:
				_key(&"jump", true)
			else:
				Input.action_press(&"jump")
			if climb.state == PlayerClimb.State.FREE:
				_failures.append("continuous climbing let go of the wall")
				_finish()
				return
			if _cont_run > 600 or climb.hops_made - _hold_hops0 >= 4:
				if _keys:
					_key(&"jump", false)
				else:
					Input.action_release(&"jump")
				_set_move(Vector2.ZERO)
				_hold_hops = climb.hops_made - _hold_hops0
				_hops_up += _hold_hops # (they went up too)
				_hold_rise = player.global_position.y - _hold_y0
				_pace_up_start = Engine.get_physics_frames()
				_pace_up_y = player.global_position.y
				_next("up")
		"up": # forward + the action key on every ready moment: climb to the top
			if _human:
				_human_step(true)
			else:
				_climb_step(Vector2(0.0, -1.0), _hops_up)
		"stand": # on top of the wall after the pull-up
			if _pace_up_end == 0:
				_pace_up_end = Engine.get_physics_frames()
			_set_move(Vector2.ZERO)
			if _phase_frame > 60:
				if absf(player.global_position.y - WALL_HEIGHT) > 0.2 or not player.is_on_floor():
					_fail("not standing on top of the wall (y %.2f)" % player.global_position.y)
				else:
					_mantled_top = true
					if _gaps:
						_finish()
					else:
						_next("lower")
		"lower": # at the edge facing off it: crouch lowers into a hang from the wall's top
			_set_move(Vector2.ZERO)
			if _phase_frame == 1:
				var local := _world_root.global_transform.affine_inverse() * player.global_position
				player.global_position = _world_root.transform * Vector3(local.x, WALL_HEIGHT, -0.3)
				player.velocity = Vector3.ZERO
				climb.face(_world_root.global_basis * Vector3(0.0, 0.0, 1.0), 1.0)
			elif _phase_frame == 12:
				_press(&"crouch")
			elif _phase_frame > 20 and climb.state == PlayerClimb.State.HANG:
				_next("side_right")
			elif _phase_frame > 400:
				_fail("crouch at the wall's top did not hang")
		"side_right":
			_sideways(1.0)
		"side_left":
			_sideways(-1.0)
		"down_a":
			if _pace_down_start == 0:
				_pace_down_start = Engine.get_physics_frames()
				_pace_down_y = player.global_position.y # (a few hops down first: the diagonals are tried from the middle of the wall, where there is an edge above as well)
			if _human:
				_human_step(false, 4, "diag")
			else:
				_climb_step(Vector2(0.0, 1.0), _hops_down, 4, "diag")
		"diag":
			_diagonals()
		"down":
			if _human:
				_human_step(false)
			else:
				_climb_step(Vector2(0.0, 1.0), _hops_down)
		"drop":
			if _pace_down_end == 0:
				_pace_down_end = Engine.get_physics_frames()
				_pace_down_y_end = player.global_position.y
			_set_move(Vector2.ZERO)
			if _phase_frame == 20 and climb.state == PlayerClimb.State.HANG:
				_press(&"crouch")
			elif _phase_frame > 200:
				_finish()


func _phase_frame_wait(frames: int, next_phase: String) -> void:
	_set_move(Vector2.ZERO)
	if _phase_frame >= frames:
		_next(next_phase)


## Hold the direction and press the action key whenever the body is ready; count the hops; the phase ends when the edge found is the last one (nothing in that direction).
func _climb_step(direction: Vector2, _counter: int, limit := -1, next_phase := "") -> void:
	var held := _held if _held != Vector2.ZERO else direction
	_set_move(held)
	if climb.state == PlayerClimb.State.FREE:
		if direction.y < 0.0 and player.global_position.y > WALL_HEIGHT - 0.6 and _hops_up > (2 if _gaps else 5): # (the pull-up onto the wall's top: forward on its edge)
			_next("stand")
			return
		_falls += 1
		_fail("the climb let go while going %s at y %.2f" % ["up" if direction.y < 0.0 else "down", player.global_position.y])
		return
	if climb.state == PlayerClimb.State.HOP: # (the hop has begun: the direction goes back to the way the climb is going)
		_held = Vector2.ZERO
		return
	if climb.state != PlayerClimb.State.HANG or not climb.ready_for_input():
		_hop_pending = false
		return
	if _hop_pending:
		return
	if limit >= 0 and _hops_down >= limit and next_phase != "":
		_next(next_phase)
		return
	var up := direction.y < 0.0
	var way := Vector2(0.0, 1.0 if up else -1.0)
	var next := ClimbProbe.find_next(player.get_world_3d(), climb._ledge, way, player.collision_mask, [player.get_rid()])
	if next.is_empty():
		# nothing straight that way: a person goes round it, up-right, up-left, then along the wall (the next edge up is found from there)
		var detours: Array[Vector2] = [Vector2(0.7, 0.7 if up else -0.7), Vector2(-0.7, 0.7 if up else -0.7), Vector2(1.0, 0.0), Vector2(-1.0, 0.0)]
		if up and player.global_position.y > WALL_HEIGHT - 2.2: # (the last edge under the wall's top: the top is pulled up onto, with forward alone)
			_pull_up_frames += 1
			if _pull_up_frames > 600:
				_fail("hanging at y %.2f with nothing above and no pull-up" % player.global_position.y)
			return
		for detour in detours:
			var dest := ClimbProbe.find_next(player.get_world_3d(), climb._ledge, detour, player.collision_mask, [player.get_rid()])
			if not dest.is_empty() and not ClimbProbe.find_next(player.get_world_3d(), dest, way, player.collision_mask, [player.get_rid()]).is_empty(): # (a detour that leads on: from there the way it is going is open)
				_held = Vector2(detour.x, -detour.y)
				_set_move(_held)
				_press(&"jump")
				_hop_pending = true
				_detours += 1
				return
		if up:
			_fail("a dead end at y %.2f: nothing above, aside or diagonal" % player.global_position.y)
		else:
			_next("drop")
		return
	_press(&"jump")
	_hop_pending = true
	if up:
		_hops_up += 1
	else:
		_hops_down += 1


## What a player sees: the tiles of the wall, as places in the world (the lab knows where it put them; the climb's own edge search is never asked). The one to go for from `from` (the edge held): up = above
## within a jump and arms' reach and nearest straight up; down = below; none: a tile aside (same height) from which one is in reach. Returns {"tile": the lip point, "dir": the keys to hold} or {}.
func _visible_target(from: Vector3, up: bool) -> Dictionary:
	var normal := _world_root.global_basis * Vector3(0.0, 0.0, 1.0)
	var right := (-normal).cross(Vector3.UP).normalized()
	var best := {}
	var best_score := 1e9
	var seen: Array[Vector3] = _perceive(from) # (what is in sight: found by looking at the wall, not read from the lab's own list of tiles)
	for world_tile in seen:
		var rel := world_tile - from
		var du := rel.dot(right)
		var dv := rel.y
		var dv_up := Vector2(1.6, 2.9) if _gaps else Vector2(0.6, 1.55)
		var dv_down := Vector2(-3.6, -1.7) if _gaps else Vector2(-1.9, -0.7)
		if up and (dv < dv_up.x or dv > dv_up.y):
			continue
		if not up and (dv > dv_down.y or dv < dv_down.x):
			continue
		if absf(du) > (2.6 if _gaps else 1.7):
			continue
		var score := absf(du) + absf(dv - ((2.2 if _gaps else 1.2) if up else (-2.2 if _gaps else -1.4))) * 0.3
		if score < best_score:
			best_score = score
			best = {"tile": world_tile, "du": du, "dv": dv}
	if not best.is_empty():
		return best
	# nothing that way from here: a tile aside, from which something is in reach (a person goes round the gap)
	for world_tile in seen:
		var rel := world_tile - from
		var du := rel.dot(right)
		if absf(rel.y) > 0.35 or absf(du) < 0.7 or absf(du) > 1.9:
			continue
		var onward := _visible_target_from(world_tile, up)
		if onward and absf(du) < best_score:
			best_score = absf(du)
			best = {"tile": world_tile, "du": du, "dv": rel.y}
	return best


## Looking at the wall from a viewpoint in front of it, as an eye (a camera) does: rays are cast over a grid of the wall around `from`, the depth each one hits is compared with the wall's plane, and
## the cells that stand out from it (more than 10 cm) are grouped into shapes: each shape is an edge in sight, at the middle of its width and the height of its top. The wall's own top, where the
## rays begin to pass over it, is one too. Nothing here knows how the wall was built, or asks the climb where an edge is.
func _perceive(from: Vector3) -> Array[Vector3]:
	var normal := _world_root.global_basis * Vector3(0.0, 0.0, 1.0)
	var right := (-normal).cross(Vector3.UP).normalized()
	var space := get_world_3d().direct_space_state
	var plane_point := from - normal * 0.22 # (a point on the wall's plane: the held edge's face is 0.22 in front of it, the wall behind)
	var viewpoint := from + normal * 3.5 + Vector3.UP * 0.3
	var step := 0.05
	var cols := int(4.4 / step)
	var rows := int(5.0 / step)
	var depths := {} # Vector2i(col, row) -> how far in front of `plane_point` the ray hit (m), along the wall's normal
	var votes := {} # the depth (to 2 cm) most rays hit at is the wall's surface
	for col in cols:
		var du := -2.2 + col * step
		for row in rows:
			var dv := -2.6 + row * step
			var target := plane_point + right * du + Vector3.UP * dv
			var query := PhysicsRayQueryParameters3D.create(viewpoint, viewpoint + (target - viewpoint) * 1.6, 1, [player.get_rid()])
			var hit := space.intersect_ray(query)
			if hit.is_empty():
				continue
			var depth := ((hit["position"] as Vector3) - plane_point).dot(normal)
			depths[Vector2i(col, row)] = depth
			var bin := roundi(depth / 0.02)
			votes[bin] = int(votes.get(bin, 0)) + 1
	var wall_bin := 0
	var most := -1
	for bin: int in votes:
		if int(votes[bin]) > most:
			most = int(votes[bin])
			wall_bin = bin
	var wall_depth := wall_bin * 0.02
	var stands_out := {} # Vector2i(col, row) -> true: the cells that stand out from the wall
	var wall_top := -1000.0
	for cell: Vector2i in depths:
		var depth: float = depths[cell]
		if depth - wall_depth > 0.1:
			stands_out[cell] = true
		elif absf(depth - wall_depth) < 0.06 and absf(-2.2 + cell.x * step) < 0.1:
			wall_top = maxf(wall_top, from.y + (-2.6 + cell.y * step))
	var found: Array[Vector3] = []
	var seen_cells := {}
	for cell: Vector2i in stands_out:
		if seen_cells.has(cell):
			continue
		var queue: Array[Vector2i] = [cell]
		seen_cells[cell] = true
		var members: Array[Vector2i] = []
		while not queue.is_empty():
			var current: Vector2i = queue.pop_back()
			members.append(current)
			for offset in [Vector2i(1, 0), Vector2i(-1, 0), Vector2i(0, 1), Vector2i(0, -1)]:
				var next: Vector2i = current + offset
				if stands_out.has(next) and not seen_cells.has(next):
					seen_cells[next] = true
					queue.append(next)
		if members.size() < 8:
			continue
		var min_col := 100000
		var max_col := -1
		var max_row := -1
		var depth_front := 0.0
		for member in members:
			min_col = mini(min_col, member.x)
			max_col = maxi(max_col, member.x)
			max_row = maxi(max_row, member.y)
			depth_front = maxf(depth_front, float(depths[member]))
		var du_mid := -2.2 + (min_col + max_col) * 0.5 * step
		var dv_top := -2.6 + (max_row + 0.5) * step
		found.append(plane_point + normal * wall_depth + right * du_mid + Vector3.UP * dv_top + normal * (depth_front - wall_depth))
	if wall_top > -999.0 and wall_top < from.y + 2.4:
		found.append(plane_point + normal * wall_depth + Vector3.UP * (wall_top - plane_point.y)) # (the top of the wall is an edge in sight too: straight above)
	return found


func _visible_target_from(from: Vector3, up: bool) -> bool:
	var normal := _world_root.global_basis * Vector3(0.0, 0.0, 1.0)
	var right := (-normal).cross(Vector3.UP).normalized()
	for world_tile in _perceive(from): # (looked at from that tile)
		var rel: Vector3 = world_tile - from
		if absf(rel.dot(right)) <= 1.7 and ((up and rel.y >= 0.6 and rel.y <= 1.55) or (not up and rel.y <= -0.7 and rel.y >= -1.9)):
			return true
	return false


## One step of a player going up or down the wall by eye: pick a tile, hold the keys toward it (eight directions: straight, or diagonal when it is clearly to a side), press the action key, release
## the direction once the hop has started, then see which tile it landed on.
func _human_step(up: bool, limit := -1, next_phase := "") -> void:
	if climb.state == PlayerClimb.State.FREE:
		if not climb._leap_target.is_empty(): # (a gap leap is in the air: the catch comes)
			if _human_waiting:
				_human_waiting = false
				_human_hops += 1
			_set_move(Vector2.ZERO)
			return
		if up and player.global_position.y > WALL_HEIGHT - 0.6 and _hops_up > (2 if _gaps else 5):
			_set_move(Vector2.ZERO)
			_next("stand")
			return
		_fail("the player let go (a key press that was not a hop) at y %.2f (last leap refused: %s)" % [player.global_position.y, climb.leap_reject])
		return
	if climb.state == PlayerClimb.State.HOP:
		if _human_waiting:
			_human_waiting = false
			_human_hops += 1
		_set_move(Vector2.ZERO) # (the keys are let go once the hop has begun)
		return
	if climb.state != PlayerClimb.State.HANG:
		return
	if _human_landing and not _human_waiting: # (the hop is over: did it go the way the keys said? (the climb takes the nearest edge that way, not a particular one))
		_human_landing = false
		var landed := (climb._ledge["point"] as Vector3)
		var moved := landed - _human_from
		var right := (-(climb._ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
		var wrong := false
		if _human_keys.y < 0.0 and moved.y < 0.3: # (up held: it went up)
			wrong = true
		if _human_keys.y > 0.0 and moved.y > -0.3: # (down held: it went down)
			wrong = true
		if _human_keys.x != 0.0 and signf(moved.dot(right)) != signf(_human_keys.x): # (a side held: it went to that side)
			wrong = true
		if wrong:
			_human_off_target += 1
	if not climb.ready_for_input():
		_set_move(Vector2.ZERO)
		return
	if limit >= 0 and _hops_down >= limit and next_phase != "":
		_set_move(Vector2.ZERO)
		_next(next_phase)
		return
	if _human_waiting: # (the key was pressed and nothing began: a miss)
		_human_waiting_frames += 1
		if _human_waiting_frames > 8:
			_human_waiting = false
			_human_landing = false
			_human_misses += 1
			_set_move(Vector2.ZERO)
		return
	var from := climb._ledge["point"] as Vector3
	if up and player.global_position.y > WALL_HEIGHT - 2.2: # (the last edge under the wall's top: forward alone pulls up onto it)
		_set_move(Vector2(0.0, -1.0))
		_pull_up_frames += 1
		if _pull_up_frames > 600:
			_fail("hanging near the top (y %.2f) without pulling up" % player.global_position.y)
		return
	var target := _visible_target(from, up)
	if target.is_empty():
		_set_move(Vector2.ZERO)
		if up:
			_fail("no tile in sight to go to from y %.2f" % from.y)
		else:
			_next("drop")
		return
	var du: float = target["du"]
	var dv: float = target["dv"]
	var keys := Vector2.ZERO
	keys.y = -signf(dv) if absf(dv) >= 0.35 else 0.0 # (forward is up)
	keys.x = signf(du) if absf(du) > maxf(0.3 * absf(dv), 0.3) else 0.0
	_human_aim = target["tile"]
	_human_from = from
	_human_keys = keys # (x to the right; y negative for forward = up)
	_set_move(keys)
	_press(&"jump")
	_human_waiting = true
	_human_waiting_frames = 0
	_human_landing = true
	if absf(dv) < 0.35:
		_hops_side += 0 # (a sideways step on the way: counted as a detour)
		_detours += 1
	elif up:
		_hops_up += 1
	else:
		_hops_down += 1


var _human_waiting := false
var _human_waiting_frames := 0
var _human_landing := false
var _human_aim := Vector3.ZERO
var _human_from := Vector3.ZERO
var _human_keys := Vector2.ZERO
var _human_hops := 0
var _human_misses := 0
var _human_off_target := 0


func _sideways(sign: float) -> void:
	_set_move(Vector2(sign, 0.0))
	if climb.state != PlayerClimb.State.HANG or not climb.ready_for_input():
		_hop_pending = false
		return
	if _hop_pending:
		return
	_sideways_done += 1
	if _sideways_done > 2:
		_sideways_done = 0
		_next("side_left" if sign > 0.0 else "down_a")
		return
	var found := ClimbProbe.find_next(player.get_world_3d(), climb._ledge, Vector2(sign, 0.0), player.collision_mask, [player.get_rid()])
	if found.is_empty():
		_sideways_done = 99
		return
	_press(&"jump")
	_hop_pending = true
	_hops_side += 1


var _held := Vector2.ZERO ## the direction held while a detour's hop begins
var _detours := 0
var _sideways_done := 0
var _diag_index := 0
var _diag_waiting := false
var _hops_diag := 0
const DIAGONALS := [Vector2(0.7, 0.7), Vector2(-0.7, 0.7), Vector2(-0.7, -0.7), Vector2(0.7, -0.7)] ## up-right, up-left, down-left, down-right


## One hop in each diagonal (the direction held is a mix of sideways and up / down): the edge found has to be off to that side and above / below.
func _diagonals() -> void:
	if _diag_waiting and climb.state == PlayerClimb.State.HOP: # (the hop has begun: the next diagonal may be held now)
		_diag_waiting = false
		_diag_index += 1
	elif _diag_waiting and climb.state != PlayerClimb.State.HANG:
		_failures.append("the key pressed with %s held did not hop (state %d)" % [DIAGONALS[mini(_diag_index, DIAGONALS.size() - 1)], climb.state])
		_finish()
		return
	var direction: Vector2 = DIAGONALS[mini(_diag_index, DIAGONALS.size() - 1)]
	_set_move(Vector2(direction.x, -direction.y))
	if climb.state != PlayerClimb.State.HANG or not climb.ready_for_input():
		_hop_pending = false
		return
	if _hop_pending:
		return
	if _diag_index >= DIAGONALS.size():
		_next("down")
		return
	var before := (climb._ledge["point"] as Vector3)
	var found := ClimbProbe.find_next(player.get_world_3d(), climb._ledge, direction, player.collision_mask, [player.get_rid()])
	if found.is_empty():
		_diag_index += 1 # (nothing that way on this wall: it is not a failure, the wall has gaps)
		return
	var moved: Vector3 = (found["point"] as Vector3) - before
	var right := (-(climb._ledge["normal"] as Vector3)).cross(Vector3.UP).normalized()
	if signf(moved.dot(right)) != signf(direction.x) or signf(moved.y) != signf(direction.y):
		_failures.append("the diagonal hop %s went %s (along %.2f, up %.2f)" % [direction, "the wrong way", moved.dot(right), moved.y])
	_press(&"jump")
	_hop_pending = true
	_diag_waiting = true
	_hops_diag += 1


## The direction the player holds. Normally through the player's input override; with `--real-input` through the real input actions (move_forward / move_back / move_left / move_right and jump
## pressed as a key would be), so that the whole climb is driven the way a player's keys drive it.
## The native edge finder (ClimbProbeNative) and the script it ports, asked the same questions from the ledge the character hangs on: sixteen directions, then `find` from the ground and `follow`.
func _compare_native() -> void:
	if not ClassDB.class_exists(&"ClimbProbeNative"):
		return
	var world := player.get_world_3d()
	var ex: Array[RID] = [player.get_rid()]
	var ledge: Dictionary = climb._ledge
	for i in 16:
		var angle := TAU * float(i) / 16.0
		var dir := Vector2(cos(angle), sin(angle))
		ClimbProbe.use_native = true
		var a := ClimbProbe.find_next(world, ledge, dir, player.collision_mask, ex)
		ClimbProbe.use_native = false
		var b := ClimbProbe.find_next(world, ledge, dir, player.collision_mask, ex)
		ClimbProbe.use_native = true
		_native_checked += 1
		if not _same_ledge(a, b):
			_native_diffs += 1
	var feet := player.global_position
	for dir3 in [Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 0, 1), -(ledge["normal"] as Vector3)]:
		ClimbProbe.use_native = true
		var a2 := ClimbProbe.find(world, feet, dir3, player.collision_mask, ex)
		var a3 := ClimbProbe.follow(world, ledge, (ledge["point"] as Vector3) + Vector3(0.3, 0.0, 0.0), player.collision_mask, ex)
		ClimbProbe.use_native = false
		var b2 := ClimbProbe.find(world, feet, dir3, player.collision_mask, ex)
		var b3 := ClimbProbe.follow(world, ledge, (ledge["point"] as Vector3) + Vector3(0.3, 0.0, 0.0), player.collision_mask, ex)
		ClimbProbe.use_native = true
		_native_checked += 2
		if not _same_ledge(a2, b2):
			_native_diffs += 1
		if not _same_ledge(a3, b3):
			_native_diffs += 1


func _same_ledge(a: Dictionary, b: Dictionary) -> bool:
	if a.is_empty() or b.is_empty():
		return a.is_empty() and b.is_empty()
	return (a["point"] as Vector3).distance_to(b["point"] as Vector3) < 0.001 and (a["normal"] as Vector3).distance_to(b["normal"] as Vector3) < 0.001 and absf(float(a["top"]) - float(b["top"])) < 0.001


func _set_move(direction: Vector2) -> void:
	if not _real_input:
		player.movement_input_override = direction
		return
	player.movement_input_override = null
	for pair in [[&"move_left", maxf(-direction.x, 0.0)], [&"move_right", maxf(direction.x, 0.0)], [&"move_forward", maxf(-direction.y, 0.0)], [&"move_back", maxf(direction.y, 0.0)]]:
		if _keys:
			_key(pair[0], float(pair[1]) > 0.0)
		elif float(pair[1]) > 0.0:
			Input.action_press(pair[0], float(pair[1]))
		else:
			Input.action_release(pair[0])


## A key of the action goes down or up: an InputEventKey made from the project's own binding of the action, sent through the engine's input path as if the keyboard had sent it.
func _key(action: StringName, down: bool) -> void:
	if bool(_held_keys.get(action, false)) == down:
		return
	for event in InputMap.action_get_events(action):
		if event is InputEventKey:
			var key := (event as InputEventKey).duplicate() as InputEventKey
			key.pressed = down
			Input.parse_input_event(key)
			Input.flush_buffered_events() # (delivered now: it counts as pressed in this physics frame, as a key pressed between two frames does for the next)
			_held_keys[action] = down
			return
	if down:
		Input.action_press(action)
	else:
		Input.action_release(action)
	_held_keys[action] = down


func _press(action: StringName) -> void:
	if _keys:
		_key(action, true)
	else:
		Input.action_press(action)
	_released.append(action)


func _next(phase: String) -> void:
	_phase = phase
	_human_waiting = false
	_human_landing = false
	if _joint_log != null:
		_joint_log.phase = phase
		_joint_log.mark("phase " + phase)
	_phase_frame = 0
	_hop_pending = false


func _fail(reason: String) -> void:
	_failures.append(reason)
	_finish()


func _process(_delta: float) -> void:
	if _camera != null:
		if not _camera.current:
			_camera.make_current()
		var focus := player.global_position + Vector3(0.0, 1.0, 0.0)
		_focus = focus if _focus == Vector3.ZERO else _focus.lerp(focus, clampf(_delta * 4.0, 0.0, 1.0))
		_camera.look_at_from_position(_focus + Vector3(1.3, 0.3, 1.7), _focus)


func _finish() -> void:
	if not _mantled_top:
		_failures.append("never pulled up onto the wall's top")
	if _highest < TOP_GOAL:
		_failures.append("only climbed to %.2f m (wanted %.1f)" % [_highest, TOP_GOAL])
	if _hops_up < (3 if _gaps else 8):
		_failures.append("only %d hops up" % _hops_up)
	if _hops_down < 8 and not _gaps:
		_failures.append("only %d hops down" % _hops_down)
	if _hops_side < 2 and not _gaps:
		_failures.append("only %d hops sideways" % _hops_side)
	var worst_turn := 0.0
	var worst_move := 0.0
	var body_wide := 0
	for event: Dictionary in _joint_log.events:
		if String(event["phase"]) in ["settle", "run", "jump", "lower"]: # (the run, the jump and the placement of the lab itself are not the climb)
			continue
		match event["kind"]:
			"turn":
				worst_turn = maxf(worst_turn, event["value"])
			"move":
				worst_move = maxf(worst_move, event["value"])
			"body":
				body_wide += 1
	if worst_turn > SNAP_TURN_MAX:
		_failures.append("a joint turned %.0f deg in one frame (limit %.0f)" % [worst_turn, SNAP_TURN_MAX])
	if body_wide > SNAP_BODY_MAX:
		_failures.append("%d body-wide jumps in the climb (limit %d)" % [body_wide, SNAP_BODY_MAX])
	if _human and (_human_misses > 0):
		_failures.append("%d key presses did not hop (the player aimed at a tile in reach)" % _human_misses)
	if _human and _human_off_target > maxi(_human_hops / 4, 2):
		_failures.append("%d of %d hops went the wrong way for the keys held" % [_human_off_target, _human_hops])
	if not _gaps and (_hint_peak < 0.8 or _hint_rise < 0.2 or _hint_after > 0.1):
		_failures.append("the direction hint: arm stretched %.2f (wanted 0.8+), hand %.2f m above its hold (wanted 0.2+), %.2f left after letting go (wanted under 0.1)" % [_hint_peak, _hint_rise, _hint_after])
	if not _gaps and (_look_up_peak < 0.15 or _look_right_peak < 0.15 or is_equal_approx(_look_mult_a, _look_mult_b)):
		_failures.append("the head did not face the direction held with its own strength each time: up %.2f rad (wanted 0.15+), right %.2f rad (wanted 0.15+), strengths %.2f / %.2f (must differ)" % [_look_up_peak, _look_right_peak, _look_mult_a, _look_mult_b])
	if _gaps and climb._leap_clip_for(Vector2(0.0, 1.0)) == &"":
		_failures.append("the generated leap clips are not in the animation library")
	if _native_diffs > 0:
		_failures.append("the native edge finder differs from the script in %d of %d queries" % [_native_diffs, _native_checked])
	if _gaps:
		if climb.leaps_made < 4:
			_failures.append("a sparse wall was climbed with only %d gap leaps (wanted 4+)" % climb.leaps_made)
	elif _hold_hops < 4 or _hold_rise < 2.0:
		_failures.append("holding the action key and forward did not keep climbing: %d hops, %.2f m up in %d frames (wanted 4+ hops, 2+ m)" % [_hold_hops, _hold_rise, _cont_run])
	if _feet_jump > 0.05:
		_failures.append("a foot jumped %.3f m (or the stance) when a hop ended (limit 0.05)" % _feet_jump)
	var third_person := is_instance_valid(player.camera) and not player.camera.current # (in first person the view is the head: it is not turned)
	if third_person and not _gaps and _hop_head_up < 0.12:
		_failures.append("the head did not look up while the character hopped up (%.2f rad, wanted 0.12+)" % _hop_head_up)
	if _hops_diag < 2 and not _gaps:
		_failures.append("only %d diagonal hops" % _hops_diag)
	if _hand_error_worst > 0.1:
		_failures.append("a hand was %.3f m from its hold in the hang (limit 0.1)" % _hand_error_worst)
	var up_pace := (_highest - _pace_up_y) / maxf(float(_pace_up_end - _pace_up_start) / 60.0, 0.01)
	var down_pace := (_pace_down_y - _pace_down_y_end) / maxf(float(_pace_down_end - _pace_down_start) / 60.0, 0.01)
	print("TALL_PACE up %.2f m/s (%.1f m in %.1f s), down %.2f m/s (%.1f m in %.1f s)" % [up_pace, _highest - _pace_up_y, float(_pace_up_end - _pace_up_start) / 60.0, down_pace, _pace_down_y - _pace_down_y_end, float(_pace_down_end - _pace_down_start) / 60.0])
	print("TALL_CHECK %s human=%s/%d/miss%d/off%d real_input=%s detours=%d highest=%.2f hops up/down/side/diag=%d/%d/%d/%d snaps=turn%.0f/move%.0f/body%d hint=%.2f/%.2f/%.2f look=up%.2f/right%.2f feet_jump=%.3f hold=%d/%.1f native=%d/%d hand_error=%.3f tiles=%d hang_frames=%d %s" % [
			"PASS" if _failures.is_empty() else "FAIL", str(_human), _human_hops, _human_misses, _human_off_target, str(_real_input), _detours, _highest, _hops_up, _hops_down, _hops_side, _hops_diag, worst_turn, worst_move, body_wide, _hint_peak, _hint_rise, _hint_after, _look_up_peak, _look_right_peak, _feet_jump, _hold_hops, _hold_rise, _native_diffs, _native_checked, _hand_error_worst, _tiles.size(), _hang_frames, "; ".join(_failures)])
	get_tree().quit()

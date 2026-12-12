extends Node
## Live whole-skeleton joint log: every time the skeleton's FINAL pose is published (after the animation, the foot IK, the hand and arm modifiers: what is drawn) each joint's local turn (against its
## parent) and its skeleton-space move since the last frame are measured, and a joint whose turn (or move) is more than MARGIN times the largest of its own last WINDOW frames (and over a floor) is a
## snap: the same rule as the foot IK v2 lab's joint flash (`foot_ik_v2_joint_flash.gd`), over every bone of the body (fingers, arms, spine, neck, head, legs), not only the legs.
## A frame over the reference is only a SNAP when the motion does not go on: the next frame's turn (or move) is under half of it (a spike that comes back or stops). A joint that goes on moving that fast
## is a fast motion starting (a swing, a roll, a fall) and is counted apart (`fast_count`). When BODY_WIDE joints or more are over their reference in one frame it is one body-wide jump (a teleport, a clip
## switch, the camera rig), not that many joint snaps.
## `setup` it with the skeleton; headless it prints each snap as it happens and a summary when it leaves the tree; with `trace_path` it also writes every frame's joints (JSONL, `scripts/analyze_joint_trace.gd`
## reads it back).
##
## Attached to a lab by its `--joint-log` flag (item_lab.gd, general_playground.gd): `--joint-log` prints snaps, `--joint-log=trace` also writes user://skeleton_joints.jsonl.

const WINDOW := 120
const MARGIN := 1.5
const FLOOR_DEG := 4.0
const FLOOR_METERS := 0.04
const WARMUP_FRAMES := 30
const TELEPORT_METERS := 0.5 ## the whole skeleton moving farther than this in a frame (a teleport: the checks place the player) restarts the history
const CONTINUES := 0.5 ## the next frame's motion at least this share of the candidate's: it goes on, it is a fast motion not a snap
const BODY_WIDE := 8 ## this many joints over their reference in one frame: one body-wide jump
const TRACE_PATH := "user://skeleton_joints.jsonl"

var snap_count := 0
var fast_count := 0
var body_wide_count := 0
var frame_count := 0
var print_each := true
var phase := "" ## what the lab is doing: the events below carry it
var events: Array[Dictionary] = [] ## every snap and body-wide jump: {phase, frame, kind (turn / move / body), bone, value (deg / cm / joints), window}
var _skeleton: Skeleton3D
var _names: PackedStringArray = []
var _parents: PackedInt32Array = []
var _last_rot: Array[Quaternion] = []
var _last_pos: Array[Vector3] = []
var _turns: Array = [] # per bone: the last WINDOW turns
var _moves: Array = []
var _worst: Dictionary = {} # "bone kind" -> {value, ratio, frame}
var _pending: Array = [] # candidates of the last frame: [bone, kind, value, window max, frame]
var _last_origin := Vector3.ZERO
var _last_frame := -1
var _have_last := false
var _trace_file: FileAccess
var _label := ""
var _anim_player: AnimationPlayer
var _last_clip: StringName = &""


func setup(skeleton: Skeleton3D, label: String = "", trace: bool = false, anim_player: AnimationPlayer = null) -> Node:
	_skeleton = skeleton
	_anim_player = anim_player
	_label = label
	for b in skeleton.get_bone_count():
		_names.append(skeleton.get_bone_name(b))
		_parents.append(skeleton.get_bone_parent(b))
		_last_rot.append(Quaternion.IDENTITY)
		_last_pos.append(Vector3.ZERO)
		_turns.append([])
		_moves.append([])
	if trace:
		_trace_file = FileAccess.open(TRACE_PATH, FileAccess.WRITE)
	skeleton.skeleton_updated.connect(_on_updated)
	return self


func _on_updated() -> void:
	var frame := Engine.get_process_frames()
	if _anim_player != null and _anim_player.current_animation != _last_clip: # (the clip the body plays changed: a snap near it is read against that)
		_last_clip = _anim_player.current_animation
		mark("clip " + String(_last_clip))
	if frame == _last_frame:
		return # (a second publish in the same frame: the same pose)
	_last_frame = frame
	var count := _names.size()
	var rot: Array[Quaternion] = []
	var pos: Array[Vector3] = []
	rot.resize(count)
	pos.resize(count)
	var globals: Array[Transform3D] = []
	globals.resize(count)
	for b in count:
		globals[b] = _skeleton.get_bone_global_pose(b)
		pos[b] = globals[b].origin
	for b in count:
		var parent_basis := globals[_parents[b]].basis.orthonormalized() if _parents[b] >= 0 else Basis.IDENTITY
		rot[b] = (parent_basis.inverse() * globals[b].basis.orthonormalized()).get_rotation_quaternion()
	var origin := _skeleton.global_position
	if _have_last and origin.distance_to(_last_origin) > TELEPORT_METERS:
		_have_last = false
		for b in count:
			(_turns[b] as Array).clear()
			(_moves[b] as Array).clear()
	_last_origin = origin
	if _have_last:
		var turns := PackedFloat64Array()
		var moves := PackedFloat64Array()
		turns.resize(count)
		moves.resize(count)
		for b in count:
			turns[b] = _turn(_last_rot[b], rot[b])
			moves[b] = _last_pos[b].distance_to(pos[b]) * 100.0
		_resolve(turns, moves) # (last frame's candidates: does the motion go on?)
		var candidates: Array = []
		for b in count:
			_check(b, frame, turns[b], moves[b] / 100.0, candidates)
		if candidates.size() >= BODY_WIDE:
			body_wide_count += 1
			var worst_turns: Array = candidates.filter(func(c: Array) -> bool: return c[1] == "turn")
			worst_turns.sort_custom(func(x: Array, y: Array) -> bool: return (x[2] as float) / maxf(x[3] as float, 1.0) > (y[2] as float) / maxf(y[3] as float, 1.0))
			var names := ", ".join(worst_turns.slice(0, 6).map(func(c: Array) -> String: return "%s %.0f" % [String(_names[c[0]]).trim_prefix("mixamorig_"), c[2]]))
			events.append({"phase": phase, "frame": frame, "kind": "body", "bone": names, "value": float(candidates.size()), "window": 0.0})
			if print_each:
				print("[JointLog]%s f%d body-wide jump: %d joints over their reference (%s deg)" % [(" " + _label) if _label != "" else "", frame, candidates.size(), names])
			candidates.clear()
		_pending = candidates
	_have_last = true
	_last_rot = rot
	_last_pos = pos
	frame_count += 1
	if _trace_file != null:
		var joints := {}
		for b in count:
			var p := pos[b]
			var q := rot[b]
			joints[_names[b]] = [snappedf(p.x, 0.0001), snappedf(p.y, 0.0001), snappedf(p.z, 0.0001), snappedf(q.x, 0.00001), snappedf(q.y, 0.00001), snappedf(q.z, 0.00001), snappedf(q.w, 0.00001)]
		_trace_file.store_line(JSON.stringify({"frame": frame, "joints": joints}))


func _turn(a: Quaternion, b: Quaternion) -> float:
	return rad_to_deg(2.0 * acos(clampf(absf(a.dot(b)), 0.0, 1.0)))


func _check(b: int, frame: int, turn: float, move: float, candidates: Array) -> void:
	var turns: Array = _turns[b]
	var moves: Array = _moves[b]
	if turns.size() >= WARMUP_FRAMES:
		var turn_ref := maxf(FLOOR_DEG, (turns.max() as float) * MARGIN)
		if turn > turn_ref:
			candidates.append([b, "turn", turn, turn_ref / MARGIN, frame])
		var move_ref := maxf(FLOOR_METERS, (moves.max() as float) * MARGIN)
		if move > move_ref:
			candidates.append([b, "move", move * 100.0, move_ref / MARGIN * 100.0, frame])
	turns.append(turn)
	moves.append(move)
	if turns.size() > WINDOW:
		turns.pop_front()
		moves.pop_front()


## The candidates of the frame before, now that this frame's motion is known: a snap when it does not go on.
func _resolve(turns: PackedFloat64Array, moves: PackedFloat64Array) -> void:
	for candidate: Array in _pending:
		var b: int = candidate[0]
		var kind: String = candidate[1]
		var next: float = turns[b] if kind == "turn" else moves[b]
		if next >= CONTINUES * (candidate[2] as float):
			fast_count += 1
		else:
			_snap(b, candidate[4] as int, kind, candidate[2] as float, candidate[3] as float)
	_pending = []


func _snap(b: int, frame: int, kind: String, value: float, window_max: float) -> void:
	snap_count += 1
	events.append({"phase": phase, "frame": frame, "kind": kind, "bone": _names[b], "value": value, "window": window_max})
	var key := "%s %s" % [_names[b], kind]
	var ratio := value / maxf(window_max, 0.001)
	if not _worst.has(key) or value > (_worst[key] as Dictionary)["value"]:
		_worst[key] = {"value": value, "ratio": ratio, "frame": frame, "window": window_max}
	if print_each:
		print("[JointLog]%s f%d %s %s %.1f %s (window max %.1f)" % [(" " + _label) if _label != "" else "", frame, _names[b], kind, value, "deg" if kind == "turn" else "cm", window_max])


## The history starts again (the lab put the skeleton somewhere else: the next frame is not a snap of what came before).
func forget() -> void:
	_have_last = false
	_pending.clear()


## A label for the log (what the lab is doing now): printed with its frame so a snap can be read against it.
func mark(text: String) -> void:
	if print_each:
		print("[JointLog]%s f%d mark: %s" % [(" " + _label) if _label != "" else "", Engine.get_process_frames(), text])


func report(top: int = 20) -> void:
	print("[JointLog]%s %d frames, %d snaps (a spike that does not go on), %d fast motions (it goes on), %d body-wide jumps" % [(" " + _label) if _label != "" else "", frame_count, snap_count, fast_count, body_wide_count])
	var keys := _worst.keys()
	keys.sort_custom(func(a: String, c: String) -> bool: return (_worst[a] as Dictionary)["ratio"] > (_worst[c] as Dictionary)["ratio"])
	for i in mini(top, keys.size()):
		var w: Dictionary = _worst[keys[i]]
		print("  %-40s %7.1f (window max %.1f, ratio %.1f) first worst at f%d" % [keys[i], w["value"], w["window"], w["ratio"], w["frame"]])


func _exit_tree() -> void:
	if _trace_file != null:
		_trace_file.close()
	if frame_count > 0:
		report()

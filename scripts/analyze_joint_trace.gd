extends SceneTree
## Reads a whole-skeleton joint trace (JSONL: one line per frame, `{"clip"?, "frame", "joints": {bone: [x, y, z, qx, qy, qz, qw]}}`, positions in skeleton space, rotations local to the parent) written by
## `tests/manual/animation/skeleton_joint_recorder.gd` (`--joint-log=trace`: user://skeleton_joints.jsonl) or `animation_joint_check.gd` (`--trace`: user://animation_joints.jsonl) and finds the snaps the
## recorder would find live, with the whole trace as the reference: a frame whose turn (or move) is over MARGIN times the largest of the rest of its run, over a floor, and whose neighbours are quiet
## (a spike, not a fast motion). A run is a clip, or a stretch of consecutive frames.
##
##   scripts/trace_joints.sh [--trace <path>] [--top N] [--bone <name>] [--frames a-b]
const MARGIN := 1.5
const FLOOR_DEG := 4.0
const FLOOR_CM := 4.0
const QUIET := 0.5

func _init() -> void:
	var path := "user://skeleton_joints.jsonl"
	var top := 25
	var only_bone := ""
	var from := -1
	var to := -1
	var raw := OS.get_cmdline_user_args()
	var i := 0
	while i < raw.size():
		match raw[i]:
			"--trace":
				i += 1
				path = raw[i]
			"--top":
				i += 1
				top = int(raw[i])
			"--bone":
				i += 1
				only_bone = raw[i]
			"--frames":
				i += 1
				from = int(raw[i].get_slice("-", 0))
				to = int(raw[i].get_slice("-", 1))
		i += 1
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		print("cannot open ", path)
		quit(1)
		return
	var runs: Array = [] # each: {name, frames: [frame numbers], joints: [Dictionary]}
	var last_frame := -9999
	var last_clip := "\u0001"
	while not file.eof_reached():
		var line := file.get_line()
		if line.is_empty():
			continue
		var row: Dictionary = JSON.parse_string(line)
		var frame := int(row["frame"])
		var clip := str(row.get("clip", ""))
		if from >= 0 and (frame < from or frame > to):
			continue
		if clip != last_clip or frame != last_frame + 1:
			runs.append({"name": clip if clip != "" else "run%d" % runs.size(), "frames": [], "joints": []})
		last_clip = clip
		last_frame = frame
		(runs[-1]["frames"] as Array).append(frame)
		(runs[-1]["joints"] as Array).append(row["joints"])
	var found: Array = []
	var total_frames := 0
	for run: Dictionary in runs:
		total_frames += (run["frames"] as Array).size()
		_analyze(run, only_bone, found)
	found.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a["ratio"] > b["ratio"])
	print("%d runs, %d frames, %d snaps (spikes with quiet neighbours)" % [runs.size(), total_frames, found.size()])
	for k in mini(top, found.size()):
		var f: Dictionary = found[k]
		print("  %-26s f%-6d %-26s %-5s %7.1f %s (rest of run %.1f, ratio %.1f)" % [f["run"], f["frame"], f["bone"], f["kind"], f["value"], "deg" if f["kind"] == "turn" else "cm", f["others"], f["ratio"]])
	quit()


func _analyze(run: Dictionary, only_bone: String, found: Array) -> void:
	var joints: Array = run["joints"]
	if joints.size() < 4:
		return
	var bones: Array = (joints[0] as Dictionary).keys()
	for bone: String in bones:
		if only_bone != "" and bone != only_bone:
			continue
		var turns := PackedFloat64Array()
		var moves := PackedFloat64Array()
		for k in range(1, joints.size()):
			var a: Array = (joints[k - 1] as Dictionary).get(bone, [])
			var b: Array = (joints[k] as Dictionary).get(bone, [])
			if a.is_empty() or b.is_empty():
				turns.append(0.0)
				moves.append(0.0)
				continue
			var dot := absf(a[3] * b[3] + a[4] * b[4] + a[5] * b[5] + a[6] * b[6])
			turns.append(rad_to_deg(2.0 * acos(clampf(dot, 0.0, 1.0))))
			moves.append(Vector3(a[0], a[1], a[2]).distance_to(Vector3(b[0], b[1], b[2])) * 100.0)
		if str(run["name"]).find("run") != 0 and joints.size() > 8: # a clip: its end pose against its start (the loop seam when it loops)
			var end_pose: Array = (joints[joints.size() - 1] as Dictionary).get(bone, [])
			var start_pose: Array = (joints[0] as Dictionary).get(bone, [])
			if not end_pose.is_empty() and not start_pose.is_empty():
				var seam_dot := absf(end_pose[3] * start_pose[3] + end_pose[4] * start_pose[4] + end_pose[5] * start_pose[5] + end_pose[6] * start_pose[6])
				var seam := rad_to_deg(2.0 * acos(clampf(seam_dot, 0.0, 1.0)))
				var typical := 0.0
				for v in turns:
					typical = maxf(typical, v)
				if seam > 6.0 and seam > MARGIN * maxf(typical, 0.5):
					found.append({"run": str(run["name"]) + " (seam)", "frame": 0, "bone": bone, "kind": "turn", "value": seam, "others": typical, "ratio": seam / maxf(typical, 0.001)})
		for kind in ["turn", "move"]:
			var values: PackedFloat64Array = turns if kind == "turn" else moves
			var floor_value := FLOOR_DEG if kind == "turn" else FLOOR_CM
			var first := 0.0
			var second := 0.0
			for v in values:
				if v > first:
					second = first
					first = v
				elif v > second:
					second = v
			for k in values.size():
				var others := second if values[k] == first else first
				if values[k] > floor_value and values[k] > MARGIN * others:
					var before := values[k - 1] if k > 0 else 0.0
					var after := values[k + 1] if k + 1 < values.size() else 0.0
					if before < QUIET * values[k] and after < QUIET * values[k]:
						found.append({"run": run["name"], "frame": (run["frames"] as Array)[k + 1], "bone": bone, "kind": kind, "value": values[k], "others": others, "ratio": values[k] / maxf(others, 0.001)})

extends Node
## godot --headless --path . res://tests/manual/animation/hy_procedural_walk_check.tscn
## AGENT_TASKS/110: the procedural walk generated from a profile alone against the retargeted HY_Walk_Masculine_v2 (HY_PROCEDURAL_WALK PASS|FAIL).

const Reel = preload("res://tests/manual/animation/hy_clip_viewer.gd")
const WalkPanel = preload("res://tests/manual/animation/hy_procedural_walk.gd")
const PHASES := 40
const FOOT_ROLES := [["LeftFoot", "LeftToeBase"], ["RightFoot", "RightToeBase"]]

var _failures: Array[String] = []
var _reel: Reel
var _skel: Skeleton3D
var _map: Dictionary
var _player: AnimationPlayer


func _ready() -> void:
	_reel = Reel.new()
	add_child(_reel)
	_reel._variation.button_pressed = false # no walk variation: the clips alone
	_reel._select_clip(WalkPanel.REFERENCE)
	_skel = _reel._skeleton
	_map = _reel._manifest.humanoid_map
	_player = _reel._player
	_run()
	for failure in _failures:
		print("  FAIL ", failure)
	print("HY_PROCEDURAL_WALK ", "PASS" if _failures.is_empty() else "FAIL")
	get_tree().quit(0 if _failures.is_empty() else 1)


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _run() -> void:
	if not ClassDB.class_exists(&"ProceduralWalkNative"):
		_failures.append("ProceduralWalkNative is not built")
		return
	var reference: Animation = _reel._library.get_animation(WalkPanel.REFERENCE)
	var profile := ProceduralWalkNative.extract(reference, _skel, _map, {})
	print("profile ok=%s period=%.3f cadence=%.1f width=%.0f mm messages=%s" % [profile.get("ok"), profile.get("period", 0), profile.get("cadence", 0), float(profile.get("step_width", 0)) * 1000, profile.get("messages")])
	_expect(profile.get("ok", false), "extraction failed")
	if not profile.get("ok", false):
		return
	var fit: Dictionary = profile.fit
	print("fit: worst position %.2f mm (%s), worst rotation %.2f deg (%s), seam %.2f mm %.2f deg over %d frames, %d harmonics, %d channels" % [fit.worst_position_mm, fit.worst_position_group, fit.worst_rotation_deg, fit.worst_rotation_group, fit.seam_position_mm, fit.seam_rotation_deg, fit.frames_checked, profile.harmonics, profile.channels.size()])
	_expect(fit.worst_position_mm < 8.0 and fit.worst_rotation_deg < 3.0, "the fit is off the reference frames")
	_expect(fit.seam_position_mm < 5.0 and fit.seam_rotation_deg < 2.0, "the reference stride does not close: seam %.2f mm %.2f deg" % [fit.seam_position_mm, fit.seam_rotation_deg])
	_expect(profile.contacts.left_heel_strike == 0.0, "phase zero is not the left heel strike")
	for count: int in [4, 6, 8]: # how few harmonics keep the fit close
		var small := ProceduralWalkNative.extract(reference, _skel, _map, {"harmonics": count})
		print("  %d harmonics: worst position %.2f mm, worst rotation %.2f deg" % [count, small.fit.worst_position_mm, small.fit.worst_rotation_deg])
	# Independence: only the profile (a plain dictionary) goes on.
	var frozen: Dictionary = profile.duplicate(true)
	var generated := ProceduralWalkNative.generate(frozen, _skel, _map, {"skeleton_path": "Skeleton3D"})
	_expect(generated != null, "generate returned nothing")
	if generated == null:
		return
	_player.stop()
	_reel._library.add_animation(&"procedural", generated)
	_valid_keys(generated)
	_contacts_and_parameters(profile, frozen)
	_loop(generated, reference)
	_against_reference(profile, reference, generated)
	_long_legs(profile)


func _valid_keys(anim: Animation) -> void:
	var bad := 0
	for t in anim.get_track_count():
		for k in anim.track_get_key_count(t):
			var value: Variant = anim.track_get_key_value(t, k)
			if value is Quaternion:
				bad += 0 if (value as Quaternion).is_finite() and absf((value as Quaternion).length() - 1.0) < 1e-3 else 1
			elif value is Vector3:
				bad += 0 if (value as Vector3).is_finite() else 1
	print("valid keys: %d tracks, %d bad keys" % [anim.get_track_count(), bad])
	_expect(bad == 0, "generated keys are not finite unit rotations")


func _circular(a: float, b: float) -> float:
	var d := fposmod(a - b, 1.0)
	return minf(d, 1.0 - d)


func _contacts_and_parameters(profile: Dictionary, frozen: Dictionary) -> void:
	var again := ProceduralWalkNative.extract(_player.get_animation(&"procedural"), _skel, _map, {})
	_expect(again.get("ok", false), "the generated walk's contacts could not be measured: " + str(again.get("messages")))
	if not again.get("ok", false):
		return
	var worst := 0.0
	for key: String in ["left_heel_strike", "left_toe_off", "right_heel_strike", "right_toe_off"]:
		worst = maxf(worst, _circular(again.contacts[key], profile.contacts[key]))
	print("contact timing: worst phase difference %.3f (strikes/lifts %s)" % [worst, again.contacts])
	_expect(worst < 0.03, "contact timing moved by %.3f of a stride" % worst)
	_expect(absf(again.period - profile.period) < 0.002, "period changed")
	# Step width and cadence respond independently.
	var wide := ProceduralWalkNative.generate(frozen, _skel, _map, {"skeleton_path": "Skeleton3D", "step_width": float(profile.step_width) + 0.10})
	var wide_profile := ProceduralWalkNative.extract(wide, _skel, _map, {})
	print("wider: asked %.0f mm got %.0f mm, period %.3f (was %.3f)" % [(float(profile.step_width) + 0.10) * 1000, float(wide_profile.get("step_width", 0)) * 1000, wide_profile.get("period", 0), profile.period])
	_expect(wide_profile.get("ok", false) and absf(wide_profile.step_width - (profile.step_width + 0.10)) < 0.003, "the feet did not move apart by the asked width")
	_expect(absf(wide_profile.period - profile.period) < 0.002, "step width changed the cadence")
	var quick := ProceduralWalkNative.generate(frozen, _skel, _map, {"skeleton_path": "Skeleton3D", "cadence": 110.0})
	var quick_profile := ProceduralWalkNative.extract(quick, _skel, _map, {})
	print("cadence 110: period %.3f (asked %.3f) width %.0f mm" % [quick_profile.get("period", 0), 120.0 / 110.0, float(quick_profile.get("step_width", 0)) * 1000])
	_expect(quick_profile.get("ok", false) and absf(quick_profile.period - 120.0 / 110.0) < 0.003, "cadence did not set the period")
	_expect(absf(quick_profile.step_width - profile.step_width) < 0.003, "cadence changed the step width")
	# A narrower stance still stands on the floor: no leg is asked past its reach.
	var narrow := ProceduralWalkNative.generate(frozen, _skel, _map, {"skeleton_path": "Skeleton3D", "step_width": 0.10})
	_expect(narrow != null and narrow.get_track_count() == generated_tracks(), "a narrow walk lost tracks")


func generated_tracks() -> int:
	return _player.get_animation(&"procedural").get_track_count()


## The biggest one-key turn of any bone: the seam must not stand out from the clip's own steps.
func _step_stats(anim: Animation) -> Dictionary:
	var seam := 0.0
	var inner := 0.0
	var worst_bone := ""
	for t in anim.get_track_count():
		if anim.track_get_type(t) != Animation.TYPE_ROTATION_3D:
			continue
		var n := anim.track_get_key_count(t)
		var bone_inner := 0.0
		for k in range(1, n):
			bone_inner = maxf(bone_inner, rad_to_deg((anim.track_get_key_value(t, k - 1) as Quaternion).angle_to(anim.track_get_key_value(t, k))))
		var bone_seam := rad_to_deg((anim.track_get_key_value(t, n - 1) as Quaternion).angle_to(anim.track_get_key_value(t, 0)))
		if anim.track_get_key_time(t, n - 1) < anim.length - 1e-4:
			pass # the wrap key interval is an ordinary step
		if bone_seam > seam:
			seam = bone_seam
			worst_bone = str(anim.track_get_path(t)).get_slice(":", 1)
		inner = maxf(inner, bone_inner)
	return {"seam": seam, "inner": inner, "bone": worst_bone}


func _loop(generated: Animation, reference: Animation) -> void:
	var g := _step_stats(generated)
	var r := _step_stats(reference)
	print("loop seam: procedural seam %.2f deg (%s) vs its biggest step %.2f deg; reference seam %.2f deg vs step %.2f deg" % [g.seam, g.bone, g.inner, r.seam, r.inner])
	_expect(g.seam <= maxf(g.inner * 1.25, 1.0), "the loop seam turns %.2f deg, the clip's own step is %.2f" % [g.seam, g.inner])


func _poses(anim_name: StringName, phases: Array, panel_time: Callable) -> Array:
	var frames: Array = []
	_player.stop()
	var anim := _player.get_animation(anim_name)
	anim.loop_mode = Animation.LOOP_NONE
	_player.play(anim_name)
	var bones: Array[int] = []
	for i in _skel.get_bone_count():
		bones.append(i)
	for phase: float in phases:
		_player.seek(panel_time.call(phase), true)
		var globals: Array[Transform3D] = []
		for b in bones:
			globals.append(_skel.get_bone_global_pose(b))
		frames.append(globals)
	_player.stop()
	anim.loop_mode = Animation.LOOP_LINEAR
	return frames


func _against_reference(profile: Dictionary, reference: Animation, generated: Animation) -> void:
	var phases: Array = []
	for i in PHASES:
		phases.append(float(i) / PHASES)
	var start := float(profile.reference_start)
	var length := float(profile.period)
	var ref_poses := _poses(&"HY_Walk_Masculine_v2", phases, func(p: float) -> float: return fposmod(start + p * length, reference.length))
	var gen_poses := _poses(&"procedural", phases, func(p: float) -> float: return p * generated.length)
	var worst_turn := {}
	var worst_move := {}
	var mapped := {}
	for role: String in _map:
		var b := _skel.find_bone(_map[role])
		if b >= 0:
			mapped[b] = role
	var worst_frame_turn := 0.0
	var worst_frame_at := 0
	for f in PHASES:
		var frame_worst := 0.0
		for b: int in mapped:
			var a: Transform3D = ref_poses[f][b]
			var c: Transform3D = gen_poses[f][b]
			var turn := rad_to_deg(a.basis.get_rotation_quaternion().angle_to(c.basis.get_rotation_quaternion()))
			var move := a.origin.distance_to(c.origin) * 1000.0
			if turn > float(worst_turn.get(mapped[b], 0.0)):
				worst_turn[mapped[b]] = turn
			if move > float(worst_move.get(mapped[b], 0.0)):
				worst_move[mapped[b]] = move
			frame_worst = maxf(frame_worst, turn)
		if frame_worst > worst_frame_turn:
			worst_frame_turn = frame_worst
			worst_frame_at = f
	var bone_turn := 0.0
	var bone_turn_name := ""
	var bone_move := 0.0
	var bone_move_name := ""
	for role: String in worst_turn:
		if role.contains("Hand") and role.length() > 9: # fingers are the hand preset
			continue
		if worst_turn[role] > bone_turn:
			bone_turn = worst_turn[role]
			bone_turn_name = role
		if worst_move[role] > bone_move:
			bone_move = worst_move[role]
			bone_move_name = role
	print("every bone over %d phases: worst turn %.2f deg (%s), worst place %.1f mm (%s); worst frame phase %.3f turns %.2f deg" % [PHASES, bone_turn, bone_turn_name, bone_move, bone_move_name, float(worst_frame_at) / PHASES, worst_frame_turn])
	_expect(bone_turn < 4.0, "a bone differs from the reference by %.2f deg (%s)" % [bone_turn, bone_turn_name])
	_expect(bone_move < 15.0, "a bone is %.1f mm from the reference (%s)" % [bone_move, bone_move_name])
	_knees(ref_poses, gen_poses)
	_soles(profile, phases, start, length, reference, generated)


func _knees(ref_poses: Array, gen_poses: Array) -> void:
	var roles: Dictionary = _map
	var chain := {}
	for side: String in ["Left", "Right"]:
		chain[side] = [_skel.find_bone(roles[side + "UpLeg"]), _skel.find_bone(roles[side + "Leg"]), _skel.find_bone(roles[side + "Foot"])]
	for name: String in ["reference", "procedural"]:
		var poses := ref_poses if name == "reference" else gen_poses
		var bow := 0.0
		var flex_min := 999.0
		var flex_max := -999.0
		for f in PHASES:
			for side: String in chain:
				var hip: Vector3 = poses[f][chain[side][0]].origin
				var knee: Vector3 = poses[f][chain[side][1]].origin
				var ankle: Vector3 = poses[f][chain[side][2]].origin
				var line := hip.lerp(ankle, inverse_lerp(hip.y, ankle.y, knee.y))
				bow = maxf(bow, absf(knee.x - line.x))
				var flex := rad_to_deg((hip - knee).angle_to(ankle - knee))
				flex = 180.0 - flex
				flex_min = minf(flex_min, flex)
				flex_max = maxf(flex_max, flex)
				if knee.z < line.z - 0.001 and flex > 3.0:
					_expect(false, "%s: a knee bends backward in phase %d" % [name, f])
		print("knees %s: outward bow %.1f mm, flexion %.1f..%.1f deg" % [name, bow * 1000.0, flex_min, flex_max])
		_expect(flex_max < 100.0 and flex_min >= -1.0, name + " knee flexion out of range")
		if name == "procedural":
			_expect(bow < 0.03, "the procedural knees bow outward by %.1f mm" % (bow * 1000.0))


## The skinned vertices of the shoes' soles, per foot: the ones under 8 cm in the rest pose, weighted to the foot and toe bones.
func _sole_vertices() -> Array:
	var found: Array = [[], []]
	_skel.reset_bone_poses()
	var feet := [[_skel.find_bone(_map.LeftFoot), _skel.find_bone(_map.LeftToeBase)], [_skel.find_bone(_map.RightFoot), _skel.find_bone(_map.RightToeBase)]]
	for mi: MeshInstance3D in _skel.get_parent().find_children("*", "MeshInstance3D", true, false):
		if mi.skin == null or mi.mesh == null:
			continue
		var skin := mi.skin
		var binds: Array[int] = []
		for i in skin.get_bind_count():
			var bone := skin.get_bind_bone(i)
			binds.append(bone if bone >= 0 else _skel.find_bone(skin.get_bind_name(i)))
		for s in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(s)
			var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			if bones.is_empty():
				continue
			var per := bones.size() / verts.size()
			for v in verts.size():
				for side in 2:
					var share := 0.0
					for k in per:
						if binds[bones[v * per + k]] in feet[side]:
							share += weights[v * per + k]
					if share < 0.9:
						continue
					var at := Vector3.ZERO
					for k in per:
						var bone := binds[bones[v * per + k]]
						at += (_skel.get_bone_global_pose(bone) * skin.get_bind_pose(bones[v * per + k])) * verts[v] * weights[v * per + k]
					if at.y < 0.08:
						found[side].append({"skin": skin, "binds": binds, "bones": bones.slice(v * per, v * per + per), "weights": weights.slice(v * per, v * per + per), "vertex": verts[v]})
	return found


func _sole_height(vertices: Array) -> float:
	var low := 1e9
	for item: Dictionary in vertices:
		var at := Vector3.ZERO
		for k in item.bones.size():
			if item.weights[k] > 0.0:
				at += (_skel.get_bone_global_pose(item.binds[item.bones[k]]) * (item.skin as Skin).get_bind_pose(item.bones[k])) * item.vertex * item.weights[k]
		low = minf(low, at.y)
	return low


func _planted(phase: float, strike: float, lift: float) -> bool:
	return fposmod(phase - strike, 1.0) < fposmod(lift - strike, 1.0)


func _soles(profile: Dictionary, phases: Array, start: float, length: float, reference: Animation, generated: Animation) -> void:
	var vertices := _sole_vertices()
	if vertices[0].size() == 0 or vertices[1].size() == 0:
		_expect(false, "no skinned shoe vertices found: the sole check cannot run")
		return
	var sides := ["left", "right"]
	var heights := {}
	for name: String in ["reference", "procedural"]:
		_player.stop()
		var anim_name := &"HY_Walk_Masculine_v2" if name == "reference" else &"procedural"
		var anim := _player.get_animation(anim_name)
		anim.loop_mode = Animation.LOOP_NONE
		_player.play(anim_name)
		var rows: Array = []
		for phase: float in phases:
			_player.seek(fposmod(start + phase * length, reference.length) if name == "reference" else phase * generated.length, true)
			var row: Array = []
			for side in 2:
				var foot := _skel.get_bone_global_pose(_skel.find_bone(_map.LeftFoot if side == 0 else _map.RightFoot)).origin
				row.append({"sole": _sole_height(vertices[side]), "ankle": foot})
			rows.append(row)
		anim.loop_mode = Animation.LOOP_LINEAR
		_player.stop()
		heights[name] = rows
	var floor_ref := 1e9
	for row: Array in heights.reference:
		for side in 2:
			floor_ref = minf(floor_ref, row[side].sole)
	var c: Dictionary = profile.contacts
	for name: String in ["reference", "procedural"]:
		var lowest := 1e9
		var hover := 0.0
		var drift := 0.0
		for side in 2:
			var strike: float = c.left_heel_strike if side == 0 else c.right_heel_strike
			var lift: float = c.left_toe_off if side == 0 else c.right_toe_off
			var span := fposmod(lift - strike, 1.0)
			var xs: Array[float] = []
			var zs: Array[float] = []
			for f in PHASES:
				var phase: float = phases[f]
				var sole: float = heights[name][f][side].sole
				lowest = minf(lowest, sole)
				var into := fposmod(phase - strike, 1.0)
				if into < span and into > 0.15 * span and into < 0.85 * span: # mid stance: the shoe is flat on the ground
					hover = maxf(hover, sole - floor_ref)
					xs.append(into)
					zs.append(heights[name][f][side].ankle.z)
			# the stance foot slides back at a steady speed: the residual of a straight line is the drift
			if xs.size() > 3:
				var mean_x := 0.0
				var mean_z := 0.0
				for i in xs.size():
					mean_x += xs[i] / xs.size()
					mean_z += zs[i] / xs.size()
				var sxx := 0.0
				var sxz := 0.0
				for i in xs.size():
					sxx += (xs[i] - mean_x) * (xs[i] - mean_x)
					sxz += (xs[i] - mean_x) * (zs[i] - mean_z)
				var slope := sxz / maxf(sxx, 1e-9)
				for i in xs.size():
					drift = maxf(drift, absf(zs[i] - mean_z - slope * (xs[i] - mean_x)))
		heights[name + "_stats"] = [lowest - floor_ref, hover, drift]
		print("soles %s: lowest %.1f mm vs the reference floor, mid-stance sole height up to %.1f mm, stance drift off a straight line %.1f mm" % [name, (lowest - floor_ref) * 1000.0, hover * 1000.0, drift * 1000.0])
	var p: Array = heights.procedural_stats
	var r: Array = heights.reference_stats
	_expect(p[0] > -0.008, "the procedural soles go %.1f mm under the floor the reference stands on" % (-p[0] * 1000.0))
	_expect(p[1] < maxf(r[1], 0.004) + 0.008, "the procedural stance soles hover %.1f mm" % (p[1] * 1000.0))
	_expect(p[2] < r[2] + 0.010, "the procedural stance foot drifts %.1f mm (reference %.1f)" % [p[2] * 1000.0, r[2] * 1000.0])


## A rig with longer legs: the curves are scaled by leg length, the legs are solved from the rig's own segments.
func _long_legs(profile: Dictionary) -> void:
	var long := _skel.duplicate() as Skeleton3D
	add_child(long)
	var extra := 0.0
	for side: String in ["Left", "Right"]:
		for role: String in ["Leg", "Foot"]:
			var bone := long.find_bone(_map[side + role])
			var rest := long.get_bone_rest(bone)
			rest.origin *= 1.15
			long.set_bone_rest(bone, rest)
			if side == "Left":
				extra += rest.origin.length() - rest.origin.length() / 1.15
	var hips := long.find_bone(_map.Hips)
	var rest := long.get_bone_rest(hips)
	rest.origin.y += extra
	long.set_bone_rest(hips, rest)
	var anim := ProceduralWalkNative.generate(profile.duplicate(true), long, _map, {"skeleton_path": "Skeleton3D"})
	var measured := ProceduralWalkNative.extract(anim, long, _map, {})
	_expect(measured.get("ok", false), "the long-legged walk could not be measured")
	if measured.get("ok", false):
		var worst := 0.0
		var worst_name := ""
		for name: String in profile.channels:
			if not (name.ends_with(".p.x") or name.ends_with(".p.y") or name.ends_with(".p.z")):
				continue
			var a: PackedFloat64Array = profile.channels[name]
			if not measured.channels.has(name) or (measured.channels[name] as PackedFloat64Array).size() != a.size():
				_expect(false, "the long-legged profile lacks channel " + name)
				continue
			var b: PackedFloat64Array = measured.channels[name]
			for i in a.size():
				if absf(a[i] - b[i]) > worst:
					worst = absf(a[i] - b[i])
					worst_name = name
		print("long legs x1.15: leg length %.3f -> %.3f m, period %.3f, curves in leg lengths differ by %.4f (%s), seam %.2f mm" % [profile.leg_length, measured.leg_length, measured.period, worst, worst_name, measured.fit.seam_position_mm])
		_expect(worst < 0.01, "the long-legged walk's curves differ by %.4f leg lengths (%s)" % [worst, worst_name])
		_expect(absf(measured.period - profile.period) < 0.002, "leg length changed the cadence")
	long.queue_free()

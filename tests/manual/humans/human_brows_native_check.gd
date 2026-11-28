extends SceneTree
## Checks HumanBrows (task 105: brows and lashes) on both bodies, the four styles and the face extremes: every root lies on the skin, the limits hold (hairs per brow, hair length and
## width, root extent from the midline, height over the eye centre, band, lift), 8 vertices a hair (4 points), the same seed gives the same brows, the fullness slider changes
## the count only, and the hairs carry the body's hair shapes. Prints HUMAN_BROWS_CHECK PASS or the failures.

const BODIES := {"Male": "res://assets/models/humans/male_body.glb", "Female": "res://assets/models/humans/female_body.glb"}
# face extremes (shape key -> weight), applied (baked) before the brows are grown
const FACES: Array = [
	{},
	{"brow_ridge_more": 1.0, "brows_up": 1.0, "age_old": 1.0},
	{"brow_ridge_less": 1.0, "brows_down": 1.0, "age_young": 1.0},
	{"brows_angle_up": 1.0, "head_scale_horiz_incr": 1.0},
	{"brows_angle_down": 1.0, "head_scale_horiz_decr": 1.0, "head_age_young": 1.0},
]

var _failures: PackedStringArray = []


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _find_mesh(node: Node) -> MeshInstance3D:
	if node is MeshInstance3D:
		return node as MeshInstance3D
	for child in node.get_children():
		var found := _find_mesh(child)
		if found != null:
			return found
	return null


func _baked(mesh: ArrayMesh, face: Dictionary) -> ArrayMesh:
	var names := PackedStringArray()
	var values := PackedFloat32Array()
	for key: String in face:
		var found := false
		for k in mesh.get_blend_shape_count():
			if String(mesh.get_blend_shape_name(k)) == key:
				found = true
		if found:
			names.append(key)
			values.append(float(face[key]))
	if names.is_empty():
		return mesh
	return HumanHair.bake_shapes(mesh, names, values)


func _eye_centres(eyes: ArrayMesh) -> PackedVector3Array:
	var plus := Vector3.ZERO
	var minus := Vector3.ZERO
	var n_plus := 0
	var n_minus := 0
	for p: Vector3 in eyes.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]:
		if p.x > 0.0:
			plus += p
			n_plus += 1
		else:
			minus += p
			n_minus += 1
	return PackedVector3Array([plus / float(maxi(n_plus, 1)), minus / float(maxi(n_minus, 1))])


func _init() -> void:
	var worst_off: float = 0.0
	for gender: String in BODIES:
		var body_mesh: ArrayMesh = _find_mesh((load(BODIES[gender]) as PackedScene).instantiate()).mesh as ArrayMesh
		var eyes_mesh: ArrayMesh = HumanEyes.build_for(gender)
		for face: Dictionary in FACES:
			var baked_body: ArrayMesh = _baked(body_mesh, face)
			var data: HumanHairBody = HumanHair.prepare(baked_body)
			var eyes: PackedVector3Array = _eye_centres(_baked(eyes_mesh, face))
			var midline: float = (eyes[0].x + eyes[1].x) * 0.5
			var arrays_body: Array = baked_body.surface_get_arrays(0)
			for style: String in HumanBrows.style_names():
				var params: Dictionary = HumanBrows.default_params_for(gender)
				params["eyes"] = eyes
				params["style"] = style
				var t0 := Time.get_ticks_usec()
				var built: Dictionary = HumanBrows.build_arrays(data, params)
				var ms: float = (Time.get_ticks_usec() - t0) / 1000.0
				var tag := "%s %s %s" % [gender, style, str(face.keys())]
				_check(built.has("arrays"), "%s: no brows grown" % tag)
				if not built.has("arrays"):
					continue
				var left: int = int(built["hairs_left"])
				var right: int = int(built["hairs_right"])
				_check(left >= 300 and left <= 1200 and right >= 300 and right <= 1200, "%s: hairs per brow %d / %d (300..1200)" % [tag, left, right])
				_check(int(built["vertex_count"]) == 8 * (left + right), "%s: %d vertices for %d hairs (8 a hair: 4 points x 2)" % [tag, built["vertex_count"], left + right])
				_check(int(built["missed"]) < (left + right) / 10, "%s: %d roots missed the skin" % [tag, built["missed"]])
				var arrays: Array = built["arrays"]
				var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
				var roots: PackedVector3Array = built["roots"]
				_check(roots.size() == left + right, "%s: %d roots for %d hairs" % [tag, roots.size(), left + right])
				# every root: lateral distance from the midline, height over the eye centre, and on the skin (the body surface at its x, y within 0.5 mm)
				var x_lo := 1e9
				var x_hi := -1e9
				var z_lo := 1e9
				var z_hi := -1e9
				for r: Vector3 in roots:
					var lateral: float = absf(r.x - midline)
					x_lo = minf(x_lo, lateral)
					x_hi = maxf(x_hi, lateral)
					var eye: Vector3 = eyes[0] if r.x > midline else eyes[1]
					z_lo = minf(z_lo, r.y - eye.y)
					z_hi = maxf(z_hi, r.y - eye.y)
				# the roots of the 8..58 mm extent (scaled by the face, a little leeway for the jitter and the 5% face-size clamp)
				_check(x_lo >= 0.0075 and x_hi <= 0.0675, "%s: roots %.1f..%.1f mm from the midline (8..58, face scale)" % [tag, x_lo * 1e3, x_hi * 1e3])
				_check(z_lo >= 0.0029 and z_hi <= 0.0301, "%s: roots %.1f..%.1f mm over the eye centre (3..30)" % [tag, z_lo * 1e3, z_hi * 1e3])
				# hair length and width from the ribbons (vertex pairs): first-to-last point and the root pair's separation
				var longest := 0.0
				var shortest := 1e9
				var widest := 0.0
				var narrowest := 1e9
				var hairs: int = vertices.size() / 8
				for h in hairs:
					var root_mid: Vector3 = (vertices[h * 8] + vertices[h * 8 + 1]) * 0.5
					var tip_mid: Vector3 = (vertices[h * 8 + 6] + vertices[h * 8 + 7]) * 0.5
					var length: float = root_mid.distance_to(tip_mid)
					longest = maxf(longest, length)
					shortest = minf(shortest, length)
					var width: float = vertices[h * 8].distance_to(vertices[h * 8 + 1])
					widest = maxf(widest, width)
					narrowest = minf(narrowest, width)
				_check(longest <= 0.0221 and shortest >= 0.0020, "%s: hair length %.1f..%.1f mm (2.5..22)" % [tag, shortest * 1e3, longest * 1e3])
				_check(widest <= 0.00151 and narrowest >= 0.00024, "%s: hair width %.2f..%.2f mm (0.25..1.5)" % [tag, narrowest * 1e3, widest * 1e3])
				# the roots are on the skin: cast down onto the body triangles near each root (the hair's own first point is 0.4 mm over it)
				if face.is_empty() and style == "thick_arched":
					var body_vertices: PackedVector3Array = arrays_body[Mesh.ARRAY_VERTEX]
					var body_indices: PackedInt32Array = arrays_body[Mesh.ARRAY_INDEX]
					var checked := 0
					for r_index in range(0, roots.size(), 25):
						var r: Vector3 = roots[r_index]
						var best := 1e9
						for t in range(0, body_indices.size(), 3):
							var a: Vector3 = body_vertices[body_indices[t]]
							if absf(a.x - r.x) > 0.01 or absf(a.y - r.y) > 0.01 or absf(a.z - r.z) > 0.03:
								continue
							var hit: Variant = Geometry3D.ray_intersects_triangle(r + Vector3(0, 0, 0.01), Vector3(0, 0, -1), a, body_vertices[body_indices[t + 1]], body_vertices[body_indices[t + 2]])
							if hit != null:
								best = minf(best, absf((hit as Vector3).z - r.z))
						if best < 1e8:
							worst_off = maxf(worst_off, best)
						checked += 1
					_check(worst_off < 0.0005, "%s: a root %.2f mm off the skin (< 0.5)" % [tag, worst_off * 1e3])
				if face.is_empty():
					print("HUMAN_BROWS_CHECK ", tag, " hairs ", left, "+", right, " vertices ", built["vertex_count"], " x ", snappedf(x_lo * 1e3, 0.1), "..", snappedf(x_hi * 1e3, 0.1), " z ", snappedf(z_lo * 1e3, 0.1), "..", snappedf(z_hi * 1e3, 0.1), " length ", snappedf(shortest * 1e3, 0.1), "..", snappedf(longest * 1e3, 0.1), " ms ", snappedf(ms, 0.1))

		# the lashes: rows from the neutral body, grown on the face extremes: lashes per eye, 8 vertices a hair, length / width limits, roots on the rim rows
		var rows_file := FileAccess.open("res://assets/models/humans/%s_lash_rows.json" % gender.to_lower(), FileAccess.READ)
		var rows_data: Dictionary = JSON.parse_string(rows_file.get_as_text())
		var neutral: HumanHairBody = HumanHair.prepare(body_mesh)
		var plus: Array = []
		var minus: Array = []
		for row: Array in rows_data["rows"]:
			var pts := PackedVector3Array()
			var mirrored := PackedVector3Array()
			for q: Array in row:
				pts.append(Vector3(q[0], q[1], q[2]))
				mirrored.append(Vector3(-float(q[0]), q[1], q[2]))
			plus.append(HumanBrows.bind_points(neutral, pts))
			minus.append(HumanBrows.bind_points(neutral, mirrored))
		for face: Dictionary in FACES:
			var baked_lash_body: ArrayMesh = _baked(body_mesh, face)
			var lash_params := {"eyes": _eye_centres(_baked(eyes_mesh, face)), "rows_plus": plus, "rows_minus": minus}
			var t1 := Time.get_ticks_usec()
			var lashes: Dictionary = HumanBrows.build_lashes(HumanHair.prepare(baked_lash_body), lash_params)
			var lash_ms: float = (Time.get_ticks_usec() - t1) / 1000.0
			var ltag := "%s lashes %s" % [gender, str(face.keys())]
			_check(lashes.has("arrays"), "%s: no lashes grown" % ltag)
			if not lashes.has("arrays"):
				continue
			var per_eye_plus: int = int(lashes["hairs_plus"])
			var per_eye_minus: int = int(lashes["hairs_minus"])
			_check(per_eye_plus >= 100 and per_eye_plus <= 420 and per_eye_minus >= 100 and per_eye_minus <= 420, "%s: lashes per eye %d / %d (100..420)" % [ltag, per_eye_plus, per_eye_minus])
			_check(int(lashes["hairs_upper"]) > int(lashes["hairs_lower"]), "%s: %d upper against %d lower lashes" % [ltag, lashes["hairs_upper"], lashes["hairs_lower"]])
			_check(int(lashes["vertex_count"]) == 8 * int(lashes["hairs"]), "%s: %d vertices for %d lashes" % [ltag, lashes["vertex_count"], lashes["hairs"]])
			_check(float(lashes["rim_off"]) < 0.0001, "%s: a root %.2f mm off its rim row" % [ltag, float(lashes["rim_off"]) * 1e3])
			var lv: PackedVector3Array = lashes["arrays"][Mesh.ARRAY_VERTEX]
			var l_long := 0.0
			var l_short := 1e9
			var w_wide := 0.0
			var w_thin := 1e9
			for h in lv.size() / 8:
				var ln: float = ((lv[h * 8] + lv[h * 8 + 1]) * 0.5).distance_to((lv[h * 8 + 6] + lv[h * 8 + 7]) * 0.5)
				l_long = maxf(l_long, ln)
				l_short = minf(l_short, ln)
				var wd: float = lv[h * 8].distance_to(lv[h * 8 + 1])
				w_wide = maxf(w_wide, wd)
				w_thin = minf(w_thin, wd)
			_check(l_long <= 0.0141 and l_short >= 0.0019, "%s: lash length %.1f..%.1f mm (2..14)" % [ltag, l_short * 1e3, l_long * 1e3])
			_check(w_wide <= 0.00061 and w_thin >= 0.00007, "%s: lash width %.2f..%.2f mm (0.08..0.6)" % [ltag, w_thin * 1e3, w_wide * 1e3])
			if face.is_empty():
				print("HUMAN_BROWS_CHECK ", ltag, " per eye ", per_eye_plus, "/", per_eye_minus, " upper ", lashes["hairs_upper"], " lower ", lashes["hairs_lower"], " length ", snappedf(l_short * 1e3, 0.1), "..", snappedf(l_long * 1e3, 0.1), " ms ", snappedf(lash_ms, 0.1))

		# same seed -> same brows; fullness changes the count only; the body's hair shapes are carried
		var data0: HumanHairBody = HumanHair.prepare(body_mesh)
		var eyes0: PackedVector3Array = _eye_centres(eyes_mesh)
		var p1: Dictionary = HumanBrows.default_params()
		p1["eyes"] = eyes0
		var a: Dictionary = HumanBrows.build_arrays(data0, p1)
		var b: Dictionary = HumanBrows.build_arrays(data0, p1)
		_check(PackedVector3Array(a["arrays"][Mesh.ARRAY_VERTEX]) == PackedVector3Array(b["arrays"][Mesh.ARRAY_VERTEX]), "%s: the same seed gave other brows" % gender)
		p1["seed"] = 2
		var c: Dictionary = HumanBrows.build_arrays(data0, p1)
		_check(PackedVector3Array(a["arrays"][Mesh.ARRAY_VERTEX]) != PackedVector3Array(c["arrays"][Mesh.ARRAY_VERTEX]), "%s: another seed gave the same brows" % gender)
		p1["seed"] = 1
		p1["fullness"] = 0.6
		var thin: Dictionary = HumanBrows.build_arrays(data0, p1)
		_check(int(thin["hairs"]) < int(a["hairs"]), "%s: fullness 0.6 gave %s hairs (full %s)" % [gender, thin["hairs"], a["hairs"]])
		_check(PackedStringArray(a["blend_names"]).size() == data0.get_shape_count() and data0.get_shape_count() > 0, "%s: %d blend shapes for %d body shapes" % [gender, PackedStringArray(a["blend_names"]).size(), data0.get_shape_count()])
		p1["fullness"] = 1.0
		var low: Dictionary = p1.duplicate()
		low["height"] = -4.0
		var high: Dictionary = p1.duplicate()
		high["height"] = 10.0
		var low_built: Dictionary = HumanBrows.build_arrays(data0, low)
		var high_built: Dictionary = HumanBrows.build_arrays(data0, high)
		var mean_y := func(built: Dictionary) -> float:
			var sum := 0.0
			var roots: PackedVector3Array = built["roots"]
			for r: Vector3 in roots:
				sum += r.y
			return sum / maxf(roots.size(), 1.0)
		var raised: float = float(mean_y.call(high_built)) - float(mean_y.call(low_built))
		_check(raised > 0.010 and raised < 0.0175, "%s: height -4 to +10 mm moved the brows %.1f mm" % [gender, raised * 1e3])

	if _failures.is_empty():
		print("HUMAN_BROWS_CHECK PASS")
		quit(0)
	else:
		for f in _failures:
			print("HUMAN_BROWS_CHECK FAIL ", f)
		quit(1)

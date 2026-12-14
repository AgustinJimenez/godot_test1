extends Node
## godot --path . res://tests/manual/animation/hy_procedural_arms_check.tscn
## Sleeves into the torso: for each skinned mesh, the arm vertices (weighted 90% to an arm, forearm or hand bone, and 12 cm or more from the shoulder joint)
## that sit behind the nearest torso vertex's surface (spine / hips weighted), over the stride, for the source clip and the procedural jog at some arm clearances.

const Reel = preload("res://tests/manual/animation/hy_clip_viewer.gd")
const WalkPanel = preload("res://tests/manual/animation/hy_procedural_walk.gd")
const PHASES := 24
const CELL := 0.05

var _reel: Reel
var _skel: Skeleton3D
var _meshes: Array = []


func _ready() -> void:
	_reel = Reel.new()
	add_child(_reel)
	_reel._variation.button_pressed = false
	var gait := 1
	if OS.get_cmdline_user_args().has("walk"):
		gait = 0
	var panel: WalkPanel = _reel._gaits[gait]
	_reel._select_clip(panel.reference)
	_skel = _reel._skeleton
	var map: Dictionary = _reel._manifest.humanoid_map
	_collect(map)
	var player: AnimationPlayer = _reel._player
	if not panel.prepare():
		push_error(panel.failure)
		get_tree().quit(1)
		return
	var source: Animation = _reel._library.get_animation(StringName(panel.reference))
	print("ARMS source %s: %s" % [panel.reference, _measure(source, player, panel.time_of(0.0, false), float(panel.profile.period), panel.profile.reference_start)])
	for combo: Array in [[0.0, 0.0], [10.0, 12.0], [14.0, 16.0], [18.0, 20.0], [22.0, 24.0]]:
		var degrees: float = combo[0]
		var clip := panel.generated({"arm_clearance": degrees, "forearm_tuck": combo[1]})
		player.stop()
		if _reel._library.has_animation(&"_arms"):
			_reel._library.remove_animation(&"_arms")
		_reel._library.add_animation(&"_arms", clip)
		print("ARMS procedural %.0f deg: %s" % [degrees, _measure(clip, player, 0.0, clip.length, 0.0)])
		player.seek(clip.length * 0.3, true)
		_skel.advance(0.0)
		var hips := _skel.get_bone_global_pose(_skel.find_bone(map.Hips)).origin
		var left := (_skel.get_bone_global_pose(_skel.find_bone(map.LeftForeArm)).origin - hips)
		var right := (_skel.get_bone_global_pose(_skel.find_bone(map.RightForeArm)).origin - hips)
		print("  elbows from hips: left x %.3f, right x %.3f (meters, skeleton space)" % [left.x, right.x])
	get_tree().quit()


func _collect(map: Dictionary) -> void:
	var arm_bones := {}
	var torso_bones := {}
	for role: String in ["LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand"]:
		arm_bones[_skel.find_bone(map[role])] = role
	for role: String in ["Hips", "Spine", "Spine1", "Spine2"]:
		if map.has(role):
			torso_bones[_skel.find_bone(map[role])] = role
	var shoulders := [_skel.find_bone(map.LeftArm), _skel.find_bone(map.RightArm)]
	_skel.reset_bone_poses()
	for mi: MeshInstance3D in _skel.get_parent().find_children("*", "MeshInstance3D", true, false):
		if mi.skin == null or mi.mesh == null or not mi.visible or mi.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX].size() < 5000:
			continue
		var skin := mi.skin
		var binds: Array[int] = []
		for i in skin.get_bind_count():
			var bone := skin.get_bind_bone(i)
			binds.append(bone if bone >= 0 else _skel.find_bone(skin.get_bind_name(i)))
		var arrays := mi.mesh.surface_get_arrays(0)
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		var per := bones.size() / verts.size()
		var arms: Array = []
		var torso: Array = []
		for v in verts.size():
			var arm_share := 0.0
			var torso_share := 0.0
			for k in per:
				var bone := binds[bones[v * per + k]]
				if arm_bones.has(bone):
					arm_share += weights[v * per + k]
				if torso_bones.has(bone):
					torso_share += weights[v * per + k]
			var item := {"v": v, "bones": bones.slice(v * per, v * per + per), "weights": weights.slice(v * per, v * per + per)}
			if arm_share >= 0.9:
				var rest := _skinned(mi, binds, item, verts[v], normals[v])
				var near_shoulder := false
				for shoulder: int in shoulders:
					near_shoulder = near_shoulder or rest[0].distance_to(_skel.get_bone_global_pose(shoulder).origin) < 0.12
				if not near_shoulder:
					arms.append({"item": item, "vertex": verts[v], "normal": normals[v]})
			elif torso_share >= 0.9:
				torso.append({"item": item, "vertex": verts[v], "normal": normals[v]})
		if not arms.is_empty() and not torso.is_empty():
			print("ARMS mesh %s: %d arm vertices, %d torso vertices" % [mi.name, arms.size(), torso.size()])
			_meshes.append({"mi": mi, "binds": binds, "arms": arms, "torso": torso})


## [position, normal] of a vertex under the skeleton's current pose.
func _skinned(mi: MeshInstance3D, binds: Array[int], item: Dictionary, vertex: Vector3, normal: Vector3) -> Array:
	var at := Vector3.ZERO
	var n := Vector3.ZERO
	for k in item.bones.size():
		if item.weights[k] > 0.0:
			var m: Transform3D = _skel.get_bone_global_pose(binds[item.bones[k]]) * mi.skin.get_bind_pose(item.bones[k])
			at += m * vertex * item.weights[k]
			n += m.basis * normal * item.weights[k]
	return [at, n.normalized()]


func _measure(clip: Animation, player: AnimationPlayer, start: float, length: float, offset: float) -> String:
	var name := &"_arms" if clip.resource_name == "" and _reel._library.has_animation(&"_arms") and _reel._library.get_animation(&"_arms") == clip else StringName(_source_name(clip))
	player.play(name)
	var out := ""
	for entry: Dictionary in _meshes:
		var worst := 0.0
		var frames_hit := 0
		var verts_hit := 0
		for p in PHASES:
			var time: float = fposmod(offset + length * p / PHASES, clip.length) if offset != 0.0 else length * p / PHASES
			player.seek(time, true)
			_skel.advance(0.0)
			var grid := {}
			var torso: Array = []
			for t: Dictionary in entry.torso:
				var s := _skinned(entry.mi, entry.binds, t.item, t.vertex, t.normal)
				var cell := Vector3i((s[0] / CELL).floor())
				if not grid.has(cell):
					grid[cell] = []
				(grid[cell] as Array).append(s)
			var hit := 0
			for a: Dictionary in entry.arms:
				var s := _skinned(entry.mi, entry.binds, a.item, a.vertex, a.normal)
				var base := Vector3i((s[0] / CELL).floor())
				var best := CELL * CELL
				var depth := 0.0
				for dx in range(-1, 2):
					for dy in range(-1, 2):
						for dz in range(-1, 2):
							for t: Array in grid.get(base + Vector3i(dx, dy, dz), []):
								var d: float = (s[0] as Vector3).distance_squared_to(t[0])
								if d < best:
									best = d
									depth = -((s[0] - t[0]) as Vector3).dot(t[1])
				if best < CELL * CELL and depth > 0.003:
					hit += 1
					worst = maxf(worst, depth)
			verts_hit += hit
			frames_hit += 1 if hit > 0 else 0
		out += "  %s: %d/%d frames, deepest %.0f mm, %.0f verts/frame" % [entry.mi.name, frames_hit, PHASES, worst * 1000.0, float(verts_hit) / PHASES]
	return out


func _source_name(clip: Animation) -> String:
	for n in _reel._library.get_animation_list():
		if _reel._library.get_animation(n) == clip:
			return n
	return ""

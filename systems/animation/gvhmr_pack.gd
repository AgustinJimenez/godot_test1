class_name GvhmrPack
## The animation pack made from generated video (AGENT_TASKS/089): GVHMR motion clips as json (tools/gvhmr/run_clip.py writes
## assets/animation/gvhmr_pack/json/<Name>.json and _contacts.json), retargeted at run time onto any humanoid skeleton.
## catalog.json (tools/gvhmr/make_catalog.py) lists the clips with their rating, category, loop and root-motion flags.

const DIR := "res://assets/animation/gvhmr_pack/"


## The catalog entries: {name, category, rating (ok|usable|weak|failed), loop, in_place, speed, hands}.
static func catalog() -> Array:
	var path := DIR + "catalog.json"
	if not FileAccess.file_exists(path):
		return []
	return JSON.parse_string(FileAccess.get_file_as_string(path))


## Adds the catalog clips with one of `ratings` to `library` as "gvhmr_<Name>", retargeted onto `target_skeleton`
## (`humanoid_map` is a catalog character's role -> bone name map). Returns how many were added.
static func add_to(library: AnimationLibrary, target_skeleton: Skeleton3D, humanoid_map: Dictionary,
		ratings: PackedStringArray = ["ok", "usable"]) -> int:
	var added := 0
	for entry: Dictionary in catalog():
		if not ratings.has(String(entry.get("rating", ""))):
			continue
		var clip := retarget(DIR + "json/%s.json" % String(entry.get("source", entry["name"])), target_skeleton, humanoid_map, { # (a derived entry names its source clip)
			"contacts": DIR + "json/%s_contacts.json" % entry["name"],
			"speed": float(entry.get("speed", 0.0)), "inplace": bool(entry.get("in_place", false)),
			"hands": String(entry.get("hands", "relaxed")), "force_loop": bool(entry.get("loop", false)), "flatten_y": bool(entry.get("flatten_y", false)), "reverse": bool(entry.get("reverse", false)), "lock_hips": bool(entry.get("lock_hips", false)), "lock_xz": bool(entry.get("lock_xz", false)), "yaw": float(entry.get("yaw", 0.0)), "damp": float(entry.get("damp", 1.0)),
		})
		library.add_animation(StringName("gvhmr_" + String(entry["name"])), clip)
		added += 1
	return added


## Adds only the catalog clips called `names` (any rating) as "gvhmr_<Name>": what a feature needs of a big pack (the climb's leaps) without the load time of the rest. Returns how many were added.
static func add_named(library: AnimationLibrary, target_skeleton: Skeleton3D, humanoid_map: Dictionary, names: Array) -> int:
	var added := 0
	for entry: Dictionary in catalog():
		if not names.has(String(entry["name"])) or library.has_animation(StringName("gvhmr_" + String(entry["name"]))):
			continue
		var clip := retarget(DIR + "json/%s.json" % String(entry.get("source", entry["name"])), target_skeleton, humanoid_map, { # (a derived entry names its source clip)
			"contacts": DIR + "json/%s_contacts.json" % entry["name"],
			"speed": float(entry.get("speed", 0.0)), "inplace": bool(entry.get("in_place", false)),
			"hands": String(entry.get("hands", "relaxed")), "force_loop": bool(entry.get("loop", false)), "flatten_y": bool(entry.get("flatten_y", false)), "reverse": bool(entry.get("reverse", false)), "lock_hips": bool(entry.get("lock_hips", false)), "lock_xz": bool(entry.get("lock_xz", false)), "yaw": float(entry.get("yaw", 0.0)), "damp": float(entry.get("damp", 1.0)),
		})
		library.add_animation(StringName("gvhmr_" + String(entry["name"])), clip)
		added += 1
	return added


## One clip (a smplx_motion_to_json.py file) retargeted onto `target_skeleton`. options: speed (m/s, 0 keeps GVHMR's),
## inplace, hands ("relaxed" | "fist" | ""), contacts (foot_report.py's json path), force_loop.
static func retarget(source_json: String, target_skeleton: Skeleton3D, humanoid_map: Dictionary, options: Dictionary) -> Animation:
	var clip := SmplxJsonSource.load_clip(source_json)
	var source_skeleton: Skeleton3D = clip["skeleton"]
	var animation: Animation = clip["animation"]
	var map := humanoid_map
	var config := HumanoidRetargeter.build_bone_map_config(RetargetSmplx.ROLE_MAP, map)
	# parents before children; the fourth entry is the child bone the direction runs to
	var chains: Array = [
		["pelvis", "spine1", map["Hips"], map["Spine"]], ["spine1", "spine2", map["Spine"], map["Spine1"]],
		["spine2", "spine3", map["Spine1"], map["Spine2"]], ["spine3", "neck", map["Spine2"], map["Neck"]],
		["twist", "left_collar", "right_collar", map["LeftShoulder"], map["RightShoulder"], map["Spine2"], map["Neck"]],
		["neck", "head", map["Neck"], map["Head"]],
	]
	for side: Array in [["left", "Left"], ["right", "Right"]]:
		var lo: String = side[0]
		var hi: String = side[1]
		chains.append([lo + "_hip", lo + "_knee", map[hi + "UpLeg"], map[hi + "Leg"]])
		chains.append([lo + "_knee", lo + "_ankle", map[hi + "Leg"], map[hi + "Foot"]])
		chains.append([lo + "_collar", lo + "_shoulder", map[hi + "Shoulder"], map[hi + "Arm"]])
		chains.append([lo + "_shoulder", lo + "_elbow", map[hi + "Arm"], map[hi + "ForeArm"]])
		chains.append([lo + "_elbow", lo + "_wrist", map[hi + "ForeArm"], map[hi + "Hand"]])
	var foot_lock := {}
	var contacts_path := String(options.get("contacts", ""))
	if contacts_path != "" and FileAccess.file_exists(contacts_path):
		var contacts: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(contacts_path))
		foot_lock = {"planted": contacts["planted"], "fps": contacts["fps"], "blend": 3, "legs": [
			[map["LeftUpLeg"], map["LeftLeg"], map["LeftFoot"]], [map["RightUpLeg"], map["RightLeg"], map["RightFoot"]]]}
	var hips_args := ["left_hip", "right_hip", map["LeftUpLeg"], map["RightUpLeg"]]
	var force_loop: bool = options.get("force_loop", false)
	var result := HumanoidRetargeter.retarget_clip(source_skeleton, animation, target_skeleton, config,
			force_loop, false, chains, hips_args, {})
	var wanted_speed := float(options.get("speed", 0.0))
	if wanted_speed > 0.0 and not options.get("inplace", false): # GVHMR static-camera travel under-reads: rescale the hips travel to a target m/s
		var measured := _hips_speed(result)
		if measured >= 0.05:
			_scale_source_travel(animation, wanted_speed / measured) # (the source track: the foot lock then sees the final motion)
	result = HumanoidRetargeter.retarget_clip(source_skeleton, animation, target_skeleton, config,
			force_loop, false, chains, hips_args, foot_lock)
	if options.get("inplace", false):
		HumanoidRetargeter.make_clip_in_place(result)
	if float(options.get("damp", 1.0)) < 1.0: # (a clip played over a held pose: its swing is cut to this share of the way from its first pose)
		_damp_rotations(result, float(options["damp"]))
	if options.get("lock_xz", false): # (a clip played while the game moves the body (a slide): the pelvis keeps its height and posture but never leaves the capsule, whatever curve the clip travels on)
		var hips_rest := target_skeleton.find_bone(StringName(map["Hips"]))
		_lock_hips_horizontal(result, String(map["Hips"]), target_skeleton.get_bone_rest(hips_rest).origin if hips_rest >= 0 else Vector3.ZERO)
	if absf(float(options.get("yaw", 0.0))) > 0.01: # (a clip authored with the body turned to one side of the way it travels: the pelvis is turned about the vertical so the clip faces the way the game moves the body)
		_yaw_hips(result, String(map["Hips"]), deg_to_rad(float(options["yaw"])))
	if options.get("lock_hips", false): # (the body's own motion is made elsewhere (the hang, held by the hands' IK): the clip moves the limbs and the torso, not the pelvis)
		_lock_hips(result, String(map["Hips"]))
	if options.get("flatten_y", false): # (a climb: the body's height is the game's, the clip only moves the limbs; its loop would pop by the height it gained)
		_remove_vertical_trend(result, String(map["Hips"]))
	if options.get("reverse", false): # (a climb down is the climb up played backwards)
		_reverse_animation(result)
	var hands := String(options.get("hands", ""))
	if hands != "":
		HandPresets.apply(result, target_skeleton, map, hands)
	source_skeleton.free()
	return result


## Every joint's rotation moved `share` of the way from its first key's rotation (1 = the clip as it is, 0 = the first pose held).
static func _damp_rotations(animation: Animation, share: float) -> void:
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_ROTATION_3D or animation.track_get_key_count(track) < 2:
			continue
		var first := animation.track_get_key_value(track, 0) as Quaternion
		for k in animation.track_get_key_count(track):
			animation.track_set_key_value(track, k, first.slerp(animation.track_get_key_value(track, k) as Quaternion, share))


## The hips' position held at its first key for the whole clip.
static func _lock_hips(animation: Animation, hips: String) -> void:
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_POSITION_3D or not String(animation.track_get_path(track)).ends_with(":" + hips):
			continue
		var first := animation.track_get_key_value(track, 0) as Vector3
		for k in animation.track_get_key_count(track):
			animation.track_set_key_value(track, k, first)
		return


## The pelvis keeps its height over the whole clip but its horizontal place is the skeleton's rest place (over the capsule): the clip's own travel is removed (`make_clip_in_place` only takes out the straight line from the first key to the last,
## and a slide's travel is a curve, so the mesh ran 2-3 m off the capsule in the middle of it).
static func _lock_hips_horizontal(animation: Animation, hips: String, rest: Vector3) -> void:
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_POSITION_3D or not String(animation.track_get_path(track)).ends_with(":" + hips):
			continue
		for k in animation.track_get_key_count(track):
			var value := animation.track_get_key_value(track, k) as Vector3
			animation.track_set_key_value(track, k, Vector3(rest.x, value.y, rest.z)) # (over the capsule's centre: the skeleton's rest place)
		return


## The pelvis turned by `angle` about the vertical over the whole clip (the whole body turns with it).
static func _yaw_hips(animation: Animation, hips: String, angle: float) -> void:
	var turn := Quaternion(Vector3.UP, angle)
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_ROTATION_3D or not String(animation.track_get_path(track)).ends_with(":" + hips):
			continue
		for k in animation.track_get_key_count(track):
			animation.track_set_key_value(track, k, turn * (animation.track_get_key_value(track, k) as Quaternion))
		return


## The clip played backwards: every key at length - its time.
static func _reverse_animation(animation: Animation) -> void:
	var length := animation.length
	for track in animation.get_track_count():
		var times: Array[float] = []
		var values: Array = []
		for k in animation.track_get_key_count(track):
			times.append(animation.track_get_key_time(track, k))
			values.append(animation.track_get_key_value(track, k))
		for k in range(animation.track_get_key_count(track) - 1, -1, -1):
			animation.track_remove_key(track, k)
		for k in range(times.size() - 1, -1, -1):
			animation.track_insert_key(track, length - times[k], values[k])


## Takes the straight-line rise from the first key to the last off the hips' height (the wobble stays), so a climbing clip ends at the height it began.
static func _remove_vertical_trend(animation: Animation, hips: String) -> void:
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_POSITION_3D or not String(animation.track_get_path(track)).ends_with(":" + hips):
			continue
		var keys := animation.track_get_key_count(track)
		if keys < 2:
			return
		var first := animation.track_get_key_value(track, 0) as Vector3
		var last := animation.track_get_key_value(track, keys - 1) as Vector3
		var length := maxf(animation.track_get_key_time(track, keys - 1), 0.001)
		for k in keys:
			var value := animation.track_get_key_value(track, k) as Vector3
			value.y -= (last.y - first.y) * animation.track_get_key_time(track, k) / length
			animation.track_set_key_value(track, k, value)
		return


static func _hips_speed(animation: Animation) -> float:
	for track in animation.get_track_count():
		if animation.track_get_type(track) == Animation.TYPE_POSITION_3D and animation.track_get_key_count(track) >= 2:
			var first: Vector3 = animation.track_get_key_value(track, 0)
			var last: Vector3 = animation.track_get_key_value(track, animation.track_get_key_count(track) - 1)
			return Vector2(last.x - first.x, last.z - first.z).length() / maxf(animation.length, 0.001)
	return 0.0


## Scales the horizontal travel of the first position track (the pelvis) about its first key.
static func _scale_source_travel(animation: Animation, factor: float) -> void:
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_POSITION_3D:
			continue
		var first: Vector3 = animation.track_get_key_value(track, 0)
		for key in animation.track_get_key_count(track):
			var v: Vector3 = animation.track_get_key_value(track, key)
			animation.track_set_key_value(track, key, Vector3(first.x + (v.x - first.x) * factor, v.y,
					first.z + (v.z - first.z) * factor))
		return

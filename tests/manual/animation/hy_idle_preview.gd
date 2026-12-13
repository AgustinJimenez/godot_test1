extends RefCounted
## Reel-only playback. Each V2 clip contains one breath with matching endpoints.
## Bake alternate cycles when tuning changes, then switch at the end of a breath.

const CLIPS := ["HY_Idle_Default_v2", "HY_Idle_Default_v2_2"]
const SWAY_WEIGHTS := {
	"Spine": 0.65, "Spine1": 0.35, "Neck": -0.8, "LeftArm": -0.43, "RightArm": -0.43,
}
const UPPER := ["Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder",
		"LeftArm", "RightArm", "Neck"]

var _rng := RandomNumberGenerator.new()
var _base: String
var _last_time := 0.0
var _until_deep := 0
var _until_turn := 0
var _cycle := 1
var _duration := 0.0
var _sway_side := ""
var settings: Dictionary


func prepare(library: AnimationLibrary, clip: String, skel: Skeleton3D, roles: Dictionary) -> void:
	_base = clip
	_duration = settings.normal
	_sway_side = "_sway_left" if _rng.randi_range(0, 1) else "_sway_right"
	_schedule_first()
	_bake(library, skel, roles, "reset")


func _schedule_first() -> void:
	# Start partway through the first deep interval so the preview shows it early.
	_until_deep = maxi(1, int(settings.deep_gap) - 2) + _rng.randi_range(0, 1)
	_until_turn = int(settings.turn_gap) + _rng.randi_range(0, 1)


func _bake(library: AnimationLibrary, skel: Skeleton3D, roles: Dictionary, key: String) -> void:
	var source := library.get_animation(_base)
	if key in ["depth", "reset"]:
		_replace(library, "_deep", _make_deep(source, roles))
	for direction: int in [-1, 1]:
		var side := "_left" if direction > 0 else "_right"
		if key in ["turn", "reset"]:
			_replace(library, side, _make_turn(source, skel, roles, direction))
		if key in ["sway", "reset"]:
			_replace(library, "_sway" + side, _make_sway(source, skel, roles, direction))


func _replace(library: AnimationLibrary, suffix: String, anim: Animation) -> void:
	var name := _base + suffix
	if library.has_animation(name):
		library.remove_animation(name)
	library.add_animation(name, anim)


func _make_deep(source: Animation, roles: Dictionary) -> Animation:
	var chest: Array[StringName] = []
	for role: String in UPPER:
		if roles.has(role):
			chest.append(roles[role])
	var deep := source.duplicate() as Animation
	for track in source.get_track_count():
		if source.track_get_type(track) != Animation.TYPE_ROTATION_3D:
			continue
		var bone := source.track_get_path(track).get_concatenated_subnames()
		if bone not in chest:
			continue
		# Amplify the existing motion around the exhaled pose, including the
		# arm and neck counter-rotations that keep hands and gaze steady.
		var rest: Quaternion = source.track_get_key_value(track, 0)
		for key in source.track_get_key_count(track):
			var pose: Quaternion = source.track_get_key_value(track, key)
			deep.track_set_key_value(track, key, rest.slerp(pose, settings.depth).normalized())
	return deep


func _make_turn(source: Animation, skel: Skeleton3D, roles: Dictionary, side: int) -> Animation:
	var glance := source.duplicate() as Animation
	for track in source.get_track_count():
		if source.track_get_type(track) != Animation.TYPE_ROTATION_3D:
			continue
		var bone := source.track_get_path(track).get_concatenated_subnames()
		if bone != roles.get("Neck", "") and bone != roles.get("Head", ""):
			continue
		var axis := skel.get_bone_global_rest(skel.find_bone(bone)).basis.inverse() * Vector3.UP
		var share := 0.4 if bone == roles.get("Neck", "") else 0.6
		var angle := deg_to_rad(settings.turn) * share * side
		for key in source.track_get_key_count(track):
			var t := source.track_get_key_time(track, key) / source.length
			var pose: Quaternion = source.track_get_key_value(track, key)
			var turn := Quaternion(axis.normalized(), angle * _turn_amount(t))
			glance.track_set_key_value(track, key, pose * turn)
	return glance


## Roll the spine toward one shoulder. Counter-rotate the neck and upper arms
## to keep the eyes level and the fingers clear. Leave hips and legs untouched.
func _make_sway(source: Animation, skel: Skeleton3D, roles: Dictionary, side: int) -> Animation:
	var sway := source.duplicate() as Animation
	var left := skel.get_bone_global_rest(skel.find_bone(roles["LeftArm"])).origin
	var right := skel.get_bone_global_rest(skel.find_bone(roles["RightArm"])).origin
	var axis := Vector3.UP.cross(left - right).normalized()
	for role: String in SWAY_WEIGHTS:
		if not roles.has(role):
			continue
		var bone := skel.find_bone(roles[role])
		if bone < 0:
			continue
		var local := (skel.get_bone_global_rest(bone).basis.inverse() * axis).normalized()
		var angle := deg_to_rad(settings.sway) * side * float(SWAY_WEIGHTS[role])
		for track in source.get_track_count():
			if source.track_get_type(track) != Animation.TYPE_ROTATION_3D:
				continue
			if source.track_get_path(track).get_concatenated_subnames() != roles[role]:
				continue
			for key in source.track_get_key_count(track):
				var t := source.track_get_key_time(track, key) / source.length
				var pose: Quaternion = source.track_get_key_value(track, key)
				sway.track_set_key_value(track, key, pose * Quaternion(local, angle * _sway_amount(t)))
	return sway


func _sway_amount(t: float) -> float:
	# Offset the peak from the inhale and ease back to the shared loop pose.
	return smoothstep(0.03, 0.62, t) * (1.0 - smoothstep(0.62, 1.0, t))


func _turn_amount(t: float) -> float:
	return smoothstep(0.1, 0.38, t) * (1.0 - smoothstep(0.54, 0.94, t))


## Preview an edit at the current phase without restarting the idle schedule.
func tune(key: String, player: AnimationPlayer, skel: Skeleton3D, roles: Dictionary) -> float:
	var time := player.current_animation_position
	var suffix := String(player.current_animation).trim_prefix(_base)
	match key:
		"deep_gap":
			_until_deep = int(settings.deep_gap) + _rng.randi_range(0, 3)
			return _duration
		"turn_gap":
			_until_turn = int(settings.turn_gap) + _rng.randi_range(0, 4)
			return _duration
		"chance":
			return _duration
		"normal":
			suffix = ""
		"deep", "depth":
			suffix = "_deep"
		"turn":
			if suffix not in ["_left", "_right"]:
				suffix = "_left"
		"sway":
			if not suffix.begins_with("_sway"):
				suffix = _sway_side
		"reset":
			suffix = ""
			_schedule_first()
	if key in ["depth", "turn", "sway", "reset"]:
		player.stop()
		_bake(player.get_animation_library(&""), skel, roles, key)
	_duration = settings.deep if suffix == "_deep" else settings.normal
	var length := player.get_animation(_base).length
	player.play(_base + suffix, 0.0, length / _duration)
	player.seek(time, true)
	_last_time = time
	return _duration


## Report the preview layer only. The recorded take may have its own slight head motion.
func readout(player: AnimationPlayer) -> String:
	var t := player.current_animation_position / player.current_animation_length
	var suffix := String(player.current_animation).trim_prefix(_base)
	var deep := suffix == "_deep"
	var head := "None"
	var sway := "Centered"
	if suffix in ["_sway_left", "_sway_right"]:
		var side := "Left" if suffix == "_sway_left" else "Right"
		sway = "%s  %.1f°" % [side, settings.sway * _sway_amount(t)]
	if suffix in ["_left", "_right"]:
		var degrees: float = settings.turn * _turn_amount(t)
		head = "%s  %.1f°" % ["Left" if suffix == "_left" else "Right", degrees]
	var turn_cycle := _cycle + maxi(1, _until_turn)
	if turn_cycle == _cycle + _until_deep:
		turn_cycle += 1 # Deep breaths take priority.
	return "\n".join([
		"Breath %d   ·   %s   ·   %s" % [_cycle, "Deep" if deep else "Normal",
				"Inhale" if t < 0.5 else "Exhale"],
		"%.1f / %.1f s   ·   %.1f breaths/min" % [t * _duration, _duration, 60.0 / _duration],
		"Chest motion  %.1f×     Head turn  %s" % [settings.depth if deep else 1.0, head],
		"Body sway  " + sway,
		"Next deep breath  #%d     Next turn  #%d" % [_cycle + _until_deep, turn_cycle],
	])


## Return the new cycle length only when a new breath starts.
func update(player: AnimationPlayer) -> float:
	var time := player.current_animation_position
	var seconds := 0.0
	if time < _last_time:
		_cycle += 1
		_until_deep -= 1
		_until_turn -= 1
		var suffix := ""
		seconds = settings.normal + _rng.randf_range(-settings.spread, settings.spread)
		if _until_deep <= 0:
			suffix = "_deep"
			seconds = settings.deep + _rng.randf_range(-0.8, 0.8) * settings.spread
			_until_deep = int(settings.deep_gap) + _rng.randi_range(0, 3)
		elif _until_turn <= 0:
			suffix = "_left" if _rng.randi_range(0, 1) else "_right"
			_until_turn = int(settings.turn_gap) + _rng.randi_range(0, 4)
		elif _rng.randf() < settings.chance / 100.0:
			suffix = _sway_side
			_sway_side = "_sway_right" if suffix == "_sway_left" else "_sway_left"
		_duration = seconds
		player.play(_base + suffix, 0.0, player.current_animation_length / seconds)
		player.seek(time, true)
	_last_time = time
	return seconds

extends Node3D
## A reel of catalog clips on a character, for recording (`--write-movie`) and reviewing: every clip of the catalog with the rating `usable` and a name starting with `prefix` (default HY_), one after the other, each
## with its name on screen. `godot --path . --write-movie reel.avi res://tests/manual/animation/hy_clip_reel.tscn -- reel=1 [prefix=HY_] [only=A,B] [target=res://...character.json] [seconds=2.6]`
## Without `reel=1` it is a viewer instead: a dropdown of every clip of the catalog (any rating, the rating beside the name) with `prefix` (default HY_), the chosen one looping, Prev / Next buttons (or Left / Right), a pause box, an orbit camera (drag with the left or middle mouse button, wheel zooms).

var _clips: Array[String] = []
var _index := -1
var _time := 0.0
var _seconds := 2.6
var _player: AnimationPlayer
var _skeleton: Skeleton3D
var _label: Label
var _camera: Camera3D
var _focus := Vector3(0.0, 1.0, 0.0)
var _viewer := false
var _yaw := 0.6 ## the viewer's orbit camera: drag with the left or middle mouse button, wheel to zoom
var _pitch := 0.15
var _distance := 4.3
var _entries: Dictionary = {} # name -> catalog entry (the viewer retargets a clip when it is picked)
var _manifest: Dictionary
var _library: AnimationLibrary
var _picker: OptionButton
var _pause: CheckBox
var _marks: Array = [] # [clip name, start second] for the sheet maker


func _ready() -> void:
	var options := {}
	for arg in OS.get_cmdline_user_args():
		if "=" in arg:
			options[arg.get_slice("=", 0)] = arg.get_slice("=", 1)
	_seconds = float(options.get("seconds", "2.6"))
	_viewer = not options.has("reel") and not options.has("report")
	var manifest: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(String(options.get("target", "res://assets/models/mixamo_characters/Y Bot.character.json"))))
	var root: Node = (load(manifest["model_path"]) as PackedScene).instantiate()
	add_child(root)
	_skeleton = root.find_child("Skeleton3D", true, false) as Skeleton3D
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-45.0, 30.0, 0.0)
	add_child(light)
	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40.0, 40.0)
	floor_mesh.mesh = plane
	add_child(floor_mesh)
	_camera = Camera3D.new()
	add_child(_camera)
	_camera.make_current()
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(20.0, 20.0)
	_label.add_theme_font_size_override("font_size", 34)
	layer.add_child(_label)
	add_child(layer)
	_player = AnimationPlayer.new()
	root.add_child(_player)
	_player.root_node = _player.get_path_to(root)
	var library := AnimationLibrary.new()
	_library = library
	_manifest = manifest
	var prefix := String(options.get("prefix", "HY_"))
	var only: PackedStringArray = String(options.get("only", "")).split(",", false)
	for entry: Dictionary in GvhmrPack.catalog():
		var name := String(entry["name"])
		if _viewer:
			if name.begins_with(prefix):
				_entries[name] = entry
				_clips.append(name)
			continue
		if not name.begins_with(prefix) or (only.size() > 0 and not only.has(name)) or (only.size() == 0 and String(entry["rating"]) != "usable"):
			continue
		var clip := GvhmrPack.retarget(GvhmrPack.DIR + "json/%s.json" % String(entry.get("source", name)), _skeleton, manifest["humanoid_map"], {
			"speed": float(entry.get("speed", 0.0)), "inplace": bool(entry.get("in_place", false)),
			"hands": String(entry.get("hands", "relaxed")), "force_loop": false, "flatten_y": bool(entry.get("flatten_y", false)), "reverse": bool(entry.get("reverse", false))})
		library.add_animation(StringName(name), clip)
		if options.has("report"): # the hips' height along the clip, and how far the end is from the start (a loop pops by that much)
			for track in clip.get_track_count():
				if clip.track_get_type(track) == Animation.TYPE_POSITION_3D:
					var lo := 1e9
					var hi := -1e9
					for k in clip.track_get_key_count(track):
						var y := (clip.track_get_key_value(track, k) as Vector3).y
						lo = minf(lo, y)
						hi = maxf(hi, y)
					var first := (clip.track_get_key_value(track, 0) as Vector3).y
					var last := (clip.track_get_key_value(track, clip.track_get_key_count(track) - 1) as Vector3).y
					print("REPORT %s hips y %.2f..%.2f, first %.2f, last %.2f, loop pop %.2f m" % [name, lo, hi, first, last, absf(last - first)])
					break
		_clips.append(name)
	_player.add_animation_library(&"", library)
	if _viewer:
		_build_viewer(layer)
		_pick(0)
		return
	_next()


func _build_viewer(layer: CanvasLayer) -> void:
	_label.position = Vector2(20.0, 70.0)
	var bar := HBoxContainer.new()
	bar.position = Vector2(20.0, 16.0)
	layer.add_child(bar)
	var prev := Button.new()
	prev.text = "<"
	prev.pressed.connect(func() -> void: _pick(posmod(_index - 1, _clips.size())))
	bar.add_child(prev)
	_picker = OptionButton.new()
	_picker.custom_minimum_size = Vector2(460.0, 0.0)
	for name in _clips:
		_picker.add_item("%s   [%s]" % [name, String((_entries[name] as Dictionary).get("rating", "?"))])
	_picker.item_selected.connect(_pick)
	bar.add_child(_picker)
	var next := Button.new()
	next.text = ">"
	next.pressed.connect(func() -> void: _pick((_index + 1) % _clips.size()))
	bar.add_child(next)
	_pause = CheckBox.new()
	_pause.text = "pause"
	_pause.toggled.connect(func(on: bool) -> void: _player.speed_scale = 0.0 if on else 1.0)
	bar.add_child(_pause)


## The viewer plays clip `i` on a loop (it is retargeted the first time it is picked).
func _pick(i: int) -> void:
	_index = i
	var name := _clips[i]
	var entry: Dictionary = _entries[name]
	if not _library.has_animation(StringName(name)):
		var clip := GvhmrPack.retarget(GvhmrPack.DIR + "json/%s.json" % String(entry.get("source", name)), _skeleton, _manifest["humanoid_map"], {
				"speed": float(entry.get("speed", 0.0)), "inplace": bool(entry.get("in_place", false)),
				"hands": String(entry.get("hands", "relaxed")), "force_loop": false, "flatten_y": bool(entry.get("flatten_y", false)), "reverse": bool(entry.get("reverse", false))})
		clip.loop_mode = Animation.LOOP_LINEAR
		_library.add_animation(StringName(name), clip)
	_picker.select(i)
	_player.play(StringName(name))
	_player.speed_scale = 0.0 if _pause.button_pressed else 1.0
	var anim := _player.get_animation(StringName(name))
	_label.text = "%s   %.1f s   %s" % [name, anim.length, String(entry.get("rating", "?"))]


func _next() -> void:
	_index += 1
	_time = 0.0
	if _index >= _clips.size():
		print("REEL_MARKS ", JSON.stringify(_marks))
		get_tree().quit()
		return
	var name := _clips[_index]
	_marks.append([name, snappedf(float(_index) * _seconds, 0.01)])
	_label.text = name
	_player.play(StringName(name))
	var anim := _player.get_animation(StringName(name))
	_player.speed_scale = maxf(anim.length / _seconds, 0.5) if anim.length > _seconds else 1.0


func _unhandled_input(event: InputEvent) -> void:
	if not _viewer:
		return
	if event is InputEventMouseMotion and (event.button_mask & (MOUSE_BUTTON_MASK_LEFT | MOUSE_BUTTON_MASK_MIDDLE)) != 0:
		_yaw -= event.relative.x * 0.008
		_pitch = clampf(_pitch + event.relative.y * 0.008, -1.2, 1.4)
	elif event is InputEventMouseButton and event.pressed:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			_distance = maxf(_distance * 0.9, 0.8)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_distance = minf(_distance * 1.1, 14.0)


func _unhandled_key_input(event: InputEvent) -> void:
	if _viewer and event.is_pressed() and not event.is_echo() and not _clips.is_empty():
		if event.is_action(&"ui_right"):
			_pick((_index + 1) % _clips.size())
		elif event.is_action(&"ui_left"):
			_pick(posmod(_index - 1, _clips.size()))


func _process(delta: float) -> void:
	if not _viewer:
		_time += delta
		if _time >= _seconds:
			_next()
	if _skeleton != null and _skeleton.get_bone_count() > 0:
		var hips := _skeleton.global_transform * _skeleton.get_bone_global_pose(0).origin
		_focus = _focus.lerp(Vector3(hips.x, clampf(hips.y, 0.8, 2.5), hips.z), clampf(delta * 5.0, 0.0, 1.0))
	if _viewer:
		_camera.look_at_from_position(_focus + Vector3(sin(_yaw) * cos(_pitch), sin(_pitch), cos(_yaw) * cos(_pitch)) * _distance, _focus)
	else:
		_camera.look_at_from_position(_focus + Vector3(2.6, 0.5, 3.4), _focus)

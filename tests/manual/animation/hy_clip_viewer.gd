extends Node3D
## A reel of catalog clips on a character, for recording (`--write-movie`) and reviewing: every clip of the catalog with the rating `usable` and a name starting with `prefix` (default HY_), one after the other, each
## with its name on screen. `godot --path . --write-movie reel.avi res://tests/manual/animation/hy_clip_viewer.tscn -- reel=1 [prefix=HY_] [only=A,B] [target=res://...character.json (default: the IK v2 lab's human avatar)] [seconds=2.6]`
## Without `reel=1` it is a viewer instead: a dropdown of every clip of the catalog (any rating, the rating beside the name) with `prefix` (default HY_), the chosen one looping, Prev / Next buttons (or Left / Right), a pause box, an orbit camera (drag with the left or middle mouse button, wheel zooms).

## Viewer: raw=1 prefix=Climb_Ledge opens the original SMPL-X skeleton.
const RawSkeleton = preload("res://tests/manual/animation/hy_raw_skeleton.gd")
const IdlePreview = preload("res://tests/manual/animation/hy_idle_preview.gd")
const IdleControls = preload("res://tests/manual/animation/hy_idle_controls.gd")
const WalkPreview = preload("res://tests/manual/animation/hy_walk_preview.gd")
const ProceduralWalk = preload("res://tests/manual/animation/hy_procedural_walk.gd")
const ClipTweaks = preload("res://tests/manual/animation/hy_clip_tweaks.gd")
const GaitVariation = preload("res://tests/manual/animation/hy_gait_variation.gd")
var _procedural: ProceduralWalk ## the panel of the gait shown now (or the first)
var _gaits: Array[ProceduralWalk] = []
var _tweaks: ClipTweaks
var _gait_variation: GaitVariation
var _gait_variation_on := true
var _walk: WalkPreview
var _walk_controls: IdleControls
const HeadSway = preload("res://tests/manual/animation/hy_head_sway.gd")
const ArmSwing = preload("res://tests/manual/animation/hy_arm_swing.gd")
const ShoulderLook = preload("res://tests/manual/animation/hy_shoulder_look.gd")
var _look: ShoulderLook
var _arm_swing: ArmSwing
var _head_sway: HeadSway
var _tuning: IdleControls
var _idle_preview: IdlePreview
var _variation: CheckBox
var _variation_info: Label
var _raw: RawSkeleton
var _character: Node3D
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
var _shot_dir := "" ## `shotdir=<folder> only=A,B`: the viewer plays each named clip and saves the window at 0.4 s, 1.0 s and 1.6 s (png), then quits
var _shot_clips: Array[String] = []
var _shot_time := 0.0
var _shot_taken := 0
var _yaw := 0.6 ## the viewer's orbit camera: drag with the left or middle mouse button, wheel to zoom
var _pitch := 0.15
var _distance := 1.62
var _entries: Dictionary = {} # name -> catalog entry (the viewer retargets a clip when it is picked)
var _manifest: Dictionary
var _library: AnimationLibrary
var _picker: OptionButton
var _category_picker: OptionButton
var _subgroup_picker: OptionButton
var _prompt: Label
var _categories: Dictionary = {} # category -> [clip names]
var _shown: Array[String] = [] # the clips in the chosen category (the dropdown's items)
var _pause: CheckBox
var _marks: Array = [] # [clip name, start second] for the sheet maker


func _ready() -> void:
	var options := {}
	for arg in OS.get_cmdline_user_args():
		if "=" in arg:
			options[arg.get_slice("=", 0)] = arg.get_slice("=", 1)
	_seconds = float(options.get("seconds", "2.6"))
	_viewer = not options.has("reel") and not options.has("report")
	_shot_dir = String(options.get("shotdir", ""))
	for key: String in ["collar_limit"]:
		if options.has(key):
			_experiment[key] = float(options[key])
	_yaw = float(options.get("yaw", "0.6")) * PI / 180.0 if options.has("yaw") else _yaw
	_distance = float(options.get("dist", str(_distance)))
	_pitch = float(options.get("pitch", "8.6")) * PI / 180.0 if options.has("pitch") else _pitch
	_shot_clips.assign(String(options.get("only", "")).split(",", false))
	var manifest: Dictionary
	var root: Node
	if options.has("target"): # a character json (the reel's old Y Bot)
		manifest = JSON.parse_string(FileAccess.get_file_as_string(String(options["target"])))
		root = (load(manifest["model_path"]) as PackedScene).instantiate()
		add_child(root)
		_skeleton = root.find_child("Skeleton3D", true, false) as Skeleton3D
	else: # the foot IK v2 lab's character: the male human avatar with the villager clothes
		root = HumanAvatar.build({"gender": "male", "clothes": "villager"}, 1, false)
		add_child(root)
		_skeleton = root.find_child("Skeleton3D", true, false) as Skeleton3D
		if options.has("bare"): # only the body mesh: is the pose deformed, or the garment over it?
			for mesh: Node in root.find_children("*", "MeshInstance3D", true, false):
				(mesh as MeshInstance3D).visible = String(mesh.name).ends_with("body")
		var prefix_found = HumanoidRetargeter.detect_bone_prefix(_skeleton)
		manifest = {"humanoid_map": CharacterEditorRigHandler.auto_map(_skeleton) if prefix_found == null or prefix_found == "B-" else CharacterEditorRigHandler.full_map_from_prefix(_skeleton, prefix_found)}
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
	_player.root_node = _player.get_path_to(_skeleton.get_parent()) # (the clips' tracks are "Skeleton3D:bone": relative to the skeleton's parent)
	var library := AnimationLibrary.new()
	_library = library
	_manifest = manifest
	var prefix := String(options.get("prefix", "" if _viewer else "HY_"))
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
		var clip := GvhmrPack.retarget(GvhmrPack.source_path(entry), _skeleton, manifest["humanoid_map"], GvhmrPack.options_of(entry))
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
	if _viewer: # reel-only: the walk and the jog generated from gait profiles fitted to a source clip each
		for gait: Dictionary in ProceduralWalk.GAITS:
			if _entries.has(gait.reference):
				_entries[gait.name] = {"name": gait.name, "category": _entries[gait.reference].get("category", "Walk"), "rating": "reel-only", "hands": gait.hands, "prompt": "Generated natively from a gait profile fitted to %s (no source clip is played). Cadence and step width are parameters." % gait.reference}
				_clips.append(gait.name)
	if _viewer:
		_character = root as Node3D
		_raw = RawSkeleton.new()
		_raw.visible = options.get("raw", "0") == "1"
		_character.visible = not _raw.visible
		add_child(_raw)
		_build_viewer(layer)
		var initial: String = ProceduralWalk.GAITS[0].name if PROCEDURAL_ONLY else "HY_Walk_Masculine_v2"
		if _shot_dir != "" and not _shot_clips.is_empty():
			initial = _shot_clips[0]
		if _entries.has(initial):
			_select_clip(initial)
		elif _category_picker.item_count > 0:
			_fill_category(0)
		return
	_next()


## The dropdowns list only the procedural animations being evaluated now (ProceduralWalk.GAITS). Set false for the full category / version / clip lists again.
const PROCEDURAL_ONLY := true
const PROCEDURAL_CATEGORY := "Procedural"
## Clips listed beside the procedural ones to compare against: HY-Motion (same prompt style as HY_Walk_Masculine_v2) and an H3 video turned into motion by GVHMR.
const COMPARE_CLIPS := ["HY_Jog_Masculine_v2", "Run_Jog_Casual_H3", "Run_Sprint_Casual_H3", "Crouch_Idle_Tactical_H3", "Crouch_LookAround_Tactical_H3", "Crouch_Idle_Kneel_H3"]

const GROUPS: Array = [["Beam", "Beam"], ["Monkey bars", "Bar"], ["Rope", "Rope"], ["Zipline", "Zip"], ["Pole", "Pole"], ["Ladder", "Ladder"], ["Cover", "Cover"], ["Vault", "Vault"], ["Vault", "Mantle"], ["Slide", "Slide"], ["Wall run / jump", "WallRun"], ["Wall run / jump", "WallJump"], ["Wall run / jump", "WallKick"], ["Wall run / jump", "TicTac"],
		["Wall climb", "Wall"], ["Wall climb", "Sidle"], ["Hang / shimmy", "Hang"], ["Hang / shimmy", "Shimmy"], ["Hang / shimmy", "Drop"], ["Hang / shimmy", "Pull"], ["Hang / shimmy", "Ledge"], ["Hang / shimmy", "Corner"], ["Hang / shimmy", "Grab"],
		["Leap / land", "Leap"], ["Leap / land", "Jump"], ["Leap / land", "Land"], ["Leap / land", "Roll"], ["Slip / fall", "Slip"], ["Slip / fall", "Fall"], ["Slip / fall", "Stumble"], ["Crawl / sneak", "Crawl"], ["Crawl / sneak", "Sneak"]]


## The dropdown's category of a clip: the catalog's own, but its big "Climb" is split by what the clip is for (from its name).
func _category_of(name: String, entry: Dictionary) -> String:
	if PROCEDURAL_ONLY:
		return PROCEDURAL_CATEGORY if _is_procedural(name) else ""
	var category := String(entry.get("category", "Other"))
	if category != "Climb":
		return category
	var stem := name.trim_prefix("HY_")
	for group: Array in GROUPS:
		if stem.begins_with(String(group[1])) or stem.contains(String(group[1])):
			return "Climb: " + String(group[0])
	return "Climb: other"


## The body, face and underwear (everything that is not a garment): off leaves the clothes alone, to look at them without the body behind.
func _show_body(on: bool) -> void:
	for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
		if not String(mi.name).begins_with("@") and String(mi.name) != "male_underwear":
			mi.visible = on


## The shirt is the garment mesh with the most vertices weighted to the arm bones (its sleeves); the body and the other garments are left alone.
func _show_shirt(on: bool) -> void:
	var map: Dictionary = _manifest["humanoid_map"]
	var arms := {}
	for role: String in ["LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand"]:
		arms[_skeleton.find_bone(String(map[role]))] = true
	var shirt: MeshInstance3D = null
	var most := 0
	for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
		if mi.skin == null or mi.mesh == null or String(mi.name).ends_with("body"):
			continue
		var binds: Array[int] = []
		for i in mi.skin.get_bind_count():
			var bone := mi.skin.get_bind_bone(i)
			binds.append(bone if bone >= 0 else _skeleton.find_bone(mi.skin.get_bind_name(i)))
		var arrays := mi.mesh.surface_get_arrays(0)
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		if bones.is_empty():
			continue
		var per := bones.size() / (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
		var count := 0
		for v in (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size():
			var share := 0.0
			for k in per:
				if arms.has(binds[bones[v * per + k]]):
					share += weights[v * per + k]
			count += 1 if share >= 0.9 else 0
		if count > most:
			most = count
			shirt = mi
	if shirt != null and most > 200:
		shirt.visible = on
		# The garments under the shirt are drawn pulled in where the shirt covers them (`covered_inset`): with the shirt off that shows as holes and notches at the waistband.
		for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
			var material := mi.material_override as ShaderMaterial
			if mi == shirt or material == null or material.shader == null:
				continue
			var inset: Variant = material.get_shader_parameter(&"covered_inset")
			if inset == null:
				continue
			if not mi.has_meta(&"covered_inset_kept"):
				mi.set_meta(&"covered_inset_kept", inset)
			material.set_shader_parameter(&"covered_inset", mi.get_meta(&"covered_inset_kept") if on else 0.0)


func _is_procedural(name: String) -> bool:
	if COMPARE_CLIPS.has(name):
		return true
	for gait: Dictionary in ProceduralWalk.GAITS:
		if gait.name == name:
			return true
	return false


func _build_viewer(layer: CanvasLayer) -> void:
	for name in _clips:
		var category := _category_of(name, _entries[name])
		if category == "":
			continue # (not a procedural animation: kept in the library for the compare switch, left out of the lists)
		if not _categories.has(category):
			_categories[category] = []
		(_categories[category] as Array).append(name)
	_label.position = Vector2(20.0, 70.0)
	_label.add_theme_font_size_override("font_size", 26)
	_label.anchor_right = 0.5
	_label.offset_right = -90.0
	_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	var bar := HBoxContainer.new()
	bar.position = Vector2(20.0, 16.0)
	layer.add_child(bar)
	var prev := Button.new()
	prev.text = "<"
	prev.pressed.connect(func() -> void: _step(-1))
	bar.add_child(prev)
	_category_picker = OptionButton.new()
	_category_picker.custom_minimum_size = Vector2(230.0, 0.0)
	var names: Array = _categories.keys()
	names.sort()
	for category: String in names:
		_category_picker.add_item("%s (%d)" % [category, (_categories[category] as Array).size()])
		_category_picker.set_item_metadata(_category_picker.item_count - 1, category)
	_category_picker.item_selected.connect(_fill_category)
	bar.add_child(_category_picker)
	_subgroup_picker = OptionButton.new()
	_subgroup_picker.custom_minimum_size.x = 120.0
	_subgroup_picker.item_selected.connect(_fill_subgroup)
	bar.add_child(_subgroup_picker)
	_picker = OptionButton.new()
	_picker.custom_minimum_size = Vector2(320.0, 0.0)
	_picker.fit_to_longest_item = false
	_picker.item_selected.connect(func(i: int) -> void: _pick(_clips.find(_shown[i])))
	bar.add_child(_picker)
	var next := Button.new()
	next.text = ">"
	next.pressed.connect(func() -> void: _step(1))
	bar.add_child(next)
	_pause = CheckBox.new()
	_pause.text = "pause"
	_pause.toggled.connect(func(on: bool) -> void: _player.speed_scale = 0.0 if on else 1.0)
	bar.add_child(_pause)
	var body_toggle := CheckBox.new()
	body_toggle.text = "Body"
	body_toggle.button_pressed = true
	body_toggle.toggled.connect(func(on: bool) -> void: _show_body(on))
	bar.add_child(body_toggle)
	var shirt_toggle := CheckBox.new()
	shirt_toggle.text = "Shirt"
	shirt_toggle.button_pressed = true
	shirt_toggle.toggled.connect(func(on: bool) -> void: _show_shirt(on))
	bar.add_child(shirt_toggle)
	var raw_toggle := CheckBox.new()
	raw_toggle.text = "Raw skeleton"
	raw_toggle.button_pressed = _raw.visible
	raw_toggle.toggled.connect(_toggle_raw)
	bar.add_child(raw_toggle)
	_variation = CheckBox.new()
	_variation.text = "Idle variation"
	_variation.button_pressed = true
	_variation.toggled.connect(_toggle_variation)
	bar.add_child(_variation)
	# Keep long prompts clear of the clip title and the character.
	var panel := PanelContainer.new()
	layer.add_child(panel)
	panel.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	panel.offset_left = -400.0
	panel.offset_right = -20.0
	panel.offset_top = 62.0
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.06, 0.07, 0.09, 0.85)
	style.set_corner_radius_all(6)
	style.set_content_margin_all(12.0)
	panel.add_theme_stylebox_override("panel", style)
	var details := VBoxContainer.new()
	details.add_theme_constant_override("separation", 12)
	panel.add_child(details)
	_prompt = Label.new()
	_prompt.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	details.add_child(_prompt)
	_variation_info = Label.new()
	_variation_info.add_theme_color_override("font_color", Color("9ce4db"))
	details.add_child(_variation_info)
	_tuning = IdleControls.new()
	layer.add_child(_tuning)
	_tuning.build(style)
	_tuning.edited.connect(_tune_idle)
	_head_sway = HeadSway.new()
	_skeleton.add_child(_head_sway)
	_head_sway.setup(_manifest["humanoid_map"])
	_arm_swing = ArmSwing.new()
	_skeleton.add_child(_arm_swing)
	_arm_swing.setup(_manifest["humanoid_map"])
	_look = ShoulderLook.new()
	_skeleton.add_child(_look)
	_look.setup(_manifest["humanoid_map"])
	_tuning.glance_requested.connect(_play_glance)
	_walk_controls = IdleControls.new()
	layer.add_child(_walk_controls)
	_walk_controls.build(style, WalkPreview.CONTROLS)
	_walk = WalkPreview.new()
	_skeleton.add_child(_walk)
	_walk.setup(_manifest["humanoid_map"], _walk_controls.values)
	_walk_controls.edited.connect(_tune_walk)
	_walk_controls.glance_requested.connect(_walk_glance)
	for gait: Dictionary in ProceduralWalk.GAITS:
		var gait_panel := ProceduralWalk.new()
		layer.add_child(gait_panel)
		gait_panel.setup(_skeleton, _manifest["humanoid_map"], _player, _library, style, gait, _ensure_clip)
		gait_panel.visible = false
		gait_panel.rebuilt.connect(_procedural_changed)
		_gaits.append(gait_panel)
	_procedural = _gaits[0]
	_tweaks = ClipTweaks.new()
	layer.add_child(_tweaks)
	_tweaks.setup(_skeleton, _manifest["humanoid_map"], _player, _library, style)
	_tweaks.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT, false)
	_tweaks.grow_vertical = Control.GROW_DIRECTION_BEGIN
	_tweaks.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	_tweaks.offset_left = -400.0
	_tweaks.offset_right = -20.0
	_tweaks.offset_top = -20.0
	_tweaks.offset_bottom = -20.0
	_tweaks.changed.connect(_tweaks_changed)
	_gait_variation = GaitVariation.new()
	_skeleton.add_child(_gait_variation)
	_gait_variation.setup(_manifest["humanoid_map"])
	_tweaks.variation_changed.connect(func(on: bool, amount: float) -> void:
		_gait_variation_on = on
		_gait_variation.amount = amount
		_gait_variation.active = _gait_variation_on and _gait_variation_wanted(_clips[_index]))


## A switch or a slider of the procedural walk panel: regenerate, and keep the stride phase, the pause and the camera.
func _procedural_changed() -> void:
	var name := _clips[_index]
	var showing_procedural: bool = name == _procedural.clip_name
	var phase := _procedural.phase_of(_player.current_animation_position, showing_procedural)
	var target: String = _procedural.clip_name if _procedural.procedural else _procedural.reference
	_pick(_clips.find(target))
	if _library.has_animation(StringName(target)):
		_player.seek(_procedural.time_of(phase, target == _procedural.clip_name), true)


## The gait variation drifts only the looping run clips the walk / idle variation does not already cover.
func _gait_variation_wanted(name: String) -> bool:
	return not (name in WalkPreview.CLIPS or name in IdlePreview.CLIPS)


## A slider of the joint tweaks: apply them to the clip on screen, keeping its place in the loop.
func _tweaks_changed() -> void:
	var at := _player.current_animation_position
	_pick(_index)
	if _player.current_animation != "":
		_player.seek(at, true)


func _walk_glance() -> void:
	_walk.glance()
	_pause.button_pressed = false


func _tune_walk(key: String) -> void:
	_walk.sample(0.0, key)
	_head_sway.sample(0.0, _walk_controls.values.head_sway)
	if _pause.button_pressed:
		_skeleton.advance(0.0)
	_refresh_variation_info()


func _play_glance() -> void:
	if _idle_preview == null or _look.playing:
		return
	_look.start()
	_tuning.glance_button.disabled = true
	_pause.button_pressed = false


func _tune_idle(key: String) -> void:
	if _idle_preview != null:
		if key not in ["head_sway", "arm_swing", "glance"]:
			_show_duration(_idle_preview.tune(key, _player, _skeleton, _manifest["humanoid_map"]))
		_head_sway.sample(0.0, _tuning.values.head_sway)
		_arm_swing.sample(0.0, _tuning.values.arm_swing)
		_look.sample(0.0, _tuning.values.glance)
		if _pause.button_pressed:
			_skeleton.advance(0.0)
		_refresh_variation_info()


func _toggle_variation(_enabled: bool) -> void:
	var time := _player.current_animation_position
	_pick(_index)
	_player.seek(time, true)


func _toggle_raw(enabled: bool) -> void:
	var time := (_player if enabled else _raw.player).current_animation_position
	_raw.visible = enabled
	_character.visible = not enabled
	_pick(_index)
	var active := _raw.player if enabled else _player
	active.seek(minf(time, active.current_animation_length), true)
	if enabled:
		_raw.update_pose(0.0)


## Version tags are independent of the catalog's quality ratings.
func _subgroup(name: String) -> String:
	return "V2" if name.to_lower().split("_").has("v2") else "Other"


func _select_clip(name: String) -> void:
	var category := _category_of(name, _entries[name])
	for i in _category_picker.item_count:
		if _category_picker.get_item_metadata(i) == category:
			_fill_category(i, name)
			return
	_pick(_clips.find(name)) # (a clip that is not in the lists: shown anyway)


func _fill_category(index: int, initial: String = "") -> void:
	_category_picker.select(index)
	var category := String(_category_picker.get_item_metadata(index))
	var names: Array = _categories[category]
	var counts := {"V2": 0, "Other": 0}
	for name: String in names:
		counts[_subgroup(name)] += 1
	_subgroup_picker.clear()
	var selected := 0
	var groups := ["V2", "Other", "All"] if counts["V2"] > 0 and not PROCEDURAL_ONLY else ["All"]
	counts["All"] = names.size()
	for group: String in groups:
		if counts[group] == 0 or (group == "All" and counts["Other"] == 0):
			continue
		var item := _subgroup_picker.item_count
		_subgroup_picker.add_item("%s (%d)" % [group, counts[group]])
		_subgroup_picker.set_item_metadata(item, group)
		if initial != "" and _subgroup(initial) == group:
			selected = item
	_subgroup_picker.disabled = _subgroup_picker.item_count == 1
	_subgroup_picker.visible = not PROCEDURAL_ONLY
	_fill_subgroup(selected, initial)


func _fill_subgroup(index: int, initial: String = "") -> void:
	_subgroup_picker.select(index)
	var group := String(_subgroup_picker.get_item_metadata(index))
	var category := String(_category_picker.get_item_metadata(_category_picker.selected))
	_picker.clear()
	_shown.clear()
	for name: String in _categories[category]:
		if group != "All" and _subgroup(name) != group:
			continue
		_shown.append(name)
		_picker.add_item("%s   [%s]" % [name, String((_entries[name] as Dictionary).get("rating", "?"))])
	_pick(_clips.find(initial if _shown.has(initial) else _shown[0]))


## Previous / next stays inside the filtered animation list.
func _step(by: int) -> void:
	if _shown.size() < 2:
		return
	var at := _shown.find(_clips[_index])
	_pick(_clips.find(_shown[posmod(at + by, _shown.size())]))


## The viewer plays clip `i` on a loop (it is retargeted the first time it is picked).
func _pick(i: int) -> void:
	_index = i
	var name := _clips[i]
	var entry: Dictionary = _entries[name]
	if _shown.has(name):
		_picker.select(_shown.find(name))
	var prompt := String(entry.get("prompt", "")).strip_edges()
	_prompt.text = "Prompt\n" + prompt if not prompt.is_empty() else "No prompt saved"
	_idle_preview = null
	_variation_info.hide()
	var walking := name in WalkPreview.CLIPS
	var pair := false
	for gait_panel in _gaits:
		gait_panel.visible = false
		if name == gait_panel.clip_name or name == gait_panel.reference:
			_procedural = gait_panel
			pair = true
	_procedural.visible = pair and not _raw.visible
	_procedural.procedural = name == _procedural.clip_name
	_procedural.sync_switches(_procedural.procedural, _procedural.comparing)
	_variation.text = "Walk variation" if walking else "Idle variation"
	_variation.visible = (walking or name in IdlePreview.CLIPS) and not _raw.visible
	var enabled := _variation.visible and _variation.button_pressed and not (pair and _procedural.comparing)
	_tuning.visible = enabled and not walking
	_walk_controls.visible = enabled and walking
	_walk.active = _walk_controls.visible
	_walk.reset()
	_head_sway.active = enabled
	if enabled:
		var controls := _walk_controls if walking else _tuning
		_head_sway.sample(0.0, controls.values.head_sway)
	_arm_swing.active = _tuning.visible
	_look.active = _tuning.visible
	_look.stop()
	_tuning.glance_button.disabled = false
	_player.stop()
	if _raw.visible:
		_raw.load_source(GvhmrPack.source_path(_entries[_procedural.reference] if name == _procedural.clip_name else entry))
		_label.text = "%s   %.1f s   Raw skeleton" % [name, _raw.player.current_animation_length]
		return
	if name == _procedural.clip_name:
		if not _procedural.rebuild():
			_label.text = _procedural.failure
			return
	else:
		_ensure_clip(name)
	if _tuning.visible:
		_idle_preview = IdlePreview.new()
		_idle_preview.settings = _tuning.values
		_idle_preview.prepare(_library, name, _skeleton, _manifest["humanoid_map"])
	_tweaks.set_clip(name)
	_tweaks.apply(name)
	_gait_variation.active = _gait_variation_on and _gait_variation_wanted(name)
	var duration: float = _player.get_animation(name).length
	var seconds: float = _tuning.values.normal if _tuning.visible else duration
	_player.play(StringName(name), 0.0, duration / seconds)
	_player.advance(0.0)
	_player.speed_scale = 0.0 if _pause.button_pressed else 1.0
	_show_duration(seconds)
	_refresh_variation_info()


## Retargets a clip into the library the first time it is shown.
func _ensure_clip(name: String) -> void:
	if _library.has_animation(StringName(name)) or not _entries.has(name):
		return
	var entry: Dictionary = _entries[name]
	var clip := GvhmrPack.retarget(GvhmrPack.source_path(entry), _skeleton, _manifest["humanoid_map"], _with_experiment(GvhmrPack.options_of(entry)))
	clip.loop_mode = Animation.LOOP_LINEAR
	_library.add_animation(StringName(name), clip)


func _refresh_variation_info() -> void:
	if not _viewer or (_idle_preview == null and not _walk.active):
		return
	_variation_info.show()
	var state := "Paused" if _pause.button_pressed else "Live"
	if _walk.active:
		_variation_info.text = "Walk variation   ·   %s\n%s\n%s" % [
				state, _walk.readout(), _head_sway.readout()]
		return
	_variation_info.text = "Idle variation   ·   %s\n%s\n%s\n%s\n%s" % [
			state, _idle_preview.readout(_player), _head_sway.readout(), _arm_swing.readout(),
			_look.readout()]


func _show_duration(seconds: float) -> void:
	var clip := _clips[_index]
	_label.text = "%s   %.1f s   %s" % [clip, seconds, _entries[clip].get("rating", "?")]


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
			_step(1)
		elif event.is_action(&"ui_left"):
			_step(-1)


func _shoot(delta: float) -> void:
	_shot_time += delta
	var marks := [0.4, 1.0, 1.6]
	if _shot_taken < marks.size() and _shot_time >= marks[_shot_taken]:
		DirAccess.make_dir_recursive_absolute(_shot_dir)
		get_viewport().get_texture().get_image().save_png("%s/%s_%d_yaw%d.png" % [_shot_dir, _clips[_index], _shot_taken, roundi(rad_to_deg(_yaw))])
		_shot_taken += 1
	if _shot_time >= 2.0:
		var next := _shot_clips.find(_clips[_index]) + 1
		_shot_time = 0.0
		_shot_taken = 0
		if next >= _shot_clips.size():
			get_tree().quit()
		else:
			_select_clip(_shot_clips[next])


func _process(delta: float) -> void:
	if _viewer and _walk.active and not _pause.button_pressed:
		_walk.sample(delta)
		_head_sway.sample(delta, _walk_controls.values.head_sway)
	if _idle_preview != null and not _pause.button_pressed:
		_head_sway.sample(delta, _tuning.values.head_sway)
		_arm_swing.sample(delta, _tuning.values.arm_swing)
		_look.sample(delta, _tuning.values.glance)
		_tuning.glance_button.disabled = _look.playing
		var seconds := _idle_preview.update(_player)
		if seconds > 0.0:
			_show_duration(seconds)
	_refresh_variation_info()
	if _viewer and _procedural != null and _procedural.visible and _player.current_animation != "":
		_procedural.update_readout(_player.current_animation_position, _clips[_index] == _procedural.clip_name)
	if _viewer and _raw.visible:
		_raw.update_pose(0.0 if _pause.button_pressed else delta)
	if _viewer and _shot_dir != "" and not _shot_clips.is_empty():
		_shoot(delta)
	if not _viewer:
		_time += delta
		if _time >= _seconds:
			_next()
	var shown := _raw.skeleton if _viewer and _raw.visible else _skeleton
	if shown != null and shown.get_bone_count() > 0:
		var hips := shown.global_transform * shown.get_bone_global_pose(0).origin
		_focus = _focus.lerp(Vector3(hips.x, clampf(hips.y, 0.8, 2.5), hips.z), clampf(delta * 5.0, 0.0, 1.0))
	if _viewer:
		_camera.look_at_from_position(_focus + Vector3(sin(_yaw) * cos(_pitch), sin(_pitch), cos(_yaw) * cos(_pitch)) * _distance, _focus)
	else:
		_camera.look_at_from_position(_focus + Vector3(2.6, 0.5, 3.4), _focus)


var _experiment := {} # `collar_limit=15` on the command line: a retarget option to try

func _with_experiment(options: Dictionary) -> Dictionary:
	for key: String in _experiment:
		options[key] = _experiment[key]
	return options

extends PanelContainer
## Reel-only controls for the native procedural walk (AGENT_TASKS/110): the profile is fitted once to the retargeted HY_Walk_Masculine_v2, then
## ProceduralWalkNative.generate builds the looping walk from the profile alone. Cadence and step width regenerate it.

signal rebuilt

const REFERENCE := "HY_Walk_Masculine_v2"
const NAME := "Procedural_Walk_Masculine_v2"
const HANDS := "idle"
const UNSET := -99.0
const HandIk = preload("res://tests/manual/animation/hy_hand_ik.gd")
## The gaits the reel offers: the clip each is fitted to, the clip it makes, the hands, and the slider ranges (a jog is quicker and its feet pass closer).
const GAITS := [
	{"reference": REFERENCE, "name": NAME, "hands": HANDS, "title": "Procedural walk", "cadence": [60, 150], "width": [0.08, 0.40], "arms": 0.0, "tuck": 0.0, "traits": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0}, "width_shift": 0.0, "lean": 0.0, "cadence_scale": 1.0},
	{"kind": "crouch_idle", "reference": "Crouch_Idle_Tactical_H3", "name": "Procedural_Crouch_Idle", "hands": "relaxed", "title": "Procedural crouch idle", "cadence": [6, 24], "width": [0.20, 0.70], "arms": 0.0, "tuck": 0.0, "traits": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0}, "width_shift": 0.0, "lean": 0.0, "cadence_scale": 1.0}, ## (made from numbers alone: `reference` is only the pack clip it can be compared with)
	{"kind": "crouch_idle", "style": "low", "reference": "Crouch_Idle_Tactical_H3", "name": "Procedural_Crouch_Low", "hands": "relaxed", "title": "Procedural low squat", "cadence": [6, 24], "width": [0.20, 0.80], "arms": 0.0, "tuck": 0.0, "traits": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0}, "width_shift": 0.0, "lean": 0.0, "cadence_scale": 1.0},
	{"kind": "crouch_idle", "style": "rest", "reference": "Crouch_Idle_Tactical_H3", "name": "Procedural_Crouch_Rest", "hands": "idle", "title": "Procedural crouch, forearms on knees", "cadence": [6, 24], "width": [0.30, 0.90], "arms": 0.0, "tuck": 0.0, "traits": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0}, "width_shift": 0.0, "lean": 0.0, "cadence_scale": 1.0},
	{"kind": "crouch_idle", "style": "lunge", "reference": "Crouch_Idle_Tactical_H3", "name": "Procedural_Crouch_Lunge", "hands": "relaxed", "title": "Procedural low lunge, arms hanging", "cadence": [6, 24], "width": [0.20, 0.80], "arms": 0.0, "tuck": 0.0, "traits": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0}, "width_shift": 0.0, "lean": 0.0, "cadence_scale": 1.0},
	{"reference": "Run_Forward", "name": "Procedural_Jog", "hands": "jog", "title": "Procedural jog", "cadence": [110, 200], "width": [-0.30, 0.30], "arms": 14.0, "tuck": 16.0, "traits": {"hip_sway": 0.6, "torso_twist": 1.4, "arm_swing": 1.25, "bounce": 1.25, "knee_drive": 1.3, "stride": 1.1}, "width_shift": 0.06, "lean": 9.0, "cadence_scale": 1.05},
]

var kind := "gait" ## "gait" (fitted to a reference clip) or "crouch_idle" (made from numbers)
var reference := REFERENCE ## the clip the profile is fitted to
var clip_name := NAME ## the clip generated from it
var hands := HANDS
var title := "Procedural walk"
var cadence_range := [60, 150]
var width_range := [0.08, 0.40]
var arms := 0.0 ## degrees the arms turn outward off the torso
var traits := {} ## how much of the fitted swing to keep (1 = as fitted)
var width_shift := 0.0 ## metres added to the fitted step width (a gait's own stance)
var tuck := 0.0 ## degrees the forearms turn in toward the centre line
var _tuck_slider: HSlider
var _tuck_label: Label
var lean := 0.0 ## degrees the torso pitches forward
var cadence_scale := 1.0 ## the gait's own cadence against the fitted one
var _lean_slider: HSlider
var _lean_label: Label
var _gait: Dictionary
var _trait_sliders := {}
var loader: Callable ## makes the reel retarget a clip into the library
var profile: Dictionary
var failure := ""
var comparing := false
var procedural := false
var cadence := 0.0 ## steps/min, 0 = the profile's
var step_width := UNSET ## metres between the ankles, UNSET = the profile's

var _skeleton: Skeleton3D
var _map: Dictionary
var _player: AnimationPlayer
var _library: AnimationLibrary
var _compare: CheckBox
var _switch: CheckBox
var _cadence: HSlider
var _width: HSlider
var _arms: HSlider
var _arms_label: Label
var _cadence_label: Label
var _width_label: Label
var _readout: Label


func setup(skeleton: Skeleton3D, map: Dictionary, player: AnimationPlayer, library: AnimationLibrary, style: StyleBoxFlat, gait: Dictionary = GAITS[0], load_clip: Callable = Callable()) -> void:
	loader = load_clip
	reference = gait.reference
	clip_name = gait.name
	hands = gait.hands
	title = gait.title
	cadence_range = gait.cadence
	width_range = gait.width
	arms = gait.arms
	traits = (gait.traits as Dictionary).duplicate()
	width_shift = gait.width_shift
	lean = gait.lean
	tuck = gait.tuck
	cadence_scale = gait.cadence_scale
	_gait = gait
	kind = String(gait.get("kind", "gait"))
	if kind == "crouch_idle" and String(gait.get("style", "")) == "rest":
		var hand_ik := HandIk.new() # (Godot's TwoBoneIK3D: the hands rest on the thighs, a lab helper)
		hand_ik.name = "HandIk"
		add_child(hand_ik)
		hand_ik.setup(skeleton, map, player, String(gait.name))
	_skeleton = skeleton
	_map = map
	_player = player
	_library = library
	position = Vector2(20, 400)
	custom_minimum_size.x = 404
	add_theme_stylebox_override("panel", style)
	var rows := VBoxContainer.new()
	rows.add_theme_constant_override("separation", 6)
	add_child(rows)
	var header := HBoxContainer.new()
	rows.add_child(header)
	var title := Label.new()
	title.text = self.title
	title.add_theme_color_override("font_color", Color("9ce4db"))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	header.add_child(title)
	var reset := Button.new()
	reset.text = "Reset"
	reset.pressed.connect(_reset)
	header.add_child(reset)
	_compare = CheckBox.new()
	_compare.text = "Compare mode (walk variation off)"
	_compare.toggled.connect(func(on: bool) -> void: comparing = on; rebuilt.emit())
	rows.add_child(_compare)
	_switch = CheckBox.new()
	_switch.text = "Show the procedural walk"
	_switch.toggled.connect(func(on: bool) -> void: procedural = on; rebuilt.emit())
	rows.add_child(_switch)
	_cadence = _slider(rows, "Cadence", cadence_range[0], cadence_range[1], 1)
	_cadence_label = _cadence.get_parent().get_child(2)
	_cadence.value_changed.connect(_edit_cadence)
	_width = _slider(rows, "Step width", width_range[0], width_range[1], 0.005)
	_width_label = _width.get_parent().get_child(2)
	_width.value_changed.connect(_edit_width)
	_arms = _slider(rows, "Arm clearance", 0.0, 30.0, 0.5)
	_arms_label = _arms.get_parent().get_child(2)
	_arms.set_value_no_signal(arms)
	_arms.value_changed.connect(_edit_arms)
	_tuck_slider = _slider(rows, "Forearm tuck", 0.0, 40.0, 0.5)
	_tuck_label = _tuck_slider.get_parent().get_child(2)
	_tuck_slider.set_value_no_signal(tuck)
	_tuck_slider.value_changed.connect(_edit_tuck)
	_lean_slider = _slider(rows, "Forward lean", 0.0, 25.0, 0.5)
	_lean_label = _lean_slider.get_parent().get_child(2)
	_lean_slider.set_value_no_signal(lean)
	_lean_slider.value_changed.connect(_edit_lean)
	for key: String in traits:
		var slider := _slider(rows, String(key).capitalize().replace("_", " "), 0.0, 2.0, 0.05)
		slider.set_value_no_signal(traits[key])
		(slider.get_parent().get_child(2) as Label).text = "x%.2f" % traits[key]
		slider.value_changed.connect(_edit_trait.bind(key, slider))
		_trait_sliders[key] = slider
	_readout = Label.new()
	_readout.add_theme_font_size_override("font_size", 14)
	rows.add_child(_readout)


func _slider(rows: Node, caption: String, low: float, high: float, step: float) -> HSlider:
	var row := HBoxContainer.new()
	rows.add_child(row)
	var label := Label.new()
	label.text = caption
	label.custom_minimum_size.x = 100
	row.add_child(label)
	var slider := HSlider.new()
	slider.min_value = low
	slider.max_value = high
	slider.step = step
	slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	slider.scrollable = false
	row.add_child(slider)
	var value := Label.new()
	value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	value.custom_minimum_size.x = 80
	row.add_child(value)
	return slider


## Fits the profile to the retargeted reference the first time (and says so on screen when the native class is missing).
func prepare() -> bool:
	if not profile.is_empty() or failure != "":
		return failure == ""
	if not ClassDB.class_exists(&"ProceduralWalkNative"):
		failure = "ProceduralWalkNative is not built (scripts/build_native.sh)"
		return false
	if not _library.has_animation(StringName(reference)) and loader.is_valid():
		loader.call(reference) # (a clip the reel has not retargeted yet)
	var source := _library.get_animation(StringName(reference))
	if source == null:
		failure = reference + " is not in the library"
		return false
	if kind == "crouch_idle":
		profile = ProceduralWalkNative.crouch_profile(_skeleton, _map, {"style": String(_gait.get("style", "tactical"))})
	else:
		profile = ProceduralWalkNative.extract(source, _skeleton, _map, {})
	cadence = 0.0
	step_width = UNSET
	if not profile.get("ok", false):
		failure = "profile failed: " + str(profile.get("messages", []))
		profile = {}
		return false
	_cadence.set_value_no_signal(float(profile.cadence) * cadence_scale)
	_width.set_value_no_signal(float(profile.step_width) + width_shift)
	_labels()
	return true


func generated(params: Dictionary = {}) -> Animation:
	var all := {"skeleton_path": str(_player.get_node(_player.root_node).get_path_to(_skeleton)), "cadence": cadence if cadence > 0.0 else float(profile.cadence) * cadence_scale, "arm_clearance": arms, "forward_lean": lean, "forearm_tuck": tuck}
	all.merge(traits)
	if step_width == UNSET and width_shift != 0.0:
		all["step_width"] = float(profile.step_width) + width_shift
	if step_width > UNSET:
		all["step_width"] = step_width
	all.merge(params, true)
	var clip := ProceduralWalkNative.generate(profile, _skeleton, _map, all)
	if clip != null:
		HandPresets.apply(clip, _skeleton, _map, hands)
		clip.loop_mode = Animation.LOOP_LINEAR
	return clip


## Puts a fresh procedural clip into the library (the player stops first: a library changed under a playing player can crash the engine).
func rebuild() -> bool:
	if not prepare():
		return false
	var clip := generated()
	if clip == null:
		failure = "generate returned no animation"
		return false
	_player.stop()
	if _library.has_animation(StringName(clip_name)):
		_library.remove_animation(StringName(clip_name))
	_library.add_animation(StringName(clip_name), clip)
	return true


func period() -> float:
	return 120.0 / cadence if cadence > 1.0 else float(profile.get("period", 1.3)) / cadence_scale


## The stride phase (0 = left heel strike) of a time in the source clip or in the procedural one.
func phase_of(time: float, in_procedural: bool) -> float:
	if in_procedural:
		return fposmod(time / _length(true), 1.0)
	return fposmod((time - float(profile.get("reference_start", 0.0))) / float(profile.get("period", 1.3)), 1.0)


## The length of the clip that is in the library now (a slider edit changes `period()` before the clip is rebuilt).
func _length(in_procedural: bool) -> float:
	var shown := StringName(clip_name if in_procedural else reference)
	return _library.get_animation(shown).length if _library.has_animation(shown) else period()


func time_of(phase: float, in_procedural: bool) -> float:
	if in_procedural:
		return phase * period()
	return fposmod(float(profile.get("reference_start", 0.0)) + phase * float(profile.get("period", 1.3)), _length(false))


func _edit_cadence(value: float) -> void:
	if not procedural:
		return # (the sliders act on the procedural walk)
	cadence = value
	_labels()
	rebuilt.emit()


func _edit_width(value: float) -> void:
	if not procedural:
		return
	step_width = value
	_labels()
	rebuilt.emit()


func _edit_arms(value: float) -> void:
	arms = value
	_labels()
	if procedural:
		rebuilt.emit()


func _edit_trait(value: float, key: String, slider: HSlider) -> void:
	traits[key] = value
	(slider.get_parent().get_child(2) as Label).text = "x%.2f" % value
	if procedural:
		rebuilt.emit()


func _edit_tuck(value: float) -> void:
	tuck = value
	_labels()
	if procedural:
		rebuilt.emit()


func _edit_lean(value: float) -> void:
	lean = value
	_labels()
	if procedural:
		rebuilt.emit()


func _reset() -> void:
	lean = _gait.lean
	tuck = _gait.tuck
	_tuck_slider.set_value_no_signal(tuck)
	_lean_slider.set_value_no_signal(lean)
	traits = (_gait.traits as Dictionary).duplicate()
	for key: String in traits:
		(_trait_sliders[key] as HSlider).set_value_no_signal(traits[key])
		((_trait_sliders[key] as HSlider).get_parent().get_child(2) as Label).text = "x%.2f" % traits[key]
	arms = _gait.arms
	_arms.set_value_no_signal(arms)
	cadence = 0.0
	step_width = UNSET
	if not profile.is_empty():
		_cadence.set_value_no_signal(float(profile.cadence) * cadence_scale)
		_width.set_value_no_signal(float(profile.step_width) + width_shift)
	_labels()
	rebuilt.emit()


func _labels() -> void:
	_cadence_label.text = "%.0f /min" % _cadence.value
	_width_label.text = "%.0f mm" % (_width.value * 1000.0)
	_arms_label.text = "%.1f deg" % _arms.value
	_tuck_label.text = "%.1f deg" % _tuck_slider.value
	_lean_label.text = "%.1f deg" % _lean_slider.value


func sync_switches(is_procedural: bool, is_comparing: bool) -> void:
	_switch.set_pressed_no_signal(is_procedural)
	_compare.set_pressed_no_signal(is_comparing)


## What the reel shows under the sliders: source, cadence, step width, the contact phases and the current stride phase.
func update_readout(time: float, in_procedural: bool) -> void:
	if profile.is_empty():
		_readout.text = failure
		return
	var contacts: Dictionary = profile.contacts
	var phase := phase_of(time, in_procedural)
	var left := _planted(phase, contacts.left_heel_strike, contacts.left_toe_off)
	var right := _planted(phase, contacts.right_heel_strike, contacts.right_toe_off)
	_readout.text = "Source: %s\nCadence %.1f /min   Step width %.0f mm\nPhase %.2f   Left %s   Right %s\nL strike %.2f off %.2f   R strike %.2f off %.2f" % [
			"procedural (fitted to %s)" % reference if in_procedural else reference + " (reference)",
			120.0 / period() if in_procedural else float(profile.cadence),
			(step_width if step_width > UNSET else float(profile.step_width) + width_shift) * 1000.0 if in_procedural else float(profile.step_width) * 1000.0,
			phase, "planted" if left else "swing", "planted" if right else "swing",
			contacts.left_heel_strike, contacts.left_toe_off, contacts.right_heel_strike, contacts.right_toe_off]


func _planted(phase: float, strike: float, lift: float) -> bool:
	return fposmod(phase - strike, 1.0) < fposmod(lift - strike, 1.0)

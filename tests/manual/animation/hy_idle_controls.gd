extends PanelContainer
## The reel builds separate panels so each group keeps its own session settings.

signal edited(key: String)
signal glance_requested

# Label, minimum, maximum, step, default, display format.
const CONTROLS := {
	"normal": ["Breath length", 2.5, 6.0, 0.1, 4.1, "%.1f s"],
	"spread": ["Timing variation", 0.0, 1.5, 0.1, 0.5, "±%.1f s"],
	"deep": ["Deep breath", 3.5, 8.0, 0.1, 5.6, "%.1f s"],
	"depth": ["Deep chest lift", 1.0, 3.5, 0.1, 2.2, "%.1f×"],
	"deep_gap": ["Deep interval", 2, 12, 1, 4, "%d–%d"],
	"turn": ["Head turn", 0, 20, 0.5, 5.0, "%.1f°"],
	"turn_gap": ["Turn interval", 2, 12, 1, 4, "%d–%d"],
	"head_sway": ["Head sway", 0, 5, 0.1, 2.0, "%.1f°"],
	"arm_swing": ["Arm swing", 0, 2, 0.1, 1.0, "%.1f°"],
	"sway": ["Body sway", 0, 2.5, 0.1, 1.1, "%.1f°"],
	"chance": ["Sway chance", 0, 100, 5, 60, "%d%%"],
	"glance": ["Gesture blend", 0, 100, 5, 80, "%d%%"],
}

var _controls: Dictionary
var values := {}
var _sliders := {}
var _labels := {}
var glance_button := Button.new()


func build(style: StyleBoxFlat, walk_controls: Dictionary = {}) -> void:
	var walking := not walk_controls.is_empty()
	_controls = walk_controls if walking else CONTROLS
	position = Vector2(20, 144)
	custom_minimum_size.x = 404
	add_theme_stylebox_override("panel", style)
	var rows := VBoxContainer.new()
	rows.add_theme_constant_override("separation", 6)
	add_child(rows)
	var header := HBoxContainer.new()
	rows.add_child(header)
	var title := Label.new()
	title.text = "Walk tuning" if walking else "Idle tuning"
	title.add_theme_color_override("font_color", Color("9ce4db"))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	header.add_child(title)
	glance_button.text = "Glance now" if walking else "Look over shoulder"
	glance_button.pressed.connect(func() -> void: glance_requested.emit())
	header.add_child(glance_button)
	var reset := Button.new()
	reset.text = "Reset"
	reset.pressed.connect(_reset)
	header.add_child(reset)
	for key: String in _controls:
		var spec: Array = _controls[key]
		var row := HBoxContainer.new()
		rows.add_child(row)
		var caption := Label.new()
		caption.text = spec[0]
		caption.custom_minimum_size.x = 142
		row.add_child(caption)
		var slider := HSlider.new()
		slider.min_value = spec[1]
		slider.max_value = spec[2]
		slider.step = spec[3]
		slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		slider.scrollable = false
		slider.value_changed.connect(_change.bind(key))
		row.add_child(slider)
		_sliders[key] = slider
		var label := Label.new()
		label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		label.custom_minimum_size.x = 68
		row.add_child(label)
		_labels[key] = label
	var note := Label.new()
	note.text = ("Angles add to the recorded walk." if walking else
			"Intervals count breaths. Sway uses free cycles.")
	note.add_theme_font_size_override("font_size", 14)
	rows.add_child(note)
	_reset()


func _change(value: float, key: String, notify: bool = true) -> void:
	values[key] = value
	var fmt: String = _controls[key][5]
	if key.ends_with("_gap"):
		_labels[key].text = fmt % [value, value + (3 if key == "deep_gap" else 4)]
	else:
		_labels[key].text = fmt % value
	if notify:
		edited.emit(key)


func _reset() -> void:
	for key: String in _controls:
		var value: float = _controls[key][4]
		_sliders[key].set_value_no_signal(value)
		_change(value, key, false)
	edited.emit("reset")

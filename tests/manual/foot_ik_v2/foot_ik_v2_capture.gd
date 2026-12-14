extends Node
## A picture of the foot IK lab some seconds in (run as a scene, so it renders), with actions pressed first:
## godot --path . --rendering-driver vulkan --windowed res://tests/manual/foot_ik_v2/foot_ik_v2_capture.tscn -- --out=PNG [--after=SECONDS] [--tap=flashlight] [--hold=move_forward,sprint] [--act_at=SECONDS] [--pitch=DEG] [--frames=N]
## --tap: pressed and released once at --act_at; --hold: held from --act_at on; the pictures (--frames of them, 0.25 s apart) are taken from --after on. --pitch: the third-person camera's pitch.

var _out := "lab.png"
var _after := 30.0
var _act_at := 25.0
var _tap: PackedStringArray = []
var _hold: PackedStringArray = []
var _frames := 1
var _taken := 0
var _next_shot := 0.0
var _start := 0
var _tapped := false


func _ready() -> void:
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			_out = arg.trim_prefix("--out=")
		elif arg.begins_with("--after="):
			_after = float(arg.trim_prefix("--after="))
		elif arg.begins_with("--act_at="):
			_act_at = float(arg.trim_prefix("--act_at="))
		elif arg.begins_with("--tap="):
			_tap = arg.trim_prefix("--tap=").split(",")
		elif arg.begins_with("--hold="):
			_hold = arg.trim_prefix("--hold=").split(",")
		elif arg.begins_with("--frames="):
			_frames = int(arg.trim_prefix("--frames="))
		elif arg.begins_with("--pitch="):
			OS.set_environment("PLAYER_PITCH", arg.trim_prefix("--pitch="))
	_start = Time.get_ticks_msec()
	_next_shot = _after
	add_child((load("res://tests/manual/playground/general_playground.tscn") as PackedScene).instantiate())


func _process(_delta: float) -> void:
	var seconds := float(Time.get_ticks_msec() - _start) / 1000.0
	if seconds >= _act_at and not _tapped:
		_tapped = true
		for action: String in _tap:
			Input.action_press(action)
			Input.action_release(action)
			var event := InputEventAction.new()
			event.action = action
			event.pressed = true
			Input.parse_input_event(event)
		for action: String in _hold:
			Input.action_press(action)
	if seconds >= _next_shot:
		var path := _out if _frames == 1 else _out.replace(".png", "_%d.png" % _taken)
		get_viewport().get_texture().get_image().save_png(path)
		print("LAB_SHOT saved ", path)
		_taken += 1
		_next_shot += 0.25
		if _taken >= _frames:
			get_tree().quit(0)

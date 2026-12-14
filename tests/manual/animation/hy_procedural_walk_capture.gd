extends Node
## godot --path . --screen 1 --windowed res://tests/manual/animation/hy_procedural_walk_capture.tscn -- dir=OUT [cycles=2] [per=6] [dist=2.7] [gait=0 walk, 1 jog]
## AGENT_TASKS/110: contact sheets of the reference walk and the procedural walks, synchronized by stride phase, from the front, the back and the side.
## One png per view and cycle: rows are the source, the procedural clip (the gait's traits), and the same with neutral traits.

const Reel = preload("res://tests/manual/animation/hy_clip_viewer.gd")
const WalkPanel = preload("res://tests/manual/animation/hy_procedural_walk.gd")
const VIEWS := {"front": 0.0, "back": PI, "side": PI * 0.5}
const CROP := Vector2i(300, 440)

var _reel: Reel
var _out := ""
var _cycles := 2
var _per := 6
var _gait := 0


func _ready() -> void:
	var options := {}
	for arg in OS.get_cmdline_user_args():
		if "=" in arg:
			options[arg.get_slice("=", 0)] = arg.get_slice("=", 1)
	_out = String(options.get("dir", "user://procedural_walk"))
	_cycles = int(options.get("cycles", "2"))
	_per = int(options.get("per", "6"))
	_gait = int(options.get("gait", "0"))
	DirAccess.make_dir_recursive_absolute(_out)
	_reel = Reel.new()
	add_child(_reel)
	_reel._variation.button_pressed = false
	_reel._select_clip(WalkPanel.GAITS[_gait].reference)
	_reel._pause.button_pressed = true
	_reel._distance = float(options.get("dist", "2.7"))
	_reel._pitch = 0.1
	_capture.call_deferred()


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame


func _capture() -> void:
	await _frames(5)
	var panel: WalkPanel = _reel._gaits[_gait]
	if not panel.prepare():
		push_error("no procedural walk: " + panel.failure)
		get_tree().quit(1)
		return
	var player: AnimationPlayer = _reel._player
	var rows := [
		{"name": "source", "params": {}},
		{"name": "procedural", "params": {}},
		{"name": "neutral", "params": {"hip_sway": 1.0, "torso_twist": 1.0, "arm_swing": 1.0, "bounce": 1.0, "knee_drive": 1.0, "stride": 1.0, "forward_lean": 0.0, "cadence": float(panel.profile.cadence), "step_width": float(panel.profile.step_width)}},
	]
	for row: Dictionary in rows:
		var library: AnimationLibrary = _reel._library
		if row.name != "source":
			var clip := panel.generated(row.params)
			player.stop()
			if library.has_animation(StringName(row.name)):
				library.remove_animation(StringName(row.name))
			library.add_animation(StringName(row.name), clip)
	for view: String in VIEWS:
		_reel._yaw = VIEWS[view]
		var sheets: Array[Image] = []
		for cycle in _cycles:
			var sheet := Image.create(CROP.x * _per, CROP.y * rows.size(), false, Image.FORMAT_RGBA8)
			for r in rows.size():
				var anim_name := StringName(panel.reference if rows[r].name == "source" else rows[r].name)
				var anim: Animation = player.get_animation(anim_name)
				for c in _per:
					var phase := (float(cycle) + float(c) / _per) / 1.0
					var time := panel.time_of(fposmod(phase, 1.0), rows[r].name != "source")
					if rows[r].name == "neutral":
						time = fposmod(phase, 1.0) * anim.length
					player.play(anim_name)
					player.seek(time, true)
					player.speed_scale = 0.0
					_reel._skeleton.advance(0.0)
					await _frames(3)
					var shot := get_viewport().get_texture().get_image()
					shot.convert(Image.FORMAT_RGBA8)
					var origin := Vector2i(shot.get_width() / 2 - CROP.x / 2, shot.get_height() / 2 - CROP.y / 2 + 20)
					sheet.blit_rect(shot, Rect2i(origin, CROP), Vector2i(c * CROP.x, r * CROP.y))
			sheet.save_png("%s/%s_cycle%d.png" % [_out, view, cycle + 1])
			sheets.append(sheet)
	print("PROCEDURAL_CAPTURE done ", _out)
	get_tree().quit()

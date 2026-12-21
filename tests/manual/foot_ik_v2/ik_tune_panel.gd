extends CanvasLayer
## The foot-IK tuning lab: sliders for the native IK knobs (FootIKV2CoreNative.set_tunable), pause, step one tick forward, scrub to any tick.
## Run: godot --path . res://tests/manual/foot_ik_v2/foot_ik_v2_session.tscn -- --from=4 --to=4 --cam-feet-flip --ik-tune
## A slider takes effect at once (the next tick). Going BACK is a deterministic replay: the scene restarts and runs fast to the tick asked for, with the knobs as they are
## NOW, so "change a value, go back 40 ticks, watch the step again" works. The knob values survive the restart (static), the stairs walk is scripted and repeatable.

const TOP_EDGE_Z := -2.3 ## the stairs' top edge is at z -2.1: the run ends when the character has walked off it (it would fall to the floor and keep going)
const SETTLE_FRAMES := 60 ## after a seek arrives, the cloth alone keeps stepping this many frames with the body frozen: seeking at a low frame rate leaves it a few ticks behind the body (legs poking out of the trousers)
const MIN_TICK := 45 ## (before ~42 the character is still dropping and the cloth unsettled: those ticks are not shown)
const FAST_SCALE := 1.0
const SEEK_BOOST := 1 ## (1 = off: a faster seek gave the cloth big steps and detached it)  while seeking: this many physics ticks per frame, each still 1/60 s (physics_ticks_per_second x6 with time_scale x6), the last SEEK_TAIL ticks at normal speed so that the cloth of the clothes settles with small steps
const SEEK_TAIL := 40 # (the cloth of the clothes steps with the frame delta: at 8x its big steps ballooned the trousers off the legs)

## [name, label, default, min, max, step]. Defaults are the values the native code uses when nothing is set.
const KNOBS := [
	["TOE_TIP_FWD", "toe tip forward past the toe bone (m)", 0.085, 0.0, 0.12, 0.005],
	["TOE_CAP_DROP", "toe cap underside below the tip point (m)", 0.0, -0.02, 0.03, 0.001],
	["LOOK_MARGIN", "look-ahead clearance margin (m)", 0.05, 0.0, 0.10, 0.005],
	["LOOK_ALLOW", "look-ahead slope allowance (m/m)", 0.3, 0.0, 1.0, 0.05],
	["LZ_MF", "landing zone front margin (m)", 0.05, 0.0, 0.12, 0.005],
	["LZ_RAMP", "landing zone ramp (m)", 0.25, 0.0, 0.6, 0.01],
	["ZONE_RATE", "landing zone max shift per tick (m)", 0.035, 0.005, 0.1, 0.005],
	["SUPPORT_WALK_RATE", "support shift max per tick (m)", 0.03, 0.005, 0.1, 0.005],
	["LAND_ZONE", "landing zone ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0],
	["LOOK_LIFT", "look-ahead lift ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0],
	["TOE_PIVOT", "toe pivot ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0],
]

static var orbit_yaw := 0.0 ## the feet camera's orbit, read by the lab (static: it survives the scrub restarts)
static var orbit_pitch := -0.05 ## default: the camera starts low, about 10 cm over the floor, looking slightly up at the feet (lower it sinks into the stairs it climbs)
static var _root_cover: CanvasLayer ## lives under the root window, so it survives the scene reload: the picture stays hidden from the click until the tick is reached and the cloth settled
static var _root_cover_label: Label
static var _root_cover_picture: TextureRect
static var rec: Dictionary = {} ## tick -> what the scene looked like at the end of that tick (see _snapshot); cleared when a knob changes, kept across the scene reloads of a seek
const REC_PAD := 30 ## a seek runs fast up to this many ticks short of its target, then one tick per frame to the target so that the last ticks are recorded
static var _after_seek := "" ## "play" / "step": what the user pressed while the view showed a recording that a knob change made stale, run once the scene is back at that tick
static var replaying := false ## the view shows a recording (read by the lab: its published-pose lookup must use the skeleton then)
static var follow := 0 ## camera target: 0 = both feet (the body), 1 = left foot, 2 = right foot
static var orbit_zoom := 1.9 ## default: far enough to see both shoes and the steps
const PANEL_RECT := Rect2(0.0, 225.0, 700.0, 385.0) ## the panel's area: drags there are for the sliders, not the camera
static var slow := 24.0 ## playing speed: 1/slow of real time (24 = the recordings' 24x slow motion; 1 = real time)
static var values: Dictionary = {} ## knob name -> value, kept across the scene restarts of a scrub
static var target_tick := -1 ## set by a scrub: the restarted scene runs fast to this tick and pauses
static var paused_at_end := true
static var goto_started_ms := 0
static var is_paused := false ## the tree is paused (between the game ticks of the slow motion too)

var _tick := 0
var _steps_left := 0
var _fast := false
var _readout: Label
var _slider: HSlider
var _sliders: Dictionary = {}
var _value_labels: Dictionary = {}
static var _total_ticks := 302 ## the slider's range: grows with the run, and is the run's real length once the walk has ended
var _dragging := false
var _pause_at := -1
var _settle := 0
var _view_tick := -1 ## >= 0: the view shows the recording of that tick (the live scene is paused at _tick, clothes hidden); -1: the view is the live scene
var _live_frame: Dictionary
var _hidden_nodes: Array = []
var _modifiers_off: Array = []
var _record_run := false ## the last ticks of a seek (and "Record to end"): one tick per frame, no throttle, every tick recorded
var _last_rec := -1
var _seekshot := -1
var _paused_frames_st := 0
var _step_presses := 0
var _cover: ColorRect
var _cover_label: Label
var _playing := false ## the user's Play: slow motion steps one game tick every slow/60 s (the engine's own time scale would shrink each tick instead, and the lab would no longer be tick-exact)
var _accum := 0.0
var _play_start_ms := 0
var _play_last_s := -1
var _frozen: Array[Node] = []
var _paused_frames := 0
var _selftest_started := false
static var _selftest_back := false


func _ready() -> void:
	layer = 101
	is_paused = false
	process_mode = Node.PROCESS_MODE_ALWAYS
	for knob: Array in KNOBS:
		if values.has(knob[0]):
			FootIKV2CoreNative.set_tunable(knob[0], values[knob[0]])
	_build()
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	get_viewport().disable_3d = false
	if target_tick > 0:
		_fast_mode(true)
		_set_paused(false)
	elif "--ik-tune-run" in OS.get_cmdline_user_args(): # (headless check: run to the end of the walk)
		pass
	elif paused_at_end:
		_pause_at = 60 # (not earlier: the character is still dropping onto the floor and the cloth of the clothes settling until about tick 42)


func _build() -> void:
	for arg: String in OS.get_cmdline_user_args(): # (test hook: --ik-tune-follow=1|2 starts on a foot)
		if arg.begins_with("--ik-tune-follow="):
			follow = int(arg.get_slice("=", 1))
	_cover = ColorRect.new() # (hides the picture while the lab replays to the tick asked for, so that it does not look like it is playing by itself)
	_cover.color = Color(0.05, 0.06, 0.08, 1.0)
	_cover.set_anchors_preset(Control.PRESET_FULL_RECT)
	_cover.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_cover.visible = false
	add_child(_cover)
	_cover_label = Label.new()
	_cover_label.position = Vector2(700.0, 450.0)
	_cover_label.add_theme_font_size_override("font_size", 28)
	_cover.add_child(_cover_label)
	var panel := PanelContainer.new()
	panel.position = Vector2(8.0, 230.0) # (under the lab's overlay text)
	panel.modulate = Color(1, 1, 1, 0.93)
	add_child(panel)
	var box := VBoxContainer.new()
	box.custom_minimum_size = Vector2(430.0, 0.0)
	panel.add_child(box)
	_readout = Label.new()
	box.add_child(_readout)
	_slider = HSlider.new()
	_slider.min_value = MIN_TICK
	_slider.max_value = _total_ticks
	_slider.step = 1
	_slider.drag_started.connect(func() -> void: _dragging = true)
	_slider.drag_ended.connect(func(changed: bool) -> void:
		_dragging = false
		if changed:
			_navigate(int(_slider.value)))
	box.add_child(_slider)
	var row := HBoxContainer.new()
	box.add_child(row)
	for entry: Array in [["Pause / Play", _on_toggle], ["Tick -1", _on_back], ["Tick +1", _on_forward], ["Restart", _on_restart], ["Reset knobs", _on_reset], ["", _on_follow], ["Record to end", _on_record]]:
		var button := Button.new()
		button.text = entry[0]
		if entry[1] == _on_follow:
			_follow_button = button
			_refresh_follow_text()
		button.pressed.connect(entry[1])
		button.focus_mode = Control.FOCUS_NONE
		row.add_child(button)
	var speed_line := HBoxContainer.new()
	var speed_label := Label.new()
	speed_label.text = "slow motion: 1/x of real time (24 = the videos)"
	speed_label.custom_minimum_size = Vector2(250.0, 0.0)
	speed_label.add_theme_font_size_override("font_size", 12)
	speed_line.add_child(speed_label)
	var speed_slider := HSlider.new()
	speed_slider.min_value = 1.0
	speed_slider.max_value = 48.0
	speed_slider.step = 1.0
	speed_slider.value = slow
	speed_slider.custom_minimum_size = Vector2(120.0, 0.0)
	speed_slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	speed_slider.focus_mode = Control.FOCUS_NONE
	var speed_value := Label.new()
	speed_value.custom_minimum_size = Vector2(50.0, 0.0)
	speed_value.add_theme_font_size_override("font_size", 12)
	speed_value.text = "1/%d" % int(slow)
	speed_slider.value_changed.connect(func(v: float) -> void:
		slow = v
		speed_value.text = "1/%d" % int(v)
		if _playing and is_paused and slow <= 1.0:
			_set_paused(false)
		elif _playing and not is_paused and slow > 1.0 and not _fast:
			_steps_left = 1)
	speed_line.add_child(speed_slider)
	speed_line.add_child(speed_value)
	box.add_child(speed_line)
	for knob: Array in KNOBS:
		var line := HBoxContainer.new()
		var label := Label.new()
		label.text = knob[1]
		label.custom_minimum_size = Vector2(250.0, 0.0)
		label.add_theme_font_size_override("font_size", 12)
		line.add_child(label)
		var slider := HSlider.new()
		slider.min_value = knob[3]
		slider.max_value = knob[4]
		slider.step = knob[5]
		slider.value = values.get(knob[0], knob[2])
		slider.custom_minimum_size = Vector2(120.0, 0.0)
		slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		slider.focus_mode = Control.FOCUS_NONE
		slider.value_changed.connect(_on_knob.bind(knob[0]))
		line.add_child(slider)
		var value_label := Label.new()
		value_label.custom_minimum_size = Vector2(50.0, 0.0)
		value_label.add_theme_font_size_override("font_size", 12)
		value_label.text = "%.3f" % slider.value
		line.add_child(value_label)
		box.add_child(line)
		_sliders[knob[0]] = slider
		_value_labels[knob[0]] = value_label


func _on_knob(value: float, name: String) -> void:
	values[name] = value
	rec.clear() # (another value, another walk: the recorded ticks no longer show what the lab would do)
	FootIKV2CoreNative.set_tunable(name, value)
	(_value_labels[name] as Label).text = "%.3f" % value


var _follow_button: Button


func _refresh_follow_text() -> void:
	_follow_button.text = "Camera: " + ["both feet", "LEFT foot", "RIGHT foot"][follow]


func _on_follow() -> void:
	follow = (follow + 1) % 3
	_refresh_follow_text()


func _on_reset() -> void:
	values.clear()
	rec.clear()
	FootIKV2CoreNative.clear_tunables()
	for knob: Array in KNOBS:
		(_sliders[knob[0]] as HSlider).set_value_no_signal(knob[2])
		(_value_labels[knob[0]] as Label).text = "%.3f" % knob[2]


func _set_paused(value: bool) -> void:
	is_paused = value
	_apply_seek_speed()
	get_tree().paused = value
	if value: # (the animation player of the character is PROCESS_MODE_ALWAYS, for the debug menu's preview: left alone it kept playing while the cloth of the clothes froze)
		_freeze_always_nodes(get_parent())
	else:
		for node: Node in _frozen:
			if is_instance_valid(node):
				node.process_mode = Node.PROCESS_MODE_ALWAYS
		_frozen.clear()


func _cloth_always(on: bool) -> void:
	for n: Node in get_tree().root.find_children("*", "GPUClothSolver", true, false):
		n.process_mode = Node.PROCESS_MODE_ALWAYS if on else Node.PROCESS_MODE_PAUSABLE


func _apply_seek_speed() -> void:
	var boost := SEEK_BOOST if (_fast and not is_paused and _tick < target_tick - SEEK_TAIL) else 1
	if Engine.physics_ticks_per_second != 60 * boost:
		Engine.physics_ticks_per_second = 60 * boost
	Engine.time_scale = float(boost)


func _freeze_always_nodes(node: Node) -> void:
	if node != self and node.process_mode == Node.PROCESS_MODE_ALWAYS:
		node.process_mode = Node.PROCESS_MODE_PAUSABLE
		_frozen.append(node)
	for child: Node in node.get_children():
		_freeze_always_nodes(child)


func _view() -> int:
	return _view_tick if _view_tick >= 0 else _tick


func _stale() -> bool: ## the view shows a recording that a knob change has since deleted
	return _view_tick >= 0 and not rec.has(_view_tick)


func _on_toggle() -> void:
	if _playing:
		_playing = false
		_steps_left = 0
		_set_paused(true)
	elif _stale():
		_after_seek = "play"
		_goto(_view_tick)
	else:
		_playing = true
		_accum = slow / 60.0 # (the first tick at once)
		if slow <= 1.0 and _view_tick < 0:
			_set_paused(false)


func _on_forward() -> void:
	if _stale():
		_after_seek = "step"
		_goto(_view_tick)
	elif _view_tick >= 0:
		_navigate(_view_tick + 1)
	else:
		_steps_left = 1
		_set_paused(false)


func _on_back() -> void:
	_navigate(maxi(_view() - 1, MIN_TICK))


func _on_restart() -> void:
	_navigate(MIN_TICK)


func _on_record() -> void: ## run the live scene on to the end of the walk, one tick per frame, recording every tick
	if _view_tick >= 0:
		_exit_replay()
	_show_root_cover("recording ...")
	_playing = false
	target_tick = _total_ticks
	_record_run = true
	_fast_mode(true)


## Show tick `tick`: a recorded one at once, any other by re-running the walk (the scene reloads, see _goto).
func _navigate(tick: int) -> void:
	tick = maxi(tick, MIN_TICK)
	if tick == _view():
		return
	if tick <= _tick and (tick == _tick or rec.has(tick)):
		_show_view(tick)
	else:
		_goto(tick)


func _show_view(tick: int) -> void:
	if tick >= _tick:
		if _view_tick >= 0:
			_exit_replay()
		return
	if _view_tick < 0:
		_enter_replay()
	_view_tick = tick
	_apply(rec[tick])


func _enter_replay() -> void:
	var lab := get_parent()
	_live_frame = _snapshot()
	_hidden_nodes.clear()
	for solver: Node in get_tree().root.find_children("*", "GPUClothSolver", true, false): # (the clothes cannot be rewound: hidden while a recording is shown)
		var garment := solver.get_node_or_null((solver as GPUClothSolver).target_mesh) as Node3D
		if garment != null:
			_hidden_nodes.append([garment, garment.visible])
			garment.visible = false
	_modifiers_off.clear()
	for child: Node in lab.player.skeleton.get_children(): # (a skeleton modifier would put the live IK on top of the recorded pose)
		if child is SkeletonModifier3D:
			_modifiers_off.append([child, (child as SkeletonModifier3D).active])
			(child as SkeletonModifier3D).active = false
	_view_tick = _tick
	replaying = true


func _exit_replay() -> void:
	_apply(_live_frame)
	for entry: Array in _hidden_nodes:
		if is_instance_valid(entry[0]):
			(entry[0] as Node3D).visible = entry[1]
	_hidden_nodes.clear()
	for entry: Array in _modifiers_off:
		if is_instance_valid(entry[0]):
			(entry[0] as SkeletonModifier3D).active = entry[1]
	_modifiers_off.clear()
	_view_tick = -1
	replaying = false


func _top_meshes(node: Node = null, out: Array[MeshInstance3D] = []) -> Array[MeshInstance3D]: ## the lab's debug markers (spheres, bars, tags): top-level meshes, in tree order
	if node == null:
		node = get_parent()
	for child: Node in node.get_children():
		if child == self:
			continue
		if child is MeshInstance3D and (child as MeshInstance3D).top_level:
			out.append(child)
		_top_meshes(child, out)
	return out


## Everything that moves or changes in the picture: the skeleton's pose, the body, the markers, the heel-to-tip lines and the overlay text.
func _snapshot() -> Dictionary:
	var lab := get_parent()
	var skeleton: Skeleton3D = lab.player.skeleton
	var bones: Array[Transform3D] = []
	for i in skeleton.get_bone_count():
		bones.append(lab._pub(i)) # (the published pose, world space: the IK's final result, which the skeleton itself only takes on in its idle pass, not while the tree is paused between ticks)
	var tops: Array = []
	for mesh: MeshInstance3D in _top_meshes():
		var material := mesh.material_override as StandardMaterial3D
		tops.append([mesh.global_transform, mesh.visible, material.albedo_color if material != null else Color.WHITE])
	var lines: Array = []
	var immediate: ImmediateMesh = lab._sole_lines
	if immediate != null:
		for k in immediate.get_surface_count():
			var material := immediate.surface_get_material(k) as StandardMaterial3D
			lines.append([immediate.surface_get_arrays(k)[Mesh.ARRAY_VERTEX], material.albedo_color if material != null else Color.WHITE])
	var debug := {}
	for side: StringName in [&"left", &"right"]:
		debug[side] = {"look": float(lab._v2.debug_look_lift.get(side, 0.0)), "target": lab._v2.debug_target.get(side, Vector3.ZERO), "plant": float(lab._v2.debug_plant_weight.get(side, 0.0)), "toe": float(lab._v2.debug_toe_lift.get(side, 0.0)), "state": str(lab._v2.debug_state.get(side, "")), "ankle": lab._v2.debug_animated_ankle.get(side, Vector3.ZERO), "ground": lab._v2.debug_ground.get(side, Vector3.ZERO), "surface": str(lab._v2.debug_surface.get(side, "")), "shift": str(lab._v2.debug_support_shift.get(side, "")), "stshift": str(lab._v2.debug_stance_shift.get(side, "")), "solve": str(lab._v2.debug_solve.get(side, "")), "align": str(lab._v2.debug_align.get(side, ""))}
	return {"bones": bones, "player": lab.player.global_transform, "tops": tops, "lines": lines, "detail": lab.SESSION.detail, "debug": debug}


func _material_like(lab: Node, color: Color, fallback: Material) -> Material:
	var known: Array = [lab._tip_material_touch, lab._tip_material_air, lab._sole_line_material]
	known.append_array(lab._side_material.values())
	for material: Variant in known:
		if material != null and (material as StandardMaterial3D).albedo_color.is_equal_approx(color):
			return material
	return fallback


func _apply(frame: Dictionary) -> void:
	var lab := get_parent()
	var skeleton: Skeleton3D = lab.player.skeleton
	lab.player.global_transform = frame["player"]
	var bones: Array = frame["bones"]
	var to_skeleton := skeleton.global_transform.affine_inverse()
	var in_skeleton: Array[Transform3D] = []
	in_skeleton.resize(skeleton.get_bone_count())
	for i in mini(bones.size(), skeleton.get_bone_count()): # (parents come before their children)
		var global_pose: Transform3D = to_skeleton * (bones[i] as Transform3D)
		in_skeleton[i] = global_pose
		var parent := skeleton.get_bone_parent(i)
		var local_pose := (in_skeleton[parent].affine_inverse() * global_pose) if parent >= 0 else global_pose
		skeleton.set_bone_pose_position(i, local_pose.origin)
		skeleton.set_bone_pose_rotation(i, local_pose.basis.get_rotation_quaternion())
		skeleton.set_bone_pose_scale(i, local_pose.basis.get_scale())
	var meshes := _top_meshes()
	var tops: Array = frame["tops"]
	if meshes.size() == tops.size():
		for k in meshes.size():
			meshes[k].global_transform = tops[k][0]
			meshes[k].visible = tops[k][1]
			meshes[k].material_override = _material_like(lab, tops[k][2], meshes[k].material_override)
	var immediate: ImmediateMesh = lab._sole_lines
	if immediate != null:
		immediate.clear_surfaces()
		for line: Array in frame["lines"]:
			immediate.surface_begin(Mesh.PRIMITIVE_LINES, _material_like(lab, line[1], null))
			for vertex: Vector3 in line[0]:
				immediate.surface_add_vertex(vertex)
			immediate.surface_end()
	lab.SESSION.detail = frame["detail"]


func _show_detail(text: String) -> void: ## the session runner is paused with the tree between the ticks: write the overlay's text into its label ourselves
	lab_detail_text = text
	var runner := get_tree().root.get_node_or_null("Session")
	if runner != null and str(runner.get("_title")) != "":
		(runner.get("_label") as Label).text = str(runner.get("_title")) + ("\n" + text if text != "" else "")


var lab_detail_text := ""


func _fast_mode(on: bool) -> void: ## while the lab runs to a tick the window is covered: nothing needs drawing
	get_viewport().disable_3d = on
	_fast = on or _fast


## Restart the scene and run it fast to `tick` (the knobs as set now), then pause there.
func _show_root_cover(text: String) -> void:
	# The last picture stays on screen (dimmed, a spinner on top, every click blocked) while the scene reloads and runs to the tick: no black screen.
	var frame := ImageTexture.create_from_image(get_viewport().get_texture().get_image())
	if _root_cover == null or not is_instance_valid(_root_cover):
		_root_cover = CanvasLayer.new()
		_root_cover.layer = 200 # (above the panel and the HUD)
		_root_cover.process_mode = Node.PROCESS_MODE_ALWAYS
		_root_cover_picture = TextureRect.new()
		_root_cover_picture.set_anchors_preset(Control.PRESET_FULL_RECT)
		_root_cover_picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		_root_cover_picture.stretch_mode = TextureRect.STRETCH_SCALE
		_root_cover_picture.modulate = Color(0.55, 0.55, 0.6, 1.0)
		_root_cover_picture.mouse_filter = Control.MOUSE_FILTER_STOP # (blocks every click and drag while it is up)
		_root_cover.add_child(_root_cover_picture)
		_root_cover_label = Label.new()
		_root_cover_label.add_theme_font_size_override("font_size", 26)
		_root_cover_label.add_theme_color_override("font_outline_color", Color.BLACK)
		_root_cover_label.add_theme_constant_override("outline_size", 8)
		_root_cover_label.set_anchors_preset(Control.PRESET_CENTER)
		_root_cover_label.position = Vector2(-120.0, 60.0)
		_root_cover.add_child(_root_cover_label)
		var spinner := Control.new()
		spinner.set_anchors_preset(Control.PRESET_CENTER)
		spinner.mouse_filter = Control.MOUSE_FILTER_IGNORE
		spinner.draw.connect(func() -> void:
			var turn := float(Time.get_ticks_msec()) * 0.006
			spinner.draw_arc(Vector2.ZERO, 30.0, turn, turn + 4.4, 32, Color(1.0, 0.9, 0.2), 6.0, true))
		_root_cover.add_child(spinner)
		var timer := Timer.new() # (redraws the spinner)
		timer.wait_time = 0.03
		timer.autostart = true
		timer.process_mode = Node.PROCESS_MODE_ALWAYS
		timer.timeout.connect(spinner.queue_redraw)
		_root_cover.add_child(timer)
		get_tree().root.add_child(_root_cover)
	_root_cover_picture.texture = frame
	_root_cover.visible = true
	_root_cover_label.text = text


func _hide_root_cover() -> void:
	if _root_cover != null and is_instance_valid(_root_cover):
		_root_cover.visible = false


func _goto(tick: int) -> void:
	_show_root_cover("going to tick %d ..." % maxi(tick, MIN_TICK))
	goto_started_ms = Time.get_ticks_msec()
	if _view_tick >= 0 and tick > _tick:
		_exit_replay() # (running on from the live frame)
	if tick <= _tick:
		target_tick = maxi(tick, MIN_TICK) # (tick 0 is the first tick of the new scene: paused right there, not at the start-up pause of tick 60)
		paused_at_end = true
		_set_paused(false)
		get_tree().reload_current_scene()
	else: # forward: run on, no restart needed
		target_tick = tick
		_fast_mode(true)
		_set_paused(false)


func _physics_process(_delta: float) -> void: # (runs last in the tick: the panel is the last node of the scene)
	for arg: String in OS.get_cmdline_user_args(): # (--ik-tune-shot=PATH: save the picture at tick 40 and quit, to see what the lab shows)
		if arg.begins_with("--ik-tune-shot=") and _tick == 0:
			_set_paused(false)
		if arg.begins_with("--ik-tune-shot=") and _tick == 30 and "--ik-tune-drag" in OS.get_cmdline_user_args():
			var drag := InputEventMouseMotion.new() # (a left-button drag of 250 px to the right: the camera must orbit)
			drag.position = Vector2(900.0, 500.0)
			drag.relative = Vector2(250.0, 0.0)
			drag.button_mask = MOUSE_BUTTON_MASK_LEFT
			Input.parse_input_event(drag)
		if arg.begins_with("--ik-tune-shot=") and _tick == 40 and not is_paused:
			get_viewport().get_texture().get_image().save_png(arg.get_slice("=", 1))
			get_tree().quit()
	if not is_inside_tree(): # (the panel of a scene that was just replaced by a scrub)
		return
	if "--ik-tune-selftest" in OS.get_cmdline_user_args(): # (headless check of the pause / scrub machinery)
		if _tick == 0 and target_tick < 0 and not _selftest_started:
			_selftest_started = true
			_set_paused(false)
		if _tick == (200 if "--ik-tune-selftest-deep" in OS.get_cmdline_user_args() else 100) and not _selftest_back:
			_selftest_back = true
			_on_knob(0.08, "TOE_TIP_FWD")
			print("IK_TUNE_SELFTEST at 100, going back to 40")
			_goto(0 if "--ik-tune-selftest-zero" in OS.get_cmdline_user_args() else (120 if "--ik-tune-selftest-deep" in OS.get_cmdline_user_args() else 40))
		if _tick == (1 if "--ik-tune-selftest-zero" in OS.get_cmdline_user_args() else (120 if "--ik-tune-selftest-deep" in OS.get_cmdline_user_args() else 40)) and is_paused and not _record_run and values.get("TOE_TIP_FWD", 0.0) == 0.08:
			print("IK_TUNE_SELFTEST arrived at tick ", _tick, " z ", get_parent().player.global_position.z, " paused, knob kept: ", values["TOE_TIP_FWD"])
			if _seekshot < 0:
				get_tree().quit()
	if not is_inside_tree():
		return
	if not is_paused:
		_tick += 1
		if _tick % 30 == 0 and "--ik-tune-log" in OS.get_cmdline_user_args():
			var body: Node3D = get_parent().player
			print("IK_TUNE_LOG tick ", _tick, " z ", snappedf(body.global_position.z, 0.01), " y ", snappedf(body.global_position.y, 0.01))
	if _pause_at >= 0 and _tick >= _pause_at:
		_pause_at = -1
		if not "--ik-tune-selftest" in OS.get_cmdline_user_args():
			_playing = false
			_set_paused(true)
	if (get_parent().get("_finished") == true or get_parent().player.global_position.z < TOP_EDGE_Z) and not is_paused: # (the lab's walk is over: pause at its end, that is the run's length)
		_total_ticks = _tick
		_slider.max_value = _tick
		print("IK_TUNE_END at tick ", _tick)
		_hide_root_cover()
		_record_run = false
		get_viewport().disable_3d = false
		if "--ik-tune-run" in OS.get_cmdline_user_args():
			get_tree().quit()
		_playing = false
		_steps_left = 0
		_set_paused(true)
		_fast = false
		target_tick = -1
	elif _tick > _total_ticks:
		_total_ticks = _tick
		_slider.max_value = _tick
	if _fast:
		_apply_seek_speed()
	if _fast and not _record_run and _tick >= target_tick - REC_PAD:
		_record_run = true # (the last ticks of the seek: one per frame, each one recorded, see _process)
		_steps_left = 0
		_set_paused(true)
	if _steps_left > 0 and not is_paused:
		_steps_left -= 1
		if _steps_left == 0:
			_set_paused(true)


func _arrive() -> void: ## the seek reached its tick (every tick since REC_PAD ticks before it is recorded)
	_fast = false
	_record_run = false
	target_tick = -1
	_playing = false
	_set_paused(true)
	get_viewport().disable_3d = false
	if goto_started_ms > 0:
		print("IK_TUNE_SEEK reached tick ", _tick, " in ", Time.get_ticks_msec() - goto_started_ms, " ms")
		_seekshot = 40 + SETTLE_FRAMES
		_settle = SETTLE_FRAMES
		_cloth_always(true)
		goto_started_ms = 0
	else:
		_hide_root_cover()
	var action := _after_seek
	_after_seek = ""
	if action == "play":
		_on_toggle()
	elif action == "step":
		_on_forward()


var _rt_stage := 0
var _rt_wait := 0


func _dump_side() -> StringName:
	return &"right" if "--ik-tune-dump-right" in OS.get_cmdline_user_args() else &"left"


func _dump_ticks() -> void: ## per recorded tick: the left foot bone and the tip marker (world), and the overlay's left-foot line
	var lab := get_parent()
	var foot_bone := int(lab._v2._legs[_dump_side()]["foot"])
	var from_tick := _rt_arg("--ik-tune-dump-from=", 70)
	for t in range(from_tick, _tick + 1):
		if not rec.has(t):
			continue
		var f: Dictionary = rec[t]
		var foot: Vector3 = (f["bones"][foot_bone] as Transform3D).origin
		var tops: Array = f["tops"]
		var detail_lines := str(f["detail"]).split("\n")
		var left_line := ""
		var mesh_text := ""
		for line: String in detail_lines:
			if line.begins_with("L(blue)" if _dump_side() == &"left" else "R(orange)"):
				left_line = line.substr(0, 150)
				mesh_text = line.substr(line.find("| mesh ")) if line.contains("| mesh ") else ""
		var d: Dictionary = f["debug"][_dump_side()]
		var tp: Vector3 = d["target"]
		var an: Vector3 = d["ankle"]
		var tip_pos: Vector3 = (tops[0][0] as Transform3D).origin
		print("IK_DUMP t%d foot(%.3f,%.3f,%.3f) target(%.3f,%.3f,%.3f) clipankle(%.3f,%.3f,%.3f) ground %s look %.3f plant %.2f toe %.3f %s shift %s stshift %s surf %s" % [t, foot.x, foot.y, foot.z, tp.x, tp.y, tp.z, an.x, an.y, an.z, d["ground"], d["look"], d["plant"], d["toe"], d["state"], d["shift"], d["stshift"], d["surface"]])
		print("      ", left_line.substr(0, 110), " ", mesh_text)


func _dump_summary() -> void: ## over the recorded walk: per foot, the CLIP / FLOAT ticks and the one-tick jumps of the foot bone (> 4 cm up, > 6 cm in all)
	var lab := get_parent()
	var summary := {}
	for side: StringName in [&"left", &"right"]:
		var foot_bone := int(lab._v2._legs[side]["foot"])
		var clips := []
		var floats := []
		var jumps := []
		var previous := Vector3.INF
		for t in range(MIN_TICK, _tick + 1):
			if not rec.has(t):
				continue
			var f: Dictionary = rec[t]
			var foot: Vector3 = (f["bones"][foot_bone] as Transform3D).origin
			for line: String in str(f["detail"]).split("\n"):
				if line.begins_with("L(blue)" if side == &"left" else "R(orange)"):
					if " CLIP " in line:
						clips.append(t)
					elif " FLOAT " in line:
						floats.append(t)
			if previous != Vector3.INF and (foot.y - previous.y > 0.04 or foot.distance_to(previous) > 0.06):
				jumps.append("%d(dy %+.3f, d %.3f)" % [t, foot.y - previous.y, foot.distance_to(previous)])
			previous = foot
		summary[side] = true
		print("IK_SUM ", side, " ticks ", rec.size(), " CLIP ", clips, " FLOAT ", floats, " JUMPS ", jumps)


func _rt_arg(prefix: String, default_value: int) -> int:
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with(prefix):
			return int(arg.get_slice("=", 1))
	return default_value


func lab_detail() -> String:
	return str(get_parent().SESSION.detail).substr(0, 14)


func _replay_test() -> void: ## --ik-tune-replaytest=DIR: run to tick 90 recording, shoot it, show recorded 75, shoot, come back to 90, shoot
	var dir := ""
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--ik-tune-replaytest="):
			dir = arg.get_slice("=", 1)
	if dir == "" or _fast or _settle > 0 or not is_paused:
		return
	if _rt_stage == 0 and _rt_arg("--ik-tune-zoom=", 0) > 0:
		orbit_zoom = float(_rt_arg("--ik-tune-zoom=", 0)) / 100.0
	if _rt_wait > 0:
		_rt_wait -= 1
		return
	match _rt_stage:
		0:
			if _tick >= 60 and "--ik-tune-recordall" in OS.get_cmdline_user_args():
				_rt_stage = 10
				_on_record()
			elif _tick >= 60:
				_rt_stage = 1
				_goto(_rt_arg("--ik-tune-goto=", 90))
		10:
			if not _record_run and not _fast:
				_dump_summary()
				get_tree().quit()
		1:
			if _tick == _rt_arg("--ik-tune-goto=", 90):
				if "--ik-tune-dump" in OS.get_cmdline_user_args():
					_dump_ticks()
					get_tree().quit()
				for k in [60, 75, 89, 90]:
					print("IK_RT detail ", k, " ", str(rec[k]["detail"]).substr(0, 40) if rec.has(k) else "missing")
				print("IK_RT recorded ticks ", rec.size(), " has75 ", rec.has(75), " has89 ", rec.has(89), " has50 ", rec.has(50))
				_rt_stage = 2
				_rt_wait = 30
		2:
			get_viewport().get_texture().get_image().save_png(dir + "/live90.png")
			var t0 := Time.get_ticks_usec()
			_navigate(_rt_arg("--ik-tune-viewtick=", 75))
			print("IK_RT navigate(75) took us ", Time.get_ticks_usec() - t0, " view ", _view_tick)
			_rt_stage = 3
			_rt_wait = 30
		3:
			var runner_label := ""
			for l: Node in get_tree().root.find_children("*", "Label", true, false):
				if str(l.get_path()).begins_with("/root/Session"):
					runner_label = (l as Label).text.substr(0, 60).replace("\n", " / ")
			print("IK_RT stage3 detail ", lab_detail(), " | runner label ", runner_label, " | view ", _view_tick, " paused ", is_paused)
			get_viewport().get_texture().get_image().save_png(dir + "/rec75.png")
			_navigate(76)
			_rt_stage = 4
			_rt_wait = 30
		4:
			get_viewport().get_texture().get_image().save_png(dir + "/rec76.png")
			_navigate(90)
			print("IK_RT back at live, view ", _view_tick)
			_rt_stage = 5
			_rt_wait = 30
		5:
			get_viewport().get_texture().get_image().save_png(dir + "/back90.png")
			_on_back()
			_on_back()
			_on_back()
			print("IK_RT after 3x back: view ", _view_tick, " (87 expected)")
			_on_forward()
			print("IK_RT after forward: view ", _view_tick, " (88 expected)")
			_rt_stage = 6
			_rt_wait = 10
		6:
			slow = 2.0
			_on_toggle()
			_rt_stage = 7
			_rt_wait = 120
		7:
			print("IK_RT after playing: view ", _view_tick, " tick ", _tick, " recorded ", rec.size(), " playing ", _playing)
			_on_knob(0.07, "TOE_TIP_FWD")
			print("IK_RT after knob: recorded ", rec.size())
			get_tree().quit()


func _process(delta: float) -> void:
	_replay_test()
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	if _settle > 0:
		_settle -= 1
		if _settle == 0 or not is_paused:
			_settle = 0
			_cloth_always(false)
			_hide_root_cover()
	for arg: String in OS.get_cmdline_user_args(): # (--ik-tune-seekshot=PATH: after a scrub arrived and 40 frames passed, save the picture and quit)
		if arg.begins_with("--ik-tune-seekshot=") and _seekshot > 0:
			_seekshot -= 1
			if _seekshot == 0:
				get_viewport().get_texture().get_image().save_png(arg.get_slice("=", 1))
				get_tree().quit()
	if "--ik-tune-steptest" in OS.get_cmdline_user_args() and is_paused and _paused_frames_st >= 0: # (presses Tick +1 five times, 30 frames apart, and logs the tick and the player's z after each)
		_paused_frames_st += 1
		if _paused_frames_st % 30 == 0 and _step_presses < 5:
			_step_presses += 1
			print("IK_TUNE_STEP before press ", _step_presses, " tick ", _tick, " z ", get_parent().player.global_position.z, " t ", Time.get_ticks_msec())
			_on_forward()
		elif _step_presses == 5 and _paused_frames_st % 30 == 15:
			print("IK_TUNE_STEP final tick ", _tick, " z ", get_parent().player.global_position.z)
			get_tree().quit()
	if _playing and _view_tick >= 0 and not _fast: # (playing through the recorded ticks, same speed)
		_accum += delta
		if _accum >= maxf(slow, 1.0) / 60.0:
			_accum = 0.0
			_navigate(_view_tick + 1)
			if _view_tick < 0 and slow <= 1.0: # (reached the live frame at full speed: carry on live)
				_set_paused(false)
	if _playing and slow > 1.0 and is_paused and not _fast and _view_tick < 0: # (slow motion: one game tick every slow/60 s of real time)
		_accum += delta
		if _accum >= slow / 60.0:
			_accum = 0.0
			_steps_left = 1
			_set_paused(false)
	for arg: String in OS.get_cmdline_user_args(): # (--ik-tune-play=DIR: a user's session in a test: press Play once paused, log every wall second, save a picture every 4 s, quit after 70 s)
		if arg.begins_with("--ik-tune-play="):
			var elapsed := (Time.get_ticks_msec() - _play_start_ms) / 1000.0 if _play_start_ms > 0 else 0.0
			if is_paused and _play_start_ms == 0:
				_play_start_ms = Time.get_ticks_msec()
				_on_toggle()
			elif _play_start_ms > 0 and int(elapsed) != _play_last_s:
				_play_last_s = int(elapsed)
				var body: Node3D = get_parent().player
				print("IK_TUNE_PLAY wall %ds tick %d z %.2f y %.2f fps %d anim %.3f paused %s" % [_play_last_s, _tick, body.global_position.z, body.global_position.y, Engine.get_frames_per_second(), body.body.anim_player.current_animation_position, is_paused])
				if _play_last_s % 4 == 0:
					get_viewport().get_texture().get_image().save_png("%s/play_%02d.png" % [arg.get_slice("=", 1), _play_last_s])
				if _play_last_s >= 70:
					get_tree().quit()
	if is_paused and get_parent().has_method("_update_side_cam"):
		var lab := get_parent()
		if _view_tick < 0 and _tick != _last_rec and _tick >= 1 and (not _fast or _record_run): # (a tick has just been played: record how it looks)
			_last_rec = _tick
			lab.call("_update_toe_spheres") # (the markers of this very tick: the lab's own _process is paused between the ticks)
			lab.call("_update_side_cam")
			rec[_tick] = _snapshot()
		else:
			lab.call("_update_side_cam") # (the lab's own _process is paused: keep the feet camera and its numbers following the mouse)
		if _view_tick >= 0 and rec.has(_view_tick):
			lab.SESSION.detail = rec[_view_tick]["detail"]
		_show_detail(lab.SESSION.detail)
	if _record_run and is_paused:
		if _tick >= target_tick:
			_arrive()
		else:
			_steps_left = 1
			_set_paused(false)
	for arg: String in OS.get_cmdline_user_args(): # (--ik-tune-pshot=PATH: save the picture a second after the lab paused at its start, and quit)
		if arg.begins_with("--ik-tune-pshot=") and is_paused:
			_paused_frames += 1
			if _paused_frames == 1 or _paused_frames == 40:
				print("IK_TUNE_PAUSE_PROBE paused frame ", _paused_frames, " physics frames ", Engine.get_physics_frames(), " anim pos ", get_parent().player.body.anim_player.current_animation_position, " hips z ", get_parent().player.global_position.z)
			if _paused_frames == 20 and "--ik-tune-drag" in OS.get_cmdline_user_args():
				var drag := InputEventMouseMotion.new()
				drag.position = Vector2(900.0, 500.0)
				drag.relative = Vector2(120.0, 0.0)
				drag.button_mask = MOUSE_BUTTON_MASK_LEFT
				Input.parse_input_event(drag)
			if _paused_frames == 40:
				get_viewport().get_texture().get_image().save_png(arg.get_slice("=", 1))
				get_tree().quit()
	if not _dragging:
		_slider.set_value_no_signal(_view())
	_cover.visible = false # (the picture is hidden by the root cover now, see _show_root_cover)
	_cover_label.text = "going to tick %d ...  (%d)" % [target_tick, _tick]
	_readout.text = "tick %d / %d   %s%s%s" % [_view(), _total_ticks, ("playing 1/%d" % int(slow)) if _playing else "PAUSED", "   (running to tick %d)" % target_tick if _fast else "", "   RECORDED (clothes hidden)" if _view_tick >= 0 else ""]


## Drag with the left or right button outside the panel to orbit the feet, wheel to zoom (here, not in the lab: the lab is paused with the tree, the panel is not).
func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion and (event.button_mask & (MOUSE_BUTTON_MASK_LEFT | MOUSE_BUTTON_MASK_RIGHT)) != 0 and not PANEL_RECT.has_point(event.position):
		orbit_yaw -= event.relative.x * 0.003
		orbit_pitch = clampf(orbit_pitch + event.relative.y * 0.003, -1.2, 1.2)
	elif event is InputEventMouseButton and event.pressed and not PANEL_RECT.has_point(event.position):
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			orbit_zoom = clampf(orbit_zoom * 0.9, 0.3, 4.0)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			orbit_zoom = clampf(orbit_zoom * 1.1, 0.3, 4.0)

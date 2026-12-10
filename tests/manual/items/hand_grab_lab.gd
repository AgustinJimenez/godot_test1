extends Node3D
## Hand grab lab: the player stands in the open and carries one item (the carry pose of the game: the right hand in front of the chest, palm up, fingers closed round the item), close camera on the hand.
## `-- --grab-check` (headless ok): prints one GRAB_CHECK line with, per item and per finger, the gap between the fingertip and the item's surface (about 0.003 = touching; negative = into it).
## The check measures the hand's real skin: the body mesh's vertices weighted to the right hand (1777) are skinned on the CPU from the skeleton's final pose (`skeleton_updated`) and measured against the item's
## shape: SKIN(min = the vertex deepest inside the item, inside = how many vertices are inside, near = within 2 mm, then the nearest vertex per finger and the palm). `--skin-radii` prints the hand's true thickness.
## `-- --grab-shots --shot-dir=PATH` (windowed) saves PNGs of the hand from the side, the front, the top and below for each item. `--items=apple,stone` picks the items. `--no-grip` turns the finger grip off (before / after).

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const PICKUP_SCENE := preload("res://levels/props/item_pickup.tscn")
const PEDESTAL_TOP := 1.05
const PEDESTAL_AT := Vector3(0.1, 0.0, -0.36)
const INTERACTIVE_ITEMS := {KEY_1: "apple", KEY_2: "stone", KEY_3: "metal_bar", KEY_4: "medikit"}
const VIEWS := {"side": Vector3(0.45, 0.05, 0.0), "front": Vector3(0.0, 0.05, -0.45), "back": Vector3(0.0, 0.05, 0.45), "above": Vector3(0.0, 0.45, -0.2), "tips_low": Vector3(-0.30, -0.10, -0.30), "below": Vector3(0.0, -0.45, -0.12), "left": Vector3(-0.45, 0.05, 0.0), "below_back": Vector3(0.25, -0.38, 0.30), "above_back": Vector3(-0.2, 0.38, 0.3), "front_low": Vector3(0.1, -0.22, -0.42), "hand_palm": Vector3.ZERO, "hand_back": Vector3.ZERO, "hand_front": Vector3.ZERO, "hand_wrist": Vector3.ZERO, "hand_thumb": Vector3.ZERO, "hand_pinky": Vector3.ZERO, "photo_back": Vector3.ZERO, "photo_pinky": Vector3.ZERO, "profile_a": Vector3.ZERO, "profile_b": Vector3.ZERO}
const SETTLE := 300 ## frames the hand needs to reach the carry pose
const GAP_MAX := 0.005 ## m: a finger's skin must be this close to the item at its nearest point (a fingertip pad gives a few mm)
const PALM_MAX := 0.012 ## m: the item rests on the palm
const CLIP_MAX := 0.001 ## m: a finger's skin may be this far into the item (the skin is soft)
## Flexion a human finger can reach, degrees (knuckle, middle joint, end joint): the grip must stay inside it.
const FLEXION_MAX := {"Index": [100.0, 115.0, 90.0], "Middle": [100.0, 115.0, 90.0], "Ring": [100.0, 115.0, 90.0], "Pinky": [105.0, 115.0, 90.0]}
const SKIN_MIN := -0.002 ## m: the hand's real skin (the skinned mesh) may be this far into the item (soft skin compresses a little)
const SKIN_TOUCH := 0.010 ## m: each of the four fingers' skin must be this close to the item at its nearest vertex
const LEG_MIN := -0.003 ## m: a carried item may be this far into a leg (the cloth is soft)
const GAP_MIN := -0.004 ## m: and not deeper than this into it

var player: Player
var _camera: Camera3D
var _items: Array[String] = ["apple", "stone", "metal_bar", "medikit"]
var _shots := false
var _check := false
var _no_grip := false
var _view_scale := 1.0 ## `--view-scale=0.6`: the close views nearer (a low carry is seen from 1.7x)
var _shot_dir := "E:/Temp/claude/ikvideo/grab"
var _frame := 0
var _item_index := 0
var _view_index := 0
var _phase_frame := 0
var _results: Array[String] = []
var _failures: Array[String] = []
var _leg_worst := ""
var _interactive := false
var _orbit_yaw := 2.7 ## (the camera starts in front of the character, a little to its right: the arm comes from behind the item)
var _orbit_pitch := 0.3
var _orbit_distance := 0.55
var _focus := Vector3(0.1, 1.1, -0.3)
var _selected := "metal_bar"
var _pickup: ItemPickup
var _label: Label
var _show_text := true
var _bones_overlay: MeshInstance3D
var _show_bones := false
var _contact_dots := OS.get_environment("CONTACT_DOTS") == "1" ## also a small dot on every skin point that touches (many): V key
var _show_contacts := true ## spheres where the hand's skin meets the item (green), and at the nearest skin point of each finger bone that does not (yellow: a gap up to 4 mm, red: more)
var _contact_view: MultiMeshInstance3D
var _contact_text := ""
var _hide_skin := false
var _held_shift := Vector3.ZERO
var _ui_shot_path := ""
var _pick_arg := -1
var _ui_shot_frames := 0
var _grip_slider: HSlider ## the grip by hand, from extended (0) to closed (1): the empty hand closes from straight to a fist, a hand with an item closes on it by that share
var _grip_label: Label
var _pick_slider: HSlider ## the pickup by hand: frame by frame from the start of the reach to the end of the return
var _pick_label: Label
var _pick_drag := false
const PICK_FPS := 60.0
var _grip_manual := false ## true once the slider has been touched (Z: back to the automatic grip)
var _slider_drag := false
var _pips: Array = [] ## small views of the hand that are always on: [camera, container, caption]; P hides them
var _pips_on := true
const PIP_SIZE := Vector2(360, 260)
const PIP_NAMES := ["above (fingers up the screen)", "side A", "side B"]
var _clip_fingers_started := false
var _proxy_shape := false
var _deform_check_started := false
var _palm_check_started := false
var _reach_check_started := false
var _walk_check_started := false
var _slider_test_started := false
var _deform_text := ""
var _deform_baseline := {}
var _straight_frames := 0
var _deform_chains := {}
var _held_shifted := {}
var _finger_colors := true ## K: every finger of the hand painted a different colour (the real skin, so merged-looking fingers can be told apart)
var _torso_hidden := true ## T: only the right forearm and hand are drawn (the sleeve, the clothes, the rest of the body are hidden) so the fingers can be seen from any side
var _body_original: Mesh
var _hand_mesh_seen := 0
var _body_meshes := {}
var _painted_material: StandardMaterial3D
const FINGER_PAINT := {"Thumb": Color(1.0, 0.1, 0.1), "Index": Color(1.0, 0.9, 0.0), "Middle": Color(0.1, 0.9, 0.2), "Ring": Color(0.1, 0.8, 1.0), "Pinky": Color(0.9, 0.2, 1.0), "Palm": Color(0.95, 0.95, 0.95)}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_shots = "--grab-shots" in args
	for arg in args:
		if arg.begins_with("--demo-phase="):
			DEMO_PHASE = int(arg.substr(13))
		if arg.begins_with("--demo-items="):
			DEMO_ITEMS.clear()
			for id in arg.substr(13).split(","):
				DEMO_ITEMS.append(id)
	_show_contacts = OS.get_environment("NOCONTACT").is_empty() # (NOCONTACT=1: the pictures without the contact spheres)
	_check = "--grab-check" in args
	_no_grip = "--no-grip" in args
	_proxy_shape = "--proxy-shape" in args # (the fingers close on the sphere / cylinder stand-in of each item, as before the real surface)
	for arg in args:
		if arg.begins_with("--shot-dir="):
			_shot_dir = arg.substr(11)
		elif arg.begins_with("--view-scale="):
			_view_scale = float(arg.substr(13))
		elif arg.begins_with("--held-shift="): # (x,y,z in the hand bone frame, m: tries another place for the item in the hand without editing the .tres)
			var parts := arg.substr(13).split(",")
			_held_shift = Vector3(float(parts[0]), float(parts[1]), float(parts[2]))
		elif arg.begins_with("--items="):
			_items = []
			for id in arg.substr(8).split(","):
				_items.append(id)
	DirAccess.make_dir_recursive_absolute(_shot_dir)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	light.shadow_enabled = true
	add_child(light)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.5, 0.55, 0.62)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.62)
	add_child(env)
	var floor_body := StaticBody3D.new()
	floor_body.collision_layer = 1
	var floor_shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(30.0, 0.4, 30.0)
	floor_shape.shape = box
	floor_body.add_child(floor_shape)
	floor_body.position = Vector3(0.0, -0.2, 0.0)
	add_child(floor_body)
	player = PLAYER_SCENE.instantiate() as Player
	player.third_person_start = true
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	_camera = Camera3D.new()
	_camera.fov = 30.0
	add_child(_camera)
	_camera.make_current()
	_interactive = not _check and not _shots
	_show_bones = "--bones" in args
	_hide_skin = "--hide-skin" in args
	_finger_colors = not "--no-finger-colors" in args # (on by default: K)
	_torso_hidden = not "--show-torso" in args # (on by default: T)
	if _interactive:
		_setup_interactive()


func _setup_interactive() -> void:
	player.set_process_unhandled_input(false) # (the player's own mouse look and keys: the camera here is the lab's)
	player.movement_input_override = Vector2.ZERO
	var pedestal := StaticBody3D.new()
	pedestal.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(0.22, PEDESTAL_TOP, 0.22)
	shape.shape = box
	pedestal.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = box.size
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.5, 0.36, 0.22)
	box_mesh.material = material
	mesh.mesh = box_mesh
	pedestal.add_child(mesh)
	add_child(pedestal)
	pedestal.global_position = PEDESTAL_AT + Vector3(0.0, PEDESTAL_TOP * 0.5, 0.0)
	_spawn_pickup(_selected)
	_bones_overlay = MeshInstance3D.new()
	_bones_overlay.mesh = ImmediateMesh.new()
	var bone_material := StandardMaterial3D.new()
	bone_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	bone_material.vertex_color_use_as_albedo = true
	bone_material.no_depth_test = true
	bone_material.render_priority = 100
	_bones_overlay.material_override = bone_material
	_bones_overlay.top_level = true
	add_child(_bones_overlay)
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(12.0, 10.0)
	_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_label.add_theme_constant_override("outline_size", 6)
	layer.add_child(_label)
	_build_grip_slider(layer)
	_build_pick_slider(layer)
	_build_pips(layer)
	add_child(layer)
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--grip="): # (the slider set from the command line)
			_grip_slider.set_value_no_signal(float(arg.substr(7)))
			_grip_manual = true
		elif arg.begins_with("--select="): # (the item on the pedestal at the start, the metal bar by default)
			_selected = arg.substr(9)
		elif arg.begins_with("--pick="): # (the pickup slider set from the command line, a frame number, a second after the lab starts)
			_pick_arg = int(arg.substr(7))
		elif arg.begins_with("--ui-shot="): # (saves the whole screen of the lab, the slider and the small views included, and quits)
			_ui_shot_path = arg.substr(10)


func _spawn_pickup(id: String) -> void:
	if _pickup != null and is_instance_valid(_pickup):
		_pickup.queue_free()
	_selected = id
	_pickup = PICKUP_SCENE.instantiate() as ItemPickup
	_pickup.item = load("res://items/%s.tres" % id) as Item
	add_child(_pickup)
	_pickup.global_position = PEDESTAL_AT + Vector3(0.0, PEDESTAL_TOP, 0.0)


func _reset_item(id: String) -> void:
	var hands := player.item_hands
	if hands.carried != null:
		player.inventory.remove_item(hands.carried, player.inventory.count_of(hands.carried))
	hands.carried = null
	player.carry_item(null)
	_spawn_pickup(id)


func _input(event: InputEvent) -> void:
	if not _interactive:
		return
	if event is InputEventMouse and (_slider_drag or _pick_drag or (_grip_slider != null and _grip_slider.get_global_rect().has_point(get_viewport().get_mouse_position())) or (_pick_slider != null and _pick_slider.get_global_rect().has_point(get_viewport().get_mouse_position()))):
		return # (the slider has the mouse: the camera does not orbit)
	if event is InputEventMouseMotion and ((event as InputEventMouseMotion).button_mask & (MOUSE_BUTTON_MASK_LEFT | MOUSE_BUTTON_MASK_RIGHT)) != 0:
		var motion := event as InputEventMouseMotion
		_orbit_yaw -= motion.relative.x * 0.006
		_orbit_pitch = clampf(_orbit_pitch + motion.relative.y * 0.006, -1.4, 1.4)
	elif event is InputEventMouseButton and (event as InputEventMouseButton).pressed:
		var button := event as InputEventMouseButton
		if button.button_index == MOUSE_BUTTON_WHEEL_UP:
			_orbit_distance = clampf(_orbit_distance * 0.9, 0.1, 3.0)
		elif button.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_orbit_distance = clampf(_orbit_distance * 1.1, 0.1, 3.0)
	elif event is InputEventKey and (event as InputEventKey).pressed and not (event as InputEventKey).echo:
		var key := (event as InputEventKey).keycode
		var hands := player.item_hands
		if key == KEY_G:
			hands.scrub_active = false # (G always starts the pickup from its first frame, whatever the sliders or an earlier pickup left: the item goes back on the pedestal)
			_reset_item(_selected)
			hands._end()
			if _pickup != null and is_instance_valid(_pickup):
				hands.pick_up(_pickup)
		elif key == KEY_E:
			hands.use_carried() # (eat / use what is in the hand)
		elif key == KEY_R:
			_reset_item(_selected)
		elif INTERACTIVE_ITEMS.has(key):
			_reset_item(INTERACTIVE_ITEMS[key])
		elif key == KEY_F and hands.modifier != null:
			hands.modifier.grip_enabled = not hands.modifier.grip_enabled
		elif key == KEY_H:
			_show_text = not _show_text
		elif key == KEY_B:
			_show_bones = not _show_bones
		elif key == KEY_C:
			_show_contacts = not _show_contacts
		elif key == KEY_V:
			_contact_dots = not _contact_dots
		elif key == KEY_M:
			_hide_skin = not _hide_skin
		elif key == KEY_K:
			_finger_colors = not _finger_colors
		elif key == KEY_X and hands.modifier != null: # (the relaxed pose of the empty hand: all of it, none of it = every finger straight, half)
			var scale := hands.modifier.relax_scale
			hands.modifier.relax_scale = 0.0 if absf(scale - PlayerHandHoldIKModifier.RELAX_SCALE_DEFAULT) < 0.05 else (1.0 if scale < 0.05 else PlayerHandHoldIKModifier.RELAX_SCALE_DEFAULT)
		elif key == KEY_Z:
			_grip_manual = false # (the grip goes back to what the lab does by itself)
			hands.scrub_active = false # (and the pickup runs by itself again)
		elif key == KEY_P:
			_pips_on = not _pips_on
		elif key == KEY_T:
			_torso_hidden = not _torso_hidden


func _update_interactive(delta: float) -> void:
	if "--fist-demo" in OS.get_cmdline_user_args() and _grip_slider != null: # (`--fist-demo`: the empty hand's grip closes slowly from open to a fist while the camera turns once round it, rising and sinking once; for a video with --write-movie --no-hud)
		var fist_t := float(_frame - 60)
		_grip_manual = true
		_grip_slider.value = clampf(fist_t / 420.0, 0.0, 1.0) # (open at the start, a full fist at about 7 s, then held)
		_orbit_distance = 0.4 * _view_scale
		var turn_fraction := clampf((fist_t - 30.0) / 900.0, 0.0, 1.0)
		_orbit_yaw = 2.7 + turn_fraction * TAU
		_orbit_pitch = 0.2 + 0.6 * sin(turn_fraction * TAU)
		if fist_t > 960.0:
			get_tree().quit()
	for user_arg in OS.get_cmdline_user_args(): # (`--digit=Index`: only that digit closes, in the interactive lab and the demo too)
		if user_arg.begins_with("--digit=") and player != null and player.item_hands != null and player.item_hands.modifier != null:
			player.item_hands.modifier.only_digit = user_arg.substr(8)
	if "--no-hud" in OS.get_cmdline_user_args(): # (a video: no text, no sliders)
		_show_text = false
		_pips_on = false
		_show_contacts = OS.get_environment("CONTACTS") == "1" # (a video: the spheres only when asked, CONTACTS=1)
		for ui in [_label, _pick_slider, _pick_label, _grip_slider, _grip_label]:
			if ui != null:
				ui.visible = false
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE # (the player captures the mouse when it spawns)
	var hands := player.item_hands
	if _no_grip and hands.modifier != null:
		hands.modifier.grip_enabled = false # (`--no-grip`: the fingers as the animation has them, for a before / after)
	_focus = _focus.lerp(_hand_focus(), 1.0 - exp(-8.0 * delta)) # (the camera always looks at the hand, with or without an item in it)
	var offset := Vector3(sin(_orbit_yaw) * cos(_orbit_pitch), sin(_orbit_pitch), cos(_orbit_yaw) * cos(_orbit_pitch)) * _orbit_distance
	_camera.look_at_from_position(_focus + offset, _focus, Vector3.UP)
	_draw_bones(hands)
	_apply_visibility()
	_update_grip_slider(hands)
	_update_pick_slider(hands)
	_update_pips()
	if _ui_shot_path != "":
		_ui_shot_frames += 1
		if _pick_arg >= 0 and _ui_shot_frames == 150:
			_pick_drag = true
			_pick_slider.value = _pick_arg
			_pick_drag = false
		if _ui_shot_frames == 360:
			_save_ui_shot()
	if _label == null:
		return
	_label.visible = _show_text
	var text := "G grab    R reset    1 apple  2 stone  3 bar  4 medikit    F grip %s    H hide    K finger colours %s    T torso %s    P small views    Z automatic grip and pickup    X relaxed pose %s (default %.1f, 0 = straight, 1 = full)\nmouse: drag = orbit, wheel = zoom\nitem: %s    hands: %s" % [
			"ON" if hands.modifier == null or hands.modifier.grip_enabled else "OFF", "ON" if _finger_colors else "off", "HIDDEN" if _torso_hidden else "shown", ("%.1f" % hands.modifier.relax_scale) if hands.modifier != null else "-", PlayerHandHoldIKModifier.RELAX_SCALE_DEFAULT, _selected, "busy" if hands.is_busy() else ("carrying" if hands.carried != null else "free")]
	if hands.modifier != null and hands.carried != null and not hands.modifier.debug_grip.is_empty():
		text += "\npalm %.1f mm" % (hands.modifier.debug_palm_gap * 1000.0)
		for finger in hands.modifier.debug_grip:
			text += "   %s %.1f" % [finger, (hands.modifier.debug_grip[finger] as float) * 1000.0]
	text += _contact_hud()
	text += _deform_hud()
	text += _camera_text()
	_label.text = text


func _process(delta: float) -> void:
	if _camera != null and not _camera.current:
		_camera.make_current() # (the player's own third-person camera takes over when it spawns)
	if _interactive and player != null and player.item_hands != null:
		_update_interactive(delta)
	elif player != null and player.skeleton != null:
		_apply_visibility() # (the shots and the demos: `--finger-colors`, `--hide-torso`)


func _physics_process(_delta: float) -> void:
	if _shots:
		_contact_hud() # (the contact spheres are in the pictures of `--grab-shots` too)
	if "--slider-test" in OS.get_cmdline_user_args() and not _slider_test_started and Engine.get_physics_frames() > 100 and _interactive and player != null and player.item_hands != null and player.item_hands.modifier != null and _pick_slider != null:
		_slider_test_started = true
		_slider_test()
	if "--reach-check" in OS.get_cmdline_user_args() and not _reach_check_started and Engine.get_physics_frames() > 80 and player != null and player.item_hands != null and player.item_hands.modifier != null and _skin_ready:
		_reach_check_started = true
		_reach_check()
	if "--walk-check" in OS.get_cmdline_user_args() and not _walk_check_started and Engine.get_physics_frames() > 80 and player != null and player.item_hands != null and player.item_hands.modifier != null and _skin_ready:
		_walk_check_started = true
		_walk_check()
	if _has_arg_prefix("--fist-profile=") and not _palm_check_started and Engine.get_physics_frames() > 60 and player != null and player.item_hands != null and player.item_hands.modifier != null:
		_palm_check_started = true
		_fist_profile()
	if "--clip-sweep" in OS.get_cmdline_user_args() and not _palm_check_started and Engine.get_physics_frames() > 60 and player != null and player.item_hands != null and player.item_hands.modifier != null:
		_palm_check_started = true
		_clip_sweep()
	if "--palm-check" in OS.get_cmdline_user_args() and not _palm_check_started and Engine.get_physics_frames() > 60 and player != null and player.item_hands != null and player.item_hands.modifier != null:
		_palm_check_started = true
		_palm_check()
	if "--deform-check" in OS.get_cmdline_user_args() and not _deform_check_started and Engine.get_physics_frames() > 60 and player != null and player.item_hands != null and player.item_hands.modifier != null:
		_deform_check_started = true
		_deform_check()
	if "--clip-fingers" in OS.get_cmdline_user_args() and not _clip_fingers_started and Engine.get_physics_frames() > 60 and player != null and player.item_hands != null and player.item_hands.modifier != null:
		_clip_fingers_started = true
		_clip_fingers_report()
	_frame += 1
	if OS.get_environment("FPSLOG") != "" and _frame % 120 == 0:
		print("FPS ", _frame, " ", Engine.get_frames_per_second(), " process ", snappedf(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0, 0.1), " ms physics ", snappedf(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0, 0.1), " ms hand pass max ", (player.item_hands.modifier.pass_us_max / 1000.0 if player.item_hands != null and player.item_hands.modifier != null else 0.0), " ms ", player.item_hands.modifier.phase_worst if player.item_hands != null and player.item_hands.modifier != null else {})
		if player.item_hands != null and player.item_hands.modifier != null:
			player.item_hands.modifier.pass_us_max = 0
	if player.item_hands != null and player.item_hands.modifier == null and _frame >= 20:
		player.item_hands._ready_skeleton() # (the hand IK is made the first time the hands are used)
	if player.item_hands != null and player.item_hands.modifier != null and player.item_hands.modifier.hand_mesh_version != _hand_mesh_seen: # (the modifier rebuilt the hand's meshes with its metacarpals: the copies here are read again)
		_hand_mesh_seen = player.item_hands.modifier.hand_mesh_version
		_body_original = null
		_body_meshes = {}
		_apply_visibility()
		if _skin_ready:
			_hand_vertices.clear()
			_hand_bone_set.clear()
			_prepare_skin()
	if _frame == 30 and not _skin_ready and player.skeleton != null:
		_prepare_skin() # (so that the skeleton's final poses are kept from now on)
	if _frame < 40 or player.item_hands == null or player.item_hands.modifier == null:
		return
	if _interactive:
		if "--auto-demo" in OS.get_cmdline_user_args(): # a test of the interactive flow without the keyboard: each item in turn (spawn, G, hold, report), the camera follows and turns slowly
			_auto_demo()
		return
	if _item_index >= _items.size():
		_finish()
		return
	var hands := player.item_hands
	var empty_hand: bool = _items[_item_index] == "none" # (`--items=none`: the hand with nothing in it)
	if _phase_frame == 0 and not empty_hand: # a new item: it goes in the hand (the carry pose of the game takes over)
		var item := load("res://items/%s.tres" % _items[_item_index]) as Item
		if OS.get_environment("GRIPTILT") != "": # (GRIPTILT=15: the item lies at this angle across the palm, instead of its own `grip_tilt_degrees`)
			item.grip_tilt_degrees = float(OS.get_environment("GRIPTILT"))
		if OS.get_environment("GRIPROLL") != "" and item.grip_area != null and not item.has_meta("rolled"): # (GRIPROLL=8: the grip area turned this many degrees about the way the fingers point: one end of a handle lies higher off the palm)
			item.grip_area.transform.basis = item.grip_area.transform.basis * Basis(Vector3.BACK, deg_to_rad(float(OS.get_environment("GRIPROLL"))))
			item.set_meta("rolled", true)
		if OS.get_environment("GRIPSHIFT") != "" and item.grip_area != null and not item.has_meta("shifted"): # (GRIPSHIFT=0.005: the grip area moved this far (model units) the way the fingers point: the handle sits nearer the finger bases or the palm)
			item.grip_area.transform.origin += item.grip_area.down() * float(OS.get_environment("GRIPSHIFT"))
			item.set_meta("shifted", true)
		if OS.get_environment("PALMROOM") != "" and item.grip_area != null: # (PALMROOM=0.006: the item's grip area keeps this much room above the palm)
			item.grip_area.palm_room = float(OS.get_environment("PALMROOM"))
		if _held_shift != Vector3.ZERO and not _held_shifted.has(item):
			item.held_position += _held_shift
			_held_shifted[item] = true
		player.inventory.add_item(item, 1)
		hands.carried = item
		player.carry_item(item)
	_phase_frame += 1
	hands.modifier.record_bones = true
	if _check:
		hands.modifier.contact_view_touch = TOUCH_GAP # (the per-bone skin report, from the first item on)
	hands.modifier.use_real_item_shape = not _proxy_shape
	if OS.get_environment("CLOSURE") != "" and hands.carried != null: # (a closure to try on the item, instead of the one it carries)
		hands.carried.grip_closure = float(OS.get_environment("CLOSURE"))
	if OS.get_environment("CLOSEFIT") != "": # (the hand closed by hand to this share of a fist, the item in it: where the item has to be for the fingers to close on it)
		hands.modifier.close_amount = float(OS.get_environment("CLOSEFIT"))
		hands.modifier.grip_scale = 0.02
	for user_arg in OS.get_cmdline_user_args(): # (`--digit=Thumb`: only that digit closes on the item, to get one right alone)
		if user_arg.begins_with("--digit="):
			hands.modifier.only_digit = user_arg.substr(8)
	if OS.get_environment("GRIPSCALE") != "":
		hands.modifier.grip_scale = float(OS.get_environment("GRIPSCALE"))
	if OS.get_environment("GRIPOFF") != "": # (the open hand against the item: the grip at 2 %, so the item's surface is still placed and measured)
		hands.modifier.grip_scale = 0.02
	if _no_grip and not empty_hand:
		hands.modifier.grip_weight = 0.0
		if hands.carried != null and hands.carried.grip_area != null:
			hands.carried.grip_area.fingers_close = false
	if _phase_frame == SETTLE:
		if "--inspect" in OS.get_cmdline_user_args() and _item_index == 0:
			_inspect_meshes()
		if not empty_hand:
			_measure()
	if _phase_frame >= SETTLE and _phase_frame < SETTLE + 6 * VIEWS.size():
		_frame_camera((_phase_frame - SETTLE) / 6)
	if _phase_frame >= SETTLE + 6 * VIEWS.size():
		hands.carried = null
		player.carry_item(null)
		_item_index += 1
		_phase_frame = 0


const FINGER_COLORS := {"Index": Color(1, 0.3, 0.3), "Middle": Color(1, 0.7, 0.2), "Ring": Color(0.4, 1, 0.4), "Pinky": Color(0.3, 0.8, 1), "Thumb": Color(1, 0.3, 1), "arm": Color(1, 1, 1)}


func _ensure_contact_view() -> void:
	if _contact_view != null:
		return
	_contact_view = MultiMeshInstance3D.new()
	var contact_multi := MultiMesh.new()
	contact_multi.transform_format = MultiMesh.TRANSFORM_3D
	contact_multi.use_colors = true
	var contact_sphere := SphereMesh.new()
	contact_sphere.radius = 0.5
	contact_sphere.height = 1.0
	contact_sphere.radial_segments = 8
	contact_sphere.rings = 4
	contact_multi.mesh = contact_sphere
	contact_multi.instance_count = 0
	_contact_view.multimesh = contact_multi
	var contact_material := StandardMaterial3D.new()
	contact_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	contact_material.vertex_color_use_as_albedo = true
	contact_material.no_depth_test = true
	contact_material.render_priority = 101
	_contact_view.material_override = contact_material
	_contact_view.top_level = true
	add_child(_contact_view)


const TOUCH_GAP := 0.0015 ## m: skin this near the item's mesh is touching it
const GAP_SMALL := 0.004 ## m: a gap up to this is yellow in the contact view, more is red


## The contact view: a small green sphere on every skin vertex touching the item, and for each finger bone a larger one at its nearest skin point, green when it touches, yellow for a gap up to 4 mm, red for more
## (the bar and the stone show red ones where a bone cannot reach). Returns the text lines: per finger, the gap of its three bones (mm) and how many skin points of each touch.
func _contact_hud() -> String:
	_ensure_contact_view()
	var multi := _contact_view.multimesh
	var modifier := player.item_hands.modifier if player != null and player.item_hands != null else null
	if not _show_contacts or modifier == null:
		if modifier != null:
			modifier.contact_view_touch = 0.0
		multi.instance_count = 0
		return ""
	modifier.contact_view_touch = TOUCH_GAP
	if Engine.get_physics_frames() % 6 == 0:
		var report: Dictionary = modifier.debug_contacts
		if report.is_empty():
			multi.instance_count = 0
			_contact_text = ""
		else:
			var to_world := player.skeleton.global_transform
			var touching: Array = report["touching"] if _contact_dots else [] # (one sphere per finger bone is the default: every touching skin point only with `CONTACT_DOTS=1` or the V key)
			var nearest: Array = report["nearest"]
			multi.instance_count = touching.size() + nearest.size()
			var index := 0
			for point in touching:
				multi.set_instance_transform(index, Transform3D(Basis.from_scale(Vector3.ONE * 0.0022), to_world * (point as Vector3)))
				multi.set_instance_color(index, Color(0.1, 1.0, 0.2))
				index += 1
			var per_finger := {}
			for entry in nearest:
				var gap: float = entry["gap"]
				multi.set_instance_transform(index, Transform3D(Basis.from_scale(Vector3.ONE * 0.009), to_world * (entry["at"] as Vector3)))
				multi.set_instance_color(index, Color(0.1, 1.0, 0.2) if gap <= TOUCH_GAP else (Color(1.0, 0.9, 0.1) if gap <= GAP_SMALL else Color(1.0, 0.1, 0.1)))
				index += 1
				if not per_finger.has(entry["finger"]):
					per_finger[entry["finger"]] = ["-", "-", "-"]
				(per_finger[entry["finger"]] as Array)[entry["bone"] as int] = "%.1f(%d)" % [gap * 1000.0, entry["contacts"]]
			_contact_text = "
contact view (C): green = touching, yellow = gap up to 4 mm, red = more.  Gap in mm per bone (skin points touching):"
			for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
				if per_finger.has(finger):
					_contact_text += "
  %s  %s" % [finger, "   ".join(per_finger[finger])]
	return _contact_text


## The hand's skeleton as the IK left it: a line through the wrist and each finger's joints, a small cross at every joint.
func _draw_bones(hands: PlayerItemHands) -> void:
	var mesh := _bones_overlay.mesh as ImmediateMesh
	mesh.clear_surfaces()
	if not _show_bones or hands.modifier == null or hands.modifier.debug_hand_joints.is_empty():
		return
	mesh.surface_begin(Mesh.PRIMITIVE_LINES)
	for finger in hands.modifier.debug_hand_joints:
		var joints: PackedVector3Array = hands.modifier.debug_hand_joints[finger]
		var color: Color = FINGER_COLORS.get(finger, Color.WHITE)
		for i in range(joints.size() - 1):
			mesh.surface_set_color(color)
			mesh.surface_add_vertex(joints[i])
			mesh.surface_set_color(color)
			mesh.surface_add_vertex(joints[i + 1])
		for point in joints:
			for axis in [Vector3.RIGHT, Vector3.UP, Vector3.BACK]:
				mesh.surface_set_color(color)
				mesh.surface_add_vertex(point - axis * 0.004)
				mesh.surface_set_color(color)
				mesh.surface_add_vertex(point + axis * 0.004)
	mesh.surface_end()


var DEMO_ITEMS: Array[String] = ["apple", "stone", "metal_bar", "medikit"] ## (`--demo-items=metal_bar,apple`: only these, in this order)
var DEMO_PHASE := 260 ## physics frames per item: 30 idle, G, 150 held (`--demo-phase=600`: longer, for a video)
var _curl_last: Dictionary = {}
var _clip_last: Dictionary = {}
var _arm_last: Dictionary = {} ## the wrist and elbow of the last frame (the IK's result): a jump between two frames is a snap
var _arm_step_max := 0.0
var _arm_step_at := 0
var _curl_delta_max := 0.0
var _curl_accel_max := 0.0
var _curl_delta_prev: Dictionary = {}
var _demo_report: Array[String] = []


func _has_arg_prefix(prefix: String) -> bool:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with(prefix):
			return true
	return false


const ORBIT_START := 190 ## the demo frame the 360 degree orbit starts at: the reach and the grab are over
var _orbit_start_yaw := 0.0


func _auto_demo() -> void:
	var step_index := (_frame - 40) / DEMO_PHASE
	var step := step_index
	var t := (_frame - 40) % DEMO_PHASE
	if _frame < 40:
		return
	if step >= DEMO_ITEMS.size():
		print("GRAB_DEMO ", " | ".join(_demo_report))
		get_tree().quit()
		return
	var hands := player.item_hands
	if t == 0:
		_reset_item(DEMO_ITEMS[step])
		var pose: int = (load("res://items/%s.tres" % DEMO_ITEMS[step]) as Item).carry_pose
		_orbit_distance = (0.55 if pose == 0 else 1.0) * _view_scale
		_orbit_pitch = 0.2
		_orbit_yaw = 2.7 if pose == 0 else 1.7 # (a low carry is seen from the side: the pedestal is in the way from the front)
		_curl_last = {}
		_arm_last = {}
		_arm_step_max = 0.0
		_curl_delta_prev = {}
		_curl_delta_max = 0.0
		_curl_accel_max = 0.0
	elif t == 30:
		hands.pick_up(_pickup)
	elif t == 100 and "--clips" in OS.get_cmdline_user_args(): # (`--clips`: the authored clips alone, no teleport: the stone is swung, the apple is thrown)
		if DEMO_ITEMS[step] == "stone":
			hands.swing_carried()
		elif DEMO_ITEMS[step] == "apple" and not _has_arg_prefix("--clip-speed="): # (a slow throw would still be playing when the next item starts)
			player._look_pitch = 0.0
			hands.throw_carried()
	elif t == 120 and "--eat" in OS.get_cmdline_user_args() and DEMO_ITEMS[step] in ["apple", "medikit"]:
		hands.use_carried() # (`--eat`: the demo also eats the apple and uses the medikit)
	if "--orbit-360" in OS.get_cmdline_user_args() and t >= ORBIT_START: # (`--orbit-360`: once the item is held the camera makes one full turn round it, rising above it and sinking below it once, so it is seen from every side)
		if t == ORBIT_START:
			_orbit_start_yaw = _orbit_yaw
		var fraction := float(t - ORBIT_START) / float(maxi(DEMO_PHASE - ORBIT_START - 10, 1))
		_orbit_yaw = _orbit_start_yaw + minf(fraction, 1.0) * TAU
		_orbit_pitch = 0.15 + 0.65 * sin(minf(fraction, 1.0) * TAU)
	elif t > 30:
		_orbit_yaw += 0.003
	if "--clips" in OS.get_cmdline_user_args() and _final_poses.size() > 0 and (hands.mode == PlayerItemHands.Mode.CLIP_SWING or hands.mode == PlayerItemHands.Mode.CLIP_THROW or hands.mode == PlayerItemHands.Mode.RETURN):
		var hand_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
		var forearm_bone := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightForeArm"))
		var to_player := player.global_transform.affine_inverse() * player.skeleton.global_transform
		var hand_at: Vector3 = to_player * (player.skeleton.get_bone_global_pose(hand_bone).origin)
		if _clip_last.has("hand"):
			var jump := hand_at.distance_to(_clip_last["hand"] as Vector3)
			print("CLIP_STEP item=", DEMO_ITEMS[step_index], " t=", t, " mode=", PlayerItemHands.Mode.keys()[hands.mode], " step_mm=", snappedf(jump * 1000.0, 1.0), " hand=", hand_at.snappedf(0.01), " hips=", (to_player * player.skeleton.get_bone_global_pose(player.skeleton.find_bone(player.body.resolve_bone_name(&"Hips"))).origin).snappedf(0.01), " body_pos=", player.body.position.snappedf(0.01), " body_yaw=", snappedf(player.body.rotation.y, 0.01))
		_clip_last["hand"] = hand_at
	if t > 25 and hands.modifier != null:
		hands.modifier.record_bones = true
		var wrist = hands.modifier.debug_wrist.get(&"right")
		var elbow = hands.modifier.debug_bones.get(&"RightForeArm")
		if wrist != null and elbow != null:
			if _arm_last.has("wrist"):
				var jump := maxf((wrist as Vector3).distance_to(_arm_last["wrist"] as Vector3), (elbow as Vector3).distance_to(_arm_last["elbow"] as Vector3))
				if jump > _arm_step_max:
					_arm_step_max = jump
					_arm_step_at = t
				if jump > 0.04 and "--spike-debug" in OS.get_cmdline_user_args():
					print("ARM_JUMP item=", DEMO_ITEMS[step_index], " t=", t, " jump_mm=", snappedf(jump * 1000.0, 1.0), " mode=", hands.mode, " t=", snappedf(hands._t, 0.01))
			_arm_last["wrist"] = wrist
			_arm_last["elbow"] = elbow
	if t > 30 and hands.modifier != null: # (how much each finger's curl changes from one frame to the next, and how much that change changes: a jerk shows as a spike)
		for finger in hands.modifier._finger_curl:
			var curl: float = (hands.modifier._finger_curl[finger] as float) * hands.modifier._grip_amount # (what is applied to the bones)
			if _curl_last.has(finger):
				var delta := absf(curl - (_curl_last[finger] as float))
				if delta > 0.05 and "--spike-debug" in OS.get_cmdline_user_args():
					print("CURL_SPIKE item=", DEMO_ITEMS[step], " t=", t, " finger=", finger, " step=", snappedf(delta, 0.001), " curl=", snappedf(curl, 0.001), " amount=", snappedf(hands.modifier._grip_amount, 0.001), " mode=", hands.mode, " t=", snappedf(hands._t, 0.01))
				_curl_delta_max = maxf(_curl_delta_max, delta)
				if _curl_delta_prev.has(finger):
					_curl_accel_max = maxf(_curl_accel_max, absf(delta - (_curl_delta_prev[finger] as float)))
				_curl_delta_prev[finger] = delta
			_curl_last[finger] = curl
	if t == DEMO_PHASE - 1:
		var gaps := ""
		for finger in hands.modifier.debug_grip:
			gaps += " %s=%.1f" % [finger, (hands.modifier.debug_grip[finger] as float) * 1000.0]
		_demo_report.append("%s: carried=%s palm=%.1fmm gaps(mm)%s max_curl_step=%.4f max_curl_jerk=%.4f max_arm_step=%.0fmm@t%d" % [DEMO_ITEMS[step], hands.carried.id if hands.carried != null else "nothing", hands.modifier.debug_palm_gap * 1000.0, gaps, _curl_delta_max, _curl_accel_max, _arm_step_max * 1000.0, _arm_step_at])


## The right hand's own directions in the world, from the poses the IK left (and the rest pose for which side the palm is on): the palm's normal (out of the palm), the way the fingers point. Empty before the poses are kept.
func _hand_frame() -> Dictionary:
	if _final_poses.is_empty() or player == null:
		return {}
	var sk := player.skeleton
	var hand := sk.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var bases: Array[int] = []
	for finger in ["Index", "Middle", "Ring", "Pinky"]:
		bases.append(sk.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + "1"))))
	if hand < 0 or bases.has(-1) or not _final_poses.has(hand):
		return {}
	var rest_hand := sk.get_bone_global_rest(hand)
	var rest_normal := (sk.get_bone_global_rest(bases[0]).origin - rest_hand.origin).cross(sk.get_bone_global_rest(bases[3]).origin - rest_hand.origin).normalized()
	if rest_normal.dot(Vector3.DOWN) < 0.0:
		rest_normal = -rest_normal # (the palm side: the rest pose has the palms down, as the modifier's own `_palm_normal`)
	var final_hand: Transform3D = _final_poses[hand]
	var normal_local := rest_hand.basis.orthonormalized().inverse() * rest_normal
	var knuckles := Vector3.ZERO
	for base in bases:
		knuckles += (_final_poses[base] as Transform3D).origin * 0.25
	var to_world := sk.global_transform.basis
	return {"normal": (to_world * (final_hand.basis.orthonormalized() * normal_local)).normalized(), "fingers": (to_world * (knuckles - final_hand.origin)).normalized()}


func _hand_focus() -> Vector3:
	if player != null and player.item_hands != null and player.item_hands.carried == null and not _final_poses.is_empty(): # (an empty hand: look at its knuckles, as the IK left them)
		var knuckle := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightHandMiddle1"))
		if knuckle >= 0 and _final_poses.has(knuckle):
			return player.skeleton.global_transform * (_final_poses[knuckle] as Transform3D).origin
	var held_modifier := player.item_hands.modifier if player != null and player.item_hands != null else null
	if held_modifier != null and held_modifier._grip_center != Vector3.ZERO and player.item_hands.carried != null: # (a long item: look at where the hand holds it, not at the middle of it)
		return player.skeleton.global_transform * held_modifier._grip_center
	var model: Node3D = player.body._equipped_model # (the item as drawn: the bones read from a script are the animation's, before the IK)
	if model != null and is_instance_valid(model):
		return model.global_position
	var modifier := player.item_hands.modifier if player.item_hands != null else null
	var wrist = modifier.debug_wrist.get(&"right") if modifier != null else null
	if wrist != null:
		return wrist
	var skeleton := player.skeleton # (before the hand has done anything: the right hand bone as the animation has it)
	var bone := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	if bone >= 0:
		return skeleton.global_transform * skeleton.get_bone_global_pose(bone).origin
	return player.global_position + Vector3(0.1, 1.1, -0.3)


## The camera in the world: position, rotation in degrees (pitch, yaw, roll) and its place relative to the hand, as printed on the screen and with every shot.
func _camera_text() -> String:
	var position := _camera.global_position
	var rotation := _camera.global_rotation_degrees
	var to_hand := position - _hand_focus()
	return "
camera pos (%.2f, %.2f, %.2f)  rot (%.0f, %.0f, %.0f) deg  from the hand (%.2f, %.2f, %.2f) m, distance %.2f" % [position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, to_hand.x, to_hand.y, to_hand.z, to_hand.length()]


func _frame_camera(view: int) -> void:
	var keys := VIEWS.keys()
	var focus := _hand_focus()
	var scale := 1.0 if player.item_hands.carried == null or player.item_hands.carried.carry_pose == 0 else 1.7 # (a low carry: further back, the sleeve and the hip are in the way)
	var offset: Vector3 = (VIEWS[keys[view]] as Vector3) * scale * _view_scale
	var modifier := player.item_hands.modifier
	if str(keys[view]).begins_with("profile") and modifier != null and not modifier.debug_palm_world.is_empty(): # (looking across the palm: the fingers' arcs round the item are seen from the side)
		var palm_normal: Vector3 = modifier.debug_palm_world["normal"]
		var finger_dir: Vector3 = modifier.debug_palm_world["fingers"]
		var across := palm_normal.cross(finger_dir).normalized() * (1.0 if str(keys[view]) == "profile_a" else -1.0)
		offset = (across * 0.4 + palm_normal * 0.05) * _view_scale
	if offset.length_squared() < 0.0001 and not str(keys[view]).begins_with("hand_"):
		offset = Vector3(0.4, 0.05, 0.0) * _view_scale # (a profile view before the palm is known: from the side)
	var hand_frame := _hand_frame()
	if str(keys[view]).begins_with("photo_") and not hand_frame.is_empty(): # (the two views of a photographed fist: the back of the hand with the fingers pointing right, and the little-finger side with the fingers pointing up)
		var nrm: Vector3 = hand_frame["normal"]
		var fng: Vector3 = hand_frame["fingers"]
		var acr := nrm.cross(fng).normalized()
		var back := str(keys[view]) == "photo_back"
		var toward_eye := (-nrm) if back else acr
		var eye := focus + toward_eye * 0.34 * _view_scale
		var up_choice := -fng # (the camera's up on screen: the fingers point up in the photo; looking from the little-finger side the sign comes out the other way)
		if back:
			var z_axis := (eye - focus).normalized()
			up_choice = acr if acr.cross(z_axis).dot(fng) > 0.0 else -acr
		_camera.look_at_from_position(eye, focus, up_choice)
	elif str(keys[view]).begins_with("hand_") and not hand_frame.is_empty(): # (the six sides of the hand itself: along the palm's normal, the fingers and across, whatever way the arm points)
		var palm_n: Vector3 = hand_frame["normal"]
		var fingers_d: Vector3 = hand_frame["fingers"]
		var across_d := palm_n.cross(fingers_d).normalized()
		var side := str(keys[view]).substr(5)
		var direction := {"palm": palm_n, "back": -palm_n, "front": fingers_d, "wrist": -fingers_d, "thumb": -across_d, "pinky": across_d}[side] as Vector3
		var hand_up := fingers_d if side in ["palm", "back"] else palm_n
		var from := focus + direction * 0.32 * _view_scale
		_camera.look_at_from_position(from, focus, hand_up if absf(direction.normalized().dot(hand_up.normalized())) < 0.95 else Vector3.UP)
	else:
		_camera.look_at_from_position(focus + offset, focus, Vector3.UP if absf(offset.normalized().y) < 0.95 else Vector3.FORWARD)
	if _shots and (_phase_frame - SETTLE) % 6 == 4:
		await RenderingServer.frame_post_draw
		print("SHOT_CAMERA ", _items[_item_index], " ", keys[view], " ", _camera_text().strip_edges())
		get_viewport().get_texture().get_image().save_png("%s/%s_%s.png" % [_shot_dir, _items[_item_index], keys[view]])


## The carried item against the legs and the torso: points on the edges of its model's boxes (the corners and three points along each edge) against the thigh and the shin of both legs (capsules by the bone lines), m of
## clearance (negative = the item is inside the leg).
func _item_body_clearance(modifier: PlayerHandHoldIKModifier) -> float:
	var model: Node3D = player.body._equipped_model
	if model == null or not is_instance_valid(model):
		return INF
	var capsules: Array = []
	for side in ["Left", "Right"]:
		var hip = modifier.debug_bones.get(StringName(side + "UpLeg"))
		var knee = modifier.debug_bones.get(StringName(side + "Leg"))
		var foot = modifier.debug_bones.get(StringName(side + "Foot"))
		if hip != null and knee != null and foot != null:
			capsules.append([hip, knee, 0.085])
			capsules.append([knee, foot, 0.055])
	var hips = modifier.debug_bones.get(&"Hips")
	var chest = modifier.debug_bones.get(&"Spine2")
	var head = modifier.debug_bones.get(&"Head")
	if hips != null and chest != null and head != null: # (the torso: hips - chest - head, a body's half thickness)
		capsules.append([hips, chest, 0.12])
		capsules.append([chest, head, 0.09])
	var clearance := INF
	for node in model.find_children("*", "MeshInstance3D", true, false):
		var mesh_node := node as MeshInstance3D
		var box := mesh_node.get_aabb()
		var corners: Array[Vector3] = []
		for x in [0.0, 1.0]:
			for y in [0.0, 1.0]:
				for z in [0.0, 1.0]:
					corners.append(box.position + box.size * Vector3(x, y, z))
		var points: Array[Vector3] = []
		for a in corners:
			for b in corners:
				if a.distance_squared_to(b) > 0.0000001 and (a - b).abs().max_axis_index() >= 0:
					for t in [0.0, 0.33, 0.67, 1.0]:
						points.append(mesh_node.global_transform * a.lerp(b, t))
		for point in points:
			for capsule in capsules:
				var line: Vector3 = Geometry3D.get_closest_point_to_segment(point, capsule[0] as Vector3, capsule[1] as Vector3)
				var here := point.distance_to(line) - (capsule[2] as float)
				if here < clearance:
					clearance = here
					_leg_worst = "point %s capsule %s-%s r=%.3f" % [point.snappedf(0.01), (capsule[0] as Vector3).snappedf(0.01), (capsule[1] as Vector3).snappedf(0.01), capsule[2]]
	return clearance


## Prints what the skinned meshes under the skeleton are (to measure the skin itself).
func _inspect_meshes() -> void:
	for node in player.skeleton.get_children():
		if node is MeshInstance3D:
			var mesh_node := node as MeshInstance3D
			var info := "MESH %s class=%s surfaces=%d skin=%s visible=%s xform_identity=%s" % [mesh_node.name, mesh_node.mesh.get_class() if mesh_node.mesh != null else "none", mesh_node.mesh.get_surface_count() if mesh_node.mesh != null else 0, str(mesh_node.skin.get_bind_count()) if mesh_node.skin != null else "no skin", mesh_node.visible, mesh_node.transform.is_equal_approx(Transform3D.IDENTITY)]
			if mesh_node.mesh != null and mesh_node.mesh.get_surface_count() > 0:
				var arrays := mesh_node.mesh.surface_get_arrays(0)
				var bones = arrays[Mesh.ARRAY_BONES]
				var weights = arrays[Mesh.ARRAY_WEIGHTS]
				info += " verts=%d bones_arr=%s weights_arr=%s" % [(arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size(), str(bones.size()) if bones != null else "null", str(weights.size()) if weights != null else "null"]
			print(info)


# ---------------------------------------------------------------- the skin itself

var _hand_bone_set := {} ## bone index -> true: the right hand and everything under it
var _hand_vertices: Array = [] ## per vertex of the body mesh weighted mostly to the hand: [mesh-local position, [bone, bind pose, weight] x 4, the finger name of its heaviest bone]
var _final_poses := {} ## bone index -> the global pose as the skeleton left it (after the IK modifiers), kept by `skeleton_updated`
var _skin_ready := false


## Collects the body mesh's vertices that the right hand's bones move (weights >= 0.5): the real skin, not the bone lines.
## The grip slider at the bottom of the screen: extended (0) to closed (1). Touching it takes the grip by hand: an empty hand goes from fully extended to a fist, a hand that holds an item closes on it by that
## share; Z gives the grip back to the lab.
func _build_grip_slider(layer: CanvasLayer) -> void:
	_grip_label = Label.new()
	_grip_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_grip_label.add_theme_constant_override("outline_size", 6)
	_grip_label.anchor_left = 0.5
	_grip_label.anchor_right = 0.5
	_grip_label.anchor_top = 1.0
	_grip_label.anchor_bottom = 1.0
	_grip_label.offset_left = -260.0
	_grip_label.offset_right = 260.0
	_grip_label.offset_top = -90.0
	_grip_label.offset_bottom = -62.0
	_grip_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	layer.add_child(_grip_label)
	_grip_slider = HSlider.new()
	_grip_slider.min_value = 0.0
	_grip_slider.max_value = 1.0
	_grip_slider.step = 0.01
	_grip_slider.focus_mode = Control.FOCUS_NONE
	_grip_slider.anchor_left = 0.5
	_grip_slider.anchor_right = 0.5
	_grip_slider.anchor_top = 1.0
	_grip_slider.anchor_bottom = 1.0
	_grip_slider.offset_left = -260.0
	_grip_slider.offset_right = 260.0
	_grip_slider.offset_top = -56.0
	_grip_slider.offset_bottom = -30.0
	_grip_slider.drag_started.connect(func() -> void:
		_slider_drag = true
		_grip_manual = true)
	_grip_slider.drag_ended.connect(func(_changed: bool) -> void: _slider_drag = false)
	_grip_slider.value_changed.connect(func(_value: float) -> void: _grip_manual = true)
	layer.add_child(_grip_slider)


## The pickup slider (above the grip slider): the frames of the pickup, from the first frame of the reach to the last of the return. Dragging it takes the pickup by hand (it starts one if none runs, and starts
## again from the beginning when it is moved back from before the grab); Z gives it back to the clock.
func _build_pick_slider(layer: CanvasLayer) -> void:
	_pick_label = Label.new()
	_pick_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_pick_label.add_theme_constant_override("outline_size", 6)
	_pick_label.anchor_left = 0.5
	_pick_label.anchor_right = 0.5
	_pick_label.anchor_top = 1.0
	_pick_label.anchor_bottom = 1.0
	_pick_label.offset_left = -300.0
	_pick_label.offset_right = 300.0
	_pick_label.offset_top = -170.0
	_pick_label.offset_bottom = -142.0
	_pick_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	layer.add_child(_pick_label)
	_pick_slider = HSlider.new()
	_pick_slider.min_value = 0.0
	_pick_slider.max_value = 100.0
	_pick_slider.step = 1.0
	_pick_slider.focus_mode = Control.FOCUS_NONE
	_pick_slider.anchor_left = 0.5
	_pick_slider.anchor_right = 0.5
	_pick_slider.anchor_top = 1.0
	_pick_slider.anchor_bottom = 1.0
	_pick_slider.offset_left = -300.0
	_pick_slider.offset_right = 300.0
	_pick_slider.offset_top = -138.0
	_pick_slider.offset_bottom = -112.0
	_pick_slider.drag_started.connect(func() -> void:
		_pick_drag = true
		_scrub_pick_to(_pick_slider.value)) # (pressing the slider takes the pickup even when it stays at the same frame)
	_pick_slider.drag_ended.connect(func(_changed: bool) -> void: _pick_drag = false)
	_pick_slider.value_changed.connect(func(value: float) -> void:
		if _pick_drag:
			_scrub_pick_to(value)) # (only the user's drag takes the pickup: the slider following the clock does not)
	layer.add_child(_pick_slider)


func _scrub_pick_to(value: float) -> void:
	var hands := player.item_hands
	if hands == null or hands.modifier == null:
		return
	var wanted := value / PICK_FPS
	if not hands.scrub_active or hands.mode == PlayerItemHands.Mode.IDLE or (hands.carried != null and wanted < hands.pick_reach_duration()):
		_reset_item(_selected) # (a new pickup from its first frame: the item is back on the pedestal, the hand free)
		hands._end() # (the hands accept a new pickup only when they are not busy)
		hands.pick_up(_pickup)
	hands.scrub_active = true
	hands.scrub_time = wanted


func _update_pick_slider(hands: PlayerItemHands) -> void:
	if _pick_slider == null:
		return
	var total := hands.pick_total_duration() * PICK_FPS
	_pick_slider.max_value = roundf(total)
	var time := hands.pick_time()
	if not _pick_drag and time >= 0.0 and not hands.scrub_active:
		_pick_slider.set_value_no_signal(roundf(time * PICK_FPS)) # (the slider follows the pickup that runs by itself)
	var phase := "reach" if time >= 0.0 and time < hands.pick_reach_duration() else ("return" if time >= 0.0 else ("held" if hands.carried != null else "idle"))
	_pick_label.text = "pickup frame %d / %d  (%s, %s)    G starts one, drag to scrub, Z = automatic" % [int(_pick_slider.value), int(_pick_slider.max_value), phase, "by hand" if hands.scrub_active else "automatic"]


func _save_ui_shot() -> void:
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(_ui_shot_path)
	print("UI_SHOT saved ", _ui_shot_path, " ", _camera_text().strip_edges())
	var modifier := player.item_hands.modifier
	var gaps := ""
	for finger in modifier.debug_grip:
		gaps += " %s=%.1f" % [finger, (modifier.debug_grip[finger] as float) * 1000.0]
	var angles := ""
	for finger in modifier._finger_angles:
		angles += " %s=%s" % [finger, str((modifier._finger_angles[finger] as Array).map(func(x): return snappedf(rad_to_deg(x as float), 1.0)))]
	print("UI_SHOT deformation: ", _deform_text)
	print("UI_SHOT grip=%.2f real_shape=%s tip gaps (mm):%s | joint angles (deg):%s" % [modifier._grip_amount, str(modifier._surface_real), gaps, angles])
	get_tree().quit()


func _update_grip_slider(hands: PlayerItemHands) -> void:
	var modifier := hands.modifier
	if _grip_slider == null or modifier == null:
		return
	var holding := hands.carried != null
	if _deform_baseline.is_empty() and not "--deform-check" in OS.get_cmdline_user_args():
		modifier.close_amount = -1.0 # (the first two seconds the hand is held extended and measured: the slider waits)
		modifier.grip_scale = 1.0
		return
	if _grip_manual:
		modifier.close_amount = -1.0 if holding else _grip_slider.value * PlayerHandHoldIKModifier.CLOSE_LIMIT # (the slider at 1 is the most closed hand whose skin stays in range)
		modifier.grip_scale = _grip_slider.value if holding else 1.0
	else:
		modifier.close_amount = -1.0
		modifier.grip_scale = 1.0
		_grip_slider.set_value_no_signal(modifier._grip_amount if holding else 0.0) # (the slider follows the automatic grip)
	_grip_label.text = "grip: extended  <  %.2f  >  closed    (%s)" % [_grip_slider.value, ("by hand, Z = automatic" if _grip_manual else "automatic: drag the slider to take it") + (", on the item" if holding else ", empty hand")]


## P: three small views of the hand, always on, at the right of the screen: from above (the fingers point up the screen) and from both sides of the hand, each looking at the hand.
func _build_pips(layer: CanvasLayer) -> void:
	for i in 3:
		var container := SubViewportContainer.new()
		container.stretch = true
		container.mouse_filter = Control.MOUSE_FILTER_IGNORE
		container.anchor_left = 1.0
		container.anchor_right = 1.0
		container.offset_left = -PIP_SIZE.x - 12.0
		container.offset_right = -12.0
		container.offset_top = 12.0 + i * (PIP_SIZE.y + 30.0)
		container.offset_bottom = container.offset_top + PIP_SIZE.y
		var viewport := SubViewport.new()
		viewport.size = Vector2i(PIP_SIZE)
		viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		var camera := Camera3D.new()
		camera.fov = 32.0
		viewport.add_child(camera)
		container.add_child(viewport)
		layer.add_child(container)
		var caption := Label.new()
		caption.text = PIP_NAMES[i]
		caption.add_theme_color_override("font_outline_color", Color.BLACK)
		caption.add_theme_constant_override("outline_size", 6)
		caption.anchor_left = 1.0
		caption.anchor_right = 1.0
		caption.offset_left = -PIP_SIZE.x - 12.0
		caption.offset_right = -12.0
		caption.offset_top = container.offset_bottom
		caption.offset_bottom = container.offset_bottom + 26.0
		layer.add_child(caption)
		_pips.append([camera, container, caption])


func _update_pips() -> void:
	for pip in _pips:
		(pip[1] as Control).visible = _pips_on
		(pip[2] as Control).visible = _pips_on
	if not _pips_on or _pips.is_empty() or player.skeleton == null:
		return
	var skeleton := player.skeleton
	var bone := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	if bone < 0:
		return
	var hand_pose: Transform3D = _final_poses[bone] if _final_poses.has(bone) else skeleton.get_bone_global_pose(bone) # (the pose the skeleton left after the IK, like the main camera's hand)
	var hand_basis := skeleton.global_transform.basis * hand_pose.basis
	var fingers := hand_basis.y.normalized()
	var across := hand_basis.x.normalized() # (the two sides of the hand: the way across the palm and the way through it)
	var through := hand_basis.z.normalized()
	var distance := 0.32
	var model: Node = player.body._equipped_model
	var centre := _focus # (the same smoothed point the main camera looks at: the held item, or the hand)
	if model == null or not is_instance_valid(model):
		centre += fingers * 0.07 # (an empty hand: the wrist is where the main camera looks, the small views look at the middle of the hand)
	var views := [[Vector3.UP, fingers], [across, Vector3.UP], [through, Vector3.UP]]
	for i in mini(3, _pips.size()):
		var direction: Vector3 = views[i][0]
		var camera := _pips[i][0] as Camera3D
		if i > 0 and (centre + direction * distance - player.global_position).length() < (centre - direction * distance - player.global_position).length():
			direction = -direction # (the side away from the body)
		var up: Vector3 = views[i][1]
		if absf(direction.normalized().dot(up.normalized())) > 0.95:
			up = Vector3.FORWARD
		camera.look_at_from_position(centre + direction * distance, centre, up)


## What is drawn of the body: M hides everything, T leaves only the right forearm and hand (the clothes and the rest of the body are hidden), K paints the fingers.
func _apply_visibility() -> void:
	var model: Node = player.body._equipped_model
	for node in player.skeleton.get_children():
		if node is MeshInstance3D:
			var mesh_node := node as MeshInstance3D
			var held := model != null and is_instance_valid(model) and (node == model or model.is_ancestor_of(node))
			mesh_node.visible = held or (not _hide_skin and (not _torso_hidden or mesh_node.name == &"male_body"))
	_apply_finger_colors()


## K / `--finger-colors`: the body mesh is swapped for a copy whose vertices are coloured by the finger that moves them most (thumb red, index yellow, middle green, ring cyan, little finger purple, the rest of
## the hand white, the rest of the body dim), drawn with an unlit vertex-colour material, so which finger is which can be seen on the real skin. T: the copy keeps only the triangles of the right forearm and hand.
## Swapped back when both are off.
func _apply_finger_colors() -> void:
	var body_mesh := player.skeleton.get_node_or_null("male_body") as MeshInstance3D
	if body_mesh == null or body_mesh.skin == null:
		return
	if _body_original == null:
		_body_original = body_mesh.mesh
	if not _finger_colors and not _torso_hidden:
		body_mesh.mesh = _body_original
		body_mesh.material_override = null
		return
	var key := "%s_%s" % [_finger_colors, _torso_hidden]
	if not _body_meshes.has(key):
		_body_meshes[key] = _build_body_mesh(body_mesh, _finger_colors, _torso_hidden)
	if _painted_material == null:
		_painted_material = StandardMaterial3D.new()
		_painted_material.vertex_color_use_as_albedo = true
		_painted_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	body_mesh.mesh = _body_meshes[key]
	body_mesh.material_override = _painted_material if _finger_colors else null


func _build_body_mesh(body_mesh: MeshInstance3D, paint: bool, arm_only: bool) -> ArrayMesh:
	var skeleton := player.skeleton
	var skin := body_mesh.skin
	var source := _body_original as ArrayMesh
	var side := "Right"
	var bind_name: Array[String] = []
	for bind in skin.get_bind_count():
		var bone := skin.get_bind_bone(bind)
		bind_name.append(skeleton.get_bone_name(bone) if bone >= 0 else String(skin.get_bind_name(bind)))
	var copy := ArrayMesh.new()
	copy.blend_shape_mode = source.blend_shape_mode
	for shape in source.get_blend_shape_count():
		copy.add_blend_shape(source.get_blend_shape_name(shape))
	for surface in source.get_surface_count():
		var arrays := source.surface_get_arrays(surface)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var bones = arrays[Mesh.ARRAY_BONES]
		var weights = arrays[Mesh.ARRAY_WEIGHTS]
		var colors := PackedColorArray()
		colors.resize(vertices.size())
		var in_arm := PackedByteArray()
		in_arm.resize(vertices.size())
		var per_vertex: int = bones.size() / maxi(vertices.size(), 1)
		for v in vertices.size():
			var totals := {}
			var arm_weight := 0.0
			for k in per_vertex:
				var weight: float = weights[v * per_vertex + k]
				if weight <= 0.0:
					continue
				var name: String = bind_name[bones[v * per_vertex + k]]
				var key := ""
				if name.contains(side + "Hand") or name.contains(side + "ForeArm"):
					arm_weight += weight
				if name.contains(side + "Hand"):
					key = "Palm"
					for candidate in ["Thumb", "Index", "Middle", "Ring", "Pinky"]:
						if name.contains(candidate):
							key = candidate
				totals[key] = (totals.get(key, 0.0) as float) + weight
			in_arm[v] = 1 if arm_weight >= 0.5 else 0
			var best := ""
			var best_weight := 0.0
			for key in totals:
				if (totals[key] as float) > best_weight:
					best_weight = totals[key] as float
					best = key
			colors[v] = (FINGER_PAINT[best] as Color) if best != "" else Color(0.25, 0.2, 0.18)
		if paint:
			arrays[Mesh.ARRAY_COLOR] = colors
		if arm_only:
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
			var kept := PackedInt32Array()
			for t in range(0, indices.size() - 2, 3):
				if in_arm[indices[t]] == 1 and in_arm[indices[t + 1]] == 1 and in_arm[indices[t + 2]] == 1:
					kept.append(indices[t])
					kept.append(indices[t + 1])
					kept.append(indices[t + 2])
			arrays[Mesh.ARRAY_INDEX] = kept
		var shapes: Array = source.surface_get_blend_shape_arrays(surface)
		copy.add_surface_from_arrays(source.surface_get_primitive_type(surface), arrays, shapes)
		copy.surface_set_material(copy.get_surface_count() - 1, source.surface_get_material(surface))
	return copy


## `--clip-fingers`: prints the right hand's finger joint angles (the bend at the knuckle, the middle joint and the end joint, in degrees, measured in the plane each finger bends in) for the idle the
## body plays now and for the clips of the animation packs that hold something in the hand (a pistol, a sword, a shield, a carry), with the hand modifiers off, so the poses can be compared with the relaxed hand.
func _clip_fingers_report() -> void:
	var skeleton := player.skeleton
	var modifier := player.item_hands.modifier
	modifier.relax_scale = 0.0 # (the extended hand first: the 1.0 the deformation of every clip is compared with)
	for frame in 120:
		await get_tree().physics_frame
	_deform_baseline = _deform_ratios()
	modifier.active = false # (the animation's own fingers)
	var clips: Array[StringName] = [&"", &"Pistol_Idle", &"Pistol_Aim_Neutral", &"Sword_Idle", &"Idle_Shield", &"Walk_Carry", &"Spell_Simple_Idle"]
	for clip in clips:
		if clip != &"":
			player.body.play_debug_anim(clip, 0.0)
			for frame in 45:
				await get_tree().physics_frame
		else:
			for frame in 5:
				await get_tree().physics_frame
		var line := "CLIP_FINGERS %s" % ("(current idle)" if clip == &"" else String(clip))
		var normal := modifier._palm_normal(skeleton, &"right")
		var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
		for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
			var chain: Array[int] = []
			for joint in 4:
				var bone := skeleton.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
				if bone >= 0:
					chain.append(bone)
			var points: Array[Vector3] = [skeleton.get_bone_global_pose(hand).origin]
			for bone in chain:
				points.append(skeleton.get_bone_global_pose(bone).origin)
			if chain.size() == 3:
				points.append(modifier._virtual_tip(skeleton, chain))
			var axis := (points[2] - points[1]).normalized().cross(normal).normalized()
			var text := ""
			for joint in 3:
				text += "%.0f/" % rad_to_deg(modifier._hinge_angle(points[joint + 1] - points[joint], points[joint + 2] - points[joint + 1], axis))
			line += "  %s %s" % [finger, text]
		print(line)
		print("   deformation: ", _deform_line(_deform_metrics()))
	var relaxed := ""
	for finger in PlayerHandHoldIKModifier.RELAX_FLEXION:
		relaxed += "  %s " % finger
		for angle in PlayerHandHoldIKModifier.RELAX_FLEXION[finger]:
			relaxed += "%.0f/" % rad_to_deg(angle as float)
	print("CLIP_FINGERS (the relaxed hand's targets)", relaxed)
	get_tree().quit()


## How much each finger's skin has changed from its bound shape: for every skinned vertex of a finger, its distance to the segment of the bone that moves it most, now, divided by the same distance in the
## bind pose (1 = the same thickness; below 1 the skin has collapsed towards the bone, above 1 it has been stretched away). One value per vertex, in a fixed vertex order (the order does not depend on the pose).
func _deform_ratios() -> Dictionary:
	if not _skin_ready or _final_poses.is_empty():
		return {}
	var skeleton := player.skeleton
	if _deform_chains.is_empty():
		var bind_origin := {}
		for entry in _hand_vertices:
			for influence in entry[1]:
				bind_origin[influence[0]] = (influence[1] as Transform3D).affine_inverse().origin
		for finger in ["Thumb", "Index", "Middle", "Ring", "Pinky"]:
			var bones: Array[int] = []
			var rest := PackedVector3Array()
			for joint in 4:
				var bone := skeleton.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
				if bone >= 0:
					bones.append(bone)
					rest.append((bind_origin[bone] as Vector3) if bind_origin.has(bone) else skeleton.get_bone_global_rest(bone).origin) # (where the mesh was bound: the vertices are in that pose)
			_deform_chains[finger] = [bones, rest]
	var ratios := {}
	for entry in _hand_vertices:
		var finger: String = entry[2]
		if not _deform_chains.has(finger):
			continue
		var rest_chain: PackedVector3Array = _deform_chains[finger][1]
		var bones: Array = _deform_chains[finger][0]
		var rest_point: Vector3 = entry[0]
		var strongest := -1 # (the bone that moves this vertex most: it is measured against that bone's segment)
		var strongest_weight := 0.0
		for influence in entry[1]:
			if (influence[2] as float) > strongest_weight and bones.has(influence[0]):
				strongest_weight = influence[2] as float
				strongest = influence[0]
		if strongest < 0:
			continue
		var index := bones.find(strongest)
		var segment := index if index + 1 < bones.size() else index - 1
		if segment < 0:
			continue
		var rest_distance := rest_point.distance_to(Geometry3D.get_closest_point_to_segment(rest_point, rest_chain[segment], rest_chain[segment + 1]))
		if rest_distance < 0.004 or not _final_poses.has(bones[segment]) or not _final_poses.has(bones[segment + 1]):
			continue
		var skinned := Vector3.ZERO
		var weight_sum := 0.0
		for influence in entry[1]:
			var bone: int = influence[0]
			if not _final_poses.has(bone):
				continue
			skinned += ((_final_poses[bone] as Transform3D) * (influence[1] as Transform3D) * rest_point) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum < 0.5:
			continue
		var point := skinned / weight_sum
		var now_distance := point.distance_to(Geometry3D.get_closest_point_to_segment(point, (_final_poses[bones[segment]] as Transform3D).origin, (_final_poses[bones[segment + 1]] as Transform3D).origin))
		if not ratios.has(finger):
			ratios[finger] = []
		(ratios[finger] as Array).append(now_distance / rest_distance)
	return ratios


## The deformation of the hand as it is now against the fully extended hand (`_deform_baseline`, measured with every finger straight): per vertex now / extended. Per finger the lowest value, the 5th
## percentile, the highest and the share of vertices that went below 0.75 (collapsed) or above 1.35 (stretched). A finger with more than 3 % of them out of range, or one that collapsed below 0.5, is flagged.
func _deform_metrics() -> Dictionary:
	var ratios := _deform_ratios()
	if ratios.is_empty() or _deform_baseline.is_empty():
		return {}
	var result := {"fingers": {}, "deformed": false}
	for finger in ratios:
		var now: Array = ratios[finger]
		var base: Array = _deform_baseline.get(finger, [])
		if base.size() != now.size() or now.is_empty():
			continue
		var values := PackedFloat32Array()
		for i in now.size():
			values.append((now[i] as float) / maxf(base[i] as float, 0.05))
		values.sort()
		var count := values.size()
		var bad_count := 0
		for value in values:
			if value < 0.75 or value > 1.35:
				bad_count += 1
		var bad := float(bad_count) / maxf(count, 1.0)
		var flagged := bad > 0.03 or values[0] < 0.5
		(result["fingers"] as Dictionary)[finger] = {"min": values[0], "p5": values[int(count * 0.05)], "max": values[count - 1], "bad": bad, "flagged": flagged, "count": count}
		if flagged:
			result["deformed"] = true
	return result


func _deform_line(metrics: Dictionary) -> String:
	if metrics.is_empty():
		return "(no extended-hand measure yet)"
	var line := "DEFORMED" if metrics["deformed"] else "ok"
	for finger in metrics["fingers"]:
		var m: Dictionary = metrics["fingers"][finger]
		line += "  %s min %.2f p5 %.2f max %.2f bad %.0f%%%s" % [finger, m["min"], m["p5"], m["max"], (m["bad"] as float) * 100.0, " !" if m["flagged"] else ""]
	return line


## The deformation measure on screen (refreshed ten times a second). The first two seconds of the lab the hand is held fully extended and measured: that is the 1.0 the rest is compared with.
func _deform_hud() -> String:
	var modifier := player.item_hands.modifier if player != null and player.item_hands != null else null
	if modifier != null and _deform_baseline.is_empty() and _skin_ready and not "--deform-check" in OS.get_cmdline_user_args():
		_straight_frames += 1
		modifier.relax_scale = 0.0
		if _straight_frames >= 100:
			_deform_baseline = _deform_ratios()
			modifier.relax_scale = PlayerHandHoldIKModifier.RELAX_SCALE_DEFAULT
	if Engine.get_process_frames() % 6 == 0:
		_deform_text = _deform_line(_deform_metrics()) if not _deform_baseline.is_empty() else "measuring the extended hand..."
	return "\nhand deformation vs extended hand: " + _deform_text


## `--fist-profile=<file.json>`: the grip closed by hand to a fist, then the joints of the four fingers (knuckle, middle joint, end joint, tip) and the wrist written in the hand's own frame (mm: x along the fingers, y
## along the palm's normal, z across), for a drawing of the fist seen from the side.
func _fist_profile() -> void:
	var path := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--fist-profile="):
			path = arg.substr(15)
	_grip_manual = true
	_grip_slider.value = 1.0
	for frame in 240:
		await get_tree().physics_frame
	var modifier := player.item_hands.modifier
	var frame_dict := _hand_frame()
	var normal: Vector3 = frame_dict["normal"]
	var fingers: Vector3 = frame_dict["fingers"]
	var across := normal.cross(fingers).normalized()
	var sk := player.skeleton
	var world := sk.global_transform
	var hand := sk.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var origin: Vector3 = world * (_final_poses[hand] as Transform3D).origin
	var out := {"fingers": {}}
	for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
		var points := []
		for joint in 4:
			var bone := sk.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + str(joint + 1))))
			if bone < 0 or not _final_poses.has(bone):
				continue
			var at: Vector3 = world * (_final_poses[bone] as Transform3D).origin - origin
			points.append([snappedf(at.dot(fingers) * 1000.0, 0.1), snappedf(at.dot(normal) * 1000.0, 0.1), snappedf(at.dot(across) * 1000.0, 0.1)])
		var last := sk.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + "3")))
		var before := sk.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + "2")))
		if last >= 0 and before >= 0 and not sk.find_bone(player.body.resolve_bone_name(StringName("RightHand" + finger + "4"))) >= 0:
			var rest_last := sk.get_bone_global_rest(last)
			var local_offset := rest_last.basis.inverse() * ((rest_last.origin - sk.get_bone_global_rest(before).origin) * 0.7) # (the tip as the modifier takes it: a leaf bone is missing)
			var tip_at: Vector3 = world * ((_final_poses[last] as Transform3D).origin + (_final_poses[last] as Transform3D).basis * local_offset) - origin
			points.append([snappedf(tip_at.dot(fingers) * 1000.0, 0.1), snappedf(tip_at.dot(normal) * 1000.0, 0.1), snappedf(tip_at.dot(across) * 1000.0, 0.1)])
		(out["fingers"] as Dictionary)[finger] = points
	out["relief"] = modifier._fist_relief
	var file := FileAccess.open(path, FileAccess.WRITE)
	file.store_string(JSON.stringify(out))
	file.close()
	print("FIST_PROFILE written ", path)
	get_tree().quit()


## `--palm-check`: how far the fingers' skin goes into the palm: the empty hand closed by hand to 0.5, 0.75 and 1 of a fist, then holding each item. One `PALM_CHECK` line each (per digit: deepest mm / vertices deeper
## than 1 mm / than 3 mm); the check fails when any digit goes deeper than `PALM_CLIP_LIMIT`.
func _palm_check() -> void:
	var modifier := player.item_hands.modifier
	modifier.palm_check_on = true
	var failures: Array[String] = []
	var report := func(label: String) -> void:
		var clip: Dictionary = modifier.debug_palm_clip
		if clip.is_empty():
			print("PALM_CHECK %s: not measured" % label)
			return
		var text := ""
		var worst := 0.0
		for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
			var entry: Array = clip.get(finger, [0.0, 0, 0])
			text += "  %s %.1f/%d/%d" % [finger, entry[0], entry[1], entry[2]]
			if finger == "Thumb":
				text += " bones %s" % str(clip.get("Thumb_bones", []))
			worst = maxf(worst, entry[0] as float)
		var tf: Dictionary = clip.get("thumb_in_fingers", {})
		text += "  | thumb into the %s finger %.1f mm (%d vertices > 1.5 mm)" % [tf.get("finger", "-"), tf.get("deepest", 0.0), tf.get("count", 0)]
		text += " per thumb bone %s" % str(tf.get("per_bone", []))
		var tfb: Array = tf.get("per_bone", [0.0, 0.0, 0.0])
		if (tfb.size() == 3 and maxf(tfb[1] as float, tfb[2] as float) > THUMB_OVER_FINGER_LIMIT * 1000.0):
			failures.append("%s: the thumb is %.1f mm into a finger" % [label, maxf(tfb[1] as float, tfb[2] as float)])
		print("PALM_CHECK %s:%s  (palm vertices %d)" % [label, text, clip.get("palm_vertices", 0)])
		var cover: Dictionary = modifier.debug_coverage
		if not cover.is_empty():
			var line := ""
			var slices: Array = cover["slices"]
			var who: Array = cover["who"]
			for k in slices.size():
				line += " %s%.0f" % [(who[k] as String).substr(0, 2), (slices[k] as float) * 1000.0]
			print("COVERAGE surface map (a row per 8 mm along the handle, a character per 15 degrees round it; # touching, + within 8 mm, . farther):
" + "
".join(cover["map"] as Array))
			var palm_line := ""
			for g in cover["palm"] as Array:
				palm_line += " %s" % ("-" if (g as float) > 0.05 else "%.0f" % ((g as float) * 1000.0))
			print("COVERAGE_THUMB %s: nearest skin per thumb bone (mm) %s" % [label, str((cover["thumb_bones"] as Array).map(func(g): return snappedf((g as float) * 1000.0, 0.1)))])
			var cells_touch := 0
			var cells_near := 0
			for row in cover["map"] as Array:
				cells_touch += (row as String).count("#")
				cells_near += (row as String).count("+")
			print("COVERAGE_CELLS %s: touching %d, within 8 mm %d" % [label, cells_touch, cells_near])
			print("COVERAGE palm only per slice (mm):", palm_line)
			print("COVERAGE %s: %d of %d slices of 8 mm without contact (gap > 2 mm), the closest skin per slice (mm):%s" % [label, cover["bad"], slices.size(), line])
		if worst > PALM_CLIP_LIMIT * 1000.0:
			failures.append("%s: %.1f mm into the palm" % [label, worst])
	for amount in [0.5, 0.75, 1.0]:
		_grip_manual = true
		_grip_slider.value = amount # (the lab's own grip slider: it sets the hand's `close_amount` every frame)
		for frame in 90:
			await get_tree().physics_frame
		report.call("empty hand closed to %.2f of a fist" % amount)
		if amount == 1.0:
			var bone_text := ""
			for finger in ["Index", "Middle", "Ring", "Pinky"]:
				var pb: Array = modifier.debug_palm_clip.get(finger + "_bones", [])
				if pb.size() == 3:
					bone_text += "  %s middle bone %.1f end bone %.1f" % [finger, pb[1], pb[2]]
			print("PALM_CHECK deepest into the palm per bone (mm):", bone_text)
		if amount == 1.0: # (the joint angles the fist ends with: the fist's own, less what the palm took off)
			var angle_text := ""
			for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
				var fist: Array = PlayerHandHoldIKModifier.FIST_FLEXION[finger]
				var relief: Array = modifier._fist_relief.get(finger, [0.0, 0.0, 0.0])
				angle_text += "  %s %.0f/%.0f/%.0f" % [finger, rad_to_deg((fist[0] as float) - (relief[0] as float)), rad_to_deg((fist[1] as float) - (relief[1] as float)), rad_to_deg((fist[2] as float) - (relief[2] as float))]
			print("PALM_CHECK fist joint angles (knuckle/middle/end, degrees):", angle_text)
	_grip_manual = false
	for id in _items:
		if id == "none":
			continue
		_reset_item(id)
		for frame in 5:
			await get_tree().physics_frame
		player.item_hands.pick_up(_pickup)
		var waited := 0
		while player.item_hands.mode != PlayerItemHands.Mode.IDLE and waited < 1500:
			await get_tree().physics_frame
			waited += 1
		for frame in 240:
			await get_tree().physics_frame
		report.call("holding " + id)
	print("PALM_CHECK %s%s" % ["PASS" if failures.is_empty() else "FAIL ", "; ".join(failures)])
	get_tree().quit()


## `--clip-sweep` (headless ok): the hand's real skin against itself (`skin_clipping`: thumb in a finger, a finger in its neighbour, a finger in the palm) at every grip from extended to a fist (steps of
## `CLIP_SWEEP_STEP`) and all through picking up and holding each item. One `CLIP_SWEEP` line per step (the worst pair, then every pair deeper than 0.5 mm); fails when any pair goes deeper than `CLIP_SWEEP_LIMIT`.
func _clip_sweep() -> void:
	var modifier := player.item_hands.modifier
	modifier.skin_clip_on = true
	var failures: Array[String] = []
	var worst_of := func(into: Dictionary) -> void:
		var clip: Dictionary = modifier.debug_skin_clip
		for key in clip:
			if key == "worst" or key == "worst_pair" or (key as String).ends_with("@") or (key as String).ends_with("^"):
				continue
			if (clip[key] as float) > (into.get(key, 0.0) as float):
				into[key] = clip[key]
				into[key + "@"] = clip.get(key + "@", [])
	var report := func(label: String, seen: Dictionary) -> void:
		var worst := 0.0
		var worst_key := "-"
		var text := ""
		for key in seen:
			if (key as String).ends_with("@"):
				continue
			var depth: float = seen[key]
			if depth > worst:
				worst = depth
				worst_key = key
			if depth > 0.5:
				text += "  %s %.1f%s" % [key, depth, str(seen.get(key + "@", []))]
		print("CLIP_SWEEP %s: worst %s %.1f mm |%s" % [label, worst_key, worst, text])
		if worst > CLIP_SWEEP_LIMIT * 1000.0:
			failures.append("%s: %s %.1f mm" % [label, worst_key, worst])
	var amount := 0.0 if OS.get_environment("CLIPFROM") == "" else float(OS.get_environment("CLIPFROM")) # (CLIPFROM=0.7: only the closed end of the sweep, CLIPITEMS=0: no items, for quick tries)
	while amount <= 1.0001:
		_grip_manual = true
		_grip_slider.value = amount
		for frame in 60:
			await get_tree().physics_frame
		var seen := {}
		for frame in 30:
			await get_tree().physics_frame
			worst_of.call(seen)
		report.call("empty hand %.2f (index relief %s deg)" % [amount, str((modifier._fist_relief.get("Index", []) as Array).map(func(r): return snappedf(rad_to_deg(r as float), 1.0)))], seen)
		if amount > 0.95:
			print("FIST_THUMB %s gap %s" % [str(modifier.debug_fist_thumb), str(modifier.debug_fist_gap)])
		amount += CLIP_SWEEP_STEP
	_grip_slider.value = 0.0 # (the items are picked up by an open hand, as in the game)
	for frame in 60:
		await get_tree().physics_frame
	_grip_manual = false
	for id in (_items if OS.get_environment("CLIPITEMS") != "0" else []):
		if id == "none":
			continue
		_reset_item(id)
		for frame in 5:
			await get_tree().physics_frame
		player.item_hands.pick_up(_pickup)
		var seen := {}
		var waited := 0
		while player.item_hands.mode != PlayerItemHands.Mode.IDLE and waited < 1500:
			await get_tree().physics_frame
			worst_of.call(seen)
			waited += 1
			if OS.get_environment("CLIPTRACE") != "" and waited % 6 == 1:
				var c: Dictionary = modifier.debug_skin_clip
				print("CLIPTRACE %s pick w%d grip=%.2f TI=%.1f IT=%.1f idx_extra=%s spread_looks=%d mode=%d" % [id, waited, modifier._grip_amount, c.get("Thumb>Index", 0.0), c.get("Index>Thumb", 0.0), str(modifier._joint_extra.get("Index", [])), modifier._spread_checks, player.item_hands.mode])
		for frame in 240:
			await get_tree().physics_frame
			worst_of.call(seen)
			if OS.get_environment("CLIPTRACE") != "" and frame % 6 == 1:
				var c: Dictionary = modifier.debug_skin_clip
				print("CLIPTRACE %s f%d grip=%.2f TI=%.1f%s IT=%.1f%s idx_extra=%s spread_looks=%d mode=%d thumb_refining=%s shaft=%s thin=%s" % [id, frame, modifier._grip_amount, c.get("Thumb>Index", 0.0), str(c.get("Thumb>Index@", [])), c.get("Index>Thumb", 0.0), str(c.get("Index>Thumb@", [])), str(modifier._joint_extra.get("Index", [])), modifier._spread_checks, player.item_hands.mode, modifier._thumb_refining, modifier._thumb_on_shaft, str(modifier._shaft_thin)])
		var settled := {} # (the hand as it holds the item once the grip has settled: what is seen while it is carried)
		for frame in 60:
			await get_tree().physics_frame
			worst_of.call(settled)
		print("CLIP_SWEEP %s: fingers fanned out for their neighbours %s rad (grip %.2f, looks %d)" % [id, str(modifier._spread_extra), modifier._grip_amount, modifier._spread_checks])
		report.call("picking up " + id, seen)
		report.call("holding " + id, settled)
		if player.item_hands.can_swing() and player.item_hands.swing_carried(): # (a blow with it: the grip must hold through the swing)
			var swinging := {}
			for frame in 120:
				await get_tree().physics_frame
				worst_of.call(swinging)
			report.call("swinging " + id, swinging)
	print("CLIP_SWEEP %s%s" % ["PASS" if failures.is_empty() else "FAIL ", "; ".join(failures)])
	get_tree().quit()


const CLIP_SWEEP_STEP := 0.1 ## the grip steps of the clip sweep
const CLIP_SWEEP_LIMIT := 0.002 ## m: the deepest one part of the hand's skin may go into another
const THUMB_OVER_FINGER_LIMIT := 0.0095 ## m: the deepest the thumb's proximal and end bones may go into a finger (the thumb lies on the index in a fist: soft flesh)
const PALM_CLIP_LIMIT := 0.003 ## m: the deepest a finger's skin may go into the palm


## `--deform-check`: the extended hand is measured first (the 1.0), then the empty hand from fully extended to the relaxed pose (0.25, 0.5, 0.75, 1 of it) and the animation's own hand, one `DEFORM_CHECK`
## line each.
func _deform_check() -> void:
	var modifier := player.item_hands.modifier
	modifier.relax_scale = 0.0
	for frame in 120:
		await get_tree().physics_frame
	_deform_baseline = _deform_ratios()
	print("DEFORM_CHECK extended hand measured (%d vertices)" % (_deform_baseline.get("Index", []) as Array).size())
	if OS.get_environment("NATIVEDUMP") != "": # (real hand data for the native class's own test: the skin arrays, the poses, and what the script skins)
		modifier._ensure_hand_skin(player.skeleton)
		var dump := {"arrays": modifier.contact_arrays(), "poses": [], "expected": {}}
		for bone in player.skeleton.get_bone_count():
			(dump["poses"] as Array).append(player.skeleton.get_bone_global_pose(bone))
		for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
			var skin: Array = modifier.skinned_finger(player.skeleton, finger)
			(dump["expected"] as Dictionary)[finger] = {"positions": skin[0], "bones": skin[1]}
		var file := FileAccess.open(OS.get_environment("NATIVEDUMP"), FileAccess.WRITE)
		file.store_buffer(var_to_bytes(dump))
		file.close()
		print("NATIVEDUMP written: ", (dump["arrays"]["vertices"] as PackedVector3Array).size(), " vertices, ", (dump["poses"] as Array).size(), " bones")
	if "--native-check" in OS.get_cmdline_user_args(): # (the native hand-contact class against the script, on this hand: the same positions, and how long each takes)
		modifier._ensure_hand_skin(player.skeleton)
		if not modifier.has_native_contact():
			print("NATIVE_CHECK skipped: HandContactNative is not built or not loaded (scripts/build_native.sh, with the editor closed)")
		else:
			var worst := 0.0
			var same_bones := true
			for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
				var native_skin: Array = modifier.skinned_finger(player.skeleton, finger)
				var script_skin: Array = modifier.skinned_finger_script(player.skeleton, finger)
				var native_positions: PackedVector3Array = native_skin[0]
				var script_positions: PackedVector3Array = script_skin[0]
				if native_positions.size() != script_positions.size() or native_skin[1] != script_skin[1]:
					same_bones = false
					continue
				for i in native_positions.size():
					worst = maxf(worst, native_positions[i].distance_to(script_positions[i]))
			var t0 := Time.get_ticks_usec()
			for round in 20:
				for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
					modifier.skinned_finger(player.skeleton, finger)
			var native_us := (Time.get_ticks_usec() - t0) / 20
			t0 = Time.get_ticks_usec()
			for round in 20:
				for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
					modifier.skinned_finger_script(player.skeleton, finger)
			var script_us := (Time.get_ticks_usec() - t0) / 20
			print("NATIVE_CHECK %s: the hand's skin, native against script: worst difference %.2f um, same vertices and bones %s; %d us native, %d us script" % ["PASS" if worst < 0.00001 and same_bones else "FAIL", worst * 1000000.0, str(same_bones), native_us, script_us])
	if OS.get_environment("HANDPERF") != "": # (what one frame of the contact measure costs: skinning the hand vertices, and asking the item how far each is)
		modifier._ensure_hand_skin(player.skeleton)
		var skin_total := 0
		var vertex_count := 0
		var started := Time.get_ticks_usec()
		var points: Array[Vector3] = []
		for round in 20:
			for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
				for record in modifier._hand_skin.get(finger, []):
					var position := Vector3.ZERO
					var weight_sum := 0.0
					for influence in record[1]:
						position += (player.skeleton.get_bone_global_pose(influence[0] as int) * (influence[1] as Transform3D) * (record[0] as Vector3)) * (influence[2] as float)
						weight_sum += influence[2] as float
					if round == 0:
						points.append(position / maxf(weight_sum, 0.0001))
						vertex_count += 1
		skin_total = Time.get_ticks_usec() - started
		started = Time.get_ticks_usec()
		for round in 20:
			for point in points:
				modifier._surface(point, modifier._grip_center, modifier._grip_half_axis)
		var surface_total := Time.get_ticks_usec() - started
		print("HANDPERF vertices=", vertex_count, " skinning per pass=", skin_total / 20, " us, distance queries per pass=", surface_total / 20, " us (hold: no item in hand = stand-in)")
	if OS.get_environment("THUMBW") != "": # (the thumb's skin weights: for each thumb bone, the vertices it owns and which bones share them)
		modifier._ensure_hand_skin(player.skeleton)
		var by_joint := {}
		for record in modifier._hand_skin.get("Thumb", []):
			var joint: int = record[3]
			if not by_joint.has(joint):
				by_joint[joint] = {"n": 0, "share": {}, "top": 0.0}
			var entry: Dictionary = by_joint[joint]
			entry["n"] = (entry["n"] as int) + 1
			var top := 0.0
			for influence in record[1]:
				var bone_name := String(player.skeleton.get_bone_name(influence[0] as int)).replace("mixamorig:", "")
				(entry["share"] as Dictionary)[bone_name] = ((entry["share"] as Dictionary).get(bone_name, 0.0) as float) + (influence[2] as float)
				top = maxf(top, influence[2] as float)
			entry["top"] = (entry["top"] as float) + top
		var sk := player.skeleton # (by geometry: which segment of the rest thumb each vertex is nearest, and the weights it has there)
		var rest_points: Array[Vector3] = []
		for k in 4:
			rest_points.append(sk.get_bone_global_rest(sk.find_bone(player.body.resolve_bone_name(StringName("RightHandThumb" + str(k + 1))))).origin)
		var geo := {}
		for record in modifier._hand_skin.get("Thumb", []):
			var at := Vector3.ZERO
			var wsum := 0.0
			for influence in record[1]:
				at += (sk.get_bone_global_rest(influence[0] as int) * (influence[1] as Transform3D) * (record[0] as Vector3)) * (influence[2] as float)
				wsum += influence[2] as float
			at /= maxf(wsum, 0.0001)
			var best := 0
			var best_d := INF
			var best_t := 0.0
			for k in 3:
				var closest := Geometry3D.get_closest_point_to_segment(at, rest_points[k], rest_points[k + 1])
				if at.distance_to(closest) < best_d:
					best_d = at.distance_to(closest)
					best = k
					best_t = rest_points[k].distance_to(closest) / maxf(rest_points[k].distance_to(rest_points[k + 1]), 0.0001)
			if not geo.has(best):
				geo[best] = {"n": 0, "w": {}}
			(geo[best] as Dictionary)["n"] = ((geo[best] as Dictionary)["n"] as int) + 1
			for influence in record[1]:
				var nm := String(sk.get_bone_name(influence[0] as int)).replace("mixamorig_RightHand", "").replace("mixamorig_Right", "")
				var wd: Dictionary = (geo[best] as Dictionary)["w"]
				wd[nm] = (wd.get(nm, 0.0) as float) + (influence[2] as float)
		for seg in geo:
			var g: Dictionary = geo[seg]
			var txt := ""
			for nm in g["w"]:
				txt += " %s=%.2f" % [nm, (g["w"][nm] as float) / (g["n"] as int)]
			print("THUMBGEO segment %d (rest chain, nearest): %d vertices:%s" % [seg, g["n"], txt])
		var radii := [[], [], []]
		for record in modifier._hand_skin.get("Thumb", []):
			var at2 := Vector3.ZERO
			var ws2 := 0.0
			for influence in record[1]:
				at2 += (sk.get_bone_global_rest(influence[0] as int) * (influence[1] as Transform3D) * (record[0] as Vector3)) * (influence[2] as float)
				ws2 += influence[2] as float
			at2 /= maxf(ws2, 0.0001)
			var best2 := 0
			var best_d2 := INF
			for k in 3:
				var dd := at2.distance_to(Geometry3D.get_closest_point_to_segment(at2, rest_points[k], rest_points[k + 1]))
				if dd < best_d2:
					best_d2 = dd
					best2 = k
			(radii[best2] as Array).append(best_d2)
		for k in 3:
			var arr: Array = radii[k]
			arr.sort()
			if arr.size() > 4:
				print("THUMBRADIUS bone ", k, ": ", arr.size(), " vertices, median ", snappedf((arr[arr.size() / 2] as float) * 1000.0, 0.1), " mm, p90 ", snappedf((arr[int(arr.size() * 0.9)] as float) * 1000.0, 0.1), " mm, max ", snappedf((arr[arr.size() - 1] as float) * 1000.0, 0.1), " mm")
		print("THUMBGEO bone lengths: ", rest_points[0].distance_to(rest_points[1]), " ", rest_points[1].distance_to(rest_points[2]), " ", rest_points[2].distance_to(rest_points[3]))
		for joint in by_joint:
			var entry: Dictionary = by_joint[joint]
			var n: int = entry["n"]
			var text := ""
			for bone_name in entry["share"]:
				text += " %s=%.2f" % [bone_name, (entry["share"][bone_name] as float) / n]
			print("THUMBW joint %d: %d vertices, mean top weight %.2f, mean weight by bone:%s" % [joint, n, (entry["top"] as float) / n, text])
	for scale in [0.25, 0.5, 0.75, 1.0]:
		modifier.relax_scale = scale
		for frame in 120:
			await get_tree().physics_frame
		print("DEFORM_CHECK relaxed pose %.2f: %s" % [scale, _deform_line(_deform_metrics())])
	modifier.relax_scale = PlayerHandHoldIKModifier.RELAX_SCALE_DEFAULT
	var hands := player.item_hands
	for id in _items: # (the hand with each item taken and held: the same measure, the fingers closed on it)
		_reset_item(id)
		for frame in 5:
			await get_tree().physics_frame
		hands.pick_up(_pickup)
		var waited := 0
		while hands.mode != PlayerItemHands.Mode.IDLE and waited < 1500:
			await get_tree().physics_frame
			waited += 1
		for frame in 120:
			await get_tree().physics_frame
		print("DEFORM_CHECK holding %s: %s" % [id, _deform_line(_deform_metrics())])
	modifier.active = false # (the animation's own fingers)
	for frame in 10:
		await get_tree().physics_frame
	print("DEFORM_CHECK animation as it is: %s" % _deform_line(_deform_metrics()))
	get_tree().quit()


## `--reach-check`: for each item, the pickup is run frame by frame (reach only) and the real hand skin is measured against the item lying in the world: the smallest distance of any hand vertex to the item's
## surface over the reach (negative = the hand is inside the item), the frame it happens at and the finger it is. `REACH_CHECK` lines; FAIL when the hand ever goes more than 3 mm into the item.
func _reach_check() -> void:
	var hands := player.item_hands
	var failures: Array[String] = []
	for id in _items:
		_reset_item(id)
		for frame in 5:
			await get_tree().physics_frame
		var item: Item = _pickup.item
		hands.pick_up(_pickup)
		hands.scrub_active = true
		var reach_total := hands.pick_reach_duration()
		var collider: ItemCollider = null
		var worst := INF
		var worst_frame := -1
		var worst_finger := ""
		var bend_flex := 0.0 # (the wrist's bend over the reach, degrees: toward the palm positive, back of the hand negative; and sideways)
		var bend_side := 0.0
		var bend_flex_min := 0.0
		var arm_worst := Vector4.ZERO # (the upper arm's worst: behind the chest, above the horizontal, out to the side, across the chest; degrees. And the elbow's)
		for f in range(0, int(reach_total * 60.0), 2):
			hands.scrub_time = minf(float(f) / 60.0, reach_total - 0.001)
			for frame in 2:
				await get_tree().physics_frame
			if hands.mode != PlayerItemHands.Mode.REACH or _pickup == null or not is_instance_valid(_pickup):
				break
			var wrist_bend := _wrist_bend()
			var arm := _arm_angles()
			arm_worst = Vector4(maxf(arm_worst.x, arm.x), maxf(arm_worst.y, arm.y), maxf(arm_worst.z, arm.z), maxf(arm_worst.w, arm.w))
			if OS.get_environment("BENDLOG") != "":
				print("BEND ", id, " f=", f, " flex=", snappedf(wrist_bend.x, 1.0), " side=", snappedf(wrist_bend.y, 1.0))
			bend_flex = maxf(bend_flex, wrist_bend.x)
			bend_flex_min = minf(bend_flex_min, wrist_bend.x)
			if absf(wrist_bend.y) > absf(bend_side):
				bend_side = wrist_bend.y
			var model := hands.pickup_model(_pickup)
			if collider == null or collider.get_parent() != model: # (the item as it lies in the world: its own triangles, on the grip layer)
				collider = ItemCollider.build(model, StringName("world_" + id), item.grip_hull_inside, true)
				model.add_child(collider)
				collider.place(model.global_transform)
			var skeleton_to_world := player.skeleton.global_transform
			for entry in _hand_vertices:
				var skinned := Vector3.ZERO
				var weight_sum := 0.0
				for influence in entry[1]:
					var bone: int = influence[0]
					if not _final_poses.has(bone):
						continue
					skinned += ((_final_poses[bone] as Transform3D) * (influence[1] as Transform3D) * (entry[0] as Vector3)) * (influence[2] as float)
					weight_sum += influence[2] as float
				if weight_sum < 0.5:
					continue
				var point := skinned / weight_sum
				var distance := collider.signed_distance(skeleton_to_world * point)
				if distance < worst:
					worst = distance
					worst_frame = f
					worst_finger = entry[2]
		print("REACH_CHECK %s: closest hand skin to the item %.1f mm (frame %d, %s)" % [id, worst * 1000.0, worst_frame, worst_finger])
		print("REACH_CHECK %s: the upper arm over the reach: behind the chest up to %.0f deg (limit %.0f), above the horizontal up to %.0f deg (%.0f), out to the side up to %.0f deg (%.0f), across the chest up to %.0f deg (%.0f)" % [id, arm_worst.x, PlayerHandHoldIKModifier.ARM_BACK_MAX, arm_worst.y, PlayerHandHoldIKModifier.ARM_UP_MAX, arm_worst.z, PlayerHandHoldIKModifier.ARM_OUT_MAX, arm_worst.w, PlayerHandHoldIKModifier.ARM_ACROSS_MAX])
		if arm_worst.x > PlayerHandHoldIKModifier.ARM_BACK_MAX + 10.0 or arm_worst.y > PlayerHandHoldIKModifier.ARM_UP_MAX + 10.0 or arm_worst.z > PlayerHandHoldIKModifier.ARM_OUT_MAX + 10.0 or arm_worst.w > PlayerHandHoldIKModifier.ARM_ACROSS_MAX + 10.0:
			failures.append("%s: the shoulder goes past what a shoulder does" % id)
		print("REACH_CHECK %s: wrist bend over the reach: toward the palm up to %.0f deg, back of the hand up to %.0f deg, sideways up to %.0f deg" % [id, bend_flex, -bend_flex_min, absf(bend_side)])
		if worst < -0.003:
			failures.append("%s: the hand goes %.1f mm into it" % [id, -worst * 1000.0])
		if bend_flex > WRIST_FLEX_LIMIT or -bend_flex_min > WRIST_EXTEND_LIMIT or absf(bend_side) > WRIST_SIDE_LIMIT:
			print("REACH_CHECK WARN %s: the wrist bends past what a wrist does (an item lying along the line to the shoulder needs the body to turn)" % id)
		if bend_flex > WRIST_BREAK or -bend_flex_min > WRIST_BREAK or absf(bend_side) > WRIST_BREAK:
			failures.append("%s: the wrist is folded (%.0f deg)" % [id, maxf(absf(bend_side), maxf(bend_flex, -bend_flex_min))])
	hands.scrub_active = false
	print("REACH_CHECK %s%s" % ["PASS" if failures.is_empty() else "FAIL ", "; ".join(failures)])
	get_tree().quit()


## The right upper arm now, in the chest's own frame (the body's facing, bent and twisted as the chest is): degrees behind the front, above the horizontal, out to the side and across the chest (each zero when it is the other way).
func _arm_angles() -> Vector4:
	var skeleton := player.skeleton
	var shoulder_bone := skeleton.find_bone(player.body.resolve_bone_name(&"RightArm"))
	var elbow_bone := skeleton.find_bone(player.body.resolve_bone_name(&"RightForeArm"))
	var chest := skeleton.find_bone(player.body.resolve_bone_name(&"Spine2"))
	if shoulder_bone < 0 or elbow_bone < 0 or chest < 0 or not _final_poses.has(elbow_bone):
		return Vector4.ZERO
	var shoulder_pose := skeleton.get_bone_global_pose(shoulder_bone)
	var arm := ((_final_poses[elbow_bone] as Transform3D).origin - shoulder_pose.origin).normalized()
	var to_local := skeleton.global_transform.basis.orthonormalized().inverse()
	var forward_rest := (to_local * Vector3(-player.global_basis.z.x, 0.0, -player.global_basis.z.z)).normalized()
	var delta := skeleton.get_bone_global_pose(chest).basis.orthonormalized() * skeleton.get_bone_global_rest(chest).basis.orthonormalized().inverse()
	var front := (delta * forward_rest).normalized()
	var up := (delta * (to_local * Vector3.UP)).normalized()
	var right := front.cross(up).normalized()
	var behind := rad_to_deg(asin(clampf(-arm.dot(front), -1.0, 1.0)))
	var raised := rad_to_deg(asin(clampf(arm.dot(up), -1.0, 1.0)))
	var out := rad_to_deg(asin(clampf(arm.dot(right), -1.0, 1.0)))
	return Vector4(maxf(behind, 0.0), maxf(raised, 0.0), maxf(out, 0.0), maxf(-out, 0.0))


## `--walk-check`: the player starts away from the bar (in front, to each side and behind), at several yaws, and picks it up with the real approach (no scrub): the walk round to the side of the bar, then the reach. Per start: the wrist's worst sideways bend
## during the reach, the distance of the player from the stand point, and whether the item was taken. `WALK_CHECK` lines; FAIL when the wrist bends past 35 degrees or the pickup does not finish.
func _walk_check() -> void:
	var hands := player.item_hands
	var failures: Array[String] = []
	_reset_item("metal_bar")
	for frame in 5:
		await get_tree().physics_frame
	var home := player.global_position
	var home_yaw := player.rotation.y
	var starts := [Vector3(0.0, 0.0, 0.0), Vector3(1.0, 0.0, 0.3), Vector3(-1.0, 0.0, 0.3), Vector3(0.0, 0.0, 1.2), Vector3(0.7, 0.0, -0.4)]
	var index := 0
	for offset in starts:
		_reset_item("metal_bar")
		for frame in 5:
			await get_tree().physics_frame
		player.global_position = home + (offset as Vector3)
		player.velocity = Vector3.ZERO
		var item_at := _pickup.global_position
		var look := Vector3(item_at.x - player.global_position.x, 0.0, item_at.z - player.global_position.z)
		player.rotation.y = atan2(-look.x, -look.z) if look.length() > 0.05 else home_yaw
		player._look_yaw = 0.0
		for frame in 10:
			await get_tree().physics_frame
		hands.pick_up(_pickup)
		var worst_side := 0.0
		var worst_flex := 0.0
		var frames := 0
		var reached := false
		while hands.mode != PlayerItemHands.Mode.IDLE and frames < 1500:
			await get_tree().physics_frame
			frames += 1
			if OS.get_environment("WALKLOG") != "" and index == int(OS.get_environment("WALKLOG")) and frames % 15 == 0:
				print("WALK f=", frames, " pos=", player.global_position, " yaw_deg=", snappedf(rad_to_deg(player.rotation.y), 1.0), " approaching=", hands._approaching, " stand=", hands._stand_wanted, " stand_pt=", hands._stand_point, " stand_yaw=", snappedf(rad_to_deg(hands._stand_yaw), 1.0), " mode=", hands.mode, " vel=", snappedf(Vector2(player.velocity.x, player.velocity.z).length(), 0.01), " item=", _pickup.global_position if is_instance_valid(_pickup) else "-")
			if hands.mode == PlayerItemHands.Mode.REACH and not hands._approaching:
				reached = true
				var bend := _wrist_bend()
				if OS.get_environment("WALKLOG") != "" and index == int(OS.get_environment("WALKLOG")) and frames % 3 == 0:
					var sk := player.skeleton
					var xf := sk.global_transform
					print("WBEND f=", frames, " flex=", snappedf(bend.x, 1.0), " side=", snappedf(bend.y, 1.0), " elbow=", xf * (_final_poses[sk.find_bone(player.body.resolve_bone_name(&"RightForeArm"))] as Transform3D).origin, " wrist=", xf * (_final_poses[sk.find_bone(player.body.resolve_bone_name(&"RightHand"))] as Transform3D).origin, " shoulder=", hands._shoulder(), " mode=", hands.mode, " t=", snappedf(hands._t, 0.01))
				if hands._t >= 0.9 * PlayerItemHands.REACH_TIME * hands._slow(): # (the arm swings in from where it hung over the first part of the reach: the bend that counts is the one it takes the item with)
					worst_side = maxf(worst_side, absf(bend.y))
					worst_flex = maxf(worst_flex, absf(bend.x))
		var taken := hands.carried != null
		if OS.get_environment("HOLDLOG") != "":
			for held_frame in 360:
				await get_tree().physics_frame
				if held_frame % 60 == 0:
					var mod := hands.modifier
					print("HOLD f=", held_frame, " grip=", mod._grip_amount, " relax=", mod._relax_amount, " closure=", mod.item_closure, " radius=", mod.grip_radius, " closures=", mod._closures, " thumb_grip=", mod.debug_grip.get("Thumb"), " clip=", mod.debug_clip.get("Thumb"), " thumb_flex=", mod._thumb_flex, " done=", mod._finger_done, " weight=", mod.grip_weight, " enabled=", mod.grip_enabled, " scale=", mod.grip_scale, " mode=", hands.mode)
		print("WALK_CHECK start %d (%.1f, %.1f): took it %s after %d frames; wrist bend over the reach: sideways up to %.0f deg, toward the palm/back up to %.0f deg; player at %s" % [index, (offset as Vector3).x, (offset as Vector3).z, str(taken), frames, worst_side, worst_flex, str(player.global_position)])
		if not taken or not reached:
			failures.append("start %d: the bar was not taken" % index)
		elif worst_side > 35.0 or worst_flex > WRIST_FLEX_LIMIT:
			failures.append("start %d: the wrist bends %.0f deg" % [index, maxf(worst_side, worst_flex)])
		index += 1
	print("WALK_CHECK %s%s" % ["PASS" if failures.is_empty() else "FAIL ", "; ".join(failures)])
	get_tree().quit()


const WRIST_FLEX_LIMIT := 60.0 ## degrees a wrist bends toward the palm
const WRIST_EXTEND_LIMIT := 60.0 ## degrees it bends back
const WRIST_SIDE_LIMIT := 30.0 ## degrees it bends toward the thumb or the little finger
const WRIST_BREAK := 100.0 ## degrees: a wrist folded like this is a fault, not a reach that is awkward


## The wrist's bend now, as the pass left it: x toward the palm (positive) or back of the hand (negative), y sideways, both in degrees, between the forearm and the line from the wrist to the knuckles.
func _wrist_bend() -> Vector2:
	var skeleton := player.skeleton
	var points := {}
	for role in ["RightForeArm", "RightHand", "RightHandIndex1", "RightHandMiddle1", "RightHandRing1", "RightHandPinky1"]:
		var bone := skeleton.find_bone(player.body.resolve_bone_name(StringName(role)))
		if bone < 0 or not _final_poses.has(bone):
			return Vector2.ZERO
		points[role] = (_final_poses[bone] as Transform3D).origin
	var wrist: Vector3 = points["RightHand"]
	var forearm := (wrist - (points["RightForeArm"] as Vector3)).normalized()
	var knuckles: Vector3 = ((points["RightHandIndex1"] as Vector3) + (points["RightHandMiddle1"] as Vector3) + (points["RightHandRing1"] as Vector3) + (points["RightHandPinky1"] as Vector3)) * 0.25
	var fingers := (knuckles - wrist).normalized()
	var normal := ((points["RightHandPinky1"] as Vector3) - wrist).cross((points["RightHandIndex1"] as Vector3) - wrist).normalized() # (the palm's outward side: the right hand's pinky x index)
	if OS.get_environment("WRISTSIGN") == "-":
		normal = -normal
	var side := normal.cross(forearm).normalized()
	var flex := rad_to_deg(atan2(fingers.dot(normal), fingers.dot(forearm))) # (fingers going to the palm's side: a wrist bent toward the palm)
	var sideways := rad_to_deg(atan2(fingers.dot(side), fingers.dot(forearm)))
	return Vector2(flex, sideways)


## `--slider-test`: drives the pickup slider and the grip slider like a drag would (the pickup forward through the reach, the grab and the return, backwards across the grab, to the end, then back to the clock) and the
## grip slider on the held item, and checks the hand, the item and the phase at each step. One `SLIDER_TEST` line per check and a PASS / FAIL.
func _slider_test() -> void:
	var hands := player.item_hands
	var failures: Array[String] = []
	var expect := func(ok: bool, what: String) -> void:
		print("SLIDER_TEST ", "ok   " if ok else "FAIL ", what)
		if not ok:
			failures.append(what)
	var drag_to := func(frame: int) -> void: # (the user's drag: the value changes while the slider is held)
		_pick_slider.drag_started.emit()
		_pick_slider.value = frame
		_pick_slider.drag_ended.emit(true)
		for i in 5:
			await get_tree().physics_frame
	for i in 20:
		await get_tree().physics_frame
	expect.call(hands.mode == PlayerItemHands.Mode.IDLE and hands.carried == null and not hands.scrub_active, "at the start: no pickup running, hand empty (mode %s)" % PlayerItemHands.Mode.keys()[hands.mode])
	var total := int(roundf(hands.pick_total_duration() * PICK_FPS))
	var reach_end := int(roundf(hands.pick_reach_duration() * PICK_FPS))
	expect.call(int(_pick_slider.max_value) == total and total > 40, "the slider covers the whole pickup (%d frames, the grab at %d)" % [total, reach_end])
	# forward through the reach
	var wrist_before := INF
	var reached := true
	for frame in [0, 8, 16, 24, reach_end - 3]:
		await drag_to.call(frame)
		var pickup_here := _pickup != null and is_instance_valid(_pickup)
		expect.call(hands.scrub_active and hands.mode == PlayerItemHands.Mode.REACH and hands.carried == null and pickup_here, "frame %d: reaching, the item still on the pedestal (mode %s, carried %s)" % [frame, PlayerItemHands.Mode.keys()[hands.mode], str(hands.carried != null)])
		expect.call(absf(hands.pick_time() - float(frame) / PICK_FPS) < 0.03, "frame %d: the pickup clock is at %.3f s (wanted %.3f)" % [frame, hands.pick_time(), float(frame) / PICK_FPS])
		var wrist: Vector3 = hands.modifier.debug_wrist.get(&"right", Vector3.ZERO)
		var goal := hands._pickup_point() if pickup_here and hands._pickup != null else wrist
		var gap := wrist.distance_to(goal)
		if frame >= 8 and gap > wrist_before + 0.02:
			reached = false
		wrist_before = gap
		expect.call(is_finite(wrist.x) and is_finite(wrist.y) and is_finite(wrist.z), "frame %d: the wrist is a real position %s" % [frame, wrist.snappedf(0.01)])
	expect.call(reached, "the hand closes in on the item through the reach (it never moves away from it)")
	# across the grab
	for frame in [reach_end + 2, reach_end + 12, total - 1]:
		await drag_to.call(frame)
		expect.call(hands.scrub_active and hands.mode == PlayerItemHands.Mode.RETURN and hands.carried != null, "frame %d: returning with the item in the hand (mode %s, carried %s)" % [frame, PlayerItemHands.Mode.keys()[hands.mode], str(hands.carried != null)])
		expect.call(absf(hands.pick_time() - float(frame) / PICK_FPS) < 0.03, "frame %d: the pickup clock is at %.3f s (wanted %.3f)" % [frame, hands.pick_time(), float(frame) / PICK_FPS])
	# the fingers close on the item while the hand stays where it took it, then the hand lifts
	await drag_to.call(reach_end + 1)
	for i in 25:
		await get_tree().physics_frame # (the grip eases to where the slider has it)
	var wrist_a: Vector3 = hands.modifier.debug_wrist.get(&"right", Vector3.ZERO)
	var grip_a: float = hands.modifier._grip_amount
	await drag_to.call(reach_end + 14)
	for i in 25:
		await get_tree().physics_frame
	var wrist_b: Vector3 = hands.modifier.debug_wrist.get(&"right", Vector3.ZERO)
	var grip_b: float = hands.modifier._grip_amount
	expect.call(grip_b > grip_a + 0.3 and grip_b > 0.5, "after the grab the fingers close on the item (grip %.2f at the grab, %.2f 13 frames later)" % [grip_a, grip_b])
	expect.call(wrist_a.distance_to(wrist_b) < 0.03, "and the hand stays where it took the item meanwhile (moved %.1f cm)" % (wrist_a.distance_to(wrist_b) * 100.0))
	await drag_to.call(total - 1)
	var wrist_c: Vector3 = hands.modifier.debug_wrist.get(&"right", Vector3.ZERO)
	expect.call(wrist_b.distance_to(wrist_c) > 0.08, "then the hand lifts it (moved %.1f cm by the end)" % (wrist_b.distance_to(wrist_c) * 100.0))
	# backwards across the grab: the item goes back on the pedestal and the pickup starts again
	await drag_to.call(20)
	expect.call(hands.scrub_active and hands.mode == PlayerItemHands.Mode.REACH and hands.carried == null and _pickup != null and is_instance_valid(_pickup), "dragged back to frame 20: the item is back on the pedestal and the hand reaches again (mode %s, carried %s)" % [PlayerItemHands.Mode.keys()[hands.mode], str(hands.carried != null)])
	expect.call(player.inventory.count_of(load("res://items/%s.tres" % _selected)) == 0, "dragged back: the inventory has no %s (the pickup was undone)" % _selected)
	await drag_to.call(total - 1)
	expect.call(hands.mode == PlayerItemHands.Mode.RETURN and hands.carried != null, "forward again to the end: the item is in the hand")
	# G after the sliders: the pickup starts from its first frame and runs by itself
	var key := InputEventKey.new()
	key.keycode = KEY_G
	key.pressed = true
	await drag_to.call(30)
	_input(key)
	for i in 4:
		await get_tree().physics_frame
	expect.call(not hands.scrub_active and hands.mode == PlayerItemHands.Mode.REACH and hands.carried == null and hands.pick_time() < 0.15, "G after the slider: the pickup starts again from the beginning (mode %s, clock %.2f s, scrubbing %s)" % [PlayerItemHands.Mode.keys()[hands.mode], hands.pick_time(), str(hands.scrub_active)])
	for i in 600: # (a bar is walked round to first: longer than a plain pickup)
		await get_tree().physics_frame
		if hands.mode == PlayerItemHands.Mode.IDLE:
			break
	expect.call(hands.mode == PlayerItemHands.Mode.IDLE and hands.carried != null, "and it runs through to the item in the hand (mode %s)" % PlayerItemHands.Mode.keys()[hands.mode])
	await drag_to.call(total - 1)
	# back to the clock
	_grip_manual = false
	hands.scrub_active = false
	for i in 80:
		await get_tree().physics_frame
	expect.call(hands.mode == PlayerItemHands.Mode.IDLE and hands.carried != null, "Z: the pickup ends by itself, the item stays in the hand (mode %s)" % PlayerItemHands.Mode.keys()[hands.mode])
	# the grip slider on the held item
	var last_amount := -1.0
	for value in [0.0, 0.5, 1.0]:
		_grip_slider.set_value_no_signal(value)
		_grip_manual = true
		for i in 40:
			await get_tree().physics_frame
		var amount: float = hands.modifier._grip_amount
		expect.call(absf(amount - value) < 0.08, "grip slider %.1f: the grip is %.2f" % [value, amount])
		expect.call(amount >= last_amount - 0.01, "grip slider %.1f: the grip only grows as the slider does" % value)
		last_amount = amount
	_grip_manual = false
	print("SLIDER_TEST %s%s" % ["PASS" if failures.is_empty() else "FAIL ", "; ".join(failures)])
	get_tree().quit()


func _prepare_skin() -> void:
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var stack: Array[int] = [hand]
	while not stack.is_empty():
		var bone: int = stack.pop_back()
		_hand_bone_set[bone] = true
		for child in skeleton.get_bone_children(bone):
			stack.append(child)
	var body_mesh := skeleton.get_node_or_null("male_body") as MeshInstance3D
	if body_mesh == null or body_mesh.skin == null:
		return
	var skin := body_mesh.skin
	var bind_bone: Array[int] = []
	for bind in skin.get_bind_count():
		var bone := skin.get_bind_bone(bind)
		if bone < 0:
			bone = skeleton.find_bone(skin.get_bind_name(bind))
		bind_bone.append(bone)
	var arrays := (_body_original if _body_original != null else body_mesh.mesh).surface_get_arrays(0) # (the body as it is, not the copy the colours / the torso key draw)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var bones = arrays[Mesh.ARRAY_BONES]
	var weights = arrays[Mesh.ARRAY_WEIGHTS]
	var per_vertex: int = bones.size() / vertices.size()
	for v in vertices.size():
		var hand_weight := 0.0
		var heaviest := -1
		var heaviest_weight := 0.0
		var influences: Array = []
		for k in per_vertex:
			var bind: int = bones[v * per_vertex + k]
			var weight: float = weights[v * per_vertex + k]
			if weight <= 0.0:
				continue
			var bone: int = bind_bone[bind]
			influences.append([bone, skin.get_bind_pose(bind), weight])
			if _hand_bone_set.has(bone):
				hand_weight += weight
			if weight > heaviest_weight:
				heaviest_weight = weight
				heaviest = bone
		if hand_weight >= 0.5:
			var name := skeleton.get_bone_name(heaviest) if heaviest >= 0 else ""
			var finger := "Palm"
			for candidate in ["Thumb", "Index", "Middle", "Ring", "Pinky"]:
				if name.contains(candidate) and not name.contains("Metacarpal"): # (a metacarpal's skin is the palm's)
					finger = candidate
			_hand_vertices.append([vertices[v], influences, finger])
	if not skeleton.skeleton_updated.is_connected(_on_skeleton_updated):
		skeleton.skeleton_updated.connect(_on_skeleton_updated)
	_skin_ready = true


func _on_skeleton_updated() -> void:
	for bone in _hand_bone_set:
		_final_poses[bone] = player.skeleton.get_bone_global_pose(bone)
	var forearm := player.skeleton.find_bone(player.body.resolve_bone_name(&"RightForeArm")) # (for the wrist's bend)
	if forearm >= 0:
		_final_poses[forearm] = player.skeleton.get_bone_global_pose(forearm)


## The distance from every skinned vertex of the hand to the item's shape (a ball or a cylinder), minus its radius: the minimum (negative = skin inside the item), how many vertices are inside, how many are
## within 2 mm, and the minimum per finger. Positions are the skeleton's final pose, skinned on the CPU (the bind pose of each bone x its final pose, weighted).
const GRIP_AREA_MARGIN := 0.006 ## m: a touch of the item this far outside its grip area still counts as in it (the hand's skin lies on the area's surface)
const GRIP_AREA_SHARE := 0.8 ## the share of the hand's touches of an item that must be in its grip area


## Where the hand touches the item in its hand, against the item's grip area: the hand's skin points (skeleton space) within `GRIP_TOUCH` of the item's mesh, by the exact distance to its triangles (not the
## physics collider, whose distances outside the item are short), and how many of those are in the grip area (within `GRIP_AREA_MARGIN`). [in the area, touches]; empty without a grip area or a model.
func _grip_area_share(points: PackedVector3Array, parts: Array = []) -> Array:
	var item: Item = player.item_hands.carried
	var model: Node3D = player.body._equipped_model
	if item == null or item.grip_area == null or model == null or not is_instance_valid(model):
		return []
	var faces := PackedVector3Array()
	var bounds := AABB()
	for node in [model] + model.find_children("*", "MeshInstance3D", true, false):
		var mesh_node := node as MeshInstance3D
		if mesh_node == null or mesh_node.mesh == null:
			continue
		for vertex in mesh_node.mesh.get_faces():
			var world := mesh_node.global_transform * vertex
			bounds = AABB(world, Vector3.ZERO) if faces.is_empty() else bounds.expand(world)
			faces.append(world)
	bounds = bounds.grow(GRIP_TOUCH)
	var to_model := model.global_transform.affine_inverse()
	var model_scale := model.global_transform.basis.get_scale().x
	var touches := 0
	var in_area := 0
	var outside_lo := Vector3.INF
	var outside_hi := -Vector3.INF
	var outside_parts := {}
	var closest := INF
	var checked := 0
	for point_index in points.size():
		var point := points[point_index]
		var world := player.skeleton.global_transform * point
		if not bounds.has_point(world):
			continue
		var nearest := INF
		checked += 1
		for i in range(0, faces.size(), 3):
			nearest = minf(nearest, _triangle_distance(world, faces[i], faces[i + 1], faces[i + 2]))
			if nearest < GRIP_TOUCH:
				break
		closest = minf(closest, nearest)
		if nearest >= GRIP_TOUCH:
			continue
		touches += 1
		if item.grip_area.distance(to_model * world) * model_scale < maxf(GRIP_AREA_MARGIN, item.grip_area.touch_reach):
			in_area += 1
		else:
			var local := item.grip_area.transform.affine_inverse() * (to_model * world) # (in the area's own frame: y along the handle)
			outside_lo = outside_lo.min(local)
			outside_hi = outside_hi.max(local)
			if point_index < parts.size():
				outside_parts[parts[point_index]] = (outside_parts.get(parts[point_index], 0) as int) + 1
	if in_area < touches:
		print("GRIP_AREA_OUTSIDE %s: touches outside the area lie in the area's frame (model units, y along the handle) from %s to %s; the area: radius %.3f, half length %.3f; by part %s" % [item.id, str(outside_lo.snapped(Vector3.ONE * 0.001)), str(outside_hi.snapped(Vector3.ONE * 0.001)), item.grip_area.thickness(), item.grip_area.half_length(), str(outside_parts)])
	return [in_area, touches, closest, checked, points.size(), faces.size() / 3]


## The exact distance from a point to a triangle.
static func _triangle_distance(p: Vector3, a: Vector3, b: Vector3, c: Vector3) -> float:
	var normal := (b - a).cross(c - a)
	if normal.length_squared() > 1e-14:
		normal = normal.normalized()
		var q := p - normal * (p - a).dot(normal)
		if (b - a).cross(q - a).dot(normal) >= 0.0 and (c - b).cross(q - b).dot(normal) >= 0.0 and (a - c).cross(q - c).dot(normal) >= 0.0:
			return p.distance_to(q)
	return minf(p.distance_to(Geometry3D.get_closest_point_to_segment(p, a, b)), minf(p.distance_to(Geometry3D.get_closest_point_to_segment(p, b, c)), p.distance_to(Geometry3D.get_closest_point_to_segment(p, c, a))))


const GRIP_TOUCH := 0.002 ## m: a skin point this close to the item's mesh touches it


func _skin_distances(modifier: PlayerHandHoldIKModifier) -> Dictionary:
	if not _skin_ready or _final_poses.is_empty() or modifier.grip_radius <= 0.0:
		return {}
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var hand_pose: Transform3D = _final_poses[hand]
	var center := hand_pose * modifier.grip_local
	var half_axis := (hand_pose.basis.orthonormalized() * modifier.grip_axis_local) * modifier.grip_half_length if modifier.grip_axis_local != Vector3.ZERO else Vector3.ZERO
	var result := {"min": INF, "inside": 0, "near": 0, "total": _hand_vertices.size(), "per_finger": {}, "nears": {}}
	var skin_points := PackedVector3Array() # (the skinned points, for the grip area's check)
	var skin_parts: Array = [] # (the hand part each of them belongs to)
	for entry in _hand_vertices:
		var skinned := Vector3.ZERO
		var weight_sum := 0.0
		for influence in entry[1]:
			var bone: int = influence[0]
			if not _final_poses.has(bone):
				continue # (a bone outside the hand's subtree: the arm, not posed by the grip: its weight is small by the >= 0.5 rule)
			skinned += ((_final_poses[bone] as Transform3D) * (influence[1] as Transform3D) * (entry[0] as Vector3)) * (influence[2] as float)
			weight_sum += influence[2] as float
		if weight_sum < 0.5:
			continue
		var point := skinned / weight_sum # (skeleton space, like the item's centre above)
		skin_points.append(point)
		skin_parts.append(entry[2])
		var distance := modifier._surface(point, center, half_axis) # (the item's real surface when the fingers closed on it, else the stand-in)
		result["min"] = minf(result["min"] as float, distance)
		if distance < 0.0:
			result["inside"] = (result["inside"] as int) + 1
		if distance < 0.002:
			result["near"] = (result["near"] as int) + 1
		if distance < 0.02: # (the parts of the hand that are near the item: how close the typical one is says whether it lies on the item or hovers over it)
			var nears: Dictionary = result["nears"]
			if not nears.has(entry[2]):
				nears[entry[2]] = []
			(nears[entry[2]] as Array).append(distance)
		var per_finger: Dictionary = result["per_finger"]
		per_finger[entry[2]] = minf(per_finger.get(entry[2], INF) as float, distance)
	result["points"] = skin_points
	result["parts"] = skin_parts
	return result


func _skin_calibrate() -> void:
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var raw := Vector3.ZERO
	var rest_skinned := Vector3.ZERO
	var posed := Vector3.ZERO
	var worst_rest_error := 0.0
	var count := 0
	for entry in _hand_vertices:
		var rest_p := Vector3.ZERO
		var posed_p := Vector3.ZERO
		var ws := 0.0
		for influence in entry[1]:
			var bone: int = influence[0]
			rest_p += (skeleton.get_bone_global_rest(bone) * (influence[1] as Transform3D) * (entry[0] as Vector3)) * (influence[2] as float)
			if _final_poses.has(bone):
				posed_p += ((_final_poses[bone] as Transform3D) * (influence[1] as Transform3D) * (entry[0] as Vector3)) * (influence[2] as float)
				ws += influence[2] as float
		raw += entry[0] as Vector3
		rest_skinned += rest_p
		posed += posed_p / maxf(ws, 0.001)
		worst_rest_error = maxf(worst_rest_error, rest_p.distance_to(entry[0] as Vector3))
		count += 1
	print("SKIN_CAL count=", count, " raw_centroid=", (raw / count).snappedf(0.001), " rest_skinned_centroid=", (rest_skinned / count).snappedf(0.001), " worst_rest_error=", snappedf(worst_rest_error, 0.0001), " posed_centroid=", (posed / count).snappedf(0.001), " hand_final_origin=", (_final_poses[hand] as Transform3D).origin.snappedf(0.001), " hand_rest_origin=", skeleton.get_bone_global_rest(hand).origin.snappedf(0.001), " skeleton_scale=", skeleton.global_transform.basis.get_scale().snappedf(0.001))


## The real thickness of the hand: per finger, how far its skin is from its bone line (rest pose; the 90th percentile and the largest), and how high the palm's skin stands above the plane of the wrist and
## the finger bases. Run `--skin-radii` and put the numbers into `PlayerHandHoldIKModifier.FINGER_RADIUS` / `PALM_SKIN`.
func _skin_radii() -> void:
	var skeleton := player.skeleton
	var hand := skeleton.find_bone(player.body.resolve_bone_name(&"RightHand"))
	var rest := func(bone_name: String) -> Vector3: return skeleton.get_bone_global_rest(skeleton.find_bone(player.body.resolve_bone_name(StringName(bone_name)))).origin
	var wrist: Vector3 = skeleton.get_bone_global_rest(hand).origin
	var chains := {}
	for finger in ["Thumb", "Index", "Middle", "Ring", "Pinky"]:
		var points: Array[Vector3] = [wrist]
		for joint in 3:
			points.append(rest.call("RightHand%s%d" % [finger, joint + 1]) as Vector3)
		points.append(points[3] + (points[3] - points[2]) * 0.7)
		chains[finger] = points
	var distances := {}
	var palm_heights: Array[float] = []
	var knuckles: Vector3 = ((rest.call("RightHandIndex1") as Vector3) + (rest.call("RightHandMiddle1") as Vector3) + (rest.call("RightHandRing1") as Vector3) + (rest.call("RightHandPinky1") as Vector3)) * 0.25
	var normal := ((rest.call("RightHandIndex1") as Vector3) - wrist).cross((rest.call("RightHandPinky1") as Vector3) - wrist).normalized()
	if normal.dot(Vector3.DOWN) < 0.0:
		normal = -normal
	for entry in _hand_vertices:
		var v: Vector3 = entry[0]
		var finger: String = entry[2]
		if finger == "Palm":
			palm_heights.append((v - (wrist + knuckles) * 0.5).dot(normal))
			continue
		var points: Array[Vector3] = chains[finger]
		var nearest := INF
		for k in points.size() - 1:
			nearest = minf(nearest, v.distance_to(Geometry3D.get_closest_point_to_segment(v, points[k], points[k + 1])))
		if not distances.has(finger):
			distances[finger] = []
		(distances[finger] as Array).append(nearest)
	for finger in distances:
		var list: Array = distances[finger]
		list.sort()
		print("SKIN_RADIUS %s: n=%d median=%.1fmm p90=%.1fmm max=%.1fmm" % [finger, list.size(), (list[list.size() / 2] as float) * 1000.0, (list[int(list.size() * 0.9)] as float) * 1000.0, (list[list.size() - 1] as float) * 1000.0])
	palm_heights.sort()
	print("SKIN_PALM n=%d heights(mm): min=%.1f median=%.1f p90=%.1f max=%.1f (above the wrist-knuckle plane, along the palm normal)" % [palm_heights.size(), palm_heights[0] * 1000.0, palm_heights[palm_heights.size() / 2] * 1000.0, palm_heights[int(palm_heights.size() * 0.9)] * 1000.0, palm_heights[palm_heights.size() - 1] * 1000.0])


func _measure() -> void:
	var modifier := player.item_hands.modifier
	var item := player.item_hands.carried
	var line := "%s:" % _items[_item_index]
	if item == null:
		return
	if not _skin_ready:
		_prepare_skin()
	if _item_index == 0 and "--skin-calibrate" in OS.get_cmdline_user_args():
		_skin_calibrate()
	if _item_index == 0 and "--skin-radii" in OS.get_cmdline_user_args():
		_skin_radii()
	var skin_result := _skin_distances(modifier)
	if not skin_result.is_empty():
		var per_finger := ""
		for finger in ["Thumb", "Index", "Middle", "Ring", "Pinky", "Palm"]:
			if (skin_result["per_finger"] as Dictionary).has(finger):
				per_finger += " %s=%.1f" % [finger, ((skin_result["per_finger"] as Dictionary)[finger] as float) * 1000.0]
		if not _no_grip:
			if (skin_result["min"] as float) < SKIN_MIN:
				_failures.append("%s the hand's skin is %.1f mm inside the item" % [_items[_item_index], -(skin_result["min"] as float) * 1000.0])
			for finger in ["Index", "Middle", "Ring", "Pinky"]:
				var gap: float = (skin_result["per_finger"] as Dictionary).get(finger, 1.0)
				if gap > SKIN_TOUCH:
					_failures.append("%s %s skin is %.1f mm from the item (not touching)" % [_items[_item_index], finger, gap * 1000.0])
			var share := _grip_area_share(skin_result["points"] as PackedVector3Array, skin_result.get("parts", []) as Array)
			skin_result["area_text"] = "" if share.is_empty() else " grip_area=%d/%d touches (nearest skin %.1f mm, %d of %d skin points near the model, %d triangles)" % [share[0], share[1], (share[2] as float) * 1000.0, share[3], share[4], share[5]]
			if not share.is_empty() and (share[1] as int) > 0 and float(share[0] as int) / float(share[1] as int) < GRIP_AREA_SHARE:
				skin_result["area_text"] += " (OUTSIDE ITS GRIP AREA)"
				_failures.append("%s only %d of the hand's %d touches are in its grip area" % [_items[_item_index], share[0], share[1]])
		var spread_text := ""
		for part in (skin_result["nears"] as Dictionary):
			var values: Array = (skin_result["nears"] as Dictionary)[part]
			values.sort()
			spread_text += " %s:%d/median %.1f/p90 %.1f" % [part, values.size(), (values[values.size() / 2] as float) * 1000.0, (values[int(values.size() * 0.9)] as float) * 1000.0]
		line += " HOVER(parts within 2 cm of the item: count/median mm/p90 mm;%s)" % spread_text
		line += " SKIN(min=%.1fmm inside=%d near=%d of %d;%s)" % [(skin_result["min"] as float) * 1000.0, skin_result["inside"], skin_result["near"], skin_result["total"], per_finger]
		line += skin_result.get("area_text", "") as String
		var seg_text := ""
		for finger in ["Index", "Middle", "Ring", "Pinky", "Thumb"]:
			var near: Array = modifier.debug_seg_skin.get(finger, [])
			if near.size() == 3:
				seg_text += " %s=%s/%s/%s" % [finger, "-" if (near[0] as float) == INF else "%.1f" % ((near[0] as float) * 1000.0), "-" if (near[1] as float) == INF else "%.1f" % ((near[1] as float) * 1000.0), "-" if (near[2] as float) == INF else "%.1f" % ((near[2] as float) * 1000.0)]
		line += " BONES(skin gap to the mesh per bone, mm:%s)" % seg_text
		line += " EXTRA(%s thumb %s) CUP(%s)" % [str(modifier._joint_extra), str(modifier._thumb_flex), str(modifier._cup)]
		line += " META(%s)" % str(modifier.debug_meta)
	var leg_clearance := _item_body_clearance(modifier)
	line += " body_clear=%.1fmm [%s]" % [leg_clearance * 1000.0, _leg_worst]
	if leg_clearance < LEG_MIN:
		_failures.append("%s inside the body by %.1f mm" % [_items[_item_index], -leg_clearance * 1000.0])
	line += " palm=%.1fmm ideal_held=(%.3f, %.3f, %.3f)" % [modifier.debug_palm_gap * 1000.0, modifier.debug_ideal_local.x, modifier.debug_ideal_local.y, modifier.debug_ideal_local.z]
	line += " joints(shoulder %s elbow %s wrist %s target %s)" % [(modifier.debug_bones.get(&"RightArm", Vector3.ZERO) as Vector3).snappedf(0.01), (modifier.debug_bones.get(&"RightForeArm", Vector3.ZERO) as Vector3).snappedf(0.01), (modifier.debug_wrist.get(&"right", Vector3.ZERO) as Vector3).snappedf(0.01), player.item_hands._carry_point().snappedf(0.01)]
	var dirs: Dictionary = modifier.debug_palm_world
	if not dirs.is_empty():
		line += " dirs(normal %s, fingers %s, forearm %s)" % [(dirs["normal"] as Vector3).snappedf(0.01), (dirs["fingers"] as Vector3).snappedf(0.01), (dirs["forearm"] as Vector3).snappedf(0.01)]
	for finger in FLEXION_MAX: # (the angle between successive bones of each finger: wrist - knuckle - middle - end - tip)
		var joints: PackedVector3Array = modifier.debug_hand_joints.get(finger, PackedVector3Array())
		if joints.size() < 4:
			continue
		var limits: Array = FLEXION_MAX[finger]
		var text := ""
		for k in mini(joints.size() - 2, 3):
			var angle := rad_to_deg((joints[k + 1] - joints[k]).angle_to(joints[k + 2] - joints[k + 1]))
			text += "%.0f/" % angle
			if angle > (limits[k] as float):
				_failures.append("%s %s joint %d bends %.0f degrees (a hand's limit %.0f)" % [_items[_item_index], finger, k, angle, limits[k]])
		line += " flex_%s=%s%s" % [finger, text, str((modifier.debug_bends.get(finger, []) as Array).map(func(v): return snappedf(v as float, 1.0)))]
		line += " near_%s=%s" % [finger, str((modifier.debug_seg_skin.get(finger, []) as Array).map(func(v): return snappedf((v as float) * 1000.0, 0.1)))]
		line += " extra_%s=%s%s/%d" % [finger, str((modifier._joint_extra.get(finger, []) as Array).map(func(v): return snappedf(v as float, 0.01))), str((modifier._joint_blocked.get(finger, []) as Array).map(func(v): return 1 if v else 0)), modifier._joint_stage.get(finger, -1)]
	for finger in modifier.debug_clip:
		var clip: float = modifier.debug_clip[finger]
		line += " clip_%s=%.1fmm" % [finger, clip * 1000.0]
	for finger in modifier.debug_segments:
		var gaps: Array = modifier.debug_segments[finger]
		line += " seg_%s=%.0f/%.0f/%.0fmm" % [finger, (gaps[0] as float) * 1000.0, (gaps[1] as float) * 1000.0, (gaps[2] as float) * 1000.0]
	modifier.contact_view_touch = TOUCH_GAP # (the skin report is made from now on; the next check of this item reads it)
	var skin_gaps := {}
	for entry in (modifier.debug_contacts.get("nearest", []) as Array):
		var list: Array = skin_gaps.get(entry["finger"], [INF, INF, INF])
		list[entry["bone"] as int] = entry["gap"]
		skin_gaps[entry["finger"]] = list
	for finger in skin_gaps:
		var list: Array = skin_gaps[finger]
		line += " skin_%s=%.1f/%.1f/%.1fmm" % [finger, (list[0] as float) * 1000.0, (list[1] as float) * 1000.0, (list[2] as float) * 1000.0]
	for finger in modifier.debug_tip_up:
		line += " up_%s=%.0fmm" % [finger, (modifier.debug_tip_up[finger] as float) * 1000.0]
	for finger in modifier.debug_grip:
		var gap: float = modifier.debug_touch.get(finger, 1.0) as float # (the finger's skin to the item's surface at the finger's nearest point)
		line += " %s=%.1fmm" % [finger, gap * 1000.0]
	_results.append(line)


func _finish() -> void:
	print("GRAB_CHECK %s | %s | %s" % ["PASS" if _failures.is_empty() else "FAIL", "; ".join(_failures), " | ".join(_results)])
	if _check or _shots:
		get_tree().quit()

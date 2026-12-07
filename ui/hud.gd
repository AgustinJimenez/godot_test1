extends CanvasLayer
## HUD: interaction prompt, stamina bar, toast messages, note reader and
## the inventory screen. Overlays pause the tree; the HUD itself runs with
## PROCESS_MODE_ALWAYS so it can close them.

const ITEM_PICKUP_SCENE := preload("res://levels/props/item_pickup.tscn")
const GAMEPLAY_ITEMS: ItemCatalog = preload("res://items/gameplay_items.tres")
const ITEM_GROUP_ORDER: Array[int] = [
	Item.Kind.WEAPON,
	Item.Kind.CONSUMABLE,
	Item.Kind.AMMO,
	Item.Kind.KEY,
	Item.Kind.MISC,
]
const ITEM_GROUP_NAMES: Dictionary[int, String] = {
	Item.Kind.WEAPON: "WEAPONS",
	Item.Kind.CONSUMABLE: "CONSUMABLES",
	Item.Kind.AMMO: "AMMUNITION",
	Item.Kind.KEY: "KEY ITEMS",
	Item.Kind.MISC: "MISCELLANEOUS",
}
const CHARACTER_CATALOG := preload("res://characters/character_catalog.gd")
const ESCAPE_DOUBLE_PRESS_SEC := 0.4

@export var show_fps_debug := true

var _inventory: Inventory
var _health: Health
var _weapons: Array[PistolWeapon] = [] ## every firearm rig: the ammo counter shows the one that is out
var _slot_buttons: Array[Button] = []
var _selected := -1
var _toast_tween: Tween
var _hurt_tween: Tween
var _fps_refresh_left := 0.0
## (task 101) the live GPU breakdown: a running average of the milliseconds each render pass takes (shadows, opaque, SSAO, sky, glow...),
## from the renderer's own timestamps (needs the engine's RenderingServer.get_frame_profile_areas; empty on the stock engine).
var _gpu_passes := {}
var _gpu_frame_seen := -1
## Set by whatever measures the cost of each KIND of thing (the planet lab's probe, key F7): lines shown under the pass list.
var probe_text := ""
var _perf_detail := false ## (task 101) the "Detailed performance" switch: GPU / CPU / RAM / VRAM lines under the FPS
var _perf_cpu_last := -1.0 ## the process CPU seconds and the time of the last refresh, for the CPU load
var _perf_time_last := 0.0
var _last_escape_time := -1.0
var _extra_pages: Array[Control] = []
var _mouse_mode_before_escape := Input.MOUSE_MODE_CAPTURED
var _object_list_built := false
var _object_rows: Array[Dictionary] = []
var _character_rows: Array[Dictionary] = []

@onready var fps_label: Label = $FPSLabel
@onready var center_dot: ColorRect = $CenterDot
@onready var prompt_label: Label = $PromptLabel
@onready var stamina_bar: ProgressBar = $StaminaBar
@onready var health_bar: ProgressBar = $HealthBar
@onready var ammo_label: Label = $AmmoLabel
@onready var inventory_hint: Label = $InventoryHint
@onready var hurt_flash: ColorRect = $HurtFlash
@onready var death_overlay: Control = $DeathOverlay
@onready var toast_label: Label = $ToastLabel
@onready var note_overlay: Control = $NoteOverlay
@onready var note_text: Label = $NoteOverlay/Center/Panel/Margin/VBox/NoteText
@onready var inv_overlay: Control = $InventoryOverlay
@onready var slot_grid: GridContainer = $InventoryOverlay/Center/Panel/Margin/VBox/Grid
@onready var desc_label: Label = $InventoryOverlay/Center/Panel/Margin/VBox/Desc
@onready var use_button: Button = $InventoryOverlay/Center/Panel/Margin/VBox/Buttons/UseButton
@onready var drop_button: Button = $InventoryOverlay/Center/Panel/Margin/VBox/Buttons/DropButton
@onready var debug_overlay: Control = $DebugOverlay
@onready var main_panel: PanelContainer = $DebugOverlay/Center/MainPanel
@onready var main_guide_button: Button = get_node(
		^"DebugOverlay/Center/MainPanel/MainMargin/MainVBox/GuideButton")
@onready var main_settings_button: Button = get_node(
		^"DebugOverlay/Center/MainPanel/MainMargin/MainVBox/SettingsButton")
@onready var main_debug_button: Button = get_node(
		^"DebugOverlay/Center/MainPanel/MainMargin/MainVBox/DebugButton")
@onready var main_close_app_button: Button = get_node(
		^"DebugOverlay/Center/MainPanel/MainMargin/MainVBox/CloseAppButton")
@onready var main_close_button: Button = get_node(
		^"DebugOverlay/Center/MainPanel/MainMargin/MainVBox/CloseButton")
@onready var guide_panel: PanelContainer = $DebugOverlay/Center/GuidePanel
@onready var guide_back_button: Button = get_node(
		^"DebugOverlay/Center/GuidePanel/GuideMargin/GuideVBox/BackButton")
@onready var debug_panel: PanelContainer = $DebugOverlay/Center/DebugPanel
@onready var debug_field_x: LineEdit = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/EyeOffsetRow/FieldX")
@onready var debug_field_y: LineEdit = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/EyeOffsetRow/FieldY")
@onready var debug_field_z: LineEdit = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/EyeOffsetRow/FieldZ")
@onready var debug_apply: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/EyeOffsetRow/ApplyButton")
@onready var anim_clips_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/AnimClipsButton")
@onready var object_list_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/ObjectListButton")
@onready var fov_gizmo_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FovGizmoButton")
@onready var show_fps_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/ShowFPSToggle")
@onready var visual_filters_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/VisualFiltersToggle")
@onready var free_mode_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FreeModeToggle")
@onready var detached_camera_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/DetachedCameraToggle")
@onready var foot_ik_follow_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FootIkFollowToggle")
@onready var foot_ik_joint_graph_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FootIkJointGraphToggle")
@onready var foot_ik_residual_mode_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FootIkResidualModeToggle")
@onready var foot_ik_phase_locked_mode_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FootIkPhaseLockedModeToggle")
@onready var skeleton_visible_toggle: CheckButton = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/SkeletonVisibleToggle")
@onready var slow_mo_slider: HSlider = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/SlowMoRow/SlowMoSlider")
@onready var slow_mo_value_label: Label = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/SlowMoRow/SlowMoValueLabel")
@onready var free_speed_slider: HSlider = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FreeSpeedRow/FreeSpeedSlider")
@onready var free_speed_value_label: Label = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/FreeSpeedRow/FreeSpeedValueLabel")
@onready var vision_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/VisionButton")
@onready var debug_back_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/BackButton")
@onready var settings_menu: SettingsMenu = $DebugOverlay/Center/SettingsMenu
@onready var vision_panel: VisionDebugPanel = $DebugOverlay/Center/VisionPanel
@onready var object_panel: PanelContainer = $DebugOverlay/Center/ObjectPanel
@onready var object_list: VBoxContainer = get_node(
		^"DebugOverlay/Center/ObjectPanel/ObjectMargin/ObjectVBox/ObjectScroll/ObjectList")
@onready var object_back_button: Button = get_node(
		^"DebugOverlay/Center/ObjectPanel/ObjectMargin/ObjectVBox/BackButton")
@onready var character_list_button: Button = get_node(
		^"DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/CharacterListButton")
@onready var character_panel: PanelContainer = $DebugOverlay/Center/CharacterPanel
@onready var character_status_label: Label = get_node(
		^"DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/StatusLabel")
@onready var character_list: VBoxContainer = get_node(
		^"DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/CharacterScroll/CharacterList")
@onready var character_back_button: Button = get_node(
		^"DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/BackButton")
@onready var anim_panel_anchor: Control = $DebugOverlay/AnimPanelAnchor
@onready var anim_list: VBoxContainer = get_node(
		^"DebugOverlay/AnimPanelAnchor/AnimPanel/AnimMargin/AnimVBox/AnimScroll/AnimList")
@onready var anim_back_button: Button = get_node(
		^"DebugOverlay/AnimPanelAnchor/AnimPanel/AnimMargin/AnimVBox/BackButton")

var _anim_list_built := false
var _character_list_built := false
var _character_swap_in_progress := false
var _foot_ik_record_toggle: CheckButton


func _ready() -> void:
	add_to_group(&"hud")
	use_button.pressed.connect(_on_use_pressed)
	drop_button.pressed.connect(_on_drop_pressed)
	debug_apply.pressed.connect(_on_debug_apply)
	fov_gizmo_button.pressed.connect(_on_fov_gizmo_button_pressed)
	show_fps_toggle.toggled.connect(_on_show_fps_toggled)
	visual_filters_toggle.toggled.connect(_on_visual_filters_toggled)
	free_mode_toggle.toggled.connect(_on_free_mode_toggled)
	free_speed_slider.value_changed.connect(_on_free_speed_changed)
	detached_camera_toggle.toggled.connect(_on_detached_camera_toggled)
	foot_ik_follow_toggle.toggled.connect(_on_foot_ik_follow_toggled)
	foot_ik_joint_graph_toggle.toggled.connect(_on_foot_ik_joint_graph_toggled)
	_foot_ik_record_toggle = CheckButton.new()
	_foot_ik_record_toggle.text = "Record foot IK (F10 on/off, F11 mark)"
	_foot_ik_record_toggle.toggled.connect(_on_foot_ik_record_toggled)
	foot_ik_joint_graph_toggle.add_sibling(_foot_ik_record_toggle)
	foot_ik_residual_mode_toggle.toggled.connect(_on_foot_ik_residual_mode_toggled)
	foot_ik_phase_locked_mode_toggle.toggled.connect(_on_foot_ik_phase_locked_mode_toggled)
	skeleton_visible_toggle.toggled.connect(_on_skeleton_visible_toggled)
	slow_mo_slider.value_changed.connect(_on_slow_mo_value_changed)
	main_debug_button.pressed.connect(_show_debug_page)
	main_guide_button.pressed.connect(_show_guide_page)
	main_settings_button.pressed.connect(_show_settings_page)
	main_close_app_button.pressed.connect(_close_app)
	main_close_button.pressed.connect(_close_debug)
	guide_back_button.pressed.connect(_show_debug_main)
	anim_clips_button.pressed.connect(_show_anim_page)
	object_list_button.pressed.connect(_show_object_page)
	character_list_button.pressed.connect(_show_character_page)
	debug_back_button.pressed.connect(_show_debug_main)
	vision_button.pressed.connect(_show_vision_page)
	settings_menu.back_requested.connect(_show_debug_main)
	vision_panel.back_requested.connect(_show_debug_main)
	anim_back_button.pressed.connect(_show_debug_page)
	object_back_button.pressed.connect(_show_debug_page)
	character_back_button.pressed.connect(_show_debug_page)
	show_fps_toggle.button_pressed = show_fps_debug
	fps_label.visible = show_fps_debug
	var detail_toggle := CheckButton.new() # (task 101) next to "show FPS": the GPU, CPU, RAM and VRAM numbers
	detail_toggle.text = "Detailed performance (GPU, CPU, RAM, VRAM)"
	detail_toggle.toggled.connect(_on_perf_detail_toggled)
	show_fps_toggle.get_parent().add_child(detail_toggle)
	show_fps_toggle.get_parent().move_child(detail_toggle, show_fps_toggle.get_index() + 1)


func _process(delta: float) -> void:
	if not fps_label.visible:
		return
	if _perf_detail:
		_sample_gpu_passes()
	_fps_refresh_left -= delta
	if _fps_refresh_left <= 0.0:
		fps_label.text = _perf_text() if _perf_detail else "%d FPS" % roundi(Engine.get_frames_per_second())
		_fps_refresh_left = 0.5 if _perf_detail else 0.25


func _unhandled_input(event: InputEvent) -> void:
	if death_overlay.visible:
		if event.is_action_pressed(&"interact"):
			get_tree().paused = false
			get_tree().reload_current_scene()
		get_viewport().set_input_as_handled()
	elif note_overlay.visible and (event.is_action_pressed(&"interact")
			or event.is_action_pressed(&"pause")):
		note_overlay.hide()
		get_tree().paused = false
		get_viewport().set_input_as_handled()
	elif inv_overlay.visible and (event.is_action_pressed(&"inventory")
			or event.is_action_pressed(&"pause")):
		toggle_inventory()
		get_viewport().set_input_as_handled()
	elif debug_overlay.visible and event.is_action_pressed(&"pause"):
		_on_escape_pressed()
		get_viewport().set_input_as_handled()
	elif debug_overlay.visible and (event.is_action_pressed(&"debug_menu")
			or event.is_action_pressed(&"inventory")):
		toggle_debug()
		get_viewport().set_input_as_handled()
	elif event.is_action_pressed(&"pause"):
		_on_escape_pressed()
		get_viewport().set_input_as_handled()
	elif event.is_action_pressed(&"debug_menu"):
		toggle_debug()
		get_viewport().set_input_as_handled()


func bind_inventory(inventory: Inventory) -> void:
	_inventory = inventory
	_inventory.changed.connect(_refresh_inventory)
	for i in _inventory.capacity:
		var button := Button.new()
		button.custom_minimum_size = Vector2(112, 64)
		button.pressed.connect(_on_slot_pressed.bind(i))
		slot_grid.add_child(button)
		_slot_buttons.append(button)
	_refresh_object_list()


func bind_health(health: Health) -> void:
	_health = health
	_health.changed.connect(_set_health)
	_health.damaged.connect(_on_player_damaged)
	_set_health(_health.current, _health.max_health)


func bind_weapon(weapon: PistolWeapon) -> void:
	_weapons.append(weapon)
	weapon.ammo_changed.connect(_set_ammo.bind(weapon))


func _set_health(current: float, max_value: float) -> void:
	health_bar.max_value = max_value
	health_bar.value = current


func _on_player_damaged(_amount: float) -> void:
	if _hurt_tween:
		_hurt_tween.kill()
	hurt_flash.color.a = 0.35
	_hurt_tween = create_tween()
	_hurt_tween.tween_property(hurt_flash, "color:a", 0.0, 0.45)


func _set_ammo(magazine: int, reserve: int, source: PistolWeapon) -> void:
	var any_out := false
	for firearm in _weapons:
		any_out = any_out or firearm.equipped
	ammo_label.visible = any_out
	if source.equipped:
		ammo_label.text = "%d / %d" % [magazine, reserve]


func show_death() -> void:
	death_overlay.show()
	set_prompt("")
	get_tree().paused = true
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE


func set_prompt(text: String) -> void:
	prompt_label.text = text
	prompt_label.visible = text != ""


## The center dot is a first-person aiming reference - meaningless once the
## camera isn't riding on the character's own view anymore.
func set_center_dot_visible(v: bool) -> void:
	center_dot.visible = v


func set_stamina(value: float, max_value: float) -> void:
	stamina_bar.max_value = max_value
	stamina_bar.value = value
	stamina_bar.visible = value < max_value - 0.01


func toast(message: String) -> void:
	toast_label.text = message
	toast_label.modulate.a = 1.0
	toast_label.show()
	if _toast_tween:
		_toast_tween.kill()
	_toast_tween = create_tween()
	_toast_tween.tween_interval(1.6)
	_toast_tween.tween_property(toast_label, "modulate:a", 0.0, 0.6)


func show_note(text: String) -> void:
	note_text.text = text
	note_overlay.show()
	set_prompt("")
	get_tree().paused = true


func toggle_inventory() -> void:
	if note_overlay.visible or _inventory == null:
		return
	if inv_overlay.visible:
		inv_overlay.hide()
		inventory_hint.show()
		get_tree().paused = false
		Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	else:
		_selected = -1
		_refresh_inventory()
		inv_overlay.show()
		inventory_hint.hide()
		set_prompt("")
		get_tree().paused = true
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE


func _refresh_inventory() -> void:
	if _inventory == null:
		return
	for i in _slot_buttons.size():
		var button := _slot_buttons[i]
		var slot := _inventory.slots[i]
		if slot.is_empty():
			button.text = "—"
			button.disabled = true
		else:
			var item: Item = slot["item"]
			button.text = item.display_name
			if slot["count"] > 1:
				button.text += "\n×%d" % slot["count"]
			button.disabled = false
		button.modulate = Color(1.0, 0.85, 0.5) if i == _selected else Color.WHITE
	var has_selection := (_selected >= 0
			and not _inventory.slots[_selected].is_empty())
	use_button.disabled = not has_selection
	drop_button.disabled = not has_selection
	use_button.text = "Use"
	if has_selection:
		var selected_item: Item = _inventory.slots[_selected]["item"]
		if selected_item.kind == Item.Kind.WEAPON:
			var player := get_tree().get_first_node_in_group(&"player")
			var equipped := (player != null
					and bool(player.call(&"is_item_equipped", selected_item)))
			use_button.text = "Unequip" if equipped else "Equip"
	desc_label.text = (_inventory.slots[_selected]["item"].description
			if has_selection else "")
	_refresh_object_list()


## Esc once opens / closes the menu. A second Esc within ESCAPE_DOUBLE_PRESS_SEC undoes that and
## flips the mouse instead (free it to click world UI, or take it back).
func _on_escape_pressed() -> void:
	var now := Time.get_ticks_msec() / 1000.0
	if now - _last_escape_time <= ESCAPE_DOUBLE_PRESS_SEC:
		_last_escape_time = -1.0
		if debug_overlay.visible:
			_close_debug()
		Input.mouse_mode = Input.MOUSE_MODE_CAPTURED \
				if _mouse_mode_before_escape == Input.MOUSE_MODE_VISIBLE \
				else Input.MOUSE_MODE_VISIBLE
		return
	_last_escape_time = now
	_mouse_mode_before_escape = Input.mouse_mode
	toggle_debug()


func toggle_debug() -> void:
	if note_overlay.visible or inv_overlay.visible:
		return
	if debug_overlay.visible:
		_close_debug()
	else:
		_open_debug()


func _open_debug() -> void:
	var p := get_tree().get_first_node_in_group(&"player")
	if p and p.has_method(&"set_eye_offset"):
		var v: Vector3 = p.eye_offset
		debug_field_x.text = "%.3f" % v.x
		debug_field_y.text = "%.3f" % v.y
		debug_field_z.text = "%.3f" % v.z
	_build_anim_list(p)
	var foot_follow := get_tree().get_first_node_in_group(&"foot_ik_camera_preset")
	foot_ik_follow_toggle.visible = foot_follow != null
	foot_ik_residual_mode_toggle.visible = foot_follow != null
	foot_ik_phase_locked_mode_toggle.visible = foot_follow != null
	if foot_follow != null:
		foot_ik_follow_toggle.set_pressed_no_signal(
				bool(foot_follow.call(&"is_stair_foot_follow_enabled")))
		foot_ik_residual_mode_toggle.set_pressed_no_signal(
				bool(foot_follow.call(&"is_residual_stair_mode")))
		foot_ik_phase_locked_mode_toggle.set_pressed_no_signal(
				bool(foot_follow.call(&"is_phase_locked_mode")))
	var joint_graph := get_tree().get_first_node_in_group(&"foot_ik_joint_history_graph")
	foot_ik_joint_graph_toggle.visible = joint_graph != null
	if joint_graph != null:
		foot_ik_joint_graph_toggle.set_pressed_no_signal(
				bool(joint_graph.call(&"is_graph_visible")))
	var recorder := get_tree().get_first_node_in_group(&"foot_ik_recorder") as FootIkRecorder
	_foot_ik_record_toggle.visible = recorder != null
	if recorder != null:
		_foot_ik_record_toggle.set_pressed_no_signal(recorder.recording)
	_show_debug_main()
	debug_overlay.show()
	set_prompt("")
	get_tree().paused = true
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE


func _close_debug() -> void:
	debug_overlay.hide()
	get_tree().paused = false
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED


func _close_app() -> void:
	get_tree().paused = false
	get_tree().quit()


## A scene can add its own page to the menu: a button on the main page that opens `content`
## (any Control) with a Back button. Only scenes that call this get the page. If `content` has a
## refresh() method it runs each time the page opens.
func add_menu_page(title: String, content: Control) -> void:
	var page := PanelContainer.new()
	var margin := MarginContainer.new()
	for side in ["left", "right", "top", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 14)
	var box := VBoxContainer.new()
	var heading := Label.new()
	heading.text = title
	var back := Button.new()
	back.text = "Back"
	back.pressed.connect(_show_debug_main)
	box.add_child(heading)
	box.add_child(content)
	box.add_child(back)
	margin.add_child(box)
	page.add_child(margin)
	page.hide()
	main_panel.get_parent().add_child(page)
	_extra_pages.append(page)
	var open_button := Button.new()
	open_button.text = title
	open_button.pressed.connect(_show_extra_page.bind(page, content))
	main_debug_button.add_sibling(open_button)


func _show_extra_page(page: Control, content: Control) -> void:
	_show_debug_main()
	main_panel.hide()
	if content.has_method(&"refresh"):
		content.call(&"refresh")
	page.show()


## Debug menu is one overlay with pages shown/hidden in place, not separate
## overlays - only one of these should ever be visible.
func _show_debug_main() -> void:
	for page in _extra_pages:
		page.hide()
	main_panel.show()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.hide()
	vision_panel.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()


func _show_guide_page() -> void:
	main_panel.hide()
	guide_panel.show()
	debug_panel.hide()
	settings_menu.hide()
	vision_panel.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()


func _show_settings_page() -> void:
	main_panel.hide()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.show()
	settings_menu.refresh()
	vision_panel.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()


func _show_debug_page() -> void:
	main_panel.hide()
	guide_panel.hide()
	debug_panel.show()
	settings_menu.hide()
	vision_panel.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()


func _show_vision_page() -> void:
	main_panel.hide()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()
	vision_panel.show()
	vision_panel.open()


func _show_anim_page() -> void:
	main_panel.hide()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.hide()
	vision_panel.hide()
	object_panel.hide()
	character_panel.hide()
	anim_panel_anchor.show()


func _show_object_page() -> void:
	_build_object_list()
	main_panel.hide()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.hide()
	vision_panel.hide()
	character_panel.hide()
	anim_panel_anchor.hide()
	object_panel.show()
	_refresh_object_list()


func _show_character_page() -> void:
	_build_character_list()
	main_panel.hide()
	guide_panel.hide()
	debug_panel.hide()
	settings_menu.hide()
	vision_panel.hide()
	object_panel.hide()
	anim_panel_anchor.hide()
	character_panel.show()
	_refresh_character_list()


func _build_object_list() -> void:
	if _object_list_built:
		return
	_object_list_built = true
	for kind: int in ITEM_GROUP_ORDER:
		var group_items: Array[Item] = []
		for resource: Resource in GAMEPLAY_ITEMS.items:
			var item := resource as Item
			if item != null and item.kind == kind:
				group_items.append(item)
		if group_items.is_empty():
			continue
		var header := Label.new()
		header.text = ITEM_GROUP_NAMES[kind]
		header.add_theme_color_override(&"font_color", Color(0.6, 0.7, 1, 1))
		header.add_theme_font_size_override(&"font_size", 14)
		object_list.add_child(header)
		for item: Item in group_items:
			_add_object_row(item)


func _add_object_row(item: Item) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override(&"separation", 8)
	object_list.add_child(row)

	var name_label := Label.new()
	name_label.text = item.display_name
	name_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(name_label)

	var count_label := Label.new()
	count_label.custom_minimum_size.x = 72.0
	count_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	row.add_child(count_label)

	var add_button := Button.new()
	add_button.custom_minimum_size.x = 72.0
	add_button.text = "Add"
	add_button.pressed.connect(_on_debug_add_item.bind(item))
	row.add_child(add_button)

	var equip_button: Button = null
	if item.kind == Item.Kind.WEAPON:
		equip_button = Button.new()
		equip_button.custom_minimum_size.x = 84.0
		equip_button.text = "Equip"
		equip_button.pressed.connect(_on_debug_equip_item.bind(item))
		row.add_child(equip_button)

	_object_rows.append({
		"item": item,
		"count_label": count_label,
		"add_button": add_button,
		"equip_button": equip_button,
	})


func _refresh_object_list() -> void:
	if not _object_list_built or _inventory == null:
		return
	var player := get_tree().get_first_node_in_group(&"player")
	for row: Dictionary in _object_rows:
		var item: Item = row["item"]
		var count: int = _inventory.count_of(item)
		var count_label: Label = row["count_label"]
		var add_button: Button = row["add_button"]
		count_label.text = "Owned: %d" % count
		add_button.disabled = item.max_stack == 1 and count > 0
		add_button.text = "Owned" if add_button.disabled else "Add"
		var equip_button: Button = row["equip_button"]
		if equip_button == null:
			continue
		var equipped := (player != null
				and bool(player.call(&"is_item_equipped", item)))
		equip_button.text = "Equipped" if equipped else "Equip"
		equip_button.disabled = equipped


## Lists whatever CharacterCatalog.list_all() finds on disk - the same
## catalog the character editor tool builds/persists (see
## characters/character_catalog.gd) - so this can never drift out of sync
## with what's actually available to import/rig. Built lazily, once; new
## imports made mid-session while the debug menu was never opened won't
## appear until the next session, same tradeoff _build_object_list() and
## _build_anim_list() already make for their own lists.
func _build_character_list() -> void:
	if _character_list_built:
		return
	_character_list_built = true
	var catalog: Dictionary = CHARACTER_CATALOG.list_all()
	var kind_ids := catalog.keys()
	kind_ids.sort_custom(func(a, b):
		return String(catalog[a].get("display_name", a)) < String(catalog[b].get("display_name", b)))
	for kind_id: String in kind_ids:
		_add_character_row(catalog[kind_id])
	if kind_ids.is_empty():
		var empty_label := Label.new()
		empty_label.text = "No catalog characters yet - import one in the character editor tool."
		empty_label.autowrap_mode = TextServer.AUTOWRAP_WORD
		character_list.add_child(empty_label)


func _add_character_row(info: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override(&"separation", 8)
	character_list.add_child(row)

	var name_label := Label.new()
	name_label.text = String(info.get("display_name", info.get("kind_id", "?")))
	name_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(name_label)

	var select_button := Button.new()
	select_button.custom_minimum_size.x = 84.0
	select_button.text = "Select"
	select_button.pressed.connect(_on_character_button_pressed.bind(info))
	row.add_child(select_button)

	_character_rows.append({"info": info, "select_button": select_button})


func _refresh_character_list() -> void:
	for row: Dictionary in _character_rows:
		var select_button: Button = row["select_button"]
		select_button.disabled = _character_swap_in_progress


## Rebaking a full retargeted clip library onto an arbitrary skeleton isn't
## instant (~15 clips, the same synchronous cost PlayerBody._ready() already
## pays once at scene start) - shows a status message and disables the list
## for two frames before doing the actual swap, so the message has a chance
## to actually paint before the hitch, rather than the game visibly hanging
## with no explanation (see CURRENT_TASK.md's Phase 5 checklist).
func _on_character_button_pressed(info: Dictionary) -> void:
	if _character_swap_in_progress:
		return
	var player := get_tree().get_first_node_in_group(&"player")
	if player == null or not ("body" in player) or player.body == null:
		return
	var model_path: String = info.get("model_path", "")
	if not ResourceLoader.exists(model_path):
		toast("Character asset missing: %s" % model_path)
		return
	var display_name: String = info.get("display_name", model_path.get_file())
	_character_swap_in_progress = true
	character_status_label.text = "Loading %s..." % display_name
	character_status_label.show()
	_refresh_character_list()
	for _frame in 2:
		await get_tree().process_frame
	player.body.swap_character(load(model_path) as PackedScene)
	_character_swap_in_progress = false
	character_status_label.hide()
	_refresh_character_list()
	toast("Switched to " + display_name)


func _on_debug_add_item(item: Item) -> void:
	if _inventory == null:
		return
	if _inventory.add_item(item, 1) == 0:
		toast("Added " + item.display_name)
	else:
		toast("Inventory full")
	_refresh_object_list()


func _on_debug_equip_item(item: Item) -> void:
	if _inventory == null:
		return
	if _inventory.count_of(item) == 0 and _inventory.add_item(item, 1) != 0:
		toast("Inventory full")
		return
	var player := get_tree().get_first_node_in_group(&"player")
	if player == null or not player.has_method(&"toggle_equip_item"):
		return
	if not bool(player.call(&"is_item_equipped", item)):
		player.call(&"toggle_equip_item", item)
	toast("Equipped " + item.display_name)
	_refresh_inventory()


## Lazily builds one section (label + buttons) per group returned by
## PlayerBody.get_animation_groups(), rather than hardcoding clip names or
## groups here, so this can't drift out of sync with whatever clips
## actually exist.
func _build_anim_list(player: Node) -> void:
	if _anim_list_built or player == null or not ("body" in player):
		return
	var body: Node = player.body
	if body == null or not body.has_method(&"get_animation_groups"):
		return
	_anim_list_built = true
	var groups: Dictionary = body.get_animation_groups()
	for group_name: StringName in groups:
		var header := Label.new()
		header.text = String(group_name).to_upper()
		header.add_theme_color_override(&"font_color", Color(0.6, 0.7, 1, 1))
		header.add_theme_font_size_override(&"font_size", 13)
		anim_list.add_child(header)
		for anim_name: StringName in groups[group_name]:
			var button := Button.new()
			button.text = "Default" if anim_name == &"unarmed_idle" else String(anim_name)
			button.pressed.connect(_on_anim_button_pressed.bind(anim_name))
			anim_list.add_child(button)


func _on_anim_button_pressed(anim_name: StringName) -> void:
	var player := get_tree().get_first_node_in_group(&"player")
	if player and "body" in player and player.body.has_method(&"play_debug_anim"):
		player.body.play_debug_anim(anim_name)


func _on_fov_gizmo_button_pressed() -> void:
	var player := get_tree().get_first_node_in_group(&"player")
	if player == null or not player.has_method(&"toggle_fov_gizmo"):
		return
	player.toggle_fov_gizmo()
	fov_gizmo_button.text = "FOV Gizmo: ON" if player.show_fov_gizmo else "FOV Gizmo: OFF"


func _on_perf_detail_toggled(enabled: bool) -> void:
	_perf_detail = enabled
	_gpu_passes.clear()
	if RenderingServer.has_method(&"set_frame_profiling_enabled"):
		RenderingServer.call(&"set_frame_profiling_enabled", enabled) # (the renderer stamps each pass; costs a little: only while shown)
	var viewport_rid := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(viewport_rid, enabled) # (the GPU time costs a little: only while shown)
	_perf_cpu_last = -1.0
	if enabled: # (the lines are wide: the label spans the top right corner and its text ends at the edge)
		fps_label.anchor_left = 1.0
		fps_label.anchor_right = 1.0
		fps_label.offset_left = -420.0
		fps_label.offset_right = -14.0
		fps_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	if enabled and not fps_label.visible:
		show_fps_toggle.button_pressed = true
	_fps_refresh_left = 0.0


## FPS, frame time, GPU time, the render thread's CPU time, draw calls, triangles, VRAM, RAM and the process's CPU load (all cores = 100 %).
func _perf_text() -> String:
	var viewport_rid := get_viewport().get_viewport_rid()
	var fps := Engine.get_frames_per_second()
	var gpu := RenderingServer.viewport_get_measured_render_time_gpu(viewport_rid)
	var render_cpu := RenderingServer.viewport_get_measured_render_time_cpu(viewport_rid)
	var visible := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
	var calls := RenderingServer.viewport_get_render_info(viewport_rid, visible, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
	var prims := RenderingServer.viewport_get_render_info(viewport_rid, visible, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
	var video := Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0
	var ram: float = PerfProbe.memory_mb()
	var load_text := "n/a"
	var cpu_now: float = PerfProbe.cpu_seconds()
	var now := Time.get_ticks_msec() / 1000.0
	if cpu_now >= 0.0 and _perf_cpu_last >= 0.0 and now > _perf_time_last:
		load_text = "%d %%" % roundi(100.0 * (cpu_now - _perf_cpu_last) / ((now - _perf_time_last) * maxf(float(PerfProbe.cores()), 1.0)))
	_perf_cpu_last = cpu_now
	_perf_time_last = now
	return "%d FPS  (%.1f ms)
GPU %.1f ms | render CPU %.1f ms
CPU load %s (%d cores)
Draw calls %d | %.1f M triangles
VRAM %d MB | RAM %d MB" % [
			roundi(fps), 1000.0 / maxf(fps, 1.0), gpu, render_cpu, load_text, OS.get_processor_count(), calls, prims / 1.0e6, roundi(video), roundi(ram)] + _pass_text() + probe_text


## Reads the renderer's per-pass timestamps once a frame: each area's time is the gap to the next stamp (names that start with < or > only mark a span).
func _sample_gpu_passes() -> void:
	if not RenderingServer.has_method(&"get_frame_profile_areas"):
		return
	var frame: int = RenderingServer.call(&"get_frame_profile_frame")
	if frame == _gpu_frame_seen:
		return
	_gpu_frame_seen = frame
	var areas: Array = RenderingServer.call(&"get_frame_profile_areas")
	var now := {}
	for index in range(areas.size() - 1):
		var name := String(areas[index]["name"])
		if name.begins_with("<") or name.begins_with(">"):
			continue
		now[name] = float(now.get(name, 0.0)) + float(areas[index + 1]["gpu_msec"]) - float(areas[index]["gpu_msec"])
	for name in _gpu_passes.keys():
		if not now.has(name):
			now[name] = 0.0
	for name in now.keys():
		_gpu_passes[name] = lerpf(float(_gpu_passes.get(name, now[name])), float(now[name]), 0.05) # (a running average: steady numbers)


## The passes by cost, each with its share of the GPU time and a bar: where a frame goes.
func _pass_text() -> String:
	if _gpu_passes.is_empty():
		return ""
	var names: Array = _gpu_passes.keys()
	var total := 0.0
	for name in names:
		total += float(_gpu_passes[name])
	names.sort_custom(func(a, b): return _gpu_passes[a] > _gpu_passes[b])
	var text := "
-- GPU by pass (%.1f ms) --" % total
	for index in mini(names.size(), 10):
		var share := float(_gpu_passes[names[index]]) / maxf(total, 0.001)
		text += "
%s %4.1f ms %3d %%  %s" % [String(names[index]).left(22).rpad(22), float(_gpu_passes[names[index]]), roundi(share * 100.0), "█".repeat(roundi(share * 14.0))]
	return text


func _on_show_fps_toggled(enabled: bool) -> void:
	show_fps_debug = enabled
	fps_label.visible = enabled
	_fps_refresh_left = 0.0


## Toggles any full-screen post-process overlay in the "visual_filters" group
## (e.g. the VHS/liminal-horror camcorder shader). Scene-scoped rather than a
## HUD-owned node, since only test scenes like
## tests/manual/effects/vhs_liminal_overlay_test.tscn currently have one -
## the toggle is a no-op with nothing to hide in scenes without one.
func _on_visual_filters_toggled(enabled: bool) -> void:
	for overlay in get_tree().get_nodes_in_group(&"visual_filters"):
		if overlay is CanvasItem:
			(overlay as CanvasItem).visible = enabled


func _on_free_mode_toggled(enabled: bool) -> void:
	var player := get_tree().get_first_node_in_group(&"player")
	if player != null and player.has_method(&"set_free_mode"):
		player.set_free_mode(enabled)


## Free mode speed: the slider is the exponent, so the whole range from a stroll to crossing a
## planet is on one short slider: 2 m/s at the left end, 18000 m/s at the right (sprint triples it;
## the planet streams its ground in fine at those speeds, much faster tears the physics world).
const FREE_SPEED_MIN := 2.0
const FREE_SPEED_MAX := 18000.0


func _on_free_speed_changed(value: float) -> void:
	var speed := FREE_SPEED_MIN * pow(FREE_SPEED_MAX / FREE_SPEED_MIN, value)
	if speed < 100.0:
		free_speed_value_label.text = "%d m/s" % roundi(speed)
	else:
		free_speed_value_label.text = "%d km/h" % roundi(speed * 3.6)
	var player := get_tree().get_first_node_in_group(&"player")
	if player != null and "free_mode_speed" in player:
		player.free_mode_speed = speed


func _on_detached_camera_toggled(enabled: bool) -> void:
	var player := get_tree().get_first_node_in_group(&"player")
	if player != null and player.has_method(&"set_detached_camera_active"):
		player.set_detached_camera_active(enabled)


func _on_foot_ik_follow_toggled(enabled: bool) -> void:
	var controller := get_tree().get_first_node_in_group(&"foot_ik_camera_preset")
	if controller == null:
		foot_ik_follow_toggle.set_pressed_no_signal(false)
		return
	controller.call(&"set_stair_foot_follow_enabled", enabled)
	foot_ik_follow_toggle.set_pressed_no_signal(
			bool(controller.call(&"is_stair_foot_follow_enabled")))


func _on_foot_ik_joint_graph_toggled(enabled: bool) -> void:
	var graph := get_tree().get_first_node_in_group(&"foot_ik_joint_history_graph")
	if graph == null:
		foot_ik_joint_graph_toggle.set_pressed_no_signal(false)
		return
	graph.call(&"set_graph_visible", enabled)


func _on_foot_ik_record_toggled(enabled: bool) -> void:
	var recorder := get_tree().get_first_node_in_group(&"foot_ik_recorder") as FootIkRecorder
	if recorder != null:
		recorder.recording = enabled


func _on_foot_ik_residual_mode_toggled(enabled: bool) -> void:
	var controller := get_tree().get_first_node_in_group(&"foot_ik_camera_preset")
	if controller == null:
		foot_ik_residual_mode_toggle.set_pressed_no_signal(false)
		return
	controller.call(&"set_residual_stair_mode", enabled)


func _on_foot_ik_phase_locked_mode_toggled(enabled: bool) -> void:
	var controller := get_tree().get_first_node_in_group(&"foot_ik_camera_preset")
	if controller == null:
		foot_ik_phase_locked_mode_toggle.set_pressed_no_signal(false)
		return
	controller.call(&"set_phase_locked_mode", enabled)


func _on_skeleton_visible_toggled(enabled: bool) -> void:
	var player := get_tree().get_first_node_in_group(&"player")
	if player != null and "body" in player and player.body.has_method(&"set_skeleton_visible"):
		player.body.set_skeleton_visible(enabled)


## Engine.time_scale, not get_tree().paused - a global engine setting rather
## than per-scene, so it persists across this menu's own pause/unpause and
## takes effect as soon as the debug menu closes and the tree resumes,
## exactly like the other toggles in this same panel (Free Mode, Detached
## Camera) already only take visible effect after closing the menu, not
## while it's open and the tree is paused for editing.
func _on_slow_mo_value_changed(value: float) -> void:
	Engine.time_scale = value
	slow_mo_value_label.text = "%d%%" % roundi(value * 100.0)


func _on_debug_apply() -> void:
	var x := float(debug_field_x.text)
	var y := float(debug_field_y.text)
	var z := float(debug_field_z.text)
	var player := get_tree().get_first_node_in_group(&"player")
	if player:
		player.set_eye_offset(Vector3(x, y, z))
	toast("EYE_OFFSET = (%.3f, %.3f, %.3f)" % [x, y, z])


func _on_slot_pressed(index: int) -> void:
	_selected = index
	_refresh_inventory()


func _on_use_pressed() -> void:
	if _selected < 0 or _inventory.slots[_selected].is_empty():
		return
	var item: Item = _inventory.slots[_selected]["item"]
	if item.kind == Item.Kind.WEAPON:
		var player := get_tree().get_first_node_in_group(&"player")
		if player == null or not player.has_method(&"toggle_equip_item"):
			return
		var equipped := bool(player.call(&"toggle_equip_item", item))
		toast(("Equipped " if equipped else "Unequipped ") + item.display_name)
	elif item.kind == Item.Kind.CONSUMABLE and item.heal_amount > 0 and _health:
		var restored := _health.heal(float(item.heal_amount))
		if restored <= 0.0:
			toast("Health is already full")
		else:
			_inventory.remove_at(_selected, 1)
			toast("Used %s (+%d HP)" % [item.display_name, int(restored)])
	elif item.kind == Item.Kind.CONSUMABLE:
		_inventory.remove_at(_selected, 1)
		toast("Used " + item.display_name)
	else:
		toast("No use for that right now")
	_refresh_inventory()


func _on_drop_pressed() -> void:
	if _selected < 0 or _inventory.slots[_selected].is_empty():
		return
	var item: Item = _inventory.slots[_selected]["item"]
	_inventory.remove_at(_selected, 1)
	var player := _inventory.get_parent() as Node3D
	var pickup: ItemPickup = ITEM_PICKUP_SCENE.instantiate()
	pickup.item = item
	pickup.count = 1
	get_tree().current_scene.add_child(pickup)
	var forward: Vector3 = -player.global_transform.basis.z
	pickup.global_position = player.global_position + forward * 0.9 + Vector3(0, 0.05, 0)
	toast("Dropped " + item.display_name)
	_refresh_inventory()

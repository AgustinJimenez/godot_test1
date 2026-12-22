#include "hud_native_internal.h"

namespace {
const double ESCAPE_DOUBLE_PRESS_SEC = 0.4;
const char *const DBG = "DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/";

} // namespace

void Hud::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_show_fps_debug"), &Hud::get_show_fps_debug);
	ClassDB::bind_method(D_METHOD("set_show_fps_debug", "value"), &Hud::set_show_fps_debug);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_fps_debug"), "set_show_fps_debug", "get_show_fps_debug");
	ClassDB::bind_method(D_METHOD("get_probe_text"), &Hud::get_probe_text);
	ClassDB::bind_method(D_METHOD("set_probe_text", "value"), &Hud::set_probe_text);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "probe_text", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_probe_text", "get_probe_text");

	BIND_M(bind_inventory, "inventory")
	BIND_M(bind_health, "health")
	BIND_M(bind_weapon, "weapon")
	BIND_M(_set_health, "current", "max_value")
	BIND_M(_on_player_damaged, "amount")
	BIND_M(_set_ammo, "magazine", "reserve", "source")
	BIND_M(show_death)
	BIND_M(set_prompt, "text")
	BIND_M(set_center_dot_visible, "visible")
	BIND_M(set_stamina, "value", "max_value")
	BIND_M(toast, "message")
	BIND_M(show_note, "text")
	BIND_M(toggle_inventory)
	BIND_M(_refresh_inventory)
	BIND_M(toggle_debug)
	BIND_M(_close_debug)
	BIND_M(_close_app)
	BIND_M(add_menu_page, "title", "content")
	BIND_M(_show_extra_page, "page", "content")
	BIND_M(_show_debug_main)
	BIND_M(_show_guide_page)
	BIND_M(_show_settings_page)
	BIND_M(_show_debug_page)
	BIND_M(_show_vision_page)
	BIND_M(_show_anim_page)
	BIND_M(_show_object_page)
	BIND_M(_show_character_page)
	BIND_M(_on_character_button_pressed, "info")
	BIND_M(_on_debug_add_item, "item")
	BIND_M(_on_debug_equip_item, "item")
	BIND_M(_on_anim_button_pressed, "anim_name")
	BIND_M(_on_fov_gizmo_button_pressed)
	BIND_M(_on_perf_detail_toggled, "enabled")
	BIND_M(_on_show_fps_toggled, "enabled")
	BIND_M(_on_visual_filters_toggled, "enabled")
	BIND_M(_on_free_mode_toggled, "enabled")
	BIND_M(_on_free_speed_changed, "value")
	BIND_M(_on_detached_camera_toggled, "enabled")
	BIND_M(_on_foot_ik_follow_toggled, "enabled")
	BIND_M(_on_foot_ik_joint_graph_toggled, "enabled")
	BIND_M(_on_foot_ik_record_toggled, "enabled")
	BIND_M(_on_foot_ik_residual_mode_toggled, "enabled")
	BIND_M(_on_foot_ik_phase_locked_mode_toggled, "enabled")
	BIND_M(_on_skeleton_visible_toggled, "enabled")
	BIND_M(_on_slow_mo_value_changed, "value")
	BIND_M(_on_debug_apply)
	BIND_M(_on_slot_pressed, "index")
	BIND_M(_on_use_pressed)
	BIND_M(_on_drop_pressed)
}

Node *Hud::_player() const {
	return get_tree()->get_first_node_in_group("player");
}

void Hud::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_process(true);
	set_process_unhandled_input(true);
	fps_label = _n<Label>("FPSLabel");
	center_dot = _n<ColorRect>("CenterDot");
	prompt_label = _n<Label>("PromptLabel");
	stamina_bar = _n<ProgressBar>("StaminaBar");
	health_bar = _n<ProgressBar>("HealthBar");
	ammo_label = _n<Label>("AmmoLabel");
	inventory_hint = _n<Label>("InventoryHint");
	hurt_flash = _n<ColorRect>("HurtFlash");
	death_overlay = _n<Control>("DeathOverlay");
	toast_label = _n<Label>("ToastLabel");
	note_overlay = _n<Control>("NoteOverlay");
	note_text = _n<Label>("NoteOverlay/Center/Panel/Margin/VBox/NoteText");
	inv_overlay = _n<Control>("InventoryOverlay");
	slot_grid = _n<GridContainer>("InventoryOverlay/Center/Panel/Margin/VBox/Grid");
	desc_label = _n<Label>("InventoryOverlay/Center/Panel/Margin/VBox/Desc");
	use_button = _n<Button>("InventoryOverlay/Center/Panel/Margin/VBox/Buttons/UseButton");
	drop_button = _n<Button>("InventoryOverlay/Center/Panel/Margin/VBox/Buttons/DropButton");
	debug_overlay = _n<Control>("DebugOverlay");
	main_panel = _n<PanelContainer>("DebugOverlay/Center/MainPanel");
	const String main_vbox = String("DebugOverlay/Center/MainPanel/MainMargin/MainVBox/");
	main_guide_button = Object::cast_to<Button>(get_node_or_null(NodePath(main_vbox + String("GuideButton"))));
	main_settings_button = Object::cast_to<Button>(get_node_or_null(NodePath(main_vbox + String("SettingsButton"))));
	main_debug_button = Object::cast_to<Button>(get_node_or_null(NodePath(main_vbox + String("DebugButton"))));
	main_close_app_button = Object::cast_to<Button>(get_node_or_null(NodePath(main_vbox + String("CloseAppButton"))));
	main_close_button = Object::cast_to<Button>(get_node_or_null(NodePath(main_vbox + String("CloseButton"))));
	guide_panel = _n<PanelContainer>("DebugOverlay/Center/GuidePanel");
	Button *guide_back_button = _n<Button>("DebugOverlay/Center/GuidePanel/GuideMargin/GuideVBox/BackButton");
	debug_panel = _n<PanelContainer>("DebugOverlay/Center/DebugPanel");
	auto dbg = [&](const char *p_tail) { return get_node_or_null(NodePath(String(DBG) + String(p_tail))); };
	debug_field_x = Object::cast_to<LineEdit>(dbg("EyeOffsetRow/FieldX"));
	debug_field_y = Object::cast_to<LineEdit>(dbg("EyeOffsetRow/FieldY"));
	debug_field_z = Object::cast_to<LineEdit>(dbg("EyeOffsetRow/FieldZ"));
	Button *debug_apply = Object::cast_to<Button>(dbg("EyeOffsetRow/ApplyButton"));
	Button *anim_clips_button = Object::cast_to<Button>(dbg("AnimClipsButton"));
	Button *object_list_button = Object::cast_to<Button>(dbg("ObjectListButton"));
	fov_gizmo_button = Object::cast_to<Button>(dbg("FovGizmoButton"));
	show_fps_toggle = Object::cast_to<CheckButton>(dbg("ShowFPSToggle"));
	CheckButton *visual_filters_toggle = Object::cast_to<CheckButton>(dbg("VisualFiltersToggle"));
	CheckButton *free_mode_toggle = Object::cast_to<CheckButton>(dbg("FreeModeToggle"));
	CheckButton *detached_camera_toggle = Object::cast_to<CheckButton>(dbg("DetachedCameraToggle"));
	foot_ik_follow_toggle = Object::cast_to<CheckButton>(dbg("FootIkFollowToggle"));
	foot_ik_joint_graph_toggle = Object::cast_to<CheckButton>(dbg("FootIkJointGraphToggle"));
	foot_ik_residual_mode_toggle = Object::cast_to<CheckButton>(dbg("FootIkResidualModeToggle"));
	foot_ik_phase_locked_mode_toggle = Object::cast_to<CheckButton>(dbg("FootIkPhaseLockedModeToggle"));
	CheckButton *skeleton_visible_toggle = Object::cast_to<CheckButton>(dbg("SkeletonVisibleToggle"));
	HSlider *slow_mo_slider = Object::cast_to<HSlider>(dbg("SlowMoRow/SlowMoSlider"));
	slow_mo_value_label = Object::cast_to<Label>(dbg("SlowMoRow/SlowMoValueLabel"));
	free_speed_slider = Object::cast_to<HSlider>(dbg("FreeSpeedRow/FreeSpeedSlider"));
	free_speed_value_label = Object::cast_to<Label>(dbg("FreeSpeedRow/FreeSpeedValueLabel"));
	Button *vision_button = Object::cast_to<Button>(dbg("VisionButton"));
	Button *debug_back_button = Object::cast_to<Button>(dbg("BackButton"));
	settings_menu = _n<Control>("DebugOverlay/Center/SettingsMenu");
	vision_panel = _n<Control>("DebugOverlay/Center/VisionPanel");
	object_panel = _n<PanelContainer>("DebugOverlay/Center/ObjectPanel");
	object_list = _n<VBoxContainer>("DebugOverlay/Center/ObjectPanel/ObjectMargin/ObjectVBox/ObjectScroll/ObjectList");
	Button *object_back_button = _n<Button>("DebugOverlay/Center/ObjectPanel/ObjectMargin/ObjectVBox/BackButton");
	Button *character_list_button = Object::cast_to<Button>(dbg("CharacterListButton"));
	character_panel = _n<PanelContainer>("DebugOverlay/Center/CharacterPanel");
	character_status_label = _n<Label>("DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/StatusLabel");
	character_list = _n<VBoxContainer>("DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/CharacterScroll/CharacterList");
	Button *character_back_button = _n<Button>("DebugOverlay/Center/CharacterPanel/CharacterMargin/CharacterVBox/BackButton");
	anim_panel_anchor = _n<Control>("DebugOverlay/AnimPanelAnchor");
	anim_list = _n<VBoxContainer>("DebugOverlay/AnimPanelAnchor/AnimPanel/AnimMargin/AnimVBox/AnimScroll/AnimList");
	Button *anim_back_button = _n<Button>("DebugOverlay/AnimPanelAnchor/AnimPanel/AnimMargin/AnimVBox/BackButton");

	add_to_group("hud");
	use_button->connect("pressed", Callable(this, "_on_use_pressed"));
	drop_button->connect("pressed", Callable(this, "_on_drop_pressed"));
	debug_apply->connect("pressed", Callable(this, "_on_debug_apply"));
	fov_gizmo_button->connect("pressed", Callable(this, "_on_fov_gizmo_button_pressed"));
	show_fps_toggle->connect("toggled", Callable(this, "_on_show_fps_toggled"));
	visual_filters_toggle->connect("toggled", Callable(this, "_on_visual_filters_toggled"));
	free_mode_toggle->connect("toggled", Callable(this, "_on_free_mode_toggled"));
	free_speed_slider->connect("value_changed", Callable(this, "_on_free_speed_changed"));
	detached_camera_toggle->connect("toggled", Callable(this, "_on_detached_camera_toggled"));
	foot_ik_follow_toggle->connect("toggled", Callable(this, "_on_foot_ik_follow_toggled"));
	foot_ik_joint_graph_toggle->connect("toggled", Callable(this, "_on_foot_ik_joint_graph_toggled"));
	_foot_ik_record_toggle = memnew(CheckButton);
	_foot_ik_record_toggle->set_text("Record foot IK (F10 on/off, F11 mark)");
	_foot_ik_record_toggle->connect("toggled", Callable(this, "_on_foot_ik_record_toggled"));
	foot_ik_joint_graph_toggle->add_sibling(_foot_ik_record_toggle);
	foot_ik_residual_mode_toggle->connect("toggled", Callable(this, "_on_foot_ik_residual_mode_toggled"));
	foot_ik_phase_locked_mode_toggle->connect("toggled", Callable(this, "_on_foot_ik_phase_locked_mode_toggled"));
	skeleton_visible_toggle->connect("toggled", Callable(this, "_on_skeleton_visible_toggled"));
	slow_mo_slider->connect("value_changed", Callable(this, "_on_slow_mo_value_changed"));
	main_debug_button->connect("pressed", Callable(this, "_show_debug_page"));
	main_guide_button->connect("pressed", Callable(this, "_show_guide_page"));
	main_settings_button->connect("pressed", Callable(this, "_show_settings_page"));
	main_close_app_button->connect("pressed", Callable(this, "_close_app"));
	main_close_button->connect("pressed", Callable(this, "_close_debug"));
	guide_back_button->connect("pressed", Callable(this, "_show_debug_main"));
	anim_clips_button->connect("pressed", Callable(this, "_show_anim_page"));
	object_list_button->connect("pressed", Callable(this, "_show_object_page"));
	character_list_button->connect("pressed", Callable(this, "_show_character_page"));
	debug_back_button->connect("pressed", Callable(this, "_show_debug_main"));
	vision_button->connect("pressed", Callable(this, "_show_vision_page"));
	settings_menu->connect("back_requested", Callable(this, "_show_debug_main"));
	vision_panel->connect("back_requested", Callable(this, "_show_debug_main"));
	anim_back_button->connect("pressed", Callable(this, "_show_debug_page"));
	object_back_button->connect("pressed", Callable(this, "_show_debug_page"));
	character_back_button->connect("pressed", Callable(this, "_show_debug_page"));
	show_fps_toggle->set_pressed(show_fps_debug);
	fps_label->set_visible(show_fps_debug);
	CheckButton *detail_toggle = memnew(CheckButton); // (task 101) next to "show FPS": the GPU, CPU, RAM and VRAM numbers
	detail_toggle->set_text("Detailed performance (GPU, CPU, RAM, VRAM)");
	detail_toggle->connect("toggled", Callable(this, "_on_perf_detail_toggled"));
	show_fps_toggle->get_parent()->add_child(detail_toggle);
	show_fps_toggle->get_parent()->move_child(detail_toggle, show_fps_toggle->get_index() + 1);
}

void Hud::_process(double p_delta) {
	if (fps_label == nullptr) {
		return;
	}
	if (_swap_frames_left > 0) { // the character swap waits two frames so its status message paints first
		_swap_frames_left--;
		if (_swap_frames_left == 0) {
			Node *player = _player();
			Object *body = player != nullptr ? (Object *)player->get("body") : nullptr;
			const String model_path = _swap_info.get("model_path", "");
			if (body != nullptr) {
				body->call("swap_character", ResourceLoader::get_singleton()->load(model_path));
			}
			_character_swap_in_progress = false;
			character_status_label->hide();
			_refresh_character_list();
			toast(String("Switched to ") + String(_swap_info.get("display_name", model_path.get_file())));
		}
	}
	if (!fps_label->is_visible()) {
		return;
	}
	if (_perf_detail) {
		_sample_gpu_passes();
	}
	_fps_refresh_left -= p_delta;
	if (_fps_refresh_left <= 0.0) {
		fps_label->set_text(_perf_detail ? _perf_text() : vformat("%d FPS", roundi(Engine::get_singleton()->get_frames_per_second())));
		_fps_refresh_left = _perf_detail ? 0.5 : 0.25;
	}
}

void Hud::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (death_overlay == nullptr) {
		return;
	}
	if (death_overlay->is_visible()) {
		if (p_event->is_action_pressed("interact")) {
			get_tree()->set_pause(false);
			get_tree()->reload_current_scene();
		}
		get_viewport()->set_input_as_handled();
	} else if (note_overlay->is_visible() && (p_event->is_action_pressed("interact") || p_event->is_action_pressed("pause"))) {
		note_overlay->hide();
		get_tree()->set_pause(false);
		get_viewport()->set_input_as_handled();
	} else if (inv_overlay->is_visible() && (p_event->is_action_pressed("inventory") || p_event->is_action_pressed("pause"))) {
		toggle_inventory();
		get_viewport()->set_input_as_handled();
	} else if (debug_overlay->is_visible() && p_event->is_action_pressed("pause")) {
		_on_escape_pressed();
		get_viewport()->set_input_as_handled();
	} else if (debug_overlay->is_visible() && (p_event->is_action_pressed("debug_menu") || p_event->is_action_pressed("inventory"))) {
		toggle_debug();
		get_viewport()->set_input_as_handled();
	} else if (p_event->is_action_pressed("pause")) {
		_on_escape_pressed();
		get_viewport()->set_input_as_handled();
	} else if (p_event->is_action_pressed("debug_menu")) {
		toggle_debug();
		get_viewport()->set_input_as_handled();
	}
}

void Hud::bind_inventory(Inventory *p_inventory) {
	_inventory = p_inventory;
	_inventory->connect("changed", Callable(this, "_refresh_inventory"));
	for (int i = 0; i < _inventory->capacity; i++) {
		Button *button = memnew(Button);
		button->set_custom_minimum_size(Vector2(112, 64));
		button->connect("pressed", Callable(this, "_on_slot_pressed").bind(i));
		slot_grid->add_child(button);
		_slot_buttons.push_back(button);
	}
	_refresh_object_list();
}

void Hud::bind_health(Health *p_health) {
	_health = p_health;
	_health->connect("changed", Callable(this, "_set_health"));
	_health->connect("damaged", Callable(this, "_on_player_damaged"));
	_set_health(_health->current, _health->max_health);
}

void Hud::bind_weapon(PistolWeapon *p_weapon) {
	_weapons.push_back(ObjectID(p_weapon->get_instance_id()));
	p_weapon->connect("ammo_changed", Callable(this, "_set_ammo").bind(p_weapon));
}

void Hud::_set_health(double p_current, double p_max_value) {
	health_bar->set_max(p_max_value);
	health_bar->set_value(p_current);
}

void Hud::_on_player_damaged(double) {
	if (_hurt_tween.is_valid()) {
		_hurt_tween->kill();
	}
	Color c = hurt_flash->get_color();
	c.a = 0.35f;
	hurt_flash->set_color(c);
	_hurt_tween = create_tween();
	_hurt_tween->tween_property(hurt_flash, "color:a", 0.0, 0.45);
}

void Hud::_set_ammo(int p_magazine, int p_reserve, Object *p_source) {
	bool any_out = false;
	for (const ObjectID &id : _weapons) {
		PistolWeapon *firearm = Object::cast_to<PistolWeapon>(ObjectDB::get_instance(id));
		any_out = any_out || (firearm != nullptr && firearm->get_equipped());
	}
	ammo_label->set_visible(any_out);
	PistolWeapon *source = Object::cast_to<PistolWeapon>(p_source);
	if (source != nullptr && source->get_equipped()) {
		ammo_label->set_text(vformat("%d / %d", p_magazine, p_reserve));
	}
}

void Hud::show_death() {
	death_overlay->show();
	set_prompt("");
	get_tree()->set_pause(true);
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
}

void Hud::set_prompt(const String &p_text) {
	prompt_label->set_text(p_text);
	prompt_label->set_visible(!p_text.is_empty());
}

// The center dot is a first-person aiming reference - meaningless once the camera isn't riding on the character's own view anymore.
void Hud::set_center_dot_visible(bool p_visible) {
	center_dot->set_visible(p_visible);
}

void Hud::set_stamina(double p_value, double p_max_value) {
	stamina_bar->set_max(p_max_value);
	stamina_bar->set_value(p_value);
	stamina_bar->set_visible(p_value < p_max_value - 0.01);
}

void Hud::toast(const String &p_message) {
	toast_label->set_text(p_message);
	Color m = toast_label->get_modulate();
	m.a = 1.0f;
	toast_label->set_modulate(m);
	toast_label->show();
	if (_toast_tween.is_valid()) {
		_toast_tween->kill();
	}
	_toast_tween = create_tween();
	_toast_tween->tween_interval(1.6);
	_toast_tween->tween_property(toast_label, "modulate:a", 0.0, 0.6);
}

void Hud::show_note(const String &p_text) {
	note_text->set_text(p_text);
	note_overlay->show();
	set_prompt("");
	get_tree()->set_pause(true);
}

void Hud::toggle_inventory() {
	if (note_overlay->is_visible() || _inventory == nullptr) {
		return;
	}
	if (inv_overlay->is_visible()) {
		inv_overlay->hide();
		inventory_hint->show();
		get_tree()->set_pause(false);
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
	} else {
		_selected = -1;
		_refresh_inventory();
		inv_overlay->show();
		inventory_hint->hide();
		set_prompt("");
		get_tree()->set_pause(true);
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	}
}

void Hud::_refresh_inventory() {
	if (_inventory == nullptr) {
		return;
	}
	for (int i = 0; i < (int)_slot_buttons.size(); i++) {
		Button *button = _slot_buttons[i];
		const Dictionary slot = _inventory->slots[i];
		if (slot.is_empty()) {
			button->set_text("—");
			button->set_disabled(true);
		} else {
			Ref<Item> item = slot["item"];
			String text = item->display_name;
			if ((int)slot["count"] > 1) {
				text += vformat("\n×%d", (int)slot["count"]);
			}
			button->set_text(text);
			button->set_disabled(false);
		}
		button->set_modulate(i == _selected ? Color(1.0f, 0.85f, 0.5f) : Color(1, 1, 1));
	}
	const bool has_selection = _selected >= 0 && !Dictionary(_inventory->slots[_selected]).is_empty();
	use_button->set_disabled(!has_selection);
	drop_button->set_disabled(!has_selection);
	use_button->set_text("Use");
	if (has_selection) {
		Ref<Item> selected_item = Dictionary(_inventory->slots[_selected])["item"];
		if (selected_item->kind == Item::WEAPON) {
			Node *player = _player();
			const bool equipped = player != nullptr && (bool)player->call("is_item_equipped", selected_item);
			use_button->set_text(equipped ? "Unequip" : "Equip");
		}
		desc_label->set_text(selected_item->description);
	} else {
		desc_label->set_text("");
	}
	_refresh_object_list();
}

// Esc once opens / closes the menu. A second Esc within ESCAPE_DOUBLE_PRESS_SEC undoes that and flips the mouse instead.
void Hud::_on_escape_pressed() {
	const double now = (double)Time::get_singleton()->get_ticks_msec() / 1000.0;
	if (now - _last_escape_time <= ESCAPE_DOUBLE_PRESS_SEC) {
		_last_escape_time = -1.0;
		if (debug_overlay->is_visible()) {
			_close_debug();
		}
		Input::get_singleton()->set_mouse_mode(_mouse_mode_before_escape == (int)Input::MOUSE_MODE_VISIBLE ? Input::MOUSE_MODE_CAPTURED : Input::MOUSE_MODE_VISIBLE);
		return;
	}
	_last_escape_time = now;
	_mouse_mode_before_escape = (int)Input::get_singleton()->get_mouse_mode();
	toggle_debug();
}

void Hud::toggle_debug() {
	if (note_overlay->is_visible() || inv_overlay->is_visible()) {
		return;
	}
	if (debug_overlay->is_visible()) {
		_close_debug();
	} else {
		_open_debug();
	}
}

void Hud::_open_debug() {
	Node *p = _player();
	if (p != nullptr && p->has_method("set_eye_offset")) {
		const Vector3 v = p->get("eye_offset");
		debug_field_x->set_text(vformat("%.3f", v.x));
		debug_field_y->set_text(vformat("%.3f", v.y));
		debug_field_z->set_text(vformat("%.3f", v.z));
	}
	_build_anim_list(p);
	Node *foot_follow = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	foot_ik_follow_toggle->set_visible(foot_follow != nullptr);
	foot_ik_residual_mode_toggle->set_visible(foot_follow != nullptr);
	foot_ik_phase_locked_mode_toggle->set_visible(foot_follow != nullptr);
	if (foot_follow != nullptr) {
		foot_ik_follow_toggle->set_pressed_no_signal((bool)foot_follow->call("is_stair_foot_follow_enabled"));
		foot_ik_residual_mode_toggle->set_pressed_no_signal((bool)foot_follow->call("is_residual_stair_mode"));
		foot_ik_phase_locked_mode_toggle->set_pressed_no_signal((bool)foot_follow->call("is_phase_locked_mode"));
	}
	Node *joint_graph = get_tree()->get_first_node_in_group("foot_ik_joint_history_graph");
	foot_ik_joint_graph_toggle->set_visible(joint_graph != nullptr);
	if (joint_graph != nullptr) {
		foot_ik_joint_graph_toggle->set_pressed_no_signal((bool)joint_graph->call("is_graph_visible"));
	}
	FootIkRecorder *recorder = Object::cast_to<FootIkRecorder>(get_tree()->get_first_node_in_group("foot_ik_recorder"));
	_foot_ik_record_toggle->set_visible(recorder != nullptr);
	if (recorder != nullptr) {
		_foot_ik_record_toggle->set_pressed_no_signal(recorder->get_recording());
	}
	_show_debug_main();
	debug_overlay->show();
	set_prompt("");
	get_tree()->set_pause(true);
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
}

void Hud::_close_debug() {
	debug_overlay->hide();
	get_tree()->set_pause(false);
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
}

void Hud::_close_app() {
	get_tree()->set_pause(false);
	get_tree()->quit();
}

// A scene can add its own page to the menu: a button on the main page that opens `content` (any Control) with a Back button.
void Hud::add_menu_page(const String &p_title, Control *p_content) {
	PanelContainer *page = memnew(PanelContainer);
	MarginContainer *margin = memnew(MarginContainer);
	const char *sides[4] = { "left", "right", "top", "bottom" };
	for (const char *side : sides) {
		margin->add_theme_constant_override(String("margin_") + side, 14);
	}
	VBoxContainer *box = memnew(VBoxContainer);
	Label *heading = memnew(Label);
	heading->set_text(p_title);
	Button *back = memnew(Button);
	back->set_text("Back");
	back->connect("pressed", Callable(this, "_show_debug_main"));
	box->add_child(heading);
	box->add_child(p_content);
	box->add_child(back);
	margin->add_child(box);
	page->add_child(margin);
	page->hide();
	main_panel->get_parent()->add_child(page);
	_extra_pages.push_back(page);
	Button *open_button = memnew(Button);
	open_button->set_text(p_title);
	open_button->connect("pressed", Callable(this, "_show_extra_page").bind(page, p_content));
	main_debug_button->add_sibling(open_button);
}

void Hud::_show_extra_page(Control *p_page, Control *p_content) {
	_show_debug_main();
	main_panel->hide();
	if (p_content->has_method("refresh")) {
		p_content->call("refresh");
	}
	p_page->show();
}

// Hides every page of the debug menu except p_keep (the menu is one overlay with pages shown / hidden in place).
void Hud::_hide_pages(Control *p_keep) {
	Control *pages[] = { main_panel, guide_panel, debug_panel, settings_menu, vision_panel, object_panel, character_panel, anim_panel_anchor };
	for (Control *page : pages) {
		if (page != p_keep) {
			page->hide();
		}
	}
	for (Control *extra : _extra_pages) {
		extra->hide();
	}
}

void Hud::_show_debug_main() {
	_hide_pages(main_panel);
	main_panel->show();
}

void Hud::_show_guide_page() {
	_hide_pages(guide_panel);
	guide_panel->show();
}

void Hud::_show_settings_page() {
	_hide_pages(settings_menu);
	settings_menu->show();
	settings_menu->call("refresh");
}

void Hud::_show_debug_page() {
	_hide_pages(debug_panel);
	debug_panel->show();
}

void Hud::_show_vision_page() {
	_hide_pages(vision_panel);
	vision_panel->show();
	vision_panel->call("open");
}

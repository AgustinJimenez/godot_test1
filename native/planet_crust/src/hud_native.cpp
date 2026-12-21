#include "hud_native.h"
#include "character_catalog_native.h"

#include "foot_ik_recorder_native.h"
#include "perf_probe_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/interval_tweener.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
const double ESCAPE_DOUBLE_PRESS_SEC = 0.4;
const double FREE_SPEED_MIN = 2.0;
const double FREE_SPEED_MAX = 18000.0;
const char *const DBG = "DebugOverlay/Center/DebugPanel/DebugMargin/DebugVBox/";

// item kinds in the order the object list shows them, with their headings
const int ITEM_GROUP_ORDER[5] = { Item::WEAPON, Item::CONSUMABLE, Item::AMMO, Item::KEY, Item::MISC };
String group_name(int p_kind) {
	switch (p_kind) {
		case Item::WEAPON:
			return "WEAPONS";
		case Item::CONSUMABLE:
			return "CONSUMABLES";
		case Item::AMMO:
			return "AMMUNITION";
		case Item::KEY:
			return "KEY ITEMS";
		default:
			return "MISCELLANEOUS";
	}
}

int roundi(double p_value) {
	return (int)std::lround(p_value);
}
} // namespace

#define BIND_M(NAME, ...) ClassDB::bind_method(D_METHOD(#NAME, ##__VA_ARGS__), &Hud::NAME);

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

void Hud::_show_anim_page() {
	_hide_pages(anim_panel_anchor);
	anim_panel_anchor->show();
}

void Hud::_show_object_page() {
	_build_object_list();
	_hide_pages(object_panel);
	object_panel->show();
	_refresh_object_list();
}

void Hud::_show_character_page() {
	_build_character_list();
	_hide_pages(character_panel);
	character_panel->show();
	_refresh_character_list();
}

void Hud::_build_object_list() {
	if (_object_list_built) {
		return;
	}
	_object_list_built = true;
	Ref<Resource> catalog = ResourceLoader::get_singleton()->load("res://items/gameplay_items.tres");
	if (catalog.is_null()) {
		return;
	}
	const Array all_items = catalog->get("items");
	for (int kind : ITEM_GROUP_ORDER) {
		std::vector<Ref<Item>> group_items;
		for (int i = 0; i < all_items.size(); i++) {
			Ref<Item> item = all_items[i];
			if (item.is_valid() && item->kind == kind) {
				group_items.push_back(item);
			}
		}
		if (group_items.empty()) {
			continue;
		}
		Label *header = memnew(Label);
		header->set_text(group_name(kind));
		header->add_theme_color_override("font_color", Color(0.6f, 0.7f, 1, 1));
		header->add_theme_font_size_override("font_size", 14);
		object_list->add_child(header);
		for (const Ref<Item> &item : group_items) {
			_add_object_row(item);
		}
	}
}

void Hud::_add_object_row(const Ref<Item> &p_item) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 8);
	object_list->add_child(row);

	Label *name_label = memnew(Label);
	name_label->set_text(p_item->display_name);
	name_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(name_label);

	Label *count_label = memnew(Label);
	count_label->set_custom_minimum_size(Vector2(72, 0));
	count_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	row->add_child(count_label);

	Button *add_button = memnew(Button);
	add_button->set_custom_minimum_size(Vector2(72, 0));
	add_button->set_text("Add");
	add_button->connect("pressed", Callable(this, "_on_debug_add_item").bind(p_item));
	row->add_child(add_button);

	Button *equip_button = nullptr;
	if (p_item->kind == Item::WEAPON) {
		equip_button = memnew(Button);
		equip_button->set_custom_minimum_size(Vector2(84, 0));
		equip_button->set_text("Equip");
		equip_button->connect("pressed", Callable(this, "_on_debug_equip_item").bind(p_item));
		row->add_child(equip_button);
	}

	Dictionary entry;
	entry["item"] = p_item;
	entry["count_label"] = count_label;
	entry["add_button"] = add_button;
	entry["equip_button"] = equip_button != nullptr ? Variant(equip_button) : Variant();
	_object_rows.push_back(entry);
}

void Hud::_refresh_object_list() {
	if (!_object_list_built || _inventory == nullptr) {
		return;
	}
	Node *player = _player();
	for (int i = 0; i < _object_rows.size(); i++) {
		const Dictionary row = _object_rows[i];
		Ref<Item> item = row["item"];
		const int count = _inventory->count_of(item);
		Label *count_label = Object::cast_to<Label>(row["count_label"]);
		Button *add_button = Object::cast_to<Button>(row["add_button"]);
		count_label->set_text(vformat("Owned: %d", count));
		const bool owned = item->max_stack == 1 && count > 0;
		add_button->set_disabled(owned);
		add_button->set_text(owned ? "Owned" : "Add");
		Button *equip_button = Object::cast_to<Button>(row["equip_button"]);
		if (equip_button == nullptr) {
			continue;
		}
		const bool equipped = player != nullptr && (bool)player->call("is_item_equipped", item);
		equip_button->set_text(equipped ? "Equipped" : "Equip");
		equip_button->set_disabled(equipped);
	}
}

// Lists whatever CharacterCatalog.list_all() finds on disk - the same catalog the character editor tool builds / persists.
// Built lazily, once.
void Hud::_build_character_list() {
	if (_character_list_built) {
		return;
	}
	_character_list_built = true;
	Dictionary catalog = CharacterCatalog::list_all();
	Array kind_ids = catalog.keys();
	std::vector<String> ids;
	for (int i = 0; i < kind_ids.size(); i++) {
		ids.push_back(kind_ids[i]);
	}
	auto display = [&](const String &p_id) {
		const Dictionary info = catalog[p_id];
		return String(info.get("display_name", p_id));
	};
	std::sort(ids.begin(), ids.end(), [&](const String &a, const String &b) { return display(a) < display(b); });
	for (const String &id : ids) {
		_add_character_row(catalog[id]);
	}
	if (ids.empty()) {
		Label *empty_label = memnew(Label);
		empty_label->set_text("No catalog characters yet - import one in the character editor tool.");
		empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD);
		character_list->add_child(empty_label);
	}
}

void Hud::_add_character_row(const Dictionary &p_info) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 8);
	character_list->add_child(row);

	Label *name_label = memnew(Label);
	name_label->set_text(String(p_info.get("display_name", p_info.get("kind_id", "?"))));
	name_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(name_label);

	Button *select_button = memnew(Button);
	select_button->set_custom_minimum_size(Vector2(84, 0));
	select_button->set_text("Select");
	select_button->connect("pressed", Callable(this, "_on_character_button_pressed").bind(p_info));
	row->add_child(select_button);

	Dictionary entry;
	entry["info"] = p_info;
	entry["select_button"] = select_button;
	_character_rows.push_back(entry);
}

void Hud::_refresh_character_list() {
	for (int i = 0; i < _character_rows.size(); i++) {
		const Dictionary row = _character_rows[i];
		Object::cast_to<Button>(row["select_button"])->set_disabled(_character_swap_in_progress);
	}
}

// Rebaking a full retargeted clip library onto an arbitrary skeleton isn't instant: shows a status message and disables the list
// for two frames before doing the actual swap (see _process), so the message paints before the hitch.
void Hud::_on_character_button_pressed(const Dictionary &p_info) {
	if (_character_swap_in_progress) {
		return;
	}
	Node *player = _player();
	if (player == nullptr || player->get("body").operator Object *() == nullptr) {
		return;
	}
	const String model_path = p_info.get("model_path", "");
	if (!ResourceLoader::get_singleton()->exists(model_path)) {
		toast(vformat("Character asset missing: %s", model_path));
		return;
	}
	const String display_name = p_info.get("display_name", model_path.get_file());
	_character_swap_in_progress = true;
	_swap_info = p_info.duplicate();
	_swap_info["display_name"] = display_name;
	character_status_label->set_text(vformat("Loading %s...", display_name));
	character_status_label->show();
	_refresh_character_list();
	_swap_frames_left = 2;
}

void Hud::_on_debug_add_item(const Ref<Item> &p_item) {
	if (_inventory == nullptr) {
		return;
	}
	if (_inventory->add_item(p_item, 1) == 0) {
		toast("Added " + p_item->display_name);
	} else {
		toast("Inventory full");
	}
	_refresh_object_list();
}

void Hud::_on_debug_equip_item(const Ref<Item> &p_item) {
	if (_inventory == nullptr) {
		return;
	}
	if (_inventory->count_of(p_item) == 0 && _inventory->add_item(p_item, 1) != 0) {
		toast("Inventory full");
		return;
	}
	Node *player = _player();
	if (player == nullptr || !player->has_method("toggle_equip_item")) {
		return;
	}
	if (!(bool)player->call("is_item_equipped", p_item)) {
		player->call("toggle_equip_item", p_item);
	}
	toast("Equipped " + p_item->display_name);
	_refresh_inventory();
}

// Lazily builds one section (label + buttons) per group returned by PlayerBody.get_animation_groups(), so this can't drift out of sync
// with whatever clips actually exist.
void Hud::_build_anim_list(Node *p_player) {
	if (_anim_list_built || p_player == nullptr) {
		return;
	}
	Object *body_obj = p_player->get("body");
	PlayerBody *body = Object::cast_to<PlayerBody>(body_obj);
	if (body == nullptr) {
		return;
	}
	_anim_list_built = true;
	const Dictionary groups = body->get_animation_groups();
	const Array group_names = groups.keys();
	for (int g = 0; g < group_names.size(); g++) {
		Label *header = memnew(Label);
		header->set_text(String(group_names[g]).to_upper());
		header->add_theme_color_override("font_color", Color(0.6f, 0.7f, 1, 1));
		header->add_theme_font_size_override("font_size", 13);
		anim_list->add_child(header);
		const Array clips = groups[group_names[g]];
		for (int c = 0; c < clips.size(); c++) {
			const StringName anim_name = clips[c];
			Button *button = memnew(Button);
			button->set_text(anim_name == StringName("unarmed_idle") ? String("Default") : String(anim_name));
			button->connect("pressed", Callable(this, "_on_anim_button_pressed").bind(anim_name));
			anim_list->add_child(button);
		}
	}
}

void Hud::_on_anim_button_pressed(const StringName &p_anim_name) {
	Node *player = _player();
	PlayerBody *body = player != nullptr ? Object::cast_to<PlayerBody>(player->get("body").operator Object *()) : nullptr;
	if (body != nullptr) {
		body->call("play_debug_anim", p_anim_name);
	}
}

void Hud::_on_fov_gizmo_button_pressed() {
	Node *player = _player();
	if (player == nullptr || !player->has_method("toggle_fov_gizmo")) {
		return;
	}
	player->call("toggle_fov_gizmo");
	fov_gizmo_button->set_text((bool)player->get("show_fov_gizmo") ? "FOV Gizmo: ON" : "FOV Gizmo: OFF");
}

void Hud::_on_perf_detail_toggled(bool p_enabled) {
	_perf_detail = p_enabled;
	_gpu_passes.clear();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs->has_method("set_frame_profiling_enabled")) {
		rs->call("set_frame_profiling_enabled", p_enabled); // (the renderer stamps each pass; costs a little: only while shown)
	}
	const RID viewport_rid = get_viewport()->get_viewport_rid();
	rs->viewport_set_measure_render_time(viewport_rid, p_enabled); // (the GPU time costs a little: only while shown)
	_perf_cpu_last = -1.0;
	if (p_enabled) { // (the lines are wide: the label spans the top right corner and its text ends at the edge)
		fps_label->set_anchor(SIDE_LEFT, 1.0f);
		fps_label->set_anchor(SIDE_RIGHT, 1.0f);
		fps_label->set_offset(SIDE_LEFT, -420.0f);
		fps_label->set_offset(SIDE_RIGHT, -14.0f);
		fps_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	}
	if (p_enabled && !fps_label->is_visible()) {
		show_fps_toggle->set_pressed(true);
	}
	_fps_refresh_left = 0.0;
}

// FPS, frame time, GPU time, the render thread's CPU time, draw calls, triangles, VRAM, RAM and the process's CPU load (all cores = 100 %).
String Hud::_perf_text() {
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID viewport_rid = get_viewport()->get_viewport_rid();
	const double fps = Engine::get_singleton()->get_frames_per_second();
	const double gpu = rs->viewport_get_measured_render_time_gpu(viewport_rid);
	const double render_cpu = rs->viewport_get_measured_render_time_cpu(viewport_rid);
	const RenderingServer::ViewportRenderInfoType visible = RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE;
	const int calls = rs->viewport_get_render_info(viewport_rid, visible, RenderingServer::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME);
	const int prims = rs->viewport_get_render_info(viewport_rid, visible, RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME);
	const double video = (double)Performance::get_singleton()->get_monitor(Performance::RENDER_VIDEO_MEM_USED) / 1048576.0;
	const double ram = PerfProbe::memory_mb();
	String load_text = "n/a";
	const double cpu_now = PerfProbe::cpu_seconds();
	const double now = (double)Time::get_singleton()->get_ticks_msec() / 1000.0;
	if (cpu_now >= 0.0 && _perf_cpu_last >= 0.0 && now > _perf_time_last) {
		load_text = vformat("%d %%", roundi(100.0 * (cpu_now - _perf_cpu_last) / ((now - _perf_time_last) * std::fmax((double)PerfProbe::cores(), 1.0))));
	}
	_perf_cpu_last = cpu_now;
	_perf_time_last = now;
	String text = vformat("%d FPS  (%.1f ms)\nGPU %.1f ms | render CPU %.1f ms\nCPU load %s (%d cores)\nDraw calls %d | %.1f M triangles\nVRAM %d MB | RAM %d MB",
			roundi(fps), 1000.0 / std::fmax(fps, 1.0), gpu, render_cpu, load_text, OS::get_singleton()->get_processor_count(), calls, (double)prims / 1.0e6, roundi(video), roundi(ram));
	return text + _pass_text() + probe_text;
}

// Reads the renderer's per-pass timestamps once a frame: each area's time is the gap to the next stamp (names that start with < or > only mark a span).
void Hud::_sample_gpu_passes() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs->has_method("get_frame_profile_areas")) {
		return;
	}
	const int64_t frame = rs->call("get_frame_profile_frame");
	if (frame == _gpu_frame_seen) {
		return;
	}
	_gpu_frame_seen = frame;
	const Array areas = rs->call("get_frame_profile_areas");
	Dictionary now;
	for (int index = 0; index < areas.size() - 1; index++) {
		const Dictionary area = areas[index];
		const Dictionary next = areas[index + 1];
		const String name = area["name"];
		if (name.begins_with("<") || name.begins_with(">")) {
			continue;
		}
		now[name] = (double)now.get(name, 0.0) + (double)next["gpu_msec"] - (double)area["gpu_msec"];
	}
	const Array old_keys = _gpu_passes.keys();
	for (int i = 0; i < old_keys.size(); i++) {
		if (!now.has(old_keys[i])) {
			now[old_keys[i]] = 0.0;
		}
	}
	const Array keys = now.keys();
	for (int i = 0; i < keys.size(); i++) {
		const double target = now[keys[i]];
		const double current = _gpu_passes.get(keys[i], target);
		_gpu_passes[keys[i]] = Math::lerp(current, target, 0.05); // (a running average: steady numbers)
	}
}

// The passes by cost, each with its share of the GPU time and a bar: where a frame goes.
String Hud::_pass_text() {
	if (_gpu_passes.is_empty()) {
		return "";
	}
	std::vector<String> names;
	double total = 0.0;
	const Array keys = _gpu_passes.keys();
	for (int i = 0; i < keys.size(); i++) {
		names.push_back(keys[i]);
		total += (double)_gpu_passes[keys[i]];
	}
	std::sort(names.begin(), names.end(), [&](const String &a, const String &b) { return (double)_gpu_passes[a] > (double)_gpu_passes[b]; });
	String text = vformat("\n-- GPU by pass (%.1f ms) --", total);
	const int shown = std::min((int)names.size(), 10);
	for (int index = 0; index < shown; index++) {
		const double ms = _gpu_passes[names[index]];
		const double share = ms / std::fmax(total, 0.001);
		text += vformat("\n%s %4.1f ms %3d %%  %s", names[index].left(22).rpad(22), ms, roundi(share * 100.0), String("█").repeat(roundi(share * 14.0)));
	}
	return text;
}

void Hud::_on_show_fps_toggled(bool p_enabled) {
	show_fps_debug = p_enabled;
	fps_label->set_visible(p_enabled);
	_fps_refresh_left = 0.0;
}

// Toggles any full-screen post-process overlay in the "visual_filters" group.
void Hud::_on_visual_filters_toggled(bool p_enabled) {
	const TypedArray<Node> overlays = get_tree()->get_nodes_in_group("visual_filters");
	for (int i = 0; i < overlays.size(); i++) {
		if (CanvasItem *overlay = Object::cast_to<CanvasItem>(overlays[i])) {
			overlay->set_visible(p_enabled);
		}
	}
}

void Hud::_on_free_mode_toggled(bool p_enabled) {
	Node *player = _player();
	if (player != nullptr && player->has_method("set_free_mode")) {
		player->call("set_free_mode", p_enabled);
	}
}

// Free mode speed: the slider is the exponent, so the whole range from a stroll to crossing a planet is on one short slider.
void Hud::_on_free_speed_changed(double p_value) {
	const double speed = FREE_SPEED_MIN * std::pow(FREE_SPEED_MAX / FREE_SPEED_MIN, p_value);
	if (speed < 100.0) {
		free_speed_value_label->set_text(vformat("%d m/s", roundi(speed)));
	} else {
		free_speed_value_label->set_text(vformat("%d km/h", roundi(speed * 3.6)));
	}
	Node *player = _player();
	if (player != nullptr) {
		player->set("free_mode_speed", speed);
	}
}

void Hud::_on_detached_camera_toggled(bool p_enabled) {
	Node *player = _player();
	if (player != nullptr && player->has_method("set_detached_camera_active")) {
		player->call("set_detached_camera_active", p_enabled);
	}
}

void Hud::_on_foot_ik_follow_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_follow_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_stair_foot_follow_enabled", p_enabled);
	foot_ik_follow_toggle->set_pressed_no_signal((bool)controller->call("is_stair_foot_follow_enabled"));
}

void Hud::_on_foot_ik_joint_graph_toggled(bool p_enabled) {
	Node *graph = get_tree()->get_first_node_in_group("foot_ik_joint_history_graph");
	if (graph == nullptr) {
		foot_ik_joint_graph_toggle->set_pressed_no_signal(false);
		return;
	}
	graph->call("set_graph_visible", p_enabled);
}

void Hud::_on_foot_ik_record_toggled(bool p_enabled) {
	FootIkRecorder *recorder = Object::cast_to<FootIkRecorder>(get_tree()->get_first_node_in_group("foot_ik_recorder"));
	if (recorder != nullptr) {
		recorder->set_recording(p_enabled);
	}
}

void Hud::_on_foot_ik_residual_mode_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_residual_mode_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_residual_stair_mode", p_enabled);
}

void Hud::_on_foot_ik_phase_locked_mode_toggled(bool p_enabled) {
	Node *controller = get_tree()->get_first_node_in_group("foot_ik_camera_preset");
	if (controller == nullptr) {
		foot_ik_phase_locked_mode_toggle->set_pressed_no_signal(false);
		return;
	}
	controller->call("set_phase_locked_mode", p_enabled);
}

void Hud::_on_skeleton_visible_toggled(bool p_enabled) {
	Node *player = _player();
	PlayerBody *body = player != nullptr ? Object::cast_to<PlayerBody>(player->get("body").operator Object *()) : nullptr;
	if (body != nullptr) {
		body->set_skeleton_visible(p_enabled);
	}
}

// Engine.time_scale, not get_tree().paused: a global engine setting that takes effect as soon as the debug menu closes and the tree resumes.
void Hud::_on_slow_mo_value_changed(double p_value) {
	Engine::get_singleton()->set_time_scale(p_value);
	slow_mo_value_label->set_text(vformat("%d%%", roundi(p_value * 100.0)));
}

void Hud::_on_debug_apply() {
	const double x = debug_field_x->get_text().to_float();
	const double y = debug_field_y->get_text().to_float();
	const double z = debug_field_z->get_text().to_float();
	Node *player = _player();
	if (player != nullptr) {
		player->call("set_eye_offset", Vector3((real_t)x, (real_t)y, (real_t)z));
	}
	toast(vformat("EYE_OFFSET = (%.3f, %.3f, %.3f)", x, y, z));
}

void Hud::_on_slot_pressed(int p_index) {
	_selected = p_index;
	_refresh_inventory();
}

void Hud::_on_use_pressed() {
	if (_selected < 0 || Dictionary(_inventory->slots[_selected]).is_empty()) {
		return;
	}
	Ref<Item> item = Dictionary(_inventory->slots[_selected])["item"];
	if (item->kind == Item::WEAPON) {
		Node *player = _player();
		if (player == nullptr || !player->has_method("toggle_equip_item")) {
			return;
		}
		const bool equipped = (bool)player->call("toggle_equip_item", item);
		toast(String(equipped ? "Equipped " : "Unequipped ") + item->display_name);
	} else if (item->kind == Item::CONSUMABLE && item->heal_amount > 0 && _health != nullptr) {
		const double restored = _health->heal((double)item->heal_amount);
		if (restored <= 0.0) {
			toast("Health is already full");
		} else {
			_inventory->remove_at(_selected, 1);
			toast(vformat("Used %s (+%d HP)", item->display_name, (int)restored));
		}
	} else if (item->kind == Item::CONSUMABLE) {
		_inventory->remove_at(_selected, 1);
		toast("Used " + item->display_name);
	} else {
		toast("No use for that right now");
	}
	_refresh_inventory();
}

void Hud::_on_drop_pressed() {
	if (_selected < 0 || Dictionary(_inventory->slots[_selected]).is_empty()) {
		return;
	}
	Ref<Item> item = Dictionary(_inventory->slots[_selected])["item"];
	_inventory->remove_at(_selected, 1);
	Node3D *player = Object::cast_to<Node3D>(_inventory->get_parent());
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://levels/props/item_pickup.tscn");
	ItemPickup *pickup = scene.is_valid() ? Object::cast_to<ItemPickup>(scene->instantiate()) : nullptr;
	if (pickup != nullptr && player != nullptr) {
		pickup->item = item;
		pickup->count = 1;
		get_tree()->get_current_scene()->add_child(pickup);
		const Vector3 forward = -player->get_global_transform().basis.get_column(2);
		pickup->set_global_position(player->get_global_position() + forward * 0.9f + Vector3(0, 0.05f, 0));
	}
	toast("Dropped " + item->display_name);
	_refresh_inventory();
}

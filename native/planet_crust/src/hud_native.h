#pragma once

// Native port of ui/hud.gd: interaction prompt, stamina / health bars, toasts, note reader, inventory screen and the debug menu (pages shown in place).
// The overlays pause the tree; the HUD itself runs with PROCESS_MODE_ALWAYS (set in hud.tscn) so it can close them.

#include "game_items_native.h"
#include "pistol_weapon_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/progress_bar.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

#include <vector>

namespace godot {

class Hud : public CanvasLayer {
	GDCLASS(Hud, CanvasLayer)

public:
	bool show_fps_debug = true;
	String probe_text; // set by whatever measures the cost of each kind of thing: lines shown under the pass list

private:
	Inventory *_inventory = nullptr;
	Health *_health = nullptr;
	std::vector<ObjectID> _weapons;
	std::vector<Button *> _slot_buttons;
	int _selected = -1;
	Ref<Tween> _toast_tween;
	Ref<Tween> _hurt_tween;
	double _fps_refresh_left = 0.0;
	Dictionary _gpu_passes;
	int64_t _gpu_frame_seen = -1;
	bool _perf_detail = false;
	double _perf_cpu_last = -1.0;
	double _perf_time_last = 0.0;
	double _last_escape_time = -1.0;
	std::vector<Control *> _extra_pages;
	int _mouse_mode_before_escape = 2; // Input.MOUSE_MODE_CAPTURED
	bool _object_list_built = false;
	Array _object_rows;
	Array _character_rows;
	bool _anim_list_built = false;
	bool _character_list_built = false;
	bool _character_swap_in_progress = false;
	CheckButton *_foot_ik_record_toggle = nullptr;
	int _swap_frames_left = 0;
	Dictionary _swap_info;

	Label *fps_label = nullptr;
	ColorRect *center_dot = nullptr;
	Label *prompt_label = nullptr;
	ProgressBar *stamina_bar = nullptr;
	ProgressBar *health_bar = nullptr;
	Label *ammo_label = nullptr;
	Label *inventory_hint = nullptr;
	ColorRect *hurt_flash = nullptr;
	Control *death_overlay = nullptr;
	Label *toast_label = nullptr;
	Control *note_overlay = nullptr;
	Label *note_text = nullptr;
	Control *inv_overlay = nullptr;
	GridContainer *slot_grid = nullptr;
	Label *desc_label = nullptr;
	Button *use_button = nullptr;
	Button *drop_button = nullptr;
	Control *debug_overlay = nullptr;
	PanelContainer *main_panel = nullptr;
	Button *main_guide_button = nullptr;
	Button *main_settings_button = nullptr;
	Button *main_debug_button = nullptr;
	Button *main_close_app_button = nullptr;
	Button *main_close_button = nullptr;
	PanelContainer *guide_panel = nullptr;
	PanelContainer *debug_panel = nullptr;
	LineEdit *debug_field_x = nullptr;
	LineEdit *debug_field_y = nullptr;
	LineEdit *debug_field_z = nullptr;
	Button *fov_gizmo_button = nullptr;
	CheckButton *show_fps_toggle = nullptr;
	CheckButton *foot_ik_follow_toggle = nullptr;
	CheckButton *foot_ik_joint_graph_toggle = nullptr;
	CheckButton *foot_ik_residual_mode_toggle = nullptr;
	CheckButton *foot_ik_phase_locked_mode_toggle = nullptr;
	HSlider *free_speed_slider = nullptr;
	Label *free_speed_value_label = nullptr;
	Label *slow_mo_value_label = nullptr;
	Control *settings_menu = nullptr;
	Control *vision_panel = nullptr;
	PanelContainer *object_panel = nullptr;
	VBoxContainer *object_list = nullptr;
	PanelContainer *character_panel = nullptr;
	Label *character_status_label = nullptr;
	VBoxContainer *character_list = nullptr;
	Control *anim_panel_anchor = nullptr;
	VBoxContainer *anim_list = nullptr;

	template <class T>
	T *_n(const char *p_path) const {
		return Object::cast_to<T>(get_node_or_null(NodePath(p_path)));
	}
	Node *_player() const;
	void _hide_pages(Control *p_keep = nullptr);

protected:
	static void _bind_methods();

public:
	bool get_show_fps_debug() const { return show_fps_debug; }
	void set_show_fps_debug(bool p_value) { show_fps_debug = p_value; }
	String get_probe_text() const { return probe_text; }
	void set_probe_text(const String &p_value) { probe_text = p_value; }

	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;

	void bind_inventory(Inventory *p_inventory);
	void bind_health(Health *p_health);
	void bind_weapon(PistolWeapon *p_weapon);
	void _set_health(double p_current, double p_max_value);
	void _on_player_damaged(double p_amount);
	void _set_ammo(int p_magazine, int p_reserve, Object *p_source);
	void show_death();
	void set_prompt(const String &p_text);
	void set_center_dot_visible(bool p_visible);
	void set_stamina(double p_value, double p_max_value);
	void toast(const String &p_message);
	void show_note(const String &p_text);
	void toggle_inventory();
	void _refresh_inventory();
	void _on_escape_pressed();
	void toggle_debug();
	void _open_debug();
	void _close_debug();
	void _close_app();
	void add_menu_page(const String &p_title, Control *p_content);
	void _show_extra_page(Control *p_page, Control *p_content);
	void _show_debug_main();
	void _show_guide_page();
	void _show_settings_page();
	void _show_debug_page();
	void _show_vision_page();
	void _show_anim_page();
	void _show_object_page();
	void _show_character_page();
	void _build_object_list();
	void _add_object_row(const Ref<Item> &p_item);
	void _refresh_object_list();
	void _build_character_list();
	void _add_character_row(const Dictionary &p_info);
	void _refresh_character_list();
	void _on_character_button_pressed(const Dictionary &p_info);
	void _on_debug_add_item(const Ref<Item> &p_item);
	void _on_debug_equip_item(const Ref<Item> &p_item);
	void _build_anim_list(Node *p_player);
	void _on_anim_button_pressed(const StringName &p_anim_name);
	void _on_fov_gizmo_button_pressed();
	void _on_perf_detail_toggled(bool p_enabled);
	String _perf_text();
	void _sample_gpu_passes();
	String _pass_text();
	void _on_show_fps_toggled(bool p_enabled);
	void _on_visual_filters_toggled(bool p_enabled);
	void _on_free_mode_toggled(bool p_enabled);
	void _on_free_speed_changed(double p_value);
	void _on_detached_camera_toggled(bool p_enabled);
	void _on_foot_ik_follow_toggled(bool p_enabled);
	void _on_foot_ik_joint_graph_toggled(bool p_enabled);
	void _on_foot_ik_record_toggled(bool p_enabled);
	void _on_foot_ik_residual_mode_toggled(bool p_enabled);
	void _on_foot_ik_phase_locked_mode_toggled(bool p_enabled);
	void _on_skeleton_visible_toggled(bool p_enabled);
	void _on_slow_mo_value_changed(double p_value);
	void _on_debug_apply();
	void _on_slot_pressed(int p_index);
	void _on_use_pressed();
	void _on_drop_pressed();
};

} // namespace godot

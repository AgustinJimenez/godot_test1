#pragma once

// Native ports of ui/settings_menu.gd (the pause menu's graphics page: presentation only, the GraphicsSettings autoload keeps the behaviour and the
// persistence) and ui/vision_debug_panel.gd (live-tunable atmosphere panel: edits the current scene's Environment directly).

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scroll_container.hpp>

#include <map>
#include <vector>

namespace godot {

class SettingsMenu : public PanelContainer {
	GDCLASS(SettingsMenu, PanelContainer)

	struct SliderRow {
		HSlider *slider = nullptr;
		Label *value_label = nullptr;
		double scale = 1.0;
		double offset = 0.0;
	};
	struct DisplayRow {
		OptionButton *options = nullptr;
		int first = 0;
	};

	std::vector<Button *> preset_buttons;
	bool syncing = false;
	Label *aa_hint = nullptr;
	OptionButton *tone_mapper = nullptr;
	CheckButton *hdr = nullptr;
	OptionButton *cloud_quality = nullptr;
	std::map<String, OptionButton *> look_options;
	std::map<String, CheckButton *> look_toggles;
	std::map<String, SliderRow> look_sliders;
	std::map<String, DisplayRow> display_options;
	std::vector<Vector2i> window_sizes;
	OptionButton *window_size_option = nullptr;
	Object *settings = nullptr;

	Button *low_button = nullptr;
	Button *medium_button = nullptr;
	Button *high_button = nullptr;
	Button *ultra_button = nullptr;
	Button *custom_button = nullptr;
	HSlider *render_scale = nullptr;
	Label *render_scale_value = nullptr;
	OptionButton *anti_aliasing = nullptr;
	OptionButton *shadow_quality = nullptr;
	CheckButton *ssao = nullptr;
	CheckButton *ssil = nullptr;
	CheckButton *glow = nullptr;
	CheckButton *vsync = nullptr;
	HSlider *max_fps = nullptr;
	Label *max_fps_value = nullptr;
	Button *back_button = nullptr;

	template <typename T>
	T *unique(const char *p_name) const;

	void _add_anti_aliasing_help();
	void _show_anti_aliasing_help(int p_index);
	void _add_look_controls();
	int _look_slider(Node *p_parent, int p_at, const String &p_key, const String &p_title, double p_low, double p_high, double p_step, double p_scale, double p_offset);
	int _add_display_controls(Node *p_parent, int p_at);
	int _display_option(Node *p_parent, int p_at, const String &p_key, const String &p_title, const PackedStringArray &p_names, int p_first);
	void _apply_cost_hints();
	int _look_option(Node *p_parent, int p_at, const String &p_key, const String &p_title, const PackedStringArray &p_names);
	int _look_toggle(Node *p_parent, int p_at, const String &p_key, const String &p_title);
	void _sync_controls();
	Variant gfx_get(const String &p_key) const;
	void gfx_set(const String &p_key, const Variant &p_value);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void refresh();
	void _on_preset_pressed(int p_preset);
	void _on_render_scale_changed(double p_value);
	void _on_anti_aliasing_selected(int p_index);
	void _on_shadow_quality_selected(int p_index);
	void _on_toggle_changed(bool p_enabled, const String &p_key);
	void _on_max_fps_changed(double p_value);
	void _on_settings_changed(int p_preset);
	void _on_option_selected(int p_index, const String &p_key);
	void _on_slider_changed(double p_shown, const String &p_key);
	void _on_display_selected(int p_index, const String &p_key);
	void _on_window_size_selected(int p_index);
	void _on_tone_mapper_selected(int p_index);
	void _on_cloud_quality_selected(int p_index);
	void _on_agx_toggled(bool p_on);
	void _on_back_pressed();
};

class VisionDebugPanel : public PanelContainer {
	GDCLASS(VisionDebugPanel, PanelContainer)

	enum Kind { SLIDER, COLOR, TOGGLE };
	struct Row {
		const char *node; // unique name of the control
		const char *property; // the Environment property it edits
		Kind kind;
		const char *value_label; // the label showing a slider's value, or nullptr
		const char *format; // "%.2f" ...
	};
	static const std::vector<Row> &rows();

	Ref<Environment> environment;
	bool syncing = false;
	Label *status_label = nullptr;
	ScrollContainer *content_scroll = nullptr;
	Button *copy_button = nullptr;
	Button *back_button = nullptr;

	Node *_find_control(const char *p_name) const;
	Ref<Environment> _find_environment(Node *p_node) const;
	void _sync_controls();
	void _update_value_labels();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void open();
	void _on_value_changed(double p_value, int p_row);
	void _on_color_changed(const Color &p_color, int p_row);
	void _on_toggled(bool p_enabled, int p_row);
	void _on_copy_pressed();
	void _on_back_pressed();
};

} // namespace godot

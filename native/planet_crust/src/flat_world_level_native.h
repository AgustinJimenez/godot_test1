#pragma once

// Native port of levels/procedural_world.gd and levels/procedural_world_menu.gd: the generated world to walk around in, and the "World" page of the Esc menu.

#include "flat_world_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

#include <vector>

namespace godot {

class ProceduralWorldMenu : public VBoxContainer {
	GDCLASS(ProceduralWorldMenu, VBoxContainer)

	Object *level = nullptr;
	ProceduralWorld *world = nullptr;
	std::vector<Button *> style_buttons;
	std::vector<Button *> sky_buttons;
	OptionButton *weather = nullptr;
	CheckButton *auto_weather = nullptr;
	HSlider *time_slider = nullptr;
	Label *time_label = nullptr;
	CheckButton *day_cycle = nullptr;
	CheckButton *autumn = nullptr;
	LineEdit *seed_field = nullptr;

	void add_style_row();
	void add_sky_row();
	void add_weather_rows();
	void add_time_rows();
	void add_seed_row();
	void sync_time();
	Label *add_label(const String &p_text);
	CheckButton *add_check(const String &p_text, const Callable &p_on_toggled);
	void on_style(bool p_realistic);
	void on_sky(bool p_sky3d);
	void on_weather(int p_index);
	void on_auto_weather(bool p_on);
	void on_time(double p_hours);
	void on_day_cycle(bool p_on);
	void on_autumn(bool p_on);
	void on_seed_text(const String &p_text);
	void on_random();

protected:
	static void _bind_methods();

public:
	void setup(Object *p_level, ProceduralWorld *p_world);
	void refresh();
	void apply_typed_seed();
	void _process(double p_delta) override;
};

class ProceduralWorldLevel : public Node3D {
	GDCLASS(ProceduralWorldLevel, Node3D)

	ProceduralWorld *world = nullptr;
	Node3D *player = nullptr;
	Label *label = nullptr;
	bool realistic = true; // the style the world is moving toward (F9, or the World page of the menu)

	void spawn();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
	void set_realistic(bool p_value) { realistic = p_value; }
	bool get_realistic() const { return realistic; }
	void apply_seed(int64_t p_seed);
	ProceduralWorld *get_world() const { return world; }
	Node3D *get_player() const { return player; }
};

} // namespace godot

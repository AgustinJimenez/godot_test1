#include "flat_world_level_native.h"

#include "player_native.h"

#include <godot_cpp/classes/button_group.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/global_constants.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// ProceduralWorldMenu

void ProceduralWorldMenu::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "level", "world"), &ProceduralWorldMenu::setup);
	ClassDB::bind_method(D_METHOD("refresh"), &ProceduralWorldMenu::refresh);
	ClassDB::bind_method(D_METHOD("apply_typed_seed"), &ProceduralWorldMenu::apply_typed_seed);
	ClassDB::bind_method(D_METHOD("on_style", "realistic"), &ProceduralWorldMenu::on_style);
	ClassDB::bind_method(D_METHOD("on_sky", "sky3d"), &ProceduralWorldMenu::on_sky);
	ClassDB::bind_method(D_METHOD("on_weather", "index"), &ProceduralWorldMenu::on_weather);
	ClassDB::bind_method(D_METHOD("on_auto_weather", "on"), &ProceduralWorldMenu::on_auto_weather);
	ClassDB::bind_method(D_METHOD("on_time", "hours"), &ProceduralWorldMenu::on_time);
	ClassDB::bind_method(D_METHOD("on_day_cycle", "on"), &ProceduralWorldMenu::on_day_cycle);
	ClassDB::bind_method(D_METHOD("on_autumn", "on"), &ProceduralWorldMenu::on_autumn);
	ClassDB::bind_method(D_METHOD("on_seed_text", "text"), &ProceduralWorldMenu::on_seed_text);
	ClassDB::bind_method(D_METHOD("on_random"), &ProceduralWorldMenu::on_random);
}

void ProceduralWorldMenu::setup(Object *p_level, ProceduralWorld *p_world) {
	level = p_level;
	world = p_world;
	set_custom_minimum_size(Vector2(360, 0));
	add_style_row();
	add_sky_row();
	add_weather_rows();
	add_time_rows();
	autumn = add_check("Autumn colours", Callable(this, "on_autumn"));
	add_seed_row();
}

void ProceduralWorldMenu::refresh() {
	style_buttons[(bool)level->get("realistic") ? 1 : 0]->set_pressed_no_signal(true);
	sky_buttons[world->get_atmosphere()->get_sky3d_on() ? 1 : 0]->set_pressed_no_signal(true);
	weather->select(world->get_weather()->get_state());
	auto_weather->set_pressed_no_signal(world->get_weather()->get_auto());
	day_cycle->set_pressed_no_signal(world->get_atmosphere()->get_day_seconds() > 0.0);
	autumn->set_pressed_no_signal(world->get_autumn() > 0.5);
	seed_field->set_text(String::num_int64(world->get_settings()->get_world_seed()));
	sync_time();
}

void ProceduralWorldMenu::_process(double) {
	if (is_visible_in_tree()) {
		sync_time(); // follows the clock when the day cycle runs
	}
}

void ProceduralWorldMenu::sync_time() {
	const double hours = world->get_atmosphere()->get_time_of_day();
	time_slider->set_value_no_signal(hours);
	time_label->set_text(String("Time of day  ") + String::num_int64((int64_t)hours).pad_zeros(2) + String(":") + String::num_int64((int64_t)(Math::fposmod(hours, 1.0) * 60.0)).pad_zeros(2));
}

void ProceduralWorldMenu::add_style_row() {
	add_label("Style");
	HBoxContainer *row = memnew(HBoxContainer);
	add_child(row);
	Ref<ButtonGroup> group;
	group.instantiate();
	for (const bool realistic : { false, true }) {
		Button *button = memnew(Button);
		button->set_text(realistic ? "Realistic" : "Low-poly");
		button->set_toggle_mode(true);
		button->set_button_group(group);
		button->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		button->connect("pressed", Callable(this, "on_style").bind(realistic));
		row->add_child(button);
		style_buttons.push_back(button);
	}
}

void ProceduralWorldMenu::add_sky_row() {
	add_label("Sky");
	HBoxContainer *row = memnew(HBoxContainer);
	add_child(row);
	Ref<ButtonGroup> group;
	group.instantiate();
	for (const bool sky3d : { false, true }) {
		Button *button = memnew(Button);
		button->set_text(sky3d ? "Sky3D" : "Built-in");
		button->set_toggle_mode(true);
		button->set_button_group(group);
		button->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		button->connect("pressed", Callable(this, "on_sky").bind(sky3d));
		row->add_child(button);
		sky_buttons.push_back(button);
	}
}

void ProceduralWorldMenu::add_weather_rows() {
	add_label("Weather");
	weather = memnew(OptionButton);
	for (int state_index = 0; state_index < 6; state_index++) {
		weather->add_item(WorldWeather::state_name_of(state_index));
	}
	weather->connect("item_selected", Callable(this, "on_weather"));
	add_child(weather);
	auto_weather = add_check("Weather changes by itself", Callable(this, "on_auto_weather"));
}

void ProceduralWorldMenu::add_time_rows() {
	time_label = add_label("Time of day");
	time_slider = memnew(HSlider);
	time_slider->set_max(24.0);
	time_slider->set_step(0.05);
	time_slider->connect("value_changed", Callable(this, "on_time"));
	add_child(time_slider);
	day_cycle = add_check("Day cycle", Callable(this, "on_day_cycle"));
}

void ProceduralWorldMenu::add_seed_row() {
	add_label("Seed");
	HBoxContainer *row = memnew(HBoxContainer);
	add_child(row);
	seed_field = memnew(LineEdit);
	seed_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	seed_field->connect("text_submitted", Callable(this, "on_seed_text"));
	row->add_child(seed_field);
	Button *apply = memnew(Button);
	apply->set_text("Apply");
	apply->connect("pressed", Callable(this, "apply_typed_seed"));
	row->add_child(apply);
	Button *random = memnew(Button);
	random->set_text("Random");
	random->connect("pressed", Callable(this, "on_random"));
	row->add_child(random);
}

void ProceduralWorldMenu::on_style(bool p_realistic) {
	level->call("set_realistic", p_realistic);
}

void ProceduralWorldMenu::on_sky(bool p_sky3d) {
	world->get_atmosphere()->use_sky3d(p_sky3d);
}

void ProceduralWorldMenu::on_weather(int p_index) {
	world->get_weather()->set_state(p_index);
}

void ProceduralWorldMenu::on_auto_weather(bool p_on) {
	world->get_weather()->set_auto(p_on);
}

void ProceduralWorldMenu::on_time(double p_hours) {
	world->get_atmosphere()->set_time_of_day(p_hours);
}

void ProceduralWorldMenu::on_day_cycle(bool p_on) {
	world->get_atmosphere()->set_day_seconds(p_on ? 240.0 : 0.0);
}

void ProceduralWorldMenu::on_autumn(bool p_on) {
	world->set_autumn(p_on ? 1.0 : 0.0);
}

void ProceduralWorldMenu::on_seed_text(const String &) {
	apply_typed_seed();
}

void ProceduralWorldMenu::on_random() {
	level->call("apply_seed", (int64_t)(UtilityFunctions::randi() % 100000));
	refresh();
}

void ProceduralWorldMenu::apply_typed_seed() {
	const String text = seed_field->get_text().strip_edges();
	level->call("apply_seed", text.is_valid_int() ? (int64_t)text.to_int() : (int64_t)UtilityFunctions::hash(text)); // words work as seeds too
	refresh();
}

Label *ProceduralWorldMenu::add_label(const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	add_child(label);
	return label;
}

CheckButton *ProceduralWorldMenu::add_check(const String &p_text, const Callable &p_on_toggled) {
	CheckButton *button = memnew(CheckButton);
	button->set_text(p_text);
	button->connect("toggled", p_on_toggled);
	add_child(button);
	return button;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// ProceduralWorldLevel

void ProceduralWorldLevel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_realistic", "value"), &ProceduralWorldLevel::set_realistic);
	ClassDB::bind_method(D_METHOD("get_realistic"), &ProceduralWorldLevel::get_realistic);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "realistic", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_realistic", "get_realistic");
	ClassDB::bind_method(D_METHOD("apply_seed", "new_seed"), &ProceduralWorldLevel::apply_seed);
	ClassDB::bind_method(D_METHOD("get_world"), &ProceduralWorldLevel::get_world);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "world", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "ProceduralWorld"), "", "get_world");
	ClassDB::bind_method(D_METHOD("get_player"), &ProceduralWorldLevel::get_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Player"), "", "get_player");
}

void ProceduralWorldLevel::_ready() {
	world = memnew(ProceduralWorld);
	Ref<WorldSettings> settings;
	settings.instantiate();
	settings->set_world_seed((int64_t)(UtilityFunctions::randi() % 100000)); // a new world every run; F4 rolls another
	world->set_settings(settings);
	world->set_realism(realistic ? 1.0 : 0.0); // start in the look it is moving toward
	add_child(world);
	world->get_atmosphere()->use_sky3d(true); // the better looking sky; the World page switches back
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<Node3D>(scene->instantiate());
	add_child(player);
	world->set_target(player);
	ProceduralWorldMenu *world_menu = memnew(ProceduralWorldMenu);
	world_menu->setup(this, world);
	Object *hud = player->get("hud");
	hud->call("add_menu_page", "World", world_menu); // this scene's own page in the Esc menu
	world->get_generator()->set_chunks_per_frame(2);
	spawn();
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(16, 12));
	layer->add_child(label);
}

// Builds a new world from `new_seed` and puts the player back at the start.
void ProceduralWorldLevel::apply_seed(int64_t p_seed) {
	world->get_settings()->set_world_seed(p_seed);
	world->rebuild();
	spawn();
}

void ProceduralWorldLevel::spawn() {
	world->build_around(Vector3());
	player->set_global_position(Vector3(0.0f, (real_t)(world->ground_height(0.0, 0.0) + 0.5), 0.0f));
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player);
	if (body != nullptr) {
		body->set_velocity(Vector3());
	}
}

void ProceduralWorldLevel::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	switch (key->get_keycode()) {
		case KEY_F1:
			world->get_weather()->set_state((world->get_weather()->get_state() + 1) % 6);
			break;
		case KEY_F5:
			world->get_weather()->set_auto(!world->get_weather()->get_auto());
			break;
		case KEY_F9:
			set_realistic(!realistic);
			break;
		case KEY_F6:
			world->set_autumn(world->get_autumn() > 0.5 ? 0.0 : 1.0);
			break;
		case KEY_F2:
			world->get_atmosphere()->set_time_of_day(Math::fposmod(world->get_atmosphere()->get_time_of_day() + 3.0, 24.0));
			break;
		case KEY_F3:
			world->get_atmosphere()->set_day_seconds(world->get_atmosphere()->get_day_seconds() > 0.0 ? 0.0 : 240.0);
			break;
		case KEY_F4:
			apply_seed((int64_t)(UtilityFunctions::randi() % 100000));
			break;
		default:
			break;
	}
}

void ProceduralWorldLevel::_process(double p_delta) {
	world->set_realism(Math::move_toward(world->get_realism(), realistic ? 1.0 : 0.0, p_delta * 0.8));
	const double hours = world->get_atmosphere()->get_time_of_day();
	WorldWeather *weather = world->get_weather();
	label->set_text(String("Procedural world  seed ") + String::num_int64(world->get_settings()->get_world_seed()) + String("   ") + String::num_int64((int64_t)hours).pad_zeros(2) + String(":") +
			String::num_int64((int64_t)(Math::fposmod(hours, 1.0) * 60.0)).pad_zeros(2) + String(world->get_atmosphere()->get_day_seconds() > 0.0 ? " (cycle)" : "") + String("   weather: ") + weather->state_name() +
			String(weather->get_auto() ? " (auto)" : "") + String("\n[F1] weather  [F2] +3 h  [F3] day cycle  [F4] new seed  [F5] auto weather\n[F6] autumn  [F9] realistic  [Esc] menu  [Esc][Esc] free mouse"));
}

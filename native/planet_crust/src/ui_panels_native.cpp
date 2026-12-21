#include "ui_panels_native.h"

#include "graphics_native.h"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const char *const AA_NAMES[] = { "Off", "FXAA", "SMAA", "TAA", "MSAA 2x", "MSAA 4x", "MSAA 8x" };
// What each anti-aliasing mode does, for its tooltip and the line under the setting (same order as AA_NAMES).
const char *const AA_HELP[] = {
	"No smoothing: the sharpest and the fastest, but edges look jagged.",
	"The cheapest smoothing. It softens edges and slightly blurs the whole image.",
	"Sharper than FXAA and cheap. Grass and leaves shimmer more while you move.",
	"The steadiest grass, leaves and thin detail. Can smear fast movement; the costliest of the screen modes.",
	"Smooths the edges of shapes only, not shimmering grass or leaves. Uses more memory and GPU.",
	"Cleaner shape edges than 2x. Heavy on the GPU; does not stop foliage shimmer.",
	"The cleanest shape edges and very heavy. Does not stop foliage shimmer.",
};
const char *const SHADOW_NAMES[] = { "Off", "Low", "Medium", "High" };

// What an option costs, as a tooltip on its control (task 101): measured on an RTX 4090 in a dense-forest walk, so a rough guide, not a promise.
struct CostHint {
	const char *key;
	const char *text;
};
const CostHint COST_HINTS[] = {
	{ "shadow_quality", "The sun's shadows: the biggest single cost of the effects, about 9 ms of GPU a frame on High (RTX 4090)." },
	{ "ground_detail", "Fine and Finest add bump, ripples and finer plant meshes: Fine costs about 7 ms of GPU and 11 million triangles more than Normal on High." },
	{ "tree_range", "How far the trees are drawn. Short saves about 5-8 ms of GPU against Medium on High; Far costs the most." },
	{ "mesh_detail", "How long trees, plants and rocks keep their full detail before a cheaper version takes over. Normal is the engine's own; Sharp costs about 10 ms of GPU more on High (26.8 vs 16.9 ms in the forest walk) and 14 M more triangles." },
	{ "plant_range", "How far the shrubs and ground cover are drawn: nearer saves GPU and CPU time." },
	{ "plant_bend", "Plants that bend under the walker cost CPU: with none, a dense forest's physics time fell from about 35 ms to 6 ms." },
	{ "voxel_ground", "Caves and digging are part of the game and need this. It costs about 5 ms of CPU a frame, three busy worker threads and some hitches: turn it off on a weak machine. It is not changed by the quality presets." },
	{ "plant_shadows", "Foliage in the sun's shadows: trees and plants together cost about 3 ms of GPU more than trees alone." },
	{ "vegetation_fade", "Fading plants and trees in and out avoids pop-in but draws them twice while they fade: off is a little cheaper (too small to measure in a forest walk)." },
	{ "grass_density", "Sparse draws about 55% fewer ground-grass tufts than Normal, Dense about 55% more. The frame-time effect was within the measurement noise (about 4 fps) in a forest walk." },
	{ "grass_range", "How far the ground grass and meadows are drawn: Short is half the distance, Medium three quarters. Takes effect on ground made after the change." },
	{ "far_tree_density", "Beyond the middle distance, Half draws every second tree and A quarter every fourth (a third of the far trees' instances), made bigger so the forest still looks full." },
	{ "terrain_range", "How far the voxel ground is built: Short 1 km, Normal 2 km, Far 4 km. A longer view makes the ground take longer to load and keeps more distant ground detail." },
	{ "fov", "The player's field of view. A wider view shows more but stretches the edges." },
	{ "film_grain", "A light moving noise over the picture. Costs almost nothing." },
	{ "agx_tuned", "Turns on the AgX tone mapper with a little more exposure (1.12) and contrast (1.32): softer highlights, less saturated, closer to a photograph than Filmic. Costs nothing. Turning it off keeps AgX with the engine's own values; pick another curve under Tone mapping." },
	{ "depth_of_field", "Blurs what is far away (from 200 m on Light, 80 m on Strong), which includes the horizon. Costs GPU time." },
	{ "motion_blur", "Smears the picture along the motion of the camera and the objects. Costs a little GPU time." },
};

PackedStringArray names_of(std::initializer_list<const char *> p_list) {
	PackedStringArray out;
	for (const char *name : p_list) {
		out.push_back(name);
	}
	return out;
}

void add_pair(Node *p_parent, int p_at, Control *p_label_or_first, Control *p_second) {
	p_parent->add_child(p_label_or_first);
	p_parent->move_child(p_label_or_first, p_at);
	p_parent->add_child(p_second);
	p_parent->move_child(p_second, p_at + 1);
}

Label *make_label(const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	return label;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------
// SettingsMenu

template <typename T>
T *SettingsMenu::unique(const char *p_name) const {
	return Object::cast_to<T>(find_child(p_name, true, false));
}

void SettingsMenu::_bind_methods() {
	ADD_SIGNAL(MethodInfo("back_requested"));
	ClassDB::bind_method(D_METHOD("refresh"), &SettingsMenu::refresh);
	ClassDB::bind_method(D_METHOD("_on_preset_pressed", "preset"), &SettingsMenu::_on_preset_pressed);
	ClassDB::bind_method(D_METHOD("_on_render_scale_changed", "value"), &SettingsMenu::_on_render_scale_changed);
	ClassDB::bind_method(D_METHOD("_on_anti_aliasing_selected", "index"), &SettingsMenu::_on_anti_aliasing_selected);
	ClassDB::bind_method(D_METHOD("_on_shadow_quality_selected", "index"), &SettingsMenu::_on_shadow_quality_selected);
	ClassDB::bind_method(D_METHOD("_on_toggle_changed", "enabled", "key"), &SettingsMenu::_on_toggle_changed);
	ClassDB::bind_method(D_METHOD("_on_max_fps_changed", "value"), &SettingsMenu::_on_max_fps_changed);
	ClassDB::bind_method(D_METHOD("_on_settings_changed", "preset"), &SettingsMenu::_on_settings_changed);
	ClassDB::bind_method(D_METHOD("_on_option_selected", "index", "key"), &SettingsMenu::_on_option_selected);
	ClassDB::bind_method(D_METHOD("_on_slider_changed", "shown", "key"), &SettingsMenu::_on_slider_changed);
	ClassDB::bind_method(D_METHOD("_on_display_selected", "index", "key"), &SettingsMenu::_on_display_selected);
	ClassDB::bind_method(D_METHOD("_on_window_size_selected", "index"), &SettingsMenu::_on_window_size_selected);
	ClassDB::bind_method(D_METHOD("_on_tone_mapper_selected", "index"), &SettingsMenu::_on_tone_mapper_selected);
	ClassDB::bind_method(D_METHOD("_on_cloud_quality_selected", "index"), &SettingsMenu::_on_cloud_quality_selected);
	ClassDB::bind_method(D_METHOD("_on_agx_toggled", "on"), &SettingsMenu::_on_agx_toggled);
	ClassDB::bind_method(D_METHOD("_on_back_pressed"), &SettingsMenu::_on_back_pressed);
}

Variant SettingsMenu::gfx_get(const String &p_key) const {
	return settings != nullptr ? settings->call("get_graphics_value", StringName(p_key)) : Variant();
}

void SettingsMenu::gfx_set(const String &p_key, const Variant &p_value) {
	if (settings != nullptr) {
		settings->call("set_graphics_value", StringName(p_key), p_value);
	}
}

void SettingsMenu::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	settings = get_node_or_null(NodePath("/root/GraphicsSettings"));
	low_button = unique<Button>("LowButton");
	medium_button = unique<Button>("MediumButton");
	high_button = unique<Button>("HighButton");
	ultra_button = unique<Button>("UltraButton");
	custom_button = unique<Button>("CustomButton");
	render_scale = unique<HSlider>("RenderScale");
	render_scale_value = unique<Label>("RenderScaleValue");
	anti_aliasing = unique<OptionButton>("AntiAliasing");
	shadow_quality = unique<OptionButton>("ShadowQuality");
	ssao = unique<CheckButton>("SSAO");
	ssil = unique<CheckButton>("SSIL");
	glow = unique<CheckButton>("Glow");
	vsync = unique<CheckButton>("VSync");
	max_fps = unique<HSlider>("MaxFPS");
	max_fps_value = unique<Label>("MaxFPSValue");
	back_button = unique<Button>("BackButton");
	if (settings == nullptr || low_button == nullptr || back_button == nullptr) {
		return;
	}
	preset_buttons = { low_button, medium_button, high_button, ultra_button, custom_button };
	for (size_t index = 0; index < preset_buttons.size(); index++) {
		preset_buttons[index]->connect("pressed", Callable(this, "_on_preset_pressed").bind((int)index));
	}
	for (const char *label : AA_NAMES) {
		anti_aliasing->add_item(label);
	}
	for (const char *label : SHADOW_NAMES) {
		shadow_quality->add_item(label);
	}
	render_scale->connect("value_changed", Callable(this, "_on_render_scale_changed"));
	anti_aliasing->connect("item_selected", Callable(this, "_on_anti_aliasing_selected"));
	shadow_quality->connect("item_selected", Callable(this, "_on_shadow_quality_selected"));
	ssao->connect("toggled", Callable(this, "_on_toggle_changed").bind(String("ssao")));
	ssil->connect("toggled", Callable(this, "_on_toggle_changed").bind(String("ssil")));
	glow->connect("toggled", Callable(this, "_on_toggle_changed").bind(String("glow")));
	vsync->connect("toggled", Callable(this, "_on_toggle_changed").bind(String("vsync")));
	_add_anti_aliasing_help();
	_add_look_controls();
	max_fps->connect("value_changed", Callable(this, "_on_max_fps_changed"));
	back_button->connect("pressed", Callable(this, "_on_back_pressed"));
	settings->connect("settings_changed", Callable(this, "_on_settings_changed"));
	_sync_controls();
}

void SettingsMenu::_on_back_pressed() {
	emit_signal("back_requested");
}

// A tooltip on every anti-aliasing entry and a line under the setting that says what the chosen one does.
void SettingsMenu::_add_anti_aliasing_help() {
	for (int index = 0; index < 7; index++) {
		anti_aliasing->set_item_tooltip(index, AA_HELP[index]);
	}
	Node *parent = anti_aliasing->get_parent();
	const int at = anti_aliasing->get_index() + 1;
	Control *spacer = memnew(Control); // (the empty cell under the setting's name)
	parent->add_child(spacer);
	parent->move_child(spacer, at);
	aa_hint = memnew(Label);
	aa_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	aa_hint->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	aa_hint->add_theme_font_size_override("font_size", 12);
	aa_hint->set_modulate(Color(1.0f, 1.0f, 1.0f, 0.7f));
	parent->add_child(aa_hint);
	parent->move_child(aa_hint, at + 1);
}

void SettingsMenu::_show_anti_aliasing_help(int p_index) {
	if (aa_hint != nullptr && p_index >= 0 && p_index < 7) {
		aa_hint->set_text(AA_HELP[p_index]);
		anti_aliasing->set_tooltip_text(AA_HELP[p_index]);
	}
}

// The tone mapper and the HDR output (Godot 4.7), added under the glow switch.
void SettingsMenu::_add_look_controls() {
	Node *parent = glow->get_parent();
	const int at = glow->get_index() + 1;
	tone_mapper = memnew(OptionButton);
	for (const char *name_of : { "Linear", "Reinhard", "Filmic", "ACES", "AgX" }) {
		tone_mapper->add_item(name_of);
	}
	tone_mapper->connect("item_selected", Callable(this, "_on_tone_mapper_selected"));
	add_pair(parent, at, make_label("Tone mapping"), tone_mapper);
	hdr = memnew(CheckButton);
	hdr->set_text("Enabled");
	hdr->connect("toggled", Callable(this, "_on_toggle_changed").bind(String("hdr")));
	add_pair(parent, at + 2, make_label("HDR output (needs an HDR display)"), hdr);
	cloud_quality = memnew(OptionButton);
	for (const char *name_of : { "Low", "Medium", "High" }) {
		cloud_quality->add_item(name_of);
	}
	cloud_quality->connect("item_selected", Callable(this, "_on_cloud_quality_selected"));
	add_pair(parent, at + 4, make_label("Cloud quality (the planet)"), cloud_quality);
	int next = at + 6;
	next = _look_option(parent, next, "upscaler", "Upscaler (below 100% scale)", GraphicsLook::upscaler_names());
	next = _look_option(parent, next, "ground_detail", "Ground and plant detail", names_of({ "Plain", "Normal", "Fine", "Finest" }));
	next = _look_option(parent, next, "mesh_detail", "Mesh detail distance", names_of({ "Normal", "Sharp", "Sharpest" }));
	next = _look_option(parent, next, "plant_range", "Plant distance (shrubs, ground cover; new ground)", names_of({ "Near", "Medium", "Far" }));
	next = _look_option(parent, next, "tree_range", "Tree distance (new ground)", names_of({ "Short (1.5 km)", "Medium (3 km)", "Far (horizon)" }));
	next = _look_option(parent, next, "plant_bend", "Plants bend when touched", names_of({ "Off", "A few", "All" }));
	next = _look_toggle(parent, next, "voxel_ground", "Caves and digging (needs more CPU; restart to apply)");
	next = _look_option(parent, next, "plant_shadows", "Foliage shadows (new ground)", names_of({ "None", "Trees only", "Trees and plants" }));
	next = _look_option(parent, next, "grass_density", "Grass density (new ground)", names_of({ "Sparse", "Normal", "Dense" }));
	next = _look_option(parent, next, "grass_range", "Grass distance (new ground)", names_of({ "Short", "Medium", "Far" }));
	next = _look_option(parent, next, "far_tree_density", "Distant tree density (new ground)", names_of({ "All", "Half", "A quarter" }));
	next = _look_toggle(parent, next, "vegetation_fade", "Fade plants and trees in and out (new ground)");
	next = _look_option(parent, next, "terrain_range", "Terrain distance (restart to apply)", names_of({ "Short (1 km)", "Normal (2 km)", "Far (4 km)" }));
	next = _look_option(parent, next, "colour_grade", "Colour grade", GraphicsLook::grade_names());
	next = _look_option(parent, next, "reflections", "Reflections (SSR)", GraphicsLook::reflection_names());
	next = _look_toggle(parent, next, "auto_exposure", "Auto exposure");
	next = _look_toggle(parent, next, "debanding", "Debanding (smooth sky gradients)");
	next = _look_option(parent, next, "film_grain", "Film grain", names_of({ "Off", "Light", "Strong" }));
	next = _look_option(parent, next, "depth_of_field", "Depth of field (blurs the distance)", names_of({ "Off", "Light", "Strong" }));
	next = _look_option(parent, next, "motion_blur", "Motion blur", names_of({ "Off", "Light", "Strong" }));
	next = _look_slider(parent, next, "brightness", "Brightness", 70.0, 130.0, 5.0, 0.01, 0.0);
	next = _look_slider(parent, next, "fov", "Field of view", 60.0, 110.0, 1.0, 1.0, 0.0);
	next = _look_slider(parent, next, "fsr_sharpness", "Upscaler sharpness", 0.0, 100.0, 5.0, -0.02, 2.0);
	next = _add_display_controls(parent, next);
	_apply_cost_hints();
	next = _look_toggle(parent, next, "particles", "Dust and pollen in the air");
	next = _look_toggle(parent, next, "occlusion_culling", "Occlusion culling (skip what is hidden)");
	next = _look_toggle(parent, next, "decals", "Footprints in snow, sand and mud");
	next = _look_toggle(parent, next, "sdfgi", "Bounced light (SDFGI, experimental: can reset some GPUs)");
	next = _look_toggle(parent, next, "cloud_shadows", "Cloud shadows on the ground");
	next = _look_toggle(parent, next, "volumetric_fog", "Light shafts (near the ground)");
	next = _look_toggle(parent, next, "agx_tuned", "AgX photographic look (switches the tone mapper to AgX)");
	look_toggles["agx_tuned"]->connect("toggled", Callable(this, "_on_agx_toggled"));
	_apply_cost_hints(); // (again: the rows made since the first call need their tooltips)
}

// A slider for a number setting: the setting is `offset + shown * scale` (the brightness shows percent, the sharpness shows 100 - ...).
int SettingsMenu::_look_slider(Node *p_parent, int p_at, const String &p_key, const String &p_title, double p_low, double p_high, double p_step, double p_scale, double p_offset) {
	Label *label = make_label(p_title);
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	HSlider *slider = memnew(HSlider);
	slider->set_min(p_low);
	slider->set_max(p_high);
	slider->set_step(p_step);
	slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	Label *value_label = memnew(Label);
	value_label->set_custom_minimum_size(Vector2(56.0f, 0.0f));
	value_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	slider->connect("value_changed", Callable(this, "_on_slider_changed").bind(p_key));
	row->add_child(slider);
	row->add_child(value_label);
	add_pair(p_parent, p_at, label, row);
	SliderRow entry;
	entry.slider = slider;
	entry.value_label = value_label;
	entry.scale = p_scale;
	entry.offset = p_offset;
	look_sliders[p_key] = entry;
	return p_at + 2;
}

void SettingsMenu::_on_slider_changed(double p_shown, const String &p_key) {
	const auto it = look_sliders.find(p_key);
	if (it == look_sliders.end()) {
		return;
	}
	it->second.value_label->set_text(vformat("%d", (int)Math::round(p_shown)) + (p_key == "fov" ? String::chr(0xb0) : String("%")));
	if (!syncing) {
		gfx_set(p_key, it->second.offset + p_shown * it->second.scale);
	}
}

// The Display rows: which monitor, the window mode and (windowed) the size. "As launched" leaves the window alone, as it was before.
int SettingsMenu::_add_display_controls(Node *p_parent, int p_at) {
	int next = p_at;
	DisplayServer *display = DisplayServer::get_singleton();
	PackedStringArray monitors = names_of({ "As launched" });
	for (int screen = 0; screen < display->get_screen_count(); screen++) {
		const Vector2i extent = display->screen_get_size(screen);
		monitors.push_back(vformat("Monitor %d (%dx%d)", screen + 1, extent.x, extent.y));
	}
	next = _display_option(p_parent, next, "monitor", "Monitor", monitors, -1);
	next = _display_option(p_parent, next, "window_mode", "Window mode", names_of({ "As launched", "Windowed", "Borderless fullscreen", "Exclusive fullscreen" }), -1);
	PackedStringArray sizes = names_of({ "As launched" });
	window_sizes = { Vector2i(0, 0) };
	const Vector2i screen_size = display->screen_get_size();
	const Vector2i candidates[] = { Vector2i(1280, 720), Vector2i(1366, 768), Vector2i(1600, 900), Vector2i(1920, 1080), Vector2i(2560, 1080), Vector2i(2560, 1440), Vector2i(3440, 1440), Vector2i(3840, 2160) };
	for (const Vector2i &candidate : candidates) {
		if (candidate.x <= screen_size.x && candidate.y <= screen_size.y) {
			sizes.push_back(vformat("%dx%d", candidate.x, candidate.y));
			window_sizes.push_back(candidate);
		}
	}
	window_size_option = memnew(OptionButton);
	for (const String &name_of : sizes) {
		window_size_option->add_item(name_of);
	}
	window_size_option->connect("item_selected", Callable(this, "_on_window_size_selected"));
	add_pair(p_parent, next, make_label("Window size (windowed)"), window_size_option);
	return next + 2;
}

void SettingsMenu::_on_window_size_selected(int p_index) {
	if (syncing || p_index < 0 || p_index >= (int)window_sizes.size()) {
		return;
	}
	const Vector2i chosen = window_sizes[p_index];
	gfx_set("window_width", chosen.x);
	gfx_set("window_height", chosen.y);
	if (chosen.x > 0 && (int)gfx_get("window_mode") != 0) {
		gfx_set("window_mode", 0);
	}
}

// An option whose setting is the chosen index plus `first` (-1: the first entry is "as launched").
int SettingsMenu::_display_option(Node *p_parent, int p_at, const String &p_key, const String &p_title, const PackedStringArray &p_names, int p_first) {
	OptionButton *options = memnew(OptionButton);
	for (const String &name_of : p_names) {
		options->add_item(name_of);
	}
	options->connect("item_selected", Callable(this, "_on_display_selected").bind(p_key));
	add_pair(p_parent, p_at, make_label(p_title), options);
	DisplayRow row;
	row.options = options;
	row.first = p_first;
	display_options[p_key] = row;
	return p_at + 2;
}

void SettingsMenu::_on_display_selected(int p_index, const String &p_key) {
	const auto it = display_options.find(p_key);
	if (!syncing && it != display_options.end()) {
		gfx_set(p_key, p_index + it->second.first);
	}
}

// The tooltips with the cost of each option (COST_HINTS), on the control and its name.
void SettingsMenu::_apply_cost_hints() {
	for (const CostHint &hint : COST_HINTS) {
		const String key = hint.key;
		Control *control = nullptr;
		if (look_options.count(key) > 0) {
			control = look_options[key];
		} else if (look_toggles.count(key) > 0) {
			control = look_toggles[key];
		} else if (look_sliders.count(key) > 0) {
			control = look_sliders[key].slider;
		} else if (key == "shadow_quality") {
			control = shadow_quality;
		}
		if (control != nullptr) {
			control->set_tooltip_text(hint.text);
		}
	}
}

int SettingsMenu::_look_option(Node *p_parent, int p_at, const String &p_key, const String &p_title, const PackedStringArray &p_names) {
	OptionButton *options = memnew(OptionButton);
	for (const String &name_of : p_names) {
		options->add_item(name_of);
	}
	options->connect("item_selected", Callable(this, "_on_option_selected").bind(p_key));
	add_pair(p_parent, p_at, make_label(p_title), options);
	look_options[p_key] = options;
	return p_at + 2;
}

void SettingsMenu::_on_option_selected(int p_index, const String &p_key) {
	if (!syncing) {
		gfx_set(p_key, p_index);
	}
}

int SettingsMenu::_look_toggle(Node *p_parent, int p_at, const String &p_key, const String &p_title) {
	CheckButton *toggle = memnew(CheckButton);
	toggle->set_text("Enabled");
	toggle->connect("toggled", Callable(this, "_on_toggle_changed").bind(p_key));
	add_pair(p_parent, p_at, make_label(p_title), toggle);
	look_toggles[p_key] = toggle;
	return p_at + 2;
}

void SettingsMenu::refresh() {
	_sync_controls();
}

void SettingsMenu::_on_preset_pressed(int p_preset) {
	settings->call("set_preset", p_preset);
}

void SettingsMenu::_on_render_scale_changed(double p_value) {
	render_scale_value->set_text(vformat("%d%%", (int)Math::round(p_value)));
	if (!syncing) {
		gfx_set("render_scale", p_value / 100.0);
	}
}

void SettingsMenu::_on_anti_aliasing_selected(int p_index) {
	_show_anti_aliasing_help(p_index);
	if (!syncing) {
		gfx_set("anti_aliasing", p_index);
	}
}

void SettingsMenu::_on_shadow_quality_selected(int p_index) {
	if (!syncing) {
		gfx_set("shadow_quality", p_index);
	}
}

void SettingsMenu::_on_toggle_changed(bool p_enabled, const String &p_key) {
	if (!syncing) {
		gfx_set(p_key, p_enabled);
	}
}

void SettingsMenu::_on_max_fps_changed(double p_value) {
	max_fps_value->set_text(vformat("%d FPS", (int)Math::round(p_value)));
	if (!syncing) {
		gfx_set("max_fps", (int)Math::round(p_value));
	}
}

void SettingsMenu::_on_settings_changed(int) {
	_sync_controls();
}

void SettingsMenu::_on_tone_mapper_selected(int p_index) {
	if (!syncing) {
		gfx_set("tone_mapper", p_index);
	}
}

void SettingsMenu::_on_cloud_quality_selected(int p_index) {
	if (!syncing) {
		gfx_set("cloud_quality", p_index);
	}
}

void SettingsMenu::_on_agx_toggled(bool p_on) {
	if (p_on && !syncing) {
		gfx_set("tone_mapper", (int)Environment::TONE_MAPPER_AGX);
	}
}

void SettingsMenu::_sync_controls() {
	if (settings == nullptr || tone_mapper == nullptr) {
		return;
	}
	syncing = true;
	const int preset = settings->get("current_preset");
	for (size_t index = 0; index < preset_buttons.size(); index++) {
		preset_buttons[index]->set_pressed((int)index == preset);
	}
	render_scale->set_value((double)gfx_get("render_scale") * 100.0);
	anti_aliasing->select((int)gfx_get("anti_aliasing"));
	_show_anti_aliasing_help(anti_aliasing->get_selected());
	shadow_quality->select((int)gfx_get("shadow_quality"));
	ssao->set_pressed((bool)gfx_get("ssao"));
	ssil->set_pressed((bool)gfx_get("ssil"));
	glow->set_pressed((bool)gfx_get("glow"));
	tone_mapper->select((int)gfx_get("tone_mapper"));
	hdr->set_pressed((bool)gfx_get("hdr"));
	cloud_quality->select((int)gfx_get("cloud_quality"));
	for (const auto &entry : look_options) {
		entry.second->select((int)gfx_get(entry.first));
	}
	for (const auto &entry : look_toggles) {
		entry.second->set_pressed((bool)gfx_get(entry.first));
	}
	for (const auto &entry : look_sliders) {
		entry.second.slider->set_value(((double)gfx_get(entry.first) - entry.second.offset) / entry.second.scale);
	}
	for (const auto &entry : display_options) {
		const int count = entry.second.options->get_item_count();
		entry.second.options->select(CLAMP((int)gfx_get(entry.first) - entry.second.first, 0, count - 1));
	}
	if (window_size_option != nullptr) {
		const Vector2i wanted((int)gfx_get("window_width"), (int)gfx_get("window_height"));
		int found = 0;
		for (size_t i = 0; i < window_sizes.size(); i++) {
			if (window_sizes[i] == wanted) {
				found = (int)i;
				break;
			}
		}
		window_size_option->select(found);
	}
	vsync->set_pressed((bool)gfx_get("vsync"));
	max_fps->set_value((double)gfx_get("max_fps"));
	render_scale_value->set_text(vformat("%d%%", (int)Math::round(render_scale->get_value())));
	max_fps_value->set_text(vformat("%d FPS", (int)Math::round(max_fps->get_value())));
	syncing = false;
}

// ---------------------------------------------------------------------------------------------------------
// VisionDebugPanel

const std::vector<VisionDebugPanel::Row> &VisionDebugPanel::rows() {
	static const std::vector<Row> table = {
		{ "AmbientEnergy", "ambient_light_energy", SLIDER, "AmbientEnergyValue", "%.2f" },
		{ "AmbientColor", "ambient_light_color", COLOR, nullptr, nullptr },
		{ "FogEnabled", "fog_enabled", TOGGLE, nullptr, nullptr },
		{ "FogDensity", "fog_density", SLIDER, "FogDensityValue", "%.4f" },
		{ "FogLightColor", "fog_light_color", COLOR, nullptr, nullptr },
		{ "FogLightEnergy", "fog_light_energy", SLIDER, "FogLightEnergyValue", "%.2f" },
		{ "FogSunScatter", "fog_sun_scatter", SLIDER, "FogSunScatterValue", "%.2f" },
		{ "VolumetricEnabled", "volumetric_fog_enabled", TOGGLE, nullptr, nullptr },
		{ "VolumetricDensity", "volumetric_fog_density", SLIDER, "VolumetricDensityValue", "%.3f" },
		{ "VolumetricAlbedo", "volumetric_fog_albedo", COLOR, nullptr, nullptr },
		{ "VolumetricEmission", "volumetric_fog_emission", COLOR, nullptr, nullptr },
		{ "VolumetricEmissionEnergy", "volumetric_fog_emission_energy", SLIDER, "VolumetricEmissionEnergyValue", "%.2f" },
		{ "VolumetricAnisotropy", "volumetric_fog_anisotropy", SLIDER, "VolumetricAnisotropyValue", "%.2f" },
		{ "VolumetricLength", "volumetric_fog_length", SLIDER, "VolumetricLengthValue", "%.1f" },
		{ "GlowEnabled", "glow_enabled", TOGGLE, nullptr, nullptr },
		{ "GlowIntensity", "glow_intensity", SLIDER, "GlowIntensityValue", "%.2f" },
		{ "GlowStrength", "glow_strength", SLIDER, "GlowStrengthValue", "%.2f" },
		{ "GlowBloom", "glow_bloom", SLIDER, "GlowBloomValue", "%.2f" },
		{ "GlowHdrThreshold", "glow_hdr_threshold", SLIDER, "GlowHdrThresholdValue", "%.2f" },
		{ "BackgroundColor", "background_color", COLOR, nullptr, nullptr },
	};
	return table;
}

void VisionDebugPanel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("back_requested"));
	ClassDB::bind_method(D_METHOD("open"), &VisionDebugPanel::open);
	ClassDB::bind_method(D_METHOD("_on_value_changed", "value", "row"), &VisionDebugPanel::_on_value_changed);
	ClassDB::bind_method(D_METHOD("_on_color_changed", "color", "row"), &VisionDebugPanel::_on_color_changed);
	ClassDB::bind_method(D_METHOD("_on_toggled", "enabled", "row"), &VisionDebugPanel::_on_toggled);
	ClassDB::bind_method(D_METHOD("_on_copy_pressed"), &VisionDebugPanel::_on_copy_pressed);
	ClassDB::bind_method(D_METHOD("_on_back_pressed"), &VisionDebugPanel::_on_back_pressed);
}

Node *VisionDebugPanel::_find_control(const char *p_name) const {
	return find_child(p_name, true, false);
}

void VisionDebugPanel::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	status_label = Object::cast_to<Label>(_find_control("StatusLabel"));
	content_scroll = Object::cast_to<ScrollContainer>(_find_control("Scroll"));
	copy_button = Object::cast_to<Button>(_find_control("CopyButton"));
	back_button = Object::cast_to<Button>(_find_control("BackButton"));
	const std::vector<Row> &table = rows();
	for (size_t i = 0; i < table.size(); i++) {
		Node *control = _find_control(table[i].node);
		if (control == nullptr) {
			continue;
		}
		switch (table[i].kind) {
			case SLIDER:
				control->connect("value_changed", Callable(this, "_on_value_changed").bind((int)i));
				break;
			case COLOR:
				control->connect("color_changed", Callable(this, "_on_color_changed").bind((int)i));
				break;
			case TOGGLE:
				control->connect("toggled", Callable(this, "_on_toggled").bind((int)i));
				break;
		}
	}
	if (copy_button != nullptr) {
		copy_button->connect("pressed", Callable(this, "_on_copy_pressed"));
	}
	if (back_button != nullptr) {
		back_button->connect("pressed", Callable(this, "_on_back_pressed"));
	}
}

void VisionDebugPanel::_on_back_pressed() {
	emit_signal("back_requested");
}

// Re-locates the current scene's WorldEnvironment and refreshes every control from its live values: call each time this panel is shown, since the
// current scene (and its Environment) can differ between opens.
void VisionDebugPanel::open() {
	environment = _find_environment(get_tree()->get_current_scene());
	const bool found = environment.is_valid();
	status_label->set_visible(!found);
	status_label->set_text("No WorldEnvironment found in this scene.");
	content_scroll->set_visible(found);
	copy_button->set_disabled(!found);
	if (found) {
		_sync_controls();
	}
}

Ref<Environment> VisionDebugPanel::_find_environment(Node *p_node) const {
	if (p_node == nullptr) {
		return Ref<Environment>();
	}
	if (WorldEnvironment *world = Object::cast_to<WorldEnvironment>(p_node)) {
		return world->get_environment();
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Ref<Environment> found = _find_environment(p_node->get_child(i));
		if (found.is_valid()) {
			return found;
		}
	}
	return Ref<Environment>();
}

void VisionDebugPanel::_sync_controls() {
	syncing = true;
	for (const Row &row : rows()) {
		Node *control = _find_control(row.node);
		if (control == nullptr) {
			continue;
		}
		const Variant value = environment->get(row.property);
		switch (row.kind) {
			case SLIDER:
				control->set("value", value);
				break;
			case COLOR:
				control->set("color", value);
				break;
			case TOGGLE:
				control->set("button_pressed", value);
				break;
		}
	}
	_update_value_labels();
	syncing = false;
}

void VisionDebugPanel::_update_value_labels() {
	for (const Row &row : rows()) {
		if (row.kind != SLIDER || row.value_label == nullptr) {
			continue;
		}
		Node *slider = _find_control(row.node);
		Label *label = Object::cast_to<Label>(_find_control(row.value_label));
		if (slider != nullptr && label != nullptr) {
			label->set_text(vformat(row.format, (double)slider->get("value")));
		}
	}
}

void VisionDebugPanel::_on_value_changed(double p_value, int p_row) {
	if (syncing || environment.is_null()) {
		return;
	}
	environment->set(rows()[p_row].property, p_value);
	_update_value_labels();
}

void VisionDebugPanel::_on_color_changed(const Color &p_color, int p_row) {
	if (!syncing && environment.is_valid()) {
		environment->set(rows()[p_row].property, p_color);
	}
}

void VisionDebugPanel::_on_toggled(bool p_enabled, int p_row) {
	if (!syncing && environment.is_valid()) {
		environment->set(rows()[p_row].property, p_enabled);
	}
}

void VisionDebugPanel::_on_copy_pressed() {
	if (environment.is_null()) {
		return;
	}
	PackedStringArray lines;
	for (const Row &row : rows()) {
		const Variant value = environment->get(row.property);
		String text;
		if (row.kind == SLIDER) {
			text = vformat("%.4f", (double)value);
		} else if (row.kind == COLOR) {
			const Color c = value;
			text = vformat("Color(%.3f, %.3f, %.3f, %.3f)", c.r, c.g, c.b, c.a);
		} else {
			text = (bool)value ? "true" : "false";
		}
		lines.push_back(String(row.property) + " = " + text);
	}
	DisplayServer::get_singleton()->clipboard_set(String("\n").join(lines));
}

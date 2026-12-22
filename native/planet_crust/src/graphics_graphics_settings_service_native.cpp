#include "graphics_native_internal.h"

namespace {
const char *const SECTION = "graphics";

// The quality settings: touching one of these makes the preset Custom.
const char *const QUALITY_KEYS[] = {
	"render_scale", "anti_aliasing", "shadow_quality",
	"ssao", "ssil", "glow", "cloud_quality",
	"upscaler", "debanding", "colour_grade", "auto_exposure", "reflections", "volumetric_fog",
	"ground_detail", "cloud_shadows", "sdfgi", "decals",
	"occlusion_culling", "particles", "plant_range", "tree_range", "plant_bend", "plant_shadows", "mesh_detail",
	"grass_density", "grass_range", "vegetation_fade", "far_tree_density", "terrain_range"
};

bool in_quality_keys(const String &p_key) {
	for (const char *key : QUALITY_KEYS) {
		if (p_key == key) {
			return true;
		}
	}
	return false;
}

} // namespace

void GraphicsSettingsService::set_preset(int p_preset) {
	if (p_preset < PRESET_LOW || p_preset > PRESET_CUSTOM) {
		return;
	}
	current_preset = p_preset;
	if (p_preset != PRESET_CUSTOM) {
		const Dictionary preset = preset_values(p_preset);
		const Array keys = preset.keys();
		for (int i = 0; i < keys.size(); i++) {
			values[keys[i]] = preset[keys[i]];
		}
	}
	apply();
	_queue_save();
	emit_signal("settings_changed", current_preset);
}

void GraphicsSettingsService::set_graphics_value(const StringName &p_key, const Variant &p_value) {
	if (!default_values().has(p_key)) {
		return;
	}
	values[p_key] = _sanitize_value(p_key, p_value);
	if (in_quality_keys(String(p_key))) {
		current_preset = PRESET_CUSTOM;
	}
	apply();
	_queue_save();
	emit_signal("settings_changed", current_preset);
}

void GraphicsSettingsService::apply() {
	SceneTree *tree = get_tree();
	if (tree == nullptr) {
		return;
	}
	Window *root = tree->get_root();
	root->set_scaling_3d_scale((double)values[StringName("render_scale")]);
	_apply_anti_aliasing(root, values[StringName("anti_aliasing")]);
	GraphicsLook::apply_viewport(root, values);
	RenderingServer::get_singleton()->global_shader_parameter_set("ground_detail", (double)values[StringName("ground_detail")]);
	Engine::get_singleton()->set_max_fps((int)values[StringName("max_fps")]);
	DisplayServer *display = DisplayServer::get_singleton();
	// HDR output (Godot 4.7+): looked up by name, so the extension still loads on an engine without it
	if (display->has_method("window_is_hdr_output_supported")) {
		const bool supported = display->call("window_is_hdr_output_supported");
		root->set("hdr_output_requested", (bool)values[StringName("hdr")] && supported);
	}
	display->window_set_vsync_mode((bool)values[StringName("vsync")] ? DisplayServer::VSYNC_ENABLED : DisplayServer::VSYNC_DISABLED);
	_apply_shadow_atlas(values[StringName("shadow_quality")]);
	_apply_film_grain(values[StringName("film_grain")]);
	_apply_window();
	OS *os = OS::get_singleton();
	if (os->has_environment("PLANET_SOFT_SHADOW")) { // (task 101 experiment) the soft shadow filter quality 0..5
		RenderingServer::get_singleton()->directional_soft_shadow_filter_set_quality((RenderingServer::ShadowQuality)os->get_environment("PLANET_SOFT_SHADOW").to_int());
	}
	Node *scene = tree->get_current_scene();
	if (scene != nullptr) {
		_apply_scene_node(scene);
	}
}

void GraphicsSettingsService::_apply_anti_aliasing(Viewport *p_viewport, int p_mode) {
	p_viewport->set_screen_space_aa(Viewport::SCREEN_SPACE_AA_DISABLED);
	p_viewport->set_use_taa(false);
	p_viewport->set_msaa_3d(Viewport::MSAA_DISABLED);
	switch (p_mode) {
		case AA_FXAA:
			p_viewport->set_screen_space_aa(Viewport::SCREEN_SPACE_AA_FXAA);
			break;
		case AA_SMAA:
			p_viewport->set("screen_space_aa", 2); // SMAA (an engine without it keeps FXAA's slot)
			break;
		case AA_TAA:
			p_viewport->set_use_taa(true);
			break;
		case AA_MSAA_2X:
			p_viewport->set_msaa_3d(Viewport::MSAA_2X);
			break;
		case AA_MSAA_4X:
			p_viewport->set_msaa_3d(Viewport::MSAA_4X);
			break;
		case AA_MSAA_8X:
			p_viewport->set_msaa_3d(Viewport::MSAA_8X);
			break;
		default:
			break;
	}
}

void GraphicsSettingsService::_apply_shadow_atlas(int p_quality) {
	int atlas_size = 1024;
	if (p_quality == SHADOW_MEDIUM) {
		atlas_size = 2048;
	} else if (p_quality == SHADOW_HIGH) {
		atlas_size = 4096;
	}
	RenderingServer::get_singleton()->directional_shadow_atlas_set_size(atlas_size, false);
}

void GraphicsSettingsService::_apply_scene_node(Node *p_node) {
	_apply_single_node(p_node);
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_apply_scene_node(p_node->get_child(i));
	}
}

// Fog is deliberately not touched here: it's owned per-scene by whatever the scene's own Environment resource bakes in (tunable live via the debug menu's
// Vision/Atmosphere panel), not a quality-preset toggle.
void GraphicsSettingsService::_apply_single_node(Node *p_node) {
	if (p_node == nullptr || !p_node->is_inside_tree()) {
		return;
	}
	if (WorldEnvironment *world_environment = Object::cast_to<WorldEnvironment>(p_node)) {
		Ref<Environment> environment = world_environment->get_environment();
		if (environment.is_valid()) {
			environment->set_ssao_enabled((bool)values[StringName("ssao")]);
			environment->set_ssil_enabled((bool)values[StringName("ssil")]);
			environment->set_glow_enabled((bool)values[StringName("glow")]);
			environment->set_tonemapper((Environment::ToneMapper)(int)values[StringName("tone_mapper")]);
			GraphicsLook::apply_environment(world_environment, values);
		}
	} else if (Camera3D *camera = Object::cast_to<Camera3D>(p_node)) {
		Node *parent = camera->get_parent();
		if (camera->get_name() == StringName("Camera3D") && parent != nullptr && parent->get_name() == StringName("HeadPivot")) { // (the player's eye; other cameras keep their own)
			camera->set_fov((double)values[StringName("fov")]);
		}
	} else if (DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(p_node)) {
		const int quality = values[StringName("shadow_quality")];
		light->set_shadow(quality != SHADOW_OFF);
		switch (quality) {
			case SHADOW_LOW:
				light->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 25.0f);
				break;
			case SHADOW_MEDIUM:
				light->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 50.0f);
				break;
			case SHADOW_HIGH:
				light->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 90.0f);
				break;
			default:
				break;
		}
	}
}

// (task 101) A moving grain over the picture, under the interface: a canvas layer behind the default one, made when first wanted.
void GraphicsSettingsService::_apply_film_grain(int p_level) {
	if (p_level <= 0) {
		if (grain_layer != nullptr) {
			grain_layer->set_visible(false);
		}
		return;
	}
	if (grain_layer == nullptr) {
		grain_layer = memnew(CanvasLayer);
		grain_layer->set_layer(-1);
		ColorRect *rect = memnew(ColorRect);
		rect->set_anchors_preset(Control::PRESET_FULL_RECT);
		rect->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		grain_material.instantiate();
		grain_material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/post/film_grain.gdshader"));
		rect->set_material(grain_material);
		grain_layer->add_child(rect);
		add_child(grain_layer);
	}
	grain_layer->set_visible(true);
	grain_material->set_shader_parameter("strength", p_level == 1 ? 0.035 : 0.075);
}

// (task 101) The window: only once the player has chosen something (-1 and 0 mean "as launched"), never in a test run (a preset from the environment, a
// headless run, or a launch with its own --resolution / --fullscreen / --screen), and only when the choice changed.
void GraphicsSettingsService::_apply_window() {
	DisplayServer *display = DisplayServer::get_singleton();
	if (ephemeral || display->get_name() == "headless") {
		return;
	}
	const PackedStringArray arguments = OS::get_singleton()->get_cmdline_args();
	for (const String &argument : arguments) {
		if (argument.begins_with("--resolution") || argument == "--fullscreen" || argument == "--windowed" || argument == "--screen" || argument == "-f" || argument == "-w") {
			return;
		}
	}
	const int mode = values[StringName("window_mode")];
	const int monitor = values[StringName("monitor")];
	const int width = values[StringName("window_width")];
	const int height = values[StringName("window_height")];
	if (mode < 0 && monitor < 0 && width <= 0) {
		return;
	}
	Array signature;
	signature.push_back(mode);
	signature.push_back(monitor);
	signature.push_back(width);
	signature.push_back(height);
	if (signature == window_signature) {
		return;
	}
	window_signature = signature;
	if (monitor >= 0 && monitor < display->get_screen_count()) {
		display->window_set_current_screen(monitor);
	}
	switch (mode) {
		case 1:
			display->window_set_mode(DisplayServer::WINDOW_MODE_FULLSCREEN);
			break;
		case 2:
			display->window_set_mode(DisplayServer::WINDOW_MODE_EXCLUSIVE_FULLSCREEN);
			break;
		default:
			display->window_set_mode(DisplayServer::WINDOW_MODE_WINDOWED);
			if (width > 0 && height > 0) {
				display->window_set_size(Vector2i(width, height));
				const int screen = display->window_get_current_screen();
				const Rect2i area = display->screen_get_usable_rect(screen);
				display->window_set_position(area.position + (area.size - Vector2i(width, height)) / 2);
			}
			break;
	}
}

// (task 101) A first run (no saved settings) starts on the preset that suits the machine instead of always High.
void GraphicsSettingsService::_first_run_preset() {
	RenderingServer *server = RenderingServer::get_singleton();
	const String adapter = server->get_video_adapter_name();
	if (DisplayServer::get_singleton()->get_name() == "headless" || adapter.is_empty()) {
		return;
	}
	const int threads = OS::get_singleton()->get_processor_count();
	const int preset = preset_for_hardware(adapter, (int)server->get_video_adapter_type(), threads);
	UtilityFunctions::print(vformat("GRAPHICS first run on %s (%d threads): the %s preset", adapter, threads, PRESET_NAMES[preset]));
	set_preset(preset);
}

// The preset for a graphics card by its name and kind (RenderingDevice.DeviceType: 1 integrated, 3 virtual, 4 CPU) and the number of processor threads.
// A guess by the card's generation: Ultra is never chosen for the player.
int GraphicsSettingsService::preset_for_hardware(const String &p_adapter, int p_device_type, int p_threads) {
	const String upper = p_adapter.to_upper();
	int preset = PRESET_MEDIUM;
	if (p_device_type == 1 || p_device_type == 3 || p_device_type == 4 || upper.contains("UHD") || upper.contains("IRIS") || upper.contains("INTEL(R) HD") ||
			upper.contains("RADEON GRAPHICS") || upper.contains("RADEON(TM) GRAPHICS") || upper.contains("INTEGRATED")) {
		preset = PRESET_LOW;
	} else {
		Ref<RegEx> pattern;
		pattern.instantiate();
		pattern->compile("(RTX|GTX|RX|ARC)(?:\\(TM\\))?\\s*[AB]?\\s*(\\d{3,4})");
		Ref<RegExMatch> found = pattern->search(upper);
		if (found.is_valid()) {
			const String family = found->get_string(1);
			const int number = found->get_string(2).to_int();
			if (family == "RTX") {
				preset = number >= 3070 ? PRESET_HIGH : PRESET_MEDIUM;
			} else if (family == "GTX") {
				preset = (number >= 1070 || number == 1650 || number == 1660) ? PRESET_MEDIUM : PRESET_LOW;
			} else if (family == "RX") {
				preset = number >= 6800 ? PRESET_HIGH : (number >= 5600 ? PRESET_MEDIUM : PRESET_LOW);
			} else { // Arc
				preset = number >= 770 ? PRESET_HIGH : PRESET_MEDIUM;
			}
		}
	}
	if (p_threads < 6 && preset > PRESET_LOW) {
		preset -= 1;
	}
	return preset;
}

void GraphicsSettingsService::_on_node_added(Node *p_node) {
	if (Object::cast_to<WorldEnvironment>(p_node) || Object::cast_to<DirectionalLight3D>(p_node) || Object::cast_to<Camera3D>(p_node)) {
		callable_mp(this, &GraphicsSettingsService::_apply_single_node).call_deferred(p_node);
	}
}

Variant GraphicsSettingsService::_sanitize_value(const StringName &p_key, const Variant &p_value) const {
	const String key = String(p_key);
	if (key == "render_scale") {
		return CLAMP((double)p_value, 0.5, 1.25);
	} else if (key == "anti_aliasing") {
		return CLAMP((int)p_value, (int)AA_OFF, (int)AA_MSAA_8X);
	} else if (key == "shadow_quality") {
		return CLAMP((int)p_value, (int)SHADOW_OFF, (int)SHADOW_HIGH);
	} else if (key == "max_fps") {
		return CLAMP((int)p_value, 30, 240);
	} else if (key == "cloud_quality" || key == "upscaler" || key == "reflections" || key == "plant_range" || key == "tree_range" || key == "plant_bend" || key == "plant_shadows" ||
			key == "grass_density" || key == "grass_range" || key == "far_tree_density" || key == "terrain_range" || key == "film_grain" || key == "depth_of_field" || key == "motion_blur") {
		return CLAMP((int)p_value, 0, 2);
	} else if (key == "ground_detail") {
		return CLAMP((int)p_value, 0, 3);
	} else if (key == "fov") {
		return CLAMP((double)p_value, 60.0, 110.0);
	} else if (key == "brightness") {
		return CLAMP((double)p_value, 0.7, 1.3);
	} else if (key == "fsr_sharpness") {
		return CLAMP((double)p_value, 0.0, 2.0);
	} else if (key == "window_mode") {
		return CLAMP((int)p_value, -1, 2);
	} else if (key == "monitor") {
		return CLAMP((int)p_value, -1, 15);
	} else if (key == "window_width" || key == "window_height") {
		return CLAMP((int)p_value, 0, 16384);
	} else if (key == "colour_grade") {
		return CLAMP((int)p_value, 0, (int)GraphicsLook::grade_names().size() - 1);
	} else if (key == "tone_mapper") {
		return CLAMP((int)p_value, (int)Environment::TONE_MAPPER_LINEAR, (int)Environment::TONE_MAPPER_AGX);
	} else if (key == "vegetation_fade" || key == "ssao" || key == "ssil" || key == "glow" || key == "vsync" || key == "hdr" || key == "debanding" || key == "voxel_ground" || key == "agx_tuned" ||
			key == "auto_exposure" || key == "volumetric_fog" || key == "cloud_shadows" || key == "sdfgi" || key == "decals" || key == "occlusion_culling" || key == "particles") {
		return (bool)p_value;
	}
	return p_value;
}

void GraphicsSettingsService::_load() {
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(SETTINGS_PATH) != OK) {
		return;
	}
	current_preset = CLAMP((int)config->get_value(SECTION, "preset", (int)PRESET_HIGH), (int)PRESET_LOW, (int)PRESET_CUSTOM);
	const Array keys = default_values().keys();
	for (int i = 0; i < keys.size(); i++) {
		values[keys[i]] = _sanitize_value(keys[i], config->get_value(SECTION, String(keys[i]), default_values()[keys[i]]));
	}
	// (task 101) a settings file saved before an option existed has no value for it: it takes the chosen preset's value (Low, Medium...), not the plain default
	if (current_preset != PRESET_CUSTOM) {
		const Dictionary preset = preset_values(current_preset);
		const Array preset_keys = preset.keys();
		for (int i = 0; i < preset_keys.size(); i++) {
			if (!config->has_section_key(SECTION, String(preset_keys[i]))) {
				values[preset_keys[i]] = _sanitize_value(preset_keys[i], preset[preset_keys[i]]);
			}
		}
	}
}

void GraphicsSettingsService::_queue_save() {
	if (save_timer != nullptr && save_timer->is_inside_tree()) {
		save_timer->start();
	}
}

void GraphicsSettingsService::_save() {
	if (ephemeral) {
		return;
	}
	Ref<ConfigFile> config;
	config.instantiate();
	config->set_value(SECTION, "preset", current_preset);
	const Array keys = values.keys();
	for (int i = 0; i < keys.size(); i++) {
		config->set_value(SECTION, String(keys[i]), values[keys[i]]);
	}
	const Error error = config->save(SETTINGS_PATH);
	if (error != OK) {
		UtilityFunctions::push_warning(vformat("Could not save graphics settings: %s", UtilityFunctions::error_string(error)));
	}
}

// ---------------------------------------------------------------------------------------------------------
// PlayerProfileService

void PlayerProfileService::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_profile", "kind", "hair", "facial_hair", "eyebrows", "hair_color", "eye_color", "tone"), &PlayerProfileService::set_profile);
	ClassDB::bind_method(D_METHOD("set_human_character", "character_name"), &PlayerProfileService::set_human_character);
#define PROFILE_PROPERTY(type_enum, name)                                                                                       \
	ClassDB::bind_method(D_METHOD("get_" #name), &PlayerProfileService::get_##name);                                            \
	ClassDB::bind_method(D_METHOD("set_" #name, "value"), &PlayerProfileService::set_##name);                                   \
	ADD_PROPERTY(PropertyInfo(type_enum, #name, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_" #name, "get_" #name);
	PROFILE_PROPERTY(Variant::BOOL, has_profile)
	PROFILE_PROPERTY(Variant::STRING, character_kind)
	PROFILE_PROPERTY(Variant::STRING, hairstyle_id)
	PROFILE_PROPERTY(Variant::STRING, facial_hair_id)
	PROFILE_PROPERTY(Variant::STRING, eyebrows_id)
	PROFILE_PROPERTY(Variant::STRING, hair_color_id)
	PROFILE_PROPERTY(Variant::STRING, eye_color_id)
	PROFILE_PROPERTY(Variant::STRING, skin_tone)
	ClassDB::bind_method(D_METHOD("get_human_character"), &PlayerProfileService::get_human_character);
	ClassDB::bind_method(D_METHOD("set_human_character_raw", "value"), &PlayerProfileService::set_human_character_raw);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "human_character", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_human_character_raw", "get_human_character");
#undef PROFILE_PROPERTY
}

void PlayerProfileService::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	_load();
	OS *os = OS::get_singleton();
	if (os->has_environment("PLAYER_HUMAN_CHARACTER")) {
		human_character = os->get_environment("PLAYER_HUMAN_CHARACTER");
	}
}

void PlayerProfileService::set_profile(const String &p_kind, const String &p_hair, const String &p_facial_hair, const String &p_eyebrows, const String &p_hair_color, const String &p_eye_color, const String &p_tone) {
	has_profile = true;
	character_kind = p_kind;
	hairstyle_id = p_hair;
	facial_hair_id = p_facial_hair;
	eyebrows_id = p_eyebrows;
	hair_color_id = p_hair_color;
	eye_color_id = p_eye_color;
	skin_tone = p_tone;
	_save();
}

// The human editor's "Save and continue": the saved character (CharacterStore name) the player will be.
void PlayerProfileService::set_human_character(const String &p_character_name) {
	human_character = p_character_name;
	_save();
}

void PlayerProfileService::_load() {
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load("user://player_profile.cfg") != OK) {
		return;
	}
	const String section = "character";
	has_profile = config->get_value(section, "has_profile", false);
	character_kind = config->get_value(section, "character_kind", "");
	hairstyle_id = config->get_value(section, "hairstyle_id", "");
	facial_hair_id = config->get_value(section, "facial_hair_id", "none");
	eyebrows_id = config->get_value(section, "eyebrows_id", "none");
	hair_color_id = config->get_value(section, "hair_color_id", "brown");
	eye_color_id = config->get_value(section, "eye_color_id", "brown");
	skin_tone = config->get_value(section, "skin_tone", "tan");
	human_character = config->get_value(section, "human_character", "");
}

void PlayerProfileService::_save() {
	Ref<ConfigFile> config;
	config.instantiate();
	const String section = "character";
	config->set_value(section, "has_profile", has_profile);
	config->set_value(section, "character_kind", character_kind);
	config->set_value(section, "hairstyle_id", hairstyle_id);
	config->set_value(section, "facial_hair_id", facial_hair_id);
	config->set_value(section, "eyebrows_id", eyebrows_id);
	config->set_value(section, "hair_color_id", hair_color_id);
	config->set_value(section, "eye_color_id", eye_color_id);
	config->set_value(section, "skin_tone", skin_tone);
	config->set_value(section, "human_character", human_character);
	const Error error = config->save("user://player_profile.cfg");
	if (error != OK) {
		UtilityFunctions::push_warning(vformat("Could not save player profile: %s", UtilityFunctions::error_string(error)));
	}
}

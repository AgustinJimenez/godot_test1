#pragma once

// Native ports of components/graphics_look.gd, components/motion_blur_effect.gd, components/graphics_settings.gd and components/player_profile.gd.
// The two autoloads keep their names ("GraphicsSettings", "PlayerProfile": scenes components/graphics_settings.tscn and player_profile.tscn whose root
// is the class below): a global class cannot share a name with an autoload, so the classes are GraphicsSettingsService and PlayerProfileService.

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/compositor_effect.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/render_data.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class RenderingDevice;

// The "look" settings of the graphics configuration (the colour grade, the exposure, reflections, bloom and the upscaler), applied to the viewport and to
// a scene's WorldEnvironment. Every function is a pure function of the settings' values, so a preset is always the same picture.
class GraphicsLook : public RefCounted {
	GDCLASS(GraphicsLook, RefCounted)

protected:
	static void _bind_methods();

public:
	static PackedStringArray grade_names();
	static PackedStringArray upscaler_names();
	static PackedStringArray reflection_names();
	static void apply_viewport(Viewport *p_viewport, const Dictionary &p_values);
	static void apply_environment(WorldEnvironment *p_world_environment, const Dictionary &p_values);
	static void _apply_depth_of_field(WorldEnvironment *p_world_environment, int p_level);
	static void _apply_motion_blur(WorldEnvironment *p_world_environment, int p_level);
};

// Motion blur as a compositor effect (graphics setting "Motion blur"): a compute shader smears the picture along the engine's velocity buffer, after the
// transparent pass (shaders/compute/motion_blur.glsl). GraphicsLook puts one on the scene's WorldEnvironment when the setting is on.
class MotionBlurEffect : public CompositorEffect {
	GDCLASS(MotionBlurEffect, CompositorEffect)

	double strength = 0.5; // how much of the frame's motion is smeared (1 = the whole of it)
	double samples = 10.0;
	RenderingDevice *device = nullptr;
	RID shader;
	RID pipeline;
	RID copy_shader;
	RID copy_pipeline;
	RID sampler;

	void _make_compute();

protected:
	static void _bind_methods();

public:
	MotionBlurEffect();
	~MotionBlurEffect();
	void set_strength(double p_value) { strength = p_value; }
	double get_strength() const { return strength; }
	void set_samples(double p_value) { samples = p_value; }
	double get_samples() const { return samples; }
	void _render_callback(int32_t p_effect_callback_type, RenderData *p_render_data) override;
};

// Persistent project-wide graphics configuration. The pause-menu UI edits this service; scenes only provide ordinary WorldEnvironment and light nodes.
class GraphicsSettingsService : public Node {
	GDCLASS(GraphicsSettingsService, Node)

public:
	enum Preset { PRESET_LOW, PRESET_MEDIUM, PRESET_HIGH, PRESET_ULTRA, PRESET_CUSTOM };

private:
	int current_preset = PRESET_HIGH;
	Dictionary values;
	Timer *save_timer = nullptr;
	bool ephemeral = false; // a test preset from the environment: never saved
	CanvasLayer *grain_layer = nullptr;
	Ref<ShaderMaterial> grain_material;
	Array window_signature;

	void _ephemeral_preset();
	void _apply_anti_aliasing(Viewport *p_viewport, int p_mode);
	void _apply_shadow_atlas(int p_quality);
	void _apply_scene_node(Node *p_node);
	void _apply_film_grain(int p_level);
	void _apply_window();
	void _first_run_preset();
	Variant _sanitize_value(const StringName &p_key, const Variant &p_value) const;
	void _load();
	void _queue_save();
	void _save();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	String get_preset_name(int p_preset) const;
	Variant get_graphics_value(const StringName &p_key) const;
	void set_preset(int p_preset);
	void set_graphics_value(const StringName &p_key, const Variant &p_value);
	void apply();
	void _apply_single_node(Node *p_node);
	void _on_node_added(Node *p_node);
	int get_current_preset() const { return current_preset; }
	void set_current_preset(int p_value) { current_preset = p_value; }
	Dictionary get_values() const { return values; }
	void set_values(const Dictionary &p_values) { values = p_values; }
	static int preset_for_hardware(const String &p_adapter, int p_device_type, int p_threads);
};

// Persists the player's Character Creator choice across restarts (same ConfigFile/user:// shape as the graphics settings, not a general save system).
// PlayerBody reads this on _ready() to spawn as the chosen look instead of its default character_scene.
class PlayerProfileService : public Node {
	GDCLASS(PlayerProfileService, Node)

	bool has_profile = false;
	String character_kind;
	String hairstyle_id;
	String facial_hair_id = "none";
	String eyebrows_id = "none";
	String hair_color_id = "brown";
	String eye_color_id = "brown";
	String skin_tone = "tan";
	// The character saved by the parametric human editor (CharacterStore name): when set, the player is that character (HumanAvatar).
	String human_character;

	void _load();
	void _save();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void set_profile(const String &p_kind, const String &p_hair, const String &p_facial_hair, const String &p_eyebrows, const String &p_hair_color, const String &p_eye_color, const String &p_tone);
	void set_human_character(const String &p_character_name);

#define PROFILE_ACCESSORS(type, name)                          \
	type get_##name() const { return name; }                   \
	void set_##name(const type &p_value) { name = p_value; }
	bool get_has_profile() const { return has_profile; }
	void set_has_profile(bool p_value) { has_profile = p_value; }
	PROFILE_ACCESSORS(String, character_kind)
	PROFILE_ACCESSORS(String, hairstyle_id)
	PROFILE_ACCESSORS(String, facial_hair_id)
	PROFILE_ACCESSORS(String, eyebrows_id)
	PROFILE_ACCESSORS(String, hair_color_id)
	PROFILE_ACCESSORS(String, eye_color_id)
	PROFILE_ACCESSORS(String, skin_tone)
	String get_human_character() const { return human_character; }
	void set_human_character_raw(const String &p_value) { human_character = p_value; }
#undef PROFILE_ACCESSORS
};

} // namespace godot

VARIANT_ENUM_CAST(godot::GraphicsSettingsService::Preset);

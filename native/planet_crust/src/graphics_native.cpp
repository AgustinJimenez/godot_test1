#include "graphics_native.h"

#include <godot_cpp/classes/camera_attributes_practical.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/compositor.hpp>
#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rd_sampler_state.hpp>
#include <godot_cpp/classes/rd_shader_file.hpp>
#include <godot_cpp/classes/rd_shader_spirv.hpp>
#include <godot_cpp/classes/rd_uniform.hpp>
#include <godot_cpp/classes/reg_ex.hpp>
#include <godot_cpp/classes/reg_ex_match.hpp>
#include <godot_cpp/classes/render_scene_buffers_rd.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/uniform_set_cache_rd.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
enum AntiAliasing { AA_OFF, AA_FXAA, AA_SMAA, AA_TAA, AA_MSAA_2X, AA_MSAA_4X, AA_MSAA_8X };
enum ShadowQuality { SHADOW_OFF, SHADOW_LOW, SHADOW_MEDIUM, SHADOW_HIGH };

const char *const SETTINGS_PATH = "user://settings.cfg";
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

const Dictionary &default_values() {
	static Dictionary *table = nullptr;
	if (table == nullptr) {
		table = memnew(Dictionary);
		Dictionary &d = *table;
		d[StringName("render_scale")] = 1.0;
		d[StringName("anti_aliasing")] = (int)AA_TAA;
		d[StringName("shadow_quality")] = (int)SHADOW_MEDIUM;
		d[StringName("ssao")] = true;
		d[StringName("ssil")] = false;
		d[StringName("glow")] = false;
		d[StringName("cloud_quality")] = 2;
		d[StringName("upscaler")] = 0; // 0 off, 1 FSR 1, 2 FSR 2 (only below 100% render scale)
		d[StringName("debanding")] = false;
		d[StringName("colour_grade")] = 0;
		d[StringName("auto_exposure")] = false;
		d[StringName("reflections")] = 0; // 0 off, 1 low, 2 high (screen space)
		d[StringName("volumetric_fog")] = false; // light shafts near the ground
		d[StringName("particles")] = false; // dust and pollen in the air
		d[StringName("occlusion_culling")] = false;
		d[StringName("decals")] = false; // footprints in snow, sand and mud
		d[StringName("sdfgi")] = false; // experimental: it reset the GPU in a coast view, so no preset turns it on
		d[StringName("cloud_shadows")] = false;
		d[StringName("ground_detail")] = 1;
		d[StringName("plant_range")] = 1;
		d[StringName("tree_range")] = 1;
		d[StringName("plant_bend")] = 1;
		d[StringName("voxel_ground")] = true; // caves and digging, a GAME feature: on in every preset, a toggle for the player (task 101)
		d[StringName("plant_shadows")] = 2;
		d[StringName("mesh_detail")] = 1;
		d[StringName("grass_density")] = 1;
		d[StringName("grass_range")] = 2;
		d[StringName("vegetation_fade")] = true;
		d[StringName("far_tree_density")] = 0;
		d[StringName("terrain_range")] = 1;
		// not part of a preset (a taste or the machine, not a quality level):
		d[StringName("fov")] = 75.0;
		d[StringName("brightness")] = 1.0;
		d[StringName("agx_tuned")] = false;
		d[StringName("film_grain")] = 0;
		d[StringName("depth_of_field")] = 0;
		d[StringName("motion_blur")] = 0;
		d[StringName("fsr_sharpness")] = 0.2;
		d[StringName("window_mode")] = -1; // -1 as launched, 0 windowed, 1 borderless fullscreen, 2 exclusive fullscreen
		d[StringName("window_width")] = 0;
		d[StringName("window_height")] = 0;
		d[StringName("monitor")] = -1;
		d[StringName("vsync")] = true;
		d[StringName("max_fps")] = 120;
		d[StringName("tone_mapper")] = (int)Environment::TONE_MAPPER_FILMIC;
		d[StringName("hdr")] = false;
	}
	return *table;
}

struct PresetRow {
	const char *key;
	Variant value;
};

// The presets' values: LOW, MEDIUM, HIGH, ULTRA.
Dictionary preset_values(int p_preset) {
	Dictionary d;
	auto set = [&d](const char *key, const Variant &value) { d[StringName(key)] = value; };
	switch (p_preset) {
		case 0: // LOW
			set("render_scale", 0.65);
			set("anti_aliasing", (int)AA_OFF);
			set("shadow_quality", (int)SHADOW_OFF);
			set("ssao", false);
			set("ssil", false);
			set("glow", false);
			set("cloud_quality", 0);
			set("upscaler", 0);
			set("debanding", false);
			set("colour_grade", 0);
			set("auto_exposure", false);
			set("reflections", 0);
			set("volumetric_fog", false);
			set("ground_detail", 1);
			set("cloud_shadows", false);
			set("tree_range", 0);
			set("plant_range", 0);
			set("plant_bend", 0);
			set("plant_shadows", 0);
			set("grass_density", 0);
			set("grass_range", 0);
			set("vegetation_fade", false);
			set("far_tree_density", 0);
			set("terrain_range", 0);
			set("mesh_detail", 0);
			break;
		case 1: // MEDIUM
			set("render_scale", 0.8);
			set("anti_aliasing", (int)AA_SMAA);
			set("shadow_quality", (int)SHADOW_LOW);
			set("ssao", false);
			set("ssil", false);
			set("glow", false);
			set("cloud_quality", 1);
			set("upscaler", 0);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 0);
			set("volumetric_fog", false);
			set("ground_detail", 1);
			set("cloud_shadows", false);
			set("tree_range", 0);
			set("plant_range", 1);
			set("plant_bend", 1);
			set("plant_shadows", 1);
			set("grass_density", 1);
			set("grass_range", 1);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 0);
			break;
		case 2: // HIGH
			set("render_scale", 1.0);
			set("anti_aliasing", (int)AA_TAA);
			set("shadow_quality", (int)SHADOW_MEDIUM);
			set("ssao", true);
			set("ssil", false);
			set("glow", true);
			set("cloud_quality", 2);
			set("upscaler", 2);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 0);
			set("volumetric_fog", true);
			set("ground_detail", 2);
			set("cloud_shadows", true);
			set("decals", true);
			set("occlusion_culling", true);
			set("particles", true);
			set("tree_range", 1);
			set("plant_range", 1);
			set("plant_bend", 1);
			set("plant_shadows", 2);
			set("grass_density", 1);
			set("grass_range", 2);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 1);
			break;
		case 3: // ULTRA
			set("render_scale", 1.15);
			set("anti_aliasing", (int)AA_TAA);
			set("shadow_quality", (int)SHADOW_HIGH);
			set("ssao", true);
			set("ssil", true);
			set("glow", true);
			set("cloud_quality", 2);
			set("upscaler", 2);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 2);
			set("volumetric_fog", true);
			set("ground_detail", 3);
			set("cloud_shadows", true);
			set("sdfgi", false);
			set("decals", true);
			set("occlusion_culling", true);
			set("particles", true);
			set("tree_range", 2);
			set("plant_range", 2);
			set("plant_bend", 2);
			set("plant_shadows", 2);
			set("grass_density", 1);
			set("grass_range", 2);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 1);
			break;
		default:
			break;
	}
	return d;
}

const char *const PRESET_NAMES[] = { "Low", "Medium", "High", "Ultra", "Custom" };

bool in_quality_keys(const String &p_key) {
	for (const char *key : QUALITY_KEYS) {
		if (p_key == key) {
			return true;
		}
	}
	return false;
}

const Array &grade_table() {
	// [contrast, saturation, brightness] by level (none, natural, vivid, filmic)
	static Array *table = nullptr;
	if (table == nullptr) {
		table = memnew(Array);
		const double rows[4][3] = { { 1.0, 1.0, 1.0 }, { 1.06, 1.1, 1.0 }, { 1.12, 1.28, 1.0 }, { 1.14, 0.94, 0.98 } };
		for (const auto &row : rows) {
			Array entry;
			entry.push_back(row[0]);
			entry.push_back(row[1]);
			entry.push_back(row[2]);
			table->push_back(entry);
		}
	}
	return *table;
}

Variant value_of(const Dictionary &p_values, const char *p_key, const Variant &p_default) {
	const StringName key(p_key);
	return p_values.has(key) ? p_values[key] : p_default;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------
// GraphicsLook

void GraphicsLook::_bind_methods() {
	ClassDB::bind_static_method("GraphicsLook", D_METHOD("grade_names"), &GraphicsLook::grade_names);
	ClassDB::bind_static_method("GraphicsLook", D_METHOD("upscaler_names"), &GraphicsLook::upscaler_names);
	ClassDB::bind_static_method("GraphicsLook", D_METHOD("reflection_names"), &GraphicsLook::reflection_names);
	ClassDB::bind_static_method("GraphicsLook", D_METHOD("apply_viewport", "viewport", "values"), &GraphicsLook::apply_viewport);
	ClassDB::bind_static_method("GraphicsLook", D_METHOD("apply_environment", "world_environment", "values"), &GraphicsLook::apply_environment);
}

PackedStringArray GraphicsLook::grade_names() {
	PackedStringArray out;
	for (const char *name : { "None", "Natural", "Vivid", "Filmic" }) {
		out.push_back(name);
	}
	return out;
}

PackedStringArray GraphicsLook::upscaler_names() {
	PackedStringArray out;
	for (const char *name : { "Off", "FSR 1", "FSR 2" }) {
		out.push_back(name);
	}
	return out;
}

PackedStringArray GraphicsLook::reflection_names() {
	PackedStringArray out;
	for (const char *name : { "Off", "Low", "High" }) {
		out.push_back(name);
	}
	return out;
}

// The viewport's part: the upscaler (and its sharpness) and the debanding of smooth gradients. FSR 2 does its own temporal anti-aliasing, so it replaces
// the TAA / MSAA / FXAA choice.
void GraphicsLook::apply_viewport(Viewport *p_viewport, const Dictionary &p_values) {
	const int upscaler = value_of(p_values, "upscaler", 0);
	const double scale = value_of(p_values, "render_scale", 1.0);
	switch (upscaler) {
		case 2:
			p_viewport->set_scaling_3d_mode(scale < 0.999 ? Viewport::SCALING_3D_MODE_FSR2 : Viewport::SCALING_3D_MODE_BILINEAR);
			break;
		case 1:
			p_viewport->set_scaling_3d_mode(scale < 0.999 ? Viewport::SCALING_3D_MODE_FSR : Viewport::SCALING_3D_MODE_BILINEAR);
			break;
		default:
			p_viewport->set_scaling_3d_mode(Viewport::SCALING_3D_MODE_BILINEAR);
			break;
	}
	p_viewport->set_fsr_sharpness((double)value_of(p_values, "fsr_sharpness", 0.2));
	p_viewport->set_use_debanding((bool)value_of(p_values, "debanding", false));
	// things hidden behind hills and buildings are not drawn, and the meshes of plants and rocks keep their detail longer
	p_viewport->set_use_occlusion_culling((bool)value_of(p_values, "occlusion_culling", false));
	// (task 101) the mesh detail: the error in pixels a mesh may show before a cheaper level of detail takes over: Normal 2 (the engine's own),
	// Sharp 1, Sharpest 0.5. PLANET_LOD_THRESHOLD overrides.
	static const double thresholds[3] = { 2.0, 1.0, 0.5 };
	OS *os = OS::get_singleton();
	if (os->has_environment("PLANET_LOD_THRESHOLD")) {
		p_viewport->set_mesh_lod_threshold(os->get_environment("PLANET_LOD_THRESHOLD").to_float());
	} else {
		p_viewport->set_mesh_lod_threshold(thresholds[CLAMP((int)value_of(p_values, "mesh_detail", 1), 0, 2)]);
	}
	p_viewport->set_texture_mipmap_bias(upscaler > 0 && scale < 0.999 ? -0.5f : 0.0f);
	if (p_viewport->get_scaling_3d_mode() == Viewport::SCALING_3D_MODE_FSR2) {
		p_viewport->set_use_taa(false);
		p_viewport->set_msaa_3d(Viewport::MSAA_DISABLED);
		p_viewport->set_screen_space_aa(Viewport::SCREEN_SPACE_AA_DISABLED);
	}
}

// The environment's part: the grade, the reflections, the bloom and the auto exposure.
void GraphicsLook::apply_environment(WorldEnvironment *p_world_environment, const Dictionary &p_values) {
	Ref<Environment> environment = p_world_environment->get_environment();
	if (environment.is_null()) {
		return;
	}
	const Array &grades = grade_table();
	const int grade_index = value_of(p_values, "colour_grade", 0);
	const Array grade = grades[CLAMP(grade_index, 0, (int)grades.size() - 1)];
	const double brightness = value_of(p_values, "brightness", 1.0); // (task 101: the "Brightness" setting multiplies the grade's)
	environment->set_adjustment_enabled(grade_index > 0 || Math::abs(brightness - 1.0) > 0.001);
	environment->set_adjustment_contrast(grade[0]);
	environment->set_adjustment_saturation(grade[1]);
	environment->set_adjustment_brightness((double)grade[2] * brightness);
	// the AgX look (task 101): only with the AgX tone mapper; the others keep their own curve
	const bool agx_tuned = (bool)value_of(p_values, "agx_tuned", false) && (int)value_of(p_values, "tone_mapper", (int)Environment::TONE_MAPPER_FILMIC) == (int)Environment::TONE_MAPPER_AGX;
	environment->set_tonemap_exposure(agx_tuned ? 1.12f : 1.0f);
	environment->set("tonemap_agx_contrast", agx_tuned ? 1.32 : 1.25); // (1.25 is the engine's default)
	const int reflections = value_of(p_values, "reflections", 0);
	environment->set_ssr_enabled(reflections > 0);
	environment->set_ssr_max_steps(reflections == 1 ? 48 : 96);
	environment->set_ssr_fade_in(0.15f);
	environment->set_ssr_fade_out(2.0f);
	environment->set_ssr_depth_tolerance(0.2f);
	environment->set_sdfgi_enabled((bool)value_of(p_values, "sdfgi", false));
	if (environment->is_sdfgi_enabled()) {
		environment->set_sdfgi_use_occlusion(true);
		environment->set_sdfgi_min_cell_size(1.0f);
		environment->set_sdfgi_cascades(4);
		environment->set_sdfgi_energy(0.8f);
	}
	if ((bool)value_of(p_values, "glow", false)) {
		// a bloom that catches the sun, the snow and wet ground without washing the picture out
		environment->set_glow_intensity(0.7f);
		environment->set_glow_strength(0.9f);
		environment->set_glow_bloom(0.04f);
		environment->set_glow_hdr_bleed_threshold(1.1f);
		environment->set_glow_hdr_bleed_scale(1.6f);
		environment->set_glow_blend_mode(Environment::GLOW_BLEND_MODE_SOFTLIGHT);
	}
	Ref<CameraAttributes> existing = p_world_environment->get_camera_attributes();
	Ref<CameraAttributesPractical> attributes = existing;
	if ((bool)value_of(p_values, "auto_exposure", false)) {
		if (attributes.is_null()) {
			attributes.instantiate();
			p_world_environment->set_camera_attributes(attributes);
		}
		attributes->set_auto_exposure_enabled(true);
		attributes->set_auto_exposure_speed(0.6f); // (slow: an eye, not a flash)
		attributes->set_auto_exposure_scale(0.4f);
		attributes->set("auto_exposure_min_sensitivity", 40.0); // (a dark night is not lit up to day)
		attributes->set("auto_exposure_max_sensitivity", 400.0);
	} else if (attributes.is_valid()) {
		attributes->set_auto_exposure_enabled(false);
	}
	_apply_depth_of_field(p_world_environment, value_of(p_values, "depth_of_field", 0));
	_apply_motion_blur(p_world_environment, value_of(p_values, "motion_blur", 0));
}

// (task 101) The far blur of the engine's camera attributes: what lies beyond a distance is blurred, the more the farther. The planet's horizon is always
// far, so Light blurs from 200 m and Strong from 80 m, both gently.
void GraphicsLook::_apply_depth_of_field(WorldEnvironment *p_world_environment, int p_level) {
	Ref<CameraAttributesPractical> attributes = p_world_environment->get_camera_attributes();
	if (p_level <= 0) {
		if (attributes.is_valid()) {
			attributes->set_dof_blur_far_enabled(false);
		}
		return;
	}
	if (attributes.is_null()) {
		attributes.instantiate();
		p_world_environment->set_camera_attributes(attributes);
	}
	attributes->set_dof_blur_far_enabled(true);
	attributes->set_dof_blur_far_distance(p_level == 1 ? 200.0f : 80.0f);
	attributes->set_dof_blur_far_transition(p_level == 1 ? 600.0f : 400.0f);
	attributes->set_dof_blur_amount(p_level == 1 ? 0.05f : 0.1f);
}

// (task 101) Motion blur: a compositor effect on the WorldEnvironment, made when first wanted and switched off, not removed.
void GraphicsLook::_apply_motion_blur(WorldEnvironment *p_world_environment, int p_level) {
	Ref<MotionBlurEffect> effect;
	Ref<Compositor> compositor = p_world_environment->get_compositor();
	if (compositor.is_valid()) {
		TypedArray<CompositorEffect> effects = compositor->get_compositor_effects();
		for (int i = 0; i < effects.size(); i++) {
			Ref<MotionBlurEffect> candidate = effects[i];
			if (candidate.is_valid()) {
				effect = candidate;
			}
		}
	}
	if (p_level <= 0) {
		if (effect.is_valid()) {
			effect->set_enabled(false);
		}
		return;
	}
	if (effect.is_null()) {
		if (compositor.is_null()) {
			compositor.instantiate();
		}
		effect.instantiate();
		TypedArray<CompositorEffect> effects = compositor->get_compositor_effects().duplicate();
		effects.push_back(effect);
		compositor->set_compositor_effects(effects);
		p_world_environment->set_compositor(compositor);
	}
	effect->set_strength(p_level == 1 ? 0.5 : 1.0);
	effect->set_enabled(true);
}

// ---------------------------------------------------------------------------------------------------------
// MotionBlurEffect

void MotionBlurEffect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_strength", "value"), &MotionBlurEffect::set_strength);
	ClassDB::bind_method(D_METHOD("get_strength"), &MotionBlurEffect::get_strength);
	ClassDB::bind_method(D_METHOD("set_samples", "value"), &MotionBlurEffect::set_samples);
	ClassDB::bind_method(D_METHOD("get_samples"), &MotionBlurEffect::get_samples);
	ClassDB::bind_method(D_METHOD("_make_compute"), &MotionBlurEffect::_make_compute);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "strength"), "set_strength", "get_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "samples"), "set_samples", "get_samples");
}

MotionBlurEffect::MotionBlurEffect() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_effect_callback_type(CompositorEffect::EFFECT_CALLBACK_TYPE_POST_TRANSPARENT);
	set_needs_motion_vectors(true); // (the velocity buffer is made even without TAA)
	RenderingServer::get_singleton()->call_on_render_thread(Callable(this, "_make_compute"));
}

MotionBlurEffect::~MotionBlurEffect() {
	if (device != nullptr) {
		if (sampler.is_valid()) {
			device->free_rid(sampler);
		}
		if (shader.is_valid()) {
			device->free_rid(shader); // (the pipeline goes with it)
		}
		if (copy_shader.is_valid()) {
			device->free_rid(copy_shader);
		}
	}
}

void MotionBlurEffect::_make_compute() {
	device = RenderingServer::get_singleton()->get_rendering_device();
	if (device == nullptr) {
		return;
	}
	Ref<RDShaderFile> file = ResourceLoader::get_singleton()->load("res://shaders/compute/motion_blur.glsl");
	if (file.is_null()) {
		UtilityFunctions::push_warning("MotionBlurEffect: res://shaders/compute/motion_blur.glsl did not load");
		return;
	}
	shader = device->shader_create_from_spirv(file->get_spirv());
	if (!shader.is_valid()) {
		return;
	}
	pipeline = device->compute_pipeline_create(shader);
	Ref<RDShaderFile> copy_file = ResourceLoader::get_singleton()->load("res://shaders/compute/motion_blur_copy.glsl");
	if (copy_file.is_valid()) {
		copy_shader = device->shader_create_from_spirv(copy_file->get_spirv());
		copy_pipeline = device->compute_pipeline_create(copy_shader);
	}
	Ref<RDSamplerState> state;
	state.instantiate();
	state->set_min_filter(RenderingDevice::SAMPLER_FILTER_LINEAR);
	state->set_mag_filter(RenderingDevice::SAMPLER_FILTER_LINEAR);
	state->set_repeat_u(RenderingDevice::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE);
	state->set_repeat_v(RenderingDevice::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE);
	sampler = device->sampler_create(state);
}

void MotionBlurEffect::_render_callback(int32_t p_effect_callback_type, RenderData *p_render_data) {
	if (device == nullptr || !pipeline.is_valid() || !copy_pipeline.is_valid() || !get_enabled() || p_render_data == nullptr) {
		return;
	}
	Ref<RenderSceneBuffersRD> buffers = p_render_data->get_render_scene_buffers();
	if (buffers.is_null()) {
		return;
	}
	const Vector2i size = buffers->get_internal_size();
	if (size.x <= 0 || size.y <= 0) {
		return;
	}
	const uint32_t usage = RenderingDevice::TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice::TEXTURE_USAGE_STORAGE_BIT;
	buffers->create_texture("motion_blur", "copy", RenderingDevice::DATA_FORMAT_R16G16B16A16_SFLOAT, usage, RenderingDevice::TEXTURE_SAMPLES_1, size, 1, 1, false, false);
	PackedFloat32Array constants_floats;
	constants_floats.push_back((float)size.x);
	constants_floats.push_back((float)size.y);
	constants_floats.push_back((float)strength);
	constants_floats.push_back((float)samples);
	const PackedByteArray constants = constants_floats.to_byte_array();
	PackedFloat32Array copy_floats;
	copy_floats.push_back((float)size.x);
	copy_floats.push_back((float)size.y);
	copy_floats.push_back(0.0f);
	copy_floats.push_back(0.0f);
	const PackedByteArray copy_constants = copy_floats.to_byte_array();
	const int groups_x = (size.x - 1) / 8 + 1;
	const int groups_y = (size.y - 1) / 8 + 1;
	const uint32_t views = buffers->get_view_count();
	for (uint32_t view = 0; view < views; view++) {
		const RID colour = buffers->get_color_layer(view);
		const RID velocity = buffers->get_velocity_layer(view);
		const RID copy = buffers->get_texture_slice("motion_blur", "copy", view, 0, 1, 1);
		if (!colour.is_valid() || !velocity.is_valid() || !copy.is_valid()) {
			continue;
		}
		// step 1: the copy of the colour
		Ref<RDUniform> from;
		from.instantiate();
		from->set_uniform_type(RenderingDevice::UNIFORM_TYPE_IMAGE);
		from->set_binding(0);
		from->add_id(colour);
		Ref<RDUniform> to;
		to.instantiate();
		to->set_uniform_type(RenderingDevice::UNIFORM_TYPE_IMAGE);
		to->set_binding(1);
		to->add_id(copy);
		TypedArray<Ref<RDUniform>> copy_uniforms;
		copy_uniforms.push_back(from);
		copy_uniforms.push_back(to);
		const RID copy_set = UniformSetCacheRD::get_cache(copy_shader, 0, copy_uniforms);
		int64_t copy_list = device->compute_list_begin();
		device->compute_list_bind_compute_pipeline(copy_list, copy_pipeline);
		device->compute_list_bind_uniform_set(copy_list, copy_set, 0);
		device->compute_list_set_push_constant(copy_list, copy_constants, copy_constants.size());
		device->compute_list_dispatch(copy_list, groups_x, groups_y, 1);
		device->compute_list_end();
		// step 2: the blur, reading the copy
		Ref<RDUniform> image;
		image.instantiate();
		image->set_uniform_type(RenderingDevice::UNIFORM_TYPE_IMAGE);
		image->set_binding(0);
		image->add_id(colour);
		Ref<RDUniform> source;
		source.instantiate();
		source->set_uniform_type(RenderingDevice::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE);
		source->set_binding(1);
		source->add_id(sampler);
		source->add_id(copy);
		Ref<RDUniform> motion;
		motion.instantiate();
		motion->set_uniform_type(RenderingDevice::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE);
		motion->set_binding(2);
		motion->add_id(sampler);
		motion->add_id(velocity);
		TypedArray<Ref<RDUniform>> uniforms;
		uniforms.push_back(image);
		uniforms.push_back(source);
		uniforms.push_back(motion);
		const RID uniform_set = UniformSetCacheRD::get_cache(shader, 0, uniforms);
		int64_t list = device->compute_list_begin();
		device->compute_list_bind_compute_pipeline(list, pipeline);
		device->compute_list_bind_uniform_set(list, uniform_set, 0);
		device->compute_list_set_push_constant(list, constants, constants.size());
		device->compute_list_dispatch(list, groups_x, groups_y, 1);
		device->compute_list_end();
	}
}

// ---------------------------------------------------------------------------------------------------------
// GraphicsSettingsService

void GraphicsSettingsService::_bind_methods() {
	ADD_SIGNAL(MethodInfo("settings_changed", PropertyInfo(Variant::INT, "preset")));
	BIND_ENUM_CONSTANT(PRESET_LOW);
	BIND_ENUM_CONSTANT(PRESET_MEDIUM);
	BIND_ENUM_CONSTANT(PRESET_HIGH);
	BIND_ENUM_CONSTANT(PRESET_ULTRA);
	BIND_ENUM_CONSTANT(PRESET_CUSTOM);
	ClassDB::bind_method(D_METHOD("get_preset_name", "preset"), &GraphicsSettingsService::get_preset_name);
	ClassDB::bind_method(D_METHOD("get_graphics_value", "key"), &GraphicsSettingsService::get_graphics_value);
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &GraphicsSettingsService::set_preset);
	ClassDB::bind_method(D_METHOD("set_graphics_value", "key", "value"), &GraphicsSettingsService::set_graphics_value);
	ClassDB::bind_method(D_METHOD("apply"), &GraphicsSettingsService::apply);
	ClassDB::bind_method(D_METHOD("_apply_single_node", "node"), &GraphicsSettingsService::_apply_single_node);
	ClassDB::bind_method(D_METHOD("_on_node_added", "node"), &GraphicsSettingsService::_on_node_added);
	ClassDB::bind_method(D_METHOD("_save"), &GraphicsSettingsService::_save);
	ClassDB::bind_method(D_METHOD("get_current_preset"), &GraphicsSettingsService::get_current_preset);
	ClassDB::bind_method(D_METHOD("set_current_preset", "value"), &GraphicsSettingsService::set_current_preset);
	ClassDB::bind_method(D_METHOD("get_values"), &GraphicsSettingsService::get_values);
	ClassDB::bind_method(D_METHOD("set_values", "values"), &GraphicsSettingsService::set_values);
	ClassDB::bind_static_method("GraphicsSettingsService", D_METHOD("preset_for_hardware", "adapter", "device_type", "threads"), &GraphicsSettingsService::preset_for_hardware);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "current_preset", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_current_preset", "get_current_preset");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_values", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_values", "get_values");
}

void GraphicsSettingsService::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	values = default_values().duplicate();
	set_process_mode(Node::PROCESS_MODE_ALWAYS);
	save_timer = memnew(Timer);
	save_timer->set_one_shot(true);
	save_timer->set_wait_time(0.25);
	save_timer->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	save_timer->connect("timeout", Callable(this, "_save"));
	add_child(save_timer);
	const bool first_run = !FileAccess::file_exists(SETTINGS_PATH);
	_load();
	_ephemeral_preset();
	if (first_run && !ephemeral) {
		_first_run_preset();
	}
	get_tree()->connect("node_added", Callable(this, "_on_node_added"));
	apply();
}

// `PLANET_PRESET=low|medium|high|ultra` (for pictures and tests): that preset is used for this run only, and nothing is written to the saved settings.
void GraphicsSettingsService::_ephemeral_preset() {
	OS *os = OS::get_singleton();
	if (os->has_environment("PLANET_PRESET")) {
		const String wanted = os->get_environment("PLANET_PRESET").capitalize();
		for (int which = 0; which < 4; which++) {
			if (wanted == PRESET_NAMES[which]) {
				ephemeral = true;
				current_preset = which;
				const Dictionary preset = preset_values(which);
				const Array keys = preset.keys();
				for (int i = 0; i < keys.size(); i++) {
					values[keys[i]] = preset[keys[i]];
				}
				break;
			}
		}
	}
	// `PLANET_GFX=key=value,key=value` (task 101): single settings on top of the preset, for this run only (the cost of one option)
	if (os->has_environment("PLANET_GFX")) {
		ephemeral = true;
		const PackedStringArray pairs = os->get_environment("PLANET_GFX").split(",");
		for (const String &pair : pairs) {
			const StringName key(pair.get_slice("=", 0));
			if (!default_values().has(key)) {
				continue;
			}
			const String text = pair.get_slice("=", 1);
			const Variant old = default_values()[key];
			Variant parsed;
			if (old.get_type() == Variant::BOOL) {
				parsed = text == "true";
			} else if (old.get_type() == Variant::FLOAT) {
				parsed = text.to_float();
			} else {
				parsed = text.to_int();
			}
			values[key] = _sanitize_value(key, parsed);
		}
	}
}

String GraphicsSettingsService::get_preset_name(int p_preset) const {
	return p_preset >= 0 && p_preset < 5 ? String(PRESET_NAMES[p_preset]) : String("Custom");
}

Variant GraphicsSettingsService::get_graphics_value(const StringName &p_key) const {
	if (values.has(p_key)) {
		return values[p_key];
	}
	return default_values().has(p_key) ? default_values()[p_key] : Variant();
}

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

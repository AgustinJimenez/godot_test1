#include "graphics_native_internal.h"

namespace {

struct PresetRow {
	const char *key;
	Variant value;
};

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

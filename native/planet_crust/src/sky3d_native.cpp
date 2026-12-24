// Sky3D, an atmospheric day and night cycle, in C++. Ported from the GDScript of the Sky3D 2.1 add-on; its shaders, textures and license are in addons/sky_3d.
// Copyright (c) 2023-2025 Cory Petkovsek and Contributors
// Copyright (c) 2021 J. Cuellar

#include "sky3d_native.h"

#include <godot_cpp/classes/physical_sky_material.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

#define SKY3D_BIND(m_name, ...)                                                    \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &Sky3D::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &Sky3D::get_##m_name);          \
	ADD_PROPERTY(PropertyInfo(__VA_ARGS__), "set_" #m_name, "get_" #m_name)

#define SKY3D_READ(m_name, ...)                                           \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &Sky3D::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(__VA_ARGS__), "", "get_" #m_name)

void Sky3D::_bind_methods() {
	ADD_SIGNAL(MethodInfo("environment_changed", PropertyInfo(Variant::OBJECT, "environment")));
	ClassDB::bind_method(D_METHOD("hide_sky"), &Sky3D::hide_sky);
	ClassDB::bind_method(D_METHOD("show_sky"), &Sky3D::show_sky);
	ClassDB::bind_method(D_METHOD("is_day"), &Sky3D::is_day);
	ClassDB::bind_method(D_METHOD("is_night"), &Sky3D::is_night);
	ClassDB::bind_method(D_METHOD("pause"), &Sky3D::pause);
	ClassDB::bind_method(D_METHOD("resume"), &Sky3D::resume);

	const int64_t hidden = PROPERTY_USAGE_NONE; // (neither saved nor shown)
	const int64_t shown = PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY;
	SKY3D_READ(sun, Variant::OBJECT, "sun", PROPERTY_HINT_NONE, "", hidden);
	SKY3D_READ(moon, Variant::OBJECT, "moon", PROPERTY_HINT_NONE, "", hidden);
	SKY3D_READ(tod, Variant::OBJECT, "tod", PROPERTY_HINT_NONE, "", hidden);
	SKY3D_READ(sky, Variant::OBJECT, "sky", PROPERTY_HINT_NONE, "", hidden);
	SKY3D_READ(sky_material, Variant::OBJECT, "sky_material", PROPERTY_HINT_NONE, "", hidden);
	SKY3D_READ(version, Variant::STRING, "version", PROPERTY_HINT_NONE, "", shown);
	SKY3D_BIND(sky3d_enabled, Variant::BOOL, "sky3d_enabled");
	ADD_GROUP("Visibility", "");
	SKY3D_BIND(sky_enabled, Variant::BOOL, "sky_enabled");
	SKY3D_BIND(clouds_enabled, Variant::BOOL, "clouds_enabled");
	SKY3D_BIND(lights_enabled, Variant::BOOL, "lights_enabled");
	SKY3D_BIND(fog_enabled, Variant::BOOL, "fog_enabled");
	ADD_GROUP("Time", "");
	SKY3D_BIND(editor_time_enabled, Variant::BOOL, "editor_time_enabled");
	SKY3D_BIND(game_time_enabled, Variant::BOOL, "game_time_enabled");
	SKY3D_READ(game_date, Variant::STRING, "game_date", PROPERTY_HINT_NONE, "", shown);
	SKY3D_READ(game_time, Variant::STRING, "game_time", PROPERTY_HINT_NONE, "", shown);
	SKY3D_BIND(current_time, Variant::FLOAT, "current_time", PROPERTY_HINT_RANGE, "0.0,23.9998,0.01");
	SKY3D_BIND(minutes_per_day, Variant::FLOAT, "minutes_per_day", PROPERTY_HINT_RANGE, "-1440,1440,0.1");
	SKY3D_BIND(update_interval, Variant::FLOAT, "update_interval", PROPERTY_HINT_RANGE, "0.016,10.0,0.001");
	ADD_GROUP("Lighting", "");
	SKY3D_BIND(camera_exposure, Variant::FLOAT, "camera_exposure", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(tonemap_exposure, Variant::FLOAT, "tonemap_exposure", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(skydome_energy, Variant::FLOAT, "skydome_energy", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(cloud_intensity, Variant::FLOAT, "cloud_intensity", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(sun_energy, Variant::FLOAT, "sun_energy", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(sun_shadow_opacity, Variant::FLOAT, "sun_shadow_opacity", PROPERTY_HINT_RANGE, "0,1,0.005");
	SKY3D_BIND(sky_contribution, Variant::FLOAT, "sky_contribution", PROPERTY_HINT_RANGE, "0,1,0.005");
	SKY3D_BIND(ambient_energy, Variant::FLOAT, "ambient_energy", PROPERTY_HINT_RANGE, "0,16,0.005");
	ADD_SUBGROUP("Night", "");
	SKY3D_BIND(moon_energy, Variant::FLOAT, "moon_energy", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY3D_BIND(moon_shadow_opacity, Variant::FLOAT, "moon_shadow_opacity", PROPERTY_HINT_RANGE, "0,1,0.005");
	SKY3D_BIND(night_ambient_boost, Variant::BOOL, "night_ambient_boost");
	SKY3D_BIND(night_sky_contribution, Variant::FLOAT, "night_sky_contribution", PROPERTY_HINT_RANGE, "0,1,0.005");
	SKY3D_BIND(contribution_tween_time, Variant::FLOAT, "contribution_tween_time", PROPERTY_HINT_RANGE, "0,30,0.05");
	ADD_SUBGROUP("Auto Exposure", "");
	SKY3D_BIND(auto_exposure, Variant::BOOL, "auto_exposure");
	SKY3D_BIND(auto_exposure_scale, Variant::FLOAT, "auto_exposure_scale", PROPERTY_HINT_RANGE, "0.01,16,0.005");
	SKY3D_BIND(auto_exposure_min, Variant::FLOAT, "auto_exposure_min", PROPERTY_HINT_RANGE, "0,1600,0.5");
	SKY3D_BIND(auto_exposure_max, Variant::FLOAT, "auto_exposure_max", PROPERTY_HINT_RANGE, "30,64000,0.5");
	SKY3D_BIND(auto_exposure_speed, Variant::FLOAT, "auto_exposure_speed", PROPERTY_HINT_RANGE, "0.1,64,0.1");
	ADD_GROUP("Weather", "");
	SKY3D_BIND(wind_speed, Variant::FLOAT, "wind_speed", PROPERTY_HINT_RANGE, "0,120,0.1,or_greater,or_less,suffix:m/s");
	SKY3D_BIND(wind_direction, Variant::FLOAT, "wind_direction", PROPERTY_HINT_RANGE, "-180,180,0.1,radians_as_degrees");
	ADD_GROUP("Overlays", "");
	SKY3D_BIND(show_azimuthal_grid, Variant::BOOL, "show_azimuthal_grid");
	SKY3D_BIND(show_equatorial_grid, Variant::BOOL, "show_equatorial_grid");
}

DirectionalLight3D *Sky3D::get_sun() const {
	return Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(sun_id));
}

DirectionalLight3D *Sky3D::get_moon() const {
	return Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(moon_id));
}

SkyDome *Sky3D::get_sky() const {
	return Object::cast_to<SkyDome>(ObjectDB::get_instance(sky_id));
}

TimeOfDay *Sky3D::get_tod() const {
	return Object::cast_to<TimeOfDay>(ObjectDB::get_instance(tod_id));
}

Ref<CameraAttributesPractical> Sky3D::camera() const {
	return get_camera_attributes();
}

// ---- setup -----------------------------------------------------------------------------------------------------------------------------------------------------

void Sky3D::_notification(int p_what) {
	if (p_what == NOTIFICATION_SCENE_INSTANTIATED || p_what == NOTIFICATION_ENTER_TREE) {
		initialize();
	}
}

void Sky3D::_enter_tree() {
	start_sky_contrib_tween();
}

// The child called `p_name`, or a new one when this is in the tree.
template <class T>
static T *part(Node *p_parent, const char *p_name, bool &r_made) {
	r_made = false;
	if (p_parent->has_node(NodePath(p_name))) {
		return Object::cast_to<T>(p_parent->get_node_or_null(NodePath(p_name)));
	}
	if (!p_parent->is_inside_tree()) {
		return nullptr;
	}
	T *made = memnew(T);
	made->set_name(p_name);
	p_parent->add_child(made, true);
	made->set_owner(p_parent->get_tree()->get_edited_scene_root());
	r_made = true;
	return made;
}

void Sky3D::initialize() {
	Ref<Environment> environment = get_environment();
	if (environment.is_null()) {
		environment.instantiate();
		environment->set_background(Environment::BG_SKY);
		environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
		environment->set_ambient_light_sky_contribution(0.7);
		environment->set_ambient_light_energy(1.0);
		environment->set_reflection_source(Environment::REFLECTION_SOURCE_SKY);
		environment->set_tonemapper(Environment::TONE_MAPPER_ACES);
		environment->set_tonemap_white(6.0);
		set_environment(environment);
		emit_signal("environment_changed", environment);
	}
	Ref<Sky> dome_sky = environment->get_sky();
	if (dome_sky.is_null() || Object::cast_to<PhysicalSkyMaterial>(dome_sky->get_material().ptr()) != nullptr) {
		Ref<ShaderMaterial> material;
		material.instantiate();
		material->set_shader(ResourceLoader::get_singleton()->load("res://addons/sky_3d/shaders/SkyMaterial.gdshader"));
		dome_sky.instantiate();
		dome_sky->set_material(material);
		environment->set_sky(dome_sky);
	}
	sky_material = dome_sky->get_material();
	if (get_camera_attributes().is_null()) {
		Ref<CameraAttributesPractical> attributes;
		attributes.instantiate();
		set_camera_attributes(attributes);
	}

	bool made = false;
	if (DirectionalLight3D *light = part<DirectionalLight3D>(this, "SunLight", made)) {
		sun_id = light->get_instance_id();
		if (made) {
			light->set_shadow(true);
		}
	}
	if (DirectionalLight3D *light = part<DirectionalLight3D>(this, "MoonLight", made)) {
		moon_id = light->get_instance_id();
		if (made) {
			light->set_shadow(true);
		}
	}
	if (has_node(NodePath("Skydome"))) { // (its name before Sky3D 2.1)
		get_node_or_null(NodePath("Skydome"))->set_name("SkyDome");
	}
	if (SkyDome *dome = part<SkyDome>(this, "SkyDome", made)) {
		sky_id = dome->get_instance_id();
		if (made) {
			dome->set_sun_light_path(NodePath("../SunLight"));
			dome->set_moon_light_path(NodePath("../MoonLight"));
		}
		dome->set_environment(environment);
	}
	if (TimeOfDay *clock = part<TimeOfDay>(this, "TimeOfDay", made)) {
		tod_id = clock->get_instance_id();
		if (made) {
			clock->set_dome_path(NodePath("../SkyDome"));
		}
	}
	SkyDome *dome = get_sky();
	const Callable changed = callable_mp(this, (void(Sky3D::*)(bool)) & Sky3D::start_sky_contrib_tween);
	if (dome != nullptr && !dome->is_connected("day_night_changed", changed)) {
		dome->connect("day_night_changed", changed);
	}
}

// `environment` set from outside goes to the dome as well.
bool Sky3D::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name != StringName("environment")) {
		return false;
	}
	const Ref<Environment> environment = p_value;
	if (SkyDome *dome = get_sky()) {
		dome->set_environment(environment);
	}
	set_environment(environment);
	emit_signal("environment_changed", environment);
	return true;
}

// ---- what is seen ----------------------------------------------------------------------------------------------------------------------------------------------

void Sky3D::set_sky3d_enabled(bool p_value) {
	sky3d_enabled = p_value;
	if (p_value) {
		show_sky();
		resume();
	} else {
		hide_sky();
		pause();
	}
}

void Sky3D::set_sky_enabled(bool p_value) {
	sky_enabled = p_value;
	SkyDome *dome = get_sky();
	if (dome != nullptr && sky_material.is_valid()) {
		sky_material->set_shader_parameter("sky_visible", p_value);
		dome->set_cumulus_visible(clouds_enabled && p_value);
		dome->set_cirrus_visible(clouds_enabled && p_value);
	}
}

void Sky3D::set_clouds_enabled(bool p_value) {
	clouds_enabled = p_value;
	if (SkyDome *dome = get_sky()) {
		dome->set_cumulus_visible(p_value);
		dome->set_cirrus_visible(p_value);
	}
}

void Sky3D::set_lights_enabled(bool p_value) {
	lights_enabled = p_value;
	if (SkyDome *dome = get_sky()) {
		dome->set_sun_light_enabled(p_value);
		dome->set_moon_light_enabled(p_value);
	}
}

void Sky3D::set_fog_enabled(bool p_value) {
	fog_enabled = p_value;
	if (SkyDome *dome = get_sky()) {
		dome->set_fog_visible(p_value);
	}
}

void Sky3D::hide_sky() {
	set_sky_enabled(false);
	set_lights_enabled(false);
	set_fog_enabled(false);
	set_clouds_enabled(false);
}

void Sky3D::show_sky() {
	set_sky_enabled(true);
	set_lights_enabled(true);
	set_fog_enabled(true);
	set_clouds_enabled(true);
}

// ---- time and light --------------------------------------------------------------------------------------------------------------------------------------------

bool Sky3D::is_day() const {
	const SkyDome *dome = get_sky();
	return dome != nullptr && dome->is_day();
}

bool Sky3D::is_night() const {
	const SkyDome *dome = get_sky();
	return dome != nullptr && !dome->is_day();
}

void Sky3D::pause() {
	if (TimeOfDay *clock = get_tod()) {
		clock->pause();
	}
}

void Sky3D::resume() {
	if (TimeOfDay *clock = get_tod()) {
		clock->resume();
	}
}

String Sky3D::get_game_date() const {
	const TimeOfDay *clock = get_tod();
	return clock != nullptr ? clock->get_game_date() : String();
}

String Sky3D::get_game_time() const {
	const TimeOfDay *clock = get_tod();
	return clock != nullptr ? clock->get_game_time() : String();
}

// The sky's part of the ambient light goes to its day or night value over `contribution_tween_time` seconds.
void Sky3D::start_sky_contrib_tween(bool p_daytime) {
	const Ref<Environment> environment = get_environment();
	if (get_sky() == nullptr || environment.is_null() || !is_inside_tree()) {
		return;
	}
	if (contrib_tween.is_valid()) {
		contrib_tween->kill();
	}
	contrib_tween = get_tree()->create_tween();
	contrib_tween->set_parallel(true);
	const double night = night_ambient_boost ? MIN(night_sky_contribution, sky_contribution) : sky_contribution;
	contrib_tween->tween_property(environment.ptr(), NodePath("ambient_light_sky_contribution"), p_daytime ? sky_contribution : night, contribution_tween_time);
}

void Sky3D::set_sky_contribution(double p_value) {
	const Ref<Environment> environment = get_environment();
	if (environment.is_valid()) {
		sky_contribution = p_value;
		environment->set_ambient_light_sky_contribution(p_value);
		start_sky_contrib_tween();
	}
}

void Sky3D::set_night_ambient_boost(bool p_value) {
	night_ambient_boost = p_value;
	start_sky_contrib_tween();
}

void Sky3D::set_night_sky_contribution(double p_value) {
	night_sky_contribution = p_value;
	if (night_ambient_boost) {
		start_sky_contrib_tween();
	}
}

// ---- the properties that belong to a child, the environment or the camera attributes ---------------------------------------------------------------------------

void Sky3D::set_editor_time_enabled(bool p_value) {
	TimeOfDay *target = get_tod();
	if (target != nullptr) {
		target->set_editor_time_enabled(p_value);
	}
}

bool Sky3D::get_editor_time_enabled() const {
	TimeOfDay *target = get_tod();
	return target != nullptr ? target->get_editor_time_enabled() : true;
}

void Sky3D::set_game_time_enabled(bool p_value) {
	TimeOfDay *target = get_tod();
	if (target != nullptr) {
		target->set_game_time_enabled(p_value);
	}
}

bool Sky3D::get_game_time_enabled() const {
	TimeOfDay *target = get_tod();
	return target != nullptr ? target->get_game_time_enabled() : true;
}

void Sky3D::set_current_time(double p_value) {
	TimeOfDay *target = get_tod();
	if (target != nullptr) {
		target->set_current_time(p_value);
	}
}

double Sky3D::get_current_time() const {
	TimeOfDay *target = get_tod();
	return target != nullptr ? (double)target->get_current_time() : 8.0;
}

void Sky3D::set_minutes_per_day(double p_value) {
	TimeOfDay *target = get_tod();
	if (target != nullptr) {
		target->set_minutes_per_day(p_value);
	}
}

double Sky3D::get_minutes_per_day() const {
	TimeOfDay *target = get_tod();
	return target != nullptr ? (double)target->get_minutes_per_day() : 15.0;
}

void Sky3D::set_update_interval(double p_value) {
	TimeOfDay *target = get_tod();
	if (target != nullptr) {
		target->set_update_interval(p_value);
	}
}

double Sky3D::get_update_interval() const {
	TimeOfDay *target = get_tod();
	return target != nullptr ? (double)target->get_update_interval() : 0.016;
}

void Sky3D::set_camera_exposure(double p_value) {
	const Ref<CameraAttributes> target = get_camera_attributes();
	if (target.is_valid()) {
		target->set_exposure_multiplier(p_value);
	}
}

double Sky3D::get_camera_exposure() const {
	const Ref<CameraAttributes> target = get_camera_attributes();
	return target.is_valid() ? (double)target->get_exposure_multiplier() : 1.0;
}

void Sky3D::set_tonemap_exposure(double p_value) {
	const Ref<Environment> target = get_environment();
	if (target.is_valid()) {
		target->set_tonemap_exposure(p_value);
	}
}

double Sky3D::get_tonemap_exposure() const {
	const Ref<Environment> target = get_environment();
	return target.is_valid() ? (double)target->get_tonemap_exposure() : 1.0;
}

void Sky3D::set_skydome_energy(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_exposure(p_value);
	}
}

double Sky3D::get_skydome_energy() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_exposure() : 1.0;
}

void Sky3D::set_cloud_intensity(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_cumulus_intensity(p_value);
	}
}

double Sky3D::get_cloud_intensity() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_cumulus_intensity() : 0.6;
}

void Sky3D::set_sun_energy(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_sun_light_energy(p_value);
	}
}

double Sky3D::get_sun_energy() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_sun_light_energy() : 1.0;
}

void Sky3D::set_sun_shadow_opacity(double p_value) {
	DirectionalLight3D *target = get_sun();
	if (target != nullptr) {
		target->set_param(Light3D::PARAM_SHADOW_OPACITY, p_value);
	}
}

double Sky3D::get_sun_shadow_opacity() const {
	DirectionalLight3D *target = get_sun();
	return target != nullptr ? (double)target->get_param(Light3D::PARAM_SHADOW_OPACITY) : 1.0;
}

void Sky3D::set_ambient_energy(double p_value) {
	const Ref<Environment> target = get_environment();
	if (target.is_valid()) {
		target->set_ambient_light_energy(p_value);
		start_sky_contrib_tween();
	}
}

double Sky3D::get_ambient_energy() const {
	const Ref<Environment> target = get_environment();
	return target.is_valid() ? (double)target->get_ambient_light_energy() : 1.0;
}

void Sky3D::set_moon_energy(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_moon_light_energy(p_value);
	}
}

double Sky3D::get_moon_energy() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_moon_light_energy() : 0.3;
}

void Sky3D::set_moon_shadow_opacity(double p_value) {
	DirectionalLight3D *target = get_moon();
	if (target != nullptr) {
		target->set_param(Light3D::PARAM_SHADOW_OPACITY, p_value);
	}
}

double Sky3D::get_moon_shadow_opacity() const {
	DirectionalLight3D *target = get_moon();
	return target != nullptr ? (double)target->get_param(Light3D::PARAM_SHADOW_OPACITY) : 1.0;
}

void Sky3D::set_auto_exposure(bool p_value) {
	const Ref<CameraAttributes> target = get_camera_attributes();
	if (target.is_valid()) {
		target->set_auto_exposure_enabled(p_value);
	}
}

bool Sky3D::get_auto_exposure() const {
	const Ref<CameraAttributes> target = get_camera_attributes();
	return target.is_valid() ? target->is_auto_exposure_enabled() : false;
}

void Sky3D::set_auto_exposure_scale(double p_value) {
	const Ref<CameraAttributes> target = get_camera_attributes();
	if (target.is_valid()) {
		target->set_auto_exposure_scale(p_value);
	}
}

double Sky3D::get_auto_exposure_scale() const {
	const Ref<CameraAttributes> target = get_camera_attributes();
	return target.is_valid() ? (double)target->get_auto_exposure_scale() : 0.4;
}

void Sky3D::set_auto_exposure_min(double p_value) {
	const Ref<CameraAttributesPractical> target = camera();
	if (target.is_valid()) {
		target->set_auto_exposure_min_sensitivity(p_value);
		if (p_value > get_auto_exposure_max()) {
			set_auto_exposure_max(p_value);
		}
	}
}

double Sky3D::get_auto_exposure_min() const {
	const Ref<CameraAttributesPractical> target = camera();
	return target.is_valid() ? (double)target->get_auto_exposure_min_sensitivity() : 0.0;
}

void Sky3D::set_auto_exposure_max(double p_value) {
	const Ref<CameraAttributesPractical> target = camera();
	if (target.is_valid()) {
		target->set_auto_exposure_max_sensitivity(p_value);
		if (p_value < get_auto_exposure_min()) {
			set_auto_exposure_min(p_value);
		}
	}
}

double Sky3D::get_auto_exposure_max() const {
	const Ref<CameraAttributesPractical> target = camera();
	return target.is_valid() ? (double)target->get_auto_exposure_max_sensitivity() : 800.0;
}

void Sky3D::set_auto_exposure_speed(double p_value) {
	const Ref<CameraAttributes> target = get_camera_attributes();
	if (target.is_valid()) {
		target->set_auto_exposure_speed(p_value);
	}
}

double Sky3D::get_auto_exposure_speed() const {
	const Ref<CameraAttributes> target = get_camera_attributes();
	return target.is_valid() ? (double)target->get_auto_exposure_speed() : 0.5;
}

void Sky3D::set_wind_speed(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_wind_speed(p_value);
	}
}

double Sky3D::get_wind_speed() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_wind_speed() : 1.0;
}

void Sky3D::set_wind_direction(double p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_wind_direction(p_value);
	}
}

double Sky3D::get_wind_direction() const {
	SkyDome *target = get_sky();
	return target != nullptr ? (double)target->get_wind_direction() : 0.0;
}

void Sky3D::set_show_azimuthal_grid(bool p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_show_azimuthal_grid(p_value);
	}
}

bool Sky3D::get_show_azimuthal_grid() const {
	SkyDome *target = get_sky();
	return target != nullptr ? target->get_show_azimuthal_grid() : false;
}

void Sky3D::set_show_equatorial_grid(bool p_value) {
	SkyDome *target = get_sky();
	if (target != nullptr) {
		target->set_show_equatorial_grid(p_value);
	}
}

bool Sky3D::get_show_equatorial_grid() const {
	SkyDome *target = get_sky();
	return target != nullptr ? target->get_show_equatorial_grid() : false;
}


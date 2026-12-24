// Sky3D, an atmospheric day and night cycle, in C++. Ported from the GDScript of the Sky3D 2.1 add-on; its shaders, textures and license are in addons/sky_3d.
// Copyright (c) 2023-2025 Cory Petkovsek and Contributors
// Copyright (c) 2021 J. Cuellar

// The properties of SkyDome: each setter keeps the value and hands it to the sky and fog shaders once they exist.

#include "sky3d_native.h"
#include "sky3d_scatter.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;
using namespace sky3d_scatter;

#define SKY_DOME_GET(m_type, m_name)      \
	m_type SkyDome::get_##m_name() const { \
		return m_name;                     \
	}

#define SKY_DOME_BIND(m_name, ...)                                                      \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &SkyDome::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &SkyDome::get_##m_name);          \
	ADD_PROPERTY(PropertyInfo(__VA_ARGS__), "set_" #m_name, "get_" #m_name)

void SkyDome::_bind_methods() {
	ADD_SIGNAL(MethodInfo("day_night_changed", PropertyInfo(Variant::BOOL, "value")));
	ClassDB::bind_method(D_METHOD("process_tick", "delta"), &SkyDome::process_tick);
	ClassDB::bind_method(D_METHOD("update_moon_coords"), &SkyDome::update_moon_coords);
	ClassDB::bind_method(D_METHOD("is_day"), &SkyDome::is_day);
	ClassDB::bind_method(D_METHOD("get_is_scene_built"), &SkyDome::get_is_scene_built);
	ClassDB::bind_method(D_METHOD("get_fog_mesh"), &SkyDome::get_fog_mesh);
	ClassDB::bind_method(D_METHOD("get_sky_material"), &SkyDome::get_sky_material);
	ClassDB::bind_method(D_METHOD("get_fog_material"), &SkyDome::get_fog_material);
	ClassDB::bind_method(D_METHOD("set_environment", "value"), &SkyDome::set_environment);
	ClassDB::bind_method(D_METHOD("get_environment"), &SkyDome::get_environment);
	ClassDB::bind_method(D_METHOD("set_sun_light_enabled", "value"), &SkyDome::set_sun_light_enabled);
	ClassDB::bind_method(D_METHOD("get_sun_light_enabled"), &SkyDome::get_sun_light_enabled);
	ClassDB::bind_method(D_METHOD("set_moon_light_enabled", "value"), &SkyDome::set_moon_light_enabled);
	ClassDB::bind_method(D_METHOD("get_moon_light_enabled"), &SkyDome::get_moon_light_enabled);
	ClassDB::bind_method(D_METHOD("set_celestial_north_pole", "value"), &SkyDome::set_celestial_north_pole);
	ClassDB::bind_method(D_METHOD("get_celestial_north_pole"), &SkyDome::get_celestial_north_pole);
	const int64_t hidden = PROPERTY_USAGE_NONE; // (neither saved nor shown)
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_scene_built", PROPERTY_HINT_NONE, "", hidden), "", "get_is_scene_built");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fog_mesh", PROPERTY_HINT_NONE, "", hidden), "", "get_fog_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sky_material", PROPERTY_HINT_NONE, "", hidden), "", "get_sky_material");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "fog_material", PROPERTY_HINT_NONE, "", hidden), "", "get_fog_material");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "environment", PROPERTY_HINT_NONE, "", hidden), "set_environment", "get_environment");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sun_light_enabled", PROPERTY_HINT_NONE, "", hidden), "set_sun_light_enabled", "get_sun_light_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "moon_light_enabled", PROPERTY_HINT_NONE, "", hidden), "set_moon_light_enabled", "get_moon_light_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "celestial_north_pole", PROPERTY_HINT_NONE, "", hidden), "set_celestial_north_pole", "get_celestial_north_pole");

	// The order matters: build_scene() sets them again in it.
	ADD_GROUP("Sky", "");
	SKY_DOME_BIND(tonemap_level, Variant::FLOAT, "tonemap_level", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(exposure, Variant::FLOAT, "exposure");
	SKY_DOME_BIND(ground_color, Variant::COLOR, "ground_color");
	SKY_DOME_BIND(horizon_offset, Variant::FLOAT, "horizon_offset");
	ADD_GROUP("Sun", "");
	SKY_DOME_BIND(sun_disk_size, Variant::FLOAT, "sun_disk_size", PROPERTY_HINT_RANGE, "0.0,0.5,0.001");
	SKY_DOME_BIND(sun_azimuth, Variant::FLOAT, "sun_azimuth", PROPERTY_HINT_RANGE, "-180.0,180.0,0.00001,radians_as_degrees");
	SKY_DOME_BIND(sun_altitude, Variant::FLOAT, "sun_altitude", PROPERTY_HINT_RANGE, "-180.0,180.0,0.00001,radians_as_degrees");
	SKY_DOME_BIND(sun_disk_color, Variant::COLOR, "sun_disk_color");
	SKY_DOME_BIND(sun_disk_intensity, Variant::FLOAT, "sun_disk_intensity", PROPERTY_HINT_RANGE, "0.0,100.0,0.001");
	SKY_DOME_BIND(sun_light_color, Variant::COLOR, "sun_light_color");
	SKY_DOME_BIND(sun_horizon_light_color, Variant::COLOR, "sun_horizon_light_color");
	SKY_DOME_BIND(sun_light_energy, Variant::FLOAT, "sun_light_energy");
	SKY_DOME_BIND(sun_light_path, Variant::NODE_PATH, "sun_light_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D");
	ADD_GROUP("Moon", "");
	SKY_DOME_BIND(moon_azimuth, Variant::FLOAT, "moon_azimuth", PROPERTY_HINT_RANGE, "-180.0,180.0,0.00001,radians_as_degrees");
	SKY_DOME_BIND(moon_altitude, Variant::FLOAT, "moon_altitude", PROPERTY_HINT_RANGE, "-180.0,180.0,0.00001,radians_as_degrees");
	SKY_DOME_BIND(moon_color, Variant::COLOR, "moon_color");
	SKY_DOME_BIND(moon_size, Variant::FLOAT, "moon_size", PROPERTY_HINT_RANGE, "0.0,0.999,0.001");
	SKY_DOME_BIND(moon_texture, Variant::OBJECT, "moon_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D");
	SKY_DOME_BIND(moon_texture_alignment, Variant::VECTOR3, "moon_texture_alignment", PROPERTY_HINT_RANGE, "-180,180,0.1,radians_as_degrees");
	SKY_DOME_BIND(flip_moon_texture_u, Variant::BOOL, "flip_moon_texture_u");
	SKY_DOME_BIND(flip_moon_texture_v, Variant::BOOL, "flip_moon_texture_v");
	SKY_DOME_BIND(moon_light_color, Variant::COLOR, "moon_light_color");
	SKY_DOME_BIND(moon_light_energy, Variant::FLOAT, "moon_light_energy");
	SKY_DOME_BIND(moon_light_path, Variant::NODE_PATH, "moon_light_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D");
	ADD_GROUP("Atmosphere", "");
	SKY_DOME_BIND(atm_wavelengths, Variant::VECTOR3, "atm_wavelengths");
	SKY_DOME_BIND(atm_darkness, Variant::FLOAT, "atm_darkness", PROPERTY_HINT_RANGE, "0.0,1.0,0.01");
	SKY_DOME_BIND(atm_sun_intensity, Variant::FLOAT, "atm_sun_intensity");
	SKY_DOME_BIND(atm_day_tint, Variant::COLOR, "atm_day_tint");
	SKY_DOME_BIND(atm_horizon_light_tint, Variant::COLOR, "atm_horizon_light_tint");
	SKY_DOME_BIND(atm_enable_moon_scatter_mode, Variant::BOOL, "atm_enable_moon_scatter_mode");
	SKY_DOME_BIND(atm_night_tint, Variant::COLOR, "atm_night_tint");
	SKY_DOME_BIND(atm_thickness, Variant::FLOAT, "atm_thickness", PROPERTY_HINT_RANGE, "0.0,100.0,0.01");
	SKY_DOME_BIND(atm_mie, Variant::FLOAT, "atm_mie");
	SKY_DOME_BIND(atm_turbidity, Variant::FLOAT, "atm_turbidity");
	SKY_DOME_BIND(atm_sun_mie_tint, Variant::COLOR, "atm_sun_mie_tint");
	SKY_DOME_BIND(atm_sun_mie_intensity, Variant::FLOAT, "atm_sun_mie_intensity");
	SKY_DOME_BIND(atm_sun_mie_anisotropy, Variant::FLOAT, "atm_sun_mie_anisotropy", PROPERTY_HINT_RANGE, "0.0,0.9999999,0.0000001");
	SKY_DOME_BIND(atm_moon_mie_tint, Variant::COLOR, "atm_moon_mie_tint");
	SKY_DOME_BIND(atm_moon_mie_intensity, Variant::FLOAT, "atm_moon_mie_intensity");
	SKY_DOME_BIND(atm_moon_mie_anisotropy, Variant::FLOAT, "atm_moon_mie_anisotropy", PROPERTY_HINT_RANGE, "0.0,0.9999999,0.0000001");
	SKY_DOME_BIND(atm_level_params, Variant::VECTOR3, "atm_level_params");
	ADD_GROUP("Fog", "");
	SKY_DOME_BIND(fog_visible, Variant::BOOL, "fog_visible");
	SKY_DOME_BIND(fog_density, Variant::FLOAT, "fog_density", PROPERTY_HINT_EXP_EASING, "");
	SKY_DOME_BIND(fog_start, Variant::FLOAT, "fog_start", PROPERTY_HINT_RANGE, "0.0,5000.0,0.001");
	SKY_DOME_BIND(fog_end, Variant::FLOAT, "fog_end", PROPERTY_HINT_RANGE, "0.0,5000.0,0.001");
	SKY_DOME_BIND(fog_sea_level, Variant::FLOAT, "fog_sea_level", PROPERTY_HINT_RANGE, "-2048.0,2048.0,0.001");
	SKY_DOME_BIND(fog_falloff, Variant::FLOAT, "fog_falloff", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater");
	SKY_DOME_BIND(fog_rayleigh_depth, Variant::FLOAT, "fog_rayleigh_depth", PROPERTY_HINT_EXP_EASING, "");
	SKY_DOME_BIND(fog_mie_depth, Variant::FLOAT, "fog_mie_depth", PROPERTY_HINT_EXP_EASING, "");
	SKY_DOME_BIND(fog_atm_level_params_offset, Variant::VECTOR3, "fog_atm_level_params_offset");
	SKY_DOME_BIND(fog_layers, Variant::INT, "fog_layers", PROPERTY_HINT_LAYERS_3D_RENDER, "");
	SKY_DOME_BIND(fog_render_priority, Variant::INT, "fog_render_priority");
	ADD_GROUP("Clouds", "");
	SKY_DOME_BIND(clouds_night_color, Variant::COLOR, "clouds_night_color");
	ADD_SUBGROUP("Wind", "");
	SKY_DOME_BIND(wind_speed, Variant::FLOAT, "wind_speed", PROPERTY_HINT_RANGE, "0,120,0.1,or_greater,or_less,suffix:m/s");
	SKY_DOME_BIND(wind_direction, Variant::FLOAT, "wind_direction", PROPERTY_HINT_RANGE, "-180,180,0.1,radians_as_degrees");
	SKY_DOME_BIND(cirrus_speed_reduction, Variant::FLOAT, "cirrus_speed_reduction", PROPERTY_HINT_RANGE, "0.0,1.0,0.01,or_greater,or_less");
	SKY_DOME_BIND(process_method, Variant::INT, "process_method", PROPERTY_HINT_ENUM, "Physics Process,Process,Manual");
	ADD_SUBGROUP("Cirrus", "");
	SKY_DOME_BIND(cirrus_visible, Variant::BOOL, "cirrus_visible");
	SKY_DOME_BIND(cirrus_intensity, Variant::FLOAT, "cirrus_intensity", PROPERTY_HINT_RANGE, "0.0,16.0,0.005");
	SKY_DOME_BIND(cirrus_thickness, Variant::FLOAT, "cirrus_thickness");
	SKY_DOME_BIND(cirrus_coverage, Variant::FLOAT, "cirrus_coverage", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(cirrus_absorption, Variant::FLOAT, "cirrus_absorption");
	SKY_DOME_BIND(cirrus_sky_tint_fade, Variant::FLOAT, "cirrus_sky_tint_fade", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(cirrus_texture, Variant::OBJECT, "cirrus_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D");
	SKY_DOME_BIND(cirrus_uv, Variant::VECTOR2, "cirrus_uv");
	SKY_DOME_BIND(cirrus_size, Variant::FLOAT, "cirrus_size");
	ADD_SUBGROUP("Cumulus", "");
	SKY_DOME_BIND(cumulus_visible, Variant::BOOL, "cumulus_visible");
	SKY_DOME_BIND(cumulus_intensity, Variant::FLOAT, "cumulus_intensity", PROPERTY_HINT_RANGE, "0,16,0.005");
	SKY_DOME_BIND(cumulus_thickness, Variant::FLOAT, "cumulus_thickness");
	SKY_DOME_BIND(cumulus_coverage, Variant::FLOAT, "cumulus_coverage", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(cumulus_absorption, Variant::FLOAT, "cumulus_absorption");
	SKY_DOME_BIND(cumulus_noise_freq, Variant::FLOAT, "cumulus_noise_freq", PROPERTY_HINT_RANGE, "0.0,3.0,0.001");
	SKY_DOME_BIND(cumulus_mie_intensity, Variant::FLOAT, "cumulus_mie_intensity");
	SKY_DOME_BIND(cumulus_mie_anisotropy, Variant::FLOAT, "cumulus_mie_anisotropy", PROPERTY_HINT_RANGE, "0.0,0.9999999,0.0000001");
	SKY_DOME_BIND(cumulus_texture, Variant::OBJECT, "cumulus_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D");
	SKY_DOME_BIND(cumulus_size, Variant::FLOAT, "cumulus_size");
	ADD_GROUP("Stars", "");
	SKY_DOME_BIND(starmap_alignment, Variant::VECTOR3, "starmap_alignment");
	SKY_DOME_BIND(star_rotation_offset, Variant::FLOAT, "star_rotation_offset");
	SKY_DOME_BIND(starmap_flip_u, Variant::BOOL, "starmap_flip_u");
	SKY_DOME_BIND(starmap_flip_v, Variant::BOOL, "starmap_flip_v");
	SKY_DOME_BIND(starmap_color, Variant::COLOR, "starmap_color");
	SKY_DOME_BIND(starmap_texture, Variant::OBJECT, "starmap_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D");
	SKY_DOME_BIND(star_field_color, Variant::COLOR, "star_field_color");
	SKY_DOME_BIND(star_field_texture, Variant::OBJECT, "star_field_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D");
	SKY_DOME_BIND(star_scintillation, Variant::FLOAT, "star_scintillation", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(star_scintillation_speed, Variant::FLOAT, "star_scintillation_speed");
	ADD_GROUP("Overlays", "");
	SKY_DOME_BIND(show_azimuthal_grid, Variant::BOOL, "show_azimuthal_grid");
	SKY_DOME_BIND(azimuthal_grid_color, Variant::COLOR, "azimuthal_grid_color");
	SKY_DOME_BIND(azimuthal_grid_rotation_offset, Variant::FLOAT, "azimuthal_grid_rotation_offset", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(show_equatorial_grid, Variant::BOOL, "show_equatorial_grid");
	SKY_DOME_BIND(equatorial_grid_color, Variant::COLOR, "equatorial_grid_color");
	SKY_DOME_BIND(equatorial_grid_rotation_offset, Variant::FLOAT, "equatorial_grid_rotation_offset", PROPERTY_HINT_RANGE, "0.0,1.0,0.001");
	SKY_DOME_BIND(show_alignment_lasers, Variant::BOOL, "show_alignment_lasers");
}

SKY_DOME_GET(double, tonemap_level)
SKY_DOME_GET(double, exposure)
SKY_DOME_GET(Color, ground_color)
SKY_DOME_GET(double, horizon_offset)
SKY_DOME_GET(double, sun_disk_size)
SKY_DOME_GET(double, sun_azimuth)
SKY_DOME_GET(double, sun_altitude)
SKY_DOME_GET(Color, sun_disk_color)
SKY_DOME_GET(double, sun_disk_intensity)
SKY_DOME_GET(Color, sun_light_color)
SKY_DOME_GET(Color, sun_horizon_light_color)
SKY_DOME_GET(double, sun_light_energy)
SKY_DOME_GET(NodePath, sun_light_path)
SKY_DOME_GET(double, moon_azimuth)
SKY_DOME_GET(double, moon_altitude)
SKY_DOME_GET(Color, moon_color)
SKY_DOME_GET(double, moon_size)
SKY_DOME_GET(Ref<Texture2D>, moon_texture)
SKY_DOME_GET(Vector3, moon_texture_alignment)
SKY_DOME_GET(bool, flip_moon_texture_u)
SKY_DOME_GET(bool, flip_moon_texture_v)
SKY_DOME_GET(Color, moon_light_color)
SKY_DOME_GET(double, moon_light_energy)
SKY_DOME_GET(NodePath, moon_light_path)
SKY_DOME_GET(Vector3, atm_wavelengths)
SKY_DOME_GET(double, atm_darkness)
SKY_DOME_GET(double, atm_sun_intensity)
SKY_DOME_GET(Color, atm_day_tint)
SKY_DOME_GET(Color, atm_horizon_light_tint)
SKY_DOME_GET(bool, atm_enable_moon_scatter_mode)
SKY_DOME_GET(Color, atm_night_tint)
SKY_DOME_GET(double, atm_thickness)
SKY_DOME_GET(double, atm_mie)
SKY_DOME_GET(double, atm_turbidity)
SKY_DOME_GET(Color, atm_sun_mie_tint)
SKY_DOME_GET(double, atm_sun_mie_intensity)
SKY_DOME_GET(double, atm_sun_mie_anisotropy)
SKY_DOME_GET(Color, atm_moon_mie_tint)
SKY_DOME_GET(double, atm_moon_mie_intensity)
SKY_DOME_GET(double, atm_moon_mie_anisotropy)
SKY_DOME_GET(Vector3, atm_level_params)
SKY_DOME_GET(bool, fog_visible)
SKY_DOME_GET(double, fog_density)
SKY_DOME_GET(double, fog_start)
SKY_DOME_GET(double, fog_end)
SKY_DOME_GET(double, fog_sea_level)
SKY_DOME_GET(double, fog_falloff)
SKY_DOME_GET(double, fog_rayleigh_depth)
SKY_DOME_GET(double, fog_mie_depth)
SKY_DOME_GET(Vector3, fog_atm_level_params_offset)
SKY_DOME_GET(int64_t, fog_layers)
SKY_DOME_GET(int64_t, fog_render_priority)
SKY_DOME_GET(Color, clouds_night_color)
SKY_DOME_GET(double, cirrus_speed_reduction)
SKY_DOME_GET(int64_t, process_method)
SKY_DOME_GET(bool, cirrus_visible)
SKY_DOME_GET(double, cirrus_intensity)
SKY_DOME_GET(double, cirrus_thickness)
SKY_DOME_GET(double, cirrus_coverage)
SKY_DOME_GET(double, cirrus_absorption)
SKY_DOME_GET(double, cirrus_sky_tint_fade)
SKY_DOME_GET(Ref<Texture2D>, cirrus_texture)
SKY_DOME_GET(Vector2, cirrus_uv)
SKY_DOME_GET(double, cirrus_size)
SKY_DOME_GET(bool, cumulus_visible)
SKY_DOME_GET(double, cumulus_intensity)
SKY_DOME_GET(double, cumulus_thickness)
SKY_DOME_GET(double, cumulus_coverage)
SKY_DOME_GET(double, cumulus_absorption)
SKY_DOME_GET(double, cumulus_noise_freq)
SKY_DOME_GET(double, cumulus_mie_intensity)
SKY_DOME_GET(double, cumulus_mie_anisotropy)
SKY_DOME_GET(Ref<Texture2D>, cumulus_texture)
SKY_DOME_GET(double, cumulus_size)
SKY_DOME_GET(Vector3, starmap_alignment)
SKY_DOME_GET(double, star_rotation_offset)
SKY_DOME_GET(bool, starmap_flip_u)
SKY_DOME_GET(bool, starmap_flip_v)
SKY_DOME_GET(Color, starmap_color)
SKY_DOME_GET(Ref<Texture2D>, starmap_texture)
SKY_DOME_GET(Color, star_field_color)
SKY_DOME_GET(Ref<Texture2D>, star_field_texture)
SKY_DOME_GET(double, star_scintillation)
SKY_DOME_GET(double, star_scintillation_speed)
SKY_DOME_GET(bool, show_azimuthal_grid)
SKY_DOME_GET(Color, azimuthal_grid_color)
SKY_DOME_GET(double, azimuthal_grid_rotation_offset)
SKY_DOME_GET(bool, show_equatorial_grid)
SKY_DOME_GET(Color, equatorial_grid_color)
SKY_DOME_GET(double, equatorial_grid_rotation_offset)
SKY_DOME_GET(bool, show_alignment_lasers)

void SkyDome::set_tonemap_level(double p_value) {
	tonemap_level = p_value;
	update_color_correction();
}

void SkyDome::set_exposure(double p_value) {
	exposure = p_value;
	update_color_correction();
}

void SkyDome::set_ground_color(const Color &p_value) {
	ground_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("ground_color", ground_color);
	}
}

void SkyDome::set_horizon_offset(double p_value) {
	horizon_offset = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("horizon_offset", horizon_offset);
	}
}

void SkyDome::set_sun_disk_size(double p_value) {
	sun_disk_size = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("sun_disk_size", sun_disk_size);
	}
}

void SkyDome::set_sun_azimuth(double p_value) {
	sun_azimuth = p_value;
	update_sun_coords();
}

void SkyDome::set_sun_altitude(double p_value) {
	sun_altitude = p_value;
	update_sun_coords();
}

void SkyDome::set_sun_disk_color(const Color &p_value) {
	sun_disk_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("sun_disk_color", sun_disk_color);
	}
}

void SkyDome::set_sun_disk_intensity(double p_value) {
	sun_disk_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("sun_disk_intensity", sun_disk_intensity);
	}
}

void SkyDome::set_sun_light_color(const Color &p_value) {
	sun_light_color = p_value;
	update_sun_light_color();
}

void SkyDome::set_sun_horizon_light_color(const Color &p_value) {
	sun_horizon_light_color = p_value;
	update_sun_light_color();
}

void SkyDome::set_sun_light_energy(double p_value) {
	sun_light_energy = p_value;
	update_sun_light_energy();
}

void SkyDome::set_moon_azimuth(double p_value) {
	moon_azimuth = p_value;
	update_moon_coords();
}

void SkyDome::set_moon_altitude(double p_value) {
	moon_altitude = p_value;
	update_moon_coords();
}

void SkyDome::set_moon_color(const Color &p_value) {
	moon_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("moon_color", moon_color);
	}
}

void SkyDome::set_moon_size(double p_value) {
	moon_size = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("moon_size", moon_size);
	}
}

void SkyDome::set_moon_texture(const Ref<Texture2D> &p_value) {
	moon_texture = p_value;
	update_moon_texture();
}

void SkyDome::set_moon_texture_alignment(const Vector3 &p_value) {
	moon_texture_alignment = p_value;
	update_moon_texture();
}

void SkyDome::set_flip_moon_texture_u(bool p_value) {
	flip_moon_texture_u = p_value;
	update_moon_texture();
}

void SkyDome::set_flip_moon_texture_v(bool p_value) {
	flip_moon_texture_v = p_value;
	update_moon_texture();
}

void SkyDome::set_moon_light_color(const Color &p_value) {
	moon_light_color = p_value;
	update_moon_light_color();
}

void SkyDome::set_moon_light_energy(double p_value) {
	moon_light_energy = p_value;
	update_moon_light_energy();
}

void SkyDome::set_atm_wavelengths(const Vector3 &p_value) {
	atm_wavelengths = p_value;
	if (scene_built) {
		const Vector3 wll = compute_wavelenghts_lambda(atm_wavelengths);
		const Vector3 wls = compute_wavelenghts(wll);
		const Vector3 betaRay = compute_beta_ray(wls);
		sky_material->set_shader_parameter("atm_beta_ray", betaRay);
		fog_material->set_shader_parameter("atm_beta_ray", betaRay);
	}
}

void SkyDome::set_atm_darkness(double p_value) {
	atm_darkness = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_darkness", atm_darkness);
		fog_material->set_shader_parameter("atm_darkness", atm_darkness);
	}
}

void SkyDome::set_atm_sun_intensity(double p_value) {
	atm_sun_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_sun_intensity", atm_sun_intensity);
		fog_material->set_shader_parameter("atm_sun_intensity", atm_sun_intensity);
	}
}

void SkyDome::set_atm_day_tint(const Color &p_value) {
	atm_day_tint = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_day_tint", atm_day_tint);
		fog_material->set_shader_parameter("atm_day_tint", atm_day_tint);
	}
}

void SkyDome::set_atm_horizon_light_tint(const Color &p_value) {
	atm_horizon_light_tint = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_horizon_light_tint", atm_horizon_light_tint);
		fog_material->set_shader_parameter("atm_horizon_light_tint", atm_horizon_light_tint);
	}
}

void SkyDome::set_atm_enable_moon_scatter_mode(bool p_value) {
	atm_enable_moon_scatter_mode = p_value;
	update_night_intensity();
}

void SkyDome::set_atm_night_tint(const Color &p_value) {
	atm_night_tint = p_value;
	update_night_intensity();
}

void SkyDome::set_atm_thickness(double p_value) {
	atm_thickness = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_thickness", atm_thickness);
		fog_material->set_shader_parameter("atm_thickness", atm_thickness);
	}
}

void SkyDome::set_atm_mie(double p_value) {
	atm_mie = p_value;
	update_beta_mie();
}

void SkyDome::set_atm_turbidity(double p_value) {
	atm_turbidity = p_value;
	update_beta_mie();
}

void SkyDome::set_atm_sun_mie_tint(const Color &p_value) {
	atm_sun_mie_tint = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_sun_mie_tint", atm_sun_mie_tint);
		fog_material->set_shader_parameter("atm_sun_mie_tint", atm_sun_mie_tint);
	}
}

void SkyDome::set_atm_sun_mie_intensity(double p_value) {
	atm_sun_mie_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_sun_mie_intensity", atm_sun_mie_intensity);
		fog_material->set_shader_parameter("atm_sun_mie_intensity", atm_sun_mie_intensity);
	}
}

void SkyDome::set_atm_sun_mie_anisotropy(double p_value) {
	atm_sun_mie_anisotropy = p_value;
	if (scene_built) {
		const Vector3 partial = get_partial_mie_phase(atm_sun_mie_anisotropy);
		sky_material->set_shader_parameter("atm_sun_partial_mie_phase", partial);
		fog_material->set_shader_parameter("atm_sun_partial_mie_phase", partial);
	}
}

void SkyDome::set_atm_moon_mie_tint(const Color &p_value) {
	atm_moon_mie_tint = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_moon_mie_tint", atm_moon_mie_tint);
		fog_material->set_shader_parameter("atm_moon_mie_tint", atm_moon_mie_tint);
	}
}

void SkyDome::set_atm_moon_mie_intensity(double p_value) {
	atm_moon_mie_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_moon_mie_intensity", atm_moon_mie_intensity * atm_moon_phases_mult());
		fog_material->set_shader_parameter("atm_moon_mie_intensity", atm_moon_mie_intensity * atm_moon_phases_mult());
	}
}

void SkyDome::set_atm_moon_mie_anisotropy(double p_value) {
	atm_moon_mie_anisotropy = p_value;
	if (scene_built) {
		const Vector3 partial = get_partial_mie_phase(atm_moon_mie_anisotropy);
		sky_material->set_shader_parameter("atm_moon_partial_mie_phase", partial);
		fog_material->set_shader_parameter("atm_moon_partial_mie_phase", partial);
	}
}

void SkyDome::set_atm_level_params(const Vector3 &p_value) {
	atm_level_params = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("atm_level_params", atm_level_params);
		fog_material->set_shader_parameter("atm_level_params", atm_level_params + fog_atm_level_params_offset);
	}
}

void SkyDome::set_fog_visible(bool p_value) {
	fog_visible = p_value;
	if (scene_built) {
		fog_mesh->set_visible(fog_visible);
	}
}

void SkyDome::set_fog_density(double p_value) {
	fog_density = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_density", fog_density);
	}
}

void SkyDome::set_fog_start(double p_value) {
	fog_start = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_start", fog_start);
	}
}

void SkyDome::set_fog_end(double p_value) {
	fog_end = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_end", fog_end);
	}
}

void SkyDome::set_fog_sea_level(double p_value) {
	fog_sea_level = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("sea_level", fog_sea_level);
	}
}

void SkyDome::set_fog_falloff(double p_value) {
	fog_falloff = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_falloff", fog_falloff);
	}
}

void SkyDome::set_fog_rayleigh_depth(double p_value) {
	fog_rayleigh_depth = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_rayleigh_depth", fog_rayleigh_depth);
	}
}

void SkyDome::set_fog_mie_depth(double p_value) {
	fog_mie_depth = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("fog_mie_depth", fog_mie_depth);
	}
}

void SkyDome::set_fog_atm_level_params_offset(const Vector3 &p_value) {
	fog_atm_level_params_offset = p_value;
	if (scene_built) {
		fog_material->set_shader_parameter("atm_level_params", atm_level_params + fog_atm_level_params_offset);
	}
}

void SkyDome::set_fog_layers(int64_t p_value) {
	fog_layers = p_value;
	if (scene_built) {
		fog_mesh->set_layer_mask(fog_layers);
	}
}

void SkyDome::set_fog_render_priority(int64_t p_value) {
	fog_render_priority = p_value;
	if (scene_built) {
		fog_material->set_render_priority(fog_render_priority);
	}
}

void SkyDome::set_clouds_night_color(const Color &p_value) {
	clouds_night_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("clouds_night_color", clouds_night_color);
		sky_material->set_shader_parameter("clouds_night_color", clouds_night_color);
	}
}

void SkyDome::set_process_method(int64_t p_value) {
	process_method = p_value;
	check_cloud_processing();
}

void SkyDome::set_cirrus_visible(bool p_value) {
	cirrus_visible = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_visible", p_value);
		check_cloud_processing();
	}
}

void SkyDome::set_cirrus_intensity(double p_value) {
	cirrus_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_intensity", cirrus_intensity);
	}
}

void SkyDome::set_cirrus_thickness(double p_value) {
	cirrus_thickness = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_thickness", cirrus_thickness);
	}
}

void SkyDome::set_cirrus_coverage(double p_value) {
	cirrus_coverage = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_coverage", cirrus_coverage);
	}
}

void SkyDome::set_cirrus_absorption(double p_value) {
	cirrus_absorption = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_absorption", cirrus_absorption);
	}
}

void SkyDome::set_cirrus_sky_tint_fade(double p_value) {
	cirrus_sky_tint_fade = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_sky_tint_fade", cirrus_sky_tint_fade);
	}
}

void SkyDome::set_cirrus_texture(const Ref<Texture2D> &p_value) {
	cirrus_texture = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_texture", cirrus_texture);
	}
}

void SkyDome::set_cirrus_uv(const Vector2 &p_value) {
	cirrus_uv = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_uv", cirrus_uv);
	}
}

void SkyDome::set_cirrus_size(double p_value) {
	cirrus_size = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cirrus_size", cirrus_size);
	}
}

void SkyDome::set_cumulus_visible(bool p_value) {
	cumulus_visible = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_visible", p_value);
		check_cloud_processing();
	}
}

void SkyDome::set_cumulus_intensity(double p_value) {
	cumulus_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_intensity", cumulus_intensity);
	}
}

void SkyDome::set_cumulus_thickness(double p_value) {
	cumulus_thickness = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_thickness", cumulus_thickness);
	}
}

void SkyDome::set_cumulus_coverage(double p_value) {
	cumulus_coverage = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_coverage", cumulus_coverage);
	}
}

void SkyDome::set_cumulus_absorption(double p_value) {
	cumulus_absorption = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_absorption", cumulus_absorption);
	}
}

void SkyDome::set_cumulus_noise_freq(double p_value) {
	cumulus_noise_freq = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_noise_freq", cumulus_noise_freq);
	}
}

void SkyDome::set_cumulus_mie_intensity(double p_value) {
	cumulus_mie_intensity = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_mie_intensity", cumulus_mie_intensity);
	}
}

void SkyDome::set_cumulus_mie_anisotropy(double p_value) {
	cumulus_mie_anisotropy = p_value;
	if (scene_built) {
		const Vector3 partial = get_partial_mie_phase(cumulus_mie_anisotropy);
		sky_material->set_shader_parameter("cumulus_partial_mie_phase", partial);
	}
}

void SkyDome::set_cumulus_texture(const Ref<Texture2D> &p_value) {
	cumulus_texture = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_texture", cumulus_texture);
	}
}

void SkyDome::set_cumulus_size(double p_value) {
	cumulus_size = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("cumulus_size", cumulus_size);
	}
}

void SkyDome::set_starmap_alignment(const Vector3 &p_value) {
	starmap_alignment = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("starmap_alignment", p_value);
	}
}

void SkyDome::set_star_rotation_offset(double p_value) {
	star_rotation_offset = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("star_rotation_offset", p_value);
	}
}

void SkyDome::set_starmap_flip_u(bool p_value) {
	starmap_flip_u = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("starmap_flip_u", p_value);
	}
}

void SkyDome::set_starmap_flip_v(bool p_value) {
	starmap_flip_v = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("starmap_flip_v", p_value);
	}
}

void SkyDome::set_starmap_color(const Color &p_value) {
	starmap_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("starmap_color", starmap_color);
	}
}

void SkyDome::set_starmap_texture(const Ref<Texture2D> &p_value) {
	starmap_texture = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("starmap_texture", starmap_texture);
	}
}

void SkyDome::set_star_field_color(const Color &p_value) {
	star_field_color = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("star_field_color", star_field_color);
	}
}

void SkyDome::set_star_field_texture(const Ref<Texture2D> &p_value) {
	star_field_texture = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("star_field_texture", star_field_texture);
	}
}

void SkyDome::set_star_scintillation(double p_value) {
	star_scintillation = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("star_scintillation", star_scintillation);
	}
}

void SkyDome::set_star_scintillation_speed(double p_value) {
	star_scintillation_speed = p_value;
	if (scene_built) {
		sky_material->set_shader_parameter("star_scintillation_speed", star_scintillation_speed);
	}
}

void SkyDome::set_show_azimuthal_grid(bool p_value) {
	if (scene_built) {
		show_azimuthal_grid = p_value;
		sky_material->set_shader_parameter("show_azimuthal_grid", p_value);
	}
}

void SkyDome::set_azimuthal_grid_color(const Color &p_value) {
	if (scene_built) {
		azimuthal_grid_color = p_value;
		sky_material->set_shader_parameter("azimuthal_grid_color", p_value);
	}
}

void SkyDome::set_azimuthal_grid_rotation_offset(double p_value) {
	azimuthal_grid_rotation_offset = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("azimuthal_grid_rotation_offset", p_value);
	}
}

void SkyDome::set_show_equatorial_grid(bool p_value) {
	if (scene_built) {
		show_equatorial_grid = p_value;
		sky_material->set_shader_parameter("show_equatorial_grid", p_value);
	}
}

void SkyDome::set_equatorial_grid_color(const Color &p_value) {
	if (scene_built) {
		equatorial_grid_color = p_value;
		sky_material->set_shader_parameter("equatorial_grid_color", p_value);
	}
}

void SkyDome::set_equatorial_grid_rotation_offset(double p_value) {
	equatorial_grid_rotation_offset = p_value;
	if (sky_material.is_valid()) {
		sky_material->set_shader_parameter("equatorial_grid_rotation_offset", p_value);
	}
}


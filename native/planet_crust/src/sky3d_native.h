#pragma once

// Sky3D, an atmospheric day and night cycle, in C++. Ported from the GDScript of the Sky3D 2.1 add-on; its shaders, textures and license are in addons/sky_3d.
// Copyright (c) 2023-2025 Cory Petkovsek and Contributors
// Copyright (c) 2021 J. Cuellar
//
// Sky3D (a WorldEnvironment) owns the sun and moon lights, a SkyDome and a TimeOfDay, and passes its own properties on to them. TimeOfDay is the clock and the
// orbits of the sun and the moon; SkyDome turns their angles into lights and shader parameters. Class, property and signal names are the add-on's.

#include <godot_cpp/classes/camera_attributes_practical.hpp>
#include <godot_cpp/classes/curve.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/world_environment.hpp>

namespace godot {

// A property with its value and getter here and its setter in sky3d_dome_props_native.cpp.
#define SKY_DOME_PROP(m_type, m_name, ...)              \
private:                                                \
	m_type m_name{ __VA_ARGS__ };                       \
                                                        \
public:                                                 \
	void set_##m_name(SkyArg<m_type>::Type p_value);    \
	m_type get_##m_name() const

template <class T>
struct SkyArg {
	using Type = const T &;
};
template <>
struct SkyArg<double> {
	using Type = double;
};
template <>
struct SkyArg<bool> {
	using Type = bool;
};
template <>
struct SkyArg<int64_t> {
	using Type = int64_t;
};

// The sky shader, the fog, the clouds, the stars and the two lights.
class SkyDome : public Node {
	GDCLASS(SkyDome, Node)

public:
	enum ProcessMethod { PHYSICS_PROCESS, PROCESS, MANUAL };

private:
	bool scene_built = false;
	bool day = true;
	bool sun_light_enabled = true;
	bool moon_light_enabled = true;
	MeshInstance3D *fog_mesh = nullptr;
	Ref<ShaderMaterial> sky_material;
	Ref<ShaderMaterial> fog_material;
	Ref<Environment> environment;
	Ref<Curve> sun_moon_curve; // fades the moon's light as the sun rises
	Transform3D sun_transform;
	Transform3D moon_transform;
	double moon_light_altitude_mult = 0.0; // 0 at the horizon, 1 at the zenith
	Vector3 celestial_north_pole = Vector3(-1, 0, 0); // set by TimeOfDay from the latitude; turns the moon's texture
	uint64_t sun_light_id = 0;
	uint64_t moon_light_id = 0;
	double cloud_speed = 0.01;
	Vector2 cloud_direction = Vector2(0.25, 0.25);
	Vector2 cloud_velocity;
	Vector2 cirrus_position1;
	Vector2 cirrus_position2;
	Vector2 cumulus_position;
	uint64_t polaris_laser_id = 0;
	uint64_t vega_laser_id = 0;
	Ref<StandardMaterial3D> laser_material;

	DirectionalLight3D *sun_light() const;
	DirectionalLight3D *moon_light() const;
	void build_scene();
	void set_day_state(double p_altitude);
	void check_cloud_processing();
	void update_ambient_color();
	void update_color_correction();
	void update_sun_coords();
	void update_sun_light_color();
	void update_sun_light_energy();
	void update_moon_texture();
	void update_moon_light_color();
	void update_moon_light_energy();
	void update_night_intensity();
	void update_beta_mie();
	double atm_moon_phases_mult() const;
	double atm_night_intensity() const;
	double fog_atm_night_intensity() const;
	MeshInstance3D *create_alignment_laser(const String &p_name, const Vector3 &p_degrees);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;

	void process_tick(double p_delta); // moves the clouds; call it yourself when `process_method` is manual
	void update_moon_coords();
	bool is_day() const { return day; }
	bool get_is_scene_built() const { return scene_built; }
	MeshInstance3D *get_fog_mesh() const { return fog_mesh; }
	Ref<ShaderMaterial> get_sky_material() const { return sky_material; }
	Ref<ShaderMaterial> get_fog_material() const { return fog_material; }
	void set_environment(const Ref<Environment> &p_value);
	Ref<Environment> get_environment() const { return environment; }
	void set_sun_light_enabled(bool p_value);
	bool get_sun_light_enabled() const { return sun_light_enabled; }
	void set_moon_light_enabled(bool p_value);
	bool get_moon_light_enabled() const { return moon_light_enabled; }
	void set_celestial_north_pole(const Vector3 &p_value) { celestial_north_pole = p_value; }
	Vector3 get_celestial_north_pole() const { return celestial_north_pole; }

	SKY_DOME_PROP(double, tonemap_level, 0.0);
	SKY_DOME_PROP(double, exposure, 1.0);
	SKY_DOME_PROP(Color, ground_color, Color(0.3, 0.3, 0.3, 1.0));
	SKY_DOME_PROP(double, horizon_offset, 0.0);
	SKY_DOME_PROP(double, sun_disk_size, 0.02);
	SKY_DOME_PROP(double, sun_azimuth, Math::deg_to_rad(0.0));
	SKY_DOME_PROP(double, sun_altitude, Math::deg_to_rad(-27.387));
	SKY_DOME_PROP(Color, sun_disk_color, Color(0.996094, 0.541334, 0.140076));
	SKY_DOME_PROP(double, sun_disk_intensity, 30.0);
	SKY_DOME_PROP(Color, sun_light_color, Color(1, 1, 1));
	SKY_DOME_PROP(Color, sun_horizon_light_color, Color(0.98, 0.523, 0.294, 1.0));
	SKY_DOME_PROP(double, sun_light_energy, 1.0);
	SKY_DOME_PROP(NodePath, sun_light_path, NodePath("../SunLight"));
	SKY_DOME_PROP(double, moon_azimuth, Math::deg_to_rad(5.0));
	SKY_DOME_PROP(double, moon_altitude, Math::deg_to_rad(-80.0));
	SKY_DOME_PROP(Color, moon_color, Color(1, 1, 1));
	SKY_DOME_PROP(double, moon_size, 0.07);
	SKY_DOME_PROP(Ref<Texture2D>, moon_texture);
	SKY_DOME_PROP(Vector3, moon_texture_alignment, Vector3(7.0, 1.4, 4.8));
	SKY_DOME_PROP(bool, flip_moon_texture_u, false);
	SKY_DOME_PROP(bool, flip_moon_texture_v, false);
	SKY_DOME_PROP(Color, moon_light_color, Color(0.572549, 0.776471, 0.956863, 1.0));
	SKY_DOME_PROP(double, moon_light_energy, 0.3);
	SKY_DOME_PROP(NodePath, moon_light_path, NodePath("../MoonLight"));
	SKY_DOME_PROP(Vector3, atm_wavelengths, Vector3(680.0, 550.0, 440.0));
	SKY_DOME_PROP(double, atm_darkness, 0.5);
	SKY_DOME_PROP(double, atm_sun_intensity, 18.0);
	SKY_DOME_PROP(Color, atm_day_tint, Color(0.807843, 0.909804, 1.0));
	SKY_DOME_PROP(Color, atm_horizon_light_tint, Color(0.980392, 0.635294, 0.462745, 1.0));
	SKY_DOME_PROP(bool, atm_enable_moon_scatter_mode, false);
	SKY_DOME_PROP(Color, atm_night_tint, Color(0.168627, 0.2, 0.25098, 1.0));
	SKY_DOME_PROP(double, atm_thickness, 0.7);
	SKY_DOME_PROP(double, atm_mie, 0.07);
	SKY_DOME_PROP(double, atm_turbidity, 0.001);
	SKY_DOME_PROP(Color, atm_sun_mie_tint, Color(1.0, 1.0, 1.0, 1.0));
	SKY_DOME_PROP(double, atm_sun_mie_intensity, 1.0);
	SKY_DOME_PROP(double, atm_sun_mie_anisotropy, 0.8);
	SKY_DOME_PROP(Color, atm_moon_mie_tint, Color(0.137255, 0.184314, 0.292196));
	SKY_DOME_PROP(double, atm_moon_mie_intensity, 0.7);
	SKY_DOME_PROP(double, atm_moon_mie_anisotropy, 0.8);
	SKY_DOME_PROP(Vector3, atm_level_params, Vector3(1.0, 0.0, 0.0));
	SKY_DOME_PROP(bool, fog_visible, true);
	SKY_DOME_PROP(double, fog_density, 0.0007);
	SKY_DOME_PROP(double, fog_start, 0.0);
	SKY_DOME_PROP(double, fog_end, 1000.0);
	SKY_DOME_PROP(double, fog_sea_level, 0.0);
	SKY_DOME_PROP(double, fog_falloff, 3.0);
	SKY_DOME_PROP(double, fog_rayleigh_depth, 0.115);
	SKY_DOME_PROP(double, fog_mie_depth, 0.0001);
	SKY_DOME_PROP(Vector3, fog_atm_level_params_offset, Vector3(0.0, 0.0, -1.0));
	SKY_DOME_PROP(int64_t, fog_layers, 524288);
	SKY_DOME_PROP(int64_t, fog_render_priority, 100);
	SKY_DOME_PROP(Color, clouds_night_color, Color(0.090196, 0.094118, 0.129412, 1.0));
	SKY_DOME_PROP(double, wind_speed, 1.0);
	SKY_DOME_PROP(double, wind_direction, 0.0);
	SKY_DOME_PROP(double, cirrus_speed_reduction, 0.2);
	SKY_DOME_PROP(int64_t, process_method, 0);
	SKY_DOME_PROP(bool, cirrus_visible, true);
	SKY_DOME_PROP(double, cirrus_intensity, 2.0);
	SKY_DOME_PROP(double, cirrus_thickness, 1.7);
	SKY_DOME_PROP(double, cirrus_coverage, 0.5);
	SKY_DOME_PROP(double, cirrus_absorption, 2.0);
	SKY_DOME_PROP(double, cirrus_sky_tint_fade, 0.5);
	SKY_DOME_PROP(Ref<Texture2D>, cirrus_texture);
	SKY_DOME_PROP(Vector2, cirrus_uv, Vector2(0.16, 0.11));
	SKY_DOME_PROP(double, cirrus_size, 1.0);
	SKY_DOME_PROP(bool, cumulus_visible, true);
	SKY_DOME_PROP(double, cumulus_intensity, 0.6);
	SKY_DOME_PROP(double, cumulus_thickness, 0.0243);
	SKY_DOME_PROP(double, cumulus_coverage, 0.55);
	SKY_DOME_PROP(double, cumulus_absorption, 2.0);
	SKY_DOME_PROP(double, cumulus_noise_freq, 2.7);
	SKY_DOME_PROP(double, cumulus_mie_intensity, 1.0);
	SKY_DOME_PROP(double, cumulus_mie_anisotropy, 0.206);
	SKY_DOME_PROP(Ref<Texture2D>, cumulus_texture);
	SKY_DOME_PROP(double, cumulus_size, 0.5);
	SKY_DOME_PROP(Vector3, starmap_alignment, Vector3(2.68288, -0.25891, 0.40101));
	SKY_DOME_PROP(double, star_rotation_offset, 9.38899);
	SKY_DOME_PROP(bool, starmap_flip_u, false);
	SKY_DOME_PROP(bool, starmap_flip_v, false);
	SKY_DOME_PROP(Color, starmap_color, Color(0.709804, 0.709804, 0.709804, 0.854902));
	SKY_DOME_PROP(Ref<Texture2D>, starmap_texture);
	SKY_DOME_PROP(Color, star_field_color, Color(1, 1, 1));
	SKY_DOME_PROP(Ref<Texture2D>, star_field_texture);
	SKY_DOME_PROP(double, star_scintillation, 0.75);
	SKY_DOME_PROP(double, star_scintillation_speed, 0.01);
	SKY_DOME_PROP(bool, show_azimuthal_grid, false);
	SKY_DOME_PROP(Color, azimuthal_grid_color, Color::hex(0xDEB887FF));
	SKY_DOME_PROP(double, azimuthal_grid_rotation_offset, 0.03);
	SKY_DOME_PROP(bool, show_equatorial_grid, false);
	SKY_DOME_PROP(Color, equatorial_grid_color, Color(0.0, 0.75, 1.0));
	SKY_DOME_PROP(double, equatorial_grid_rotation_offset, 0.03);
	SKY_DOME_PROP(bool, show_alignment_lasers, false);
};

#undef SKY_DOME_PROP

// The date, the clock and where the sun and the moon stand.
class TimeOfDay : public Node {
	GDCLASS(TimeOfDay, Node)

public:
	enum CelestialMode { SIMPLE, REALISTIC };

private:
	struct OrbitalElements { // https://stjarnhimlen.se/comp/ppcomp.html
		double N = 0.0; // longitude of the ascending node
		double i = 0.0; // inclination to the ecliptic
		double w = 0.0; // argument of perihelion
		double a = 0.0; // semi-major axis
		double e = 0.0; // eccentricity
		double M = 0.0; // mean anomaly
	};
	int64_t previous_minute = -1;
	int64_t previous_hour = -1;
	uint64_t update_timer_id = 0;
	uint64_t sky_dome_id = 0;
	int64_t last_update = 0;
	bool editor_time_enabled = true;
	bool game_time_enabled = true;
	NodePath dome_path;
	double minutes_per_day = 15.0;
	double update_interval = 0.016;
	bool system_sync = false;
	double current_time = 8.0;
	int64_t day = 1;
	int64_t month = 1;
	int64_t year = 2025;
	int64_t celestials_calculations = REALISTIC;
	double latitude = Math::deg_to_rad(16.0);
	double longitude = Math::deg_to_rad(108.0);
	double utc = 7.0;
	bool compute_moon_coords = true;
	bool compute_deep_space_coords = true;
	Vector2 moon_coords_offset;
	Vector2 sun_coords; // azimuth, altitude
	Vector2 moon_coords;
	double sideral_time = 0.0;

	Timer *update_timer() const;
	SkyDome *sky_dome() const;
	void on_timeout();
	void progress_time(double p_delta);
	void update_time_from_os();
	double get_time_scale() const;
	double get_oblecl() const;
	void update_celestial_coords();
	void compute_simple_sun_coords();
	void compute_simple_moon_coords();
	void compute_realistic_sun_coords();
	void compute_realistic_moon_coords();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void pause();
	void resume();
	bool is_leap_year() const;
	int64_t max_days_per_month() const;
	void set_time(int64_t p_hour, int64_t p_minute, int64_t p_second);
	void set_from_datetime_dict(const Dictionary &p_datetime);
	Dictionary get_datetime_dict() const;
	void set_from_unix_timestamp(int64_t p_timestamp);
	int64_t get_unix_timestamp() const;
	double get_current_time_utc0() const { return current_time - utc; }

	void set_editor_time_enabled(bool p_value);
	bool get_editor_time_enabled() const { return editor_time_enabled; }
	void set_game_time_enabled(bool p_value);
	bool get_game_time_enabled() const { return game_time_enabled; }
	void set_dome_path(const NodePath &p_value);
	NodePath get_dome_path() const { return dome_path; }
	void set_minutes_per_day(double p_value) { minutes_per_day = p_value; }
	double get_minutes_per_day() const { return minutes_per_day; }
	void set_update_interval(double p_value);
	double get_update_interval() const { return update_interval; }
	void set_system_sync(bool p_value) { system_sync = p_value; }
	bool get_system_sync() const { return system_sync; }
	String get_game_date() const;
	String get_game_time() const;
	void set_current_time(double p_value);
	double get_current_time() const { return current_time; }
	void set_day(int64_t p_value);
	int64_t get_day() const { return day; }
	void set_month(int64_t p_value);
	int64_t get_month() const { return month; }
	void set_year(int64_t p_value);
	int64_t get_year() const { return year; }
	void set_celestials_calculations(int64_t p_value);
	int64_t get_celestials_calculations() const { return celestials_calculations; }
	void set_latitude(double p_value);
	double get_latitude() const { return latitude; }
	void set_longitude(double p_value);
	double get_longitude() const { return longitude; }
	void set_utc(double p_value);
	double get_utc() const { return utc; }
	void set_compute_moon_coords(bool p_value);
	bool get_compute_moon_coords() const { return compute_moon_coords; }
	void set_compute_deep_space_coords(bool p_value);
	bool get_compute_deep_space_coords() const { return compute_deep_space_coords; }
	void set_moon_coords_offset(const Vector2 &p_value);
	Vector2 get_moon_coords_offset() const { return moon_coords_offset; }
};

class Sky3D : public WorldEnvironment {
	GDCLASS(Sky3D, WorldEnvironment)

	uint64_t sun_id = 0;
	uint64_t moon_id = 0;
	uint64_t sky_id = 0;
	uint64_t tod_id = 0;
	Ref<ShaderMaterial> sky_material;
	Ref<Tween> contrib_tween;
	bool sky3d_enabled = true;
	bool sky_enabled = true;
	bool clouds_enabled = true;
	bool lights_enabled = true;
	bool fog_enabled = true;
	double sky_contribution = 1.0;
	bool night_ambient_boost = true;
	double night_sky_contribution = 0.7;
	double contribution_tween_time = 3.0;

	void initialize();
	Ref<CameraAttributesPractical> camera() const;
	void start_sky_contrib_tween(bool p_daytime);
	void start_sky_contrib_tween() { start_sky_contrib_tween(is_day()); }

protected:
	static void _bind_methods();
	void _notification(int p_what);
	bool _set(const StringName &p_name, const Variant &p_value);

public:
	void _enter_tree() override;
	DirectionalLight3D *get_sun() const;
	DirectionalLight3D *get_moon() const;
	SkyDome *get_sky() const;
	TimeOfDay *get_tod() const;
	Ref<ShaderMaterial> get_sky_material() const { return sky_material; }
	String get_version() const { return "2.1"; }

	void hide_sky();
	void show_sky();
	bool is_day() const;
	bool is_night() const;
	void pause();
	void resume();

	void set_sky3d_enabled(bool p_value);
	bool get_sky3d_enabled() const { return sky3d_enabled; }
	void set_sky_enabled(bool p_value);
	bool get_sky_enabled() const { return sky_enabled; }
	void set_clouds_enabled(bool p_value);
	bool get_clouds_enabled() const { return clouds_enabled; }
	void set_lights_enabled(bool p_value);
	bool get_lights_enabled() const { return lights_enabled; }
	void set_fog_enabled(bool p_value);
	bool get_fog_enabled() const { return fog_enabled; }
	String get_game_date() const;
	String get_game_time() const;
	void set_sky_contribution(double p_value);
	double get_sky_contribution() const { return sky_contribution; }
	void set_night_ambient_boost(bool p_value);
	bool get_night_ambient_boost() const { return night_ambient_boost; }
	void set_night_sky_contribution(double p_value);
	double get_night_sky_contribution() const { return night_sky_contribution; }
	void set_contribution_tween_time(double p_value) { contribution_tween_time = p_value; }
	double get_contribution_tween_time() const { return contribution_tween_time; }

	// (the rest belong to the child nodes, the environment and the camera attributes)
	void set_editor_time_enabled(bool p_value);
	bool get_editor_time_enabled() const;
	void set_game_time_enabled(bool p_value);
	bool get_game_time_enabled() const;
	void set_current_time(double p_value);
	double get_current_time() const;
	void set_minutes_per_day(double p_value);
	double get_minutes_per_day() const;
	void set_update_interval(double p_value);
	double get_update_interval() const;
	void set_camera_exposure(double p_value);
	double get_camera_exposure() const;
	void set_tonemap_exposure(double p_value);
	double get_tonemap_exposure() const;
	void set_skydome_energy(double p_value);
	double get_skydome_energy() const;
	void set_cloud_intensity(double p_value);
	double get_cloud_intensity() const;
	void set_sun_energy(double p_value);
	double get_sun_energy() const;
	void set_sun_shadow_opacity(double p_value);
	double get_sun_shadow_opacity() const;
	void set_ambient_energy(double p_value);
	double get_ambient_energy() const;
	void set_moon_energy(double p_value);
	double get_moon_energy() const;
	void set_moon_shadow_opacity(double p_value);
	double get_moon_shadow_opacity() const;
	void set_auto_exposure(bool p_value);
	bool get_auto_exposure() const;
	void set_auto_exposure_scale(double p_value);
	double get_auto_exposure_scale() const;
	void set_auto_exposure_min(double p_value);
	double get_auto_exposure_min() const;
	void set_auto_exposure_max(double p_value);
	double get_auto_exposure_max() const;
	void set_auto_exposure_speed(double p_value);
	double get_auto_exposure_speed() const;
	void set_wind_speed(double p_value);
	double get_wind_speed() const;
	void set_wind_direction(double p_value);
	double get_wind_direction() const;
	void set_show_azimuthal_grid(bool p_value);
	bool get_show_azimuthal_grid() const;
	void set_show_equatorial_grid(bool p_value);
	bool get_show_equatorial_grid() const;
};

} // namespace godot

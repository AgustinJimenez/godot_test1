// Sky3D, an atmospheric day and night cycle, in C++. Ported from the GDScript of the Sky3D 2.1 add-on; its shaders, textures and license are in addons/sky_3d.
// Copyright (c) 2023-2025 Cory Petkovsek and Contributors
// Copyright (c) 2021 J. Cuellar

// SkyDome: the sun, the moon, the atmosphere and the clouds. The plain properties are in sky3d_dome_props_native.cpp.

#include "sky3d_native.h"
#include "sky3d_scatter.h"

#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;
using namespace sky3d_scatter;

namespace {

const double DAY_NIGHT_TRANSITION_ANGLE = Math::deg_to_rad(90.0); // the horizon
const double WIND_SPEED_FACTOR = 0.01; // m/s to "shader units", an estimate: these clouds have no altitude
const double WIND_DIRECTION_OFFSET = Math::deg_to_rad(-90.0); // zero is wind from the north; the shader's zero is +X
// The stars' azimuths, taken from 360: astronomers count clockwise from the north.
const Vector3 POLARIS_LASER_ALIGNMENT(89.3707, 48.2213, 0.0);
const Vector3 VEGA_LASER_ALIGNMENT(38.8, 281.666, 0.0);

template <class T>
Ref<T> asset(const char *p_path) {
	return ResourceLoader::get_singleton()->load(String("res://addons/sky_3d/") + p_path);
}

} // namespace

DirectionalLight3D *SkyDome::sun_light() const {
	return Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(sun_light_id));
}

DirectionalLight3D *SkyDome::moon_light() const {
	return Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(moon_light_id));
}

void SkyDome::set_environment(const Ref<Environment> &p_value) {
	environment = p_value;
	update_ambient_color();
}

void SkyDome::update_ambient_color() {
	DirectionalLight3D *light = sun_light();
	if (environment.is_null() || light == nullptr) {
		return;
	}
	const double factor = CLAMP(-(double)sun_transform.origin.y + 0.60, 0.0, 1.0);
	Color color = light->get_color().lerp(atm_night_tint * (float)atm_night_intensity(), (float)factor);
	color.a = 1.0f;
	color.set_v((float)CLAMP((double)color.get_v(), 0.35, 1.0));
	environment->set_ambient_light_color(color);
}

void SkyDome::_ready() {
	set_process(false);
	set_physics_process(false);
	// The textures nobody chose are the add-on's (here, not in the class: a property's default value should not be a loaded resource)
	const auto fallback = [](Ref<Texture2D> &r_texture, const char *p_path) {
		if (r_texture.is_null()) {
			r_texture = asset<Texture2D>(p_path);
		}
	};
	fallback(moon_texture, "assets/thirdparty/textures/moon/MoonMap.png");
	fallback(starmap_texture, "assets/thirdparty/textures/milkyway/Milkyway.jpg");
	fallback(star_field_texture, "assets/thirdparty/textures/milkyway/StarField.jpg");
	fallback(cirrus_texture, "assets/resources/SNoise.tres");
	fallback(cumulus_texture, "assets/textures/noiseClouds.png");
	sun_moon_curve = asset<Curve>("assets/resources/SunMoonLightFade.tres");
	build_scene();
	check_cloud_processing();
}

void SkyDome::build_scene() {
	if (scene_built || environment.is_null()) {
		return;
	}
	const Ref<Sky> sky = environment->get_sky();
	if (sky.is_valid()) {
		sky_material = sky->get_material();
	}
	ERR_FAIL_COND_MSG(sky_material.is_null(), "SkyDome: the environment's sky has no ShaderMaterial.");
	sky_material->set_shader_parameter("noise_tex", asset<Texture2D>("assets/textures/noise.jpg"));

	fog_mesh = memnew(MeshInstance3D);
	fog_mesh->set_name("_FogMeshI");
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Vector2(2, 2));
	fog_mesh->set_mesh(quad);
	fog_material.instantiate();
	fog_material->set_shader(asset<Shader>("shaders/AtmFog.gdshader"));
	fog_material->set_render_priority(fog_render_priority);
	fog_mesh->set_material_override(fog_material);
	fog_mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	fog_mesh->set_custom_aabb(AABB(Vector3(-1e31, -1e31, -1e31), Vector3(2e31, 2e31, 2e31)));
	add_child(fog_mesh);
	scene_built = true;

	// Every property again, so that its setter hands the value to the shaders
	const TypedArray<Dictionary> list = ClassDBSingleton::get_singleton()->class_get_property_list(get_class_static(), true);
	for (int i = 0; i < list.size(); i++) {
		const Dictionary property = list[i];
		if ((int64_t)property["usage"] & PROPERTY_USAGE_EDITOR) {
			const StringName name = property["name"];
			set(name, get(name));
		}
	}
}

void SkyDome::_physics_process(double p_delta) {
	process_tick(p_delta);
}

void SkyDome::_process(double p_delta) {
	process_tick(p_delta);
}

void SkyDome::process_tick(double p_delta) {
	if (!(cirrus_visible || cumulus_visible) || sky_material.is_null()) {
		return;
	}
	Vector2 moved = cloud_velocity * (real_t)p_delta;
	if (cumulus_visible) {
		cumulus_position += moved;
		sky_material->set_shader_parameter("cumulus_position", cumulus_position);
	}
	if (cirrus_visible) {
		moved *= (real_t)cirrus_speed_reduction;
		cirrus_position1 = (cirrus_position1 + moved).posmod(1);
		cirrus_position2 = (cirrus_position2 + moved).posmod(1);
		sky_material->set_shader_parameter("cirrus_position1", cirrus_position1);
		sky_material->set_shader_parameter("cirrus_position2", cirrus_position2);
	}
}

void SkyDome::update_color_correction() {
	if (scene_built) {
		const Vector2 correction((real_t)tonemap_level, (real_t)exposure);
		sky_material->set_shader_parameter("color_correction", correction);
		fog_material->set_shader_parameter("color_correction", correction);
	}
}

// ---- the sun ---------------------------------------------------------------------------------------------------------------------------------------------------

void SkyDome::set_sun_light_enabled(bool p_value) {
	sun_light_enabled = p_value;
	if (p_value) {
		update_sun_coords();
	} else if (DirectionalLight3D *light = sun_light()) {
		light->set_param(Light3D::PARAM_ENERGY, 0.0);
		light->set_shadow(false);
	}
}

void SkyDome::set_day_state(double p_altitude) {
	const bool now = std::abs(p_altitude) <= DAY_NIGHT_TRANSITION_ANGLE;
	if (now != day) {
		day = now;
		emit_signal("day_night_changed", day);
	}
}

void SkyDome::update_sun_coords() {
	if (!scene_built) {
		return;
	}
	DirectionalLight3D *light = sun_light();
	if (light != nullptr) {
		light->set_visible(true);
	}
	// On a unit sphere, looking at the origin. Up is +Y so that the roll is 0: shadows flicker more otherwise.
	sun_transform.origin = spherical_to_cartesian(sun_altitude, sun_azimuth);
	sun_transform = sun_transform.looking_at(Vector3(), Vector3(0, 1, 0));
	fog_material->set_shader_parameter("sun_direction", sun_transform.origin);
	if (light != nullptr) {
		light->set_transform(sun_transform);
	}
	set_day_state(sun_altitude);
	update_night_intensity();
	update_sun_light_color();
	update_sun_light_energy();
	update_moon_light_energy();
	update_ambient_color();
}

void SkyDome::set_sun_light_path(const NodePath &p_value) {
	sun_light_path = p_value;
	if (!sun_light_path.is_empty()) {
		DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light_path));
		sun_light_id = light != nullptr ? light->get_instance_id() : 0;
	}
	update_sun_coords();
}

void SkyDome::update_sun_light_color() {
	DirectionalLight3D *light = sun_light();
	if (light == nullptr) {
		return;
	}
	const double height = CLAMP((double)sun_transform.origin.y * 2.0, 0.0, 1.0);
	light->set_color(sun_horizon_light_color.lerp(sun_light_color, (float)height));
	if (scene_built) {
		sky_material->set_shader_parameter("sun_light_color", light->get_color());
	}
}

// How bright a light is, and its shadow only while it shines.
static void shine(DirectionalLight3D *p_light, double p_energy) {
	p_light->set_param(Light3D::PARAM_ENERGY, p_energy);
	const double energy = p_light->get_param(Light3D::PARAM_ENERGY);
	if (Math::is_equal_approx(energy, 0.0) && p_light->has_shadow()) {
		p_light->set_shadow(false);
	} else if (energy > 0.0 && !p_light->has_shadow()) {
		p_light->set_shadow(true);
	}
}

void SkyDome::update_sun_light_energy() {
	DirectionalLight3D *light = sun_light();
	if (light == nullptr || !sun_light_enabled) {
		return;
	}
	// by how much of the sun's disk is over the horizon
	const double y = sun_transform.origin.y;
	shine(light, sun_light_energy * CLAMP((y + sun_disk_size) / (2.0 * sun_disk_size), 0.0, 1.0));
}

// ---- the moon --------------------------------------------------------------------------------------------------------------------------------------------------

void SkyDome::set_moon_light_enabled(bool p_value) {
	moon_light_enabled = p_value;
	if (p_value) {
		update_moon_coords();
	} else if (DirectionalLight3D *light = moon_light()) {
		light->set_param(Light3D::PARAM_ENERGY, 0.0);
		light->set_shadow(false);
	}
}

void SkyDome::update_moon_coords() {
	if (!scene_built) {
		return;
	}
	DirectionalLight3D *light = moon_light();
	if (light != nullptr) {
		light->set_visible(true);
	}
	moon_transform.origin = spherical_to_cartesian(moon_altitude, moon_azimuth);
	// up is -X: the slight gimbal lock is then at the horizon, not at the zenith
	moon_transform = moon_transform.looking_at(Vector3(), Vector3(-1, 0, 0));

	// The texture's up is the celestial north pole (the parallactic angle)
	const Vector3 toward = moon_transform.origin.normalized();
	const Vector3 up = (celestial_north_pole - toward * celestial_north_pole.dot(toward)).normalized();
	const Vector3 right = up.cross(toward);
	sky_material->set_shader_parameter("moon_matrix", Basis(right, up, toward).inverse());
	fog_material->set_shader_parameter("moon_direction", moon_transform.origin);
	if (light != nullptr) {
		light->set_transform(moon_transform);
	}
	moon_light_altitude_mult = CLAMP((double)moon_transform.origin.y, 0.0, 1.0);

	update_night_intensity();
	update_moon_light_color();
	update_moon_light_energy();
	update_ambient_color();
}

void SkyDome::update_moon_texture() {
	if (scene_built) {
		sky_material->set_shader_parameter("moon_texture", moon_texture);
		sky_material->set_shader_parameter("moon_texture_alignment", moon_texture_alignment);
		sky_material->set_shader_parameter("moon_texture_flip_u", flip_moon_texture_u);
		sky_material->set_shader_parameter("moon_texture_flip_v", flip_moon_texture_v);
	}
}

void SkyDome::update_moon_light_color() {
	if (DirectionalLight3D *light = moon_light()) {
		light->set_color(moon_light_color);
	}
}

void SkyDome::update_moon_light_energy() {
	DirectionalLight3D *light = moon_light();
	if (light == nullptr || !moon_light_enabled || sun_moon_curve.is_null()) {
		return;
	}
	const double energy = moon_light_energy * moon_light_altitude_mult * atm_moon_phases_mult();
	const double fade = (1.0 - (double)sun_transform.origin.y) * 0.5;
	shine(light, energy * sun_moon_curve->sample_baked(fade));
}

void SkyDome::set_moon_light_path(const NodePath &p_value) {
	moon_light_path = p_value;
	if (!moon_light_path.is_empty()) {
		DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(get_node_or_null(moon_light_path));
		moon_light_id = light != nullptr ? light->get_instance_id() : 0;
	}
	update_moon_coords();
}

// ---- the atmosphere --------------------------------------------------------------------------------------------------------------------------------------------

double SkyDome::atm_moon_phases_mult() const {
	if (!atm_enable_moon_scatter_mode) {
		return atm_night_intensity();
	}
	return CLAMP(-(double)sun_transform.origin.dot(moon_transform.origin) + 0.60, 0.0, 1.0);
}

double SkyDome::atm_night_intensity() const {
	if (!atm_enable_moon_scatter_mode) {
		return CLAMP(-(double)sun_transform.origin.y + 0.30, 0.0, 1.0);
	}
	return CLAMP((double)moon_transform.origin.y, 0.0, 1.0) * atm_moon_phases_mult();
}

double SkyDome::fog_atm_night_intensity() const {
	if (!atm_enable_moon_scatter_mode) {
		return CLAMP(-(double)sun_transform.origin.y + 0.70, 0.0, 1.0);
	}
	return CLAMP(-(double)sun_transform.origin.y, 0.0, 1.0) * atm_moon_phases_mult();
}

void SkyDome::update_night_intensity() {
	if (scene_built) {
		sky_material->set_shader_parameter("atm_night_tint", atm_night_tint * (float)atm_night_intensity());
		fog_material->set_shader_parameter("atm_night_tint", atm_night_tint * (float)fog_atm_night_intensity());
	}
}

void SkyDome::update_beta_mie() {
	if (scene_built) {
		const Vector3 beta = compute_beta_mie(atm_mie, atm_turbidity);
		sky_material->set_shader_parameter("atm_beta_mie", beta);
		fog_material->set_shader_parameter("atm_beta_mie", beta);
	}
}

// ---- the wind --------------------------------------------------------------------------------------------------------------------------------------------------

void SkyDome::set_wind_speed(double p_value) {
	cloud_speed = p_value * WIND_SPEED_FACTOR;
	check_cloud_processing();
}

double SkyDome::get_wind_speed() const {
	return cloud_speed / WIND_SPEED_FACTOR;
}

void SkyDome::set_wind_direction(double p_value) {
	wind_direction = p_value;
	cloud_direction = Vector2::from_angle((real_t)(p_value + WIND_DIRECTION_OFFSET));
	check_cloud_processing();
}

// The value that was set, while it still agrees with the clouds: from their direction alone a slider would wrap around at its ends.
double SkyDome::get_wind_direction() const {
	const double real = (double)cloud_direction.angle() - WIND_DIRECTION_OFFSET;
	return Math::is_zero_approx(std::remainder(wind_direction - real, kTau)) ? wind_direction : real;
}

void SkyDome::set_cirrus_speed_reduction(double p_value) {
	cirrus_speed_reduction = p_value;
}

void SkyDome::check_cloud_processing() {
	const bool enable = (cirrus_visible || cumulus_visible) && get_wind_speed() != 0.0;
	cloud_velocity = cloud_direction * (real_t)cloud_speed;
	switch (process_method) {
		case PHYSICS_PROCESS:
			set_physics_process(enable);
			set_process(!enable);
			break;
		case PROCESS:
			set_physics_process(!enable);
			set_process(enable);
			break;
		default:
			set_physics_process(false);
			set_process(false);
	}
}

// ---- the lasers ------------------------------------------------------------------------------------------------------------------------------------------------

// Two red lines at Polaris and Vega as seen from the North Pole at midnight (UTC 0) on 20 March 2025, to check `starmap_alignment` against: set that date,
// latitude 90 and longitude 0 in TimeOfDay.
void SkyDome::set_show_alignment_lasers(bool p_value) {
	show_alignment_lasers = p_value;
	if (laser_material.is_null()) {
		laser_material.instantiate();
		laser_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		laser_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	}
	Node *polaris = Object::cast_to<Node>(ObjectDB::get_instance(polaris_laser_id));
	Node *vega = Object::cast_to<Node>(ObjectDB::get_instance(vega_laser_id));
	if (show_alignment_lasers) {
		if (polaris == nullptr) {
			polaris = create_alignment_laser("__polaris_laser", POLARIS_LASER_ALIGNMENT);
			polaris_laser_id = polaris->get_instance_id();
			add_child(polaris, true);
		}
		if (vega == nullptr) {
			vega = create_alignment_laser("__vega_laser", VEGA_LASER_ALIGNMENT);
			vega_laser_id = vega->get_instance_id();
			add_child(vega, true);
		}
		return;
	}
	if (polaris != nullptr) {
		polaris->queue_free();
	}
	if (vega != nullptr) {
		vega->queue_free();
	}
	polaris_laser_id = 0;
	vega_laser_id = 0;
	laser_material.unref();
}

MeshInstance3D *SkyDome::create_alignment_laser(const String &p_name, const Vector3 &p_degrees) {
	const Color red(1, 0, 0);
	Ref<ImmediateMesh> line;
	line.instantiate();
	line->surface_begin(Mesh::PRIMITIVE_LINES);
	line->surface_set_color(red);
	line->surface_add_vertex(Vector3());
	line->surface_set_color(red);
	line->surface_add_vertex(Vector3(0, 0, -1000000));
	line->surface_end();
	MeshInstance3D *laser = memnew(MeshInstance3D);
	laser->set_name(p_name);
	laser->set_mesh(line);
	laser->set_material_override(laser_material);
	laser->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	laser->set_rotation_degrees(p_degrees);
	return laser;
}

#include "planet_support_native.h"

#include <godot_cpp/classes/audio_stream_generator.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/callback_tweener.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "mesh_builder_native.h"
#include "planet_world_native.h"

using namespace godot;

// ---------------------------------------------------------------------------------------------------------
// WorldWind

void WorldWind::_bind_methods() {
	ClassDB::bind_static_method("WorldWind", D_METHOD("set_wind", "strength", "direction"), &WorldWind::set_wind);
	ClassDB::bind_static_method("WorldWind", D_METHOD("set_surface", "wetness", "snow", "falling"), &WorldWind::set_surface, DEFVAL(0.0));
	ClassDB::bind_static_method("WorldWind", D_METHOD("set_autumn", "amount"), &WorldWind::set_autumn);
	ClassDB::bind_static_method("WorldWind", D_METHOD("set_realism", "amount"), &WorldWind::set_realism);
}

void WorldWind::set_wind(double p_strength, const Vector2 &p_direction) {
	RenderingServer *server = RenderingServer::get_singleton();
	server->global_shader_parameter_set("wind_strength", CLAMP(p_strength, 0.0, 1.0));
	server->global_shader_parameter_set("wind_direction", p_direction.normalized());
}

// How wet (0..1) and how snowed under (0..1) the ground and the plants look. `falling` is how hard rain is falling now (0..1): the wetness stays after the
// rain stops, the ripples on the puddles do not.
void WorldWind::set_surface(double p_wetness, double p_snow, double p_falling) {
	RenderingServer *server = RenderingServer::get_singleton();
	server->global_shader_parameter_set("rain_fall", CLAMP(p_falling, 0.0, 1.0));
	server->global_shader_parameter_set("ground_wetness", CLAMP(p_wetness, 0.0, 1.0));
	server->global_shader_parameter_set("snow_cover", CLAMP(p_snow, 0.0, 1.0));
}

// The season's colour: 0 summer green .. 1 full autumn (leaves and meadows turn).
void WorldWind::set_autumn(double p_amount) {
	RenderingServer::get_singleton()->global_shader_parameter_set("autumn", CLAMP(p_amount, 0.0, 1.0));
}

// 0 low-poly .. 1 realistic: every world shader blends its two looks with this.
void WorldWind::set_realism(double p_amount) {
	RenderingServer::get_singleton()->global_shader_parameter_set("realism", CLAMP(p_amount, 0.0, 1.0));
}

// ---------------------------------------------------------------------------------------------------------
// WorldSettings

void WorldSettings::_bind_methods() {
#define WS_PROP(NAME, TYPE)                                                          \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WorldSettings::get_##NAME);        \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WorldSettings::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	WS_PROP(world_seed, Variant::INT)
	WS_PROP(chunk_size, Variant::FLOAT)
	WS_PROP(cell_size, Variant::FLOAT)
	WS_PROP(view_chunks, Variant::INT)
	WS_PROP(far_chunks, Variant::INT)
	WS_PROP(sea_level, Variant::FLOAT)
	WS_PROP(height_scale, Variant::FLOAT)
	WS_PROP(spawn_flat_radius, Variant::FLOAT)
	WS_PROP(tree_lod_distance, Variant::FLOAT)
	WS_PROP(species_count, Variant::INT)
	WS_PROP(tree_density, Variant::FLOAT)
	WS_PROP(rock_density, Variant::FLOAT)
	WS_PROP(grass_density, Variant::FLOAT)
#undef WS_PROP
}

// ---------------------------------------------------------------------------------------------------------
// WorldClouds

void WorldClouds::_bind_methods() {
	ClassDB::bind_method(D_METHOD("follow", "target", "strength", "delta"), &WorldClouds::follow);
	ClassDB::bind_method(D_METHOD("get_cover"), &WorldClouds::get_cover);
	ClassDB::bind_method(D_METHOD("set_cover", "value"), &WorldClouds::set_cover);
	ClassDB::bind_method(D_METHOD("get_darkness"), &WorldClouds::get_darkness);
	ClassDB::bind_method(D_METHOD("set_darkness", "value"), &WorldClouds::set_darkness);
	ClassDB::bind_method(D_METHOD("get_wind"), &WorldClouds::get_wind);
	ClassDB::bind_method(D_METHOD("set_wind", "value"), &WorldClouds::set_wind);
	ClassDB::bind_method(D_METHOD("get_speed"), &WorldClouds::get_speed);
	ClassDB::bind_method(D_METHOD("set_speed", "value"), &WorldClouds::set_speed);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cover"), "set_cover", "get_cover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "darkness"), "set_darkness", "get_darkness");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "wind"), "set_wind", "get_wind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed"), "set_speed", "get_speed");
}

WorldClouds::WorldClouds() {
	multi.instantiate();
	material.instantiate();
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(424242);
	Ref<MeshBuilder> builder;
	builder.instantiate();
	for (int puff = 0; puff < 7; puff++) {
		const double ax = rng->randf_range(-22.0, 22.0);
		const double ay = rng->randf_range(-2.0, 4.0);
		const double az = rng->randf_range(-12.0, 12.0);
		const double size = rng->randf_range(11.0, 20.0);
		builder->add_blob(Vector3((real_t)ax, (real_t)ay, (real_t)az), Vector3((real_t)size, (real_t)(size * 0.5), (real_t)(size * 0.8)), Color(0.78f, 0.8f, 0.86f), Color(1.0f, 1.0f, 1.0f), rng, 0.18);
	}
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	material->set_roughness(1.0f);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	multi->set_transform_format(MultiMesh::TRANSFORM_3D);
	multi->set_mesh(builder->commit());
	multi->set_instance_count(COUNT);
	for (int index = 0; index < COUNT; index++) {
		const double ox = rng->randf() * AREA;
		const double oy = rng->randf_range(MIN_HEIGHT, MAX_HEIGHT);
		const double oz = rng->randf() * AREA;
		offsets.push_back(Vector3((real_t)ox, (real_t)oy, (real_t)oz));
		scales.push_back(rng->randf_range(0.8, 1.8));
	}
	MultiMeshInstance3D *instance = memnew(MultiMeshInstance3D);
	instance->set_multimesh(multi);
	instance->set_material_override(material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	instance->set_extra_cull_margin(2000.0f);
	add_child(instance);
	set_cover(cover);
	set_darkness(darkness);
}

void WorldClouds::set_cover(double p_value) {
	cover = CLAMP(p_value, 0.0, 1.0);
	multi->set_visible_instance_count((int)Math::round((double)COUNT * cover));
}

void WorldClouds::set_darkness(double p_value) {
	darkness = CLAMP(p_value, 0.0, 1.0);
	material->set_albedo(Color(1.0f, 1.0f, 1.0f).lerp(Color(0.32f, 0.34f, 0.38f), (real_t)darkness));
}

void WorldClouds::follow(const Vector3 &p_target, double p_strength, double p_delta) {
	drift += wind.normalized() * (real_t)((0.6 + p_strength) * speed * p_delta);
	for (int index = 0; index < COUNT; index++) {
		const Vector3 at = offsets[index];
		const double x = Math::fposmod((double)at.x + drift.x - p_target.x + AREA * 0.5, AREA) - AREA * 0.5;
		const double z = Math::fposmod((double)at.z + drift.y - p_target.z + AREA * 0.5, AREA) - AREA * 0.5;
		Basis basis(Vector3(0, 1, 0), (real_t)index * 1.7f);
		basis.scale(Vector3(1, 1, 1) * (real_t)scales[index]);
		multi->set_instance_transform(index, Transform3D(basis, Vector3((real_t)(x + p_target.x), at.y, (real_t)(z + p_target.z))));
	}
}

// ---------------------------------------------------------------------------------------------------------
// RainEffect

namespace {
const Vector3 RAIN_BOX = Vector3(34.0f, 14.0f, 34.0f);
}

void RainEffect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("follow", "target", "wind", "strength"), &RainEffect::follow);
	ClassDB::bind_method(D_METHOD("get_snowing"), &RainEffect::get_snowing);
	ClassDB::bind_method(D_METHOD("set_snowing", "value"), &RainEffect::set_snowing);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snowing"), "set_snowing", "get_snowing");
}

RainEffect::RainEffect() {
	process_mat.instantiate();
	draw_material.instantiate();
	box_mesh.instantiate();
	set_amount(5200);
	set_lifetime(1.4);
	set_visibility_aabb(AABB(-RAIN_BOX, RAIN_BOX * 2.0f));
	set_use_local_coordinates(false);
	set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	process_mat->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_BOX);
	process_mat->set_emission_box_extents(Vector3(RAIN_BOX.x, 1.0f, RAIN_BOX.z));
	set_process_material(process_mat);
	draw_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	draw_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	box_mesh->set_material(draw_material);
	set_draw_pass_mesh(0, box_mesh);
	set_emitting(true);
	set_amount_ratio(0.0f);
	_apply_kind();
}

void RainEffect::set_snowing(bool p_value) {
	snowing = p_value;
	_apply_kind();
}

void RainEffect::_apply_kind() {
	if (snowing) {
		box_mesh->set_size(Vector3(0.07f, 0.07f, 0.07f));
		draw_material->set_albedo(Color(1.0f, 1.0f, 1.0f, 0.9f));
		set_lifetime(7.0);
		process_mat->set_gravity(Vector3(0.0f, -1.2f, 0.0f));
		process_mat->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.0f);
		process_mat->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.5f);
	} else {
		box_mesh->set_size(Vector3(0.012f, 0.55f, 0.012f));
		draw_material->set_albedo(Color(0.72f, 0.8f, 0.9f, 0.55f));
		set_lifetime(1.0);
		process_mat->set_gravity(Vector3(0.0f, -34.0f, 0.0f));
		process_mat->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.0f);
		process_mat->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.0f);
	}
}

// Follows the camera / player, a little above it, leaning into the wind.
void RainEffect::follow(const Vector3 &p_target, const Vector2 &p_wind, double p_strength) {
	set_global_position(p_target + Vector3(0.0f, RAIN_BOX.y * 0.5f + 4.0f, 0.0f));
	const real_t strength = (real_t)p_strength;
	if (!snowing) {
		process_mat->set_gravity(Vector3(p_wind.x * strength * 9.0f, -34.0f, p_wind.y * strength * 9.0f));
	} else {
		process_mat->set_gravity(Vector3(p_wind.x * strength * 2.0f, -1.2f, p_wind.y * strength * 2.0f));
	}
}

// ---------------------------------------------------------------------------------------------------------
// WorldWeather

namespace {
// cover, darkness (clouds), overcast (sky), rain (0..1), wind, fog (extra density)
const double WEATHER_PRESETS[6][6] = {
	{ 0.25, 0.0, 0.0, 0.0, 0.12, 0.0 }, // CLEAR
	{ 0.7, 0.35, 0.45, 0.0, 0.28, 0.0008 }, // CLOUDY
	{ 0.9, 0.6, 0.7, 0.6, 0.5, 0.002 }, // RAIN
	{ 1.0, 0.95, 0.95, 1.0, 0.95, 0.003 }, // STORM
	{ 0.5, 0.2, 0.4, 0.0, 0.05, 0.012 }, // FOG
	{ 0.9, 0.45, 0.6, 0.55, 0.3, 0.003 }, // SNOW
};
// Which weathers may follow which (a clear day does not turn into a storm at once).
const std::vector<int> WEATHER_NEXT[6] = {
	{ WorldWeather::CLEAR, WorldWeather::CLOUDY, WorldWeather::FOG },
	{ WorldWeather::CLEAR, WorldWeather::CLOUDY, WorldWeather::RAIN, WorldWeather::FOG, WorldWeather::SNOW },
	{ WorldWeather::CLOUDY, WorldWeather::RAIN, WorldWeather::STORM },
	{ WorldWeather::RAIN, WorldWeather::CLOUDY },
	{ WorldWeather::CLEAR, WorldWeather::CLOUDY },
	{ WorldWeather::CLOUDY, WorldWeather::SNOW },
};

double move_toward_d(double p_from, double p_to, double p_delta) {
	return Math::abs(p_to - p_from) <= p_delta ? p_to : p_from + Math::sign(p_to - p_from) * p_delta;
}
} // namespace

void WorldWeather::_bind_methods() {
	BIND_ENUM_CONSTANT(CLEAR);
	BIND_ENUM_CONSTANT(CLOUDY);
	BIND_ENUM_CONSTANT(RAIN);
	BIND_ENUM_CONSTANT(STORM);
	BIND_ENUM_CONSTANT(FOG);
	BIND_ENUM_CONSTANT(SNOW);
	ClassDB::bind_method(D_METHOD("set_state", "next"), &WorldWeather::set_state);
	ClassDB::bind_method(D_METHOD("state_name"), &WorldWeather::state_name);
	ClassDB::bind_static_method("WorldWeather", D_METHOD("state_name_of", "state"), &WorldWeather::state_name_of);
	ClassDB::bind_method(D_METHOD("wind_strength"), &WorldWeather::wind_strength);
	ClassDB::bind_method(D_METHOD("update", "target", "delta"), &WorldWeather::update);
	ClassDB::bind_method(D_METHOD("snap", "next"), &WorldWeather::snap);
	ClassDB::bind_method(D_METHOD("rain_amount"), &WorldWeather::rain_amount);
	ClassDB::bind_method(D_METHOD("pop_thunder"), &WorldWeather::pop_thunder);
	ClassDB::bind_method(D_METHOD("get_auto"), &WorldWeather::get_auto);
	ClassDB::bind_method(D_METHOD("set_auto", "value"), &WorldWeather::set_auto);
	ClassDB::bind_method(D_METHOD("get_change_every"), &WorldWeather::get_change_every);
	ClassDB::bind_method(D_METHOD("set_change_every", "value"), &WorldWeather::set_change_every);
	ClassDB::bind_method(D_METHOD("get_blend_seconds"), &WorldWeather::get_blend_seconds);
	ClassDB::bind_method(D_METHOD("set_blend_seconds", "value"), &WorldWeather::set_blend_seconds);
	ClassDB::bind_method(D_METHOD("get_forced_wind"), &WorldWeather::get_forced_wind);
	ClassDB::bind_method(D_METHOD("set_forced_wind", "value"), &WorldWeather::set_forced_wind);
	ClassDB::bind_method(D_METHOD("get_state"), &WorldWeather::get_state);
	ClassDB::bind_method(D_METHOD("get_clouds"), &WorldWeather::get_clouds);
	ClassDB::bind_method(D_METHOD("get_rain"), &WorldWeather::get_rain);
	ClassDB::bind_method(D_METHOD("get_atmosphere"), &WorldWeather::get_atmosphere);
	ClassDB::bind_method(D_METHOD("set_atmosphere", "value"), &WorldWeather::set_atmosphere);
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldWeather::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldWeather::set_noise);
	ClassDB::bind_method(D_METHOD("get_wetness"), &WorldWeather::get_wetness);
	ClassDB::bind_method(D_METHOD("get_snow"), &WorldWeather::get_snow);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto"), "set_auto", "get_auto");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "change_every"), "set_change_every", "get_change_every");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_seconds"), "set_blend_seconds", "get_blend_seconds");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "forced_wind"), "set_forced_wind", "get_forced_wind");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "state", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_state", "get_state");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "clouds", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_clouds");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "rain", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_rain");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "atmosphere", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_atmosphere", "get_atmosphere");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_noise", "get_noise");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_wetness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "snow", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_snow");
}

WorldWeather::WorldWeather() {
	rng.instantiate();
	clouds = memnew(WorldClouds);
	rain = memnew(RainEffect);
}

void WorldWeather::_ready() {
	rng->randomize();
	if (clouds->get_parent() == nullptr) {
		add_child(clouds);
	}
	if (rain->get_parent() == nullptr) {
		add_child(rain);
	}
}

void WorldWeather::set_state(int p_next) {
	state = CLAMP(p_next, 0, 5);
	since_change = 0.0;
}

String WorldWeather::state_name_of(int p_state) {
	static const char *const names[] = { "Clear", "Cloudy", "Rain", "Storm", "Fog", "Snow" };
	return p_state >= 0 && p_state < 6 ? String(names[p_state]) : String();
}

String WorldWeather::state_name() const {
	return state_name_of(state);
}

void WorldWeather::update(const Vector3 &p_target, double p_delta) {
	time += p_delta;
	since_change += p_delta;
	if (auto_mode && since_change > change_every) {
		const std::vector<int> &options = WEATHER_NEXT[state];
		set_state(options[rng->randi() % options.size()]);
	}
	const double *preset = WEATHER_PRESETS[state];
	for (int index = 0; index < 6; index++) {
		values[index] = move_toward_d(values[index], preset[index], p_delta / blend_seconds * Math::max(Math::abs(preset[index] - values[index]), 0.25));
	}
	Vector2 wind_dir = Vector2(1.0f, 0.0f).rotated((real_t)(0.35 + Math::sin(time * 0.013) * 1.1));
	if (forced_wind != Vector2()) {
		wind_dir = forced_wind.normalized();
	}
	WorldWind::set_wind(values[4], wind_dir);
	clouds->set_wind(wind_dir);
	clouds->set_cover(values[0]);
	clouds->set_darkness(values[1]);
	clouds->follow(p_target, values[4], p_delta);
	const bool cold = noise.is_valid() && (double)noise->call("heat", p_target.x, p_target.z, p_target.y) < 0.3;
	rain->set_snowing(state == SNOW || (cold && values[3] > 0.0));
	rain->set_amount_ratio((real_t)values[3]);
	rain->follow(p_target, wind_dir, values[4]);
	_wet(p_delta);
	_lightning(p_delta);
	if (atmosphere != nullptr) {
		atmosphere->set("overcast", values[2]);
		atmosphere->set("fog_extra", values[5]);
		atmosphere->set("cloud_cover", values[0]);
		atmosphere->set("cloud_dark", values[1]);
		atmosphere->set("flash", flash);
	}
}

void WorldWeather::_wet(double p_delta) {
	const bool soaking = values[3] > 0.1 && !rain->get_snowing();
	wetness = move_toward_d(wetness, soaking ? 1.0 : 0.0, p_delta / (soaking ? 20.0 : 90.0));
	const bool snowing = values[3] > 0.1 && rain->get_snowing();
	snow = move_toward_d(snow, snowing ? 1.0 : 0.0, p_delta / (snowing ? 45.0 : 240.0));
	WorldWind::set_surface(wetness, snow, rain->get_snowing() ? 0.0 : values[3]);
}

void WorldWeather::_lightning(double p_delta) {
	flash = Math::max(flash - p_delta * 3.0, 0.0);
	if (state != STORM) {
		return;
	}
	storm_timer -= p_delta;
	if (storm_timer <= 0.0) {
		storm_timer = rng->randf_range(5.0, 16.0);
		thunder_pending = true;
		flash = 1.0;
		flash_left = 0.18; // a second, weaker flash right behind the first
	}
	if (flash_left > 0.0) {
		flash_left -= p_delta;
		if (flash_left <= 0.0) {
			flash = 0.7;
		}
	}
}

// Jumps to a weather at once (no easing): labs and screenshots.
void WorldWeather::snap(int p_next) {
	set_state(p_next);
	const double *preset = WEATHER_PRESETS[state];
	for (int index = 0; index < 6; index++) {
		values[index] = preset[index];
	}
	snow = p_next == SNOW ? 1.0 : 0.0;
	wetness = (p_next == RAIN || p_next == STORM) ? 1.0 : 0.0;
}

// True once after each lightning strike (so the sound can follow it).
bool WorldWeather::pop_thunder() {
	const bool was = thunder_pending;
	thunder_pending = false;
	return was;
}

// ---------------------------------------------------------------------------------------------------------
// WaterSplash

void WaterSplash::_bind_methods() {
	ClassDB::bind_method(D_METHOD("splash", "at", "strength"), &WaterSplash::splash);
	ClassDB::bind_method(D_METHOD("ripple", "at", "reach"), &WaterSplash::ripple);
}

void WaterSplash::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ring_material.instantiate();
	drop_mesh.instantiate();
	drop_material.instantiate();
	ring_mesh.instantiate();
	ring_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	ring_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	ring_material->set_albedo(Color(1, 1, 1, 0.55f));
	ring_mesh->set_inner_radius(0.46f);
	ring_mesh->set_outer_radius(0.5f);
	ring_mesh->set_rings(20);
	ring_mesh->set_ring_segments(4);
	ring_mesh->set_material(ring_material);
	drop_mesh->set_radius(0.04f);
	drop_mesh->set_height(0.08f);
	drop_mesh->set_radial_segments(5);
	drop_mesh->set_rings(3);
	drop_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	drop_material->set_albedo(Color(0.9f, 0.96f, 1.0f, 0.8f));
	drop_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	drop_mesh->set_material(drop_material);
}

// A burst of droplets and a ring at `at` (a point on the water surface); `strength` 0.3 .. 1.5.
void WaterSplash::splash(const Vector3 &p_at, double p_strength) {
	if (drop_mesh.is_null()) {
		return;
	}
	GPUParticles3D *drops = memnew(GPUParticles3D);
	drops->set_amount((int)(18.0 * p_strength) + 6);
	drops->set_lifetime(0.9);
	drops->set_one_shot(true);
	drops->set_explosiveness_ratio(1.0f);
	drops->set_visibility_aabb(AABB(Vector3(-4, -1, -4), Vector3(8, 6, 8)));
	Ref<ParticleProcessMaterial> process;
	process.instantiate();
	process->set_direction(Vector3(0, 1, 0));
	process->set_spread(38.0f);
	process->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, (real_t)(1.6 * p_strength));
	process->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, (real_t)(3.4 * p_strength));
	process->set_gravity(Vector3(0.0f, -9.0f, 0.0f));
	process->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_SPHERE);
	process->set_emission_sphere_radius(0.2f);
	drops->set_process_material(process);
	drops->set_draw_pass_mesh(0, drop_mesh);
	drops->set_position(p_at);
	add_child(drops);
	drops->set_emitting(true);
	get_tree()->create_timer(2.0)->connect("timeout", Callable(drops, "queue_free"));
	ripple(p_at, 1.0 + p_strength);
}

// One ring that spreads from `at` and fades out.
void WaterSplash::ripple(const Vector3 &p_at, double p_reach) {
	if (ring_mesh.is_null()) {
		return;
	}
	MeshInstance3D *ring = memnew(MeshInstance3D);
	ring->set_mesh(ring_mesh);
	ring->set_position(p_at + Vector3(0.0f, 0.03f, 0.0f));
	ring->set_scale(Vector3(0.3f, 0.3f, 0.3f));
	ring->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	Ref<StandardMaterial3D> material = ring_material->duplicate();
	ring->set_material_override(material);
	add_child(ring);
	Ref<Tween> tween = create_tween();
	tween->set_parallel(true);
	tween->tween_property(ring, "scale", Vector3((real_t)p_reach, (real_t)p_reach, (real_t)p_reach) * 1.6f, RING_LIFE);
	tween->tween_property(material.ptr(), "albedo_color:a", 0.0, RING_LIFE);
	tween->chain()->tween_callback(Callable(ring, "queue_free"));
}

// ---------------------------------------------------------------------------------------------------------
// WorldAmbience

void WorldAmbience::_bind_methods() {
	ClassDB::bind_method(D_METHOD("splash", "strength"), &WorldAmbience::splash);
	ClassDB::bind_method(D_METHOD("thunder", "delay"), &WorldAmbience::thunder);
#define WA_PROP(NAME, TYPE)                                                          \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WorldAmbience::get_##NAME);        \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WorldAmbience::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	WA_PROP(wind, Variant::FLOAT)
	WA_PROP(rain, Variant::FLOAT)
	WA_PROP(daylight, Variant::FLOAT)
	WA_PROP(shore, Variant::FLOAT)
	WA_PROP(underwater, Variant::BOOL)
#undef WA_PROP
}

void WorldAmbience::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Ref<AudioStreamGenerator> stream;
	stream.instantiate();
	stream->set_mix_rate(RATE);
	stream->set_buffer_length(0.25f);
	player = memnew(AudioStreamPlayer);
	player->set_stream(stream);
	player->set_volume_db(-9.0f);
	add_child(player);
	player->play();
	playback = player->get_stream_playback();
}

// A splash of water now (`strength` 0.3 .. 1.5): a short burst of filtered noise.
void WorldAmbience::splash(double p_strength) {
	splash_left = 0.35;
	splash_amount = p_strength;
}

// A roll of thunder, `delay` seconds from now (a flash was just seen).
void WorldAmbience::thunder(double p_delay) {
	thunder_delay = p_delay;
}

void WorldAmbience::_process(double p_delta) {
	if (playback.is_null()) {
		return;
	}
	next_chirp -= p_delta;
	if (next_chirp <= 0.0 && daylight > 0.4 && rain < 0.3) {
		next_chirp = UtilityFunctions::randf_range(0.8, 4.0);
		chirp_length = UtilityFunctions::randf_range(0.06, 0.16);
		chirp_left = chirp_length;
		chirp_pitch = UtilityFunctions::randf_range(2200.0, 4200.0);
	}
	if (thunder_delay >= 0.0) {
		thunder_delay -= p_delta;
		if (thunder_delay < 0.0) {
			thunder_left = UtilityFunctions::randf_range(1.8, 3.2);
		}
	}
	const double step = 1.0 / RATE;
	const double night = 1.0 - daylight;
	const int frames = playback->get_frames_available();
	for (int index = 0; index < frames; index++) {
		time += step;
		const double noise = UtilityFunctions::randf() * 2.0 - 1.0;
		wind_filter += (noise - wind_filter) * (0.015 + wind * 0.08);
		const double gust = 0.6 + 0.4 * Math::sin(time * 0.7 + Math::sin(time * 0.23) * 2.0);
		double sample = wind_filter * (0.3 + wind * 2.2) * gust;
		rain_previous = noise;
		sample += (noise - rain_previous * 0.5) * rain * 0.07;
		water_filter += (noise - water_filter) * 0.004;
		sample += water_filter * shore * 5.0 * (0.55 + 0.45 * Math::sin(time * 0.45));
		if (night > 0.3 && rain < 0.3) { // crickets: short buzzing pulses
			const double pulse = Math::max(Math::sin(time * Math_TAU * 7.0), 0.0);
			sample += Math::sin(time * Math_TAU * 4300.0) * pulse * pulse * 0.025 * night;
		}
		if (chirp_left > 0.0) {
			chirp_left -= step;
			const double along = 1.0 - chirp_left / chirp_length;
			chirp_phase += Math_TAU * (chirp_pitch * (1.0 + along * 0.5)) * step;
			sample += Math::sin(chirp_phase) * Math::sin(along * Math_PI) * 0.06 * daylight;
		}
		if (splash_left > 0.0) {
			splash_left -= step;
			sample += noise * splash_left * 2.2 * splash_amount * (0.4 + 0.6 * splash_left / 0.35);
		}
		if (thunder_left > 0.0) {
			thunder_left -= step;
			thunder_filter += (noise - thunder_filter) * 0.01;
			sample += thunder_filter * Math::min(thunder_left, 1.0) * 6.0;
		}
		muffle += (sample - muffle) * (underwater ? 0.12 : 1.0); // under water: duller
		const double out = CLAMP(muffle, -1.0, 1.0);
		playback->push_frame(Vector2((real_t)out, (real_t)out));
	}
}

// ---------------------------------------------------------------------------------------------------------
// WorldSwim

void WorldSwim::_bind_methods() {
	ClassDB::bind_static_method("WorldSwim", D_METHOD("float_depth"), &WorldSwim::float_depth);
	ClassDB::bind_method(D_METHOD("update", "player"), &WorldSwim::update);
	ClassDB::bind_method(D_METHOD("get_target"), &WorldSwim::get_target);
	ClassDB::bind_method(D_METHOD("set_target", "value"), &WorldSwim::set_target);
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldSwim::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldSwim::set_noise);
	ClassDB::bind_method(D_METHOD("get_splash"), &WorldSwim::get_splash);
	ClassDB::bind_method(D_METHOD("set_splash", "value"), &WorldSwim::set_splash);
	ClassDB::bind_method(D_METHOD("get_ambience"), &WorldSwim::get_ambience);
	ClassDB::bind_method(D_METHOD("set_ambience", "value"), &WorldSwim::set_ambience);
	ClassDB::bind_method(D_METHOD("get_level"), &WorldSwim::get_level);
	ClassDB::bind_method(D_METHOD("set_level", "value"), &WorldSwim::set_level);
	ClassDB::bind_method(D_METHOD("get_swimming"), &WorldSwim::get_swimming);
	ClassDB::bind_method(D_METHOD("get_underwater"), &WorldSwim::get_underwater);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_NODE_TYPE, "CharacterBody3D", PROPERTY_USAGE_NONE), "set_target", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_noise", "get_noise");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "splash", PROPERTY_HINT_NODE_TYPE, "WaterSplash", PROPERTY_USAGE_NONE), "set_splash", "get_splash");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "ambience", PROPERTY_HINT_NODE_TYPE, "WorldAmbience", PROPERTY_USAGE_NONE), "set_ambience", "get_ambience");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "level", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_level", "get_level");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "swimming", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_swimming");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "underwater", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_underwater");
}

WorldSwim::WorldSwim() {
	set_process_priority(100); // after the player's own physics
}

void WorldSwim::_physics_process(double) {
	if (target != nullptr) {
		update(target);
	}
}

void WorldSwim::update(CharacterBody3D *p_player) {
	level = _water_level(p_player);
	const double depth = level - p_player->get_global_position().y;
	const bool was_swimming = swimming;
	swimming = depth > SWIM_FROM || (swimming && depth > SWIM_FROM - 0.25);
	Camera3D *camera = p_player->get_viewport()->get_camera_3d();
	underwater = camera != nullptr && camera->get_global_position().y < level - 0.05;
	Vector3 velocity = p_player->get_velocity();
	Input *input_singleton = Input::get_singleton();
	if (swimming) {
		p_player->set("_air_fall_speed", 0.0); // (the water takes a fall: touching the bottom after a dive is no hard landing)
		const double wanted = level - FLOAT_DEPTH;
		double rise = CLAMP((wanted - p_player->get_global_position().y) * 4.0, -2.5, 2.5);
		if (input_singleton->is_action_pressed("jump")) {
			rise = 2.5;
		} else if (input_singleton->is_action_pressed("crouch")) {
			rise = -2.5;
		}
		velocity.y = (real_t)rise;
		// The player only steers on the ground (or just after leaving it), so a floating body has to steer itself: otherwise a swimmer from a standstill never
		// gets going, and one that lets go of the keys never stops. A cap, not a multiplier (scaling every frame would compound).
		const double walk_speed = p_player->get("walk_speed");
		const double swim_speed = walk_speed * SWIM_SPEED;
		Node3D *head = Object::cast_to<Node3D>(p_player->get("head"));
		const Basis look(Vector3(0, 1, 0), head != nullptr ? head->get_global_rotation().y : 0.0f);
		const Vector2 input = p_player->get("debug_movement_input");
		const Vector3 goal = look.xform(Vector3(input.x, 0.0f, input.y)) * (real_t)swim_speed;
		const double acceleration = p_player->get("acceleration");
		Vector2 horizontal = Vector2(velocity.x, velocity.z).move_toward(Vector2(goal.x, goal.z), (real_t)(acceleration * get_physics_process_delta_time()));
		horizontal = horizontal.limit_length((real_t)swim_speed);
		velocity.x = horizontal.x;
		velocity.z = horizontal.y;
		p_player->set_velocity(velocity);
		_play(p_player, Vector2(velocity.x, velocity.z).length() > 0.5f ? StringName("Swim_Fwd") : StringName("Swim_Idle"));
	} else if (depth > WADE_FROM && p_player->is_on_floor()) {
		velocity.x *= (real_t)WADE_SPEED;
		velocity.z *= (real_t)WADE_SPEED;
		p_player->set_velocity(velocity);
	}
	if (depth > 0.2) { // a river current carries you along
		const Vector2 flow = _flow(p_player);
		velocity = p_player->get_velocity();
		velocity.x += flow.x * (real_t)CURRENT_PUSH;
		velocity.z += flow.y * (real_t)CURRENT_PUSH;
		p_player->set_velocity(velocity);
	}
	_water_effects(p_player, depth);
	if (was_swimming && !swimming) {
		clip = StringName();
		if (Object *body = p_player->get("body")) {
			body->set("_debug_preview_active", false); // the normal clips take over again
		}
	}
}

// Where the water stands under the player (a world's sea or lake; a planet overrides this).
double WorldSwim::_water_level(CharacterBody3D *p_player) {
	if (noise.is_null()) {
		return level;
	}
	const Vector3 at = p_player->get_global_position();
	return noise->call("water_level", at.x, at.z);
}

// The river's current at the player, in x and z (a planet overrides this).
Vector2 WorldSwim::_flow(CharacterBody3D *p_player) {
	if (noise.is_null()) {
		return Vector2();
	}
	const Vector3 at = p_player->get_global_position();
	Object *rivers = noise->get("rivers");
	return rivers != nullptr ? (Vector2)rivers->call("flow_at", at.x, at.z) : Vector2();
}

void WorldSwim::_play(CharacterBody3D *p_player, const StringName &p_clip) {
	if (p_clip == clip) {
		return;
	}
	clip = p_clip;
	if (Object *body = p_player->get("body")) {
		body->call("play_debug_anim", p_clip, 0.25);
	}
}

// The splash when the feet meet the water, rings while wading, a wake while swimming.
void WorldSwim::_water_effects(CharacterBody3D *p_player, double p_depth) {
	if (splash == nullptr) {
		return;
	}
	const bool wet = p_depth > 0.12;
	const Vector3 position = p_player->get_global_position();
	const Vector3 at(position.x, (real_t)level, position.z);
	const Vector3 velocity = p_player->get_velocity();
	const double speed = Vector2(velocity.x, velocity.z).length();
	if (wet && !was_wet) {
		const double strength = CLAMP(Math::abs(last_vy) / 6.0 + 0.4, 0.4, 1.5);
		splash->splash(at, strength);
		if (ambience != nullptr) {
			ambience->splash(strength);
		}
	}
	ripple_time -= get_physics_process_delta_time();
	if (wet && speed > 0.5 && ripple_time <= 0.0) {
		ripple_time = swimming ? 0.22 : 0.42;
		splash->ripple(at, swimming ? 1.6 : 1.0);
		if (swimming && speed > 1.5) {
			splash->splash(at, 0.35);
		}
	}
	was_wet = wet;
	last_vy = velocity.y;
}

// ---------------------------------------------------------------------------------------------------------
// PlanetSwim

void PlanetSwim::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_planet"), &PlanetSwim::get_planet);
	ClassDB::bind_method(D_METHOD("set_planet", "value"), &PlanetSwim::set_planet);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "planet", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_planet", "get_planet");
}

double PlanetSwim::_water_level(CharacterBody3D *p_player) {
	PlanetWorld *world = Object::cast_to<PlanetWorld>(planet);
	if (world == nullptr) {
		return level;
	}
	const double at = world->water_at_world(p_player->get_global_position());
	return at > -INFINITY ? at : (double)p_player->get_global_position().y - 100.0;
}

Vector2 PlanetSwim::_flow(CharacterBody3D *p_player) {
	PlanetWorld *world = Object::cast_to<PlanetWorld>(planet);
	if (world == nullptr) {
		return Vector2();
	}
	const Vector3 current = world->flow_at_world(p_player->get_global_position());
	return Vector2(current.x, current.z);
}

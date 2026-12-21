#pragma once

// Native ports of the world effects the planet builds on (systems/world_gen/world_wind.gd, world_clouds.gd, rain_effect.gd, world_weather.gd, water_splash.gd,
// world_swim.gd, world_ambience.gd, world_settings.gd and systems/planet/planet_swim.gd).

#include <godot_cpp/classes/audio_stream_generator_playback.hpp>
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/gpu_particles3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/particle_process_material.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/torus_mesh.hpp>
#include <godot_cpp/core/binder_common.hpp>

#include <vector>

namespace godot {

// The wind every plant shader reads: a strength (0 calm .. 1 storm) and a direction on the ground. The shader globals are declared in project.godot.
class WorldWind : public RefCounted {
	GDCLASS(WorldWind, RefCounted)

protected:
	static void _bind_methods();

public:
	static void set_wind(double p_strength, const Vector2 &p_direction);
	static void set_surface(double p_wetness, double p_snow, double p_falling = 0.0);
	static void set_autumn(double p_amount);
	static void set_realism(double p_amount);
};

// Every number the procedural world is made from. Same seed + same settings = same world.
class WorldSettings : public Resource {
	GDCLASS(WorldSettings, Resource)

	int64_t world_seed = 1337;
	double chunk_size = 64.0;
	double cell_size = 2.0;
	int64_t view_chunks = 3;
	int64_t far_chunks = 10;
	double sea_level = 0.0;
	double height_scale = 64.0;
	double spawn_flat_radius = 36.0;
	double tree_lod_distance = 50.0;
	int64_t species_count = 36;
	double tree_density = 1.0;
	double rock_density = 1.0;
	double grass_density = 1.0;

protected:
	static void _bind_methods();

public:
#define WS_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	WS_ACCESS(world_seed, int64_t)
	WS_ACCESS(chunk_size, double)
	WS_ACCESS(cell_size, double)
	WS_ACCESS(view_chunks, int64_t)
	WS_ACCESS(far_chunks, int64_t)
	WS_ACCESS(sea_level, double)
	WS_ACCESS(height_scale, double)
	WS_ACCESS(spawn_flat_radius, double)
	WS_ACCESS(tree_lod_distance, double)
	WS_ACCESS(species_count, int64_t)
	WS_ACCESS(tree_density, double)
	WS_ACCESS(rock_density, double)
	WS_ACCESS(grass_density, double)
#undef WS_ACCESS
};

// Low-poly clouds drifting over the world with the wind. They ride along with the player (wrapping around a big square), so there are always clouds overhead.
class WorldClouds : public Node3D {
	GDCLASS(WorldClouds, Node3D)

	static constexpr int COUNT = 70;
	static constexpr double AREA = 1400.0; // m across, centred on the follow target
	static constexpr double MIN_HEIGHT = 150.0;
	static constexpr double MAX_HEIGHT = 230.0;

	double cover = 0.4;
	double darkness = 0.0;
	Vector2 wind = Vector2(1.0f, 0.3f);
	double speed = 4.0; // m/s at full strength
	Ref<MultiMesh> multi;
	Ref<StandardMaterial3D> material;
	std::vector<Vector3> offsets; // x, z along the area and the height
	std::vector<double> scales;
	Vector2 drift;

protected:
	static void _bind_methods();

public:
	WorldClouds();
	void follow(const Vector3 &p_target, double p_strength, double p_delta);
	double get_cover() const { return cover; }
	void set_cover(double p_value);
	double get_darkness() const { return darkness; }
	void set_darkness(double p_value);
	Vector2 get_wind() const { return wind; }
	void set_wind(const Vector2 &p_value) { wind = p_value; }
	double get_speed() const { return speed; }
	void set_speed(double p_value) { speed = p_value; }
};

// Rain or snow falling around the camera: one box of particles that follows the follow target. `amount_ratio` is how hard it falls (0 stops it).
class RainEffect : public GPUParticles3D {
	GDCLASS(RainEffect, GPUParticles3D)

	bool snowing = false;
	Ref<ParticleProcessMaterial> process_mat;
	Ref<StandardMaterial3D> draw_material;
	Ref<BoxMesh> box_mesh;

	void _apply_kind();

protected:
	static void _bind_methods();

public:
	RainEffect();
	void follow(const Vector3 &p_target, const Vector2 &p_wind, double p_strength);
	bool get_snowing() const { return snowing; }
	void set_snowing(bool p_value);
};

// The weather over the world: clear, cloudy, rain, storm, fog, snow. Every number eases toward the state's preset, so one weather melts into the next.
class WorldWeather : public Node3D {
	GDCLASS(WorldWeather, Node3D)

public:
	enum State { CLEAR, CLOUDY, RAIN, STORM, FOG, SNOW };

private:
	bool auto_mode = false;
	double change_every = 120.0; // s between weathers in auto mode
	double blend_seconds = 18.0;
	Vector2 forced_wind; // a planet gives the real wind direction here (zero: it wanders)
	int state = CLEAR;
	WorldClouds *clouds = nullptr;
	RainEffect *rain = nullptr;
	Object *atmosphere = nullptr;
	Ref<RefCounted> noise; // anything with heat(x, z, y): the flat world's TerrainNoise
	double wetness = 0.0; // 0 dry .. 1 soaked
	double snow = 0.0; // 0 bare .. 1 covered
	bool thunder_pending = false;
	double values[6] = { 0.25, 0.0, 0.0, 0.0, 0.12, 0.0 };
	double since_change = 0.0;
	double storm_timer = 8.0;
	double flash = 0.0;
	double flash_left = 0.0;
	double time = 0.0;
	Ref<RandomNumberGenerator> rng;

	void _wet(double p_delta);
	void _lightning(double p_delta);

protected:
	static void _bind_methods();

public:
	WorldWeather();
	void _ready() override;
	void set_state(int p_next);
	String state_name() const;
	static String state_name_of(int p_state);
	double wind_strength() const { return values[4]; }
	void update(const Vector3 &p_target, double p_delta);
	void snap(int p_next);
	double rain_amount() const { return values[3]; }
	bool pop_thunder();
	bool get_auto() const { return auto_mode; }
	void set_auto(bool p_value) { auto_mode = p_value; }
	double get_change_every() const { return change_every; }
	void set_change_every(double p_value) { change_every = p_value; }
	double get_blend_seconds() const { return blend_seconds; }
	void set_blend_seconds(double p_value) { blend_seconds = p_value; }
	Vector2 get_forced_wind() const { return forced_wind; }
	void set_forced_wind(const Vector2 &p_value) { forced_wind = p_value; }
	int get_state() const { return state; }
	Object *get_clouds() const { return clouds; }
	Object *get_rain() const { return rain; }
	Object *get_atmosphere() const { return atmosphere; }
	void set_atmosphere(Object *p_value) { atmosphere = p_value; }
	Ref<RefCounted> get_noise() const { return noise; }
	void set_noise(const Ref<RefCounted> &p_value) { noise = p_value; }
	double get_wetness() const { return wetness; }
	double get_snow() const { return snow; }
};

// Splashes and ripples where the player meets the water: a burst of droplets and a ring that spreads and fades when you step or jump in, rings while you wade,
// and a wake while you swim. Each effect is made on the spot and frees itself.
class WaterSplash : public Node3D {
	GDCLASS(WaterSplash, Node3D)

	static constexpr double RING_LIFE = 1.3;
	Ref<StandardMaterial3D> ring_material;
	Ref<SphereMesh> drop_mesh;
	Ref<StandardMaterial3D> drop_material;
	Ref<TorusMesh> ring_mesh;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void splash(const Vector3 &p_at, double p_strength);
	void ripple(const Vector3 &p_at, double p_reach);
};

// The sound of the world, made from noise and sine waves while it plays (no audio files): wind, rain hiss, waves, birdsong, crickets, thunder.
class WorldAmbience : public Node {
	GDCLASS(WorldAmbience, Node)

	static constexpr double RATE = 22050.0;

	double wind = 0.1; // 0..1
	double rain = 0.0; // 0..1
	double daylight = 1.0; // 0 night .. 1 day
	double shore = 0.0; // 0 far from water .. 1 at the water
	bool underwater = false;
	AudioStreamPlayer *player = nullptr;
	Ref<AudioStreamGeneratorPlayback> playback;
	double time = 0.0;
	double wind_filter = 0.0;
	double water_filter = 0.0;
	double thunder_filter = 0.0;
	double rain_previous = 0.0;
	double chirp_left = 0.0;
	double chirp_length = 0.1;
	double chirp_pitch = 3000.0;
	double chirp_phase = 0.0;
	double next_chirp = 2.0;
	double thunder_delay = -1.0;
	double thunder_left = 0.0;
	double muffle = 0.0;
	double splash_left = 0.0;
	double splash_amount = 0.0;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void splash(double p_strength);
	void thunder(double p_delay);
#define WA_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	WA_ACCESS(wind, double)
	WA_ACCESS(rain, double)
	WA_ACCESS(daylight, double)
	WA_ACCESS(shore, double)
	WA_ACCESS(underwater, bool)
#undef WA_ACCESS
};

// Water for the player: wading slows the walk, and deeper than a metre the body floats at the surface and swims (jump rises, crouch dives, the swim clips
// play). It runs after the player each physics frame (priority) and adjusts the velocity the player just made.
class WorldSwim : public Node {
	GDCLASS(WorldSwim, Node)

protected:
	static constexpr double WADE_FROM = 0.35; // m of water on the feet that starts slowing the walk
	static constexpr double SWIM_FROM = 1.0; // m deep (at the feet): floating, not standing
	static constexpr double FLOAT_DEPTH = 1.2; // m the feet hang under the surface while floating
	static constexpr double SWIM_SPEED = 0.6; // swim speed limit, as a fraction of the player's walk speed
	static constexpr double WADE_SPEED = 0.75;
	static constexpr double CURRENT_PUSH = 0.4; // how much of a river's flow carries you (1 = all of it)

	CharacterBody3D *target = nullptr;
	Ref<RefCounted> noise; // where the water stands (sea or a lake)
	WaterSplash *splash = nullptr;
	WorldAmbience *ambience = nullptr;
	double level = 0.0;
	bool swimming = false;
	bool underwater = false; // the camera is under the surface
	StringName clip;
	bool was_wet = false;
	double ripple_time = 0.0;
	double last_vy = 0.0;

	virtual double _water_level(CharacterBody3D *p_player);
	virtual Vector2 _flow(CharacterBody3D *p_player);
	void _play(CharacterBody3D *p_player, const StringName &p_clip);
	void _water_effects(CharacterBody3D *p_player, double p_depth);

	static void _bind_methods();

public:
	WorldSwim();
	static double float_depth() { return FLOAT_DEPTH; }
	void _physics_process(double p_delta) override;
	void update(CharacterBody3D *p_player);
	CharacterBody3D *get_target() const { return target; }
	void set_target(CharacterBody3D *p_value) { target = p_value; }
	Ref<RefCounted> get_noise() const { return noise; }
	void set_noise(const Ref<RefCounted> &p_value) { noise = p_value; }
	WaterSplash *get_splash() const { return splash; }
	void set_splash(WaterSplash *p_value) { splash = p_value; }
	WorldAmbience *get_ambience() const { return ambience; }
	void set_ambience(WorldAmbience *p_value) { ambience = p_value; }
	double get_level() const { return level; }
	void set_level(double p_value) { level = p_value; }
	bool get_swimming() const { return swimming; }
	bool get_underwater() const { return underwater; }
};

// The flat world's swimming on a planet: the water level and the current come from the planet (the sea, a river or a lake at the player's spot).
class PlanetSwim : public WorldSwim {
	GDCLASS(PlanetSwim, WorldSwim)

	Object *planet = nullptr;

protected:
	static void _bind_methods();
	double _water_level(CharacterBody3D *p_player) override;
	Vector2 _flow(CharacterBody3D *p_player) override;

public:
	Object *get_planet() const { return planet; }
	void set_planet(Object *p_value) { planet = p_value; }
};

} // namespace godot

VARIANT_ENUM_CAST(godot::WorldWeather::State);

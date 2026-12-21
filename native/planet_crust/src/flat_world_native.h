#pragma once

// Native port of the flat procedural world (systems/world_gen: terrain_noise, eroded_noise, world_rivers, water_calm_map, world_water, terrain_colors,
// terrain_chunk, world_generator, world_scatter, world_structures, world_atmosphere, world_fauna, world_life, world_footprints, campfire, waterfall_mist,
// procedural_world and the levels/procedural_world scripts). The land is a pure function of (x, z) and the seed, so any tile can be built alone on a
// worker thread and neighbours always agree.

#include "mesh_builder_native.h"
#include "planet_support_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/decal.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/gpu_particles3d.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/semaphore.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/thread.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace godot {

class PlantSpecies;
class SpeciesRegistry;
class TerrainNoise;
class WorldRivers;
class Player;

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// The shape of the land

// Terrain that looks eroded, as a pure function of (x, z): fractal value noise where every octave's height is divided by how steep the ground already is.
struct ErodedNoise {
	static constexpr int OCTAVES = 6;
	int64_t seed = 0;
	void init(int64_t p_world_seed);
	double height(double p_x, double p_z, double p_wavelength) const;
	Vector3 noised(double p_x, double p_z, int p_octave) const;
	double corner(int64_t p_ix, int64_t p_iz, int64_t p_octave) const;
};

struct RiverSegment {
	Vector2 a, b;
	double surface_a = 0.0, surface_b = 0.0, width_a = 0.0, width_b = 0.0;
};

struct RiverNear {
	bool found = false;
	double distance = 0.0, surface = 0.0, width = 0.0;
	Vector2 direction;
};

// Rivers that run downhill: each source is followed down the steepest way until it reaches the sea, a hollow, or 1.8 km. Traces are made on first use and kept.
class WorldRivers : public RefCounted {
	GDCLASS(WorldRivers, RefCounted)

public:
	static constexpr double CELL = 512.0;
	static constexpr int REACH = 4;
	static constexpr double STEP = 18.0;
	static constexpr int MAX_STEPS = 100;
	static constexpr double BUCKET = 64.0;
	static constexpr double CHANCE = 0.7;
	static constexpr double DEPTH = 0.7;
	static constexpr double FLOW_SPEED = 1.6;

private:
	TerrainNoise *noise = nullptr; // owned by the noise that made this
	std::mutex lock;
	std::set<std::pair<int, int>> traced;
	std::set<std::pair<int, int>> ensured;
	std::vector<RiverSegment> segments;
	std::map<std::pair<int, int>, std::vector<int>> buckets;

	void ensure(int p_cx, int p_cz);
	void trace(int p_cx, int p_cz);
	void add_segment(const Vector2 &p_a, const Vector2 &p_b, double p_sa, double p_sb, double p_wa, double p_wb);
	RiverNear nearest_locked(double p_x, double p_z);

protected:
	static void _bind_methods();

public:
	void init(TerrainNoise *p_noise) { noise = p_noise; }
	double carve(double p_x, double p_z, double p_h);
	double surface_at(double p_x, double p_z);
	Vector2 flow_at(double p_x, double p_z);
	RiverNear nearest_near(double p_x, double p_z);
	Dictionary nearest(double p_x, double p_z);
	std::vector<RiverSegment> segments_in(const Vector2 &p_origin, double p_size);
	Array segments_array(const Vector2 &p_origin, double p_size);
};

struct LakeInfo {
	bool valid = false;
	Vector2 center;
	double radius = 0.0, level = 0.0;
};

struct LakeSet {
	LakeInfo items[9];
	int count = 0;
};

// The shape of the land: height, and what grows on it. Pure functions of (x, z) and the seed.
class TerrainNoise : public RefCounted {
	GDCLASS(TerrainNoise, RefCounted)

public:
	enum Biome { BEACH, MEADOW, FOREST, ROCKY, SNOW, MARSH, DESERT };
	static constexpr double LAKE_CELL = 320.0;
	static constexpr double LAKE_CHANCE = 0.5;
	static constexpr double RIM = 1.3;
	static constexpr int LAKE_PREPLAN = 16;

private:
	Ref<WorldSettings> settings;
	Ref<FastNoiseLite> continent, hills, ridges, mountain_mask, warp, moisture_noise, heat_noise, detail_noise, dunes, terraces;
	ErodedNoise eroded;
	Ref<WorldRivers> rivers;
	std::vector<LakeInfo> lakes; // the preplanned cells, never written after init
	std::vector<LakeSet> near_lakes;
	std::map<std::pair<int, int>, LakeInfo> late_lakes;
	std::mutex lake_lock;

	static void setup(const Ref<FastNoiseLite> &p_noise, int64_t p_seed, double p_frequency, int p_octaves);
	LakeInfo plan_lake(int p_cx, int p_cz);
	LakeSet gather_lakes(int p_cx, int p_cz);

protected:
	static void _bind_methods();

public:
	static Ref<TerrainNoise> create(const Ref<WorldSettings> &p_settings);
	void init(const Ref<WorldSettings> &p_settings);
	Ref<WorldSettings> get_settings() const { return settings; }
	void set_settings(const Ref<WorldSettings> &p_value) { settings = p_value; }
	Ref<WorldRivers> get_rivers() const { return rivers; }
	void set_rivers(const Ref<WorldRivers> &) {}

	double height(double p_x, double p_z);
	double base_height(double p_x, double p_z);
	double water_level(double p_x, double p_z);
	LakeSet lakes_near(double p_x, double p_z);
	LakeInfo lake_in(int p_cx, int p_cz);
	Dictionary lake_in_dict(const Vector2i &p_cell);
	double slope(double p_x, double p_z, double p_step = 1.5);
	double moisture(double p_x, double p_z);
	double heat(double p_x, double p_z, double p_ground);
	double detail(double p_x, double p_z);
	int biome(double p_x, double p_z, double p_ground, double p_steepness);
	static String biome_name(int p_biome);
};

// What colour each ground facet gets: the biome's palette, a speckle so no two facets match, and rock showing through on steep faces.
class TerrainColors : public RefCounted {
	GDCLASS(TerrainColors, RefCounted)

protected:
	static void _bind_methods() {}

public:
	static Color facet(TerrainNoise &p_noise, double p_x, double p_z, double p_ground, double p_steep);
	static double strata(double p_ground, double p_speckle);
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Water

// How much of the sea's waves the water here should get, as a small map around the player; rebuilt on a worker thread when the player has wandered off.
class WaterCalmMap : public RefCounted {
	GDCLASS(WaterCalmMap, RefCounted)

public:
	static constexpr double CELL = 10.0;
	static constexpr int CELLS = 96;
	static constexpr double REFRESH = 120.0;
	static constexpr double SNAP = 40.0;
	static constexpr double DEEP = 5.0;
	static constexpr int BLUR = 5;
	static constexpr double CALM_MIN = 0.2;
	static constexpr double FULL_DEPTH = 3.0;

private:
	Ref<ShaderMaterial> material;
	Ref<TerrainNoise> terrain;
	double sea_level = 0.0;
	Vector2 middle = Vector2(INFINITY, INFINITY);
	int64_t task = -1;
	PackedByteArray result;
	Vector2 result_middle;
	bool stale = false;
	bool has_map = false;

	static std::vector<float> blur(const std::vector<float> &p_source, bool p_along_row);
	static int at(int p_line, int p_index, bool p_along_row) { return p_along_row ? p_line * CELLS + p_index : p_index * CELLS + p_line; }
	void apply(const PackedByteArray &p_cells, const Vector2 &p_middle);

protected:
	static void _bind_methods();

public:
	~WaterCalmMap();
	static Ref<WaterCalmMap> create(const Ref<ShaderMaterial> &p_material);
	static int cell_count() { return CELLS; }
	static double cell_size() { return CELL; }
	PackedByteArray cells(const Vector2 &p_middle, const Ref<TerrainNoise> &p_ground) const;
	void setup(const Ref<ShaderMaterial> &p_material) { material = p_material; }
	Ref<TerrainNoise> get_terrain() const { return terrain; }
	void set_terrain(const Ref<TerrainNoise> &p_value) { terrain = p_value; }
	double get_sea_level() const { return sea_level; }
	void set_sea_level(double p_value) { sea_level = p_value; }
	void invalidate();
	void update(const Vector2 &p_at);
	void build(const Vector2 &p_middle, const Ref<TerrainNoise> &p_ground);
};

// The sea and the lakes: a faceted plane at sea level that slides along with the player, plus a huge coarse ring just under it out to the horizon.
class WorldWater : public MeshInstance3D {
	GDCLASS(WorldWater, MeshInstance3D)

public:
	static constexpr double SIZE = 900.0;
	static constexpr double FACET = 5.0;
	static constexpr double FAR_SIZE = 6000.0;
	static constexpr double FAR_FACET = 40.0;
	static constexpr double FAR_SINK = 0.4;
	static constexpr double FAR_HOLE = 400.0;
	static constexpr double POND_ROLL = 0.2;
	static constexpr double BIG_LAKE_ROLL = 0.55;
	static constexpr double SMALL_LAKE = 24.0;
	static constexpr double BIG_LAKE = 44.0;

private:
	double level = 0.0;
	Ref<TerrainNoise> noise;
	MeshInstance3D *far_mesh = nullptr;
	Ref<WaterCalmMap> calm;

	static Ref<ArrayMesh> ring(double p_size, double p_facet, double p_hole);

protected:
	static void _bind_methods();

public:
	WorldWater();
	void follow(const Vector3 &p_target);
	double get_level() const { return level; }
	void set_level(double p_value) { level = p_value; }
	Ref<TerrainNoise> get_noise() const { return noise; }
	void set_noise(const Ref<TerrainNoise> &p_value);
	static MeshInstance3D *lake_surface(double p_radius);
	static MeshInstance3D *river_surface(const std::vector<RiverSegment> &p_segments, const Vector2 &p_origin);
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Things standing on the land

// A small fire: flames (particles), a warm light that flickers, and a stone ring.
class Campfire : public Node3D {
	GDCLASS(Campfire, Node3D)

	OmniLight3D *light = nullptr;
	GPUParticles3D *flames = nullptr;
	double time = 0.0;
	double daylight = 1.0;
	double rain = 0.0;

protected:
	static void _bind_methods();

public:
	Campfire();
	void _ready() override;
	void _process(double p_delta) override;
	double get_daylight() const { return daylight; }
	void set_daylight(double p_value) { daylight = p_value; }
	double get_rain() const { return rain; }
	void set_rain(double p_value) { rain = p_value; }
};

// The cloud of spray at the foot of a waterfall.
class WaterfallMist : public GPUParticles3D {
	GDCLASS(WaterfallMist, GPUParticles3D)

protected:
	static void _bind_methods() {}

public:
	WaterfallMist();
};

struct StructurePlan {
	bool valid = false;
	int kind = 0;
	Vector3 position;
	double radius = 0.0, yaw = 0.0;
};

// Cabins, ruined towers, stone circles and camp fires. `plan()` decides, from the tile alone, whether the tile has one and where; `build()` makes it.
class WorldStructures : public RefCounted {
	GDCLASS(WorldStructures, RefCounted)

public:
	enum Kind { CABIN, TOWER, CIRCLE, CAMP };
	static constexpr double CHANCE = 0.1;
	static constexpr double MARGIN = 16.0;

private:
	Ref<MeshBuilder> builder;
	std::vector<std::pair<Transform3D, Vector3>> boxes;

	void box(const Vector3 &p_center, const Vector3 &p_size, const Color &p_color, double p_yaw = 0.0, double p_tilt = 0.0, bool p_collide = true);
	void roof_slab(const Vector3 &p_center, const Vector3 &p_size, double p_roll);
	void cabin(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node);
	void tower(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node);
	void circle(const Ref<RandomNumberGenerator> &p_rng);
	void camp(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node);

protected:
	static void _bind_methods();

public:
	WorldStructures();
	static StructurePlan plan_of(const Vector2i &p_coord, TerrainNoise &p_noise);
	static Dictionary plan(const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise);
	void build_plan(Node3D *p_chunk, const StructurePlan &p_plan, int64_t p_world_seed);
	void build(Node3D *p_chunk, const Dictionary &p_plan, int64_t p_world_seed);
	static String kind_name(int p_kind);
};

// Puts the plants and rocks on one terrain tile; the dice are seeded by the tile, so the same tile always grows the same things.
class WorldScatter : public RefCounted {
	GDCLASS(WorldScatter, RefCounted)

public:
	static constexpr double GRASS_VISIBLE = 110.0;
	static constexpr double ROCK_SPACING = 10.0;
	static constexpr int PLANT_KEY = 100000;
	static constexpr int FAR_KEY = 200000;

private:
	Ref<TerrainNoise> noise;
	Ref<WorldSettings> settings;
	Ref<SpeciesRegistry> species;
	Node3D *chunk = nullptr;
	Vector2i coord;
	Ref<RandomNumberGenerator> rng;
	std::map<int, std::vector<Transform3D>> batches;
	std::map<int, std::vector<Color>> colors;
	std::vector<int> order; // the batch keys in the order they were first used
	StaticBody3D *body = nullptr;
	std::vector<float> heights;
	double grid_step = 2.0;
	int grid_cells = 0;
	StructurePlan clearing;
	double water_here = 0.0;
	std::vector<double> weights;
	double pick_chance = 0.0;
	double wet_here = 0.0;

	typedef std::function<void(double, double, double, int, double)> Place;
	void grid(double p_spacing, const Place &p_place, bool p_with_biome = true);
	void scatter(int p_layer);
	Ref<PlantSpecies> pick(int p_layer, double p_x, double p_z, double p_ground, double p_steep);
	void place_plant(const Ref<PlantSpecies> &p_plant, double p_x, double p_z, double p_ground);
	void rocks();
	void features();
	void add(int p_kind, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint, int p_variant = -1);
	void add_plant(const Ref<PlantSpecies> &p_plant, int p_variant, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint, bool p_far = false);
	void queue(int p_key, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint);
	void add_box(const Vector3 &p_size, const Vector3 &p_at, double p_yaw);
	void add_cylinder(double p_radius, double p_height, const Vector3 &p_at);
	int tree_lod() const;
	void flush(bool p_near);
	void set_grid(const std::vector<float> &p_heights, double p_step);
	double grid_height(double p_x, double p_z) const;
	double grid_slope(double p_x, double p_z) const;

protected:
	static void _bind_methods();

public:
	void populate_far(Node3D *p_chunk, const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, const std::vector<float> &p_heights, double p_step);
	void populate(Node3D *p_chunk, const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, bool p_near, const std::vector<float> &p_heights, double p_step);
	// Where the player is (x, z): a tile builds its trees in the version that suits its distance from here.
	static Vector2 get_focus();
	static void set_focus(const Vector2 &p_value);
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Tiles

class TerrainChunk : public Node3D {
	GDCLASS(TerrainChunk, Node3D)

public:
	static constexpr int FAR_FACTOR = 4;
	static constexpr double SKIRT = 4.0;

private:
	Vector2i coord;
	bool far = false;
	Ref<TerrainNoise> noise;
	Ref<WorldSettings> settings;
	double step = 2.0;
	std::vector<float> padded;
	int cells = 0;

	std::vector<float> sample_heights(int p_cells);
	Vector3 vertex_normal(int p_column, int p_row) const;
	Ref<ArrayMesh> build_mesh(const std::vector<float> &p_heights, int p_cells);
	void skirt(const Ref<MeshBuilder> &p_builder, const std::vector<float> &p_heights, int p_cells);
	void wall(const Ref<MeshBuilder> &p_builder, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_drop, const Color &p_color);
	Color facet_color(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c);
	StaticBody3D *build_collider(const std::vector<float> &p_heights, int p_cells);
	void add_lakes();
	void add_rivers();

protected:
	static void _bind_methods();

public:
	static Ref<ShaderMaterial> ground_material();
	TerrainChunk *build(const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, bool p_near = true);
	Vector2i get_coord() const { return coord; }
	void set_coord(const Vector2i &p_value) { coord = p_value; }
	bool get_far() const { return far; }
	void set_far(bool p_value) { far = p_value; }
};

// The procedural world: keeps terrain tiles built around a target.
class WorldGenerator : public Node3D {
	GDCLASS(WorldGenerator, Node3D)

	struct Job {
		Vector2i coord;
		bool near = true;
		int64_t generation = 0;
	};
	struct Done {
		TerrainChunk *chunk = nullptr;
		int64_t generation = 0;
	};

	Ref<WorldSettings> settings;
	NodePath follow;
	int64_t chunks_per_frame = 1;
	Ref<TerrainNoise> noise;
	Dictionary chunks;
	bool threaded = true;
	ObjectID follow_id;
	Ref<Thread> thread;
	Ref<Semaphore> semaphore;
	std::mutex mutex;
	std::vector<Job> jobs;
	std::vector<Done> done;
	std::set<std::pair<int, int>> pending;
	bool stop = false;
	int64_t generation = 0;

	Vector3 target_position() const;
	bool needs_build(const Vector2i &p_coord, const Vector3 &p_center) const;
	std::vector<Vector2i> wanted(const Vector3 &p_center) const;
	void add_chunk(const Vector2i &p_coord, const Vector3 &p_center);
	void drop_far(const Vector3 &p_center);
	void queue_jobs(const Vector3 &p_center);
	void collect(const Vector3 &p_center);
	void stop_thread();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	~WorldGenerator();
	void _ready() override;
	void _process(double p_delta) override;
	void _exit_tree() override;
	void work();
	void set_target(Node3D *p_target) { follow_id = p_target != nullptr ? p_target->get_instance_id() : ObjectID(); }
	void build_around(const Vector3 &p_center, bool p_with_far = true);
	double ground_height(double p_x, double p_z);
	Vector2i chunk_of(const Vector3 &p_position) const;
	bool is_near(const Vector2i &p_coord, const Vector3 &p_center) const;
	void clear();
	Ref<WorldSettings> get_settings() const { return settings; }
	void set_settings(const Ref<WorldSettings> &p_value) { settings = p_value; }
	NodePath get_follow() const { return follow; }
	void set_follow(const NodePath &p_value) { follow = p_value; }
	int64_t get_chunks_per_frame() const { return chunks_per_frame; }
	void set_chunks_per_frame(int64_t p_value) { chunks_per_frame = p_value; }
	Ref<TerrainNoise> get_noise() const { return noise; }
	void set_noise(const Ref<TerrainNoise> &p_value) { noise = p_value; }
	Dictionary get_chunks() const { return chunks; }
	bool get_threaded() const { return threaded; }
	void set_threaded(bool p_value) { threaded = p_value; }
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Sky and living things

// Sun, sky and fog over the world, with a day that goes round.
class WorldAtmosphere : public Node3D {
	GDCLASS(WorldAtmosphere, Node3D)

public:
	static constexpr double BASE_FOG = 0.0032;
	static constexpr double UNDERWATER_FOG = 0.05;

private:
	double time_of_day = 10.0;
	double day_seconds = 0.0;
	DirectionalLight3D *sun = nullptr;
	DirectionalLight3D *moon = nullptr;
	Ref<Environment> environment;
	Ref<ShaderMaterial> sky_material;
	double overcast = 0.0;
	double flash = 0.0;
	double fog_extra = 0.0;
	double cloud_cover = 0.3;
	double cloud_dark = 0.0;
	double realism = 0.0;
	bool underwater = false;
	Vector3 sun_direction;
	Vector3 moon_direction;
	double moon_lit = 1.0;
	bool sky3d_on = false;
	double night_amount_value = 0.0;
	Node *sky3d = nullptr;
	Ref<Environment> own_environment;
	WorldEnvironment *world_environment = nullptr;
	double sky3d_time = -1.0;

	void enter_sky3d();
	void leave_sky3d();
	void apply();
	void apply_sky3d();

protected:
	static void _bind_methods();

public:
	WorldAtmosphere();
	void _ready() override;
	void _process(double p_delta) override;
	double sun_height() const;
	void use_sky3d(bool p_on);
	double night_amount() const { return night_amount_value; }

#define WAT_FIELD(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	WAT_FIELD(time_of_day, double)
	WAT_FIELD(day_seconds, double)
	WAT_FIELD(overcast, double)
	WAT_FIELD(flash, double)
	WAT_FIELD(fog_extra, double)
	WAT_FIELD(cloud_cover, double)
	WAT_FIELD(cloud_dark, double)
	WAT_FIELD(realism, double)
	WAT_FIELD(underwater, bool)
	WAT_FIELD(sun_direction, Vector3)
	WAT_FIELD(moon_direction, Vector3)
	WAT_FIELD(moon_lit, double)
#undef WAT_FIELD
	DirectionalLight3D *get_sun() const { return sun; }
	DirectionalLight3D *get_moon() const { return moon; }
	Ref<Environment> get_environment() const { return environment; }
	Ref<ShaderMaterial> get_sky_material() const { return sky_material; }
	bool get_sky3d_on() const { return sky3d_on; }
};

// Deer and rabbits that wander the meadows and forests near the player.
class FaunaAnimal : public Node3D {
	GDCLASS(FaunaAnimal, Node3D)

protected:
	static void _bind_methods();

public:
	bool is_deer = true;
	StringName state = "idle";
	double timer = 0.0;
	double heading = 0.0;
	double phase = 0.0;
	std::vector<Node3D *> legs;
	Node3D *body = nullptr;
	bool get_is_deer() const { return is_deer; }
	void set_is_deer(bool p_value) { is_deer = p_value; }
	StringName get_state() const { return state; }
	void set_state(const StringName &p_value) { state = p_value; }
};

class WorldFauna : public Node3D {
	GDCLASS(WorldFauna, Node3D)

public:
	static constexpr int DEER = 9;
	static constexpr int RABBITS = 14;
	static constexpr double NEAR = 55.0;
	static constexpr double FAR = 150.0;
	static constexpr double FLEE_DEER = 25.0;
	static constexpr double FLEE_RABBIT = 11.0;

private:
	Ref<TerrainNoise> noise;
	Ref<WorldSettings> settings;
	std::vector<FaunaAnimal *> animals;
	Ref<RandomNumberGenerator> rng;
	Ref<ArrayMesh> deer_mesh, leg_mesh, rabbit_mesh;

	FaunaAnimal *make_animal(bool p_deer);
	void place(FaunaAnimal *p_animal, const Vector3 &p_target);
	void think(FaunaAnimal *p_animal, const Vector2 &p_away, double p_delta);
	void move(FaunaAnimal *p_animal, double p_delta);
	Ref<ArrayMesh> make_deer();
	Ref<ArrayMesh> make_leg();
	Ref<ArrayMesh> make_rabbit();

protected:
	static void _bind_methods();

public:
	WorldFauna();
	void _ready() override;
	void update(const Vector3 &p_target, double p_daylight, double p_delta);
	Ref<TerrainNoise> get_noise() const { return noise; }
	void set_noise(const Ref<TerrainNoise> &p_value) { noise = p_value; }
	Ref<WorldSettings> get_settings() const { return settings; }
	void set_settings(const Ref<WorldSettings> &p_value) { settings = p_value; }
	Array get_animals() const;
};

// Flocks of birds wheeling high up by day, butterflies over the meadows by day, fireflies drifting by night.
class WorldLife : public Node3D {
	GDCLASS(WorldLife, Node3D)

public:
	static constexpr int BIRD_COUNT = 28;
	static constexpr int BUTTERFLY_COUNT = 36;

private:
	Ref<TerrainNoise> noise;
	double daylight = 1.0;
	double wetness = 0.0;
	Ref<MultiMesh> birds, butterflies;
	GPUParticles3D *fireflies = nullptr;
	std::vector<Vector4> bird_seed;
	std::vector<Vector3> butterfly_state;
	std::vector<double> butterfly_heading;
	double time = 0.0;
	Ref<RandomNumberGenerator> rng;

	void make_birds();
	void make_butterflies();
	void make_fireflies();
	MultiMeshInstance3D *instance(const Ref<MultiMesh> &p_multi, double p_speed, double p_size);
	void move_birds(const Vector3 &p_target);
	void move_butterflies(const Vector3 &p_target, double p_delta);

protected:
	static void _bind_methods();

public:
	WorldLife();
	void _ready() override;
	void update(const Vector3 &p_target, double p_day, double p_rain, double p_delta);
	Ref<TerrainNoise> get_noise() const { return noise; }
	void set_noise(const Ref<TerrainNoise> &p_value) { noise = p_value; }
	double get_daylight() const { return daylight; }
	double get_wetness() const { return wetness; }
};

// Footprints in fresh snow, wet sand or mud: a pool of decals that is reused.
class WorldFootprints : public Node3D {
	GDCLASS(WorldFootprints, Node3D)

public:
	static constexpr int POOL = 60;
	static constexpr double WALK_STRIDE = 0.8;
	static constexpr double RUN_STRIDE = 1.2;
	static constexpr double LIFE = 70.0;

private:
	Ref<TerrainNoise> noise;
	Ref<WorldSettings> settings;
	std::vector<Decal *> decals;
	std::vector<double> ages;
	std::vector<Color> tints;
	int next_slot = 0;
	double distance = 0.0;
	bool left = true;
	Vector3 last;
	Ref<ImageTexture> texture;

	StringName soft_ground(const Vector3 &p_at, double p_snow, double p_wetness);
	void place(CharacterBody3D *p_player, const StringName &p_kind);
	static Ref<ImageTexture> make_texture();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void update(CharacterBody3D *p_player, double p_snow, double p_wetness, double p_delta);
	Ref<TerrainNoise> get_noise() const { return noise; }
	void set_noise(const Ref<TerrainNoise> &p_value) { noise = p_value; }
	Ref<WorldSettings> get_settings() const { return settings; }
	void set_settings(const Ref<WorldSettings> &p_value) { settings = p_value; }
	Array get_decals() const;
	int get_next() const { return next_slot; }
};

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// The whole world

class ProceduralWorld : public Node3D {
	GDCLASS(ProceduralWorld, Node3D)

	Ref<WorldSettings> settings;
	double time_of_day = 10.0;
	double day_seconds = 0.0;
	double autumn = 0.0;
	double realism = 0.0;
	WorldGenerator *generator = nullptr;
	WorldWater *water = nullptr;
	WorldAtmosphere *atmosphere = nullptr;
	WorldWeather *weather = nullptr;
	WorldLife *life = nullptr;
	WorldAmbience *ambience = nullptr;
	WorldSwim *swim = nullptr;
	WorldFauna *fauna = nullptr;
	WaterSplash *splash = nullptr;
	WorldFootprints *footprints = nullptr;
	ObjectID target_id;
	bool detail_on = false;
	Array remesh;
	Array lod_queue;
	double lod_time = 0.0;

	Node3D *target() const { return Object::cast_to<Node3D>(ObjectDB::get_instance(target_id)); }
	Vector3 target_at() const;
	double shore_amount() const;
	void update_tree_lod();
	int wanted_lod(Node3D *p_batch, const Vector2 &p_here) const;
	void update_detail();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void set_target(Node3D *p_target);
	void build_around(const Vector3 &p_center);
	double ground_height(double p_x, double p_z);
	void rebuild();
	Ref<WorldSettings> get_settings() const { return settings; }
	void set_settings(const Ref<WorldSettings> &p_value) { settings = p_value; }
	double get_time_of_day() const { return time_of_day; }
	void set_time_of_day(double p_value) { time_of_day = p_value; }
	double get_day_seconds() const { return day_seconds; }
	void set_day_seconds(double p_value) { day_seconds = p_value; }
	double get_autumn() const { return autumn; }
	void set_autumn(double p_value) { autumn = p_value; }
	double get_realism() const { return realism; }
	void set_realism(double p_value) { realism = p_value; }
	WorldGenerator *get_generator() const { return generator; }
	WorldWater *get_water() const { return water; }
	WorldAtmosphere *get_atmosphere() const { return atmosphere; }
	WorldWeather *get_weather() const { return weather; }
	WorldLife *get_life() const { return life; }
	WorldAmbience *get_ambience() const { return ambience; }
	WorldSwim *get_swim() const { return swim; }
	WorldFauna *get_fauna() const { return fauna; }
	WaterSplash *get_splash() const { return splash; }
	WorldFootprints *get_footprints() const { return footprints; }
};

} // namespace godot

VARIANT_ENUM_CAST(godot::TerrainNoise::Biome);
VARIANT_ENUM_CAST(godot::WorldStructures::Kind);

#include "flat_world_native.h"

#include "flora_meshes_native.h"
#include "plant_species_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/height_map_shape3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

const double kTau = 6.283185307179586476925286766559;

// GDScript's hash(Vector3i(a, b, c)) as the seed of a random number generator.
uint64_t seed_of(int64_t p_a, int64_t p_b, int64_t p_c) {
	return (uint64_t)(int64_t)UtilityFunctions::hash(Vector3i((int32_t)p_a, (int32_t)p_b, (int32_t)p_c));
}

Ref<RandomNumberGenerator> make_rng(uint64_t p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed);
	return rng;
}

inline double ss(double p_from, double p_to, double p_x) {
	return Math::smoothstep(p_from, p_to, p_x);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// ErodedNoise

void ErodedNoise::init(int64_t p_world_seed) {
	seed = (int64_t)((uint64_t)p_world_seed * 7919ull + 13ull);
}

double ErodedNoise::height(double p_x, double p_z, double p_wavelength) const {
	double sum = 0.0;
	double amp = 0.5;
	Vector2 slopes;
	const double scale = 1.0 / p_wavelength;
	double px = p_x * scale;
	double pz = p_z * scale;
	for (int octave = 0; octave < OCTAVES; octave++) {
		const Vector3 n = noised(px, pz, octave);
		slopes += Vector2(n.y, n.z);
		sum += amp * (double)n.x / (1.0 + (double)slopes.dot(slopes));
		amp *= 0.5;
		// turn and double the lattice each octave so the grid never lines up
		const double rx = px * 1.6 - pz * 1.2;
		const double rz = px * 1.2 + pz * 1.6;
		px = rx;
		pz = rz;
	}
	return sum * 2.0;
}

Vector3 ErodedNoise::noised(double p_x, double p_z, int p_octave) const {
	const int64_t ix = (int64_t)Math::floor(p_x);
	const int64_t iz = (int64_t)Math::floor(p_z);
	const double fx = p_x - (double)ix;
	const double fz = p_z - (double)iz;
	const double ux = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0);
	const double uz = fz * fz * fz * (fz * (fz * 6.0 - 15.0) + 10.0);
	const double dux = 30.0 * fx * fx * (fx * (fx - 2.0) + 1.0);
	const double duz = 30.0 * fz * fz * (fz * (fz - 2.0) + 1.0);
	const double a = corner(ix, iz, p_octave);
	const double b = corner(ix + 1, iz, p_octave);
	const double c = corner(ix, iz + 1, p_octave);
	const double d = corner(ix + 1, iz + 1, p_octave);
	const double k = a - b - c + d;
	return Vector3(a + (b - a) * ux + (c - a) * uz + k * ux * uz, dux * ((b - a) + k * uz), duz * ((c - a) + k * ux));
}

// 64 bit integer maths that wraps, like GDScript's.
double ErodedNoise::corner(int64_t p_ix, int64_t p_iz, int64_t p_octave) const {
	uint64_t h = (uint64_t)p_ix * 374761393ull + (uint64_t)p_iz * 668265263ull + (uint64_t)p_octave * 1442695041ull + (uint64_t)seed;
	h = (uint64_t)(((int64_t)h ^ ((int64_t)h >> 13))) * 1274126177ull;
	h = (uint64_t)((int64_t)h ^ ((int64_t)h >> 16));
	return (double)(h & 0xffffull) / 32767.5 - 1.0;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldRivers

void WorldRivers::_bind_methods() {
	ClassDB::bind_method(D_METHOD("carve", "x", "z", "h"), &WorldRivers::carve);
	ClassDB::bind_method(D_METHOD("surface_at", "x", "z"), &WorldRivers::surface_at);
	ClassDB::bind_method(D_METHOD("flow_at", "x", "z"), &WorldRivers::flow_at);
	ClassDB::bind_method(D_METHOD("nearest", "x", "z"), &WorldRivers::nearest);
	ClassDB::bind_method(D_METHOD("segments_in", "origin", "size"), &WorldRivers::segments_array);
}

double WorldRivers::carve(double p_x, double p_z, double p_h) {
	const RiverNear near = nearest_near(p_x, p_z);
	if (!near.found) {
		return p_h;
	}
	const double width = near.width;
	const double distance = near.distance;
	if (distance > width * 2.6) {
		return p_h;
	}
	const double surface = near.surface;
	const double bed = surface - DEPTH;
	const double bank = ss(width, width * 2.6, distance);
	return distance > width ? Math::lerp(bed, std::max(p_h, surface + 0.45), bank) : bed;
}

double WorldRivers::surface_at(double p_x, double p_z) {
	const RiverNear near = nearest_near(p_x, p_z);
	if (near.found && near.distance < near.width) {
		return near.surface;
	}
	return -INFINITY;
}

Vector2 WorldRivers::flow_at(double p_x, double p_z) {
	const RiverNear near = nearest_near(p_x, p_z);
	if (!near.found || near.distance > near.width) {
		return Vector2();
	}
	return near.direction * (real_t)(FLOW_SPEED * CLAMP(near.width / 8.0, 0.4, 1.2));
}

Dictionary WorldRivers::nearest(double p_x, double p_z) {
	const RiverNear near = nearest_near(p_x, p_z);
	Dictionary out;
	if (near.found) {
		out["distance"] = near.distance;
		out["surface"] = near.surface;
		out["width"] = near.width;
		out["direction"] = near.direction;
	}
	return out;
}

RiverNear WorldRivers::nearest_near(double p_x, double p_z) {
	std::lock_guard<std::mutex> guard(lock);
	return nearest_locked(p_x, p_z);
}

RiverNear WorldRivers::nearest_locked(double p_x, double p_z) {
	ensure((int)Math::floor(p_x / CELL), (int)Math::floor(p_z / CELL));
	RiverNear best;
	double best_distance = INFINITY;
	const Vector2 point((real_t)p_x, (real_t)p_z);
	// every segment is filed under all buckets within 40 m of it, so the own bucket is enough
	const auto found = buckets.find({ (int)Math::floor(p_x / BUCKET), (int)Math::floor(p_z / BUCKET) });
	if (found == buckets.end()) {
		return best;
	}
	for (const int index : found->second) {
		const RiverSegment &segment = segments[index];
		const Vector2 &a = segment.a;
		const Vector2 &b = segment.b;
		const double along = CLAMP((double)(point - a).dot(b - a) / std::max((double)(b - a).length_squared(), 0.0001), 0.0, 1.0);
		const double distance = point.distance_to(a.lerp(b, (real_t)along));
		if (distance < best_distance) {
			best_distance = distance;
			best.found = true;
			best.distance = distance;
			best.surface = Math::lerp(segment.surface_a, segment.surface_b, along);
			best.width = Math::lerp(segment.width_a, segment.width_b, along);
			best.direction = (b - a).normalized();
		}
	}
	return best;
}

std::vector<RiverSegment> WorldRivers::segments_in(const Vector2 &p_origin, double p_size) {
	std::lock_guard<std::mutex> guard(lock);
	ensure((int)Math::floor((p_origin.x + p_size * 0.5) / CELL), (int)Math::floor((p_origin.y + p_size * 0.5) / CELL));
	std::vector<RiverSegment> found;
	std::set<int> seen;
	const int z0 = (int)Math::floor(p_origin.y / BUCKET) - 1;
	const int z1 = (int)Math::floor((p_origin.y + p_size) / BUCKET) + 2;
	const int x0 = (int)Math::floor(p_origin.x / BUCKET) - 1;
	const int x1 = (int)Math::floor((p_origin.x + p_size) / BUCKET) + 2;
	for (int bz = z0; bz < z1; bz++) {
		for (int bx = x0; bx < x1; bx++) {
			const auto bucket = buckets.find({ bx, bz });
			if (bucket == buckets.end()) {
				continue;
			}
			for (const int index : bucket->second) {
				if (seen.insert(index).second) {
					found.push_back(segments[index]);
				}
			}
		}
	}
	return found;
}

// The segments as arrays [a, b, surface_a, surface_b, width_a, width_b] (scripts).
Array WorldRivers::segments_array(const Vector2 &p_origin, double p_size) {
	Array out;
	for (const RiverSegment &segment : segments_in(p_origin, p_size)) {
		Array one;
		one.push_back(segment.a);
		one.push_back(segment.b);
		one.push_back(segment.surface_a);
		one.push_back(segment.surface_b);
		one.push_back(segment.width_a);
		one.push_back(segment.width_b);
		out.push_back(one);
	}
	return out;
}

// Called with the lock held: traces every source that could reach the cell.
void WorldRivers::ensure(int p_cx, int p_cz) {
	if (ensured.count({ p_cx, p_cz })) {
		return;
	}
	for (int dz = -REACH; dz <= REACH; dz++) {
		for (int dx = -REACH; dx <= REACH; dx++) {
			const std::pair<int, int> source(p_cx + dx, p_cz + dz);
			if (!traced.count(source)) {
				traced.insert(source);
				trace(source.first, source.second);
			}
		}
	}
	ensured.insert({ p_cx, p_cz });
}

void WorldRivers::trace(int p_cx, int p_cz) {
	const Ref<WorldSettings> &settings = noise->get_settings();
	const Ref<RandomNumberGenerator> rng = make_rng(seed_of(settings->get_world_seed() + 4001, p_cx, p_cz));
	if (rng->randf() > CHANCE) {
		return;
	}
	const double rx = rng->randf_range(0.1, 0.9);
	const double rz = rng->randf_range(0.1, 0.9);
	Vector2 position = (Vector2((real_t)p_cx, (real_t)p_cz) + Vector2((real_t)rx, (real_t)rz)) * (real_t)CELL;
	const double sea = settings->get_sea_level();
	double height = noise->base_height(position.x, position.y);
	if (height < sea + 10.0 || height > sea + 80.0 || position.length() < 60.0) {
		return;
	}
	Vector2 heading;
	double surface = height - 0.4;
	double width = 2.2;
	for (int step = 0; step < MAX_STEPS; step++) {
		// downhill: the slope from three samples, plus a little wander so rivers meander
		const double h1 = noise->base_height(position.x + 8.0, position.y);
		const double h2 = noise->base_height(position.x, position.y + 8.0);
		const Vector2 gradient = Vector2((real_t)(h1 - height), (real_t)(h2 - height)) / (real_t)8.0;
		if (gradient.length() < 0.004 && step > 4) {
			break; // flat: a hollow, the river ends
		}
		const Vector2 down = gradient.length() > 0.0001 ? -gradient.normalized() : heading;
		const Vector2 wander = Vector2(-down.y, down.x) * (real_t)std::sin((double)step * 0.55 + rng->randf() * 0.2) * (real_t)0.35;
		heading = heading != Vector2() ? (heading * (real_t)0.55 + (down + wander) * (real_t)0.45).normalized() : down;
		const Vector2 next = position + heading * (real_t)STEP;
		const double next_height = noise->base_height(next.x, next.y);
		const double next_surface = std::min(surface, next_height - 0.35);
		width = std::min(width + 0.07, 10.0);
		add_segment(position, next, surface, next_surface, width - 0.07, width);
		position = next;
		height = next_height;
		surface = next_surface;
		if (height <= sea + 0.3) {
			break; // reached the sea
		}
	}
}

void WorldRivers::add_segment(const Vector2 &p_a, const Vector2 &p_b, double p_sa, double p_sb, double p_wa, double p_wb) {
	RiverSegment segment;
	segment.a = p_a;
	segment.b = p_b;
	segment.surface_a = p_sa;
	segment.surface_b = p_sb;
	segment.width_a = p_wa;
	segment.width_b = p_wb;
	const int index = (int)segments.size();
	segments.push_back(segment);
	const double margin = 40.0;
	const int lx = (int)Math::floor((std::min(p_a.x, p_b.x) - margin) / BUCKET);
	const int lz = (int)Math::floor((std::min(p_a.y, p_b.y) - margin) / BUCKET);
	const int hx = (int)Math::floor((std::max(p_a.x, p_b.x) + margin) / BUCKET);
	const int hz = (int)Math::floor((std::max(p_a.y, p_b.y) + margin) / BUCKET);
	for (int bz = lz; bz <= hz; bz++) {
		for (int bx = lx; bx <= hx; bx++) {
			buckets[{ bx, bz }].push_back(index);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// TerrainNoise

void TerrainNoise::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_settings"), &TerrainNoise::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &TerrainNoise::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings", PROPERTY_USAGE_NO_EDITOR, "WorldSettings"), "set_settings", "get_settings");
	ClassDB::bind_method(D_METHOD("get_rivers"), &TerrainNoise::get_rivers);
	ClassDB::bind_method(D_METHOD("set_rivers", "value"), &TerrainNoise::set_rivers);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "rivers", PROPERTY_HINT_RESOURCE_TYPE, "WorldRivers", PROPERTY_USAGE_NO_EDITOR, "WorldRivers"), "set_rivers", "get_rivers");
	ClassDB::bind_static_method("TerrainNoise", D_METHOD("create", "settings"), &TerrainNoise::create);
	ClassDB::bind_method(D_METHOD("height", "x", "z"), &TerrainNoise::height);
	ClassDB::bind_method(D_METHOD("base_height", "x", "z"), &TerrainNoise::base_height);
	ClassDB::bind_method(D_METHOD("water_level", "x", "z"), &TerrainNoise::water_level);
	ClassDB::bind_method(D_METHOD("lake_in", "cell"), &TerrainNoise::lake_in_dict);
	ClassDB::bind_method(D_METHOD("slope", "x", "z", "step"), &TerrainNoise::slope, DEFVAL(1.5));
	ClassDB::bind_method(D_METHOD("moisture", "x", "z"), &TerrainNoise::moisture);
	ClassDB::bind_method(D_METHOD("heat", "x", "z", "ground"), &TerrainNoise::heat);
	ClassDB::bind_method(D_METHOD("detail", "x", "z"), &TerrainNoise::detail);
	ClassDB::bind_method(D_METHOD("biome", "x", "z", "ground", "steepness"), &TerrainNoise::biome);
	ClassDB::bind_static_method("TerrainNoise", D_METHOD("biome_name", "biome"), &TerrainNoise::biome_name);
	BIND_ENUM_CONSTANT(BEACH);
	BIND_ENUM_CONSTANT(MEADOW);
	BIND_ENUM_CONSTANT(FOREST);
	BIND_ENUM_CONSTANT(ROCKY);
	BIND_ENUM_CONSTANT(SNOW);
	BIND_ENUM_CONSTANT(MARSH);
	BIND_ENUM_CONSTANT(DESERT);
}

String TerrainNoise::biome_name(int p_biome) {
	static const char *names[] = { "BEACH", "MEADOW", "FOREST", "ROCKY", "SNOW", "MARSH", "DESERT" };
	return p_biome >= 0 && p_biome < 7 ? String(names[p_biome]) : String();
}

Ref<TerrainNoise> TerrainNoise::create(const Ref<WorldSettings> &p_settings) {
	Ref<TerrainNoise> noise;
	noise.instantiate();
	noise->init(p_settings);
	return noise;
}

void TerrainNoise::setup(const Ref<FastNoiseLite> &p_noise, int64_t p_seed, double p_frequency, int p_octaves) {
	p_noise->set_noise_type(FastNoiseLite::TYPE_SIMPLEX_SMOOTH);
	p_noise->set_seed((int32_t)p_seed);
	p_noise->set_frequency(p_frequency);
	p_noise->set_fractal_type(FastNoiseLite::FRACTAL_FBM);
	p_noise->set_fractal_octaves(p_octaves);
}

void TerrainNoise::init(const Ref<WorldSettings> &p_settings) {
	settings = p_settings;
	const int64_t base_seed = settings->get_world_seed();
	for (Ref<FastNoiseLite> *noise : { &continent, &hills, &ridges, &mountain_mask, &warp, &moisture_noise, &heat_noise, &detail_noise, &dunes, &terraces }) {
		noise->instantiate();
	}
	setup(continent, base_seed, 0.0016, 3);
	setup(hills, base_seed + 1, 0.009, 4);
	setup(ridges, base_seed + 2, 0.005, 4);
	ridges->set_fractal_type(FastNoiseLite::FRACTAL_RIDGED);
	setup(mountain_mask, base_seed + 3, 0.0021, 2);
	setup(warp, base_seed + 4, 0.004, 2);
	setup(moisture_noise, base_seed + 5, 0.0032, 3);
	setup(heat_noise, base_seed + 6, 0.0023, 2);
	setup(detail_noise, base_seed + 7, 0.09, 2);
	setup(dunes, base_seed + 8, 0.03, 2);
	dunes->set_fractal_type(FastNoiseLite::FRACTAL_RIDGED);
	setup(terraces, base_seed + 9, 0.0028, 2);
	eroded.init(base_seed);
	rivers.instantiate();
	rivers->init(this);
	const int side = LAKE_PREPLAN * 2 + 1;
	lakes.assign((size_t)side * side, LakeInfo());
	for (int cz = -LAKE_PREPLAN; cz <= LAKE_PREPLAN; cz++) {
		for (int cx = -LAKE_PREPLAN; cx <= LAKE_PREPLAN; cx++) {
			lakes[(size_t)(cz + LAKE_PREPLAN) * side + (cx + LAKE_PREPLAN)] = plan_lake(cx, cz);
		}
	}
	const int near_side = LAKE_PREPLAN * 2 - 1;
	near_lakes.assign((size_t)near_side * near_side, LakeSet());
	for (int cz = -LAKE_PREPLAN + 1; cz < LAKE_PREPLAN; cz++) {
		for (int cx = -LAKE_PREPLAN + 1; cx < LAKE_PREPLAN; cx++) {
			near_lakes[(size_t)(cz + LAKE_PREPLAN - 1) * near_side + (cx + LAKE_PREPLAN - 1)] = gather_lakes(cx, cz);
		}
	}
}

double TerrainNoise::height(double p_x, double p_z) {
	double h = base_height(p_x, p_z);
	const LakeSet near = lakes_near(p_x, p_z);
	for (int index = 0; index < near.count; index++) {
		const LakeInfo &lake = near.items[index];
		const double d = Vector2((real_t)p_x, (real_t)p_z).distance_to(lake.center) / lake.radius;
		if (d > 1.8) {
			continue;
		}
		const double level = lake.level;
		if (d <= 1.05) { // the bowl: deep in the middle, rising to the rim
			h = Math::lerp(level - 3.0, level + RIM, ss(0.35, 1.05, d));
		} else { // outside: the land eases into the rim height (a berm on the downhill side)
			h = Math::lerp(h, std::max(level + RIM, std::min(h, level + RIM + 6.0)), 1.0 - ss(1.05, 1.8, d));
		}
	}
	return rivers->carve(p_x, p_z, h);
}

double TerrainNoise::water_level(double p_x, double p_z) {
	const LakeSet near = lakes_near(p_x, p_z);
	for (int index = 0; index < near.count; index++) {
		const LakeInfo &lake = near.items[index];
		if (Vector2((real_t)p_x, (real_t)p_z).distance_to(lake.center) < lake.radius * 1.02) {
			return lake.level;
		}
	}
	const double river = rivers->surface_at(p_x, p_z);
	return river > -INFINITY ? river : settings->get_sea_level();
}

LakeSet TerrainNoise::lakes_near(double p_x, double p_z) {
	const int cx = (int)Math::floor(p_x / LAKE_CELL);
	const int cz = (int)Math::floor(p_z / LAKE_CELL);
	if (std::abs(cx) < LAKE_PREPLAN && std::abs(cz) < LAKE_PREPLAN) {
		const int side = LAKE_PREPLAN * 2 - 1;
		return near_lakes[(size_t)(cz + LAKE_PREPLAN - 1) * side + (cx + LAKE_PREPLAN - 1)];
	}
	return gather_lakes(cx, cz);
}

LakeSet TerrainNoise::gather_lakes(int p_cx, int p_cz) {
	LakeSet found;
	for (int dz = -1; dz < 2; dz++) {
		for (int dx = -1; dx < 2; dx++) {
			const LakeInfo lake = lake_in(p_cx + dx, p_cz + dz);
			if (lake.valid) {
				found.items[found.count++] = lake;
			}
		}
	}
	return found;
}

LakeInfo TerrainNoise::lake_in(int p_cx, int p_cz) {
	if (std::abs(p_cx) <= LAKE_PREPLAN && std::abs(p_cz) <= LAKE_PREPLAN) {
		const int side = LAKE_PREPLAN * 2 + 1;
		return lakes[(size_t)(p_cz + LAKE_PREPLAN) * side + (p_cx + LAKE_PREPLAN)]; // planned in init, never written again: no lock needed
	}
	std::lock_guard<std::mutex> guard(lake_lock);
	const auto found = late_lakes.find({ p_cx, p_cz });
	if (found != late_lakes.end()) {
		return found->second;
	}
	const LakeInfo lake = plan_lake(p_cx, p_cz);
	late_lakes[{ p_cx, p_cz }] = lake;
	return lake;
}

Dictionary TerrainNoise::lake_in_dict(const Vector2i &p_cell) {
	const LakeInfo lake = lake_in(p_cell.x, p_cell.y);
	Dictionary out;
	if (lake.valid) {
		out["center"] = lake.center;
		out["radius"] = lake.radius;
		out["level"] = lake.level;
	}
	return out;
}

// The lake of a grid cell: a high, fairly level spot, away from the spawn.
LakeInfo TerrainNoise::plan_lake(int p_cx, int p_cz) {
	const Ref<RandomNumberGenerator> rng = make_rng(seed_of(settings->get_world_seed() + 313, p_cx, p_cz));
	LakeInfo none;
	if (rng->randf() > LAKE_CHANCE) {
		return none;
	}
	const double fx = rng->randf_range(0.25, 0.75);
	const double fz = rng->randf_range(0.25, 0.75);
	const Vector2 center = (Vector2((real_t)p_cx, (real_t)p_cz) + Vector2((real_t)fx, (real_t)fz)) * (real_t)LAKE_CELL;
	const double radius = rng->randf_range(24.0, 44.0);
	if (center.length() < 90.0) {
		return none;
	}
	double rim = INFINITY;
	const double middle = base_height(center.x, center.y);
	for (int index = 0; index < 8; index++) { // the lowest point of the shore sets how high the water can stand
		const Vector2 ring = center + Vector2::from_angle((real_t)(kTau * (double)index / 8.0)) * (real_t)radius * (real_t)1.15;
		rim = std::min(rim, base_height(ring.x, ring.y));
	}
	const double level = std::min(middle, rim) - 0.6;
	if (level < settings->get_sea_level() + 4.0 || std::max(middle, rim) - std::min(middle, rim) > 14.0) {
		return none; // not high enough to be a mountain lake, or on a steep slope
	}
	LakeInfo lake;
	lake.valid = true;
	lake.center = center;
	lake.radius = radius;
	lake.level = level;
	return lake;
}

// The ground before lakes are carved.
double TerrainNoise::base_height(double p_x, double p_z) {
	const double warped_x = p_x + warp->get_noise_2d(p_x, p_z) * 60.0;
	const double warped_z = p_z + warp->get_noise_2d(p_x + 311.0, p_z - 97.0) * 60.0;
	const double land = continent->get_noise_2d(warped_x, warped_z); // -1..1, the big shapes
	const double rolling = hills->get_noise_2d(warped_x, warped_z) * 0.22;
	const double mask = ss(-0.12, 0.32, mountain_mask->get_noise_2d(p_x, p_z));
	const double peaks = ridges->get_noise_2d(warped_x, warped_z) * 0.5 + 0.5;
	const double raw = land * 0.55 + rolling + mask * peaks * 0.95 * (0.4 + std::max(land, 0.0));
	const double sea = settings->get_sea_level();
	const double scale = settings->get_height_scale();
	double h = sea + (raw + 0.08) * scale;
	// eroded detail: gullies and spurs, strongest in the mountains, gentle on the plains
	const double relief = Math::lerp(0.12, 1.0, mask) * ss(-2.0, 12.0, h - sea);
	h += eroded.height(p_x, p_z, 520.0) * scale * 0.22 * relief;
	// lakes and sea keep their shore soft, the deep parts are scooped a little
	if (h < sea) {
		h = sea + (h - sea) * 0.7;
	}
	// deserts roll in dunes, rocky country steps up in terraces and mesas
	const double inland = ss(2.0, 8.0, h - sea);
	const double dry = ss(0.5, 0.66, heat_noise->get_noise_2d(p_x, p_z) * 0.7 + 0.5) * (1.0 - ss(0.35, 0.55, moisture(p_x, p_z)));
	h += dry * inland * (dunes->get_noise_2d(p_x, p_z) * 0.5 + 0.5 - 0.4) * 5.0;
	const double steps = ss(0.1, 0.45, terraces->get_noise_2d(p_x, p_z)) * inland;
	const double layer = 7.0;
	const double stepped = (Math::floor(h / layer) + ss(0.3, 0.7, Math::fposmod(h / layer, 1.0))) * layer;
	h = Math::lerp(h, stepped, steps * 0.75);
	// a gentle, walkable area around the origin
	const double spawn = 1.0 - ss(settings->get_spawn_flat_radius() * 0.5, settings->get_spawn_flat_radius() * 2.2, Vector2((real_t)p_x, (real_t)p_z).length());
	return Math::lerp(h, sea + 3.0 + rolling * 6.0, spawn);
}

// Slope of the ground (0 flat .. 1 vertical) from the height around a point.
double TerrainNoise::slope(double p_x, double p_z, double p_step) {
	const double dx = height(p_x + p_step, p_z) - height(p_x - p_step, p_z);
	const double dz = height(p_x, p_z + p_step) - height(p_x, p_z - p_step);
	return CLAMP((double)Vector2((real_t)dx, (real_t)dz).length() / (p_step * 2.0), 0.0, 1.0);
}

double TerrainNoise::moisture(double p_x, double p_z) {
	return CLAMP(moisture_noise->get_noise_2d(p_x, p_z) * 0.9 + 0.5, 0.0, 1.0);
}

double TerrainNoise::heat(double p_x, double p_z, double p_ground) {
	const double warmth = heat_noise->get_noise_2d(p_x, p_z) * 0.7 + 0.5;
	return CLAMP(warmth - std::max(p_ground - settings->get_sea_level(), 0.0) / settings->get_height_scale() * 0.9, 0.0, 1.0);
}

double TerrainNoise::detail(double p_x, double p_z) {
	return detail_noise->get_noise_2d(p_x, p_z) * 0.5 + 0.5;
}

int TerrainNoise::biome(double p_x, double p_z, double p_ground, double p_steepness) {
	const double above = p_ground - water_level(p_x, p_z);
	if (above < 1.4) {
		return moisture(p_x, p_z) < 0.62 ? BEACH : MARSH;
	}
	const double warmth = heat(p_x, p_z, p_ground);
	const double scale = settings->get_height_scale();
	if (above > scale * 0.62 && warmth < 0.55) {
		return SNOW;
	}
	if (p_steepness > 0.62 || above > scale * 0.5) {
		return ROCKY;
	}
	const double wet = moisture(p_x, p_z);
	if (warmth > 0.52 && wet < 0.5) {
		return DESERT;
	}
	return wet > 0.5 ? FOREST : MEADOW;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// TerrainColors

namespace {
const Color SAND(0.84f, 0.76f, 0.54f);
const Color WET_SAND(0.66f, 0.6f, 0.44f);
const Color MEADOW_C(0.42f, 0.62f, 0.26f);
const Color MEADOW_DRY(0.62f, 0.66f, 0.3f);
const Color FOREST_C(0.24f, 0.45f, 0.2f);
const Color FOREST_DARK(0.18f, 0.34f, 0.18f);
const Color MARSH_C(0.36f, 0.45f, 0.3f);
const Color ROCK_C(0.47f, 0.45f, 0.43f);
const Color ROCK_DARK(0.33f, 0.32f, 0.32f);
const Color SNOW_C(0.93f, 0.95f, 0.98f);
const Color DESERT_C(0.8f, 0.62f, 0.36f);
const Color DESERT_RED(0.72f, 0.45f, 0.28f);
const Color ROCK_WARM(0.58f, 0.46f, 0.38f);
const Color DESERT_PALE(0.9f, 0.78f, 0.55f);
} // namespace

Color TerrainColors::facet(TerrainNoise &p_noise, double p_x, double p_z, double p_ground, double p_steep) {
	const int biome = p_noise.biome(p_x, p_z, p_ground, p_steep);
	const double speckle = p_noise.detail(p_x, p_z);
	const double wet = p_noise.moisture(p_x, p_z);
	const Ref<WorldSettings> &settings = p_noise.get_settings();
	Color color;
	switch (biome) {
		case TerrainNoise::BEACH:
			color = WET_SAND.lerp(SAND, (real_t)ss(settings->get_sea_level(), settings->get_sea_level() + 1.4, p_ground));
			break;
		case TerrainNoise::MARSH:
			color = MARSH_C.lerp(WET_SAND, (real_t)(speckle * 0.5));
			break;
		case TerrainNoise::FOREST:
			color = FOREST_DARK.lerp(FOREST_C, (real_t)speckle);
			break;
		case TerrainNoise::ROCKY:
			color = ROCK_DARK.lerp(ROCK_C, (real_t)speckle).lerp(ROCK_WARM, (real_t)strata(p_ground, speckle));
			break;
		case TerrainNoise::SNOW:
			color = SNOW_C.lerp(ROCK_C, (real_t)std::max(p_steep - 0.35, 0.0));
			break;
		case TerrainNoise::DESERT:
			color = DESERT_RED.lerp(DESERT_C, (real_t)speckle).lerp(DESERT_PALE, (real_t)(strata(p_ground, speckle) * 0.6));
			break;
		default:
			color = MEADOW_DRY.lerp(MEADOW_C, (real_t)wet).lerp(MEADOW_C.darkened(0.12f), (real_t)(speckle * 0.4));
			break;
	}
	// steep faces of any biome show the rock under it
	if (biome != TerrainNoise::ROCKY && biome != TerrainNoise::SNOW) {
		color = color.lerp(ROCK_C.lerp(ROCK_DARK, (real_t)speckle), (real_t)ss(0.35, 0.6, p_steep));
	}
	return color;
}

// Bands of colour by height (0..1): the layers of rock and sand you see in cliffs and mesas.
double TerrainColors::strata(double p_ground, double p_speckle) {
	return ss(0.35, 0.65, Math::fposmod(p_ground * 0.37 + p_speckle * 0.15, 1.0));
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WaterCalmMap

void WaterCalmMap::_bind_methods() {
	ClassDB::bind_method(D_METHOD("build", "middle", "ground"), &WaterCalmMap::build);
	ClassDB::bind_static_method("WaterCalmMap", D_METHOD("create", "material"), &WaterCalmMap::create);
	ClassDB::bind_static_method("WaterCalmMap", D_METHOD("cell_count"), &WaterCalmMap::cell_count);
	ClassDB::bind_static_method("WaterCalmMap", D_METHOD("cell_size"), &WaterCalmMap::cell_size);
	ClassDB::bind_method(D_METHOD("cells", "middle", "ground"), &WaterCalmMap::cells);
	ClassDB::bind_method(D_METHOD("get_terrain"), &WaterCalmMap::get_terrain);
	ClassDB::bind_method(D_METHOD("set_terrain", "value"), &WaterCalmMap::set_terrain);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "terrain", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_terrain", "get_terrain");
	ClassDB::bind_method(D_METHOD("get_sea_level"), &WaterCalmMap::get_sea_level);
	ClassDB::bind_method(D_METHOD("set_sea_level", "value"), &WaterCalmMap::set_sea_level);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sea_level"), "set_sea_level", "get_sea_level");
	ClassDB::bind_method(D_METHOD("invalidate"), &WaterCalmMap::invalidate);
	ClassDB::bind_method(D_METHOD("update", "at"), &WaterCalmMap::update);
}

Ref<WaterCalmMap> WaterCalmMap::create(const Ref<ShaderMaterial> &p_material) {
	Ref<WaterCalmMap> map;
	map.instantiate();
	map->setup(p_material);
	return map;
}

WaterCalmMap::~WaterCalmMap() {
	if (task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = -1;
	}
}

void WaterCalmMap::invalidate() {
	middle = Vector2(INFINITY, INFINITY);
	stale = task >= 0; // a build still running is for the old world
	has_map = false;
	material->set_shader_parameter("roll_area", Vector3());
}

void WaterCalmMap::update(const Vector2 &p_at) {
	if (terrain.is_null()) {
		return;
	}
	if (task >= 0) {
		if (WorkerThreadPool::get_singleton()->is_task_completed(task)) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
			task = -1;
			if (!stale) {
				apply(result, result_middle);
			}
			stale = false;
		}
		return;
	}
	if (middle.distance_to(p_at) < REFRESH) {
		return;
	}
	const Vector2 snapped = p_at.snapped(Vector2(1, 1) * (real_t)SNAP);
	middle = snapped;
	if (has_map) {
		task = WorkerThreadPool::get_singleton()->add_task(Callable(this, "build").bind(snapped, terrain));
	} else {
		apply(cells(snapped, terrain), snapped); // the first map is ready before the first frame
	}
}

void WaterCalmMap::build(const Vector2 &p_middle, const Ref<TerrainNoise> &p_ground) {
	result = cells(p_middle, p_ground);
	result_middle = p_middle;
}

void WaterCalmMap::apply(const PackedByteArray &p_cells, const Vector2 &p_middle) {
	has_map = true;
	const Ref<Image> image = Image::create_from_data(CELLS, CELLS, false, Image::FORMAT_R8, p_cells);
	const double half = (double)CELLS * CELL * 0.5;
	material->set_shader_parameter("roll_map", ImageTexture::create_from_image(image));
	material->set_shader_parameter("roll_area", Vector3((real_t)(p_middle.x - half), (real_t)(p_middle.y - half), (real_t)((double)CELLS * CELL)));
}

// One byte per texel (row by row): how much the water there rolls, 0..255.
PackedByteArray WaterCalmMap::cells(const Vector2 &p_middle, const Ref<TerrainNoise> &p_ground) const {
	const Vector2 corner = p_middle - Vector2(1, 1) * (real_t)((double)CELLS * CELL * 0.5);
	std::vector<float> open((size_t)CELLS * CELLS), here((size_t)CELLS * CELLS);
	for (int row = 0; row < CELLS; row++) {
		for (int column = 0; column < CELLS; column++) {
			const double depth = sea_level - p_ground->base_height(corner.x + ((double)column + 0.5) * CELL, corner.y + ((double)row + 0.5) * CELL);
			open[(size_t)row * CELLS + column] = (float)CLAMP(depth / DEEP, 0.0, 1.0);
			here[(size_t)row * CELLS + column] = (float)CLAMP(depth / FULL_DEPTH, 0.0, 1.0);
		}
	}
	const std::vector<float> across = blur(open, true);
	const std::vector<float> blurred = blur(across, false);
	PackedByteArray bytes;
	bytes.resize((int64_t)CELLS * CELLS);
	uint8_t *out = bytes.ptrw();
	for (int index = 0; index < CELLS * CELLS; index++) {
		out[index] = (uint8_t)(int)(255.0 * Math::lerp(CALM_MIN, 1.0, ss(0.3, 0.75, blurred[index])) * here[index]);
	}
	return bytes;
}

// A box blur of BLUR texels along one axis (edges repeat their last texel).
std::vector<float> WaterCalmMap::blur(const std::vector<float> &p_source, bool p_along_row) {
	std::vector<float> out((size_t)CELLS * CELLS);
	const double width = (double)(BLUR * 2 + 1);
	for (int line = 0; line < CELLS; line++) {
		double total = 0.0;
		for (int offset = -BLUR; offset <= BLUR; offset++) {
			total += p_source[at(line, CLAMP(offset, 0, CELLS - 1), p_along_row)];
		}
		for (int index = 0; index < CELLS; index++) {
			out[at(line, index, p_along_row)] = (float)(total / width);
			const int leaving = CLAMP(index - BLUR, 0, CELLS - 1);
			const int entering = CLAMP(index + BLUR + 1, 0, CELLS - 1);
			total += (double)p_source[at(line, entering, p_along_row)] - (double)p_source[at(line, leaving, p_along_row)];
		}
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldWater

namespace {
std::mutex water_materials_lock;
Ref<ShaderMaterial> lake_material;
Ref<ShaderMaterial> river_material;

Ref<Shader> load_shader(const char *p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}
} // namespace

void WorldWater::_bind_methods() {
	ClassDB::bind_method(D_METHOD("follow", "target"), &WorldWater::follow);
	ClassDB::bind_method(D_METHOD("get_level"), &WorldWater::get_level);
	ClassDB::bind_method(D_METHOD("set_level", "value"), &WorldWater::set_level);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "level"), "set_level", "get_level");
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldWater::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldWater::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
}

WorldWater::WorldWater() {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(load_shader("res://shaders/world/water_lowpoly.gdshader"));
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2((real_t)SIZE, (real_t)SIZE));
	plane->set_subdivide_width((int)(SIZE / FACET));
	plane->set_subdivide_depth((int)(SIZE / FACET));
	set_mesh(plane);
	set_material_override(material);
	set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	set_extra_cull_margin(4.0);
	far_mesh = memnew(MeshInstance3D);
	far_mesh->set_mesh(ring(FAR_SIZE, FAR_FACET, FAR_HOLE));
	far_mesh->set_material_override(material);
	far_mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	far_mesh->set_extra_cull_margin(4.0);
	far_mesh->set_as_top_level(true);
	add_child(far_mesh);
	calm.instantiate();
	calm->setup(material);
}

void WorldWater::set_noise(const Ref<TerrainNoise> &p_value) {
	noise = p_value;
	if (calm.is_valid()) {
		calm->set_terrain(p_value);
		calm->set_sea_level(level);
		calm->invalidate();
	}
}

void WorldWater::follow(const Vector3 &p_target) {
	calm->set_sea_level(level);
	set_position(Vector3((real_t)Math::snapped(p_target.x, FACET), (real_t)level, (real_t)Math::snapped(p_target.z, FACET)));
	far_mesh->set_global_position(Vector3((real_t)Math::snapped(p_target.x, FAR_FACET), (real_t)(level - FAR_SINK), (real_t)Math::snapped(p_target.z, FAR_FACET)));
	calm->update(Vector2(p_target.x, p_target.z));
}

// A flat square of facets like the plane, minus the cells of a square hole in the middle. Its centre is a vertex, so the hole follows the facet grid exactly.
Ref<ArrayMesh> WorldWater::ring(double p_size, double p_facet, double p_hole) {
	const int cells = (int)(p_size / p_facet);
	PackedVector3Array vertices;
	PackedVector3Array normals;
	for (int row = 0; row < cells + 1; row++) {
		for (int column = 0; column < cells + 1; column++) {
			vertices.push_back(Vector3((real_t)(-p_size * 0.5 + (double)column * p_facet), 0.0f, (real_t)(-p_size * 0.5 + (double)row * p_facet)));
			normals.push_back(Vector3(0, 1, 0));
		}
	}
	PackedInt32Array indices;
	for (int row = 0; row < cells; row++) {
		for (int column = 0; column < cells; column++) {
			const double middle_x = -p_size * 0.5 + ((double)column + 0.5) * p_facet;
			const double middle_z = -p_size * 0.5 + ((double)row + 0.5) * p_facet;
			if (std::abs(middle_x) < p_hole && std::abs(middle_z) < p_hole) {
				continue;
			}
			const int a = row * (cells + 1) + column;
			const int b = a + 1;
			const int c = a + cells + 1;
			const int d = c + 1;
			for (const int index : { a, b, c, b, d, c }) { // counter clockwise seen from above
				indices.push_back(index);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

// A flat round lake surface at the node's own height (rings of facets, so the water shader can roll waves across it). Small lakes roll less than big ones.
MeshInstance3D *WorldWater::lake_surface(double p_radius) {
	{
		std::lock_guard<std::mutex> guard(water_materials_lock);
		if (lake_material.is_null()) {
			lake_material.instantiate();
			lake_material->set_shader(load_shader("res://shaders/world/water_lowpoly.gdshader"));
		}
	}
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const int rings = 7;
	const int segments = 28;
	const Color white((real_t)Math::lerp(POND_ROLL, BIG_LAKE_ROLL, CLAMP((p_radius - SMALL_LAKE) / (BIG_LAKE - SMALL_LAKE), 0.0, 1.0)), 1.0f, 1.0f, 1.0f);
	for (int ring_index = 0; ring_index < rings; ring_index++) {
		const double inner = p_radius * (double)ring_index / (double)rings;
		const double outer = p_radius * (double)(ring_index + 1) / (double)rings;
		for (int index = 0; index < segments; index++) {
			const double a0 = kTau * (double)index / (double)segments;
			const double a1 = kTau * (double)(index + 1) / (double)segments;
			const Vector3 p00((real_t)(std::cos(a0) * inner), 0.0f, (real_t)(std::sin(a0) * inner));
			const Vector3 p01((real_t)(std::cos(a1) * inner), 0.0f, (real_t)(std::sin(a1) * inner));
			const Vector3 p10((real_t)(std::cos(a0) * outer), 0.0f, (real_t)(std::sin(a0) * outer));
			const Vector3 p11((real_t)(std::cos(a1) * outer), 0.0f, (real_t)(std::sin(a1) * outer));
			builder->add_tri(p00, p01, p10, white);
			builder->add_tri(p10, p01, p11, white);
		}
	}
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(builder->commit());
	instance->set_material_override(lake_material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

// The water of every river segment in a tile: flat strips following the current, at each segment's own surface height. The mesh is in tile space.
MeshInstance3D *WorldWater::river_surface(const std::vector<RiverSegment> &p_segments, const Vector2 &p_origin) {
	if (p_segments.empty()) {
		return nullptr;
	}
	{
		std::lock_guard<std::mutex> guard(water_materials_lock);
		if (river_material.is_null()) {
			river_material.instantiate();
			river_material->set_shader(load_shader("res://shaders/world/river_lowpoly.gdshader"));
		}
	}
	Ref<MeshBuilder> builder;
	builder.instantiate();
	for (const RiverSegment &segment : p_segments) {
		const Vector2 &a = segment.a;
		const Vector2 &b = segment.b;
		const Vector2 along = (b - a).normalized();
		const Vector2 side(-along.y, along.x);
		// the third channel is how steeply the water falls here (rapids, cascades)
		const double fall = CLAMP((segment.surface_a - segment.surface_b) / std::max((double)a.distance_to(b), 1.0) * 3.0, 0.0, 1.0);
		const Color tint(along.x * 0.5f + 0.5f, along.y * 0.5f + 0.5f, (real_t)fall, 1.0f);
		const real_t wa = (real_t)(segment.width_a * 1.05);
		const real_t wb = (real_t)(segment.width_b * 1.05);
		const Vector2 a0 = a - along * 2.0f; // a little overlap hides the cracks at the bends
		const Vector2 b0 = b + along * 2.0f;
		const Vector3 la(a0.x - p_origin.x - side.x * wa, (real_t)segment.surface_a, a0.y - p_origin.y - side.y * wa);
		const Vector3 ra(a0.x - p_origin.x + side.x * wa, (real_t)segment.surface_a, a0.y - p_origin.y + side.y * wa);
		const Vector3 lb(b0.x - p_origin.x - side.x * wb, (real_t)segment.surface_b, b0.y - p_origin.y - side.y * wb);
		const Vector3 rb(b0.x - p_origin.x + side.x * wb, (real_t)segment.surface_b, b0.y - p_origin.y + side.y * wb);
		builder->add_tri(la, ra, lb, tint);
		builder->add_tri(lb, ra, rb, tint);
	}
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(builder->commit());
	instance->set_material_override(river_material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// TerrainChunk

namespace {
std::mutex ground_lock;
Ref<ShaderMaterial> ground_mat;
} // namespace

void TerrainChunk::_bind_methods() {
	ClassDB::bind_static_method("TerrainChunk", D_METHOD("ground_material"), &TerrainChunk::ground_material);
	ClassDB::bind_method(D_METHOD("build", "chunk_coord", "noise", "near"), &TerrainChunk::build, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_coord"), &TerrainChunk::get_coord);
	ClassDB::bind_method(D_METHOD("set_coord", "value"), &TerrainChunk::set_coord);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "coord"), "set_coord", "get_coord");
	ClassDB::bind_method(D_METHOD("get_far"), &TerrainChunk::get_far);
	ClassDB::bind_method(D_METHOD("set_far", "value"), &TerrainChunk::set_far);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far"), "set_far", "get_far");
}

// The ground shader material (made once, shared by every tile).
Ref<ShaderMaterial> TerrainChunk::ground_material() {
	std::lock_guard<std::mutex> guard(ground_lock);
	if (ground_mat.is_null()) {
		ground_mat.instantiate();
		ground_mat->set_shader(load_shader("res://shaders/world/ground_lowpoly.gdshader"));
	}
	return ground_mat;
}

TerrainChunk *TerrainChunk::build(const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, bool p_near) {
	coord = p_coord;
	far = !p_near;
	noise = p_noise;
	settings = p_noise->get_settings();
	step = settings->get_cell_size() * (p_near ? 1.0 : (double)FAR_FACTOR);
	set_name(String(p_near ? "Chunk_" : "Far_") + String::num_int64(coord.x) + String("_") + String::num_int64(coord.y));
	set_position(Vector3((real_t)coord.x, 0.0f, (real_t)coord.y) * (real_t)settings->get_chunk_size());
	cells = (int)Math::round(settings->get_chunk_size() / step);
	const std::vector<float> heights = sample_heights(cells);
	MeshInstance3D *mesh_instance = memnew(MeshInstance3D);
	mesh_instance->set_mesh(build_mesh(heights, cells));
	mesh_instance->set_material_override(ground_material());
	if (far) {
		mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	}
	add_child(mesh_instance);
	add_lakes();
	if (p_near) {
		add_rivers(); // far tiles are too coarse for a channel a few metres wide
		add_child(build_collider(heights, cells));
		Ref<WorldScatter> scatter;
		scatter.instantiate();
		scatter->populate(this, coord, noise, true, heights, step);
		const StructurePlan plan = WorldStructures::plan_of(coord, *noise.ptr());
		if (plan.valid) {
			Ref<WorldStructures> structures;
			structures.instantiate();
			structures->build_plan(this, plan, settings->get_world_seed());
		}
	} else {
		Ref<WorldScatter> scatter;
		scatter.instantiate();
		scatter->populate_far(this, coord, noise, heights, step);
	}
	return this;
}

// (cells + 1)^2 heights, row by row along z (and the padded copy kept for the normals).
std::vector<float> TerrainChunk::sample_heights(int p_cells) {
	const int side = p_cells + 3;
	padded.assign((size_t)side * side, 0.0f);
	const Vector3 here = get_position();
	for (int row = 0; row < side; row++) {
		for (int column = 0; column < side; column++) {
			padded[(size_t)row * side + column] = (float)noise->height((double)here.x + (double)(column - 1) * step, (double)here.z + (double)(row - 1) * step);
		}
	}
	std::vector<float> heights((size_t)(p_cells + 1) * (p_cells + 1));
	for (int row = 0; row < p_cells + 1; row++) {
		for (int column = 0; column < p_cells + 1; column++) {
			heights[(size_t)row * (p_cells + 1) + column] = padded[(size_t)(row + 1) * side + column + 1];
		}
	}
	return heights;
}

// The smooth normal of the grid point (column, row), from the padded heights around it.
Vector3 TerrainChunk::vertex_normal(int p_column, int p_row) const {
	const int side = cells + 3;
	const double left = padded[(size_t)(p_row + 1) * side + p_column];
	const double right = padded[(size_t)(p_row + 1) * side + p_column + 2];
	const double up = padded[(size_t)p_row * side + p_column + 1];
	const double down = padded[(size_t)(p_row + 2) * side + p_column + 1];
	return Vector3((real_t)(left - right), (real_t)(2.0 * step), (real_t)(up - down)).normalized();
}

Ref<ArrayMesh> TerrainChunk::build_mesh(const std::vector<float> &p_heights, int p_cells) {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const int stride = p_cells + 1;
	const Vector3 here = get_position();
	// per grid point: the smooth normal and the palette colour there (once, not per triangle)
	std::vector<Vector3> normals;
	std::vector<Color> smooth;
	normals.reserve((size_t)stride * stride);
	smooth.reserve((size_t)stride * stride);
	for (int row = 0; row < stride; row++) {
		for (int column = 0; column < stride; column++) {
			const Vector3 normal = vertex_normal(column, row);
			normals.push_back(normal);
			smooth.push_back(TerrainColors::facet(*noise.ptr(), (double)here.x + (double)column * step, (double)here.z + (double)row * step,
					p_heights[(size_t)row * stride + column], 1.0 - (double)normal.y));
		}
	}
	for (int row = 0; row < p_cells; row++) {
		for (int column = 0; column < p_cells; column++) {
			const int i00 = row * stride + column;
			const int i10 = i00 + 1;
			const int i01 = i00 + stride;
			const int i11 = i01 + 1;
			const double x0 = (double)column * step;
			const double z0 = (double)row * step;
			const Vector3 p00((real_t)x0, p_heights[i00], (real_t)z0);
			const Vector3 p10((real_t)(x0 + step), p_heights[i10], (real_t)z0);
			const Vector3 p01((real_t)x0, p_heights[i01], (real_t)(z0 + step));
			const Vector3 p11((real_t)(x0 + step), p_heights[i11], (real_t)(z0 + step));
			// Every cell is split along p10-p01, because that is how the physics heightmap (HeightMapShape3D) splits it. A mesh that picked its own diagonal per
			// cell showed the ground 10-40 cm away from the ground the feet and the capsule stand on.
			const int t0[3] = { i00, i01, i10 };
			const Vector3 n0[3] = { normals[t0[0]], normals[t0[1]], normals[t0[2]] };
			const Color c0[3] = { smooth[t0[0]], smooth[t0[1]], smooth[t0[2]] };
			builder->add_tri_smooth_n(p00, p01, p10, facet_color(p00, p01, p10), n0, c0);
			const int t1[3] = { i10, i01, i11 };
			const Vector3 n1[3] = { normals[t1[0]], normals[t1[1]], normals[t1[2]] };
			const Color c1[3] = { smooth[t1[0]], smooth[t1[1]], smooth[t1[2]] };
			builder->add_tri_smooth_n(p10, p01, p11, facet_color(p10, p01, p11), n1, c1);
		}
	}
	if (far) {
		skirt(builder, p_heights, p_cells);
	}
	return builder->commit();
}

// Walls hanging under the four edges of a far tile.
void TerrainChunk::skirt(const Ref<MeshBuilder> &p_builder, const std::vector<float> &p_heights, int p_cells) {
	const int stride = p_cells + 1;
	const Vector3 drop(0.0f, (real_t)-SKIRT, 0.0f);
	const real_t length = (real_t)(step * (double)p_cells);
	const Vector3 here = get_position();
	for (int index = 0; index < p_cells; index++) {
		const real_t along = (real_t)((double)index * step);
		const real_t next = (real_t)((double)along + step);
		const Color color = TerrainColors::facet(*noise.ptr(), (double)here.x + (double)along, (double)here.z, p_heights[index], 0.3);
		// north (z = 0), then south, west and east; every wall faces away from the tile
		Vector3 a(along, p_heights[index], 0.0f);
		Vector3 b(next, p_heights[index + 1], 0.0f);
		wall(p_builder, b, a, drop, color);
		a = Vector3(along, p_heights[(size_t)p_cells * stride + index], length);
		b = Vector3(next, p_heights[(size_t)p_cells * stride + index + 1], length);
		wall(p_builder, a, b, drop, color);
		a = Vector3(0.0f, p_heights[(size_t)index * stride], along);
		b = Vector3(0.0f, p_heights[(size_t)(index + 1) * stride], next);
		wall(p_builder, a, b, drop, color);
		a = Vector3(length, p_heights[(size_t)index * stride + p_cells], along);
		b = Vector3(length, p_heights[(size_t)(index + 1) * stride + p_cells], next);
		wall(p_builder, b, a, drop, color);
	}
}

void TerrainChunk::wall(const Ref<MeshBuilder> &p_builder, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_drop, const Color &p_color) {
	const Vector3 normal = (p_b - p_a).cross(p_drop).normalized();
	const Vector3 normals[3] = { normal, normal, normal };
	const Color colors[3] = { p_color, p_color, p_color };
	p_builder->add_tri_smooth_n(p_a, p_b, p_b + p_drop, p_color, normals, colors);
	p_builder->add_tri_smooth_n(p_a, p_b + p_drop, p_a + p_drop, p_color, normals, colors);
}

Color TerrainChunk::facet_color(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	const Vector3 middle = (p_a + p_b + p_c) / (real_t)3.0;
	const Vector3 normal = (p_b - p_a).cross(p_c - p_a).normalized();
	const Vector3 here = get_position();
	return TerrainColors::facet(*noise.ptr(), (double)here.x + (double)middle.x, (double)here.z + (double)middle.z, middle.y, 1.0 - std::abs((double)normal.y));
}

StaticBody3D *TerrainChunk::build_collider(const std::vector<float> &p_heights, int p_cells) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	Ref<HeightMapShape3D> shape;
	shape.instantiate();
	shape->set_map_width(p_cells + 1);
	shape->set_map_depth(p_cells + 1);
	PackedFloat32Array data;
	data.resize((int64_t)p_heights.size());
	float *out = data.ptrw();
	for (size_t index = 0; index < p_heights.size(); index++) {
		out[index] = p_heights[index];
	}
	shape->set("map_data", data); // float32 or float64 array, whichever build (double precision)
	CollisionShape3D *collision = memnew(CollisionShape3D);
	collision->set_shape(shape);
	body->add_child(collision);
	// the shape is centred on its node and spaced one unit per sample
	body->set_scale(Vector3((real_t)step, 1.0f, (real_t)step));
	body->set_position(Vector3((real_t)(settings->get_chunk_size() * 0.5), 0.0f, (real_t)(settings->get_chunk_size() * 0.5)));
	return body;
}

// The water of every lake whose middle lies in this tile (a lake may reach over the tile border).
void TerrainChunk::add_lakes() {
	const Vector3 here = get_position();
	const int cell_x = (int)Math::floor((double)here.x / TerrainNoise::LAKE_CELL);
	const int cell_z = (int)Math::floor((double)here.z / TerrainNoise::LAKE_CELL);
	const double size = settings->get_chunk_size();
	for (int dz = -1; dz < 2; dz++) {
		for (int dx = -1; dx < 2; dx++) {
			const LakeInfo lake = noise->lake_in(cell_x + dx, cell_z + dz);
			if (!lake.valid) {
				continue;
			}
			const Vector2 center = lake.center;
			if (center.x < here.x || center.x >= here.x + size || center.y < here.z || center.y >= here.z + size) {
				continue;
			}
			MeshInstance3D *surface = WorldWater::lake_surface(lake.radius * 1.02);
			surface->set_position(Vector3(center.x - here.x, (real_t)lake.level, center.y - here.z));
			add_child(surface);
		}
	}
}

// The river water running through this tile (flat strips under the carved channels).
void TerrainChunk::add_rivers() {
	const Vector3 here = get_position();
	const Vector2 origin(here.x, here.z);
	const double size = settings->get_chunk_size();
	const std::vector<RiverSegment> segments = noise->get_rivers()->segments_in(origin, size);
	MeshInstance3D *surface = WorldWater::river_surface(segments, origin);
	if (surface == nullptr) {
		return;
	}
	add_child(surface);
	for (const RiverSegment &segment : segments) {
		const double drop = segment.surface_a - segment.surface_b;
		const Vector2 middle = segment.a.lerp(segment.b, 0.5f);
		if (drop > 2.2 && middle.x >= origin.x && middle.x < origin.x + size && middle.y >= origin.y && middle.y < origin.y + size) {
			WaterfallMist *mist = memnew(WaterfallMist);
			mist->set_position(Vector3(middle.x - origin.x, (real_t)(segment.surface_b + 0.8), middle.y - origin.y));
			add_child(mist);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldGenerator

void WorldGenerator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_settings"), &WorldGenerator::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &WorldGenerator::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings"), "set_settings", "get_settings");
	ClassDB::bind_method(D_METHOD("get_follow"), &WorldGenerator::get_follow);
	ClassDB::bind_method(D_METHOD("set_follow", "value"), &WorldGenerator::set_follow);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "follow"), "set_follow", "get_follow");
	ClassDB::bind_method(D_METHOD("get_chunks_per_frame"), &WorldGenerator::get_chunks_per_frame);
	ClassDB::bind_method(D_METHOD("set_chunks_per_frame", "value"), &WorldGenerator::set_chunks_per_frame);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "chunks_per_frame"), "set_chunks_per_frame", "get_chunks_per_frame");
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldGenerator::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldGenerator::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
	ClassDB::bind_method(D_METHOD("get_chunks"), &WorldGenerator::get_chunks);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "chunks", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "", "get_chunks");
	ClassDB::bind_method(D_METHOD("get_threaded"), &WorldGenerator::get_threaded);
	ClassDB::bind_method(D_METHOD("set_threaded", "value"), &WorldGenerator::set_threaded);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "threaded", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_threaded", "get_threaded");
	ClassDB::bind_method(D_METHOD("work"), &WorldGenerator::work);
	ClassDB::bind_method(D_METHOD("set_target", "target"), &WorldGenerator::set_target);
	ClassDB::bind_method(D_METHOD("build_around", "center", "with_far"), &WorldGenerator::build_around, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("ground_height", "x", "z"), &WorldGenerator::ground_height);
	ClassDB::bind_method(D_METHOD("chunk_of", "world_position"), &WorldGenerator::chunk_of);
	ClassDB::bind_method(D_METHOD("clear"), &WorldGenerator::clear);
}

void WorldGenerator::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE) {
		stop_thread();
	}
}

WorldGenerator::~WorldGenerator() {}

void WorldGenerator::_ready() {
	if (settings.is_null()) {
		settings.instantiate();
	}
	noise = TerrainNoise::create(settings);
	if (!follow.is_empty()) {
		Node3D *node = Object::cast_to<Node3D>(get_node_or_null(follow));
		if (node != nullptr) {
			follow_id = node->get_instance_id();
		}
	}
	if (threaded && DisplayServer::get_singleton()->get_name() != "headless") {
		semaphore.instantiate();
		thread.instantiate();
		thread->start(Callable(this, "work"));
	}
}

Vector3 WorldGenerator::target_position() const {
	Node3D *node = Object::cast_to<Node3D>(ObjectDB::get_instance(follow_id));
	return node != nullptr ? node->get_global_position() : Vector3();
}

void WorldGenerator::_process(double) {
	const Vector3 center = target_position();
	if (thread.is_valid()) {
		queue_jobs(center);
		collect(center);
	} else {
		int built = 0;
		for (const Vector2i &coord : wanted(center)) {
			if (!needs_build(coord, center)) {
				continue;
			}
			add_chunk(coord, center);
			built++;
			if (built >= chunks_per_frame) {
				break;
			}
		}
	}
	drop_far(center);
}

// Builds the fine tiles around the centre (and, with `with_far`, the horizon too) now: labs and tests, no waiting for the frames.
void WorldGenerator::build_around(const Vector3 &p_center, bool p_with_far) {
	if (noise.is_null()) {
		_ready();
	}
	for (const Vector2i &coord : wanted(p_center)) {
		if (needs_build(coord, p_center) && (p_with_far || is_near(coord, p_center))) {
			add_chunk(coord, p_center);
		}
	}
}

double WorldGenerator::ground_height(double p_x, double p_z) {
	return noise->height(p_x, p_z);
}

Vector2i WorldGenerator::chunk_of(const Vector3 &p_position) const {
	const double size = settings->get_chunk_size();
	return Vector2i((int32_t)Math::floor((double)p_position.x / size), (int32_t)Math::floor((double)p_position.z / size));
}

bool WorldGenerator::is_near(const Vector2i &p_coord, const Vector3 &p_center) const {
	const int64_t radius = settings->get_view_chunks();
	const Vector2i d = p_coord - chunk_of(p_center);
	return (int64_t)d.x * d.x + (int64_t)d.y * d.y <= radius * radius + 1;
}

// A tile is missing, or is a far tile that has come within the fine radius.
bool WorldGenerator::needs_build(const Vector2i &p_coord, const Vector3 &p_center) const {
	if (!chunks.has(p_coord)) {
		return true;
	}
	const TerrainChunk *chunk = Object::cast_to<TerrainChunk>((Object *)chunks[p_coord]);
	return chunk != nullptr && chunk->get_far() && is_near(p_coord, p_center);
}

// The chunks that should exist out to the horizon, nearest first.
std::vector<Vector2i> WorldGenerator::wanted(const Vector3 &p_center) const {
	const Vector2i middle = chunk_of(p_center);
	std::vector<Vector2i> out;
	const int radius = (int)settings->get_far_chunks();
	for (int dz = -radius; dz <= radius; dz++) {
		for (int dx = -radius; dx <= radius; dx++) {
			if (dx * dx + dz * dz <= radius * radius + 1) {
				out.push_back(middle + Vector2i(dx, dz));
			}
		}
	}
	std::stable_sort(out.begin(), out.end(), [&](const Vector2i &a, const Vector2i &b) {
		const Vector2i da = a - middle;
		const Vector2i db = b - middle;
		return da.x * da.x + da.y * da.y < db.x * db.x + db.y * db.y;
	});
	return out;
}

void WorldGenerator::add_chunk(const Vector2i &p_coord, const Vector3 &p_center) {
	if (chunks.has(p_coord)) {
		Node *old = Object::cast_to<Node>((Object *)chunks[p_coord]);
		if (old != nullptr) {
			old->queue_free();
		}
	}
	TerrainChunk *chunk = memnew(TerrainChunk);
	chunk->build(p_coord, noise, is_near(p_coord, p_center));
	add_child(chunk);
	chunks[p_coord] = chunk;
}

void WorldGenerator::drop_far(const Vector3 &p_center) {
	const Vector2i middle = chunk_of(p_center);
	const int limit = (int)settings->get_far_chunks() + 2;
	const Array keys = chunks.keys();
	for (int index = 0; index < keys.size(); index++) {
		const Vector2i coord = keys[index];
		if (std::abs(coord.x - middle.x) > limit || std::abs(coord.y - middle.y) > limit) {
			Node *old = Object::cast_to<Node>((Object *)chunks[coord]);
			if (old != nullptr) {
				old->queue_free();
			}
			chunks.erase(coord);
		}
	}
}

// Removes every tile (the world is rebuilt around the target by `_process`).
void WorldGenerator::clear() {
	const Array values = chunks.values();
	for (int index = 0; index < values.size(); index++) {
		Node *chunk = Object::cast_to<Node>((Object *)values[index]);
		if (chunk != nullptr) {
			chunk->queue_free();
		}
	}
	chunks.clear();
	generation++;
	pending.clear();
	std::lock_guard<std::mutex> guard(mutex);
	jobs.clear();
}

void WorldGenerator::stop_thread() {
	if (thread.is_null()) {
		return;
	}
	{
		std::lock_guard<std::mutex> guard(mutex);
		stop = true;
	}
	semaphore->post();
	thread->wait_to_finish();
	thread.unref();
	std::lock_guard<std::mutex> guard(mutex);
	for (const Done &item : done) {
		memdelete(item.chunk);
	}
	done.clear();
}

void WorldGenerator::_exit_tree() {
	stop_thread();
}

// Hands the nearest missing tiles to the worker (a few ahead, never a long line of stale ones).
void WorldGenerator::queue_jobs(const Vector3 &p_center) {
	size_t queued = 0;
	{
		std::lock_guard<std::mutex> guard(mutex);
		queued = jobs.size();
	}
	for (const Vector2i &coord : wanted(p_center)) {
		if (queued >= 6) {
			break;
		}
		if (pending.count({ coord.x, coord.y }) || !needs_build(coord, p_center)) {
			continue;
		}
		pending.insert({ coord.x, coord.y });
		{
			std::lock_guard<std::mutex> guard(mutex);
			Job job;
			job.coord = coord;
			job.near = is_near(coord, p_center);
			job.generation = generation;
			jobs.push_back(job);
		}
		semaphore->post();
		queued++;
	}
}

// Adds the tiles the worker finished (a few a frame), unless they went out of range meanwhile.
void WorldGenerator::collect(const Vector3 &p_center) {
	int64_t added = 0;
	while (added < chunks_per_frame) {
		Done item;
		{
			std::lock_guard<std::mutex> guard(mutex);
			if (done.empty()) {
				return;
			}
			item = done.front();
			done.erase(done.begin());
		}
		TerrainChunk *chunk = item.chunk;
		const Vector2i coord = chunk->get_coord();
		pending.erase({ coord.x, coord.y });
		const Vector2i middle = chunk_of(p_center);
		const int64_t far = settings->get_far_chunks();
		const Vector2i d = coord - middle;
		if (item.generation != generation || (int64_t)d.x * d.x + (int64_t)d.y * d.y > far * far + 4) {
			memdelete(chunk);
			continue;
		}
		if (chunks.has(coord)) {
			Node *old = Object::cast_to<Node>((Object *)chunks[coord]);
			if (old != nullptr) {
				old->queue_free();
			}
		}
		add_child(chunk);
		chunks[coord] = chunk;
		added++;
	}
}

void WorldGenerator::work() {
	while (true) {
		semaphore->wait();
		bool stopping = false;
		bool have = false;
		Job job;
		{
			std::lock_guard<std::mutex> guard(mutex);
			stopping = stop;
			if (!jobs.empty()) {
				job = jobs.front();
				jobs.erase(jobs.begin());
				have = true;
			}
		}
		if (stopping) {
			return;
		}
		if (!have) {
			continue;
		}
		TerrainChunk *chunk = memnew(TerrainChunk);
		chunk->build(job.coord, noise, job.near);
		Done item;
		item.chunk = chunk;
		item.generation = job.generation;
		std::lock_guard<std::mutex> guard(mutex);
		done.push_back(item);
	}
}

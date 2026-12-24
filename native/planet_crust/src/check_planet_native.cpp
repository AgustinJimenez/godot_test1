// The planet probes that sample the ground and the plants: heights, walls, stones, plant counts, golden numbers.
#include "check_planet_native.h"

#include "plant_species_native.h"
#include "planet_noise_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

const Vector3 UP(0.0, 1.0, 0.0);

String argument(const String &p_name, const String &p_default) {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	String found = p_default;
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with(p_name)) {
			found = args[i].trim_prefix(p_name);
		}
	}
	return found;
}

Ref<PlanetNoise> earth(double p_scale, int64_t p_seed) {
	Ref<PlanetSettings> settings = PlanetSettings::earth(p_scale);
	settings->world_seed = p_seed;
	return PlanetNoise::create(settings);
}

Ref<RandomNumberGenerator> dice(uint64_t p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed);
	return rng;
}

Vector3 random_direction(const Ref<RandomNumberGenerator> &p_rng) {
	const double x = p_rng->randfn(); // (in this order: the arguments of a call are not ordered in C++)
	const double y = p_rng->randfn();
	const double z = p_rng->randfn();
	return Vector3(x, y, z).normalized();
}

double height_of(const Ref<PlanetNoise> &p_noise, const Vector3 &p_dir) {
	return p_noise->height(p_dir.x, p_dir.y, p_dir.z);
}

// `p_k` steps of `p_step` along `p_along` from a direction
Vector3 stepped(const Vector3 &p_dir, const Vector3 &p_along, int p_k, double p_step) {
	return (p_dir + p_along * (real_t)p_k * (real_t)p_step).normalized();
}

// The plants of one flat tile of `size` metres whose first corner is `offset` tiles from `dir`.
Dictionary scatter_tile(const Ref<PlanetNoise> &p_noise, const Vector3 &p_dir, double p_ground, int p_key, double p_offset_x, double p_offset_z, int p_cells, double p_size) {
	const Vector3 e1 = p_dir.cross(UP).normalized();
	const Vector3 e3 = e1.cross(p_dir).normalized();
	const int side = p_cells + 3;
	PackedVector3Array positions, dirs;
	PackedFloat32Array heights;
	for (int row = 0; row < side; row++) {
		for (int col = 0; col < side; col++) {
			const double x = ((double)(col - 1) / (double)p_cells + p_offset_x) * p_size;
			const double z = ((double)(row - 1) / (double)p_cells + p_offset_z) * p_size;
			positions.append(Vector3(x, 0.0, z));
			dirs.append((p_dir + (e1 * (real_t)x + e3 * (real_t)z) / (real_t)p_noise->settings->radius).normalized());
			heights.append(p_ground);
		}
	}
	Dictionary tile;
	tile["key"] = p_key;
	tile["positions"] = positions;
	tile["dirs"] = dirs;
	tile["heights"] = heights;
	tile["cells"] = p_cells;
	tile["size"] = p_size;
	tile["detail"] = 3;
	tile["collide"] = false;
	tile["clearing"] = Vector3();
	tile["fine"] = true;
	tile["grass_fine"] = true;
	return p_noise->scatter_native->call("scatter", tile);
}

void print_first(const PackedStringArray &p_lines, int p_count) {
	for (int i = 0; i < MIN(p_count, (int)p_lines.size()); i++) {
		UtilityFunctions::print(p_lines[i]);
	}
}

} // namespace

int CheckPlanetForestDensity::run() {
	const Ref<PlanetNoise> noise = earth(1.0, 8);
	struct Spot {
		double wet;
		Vector3 dir;
	};
	const Spot spots[] = { { 0.30, Vector3(0.216485, -0.689424, -0.691251) }, { 0.45, Vector3(-0.063721, 0.401967, 0.913434) },
		{ 0.60, Vector3(-0.765716, -0.586536, 0.263922) }, { 0.85, Vector3(-0.665889, -0.723404, 0.182422) } };
	const double size = 76.0;
	for (const Spot &spot : spots) {
		const Vector3 dir = spot.dir.normalized();
		const double h = height_of(noise, dir);
		int64_t trees = 0, shrubs = 0, grass = 0, flowers = 0, cover = 0;
		int tiles = 0;
		// a 3 x 3 block of tiles round the spot
		for (int tx = -1; tx < 2; tx++) {
			for (int tz = -1; tz < 2; tz++) {
				const Dictionary placed = scatter_tile(noise, dir, h, tx * 100 + tz, tx, tz, 48, size);
				tiles++;
				const PackedInt32Array keys = placed["keys"];
				const Array buffers = placed["buffers"];
				const Ref<SpeciesRegistry> registry = noise->species;
				for (int index = 0; index < keys.size(); index++) {
					const int key = keys[index];
					if (key < 100000 || key >= 200000) {
						continue;
					}
					const Ref<PlantSpecies> one = registry->by_id((key - 100000) / 100);
					const int64_t count = PackedFloat32Array(buffers[index]).size() / 16;
					switch (one->layer()) {
						case PlantSpecies::CANOPY: trees += count; break;
						case PlantSpecies::UNDERSTORY: shrubs += count; break;
						case PlantSpecies::GRASSLAND: grass += count; break;
						case PlantSpecies::MEADOW: flowers += count; break;
						default: cover += count; break;
					}
				}
			}
		}
		const double per_hectare = 10000.0 / (size * size * tiles);
		UtilityFunctions::print(vformat("WET %.2f at %.0f m: per hectare  trees %.1f  shrubs %.1f  grass tufts %.0f  flowers %.1f  cover %.1f", spot.wet, h,
				trees * per_hectare, shrubs * per_hectare, grass * per_hectare, flowers * per_hectare, cover * per_hectare));
	}
	return 0;
}

int CheckPlanetHeightJumps::run() {
	const int64_t seed_value = argument("--seed=", "8").to_int();
	const Ref<PlanetNoise> noise = earth(1.0, seed_value);
	const Ref<RandomNumberGenerator> rng = dice(12345);
	int bad = 0, checked = 0;
	PackedStringArray report;
	const double step = 0.5 / noise->settings->radius;
	for (int sample = 0; sample < 1400; sample++) {
		const Vector3 dir = random_direction(rng);
		const double h0 = height_of(noise, dir);
		if (h0 < -50.0) {
			continue; // (the deep sea is smooth and slow to ask)
		}
		checked++;
		const Vector3 east = dir.cross(UP).normalized();
		double prev = h0, worst = 0.0;
		int worst_at = 0;
		for (int k = 1; k < 201; k++) {
			const double h = height_of(noise, stepped(dir, east, k, step));
			if (Math::abs(h - prev) > worst) {
				worst = Math::abs(h - prev);
				worst_at = k;
			}
			prev = h;
		}
		if (worst > 8.0) {
			bad++;
			report.append(vformat("  %.5f,%.5f,%.5f jump %.0f m at +%.1f m (h %.0f)", dir.x, dir.y, dir.z, worst, worst_at * 0.5, h0));
		}
	}
	UtilityFunctions::print("HEIGHT JUMPS seed ", seed_value, " lines checked ", checked, " with a jump >8 m per 0.5 m: ", bad);
	print_first(report, 12);
	return 0;
}

int CheckPlanetSteepWalls::run() {
	const int64_t seed_value = argument("--seed=", "8").to_int();
	const double scale = argument("--scale=", "0.1").to_float();
	const Ref<PlanetNoise> noise = earth(scale, seed_value);
	const Ref<RandomNumberGenerator> rng = dice(777);
	int walls = 0, edges = 0, checked = 0;
	PackedStringArray report;
	const double step = 1.0 / noise->settings->radius;
	for (int sample = 0; sample < 1500; sample++) {
		const Vector3 dir = random_direction(rng);
		const double h0 = height_of(noise, dir);
		if (h0 < 30.0) {
			continue;
		}
		checked++;
		const Vector3 east = dir.cross(UP).normalized();
		double prev = h0, prev_slope = 0.0, steepest = 0.0, sharpest = 0.0;
		int at_wall = 0, at_edge = 0;
		for (int k = 1; k < 121; k++) {
			const double h = height_of(noise, stepped(dir, east, k, step));
			const double slope = h - prev;
			if (Math::abs(slope) > steepest) {
				steepest = Math::abs(slope);
				at_wall = k;
			}
			if (k > 1 && Math::abs(slope - prev_slope) > sharpest) {
				sharpest = Math::abs(slope - prev_slope);
				at_edge = k;
			}
			prev = h;
			prev_slope = slope;
		}
		walls += steepest > 2.2 ? 1 : 0;
		edges += sharpest > 1.6 ? 1 : 0;
		if (steepest > 2.2 || sharpest > 1.6) {
			String profile;
			for (int q = MAX(at_wall - 4, 1); q < MIN(at_wall + 5, 121); q++) {
				profile += vformat(" %.1f", height_of(noise, stepped(dir, east, q, step)));
			}
			report.append(profile);
			report.append(vformat("  %.8f,%.8f,%.8f wall %.1f m/m at +%d, kink %.1f at +%d (h %.0f)", dir.x, dir.y, dir.z, steepest, at_wall, sharpest, at_edge, h0));
		}
	}
	UtilityFunctions::print(vformat("STEEP WALLS seed %d scale %.2f: %d land lines, %d with a wall over 65 degrees, %d with a knife edge", seed_value, scale, checked, walls, edges));
	print_first(report, 10);
	return 0;
}

int CheckPlanetStoniness::run() {
	const Ref<PlanetNoise> noise = earth(1.0, 8);
	const Ref<RandomNumberGenerator> rng = dice(3);
	const int cells = 4, side = cells + 3;
	int counts[5] = { 0, 0, 0, 0, 0 };
	int total = 0;
	Dictionary by_area;
	for (int i = 0; i < 4000; i++) {
		const Vector3 dir = random_direction(rng);
		const double h = height_of(noise, dir);
		if (h < 3.0) {
			continue;
		}
		PackedVector3Array dirs, normals;
		PackedFloat32Array heights;
		for (int k = 0; k < side * side; k++) {
			dirs.append(dir);
			heights.append(h);
			normals.append(UP);
		}
		const PackedByteArray m = noise->native->call("ground_materials", dirs, heights, normals, cells);
		const double stony = (double)m[(side + 1) * 10 + 6] / 255.0;
		const int bucket = (int)CLAMP(stony * 5.0, 0.0, 4.0);
		counts[bucket]++;
		if (bucket == 4 && !by_area.has("high") && noise->is_solid_ground(dir)) {
			by_area["high"] = dir;
		}
		if (bucket == 2 && !by_area.has("mid") && noise->is_solid_ground(dir)) {
			by_area["mid"] = dir;
		}
		total++;
	}
	UtilityFunctions::print(vformat("STONINESS of %d land points (flat ground): 0-0.2 %.0f%%  0.2-0.4 %.0f%%  0.4-0.6 %.0f%%  0.6-0.8 %.0f%%  0.8-1 %.0f%%", total,
			counts[0] * 100.0 / total, counts[1] * 100.0 / total, counts[2] * 100.0 / total, counts[3] * 100.0 / total, counts[4] * 100.0 / total));
	const Array names = by_area.keys();
	for (int i = 0; i < names.size(); i++) {
		const Vector3 d = by_area[names[i]];
		UtilityFunctions::print(vformat("DIR %s %f,%f,%f", names[i], d.x, d.y, d.z));
	}
	return 0;
}

int CheckPlanetUndergrowth::run() {
	const Ref<PlanetNoise> noise = earth(0.1, 8);
	const Vector3 dir = Vector3(-0.665889, -0.723404, 0.182422).normalized();
	const Dictionary placed = scatter_tile(noise, dir, height_of(noise, dir), 1, -0.5, -0.5, 48, 76.0);
	const PackedFloat32Array stems = placed["stems"];
	double strongest = 0.0;
	Vector2 at_strongest;
	for (int index = 0; index < stems.size() / 4; index++) {
		if (stems[index * 4 + 3] > strongest) {
			strongest = stems[index * 4 + 3];
			at_strongest = Vector2(stems[index * 4], stems[index * 4 + 1]);
		}
	}
	const double on_shrub = noise->scatter_native->call("drag", stems, at_strongest.x, at_strongest.y);
	const double far_away = noise->scatter_native->call("drag", stems, 5000.0, 5000.0);
	const bool ok = stems.size() > 0 && on_shrub > 0.2 && far_away < 0.05 && on_shrub <= 1.0;
	UtilityFunctions::print(vformat("UNDERGROWTH_CHECK %s stems=%d on the thickest stem %.2f (its own drag %.2f), far away %.3f", ok ? "PASS" : "FAIL",
			stems.size() / 4, on_shrub, strongest, far_away));
	return ok ? 0 : 1;
}

int CheckPlanetNoiseGolden::run() {
	// The hash of the values when this was written (the port of PlanetNoise to C++); update it when the planet's numbers change on purpose.
	const String expected = "77ab297209e779dc0bbe766ef4a9abad";
	Ref<PlanetSettings> made;
	made.instantiate();
	made->world_seed = 4242;
	made->radius = 60000.0;
	made->hydrology_on = true;
	made->drainage_cells = 96;
	made->ocean_fraction = 0.6;
	const Ref<PlanetNoise> noise = PlanetNoise::create(made);
	PackedStringArray out;
	const Ref<RandomNumberGenerator> rng = dice(99);
	Ref<PlanetClock> clock;
	clock.instantiate();
	clock->day_seconds = made->day_seconds;
	clock->year_days = made->year_days;
	clock->start(0.3, 14.0, Vector3(0, 0, 1));
	const auto str = [](const Variant &p_value) { return p_value.stringify(); };
	PackedVector3Array dirs;
	for (int index = 0; index < 120; index++) {
		dirs.append(random_direction(rng));
	}
	for (int index = 0; index < dirs.size(); index++) {
		const Vector3 dir = dirs[index];
		const double x = dir.x, y = dir.y, z = dir.z;
		const double ground = noise->height(x, y, z);
		out.append(vformat("h %.5f", ground));
		out.append(vformat("m %.5f", noise->macro_height(x, y, z)));
		out.append(vformat("moist %.5f heat %.5f temp %.5f", noise->moisture(x, y, z), noise->heat(x, y, z, ground), noise->temperature(x, y, z, ground)));
		out.append(vformat("now %.5f detail %.5f", noise->temperature_now(x, y, z, ground, clock), noise->detail(x, y, z)));
		out.append(vformat("biome %d water %.4f near %s", noise->biome(x, y, z, ground, 0.3), noise->water_at(dir, ground), str(noise->near_water(dir, ground, 20.0))));
		out.append(vformat("flow %s", str(noise->flow_at(dir))));
		out.append(vformat("cloud %.5f ready %.5f", noise->weather->cloud(dir, clock), noise->weather->readiness(dir, clock)));
		out.append(vformat("clim %s tec %.5f", str(noise->climate->sample(dir)), noise->tectonics->height(dir)));
		out.append(vformat("plate %s", str(noise->tectonics->plate_at(dir))));
		out.append(vformat("weather %s", str(noise->weather->at(dir, MAX(ground, 0.0), clock))));
	}
	PackedFloat32Array steeps;
	for (int index = 0; index < dirs.size(); index++) {
		steeps.append((double)(index % 10) * 0.08);
	}
	const PackedFloat32Array grounds = noise->heights_of(dirs);
	const PackedColorArray colours = noise->colours_of(dirs, grounds, steeps);
	for (int index = 0; index < dirs.size(); index++) {
		out.append(vformat("c %.4f %.4f %.4f g %.4f", colours[index].r, colours[index].g, colours[index].b, grounds[index]));
	}
	const PackedFloat32Array macros = noise->macro_heights_of(dirs);
	for (int index = 0; index < macros.size(); index++) {
		out.append(vformat("mh %.4f", macros[index]));
	}
	const PackedFloat32Array broad = noise->macro_heights_of(dirs, 500.0);
	for (int index = 0; index < broad.size(); index++) {
		out.append(vformat("bh %.4f", broad[index]));
	}
	out.append(vformat("sea %.6f relief %.3f", noise->get__sea(), noise->relief));
	out.append(vformat("spawn %s", str(noise->find_spawn())));
	out.append(vformat("solid %s", str(noise->solid_spawn(Vector3(0.3, 0.8, 0.5).normalized()))));
	out.append(vformat("desert %s", str(noise->find_spawn(true))));
	out.append(vformat("solid? %s", str(noise->is_solid_ground(Vector3(0.1, 0.2, 0.97).normalized()))));
	const String text = String("\n").join(out);
	const String hash_value = text.md5_text();
	const String path = argument("--out=", "");
	if (!path.is_empty()) {
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		ERR_FAIL_COND_V_MSG(file.is_null(), 1, vformat("cannot write %s", path));
		file->store_string(text);
		file->close();
	}
	UtilityFunctions::print(vformat("NOISE_GOLDEN %s %s %d", hash_value == expected ? "PASS" : "FAIL", hash_value, out.size()));
	return 0;
}

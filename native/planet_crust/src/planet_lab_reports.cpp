// PlanetLab: the headless runs that print a table or draw a map and quit (--drainage-check, --terrain-check, --climate-check).
#include "planet_lab_native.h"

#include "planet_climate_native.h"
#include "planet_clock_native.h"
#include "planet_drainage_script_native.h"
#include "planet_rock_native.h"
#include "planet_weather_native.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

Ref<PlanetSettings> default_settings() {
	Ref<PlanetSettings> made;
	made.instantiate();
	return made;
}

Vector3 on_sphere(double p_lat, double p_lon) {
	return Vector3((real_t)(std::cos(p_lat) * std::cos(p_lon)), (real_t)std::sin(p_lat), (real_t)(std::cos(p_lat) * std::sin(p_lon)));
}

double smooth_step(double p_from, double p_to, double p_value) {
	return Math::smoothstep(p_from, p_to, p_value);
}

} // namespace

// `--drainage-check` (headless): the water's way to the sea on a coarse grid, printed as DRAINAGE_CHECK (every drop of rain that falls on the land must reach the
// sea), and a map of it with `--drainage-image=PATH`. `--cells=N` cells an edge of a cube face, `--exponent=P`.
bool PlanetLab::drainage_check() {
	const PackedStringArray args = user_args();
	if (!args.has("--drainage-check")) {
		return false;
	}
	Ref<PlanetSettings> made = default_settings();
	int64_t cells = 128;
	double exponent = 4.0;
	String image_path;
	drainage_view = PackedFloat64Array();
	drainage_view.push_back(0.0);
	drainage_view.push_back(0.0);
	drainage_view.push_back(360.0);
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		if (arg == "--earth") {
			made = PlanetSettings::earth();
		} else if (arg.begins_with("--radius=")) {
			made->set_radius(arg.trim_prefix("--radius=").to_float());
		} else if (arg.begins_with("--seed=")) {
			made->set_world_seed(arg.trim_prefix("--seed=").to_int());
		} else if (arg.begins_with("--drainage-view=")) {
			drainage_view = arg.trim_prefix("--drainage-view=").split_floats(",");
		} else if (arg.begins_with("--cells=")) {
			cells = arg.trim_prefix("--cells=").to_int();
		} else if (arg.begins_with("--exponent=")) {
			exponent = arg.trim_prefix("--exponent=").to_float();
		} else if (arg.begins_with("--drainage-image=")) {
			image_path = arg.trim_prefix("--drainage-image=");
		}
	}
	const Ref<PlanetNoise> noise = PlanetNoise::create(made);
	Ref<PlanetDrainage> drainage;
	drainage.instantiate();
	const int64_t started = ticks_ms();
	if (!drainage->build(noise.ptr(), cells, exponent)) {
		UtilityFunctions::print("DRAINAGE_CHECK SKIP the native library is not loaded");
		get_tree()->quit();
		return true;
	}
	const int64_t built_ms = ticks_ms() - started;
	double rained = 0.0;
	double reached = 0.0;
	const PackedFloat32Array areas = drainage->areas();
	const PackedFloat32Array heights = drainage->get_heights();
	const PackedFloat32Array flow = drainage->get_flow();
	const PackedFloat32Array rain = drainage->get_rain();
	const PackedByteArray lake = drainage->get_lake();
	for (int64_t index = 0; index < flow.size(); index++) {
		if (heights[index] >= 0.0f) {
			rained += (double)rain[index] * (double)areas[index];
		} else {
			reached += flow[index];
		}
	}
	int64_t lakes = 0;
	for (int64_t i = 0; i < lake.size(); i++) {
		lakes += lake[i];
	}
	const double threshold = drainage->river_threshold(0.04);
	int64_t rivers = 0;
	for (int64_t index = 0; index < flow.size(); index++) {
		if (heights[index] >= 0.0f && (double)flow[index] >= threshold) {
			rivers++;
		}
	}
	const double kept = reached / MAX(rained, 0.000001);
	const String verdict = std::abs(kept - 1.0) < 0.001 && drainage->get_land_cells() > 0 ? "PASS" : "FAIL";
	const PackedVector3Array dirs = drainage->get_dirs();
	UtilityFunctions::print(vformat("DRAINAGE_CHECK %s cells=%d land=%d lakes=%d river_cells=%d reached=%.4f in %d ms", verdict, dirs.size(), drainage->get_land_cells(), lakes, rivers, kept, built_ms));
	int64_t biggest = 0;
	for (int64_t index = 0; index < flow.size(); index++) {
		if (heights[index] > 300.0f && flow[index] > flow[biggest]) {
			biggest = index;
		}
	}
	const Vector3 there = dirs[biggest];
	UtilityFunctions::print(vformat("RIVER_AT %f,%f,%f", there.x, there.y, there.z));
	if (!image_path.is_empty()) {
		drainage->picture(drainage_view, threshold)->save_png(image_path);
		UtilityFunctions::print("DRAINAGE_IMAGE ", image_path);
	}
	get_tree()->quit();
	return true;
}

// `--terrain-check` (headless): how the heights are spread and how rough the land is at several scales, printed as TERRAIN lines (give --earth or --radius=).
bool PlanetLab::terrain_check() {
	const PackedStringArray args = user_args();
	if (!args.has("--terrain-check")) {
		return false;
	}
	Ref<PlanetSettings> made = default_settings();
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		if (arg == "--earth") {
			made = PlanetSettings::earth();
		} else if (arg.begins_with("--radius=")) {
			made->set_radius(arg.trim_prefix("--radius=").to_float());
		} else if (arg.begins_with("--seed=")) {
			made->set_world_seed(arg.trim_prefix("--seed=").to_int());
		} else if (arg.begins_with("--water-layer=")) {
			made->set_water_layer(arg.trim_prefix("--water-layer=").to_float());
		} else if (arg.begins_with("--crust-samples=")) {
			made->set_crust_samples(arg.trim_prefix("--crust-samples=").to_int());
		}
	}
	const int64_t started = ticks_ms();
	const Ref<PlanetNoise> noise = PlanetNoise::create(made);
	UtilityFunctions::print("TERRAIN_BUILD_MS ", ticks_ms() - started);
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(11);
	PackedFloat32Array heights;
	PackedInt32Array rock_count;
	rock_count.resize(PlanetRock::kind_count());
	rock_count.fill(0);
	const double scales[4] = { 100.0, 1000.0, 10000.0, 100000.0 };
	double slope_sum[4] = { 0.0, 0.0, 0.0, 0.0 };
	int64_t slope_count[4] = { 0, 0, 0, 0 };
	const Ref<PlanetRock> rock = noise->get_rock();
	const double radius = made->get_radius();
	for (int index = 0; index < 4000; index++) {
		const real_t x = (real_t)rng->randfn(); // (one at a time: C++ does not fix the order of a call's arguments)
		const real_t y = (real_t)rng->randfn();
		const real_t z = (real_t)rng->randfn();
		const Vector3 dir = Vector3(x, y, z).normalized();
		const double h = noise->height(dir.x, dir.y, dir.z);
		heights.push_back((float)h);
		const int64_t kind = rock->dominant(dir, h);
		rock_count.set(kind, rock_count[kind] + 1);
		if (h < 5.0) {
			continue;
		}
		const Vector3 side_way = dir.cross(Vector3(0, 1, 0)).normalized();
		for (int k = 0; k < 4; k++) {
			const double metres = scales[k];
			if (metres > radius * 0.5) {
				continue;
			}
			const Vector3 there = (dir + side_way * (real_t)metres / (real_t)radius).normalized();
			slope_sum[k] += std::abs(noise->height(there.x, there.y, there.z) - h) / metres;
			slope_count[k] += 1;
		}
	}
	heights.sort();
	int64_t land = 0;
	const int64_t count = heights.size();
	for (int64_t i = 0; i < count; i++) {
		land += heights[i] >= 0.0f ? 1 : 0;
	}
	UtilityFunctions::print(vformat("TERRAIN radius=%d relief=%.0f land=%.0f%% min=%.0f p10=%.0f p50=%.0f p90=%.0f max=%.0f", (int64_t)radius, noise->get_relief(), 100.0 * (double)land / (double)count,
			heights[0], heights[count / 10], heights[count / 2], heights[count * 9 / 10], heights[count - 1]));
	String slopes = "TERRAIN_SLOPE (land, mean |dh|/d)";
	for (int k = 0; k < 4; k++) {
		if (slope_count[k] > 0) {
			slopes += vformat(" %dm=%.3f", (int64_t)scales[k], slope_sum[k] / (double)slope_count[k]);
		}
	}
	UtilityFunctions::print(slopes);
	UtilityFunctions::print("TERRAIN_ROCK ", rock_count,
			" = basalt, andesite, granite, gneiss, schist, limestone, sandstone, red sandstone, shale, marble, slate, quartzite, gabbro, diorite, rhyolite, chalk, obsidian, pumice, conglomerate, scoria");
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		if (arg.begins_with("--terrain-image=")) {
			save_height_picture(noise, arg.trim_prefix("--terrain-image="), false);
		} else if (arg.begins_with("--relief-patch=")) {
			save_relief_patch(noise, arg.trim_prefix("--relief-patch=").split(","));
		} else if (arg.begins_with("--rock-image=")) {
			save_height_picture(noise, arg.trim_prefix("--rock-image="), true);
		}
	}
	get_tree()->quit();
	return true;
}

// A shaded picture of a square of ground `x,y,z,span_m,path`: the heights seen from above with the light from the north west, in the colours of the rock.
void PlanetLab::save_relief_patch(const Ref<PlanetNoise> &p_noise, const PackedStringArray &p_parts) const {
	const Vector3 centre = Vector3((real_t)p_parts[0].to_float(), (real_t)p_parts[1].to_float(), (real_t)p_parts[2].to_float()).normalized();
	const double span = p_parts[3].to_float();
	const int64_t size = 384;
	const Vector3 east = centre.cross(Vector3(0, 1, 0)).normalized();
	const Vector3 north = east.cross(centre).normalized();
	const double radius = p_noise->get_settings()->get_radius();
	PackedVector3Array points;
	for (int64_t row = 0; row < size; row++) {
		for (int64_t column = 0; column < size; column++) {
			const double offset_east = ((double)column / (double)(size - 1) - 0.5) * span;
			const double offset_north = (0.5 - (double)row / (double)(size - 1)) * span;
			points.push_back((centre + (east * (real_t)offset_east + north * (real_t)offset_north) / (real_t)radius).normalized());
		}
	}
	const PackedFloat32Array grid = p_noise->heights_of(points); // (with the valleys of the water)
	const Ref<Image> picture = Image::create((int32_t)size, (int32_t)size, false, Image::FORMAT_RGB8);
	const double spacing = span / (double)(size - 1);
	const double exaggeration = CLAMP(span / 8000.0, 1.0, 40.0); // the heights stretched, so a wide view shows
	const Vector3 sun = Vector3(-0.5f, 0.5f, 0.7f).normalized();
	for (int64_t row = 1; row < size - 1; row++) {
		for (int64_t column = 1; column < size - 1; column++) {
			const double dx = ((double)grid[row * size + column + 1] - (double)grid[row * size + column - 1]) / (2.0 * spacing);
			const double dy = ((double)grid[(row - 1) * size + column] - (double)grid[(row + 1) * size + column]) / (2.0 * spacing);
			const Vector3 normal = Vector3((real_t)(-dx * exaggeration), (real_t)(-dy * exaggeration), 1.0f).normalized();
			const double light = CLAMP((double)normal.dot(sun), 0.0, 1.0);
			const double h = grid[row * size + column];
			const Color base = h < 0.0 ? Color(0.2f, 0.3f, 0.6f) : Color(0.5f, 0.45f, 0.35f).lerp(Color(0.9f, 0.9f, 0.9f), (float)CLAMP(h / 5000.0, 0.0, 1.0));
			picture->set_pixel((int32_t)column, (int32_t)row, base * (float)(0.35 + 0.8 * light));
		}
	}
	picture->save_png(p_parts[4]);
	UtilityFunctions::print("TERRAIN_IMAGE ", p_parts[4]);
}

// A flat map of the heights (longitude across, latitude down), blue for the sea by depth and green to brown to white for the land by height.
void PlanetLab::save_height_picture(const Ref<PlanetNoise> &p_noise, const String &p_path, bool p_rock_colours) const {
	const int width = 720;
	const int height = 360;
	const Ref<Image> picture = Image::create(width, height, false, Image::FORMAT_RGB8);
	for (int row = 0; row < height; row++) {
		const double lat = (0.5 - ((double)row + 0.5) / (double)height) * Math_PI;
		for (int column = 0; column < width; column++) {
			const double lon = ((double)column + 0.5) / (double)width * Math_TAU - Math_PI;
			const double h = p_noise->height(std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon));
			Color colour;
			if (p_rock_colours) {
				PackedVector3Array here;
				here.push_back(on_sphere(lat, lon));
				PackedFloat32Array ground;
				ground.push_back((float)h);
				PackedFloat32Array steep;
				steep.push_back(0.1f);
				colour = p_noise->colours_of(here, ground, steep)[0];
			} else if (h < 0.0) {
				colour = Color(0.02f, 0.1f, 0.35f).lerp(Color(0.25f, 0.55f, 0.8f), (float)CLAMP(1.0 + h / 6000.0, 0.0, 1.0));
			} else {
				const double up = CLAMP(h / 6000.0, 0.0, 1.0);
				colour = Color(0.2f, 0.55f, 0.2f).lerp(Color(0.55f, 0.42f, 0.25f), (float)smooth_step(0.0, 0.5, up));
				colour = colour.lerp(Color(0.95f, 0.95f, 0.97f), (float)smooth_step(0.5, 1.0, up));
			}
			picture->set_pixel(column, row, colour);
		}
	}
	picture->save_png(p_path);
	UtilityFunctions::print("TERRAIN_IMAGE ", p_path);
}

// `--climate-check` (headless): builds the climate with and without the wind and prints CLIMATE_CHECK, which passes when the wind makes the windward coasts
// warmer than the leeward ones.
bool PlanetLab::climate_check() {
	if (!user_args().has("--climate-check")) {
		return false;
	}
	const Ref<PlanetNoise> noise = PlanetNoise::create(default_settings());
	Ref<PlanetClock> clock;
	clock.instantiate();
	Ref<PlanetSeasons> calm;
	calm.instantiate();
	calm->set_wind(0.0);
	calm->build(noise.ptr(), clock);
	Ref<PlanetSeasons> windy;
	windy.instantiate();
	windy->build(noise.ptr(), clock);
	const double still = calm->coast_contrast();
	const double moving = windy->coast_contrast();
	const double monsoon = monsoon_swing(noise);
	const String verdict = moving > still + 0.5 && monsoon > 0.05 ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("CLIMATE_CHECK %s calm=%.2f windy=%.2f monsoon=%.2f", verdict, still, moving, monsoon));
	get_tree()->quit();
	return true;
}

// The largest rise of cloud readiness, wet season against dry season, over the tropical land.
double PlanetLab::monsoon_swing(const Ref<PlanetNoise> &p_noise) const {
	const Ref<PlanetWeather> weather = PlanetWeather::create(p_noise.ptr());
	Ref<PlanetClock> clock;
	clock.instantiate();
	double best = 0.0;
	for (int lat_degrees = -30; lat_degrees < 31; lat_degrees += 10) {
		for (int lon_degrees = -180; lon_degrees < 180; lon_degrees += 15) {
			const Vector3 dir = on_sphere(Math::deg_to_rad((double)lat_degrees), Math::deg_to_rad((double)lon_degrees));
			if (p_noise->macro_height(dir.x, dir.y, dir.z) < 0.0) {
				continue;
			}
			double low = INFINITY;
			double high = -INFINITY;
			for (int month = 0; month < 12; month++) {
				clock->set_year_share((double)month / 12.0);
				const double ready = weather->readiness(dir, clock);
				low = MIN(low, ready);
				high = MAX(high, ready);
			}
			best = MAX(best, high - low);
		}
	}
	return best;
}

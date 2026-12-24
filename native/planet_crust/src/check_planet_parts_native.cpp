// The planet checks of single parts: the map pictures, the GPU clouds, the generation arrays, the water mesh, and the sway lab.
#include "check_planet_native.h"

#include "flora_meshes_native.h"
#include "plant_species_native.h"
#include "planet_chart_native.h"
#include "planet_climate_native.h"
#include "planet_map_native.h"
#include "planet_noise_native.h"
#include "planet_render_native.h"
#include "planet_seasons_native.h"
#include "planet_water_native.h"
#include "species_registry_native.h"
#include "universe_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

uint64_t now_msec() {
	return Time::get_singleton()->get_ticks_msec();
}

Ref<PlanetClock> clock_of(const Ref<PlanetSettings> &p_settings) {
	Ref<PlanetClock> clock;
	clock.instantiate();
	clock->day_seconds = p_settings->day_seconds;
	clock->year_days = p_settings->year_days;
	clock->axial_tilt = Math::deg_to_rad(p_settings->axial_tilt);
	return clock;
}

Ref<ImageTexture> draw_chart(const Ref<PlanetNoise> &p_noise, const Ref<PlanetClock> &p_clock, int64_t p_layer, const Vector2i &p_size) {
	Ref<PlanetChart> chart;
	chart.instantiate();
	chart->layer = p_layer;
	chart->size = p_size;
	chart->clock = p_clock;
	chart->start(p_noise);
	while (!chart->finished()) {
		OS::get_singleton()->delay_msec(5);
	}
	return chart->texture();
}

PackedFloat32Array floats(std::initializer_list<float> p_values) {
	PackedFloat32Array out;
	for (const float value : p_values) {
		out.append(value);
	}
	return out;
}

} // namespace

int CheckPlanetChartTimes::run() {
	Ref<PlanetSettings> settings = PlanetSettings::earth();
	settings->world_seed = 8;
	const uint64_t t0 = now_msec();
	const Ref<PlanetNoise> noise = PlanetNoise::create(settings);
	UtilityFunctions::print("noise built ", now_msec() - t0, " ms");
	const Ref<PlanetClock> clock = clock_of(settings);
	const Vector2i dims(2048, 1024);
	const Array names = PlanetChart::names();
	for (const int layer : { 0, 1, 8, 9, 10, 11, 2 }) {
		const uint64_t start = now_msec();
		draw_chart(noise, clock, layer, dims);
		const String name = layer < names.size() ? String(names[layer]) : String("Cloud mask");
		UtilityFunctions::print(vformat("%dx%d %-16s %6d ms", dims.x, dims.y, name, now_msec() - start));
	}
	return 0;
}

int CheckPlanetCloudGpu::run() {
	Ref<PlanetSettings> settings = PlanetSettings::earth();
	settings->world_seed = 8;
	const Ref<PlanetNoise> noise = PlanetNoise::create(settings);
	const Ref<PlanetClock> clock = clock_of(settings);
	PlanetCloudGpu::warm_up();
	const uint64_t warming = now_msec();
	while (!PlanetCloudGpu::available()) {
		if (now_msec() - warming > 60000) {
			UtilityFunctions::print("gpu available: false (run it with a window)");
			return 1;
		}
		OS::get_singleton()->delay_msec(50);
	}
	UtilityFunctions::print("gpu available: ", PlanetCloudGpu::available());
	const Vector2i size(2048, 1024);
	// the CPU's cloud mask picture (and its heights: the macro the GPU needs)
	const uint64_t t0 = now_msec();
	const Ref<Image> cpu_image = draw_chart(noise, clock, PlanetChart::CLOUD_MASK, size)->get_image();
	UtilityFunctions::print("cpu cloud mask: ", now_msec() - t0, " ms");
	const PackedFloat32Array macros = noise->map_heights.get(size, PackedFloat32Array());
	UtilityFunctions::print("macros ", macros.size());
	for (int turn = 0; turn < 3; turn++) {
		const uint64_t t1 = now_msec();
		const PackedFloat32Array gpu = PlanetCloudGpu::cover(noise, clock, size.x, size.y, macros);
		UtilityFunctions::print("gpu run ", turn, ": ", now_msec() - t1, " ms, ", gpu.size(), " pixels");
		if (turn != 2 || gpu.size() != size.x * size.y) {
			continue;
		}
		double diff = 0.0, worst = 0.0;
		int big = 0;
		const PackedByteArray bytes = cpu_image->get_data();
		const Ref<Image> image = Image::create(size.x, size.y, false, Image::FORMAT_RGB8);
		for (int index = 0; index < gpu.size(); index++) {
			const double d = Math::abs((double)bytes[index * 3] / 255.0 - (double)gpu[index]);
			diff += d;
			worst = MAX(worst, d);
			big += d > 0.1 ? 1 : 0;
			image->set_pixel(index % size.x, index / size.x, Color(gpu[index], gpu[index], gpu[index]));
		}
		UtilityFunctions::print(vformat("mean difference %.4f, worst %.3f, pixels off by more than 0.1: %d of %d", diff / gpu.size(), worst, big, gpu.size()));
		const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--out=")) {
				image->save_png(args[i].trim_prefix("--out=").path_join("gpu_cover.png"));
				cpu_image->save_png(args[i].trim_prefix("--out=").path_join("cpu_cover.png"));
			}
		}
	}
	return 0;
}

int CheckPlanetGeneration::run() {
	Ref<PlanetSettings> settings;
	settings.instantiate();
	settings->crust_samples = 700;
	settings->water_layer = 100.0;
	settings->drainage_cells = 0;
	settings->species_count = 12;
	const Ref<PlanetNoise> noise = PlanetNoise::create(settings);
	const Ref<PlanetCrustNative> crust = noise->native;
	if (crust.is_null()) {
		UtilityFunctions::print("GENERATION_NATIVE_CHECK FAIL native crust missing");
		return 1;
	}
	// the sea level that holds the water layer, by bisection over the same spots
	PackedVector3Array spots;
	for (int index = 0; index < settings->crust_samples; index++) {
		const double y = 1.0 - 2.0 * ((double)index + 0.5) / (double)settings->crust_samples;
		const double ring = Math::sqrt(1.0 - y * y);
		const double angle = (double)index * 2.399963;
		spots.append(Vector3(Math::cos(angle) * ring, y, Math::sin(angle) * ring));
	}
	PackedFloat32Array samples = crust->tectonic_heights(spots);
	samples.sort();
	double low = samples[0], high = samples[samples.size() - 1];
	for (int step = 0; step < 40; step++) {
		const double level = (low + high) * 0.5;
		double depth = 0.0;
		for (int i = 0; i < samples.size(); i++) {
			if (samples[i] < level) {
				depth -= noise->shore((double)samples[i] - level) * noise->relief;
			}
		}
		depth /= (double)samples.size();
		(depth < settings->water_layer ? low : high) = level;
	}
	const double sea_gap = Math::abs(noise->get__sea() - (low + high) * 0.5);
	bool good = sea_gap < 0.00001;
	const double dry_sea = crust->find_sea_level(settings->crust_samples, settings->ocean_fraction, 0.0, noise->relief);
	good = good && Math::abs(dry_sea - (double)samples[(int)(settings->ocean_fraction * samples.size())]) < 0.00001;
	// a tile's lowest height and its occluder
	const int cells = 8, side = cells + 3;
	PackedVector3Array positions;
	PackedFloat32Array heights;
	for (int row = 0; row < side; row++) {
		for (int column = 0; column < side; column++) {
			positions.append(Vector3(column, row * 0.2, row));
			heights.append((double)(row * side + column) * 0.1);
		}
	}
	const double low_native = crust->tile_min_height(heights, cells);
	good = good && Math::is_equal_approx(low_native, (double)heights[side + 1]);
	const Dictionary made = crust->tile_occluder(positions, cells, 2.0);
	const PackedVector3Array vertices = made["vertices"];
	const PackedInt32Array indices = made["indices"];
	const Vector3 below(0.0, -4.0, 0.0);
	good = good && vertices.size() == 81 && indices.size() == 384;
	good = good && vertices[0].is_equal_approx(positions[side + 1] + below) && vertices[80].is_equal_approx(positions[9 * side + 9] + below);
	const int32_t first[6] = { 0, 9, 1, 1, 9, 10 };
	for (int i = 0; good && i < 6; i++) {
		good = indices[i] == first[i];
	}
	// the seasons: the sea mask, the currents, the blend and the light
	Ref<PlanetSeasonsNative> seasons;
	seasons.instantiate();
	const int width = PlanetSeasons::WIDTH, height = PlanetSeasons::HEIGHT;
	PackedFloat32Array grounds;
	grounds.resize(width * height);
	for (int index = 0; index < grounds.size(); index++) {
		grounds.set(index, (index % width) < 31 ? -1.0 : 1.0);
	}
	const PackedByteArray marked = seasons->call("mark_sea", grounds, width, height, PlanetSeasons::dry());
	good = good && marked.size() == grounds.size() && marked[0] == 1 && marked[grounds.size() - 1] >= 2;
	PackedFloat32Array picture;
	picture.resize(grounds.size());
	picture.fill(20.0);
	Array cycle;
	cycle.append(picture.duplicate());
	cycle.append(picture.duplicate());
	const Dictionary corrected = seasons->call("add_currents", marked, cycle, picture.duplicate(), width, height, PlanetSeasons::currents());
	good = good && PackedFloat32Array(corrected["mean"]).size() == grounds.size();
	const PackedFloat32Array blend = seasons->call("blend", floats({ 1.0, 3.0 }), floats({ 3.0, 7.0 }), 0.25);
	good = good && blend == floats({ 1.5, 4.0 });
	Ref<PlanetClock> clock;
	clock.instantiate();
	clock->axial_tilt = Math::deg_to_rad(23.4);
	clock->eccentricity = 0.017;
	clock->perihelion_share = 0.32;
	clock->insolation = 1.25;
	Dictionary orbit;
	orbit["tilt"] = clock->axial_tilt;
	orbit["eccentricity"] = clock->eccentricity;
	orbit["perihelion"] = clock->perihelion_share;
	orbit["insolation"] = clock->insolation;
	orbit["greenhouse"] = 1.1;
	const PackedFloat32Array lights = seasons->call("light_grid", 48, 48, orbit);
	double light_gap = 0.0;
	for (int moment = 0; moment < 48; moment++) {
		clock->set_year_share(((double)moment + 0.5) / 48.0);
		for (int row = 0; row < 48; row++) {
			const double lat = (0.5 - ((double)row + 0.5) / 48.0) * Math_PI;
			light_gap = MAX(light_gap, Math::abs((double)lights[moment * 48 + row] - clock->daily_light(lat) * clock->light_now() * 1.1));
		}
	}
	good = good && light_gap < 0.000001;
	// the map's regions, also round its seam, and the names on them
	Ref<PlanetMapNative> map;
	map.instantiate();
	const Array regions = map->call("regions", floats({ -1, -1, 1, 1, -1, -1, 1, 1 }), 4, 2, 0.0, 6);
	good = good && regions.size() == 2 && (bool)Dictionary(regions[0])["sea"] && !(bool)Dictionary(regions[1])["sea"];
	good = good && Math::is_equal_approx((double)Dictionary(regions[0])["area"], 4.0 * Math::cos(Math_PI / 4.0));
	const Array wrapped = map->call("regions", floats({ -1, 1, 1, -1, -1, 1, 1, -1 }), 4, 2, 0.0, 6);
	good = good && wrapped.size() == 2 && (bool)Dictionary(wrapped[0])["sea"];
	Ref<PlanetMapLabels> labels;
	labels.instantiate();
	labels->build(noise);
	good = good && !labels->items.is_empty() && labels->items.size() <= 12;
	for (int i = 0; i < labels->items.size(); i++) {
		const Vector2 uv = Dictionary(labels->items[i])["uv"];
		good = good && uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0;
	}
	UtilityFunctions::print(vformat("GENERATION_NATIVE_CHECK %s sea_gap=%.8f light_gap=%.8f min=%.2f occluder=%d/%d regions=%d", good ? "PASS" : "FAIL", sea_gap, light_gap,
			low_native, vertices.size(), indices.size(), regions.size()));
	return good ? 0 : 1;
}

int CheckPlanetWaterMesh::run() {
	Ref<PlanetWaterNative> water;
	water.instantiate();
	const int cells = 4, side = cells + 3;
	PackedVector3Array dirs, samples;
	PackedFloat32Array heights;
	for (int row = 0; row < side; row++) {
		for (int column = 0; column < side; column++) {
			dirs.append(Vector3(column, 1.0, row));
			heights.append(1.0);
			samples.append(Vector3(-1.0e9, 0.0, 0.0));
		}
	}
	PackedFloat64Array origin;
	origin.resize(3);
	origin.fill(0.0);
	const Vector3 right(1, 0, 0), up(0, 1, 0), back(0, 0, 1);
	const Dictionary sea = water->call("sea_mesh", dirs, cells, 20.0, 10.0, 0.0, origin, right, up, back);
	const PackedVector3Array sea_vertices = sea["vertices"];
	bool good = sea_vertices.size() == 12 * 12 * 6;
	good = good && PackedVector3Array(sea["normals"]).size() == sea_vertices.size() && PackedColorArray(sea["colours"]).size() == sea_vertices.size();
	good = good && sea_vertices[0].is_equal_approx(Vector3(10.0, 10.0, 10.0));
	const Dictionary dry = water->call("river_mesh", dirs, heights, samples, cells, 10.0, 0.0, origin, right, up, back);
	good = good && PackedVector3Array(dry["vertices"]).is_empty();
	samples.set(3 * side + 3, Vector3(2.0, 0.5, 0.25));
	const Dictionary river = water->call("river_mesh", dirs, heights, samples, cells, 10.0, 0.0, origin, right, up, back);
	const PackedVector3Array river_vertices = river["vertices"];
	const PackedVector2Array river_uvs = river["uvs"];
	good = good && river_vertices.size() == 24 && river_uvs.size() == river_vertices.size() && river_uvs.has(Vector2(0.25, 0.5));
	UtilityFunctions::print(vformat("WATER_MESH_CHECK %s sea=%d river=%d", good ? "PASS" : "FAIL", sea_vertices.size(), river_vertices.size()));
	return good ? 0 : 1;
}

void PlanetSwayLab::_ready() {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	if (args.size() > 0) {
		prefix = args[0];
	}
	const String kind = args.size() > 1 ? args[1] : String("form:SHRUB");
	lift = args.size() > 2 ? args[2].to_float() : 0.0;
	RenderingServer::get_singleton()->global_shader_parameter_set("realism", 1.0);
	FloraMeshes::set_detailed(true);
	const bool turf = kind == "turf";
	const String archetype = kind.begins_with("arch:") ? kind.trim_prefix("arch:") : String();
	const int64_t form = PlantSpecies::form_names().find(kind.trim_prefix("form:"));
	Ref<PlantSpecies> chosen;
	const Array species = SpeciesRegistry::create(8, 36)->get_species();
	for (int i = 0; i < species.size() && chosen.is_null(); i++) {
		const Ref<PlantSpecies> one = species[i];
		if ((!archetype.is_empty() && one->archetype == archetype) || (archetype.is_empty() && one->form == form)) {
			chosen = one;
		}
	}
	if (!turf && chosen.is_null()) {
		UtilityFunctions::print("SWAY_LAB no species for ", kind);
		get_tree()->quit(1);
		return;
	}
	const Ref<ArrayMesh> mesh = turf ? FloraMeshes::turf_tuft(0) : PlantMeshes::build(chosen, 0, true);
	tree = memnew(PlanetSwayTree);
	add_child(tree);
	if (!tree->setup(mesh, FloraMeshes::material(), Color(1, 1, 1, 1))) {
		UtilityFunctions::print("SWAY_LAB no branches");
		tree = nullptr;
		get_tree()->quit(1);
		return;
	}
	reach = turf ? 1.5 : MAX(chosen->crown * 1.2, 1.5);
	for (int index = 0; turf && index < 24; index++) { // a patch of turf: the walker passes through the middle
		PlanetSwayTree *one = memnew(PlanetSwayTree);
		add_child(one);
		one->setup(FloraMeshes::turf_tuft(index), FloraMeshes::material(), Color(0.9, 0.95, 0.9, 1.0));
		const double x = UtilityFunctions::randf_range(-1.6, 1.6);
		const double z = UtilityFunctions::randf_range(-0.9, 0.9);
		one->set_position(Vector3(x, 0.0, z));
		one->set_rotation(Vector3(0.0, UtilityFunctions::randf() * Math_TAU, 0.0));
		one->set_scale(Vector3(1, 1, 1) * (real_t)UtilityFunctions::randf_range(0.8, 1.5));
		more.push_back(one);
	}
	build_scene(turf ? 0.5 : MAX(chosen->height, 2.0), turf);
	UtilityFunctions::print("SWAY_LAB ", turf ? String("turf") : chosen->summary(), " branches=", PackedFloat32Array(mesh->get_meta("branches")).size() / 10);
}

void PlanetSwayLab::build_scene(double p_height, bool p_turf) {
	MeshInstance3D *floor_mesh = memnew(MeshInstance3D);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(60.0, 40.0));
	floor_mesh->set_mesh(plane);
	Ref<StandardMaterial3D> floor_material;
	floor_material.instantiate();
	floor_material->set_albedo(p_turf ? Color(0.42, 0.3, 0.22) : Color(0.25, 0.4, 0.15));
	floor_mesh->set_material_override(floor_material);
	add_child(floor_mesh);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-40.0, -35.0, 0.0));
	add_child(sun);
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(Color(0.6, 0.75, 0.9));
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(Color(0.6, 0.65, 0.75));
	WorldEnvironment *environment = memnew(WorldEnvironment);
	environment->set_environment(air);
	add_child(environment);
	Camera3D *camera = memnew(Camera3D);
	add_child(camera);
	if (p_turf) {
		camera->look_at_from_position(Vector3(0.0, 0.55, 2.4), Vector3(0.0, 0.15, 0.0));
	} else {
		camera->look_at_from_position(Vector3(0.0, p_height * 0.55, p_height * 1.3 + 1.2), Vector3(0.0, p_height * 0.5, 0.0));
	}
	get_window()->set_size(Vector2i(1100, 800));
}

// The walker's x at a frame: from the left of the tree to its right over the first 120 frames, then gone.
double PlanetSwayLab::body_x(int p_frame) const {
	return Math::lerp(-reach, reach, CLAMP((double)p_frame / 120.0, 0.0, 1.0));
}

void PlanetSwayLab::_process(double p_delta) {
	if (tree == nullptr) {
		return;
	}
	frames++;
	PackedFloat32Array body;
	const Vector3 feet(body_x(frames), lift, 0.0), head(body_x(frames), lift + 1.8, 0.0);
	const bool walking = frames <= 120;
	if (walking) {
		body = floats({ (float)feet.x, (float)feet.y, 0.0f, (float)head.x, (float)head.y, 0.0f, 0.4f });
	}
	tree->step(body, 1.0 / 60.0);
	for (PlanetSwayTree *one : more) {
		PackedFloat32Array local;
		if (walking) {
			const Transform3D inverse = one->get_global_transform().affine_inverse();
			const Vector3 a = inverse.xform(feet), b = inverse.xform(head);
			local = floats({ (float)a.x, (float)a.y, (float)a.z, (float)b.x, (float)b.y, (float)b.z, (float)(0.4 / one->get_scale().x) });
		}
		one->step(local, 1.0 / 60.0);
	}
	if (frames == 5 || frames == 62 || frames == 400) {
		get_viewport()->get_texture()->get_image()->save_png(vformat("%s_%d.png", prefix, frames == 5 ? 0 : (frames == 62 ? 1 : 2)));
		UtilityFunctions::print("SWAY_LAB frame ", frames, " most turned ", UtilityFunctions::snappedf(tree->most_turned(), 0.001), " rad");
	}
	if (frames == 401) {
		get_tree()->quit();
	}
}

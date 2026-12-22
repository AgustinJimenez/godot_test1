// LabVoxelGround: the colour maps, digging, and the checks that print and quit.
#include "lab_voxel_ground_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

// a finer map (WINDOW_SIDE m, WINDOW_METRES a pixel) of the ground round the walker, baked again when they leave its middle
const double WINDOW_SIDE = 1536.0;
const double WINDOW_METRES = 2.0;
const double WINDOW_REBAKE = 300.0; // m from the middle

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

Vector3 away_from_pole(const Vector3 &p_direction) {
	return std::abs(p_direction.y) < (real_t)0.9 ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
}

Vector3 snapped_fine(const Vector3 &p_value) {
	return p_value.snapped(Vector3(1, 1, 1) * (real_t)1.0e-7);
}

} // namespace

// The planet's own ground colours as one picture (longitude x latitude), baked on a worker thread: the voxel mesh has no per-vertex colours.
void LabVoxelGround::start_colour_map() {
	// a quick coarse map first, the finer one only once the ground is there: the bake and the terrain share the cores
	map_widths = PackedInt32Array();
	map_widths.push_back(1024);
	map_widths.push_back((double)planet->get_settings()->get_radius() > 1.0e6 ? 2048 : 4096);
	begin_map_stage();
}

void LabVoxelGround::begin_map_stage() {
	const int width = map_widths[0];
	map_widths.remove_at(0);
	map_image = Image::create(width, width / 2, false, Image::FORMAT_RGB8);
	map_rows = width / 2;
	map_started = ticks_ms();
	map_task = WorkerThreadPool::get_singleton()->add_task(Callable(this, "_bake_colour_map").bind(width));
}

void LabVoxelGround::bake_colour_map(int64_t p_width) {
	const Ref<PlanetNoise> noise = planet->get_noise();
	const int64_t height = p_width / 2;
	for (int64_t y = 0; y < height; y++) {
		if (quitting) { // (the scene is going: the image and the noise would be gone under this thread)
			return;
		}
		const double lat = (0.5 - ((double)y + 0.5) / (double)height) * Math_PI;
		PackedVector3Array dirs;
		dirs.resize(p_width);
		for (int64_t x = 0; x < p_width; x++) {
			const double lon = (((double)x + 0.5) / (double)p_width - 0.5) * Math_TAU;
			dirs.set(x, Vector3((real_t)(std::cos(lat) * std::cos(lon)), (real_t)std::sin(lat), (real_t)(std::cos(lat) * std::sin(lon))));
		}
		const PackedFloat32Array heights = noise->heights_of(dirs);
		PackedFloat32Array steeps;
		steeps.resize(p_width);
		steeps.fill((float)map_steep);
		const PackedColorArray colours = noise->colours_of(dirs, heights, steeps);
		for (int64_t x = 0; x < p_width; x++) {
			map_image->set_pixel(x, y, colours[x]);
		}
	}
}

// The walker's place on the planet (m, planet space), from the lab's frame.
Vector3 LabVoxelGround::planet_position(const Vector3 &p_world) const {
	const Ref<PlanetFrame> at = planet->get_frame();
	const PackedFloat64Array anchor = at->get_anchor();
	return at->get_rot().inverse().xform(p_world - at->get_origin_w()) + Vector3((real_t)anchor[0], (real_t)anchor[1], (real_t)anchor[2]);
}

void LabVoxelGround::window_step() {
	if (!ground_ready || user_args().has("--voxel-nowindow")) {
		return;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	if (win_task >= 0) { // (one being baked)
		if (pool->is_task_completed(win_task)) {
			pool->wait_for_task_completion(win_task);
			win_task = -1;
			material->set_shader_parameter("window_map", ImageTexture::create_from_image(win_image));
			material->set_shader_parameter("window_c", win_centre.normalized());
			material->set_shader_parameter("window_e1", win_east);
			material->set_shader_parameter("window_e2", win_north);
			material->set_shader_parameter("window_half", WINDOW_SIDE * 0.5 / (double)planet->get_settings()->get_radius());
			material->set_shader_parameter("use_window", true);
			push_material();
			win_have = true;
			UtilityFunctions::print("VOXEL colour window ready (", win_image->get_width(), " px, ", WINDOW_METRES, " m a pixel) after ", ticks_ms() - win_started, " ms of baking");
		}
		return;
	}
	const Vector3 here = planet_position(player->get_global_position());
	if (win_have && here.distance_to(win_centre) < WINDOW_REBAKE) {
		return;
	}
	win_centre = here;
	const Vector3 up = here.normalized();
	win_east = up.cross(away_from_pole(up)).normalized();
	win_north = up.cross(win_east);
	const int64_t side = (int64_t)(WINDOW_SIDE / WINDOW_METRES);
	win_image = Image::create(side, side, false, Image::FORMAT_RGB8);
	win_started = ticks_ms();
	win_task = pool->add_task(Callable(this, "_bake_window").bind(side, here, win_east, win_north));
}

// The colours of the square round p_middle, with the true steepness from the heights beside each point.
void LabVoxelGround::bake_window(int64_t p_side, const Vector3 &p_middle, const Vector3 &p_east, const Vector3 &p_north) {
	const Ref<PlanetNoise> noise = planet->get_noise();
	const double radius = planet->get_settings()->get_radius();
	const Vector3 up = p_middle.normalized();
	const int64_t padded = p_side + 2;
	const Vector3 origin = up * (real_t)radius;
	PackedVector3Array dirs;
	dirs.resize(padded * padded);
	const double half = (double)p_side * 0.5;
	for (int64_t row = 0; row < padded; row++) {
		const double v = ((double)row - 1.0 - half + 0.5) * WINDOW_METRES;
		for (int64_t column = 0; column < padded; column++) {
			const double u = ((double)column - 1.0 - half + 0.5) * WINDOW_METRES;
			dirs.set(row * padded + column, (origin + p_east * (real_t)u + p_north * (real_t)v).normalized());
		}
	}
	const PackedFloat32Array heights = noise->heights_of(dirs);
	PackedVector3Array picked;
	PackedFloat32Array grounds, steeps;
	picked.resize(p_side * p_side);
	grounds.resize(p_side * p_side);
	steeps.resize(p_side * p_side);
	for (int64_t row = 0; row < p_side; row++) {
		for (int64_t column = 0; column < p_side; column++) {
			const int64_t at = (row + 1) * padded + column + 1;
			const double dx = ((double)heights[at + 1] - (double)heights[at - 1]) / (2.0 * WINDOW_METRES);
			const double dy = ((double)heights[at + padded] - (double)heights[at - padded]) / (2.0 * WINDOW_METRES);
			const int64_t k = row * p_side + column;
			picked.set(k, dirs[at]);
			grounds.set(k, heights[at]);
			steeps.set(k, (float)(1.0 - 1.0 / std::sqrt(1.0 + dx * dx + dy * dy)));
		}
	}
	const PackedColorArray colours = noise->colours_of(picked, grounds, steeps);
	for (int64_t row = 0; row < p_side; row++) { // (the image's y runs the other way from the north axis: the texture is read with q * 0.5 + 0.5)
		for (int64_t column = 0; column < p_side; column++) {
			win_image->set_pixel(column, row, colours[row * p_side + column]);
		}
	}
}

// The terrain gives every block its own copy of the material with the values it had when the block was made: a new material makes it hand out fresh copies.
void LabVoxelGround::push_material() {
	material = material->duplicate();
	terrain->set("material", material);
}

void LabVoxelGround::poll_colour_map() {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	if (map_task < 0 || !pool->is_task_completed(map_task)) {
		return;
	}
	pool->wait_for_task_completion(map_task);
	map_task = -1;
	material->set_shader_parameter("colour_map", ImageTexture::create_from_image(map_image));
	material->set_shader_parameter("use_map", !user_args().has("--voxel-nomap"));
	push_material();
	UtilityFunctions::print("VOXEL colour map ready (", map_image->get_width(), " x ", map_image->get_height(), ") after ", ticks_ms() - map_started, " ms of baking");
}

// The first point along a ray (terrain space) where the voxel value turns negative (solid), by stepping and then halving (VoxelTool.raycast returned nothing).
bool LabVoxelGround::march(Object *p_tool, const Vector3 &p_origin, const Vector3 &p_direction, double p_reach, Vector3 &r_hit) const {
	double previous = 0.0;
	const double stride = 0.4;
	double travelled = stride;
	while (travelled <= p_reach) {
		if ((double)p_tool->call("get_voxel_f_interpolated", p_origin + p_direction * (real_t)travelled) < 0.0) {
			double low = previous;
			double high = travelled;
			for (int i = 0; i < 10; i++) {
				const double middle = (low + high) * 0.5;
				if ((double)p_tool->call("get_voxel_f_interpolated", p_origin + p_direction * (real_t)middle) < 0.0) {
					high = middle;
				} else {
					low = middle;
				}
			}
			r_hit = p_origin + p_direction * (real_t)high;
			return true;
		}
		previous = travelled;
		travelled += stride;
	}
	return false;
}

Vector3 LabVoxelGround::edit(const Vector3 &p_from, const Vector3 &p_ahead, bool p_add) {
	const Variant made = terrain->call("get_voxel_tool");
	Object *tool = made;
	const Vector3 local_from = terrain->to_local(p_from);
	const Vector3 local_ahead = terrain->get_global_transform().basis.inverse().xform(p_ahead).normalized();
	Vector3 at;
	if (!march(tool, local_from, local_ahead, 14.0, at)) {
		return Vector3(INFINITY, INFINITY, INFINITY);
	}
	tool->set("mode", p_add ? 0 : 1); // VoxelTool.MODE_ADD / MODE_REMOVE
	tool->call("do_sphere", at, dig_radius);
	return terrain->to_global(at);
}

// --voxel-probe: where the ground is, 6 m above the player straight down (a dig that came back from the database shows as a lower point).
void LabVoxelGround::probe_step() {
	const Variant made = terrain->call("get_voxel_tool");
	Object *tool = made;
	const Vector3 from = terrain->to_local(player->get_global_position() + Vector3(0, 6, 0));
	const Vector3 down = terrain->get_global_transform().basis.inverse().xform(Vector3(0, -1, 0)).normalized();
	Vector3 at;
	const bool hit = march(tool, from, down, 14.0, at);
	const Variant stock = tool->call("raycast", from, down, 14.0);
	Object *stock_hit = stock.get_type() == Variant::NIL ? nullptr : (Object *)stock;
	UtilityFunctions::print("VOXEL probe: VoxelTool.raycast gives ", stock, " (", stock_hit == nullptr ? String() : UtilityFunctions::str(stock_hit->get("distance")), "); the tool is ",
			tool->get_class());
	UtilityFunctions::print("VOXEL probe: the ground is ", hit ? UtilityFunctions::str(Math::snapped((double)from.distance_to(at), 0.01)) + String(" m below the point 6 m over the player") : String("nothing"));
	const PackedStringArray args = user_args();
	if (args.has("--voxel-caves") || args.has("--voxel-hollow")) { // how hollow the rock is 40-180 m down, in a 300 m square round the player
		Ref<RandomNumberGenerator> rng;
		rng.instantiate();
		rng->set_seed(3);
		int64_t empty = 0;
		const int64_t counted = 3000;
		for (int64_t i = 0; i < counted; i++) {
			const real_t x = (real_t)rng->randf_range(-150, 150);
			const real_t y = (real_t)-rng->randf_range(46.0, 186.0);
			const real_t z = (real_t)rng->randf_range(-150, 150);
			if ((double)tool->call("get_voxel_f_interpolated", from + Vector3(x, y, z)) > 0.0) {
				empty++;
			}
		}
		UtilityFunctions::print("VOXEL probe: ", Math::snapped(100.0 * (double)empty / (double)counted, 0.1), " % of the rock 40-180 m down is hollow");
	}
	get_tree()->quit();
}

// --voxel-dig-test: a dig under the player's feet, then a look at whether they fell in.
void LabVoxelGround::dig_test_step() {
	dig_frame++;
	if (dig_frame == 120) {
		dig_y = player->get_global_position().y;
		const Vector3 worked = edit(player->get_global_position() + Vector3(0, 6, 0), Vector3(0, -1, 0), false);
		String where = "nothing";
		if (!std::isinf(worked.x)) {
			where = UtilityFunctions::str(worked.snapped(Vector3(1, 1, 1) * (real_t)0.1));
		}
		UtilityFunctions::print("VOXEL dig test: dug at ", where);
	} else if (dig_frame == 200) {
		save_edits();
	} else if (dig_frame == 420) {
		CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player);
		UtilityFunctions::print("VOXEL dig test: the player's height ", Math::snapped(dig_y, 0.01), " -> ", Math::snapped((double)player->get_global_position().y, 0.01), " m, on floor ",
				body != nullptr ? Variant(body->is_on_floor()) : Variant("?"));
		get_tree()->quit();
	}
}

// --voxel-surface-check: how far the voxel collision is from the planet's exact height (what the plants stand on), over random spots round the player.
void LabVoxelGround::surface_check() {
	const Ref<PlanetFrame> at_frame = planet->get_frame();
	const PackedFloat64Array anchor_values = at_frame->get_anchor();
	const Vector3 anchor((real_t)anchor_values[0], (real_t)anchor_values[1], (real_t)anchor_values[2]);
	const Basis inverse = at_frame->get_rot().inverse();
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(7);
	const double radius = planet->get_settings()->get_radius();
	double sum = 0.0, worst = 0.0;
	int64_t count = 0, skipped = 0;
	for (int i = 0; i < 400; i++) {
		const real_t x = (real_t)rng->randf_range(-40, 40);
		const real_t z = (real_t)rng->randf_range(-40, 40);
		const Vector3 spot = player->get_global_position() + Vector3(x, 0, z);
		const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(spot + Vector3(0, 80, 0), spot + Vector3(0, -80, 0), 1);
		const Dictionary hit = space->intersect_ray(query);
		if (hit.is_empty() || (Object *)hit.get("collider", Variant()) != (Object *)terrain) { // (a plant or a rock: not the ground)
			skipped++;
			continue;
		}
		const Vector3 planet_point = inverse.xform((Vector3)hit["position"] - at_frame->get_origin_w()) + anchor;
		const Vector3 dir = planet_point.normalized();
		const double exact = radius + planet->get_noise()->height(dir.x, dir.y, dir.z);
		const double gap = std::abs((double)planet_point.length() - exact);
		sum += gap;
		worst = MAX(worst, gap);
		count++;
	}
	UtilityFunctions::print("SURFACE_CHECK spots ", count, " (not the terrain: ", skipped, ") mean ", Math::snapped(sum / MAX((double)count, 1.0), 0.001), " max ", Math::snapped(worst, 0.001));
	get_tree()->quit();
}

// --voxel-find: places worth a picture (a river on land, a steep slope above the sea), as directions for --dir=
void LabVoxelGround::find_places() {
	const Ref<PlanetNoise> noise = planet->get_noise();
	const Ref<PlanetSettings> settings = planet->get_settings();
	const double radius = settings->get_radius();
	const double sea = settings->get_sea_level();
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(5);
	const int64_t n = 80000;
	const double step = 3.0 / radius;
	PackedVector3Array dirs;
	for (int64_t i = 0; i < n; i++) {
		const real_t x = (real_t)rng->randfn();
		const real_t y = (real_t)rng->randfn();
		const real_t z = (real_t)rng->randfn();
		const Vector3 d = Vector3(x, y, z).normalized();
		const Vector3 t1 = d.cross(away_from_pole(d)).normalized();
		dirs.push_back(d);
		dirs.push_back((d + t1 * (real_t)step).normalized());
		dirs.push_back((d + d.cross(t1) * (real_t)step).normalized());
	}
	const PackedFloat32Array h = noise->heights_of(dirs);
	const PackedVector3Array waters = noise->river_waters_of(dirs);
	struct Place {
		double value;
		Vector3 dir;
		double ground;
	};
	std::vector<Place> rivers, slopes;
	std::vector<Vector3> coasts;
	for (int64_t i = 0; i < n; i++) {
		const double h0 = h[i * 3];
		if (h0 < sea + 3.0) {
			if (h0 < sea - 3.0 && h0 > sea - 12.0 && coasts.size() < 3) {
				coasts.push_back(dirs[i * 3]);
			}
			continue;
		}
		const double slope = Math::rad_to_deg(std::atan(std::sqrt(std::pow((double)h[i * 3 + 1] - h0, 2) + std::pow((double)h[i * 3 + 2] - h0, 2)) / 3.0));
		slopes.push_back({ slope, dirs[i * 3], h0 });
		const double surface = waters[i * 3].x;
		if (surface > sea && h0 < surface - 0.02 && surface - h0 < 4.0) { // (a river that sits on its valley, not a sheet hanging over a gorge)
			rivers.push_back({ surface - h0, dirs[i * 3], h0 });
		}
	}
	auto steeper = [](const Place &a, const Place &b) { return a.value > b.value; };
	std::sort(slopes.begin(), slopes.end(), steeper);
	std::sort(rivers.begin(), rivers.end(), steeper);
	UtilityFunctions::print("FIND land points ", (int64_t)slopes.size(), " wet river points ", (int64_t)rivers.size());
	for (const Vector3 &coast : coasts) {
		UtilityFunctions::print("FIND shallow sea --dir=", snapped_fine(coast));
	}
	for (size_t k = 0; k < MIN((size_t)4, slopes.size()); k++) {
		UtilityFunctions::print("FIND slope ", Math::snapped(slopes[k].value, 0.1), " deg  --dir=", snapped_fine(slopes[k].dir), " ground ", Math::snapped(slopes[k].ground, 0.1));
	}
	for (size_t k = 0; k < MIN((size_t)4, rivers.size()); k++) {
		UtilityFunctions::print("FIND river water ", Math::snapped(rivers[k].value, 0.01), " m over the bed  --dir=", snapped_fine(rivers[k].dir), " ground ", Math::snapped(rivers[k].ground, 0.1));
	}
	if (!rivers.empty()) { // the wet ground round the best one: a grid of 6 m over 600 m, the middle of what is wet
		const Vector3 at = rivers[0].dir;
		const Vector3 east = at.cross(away_from_pole(at)).normalized();
		const Vector3 north = at.cross(east);
		PackedVector3Array grid;
		for (int gz = -50; gz < 51; gz++) {
			for (int gx = -50; gx < 51; gx++) {
				grid.push_back((at + (east * (real_t)gx + north * (real_t)gz) * (real_t)(6.0 / radius)).normalized());
			}
		}
		const PackedFloat32Array grid_heights = noise->heights_of(grid);
		const PackedVector3Array grid_waters = noise->river_waters_of(grid);
		int64_t wet = 0;
		Vector3 total;
		for (int64_t k = 0; k < grid.size(); k++) {
			if (grid_waters[k].x > sea && grid_heights[k] < grid_waters[k].x - 0.3) {
				wet++;
				total += grid[k];
			}
		}
		UtilityFunctions::print("FIND river patch: ", wet, " wet spots of ", grid.size(), " (6 m apart); middle --dir=", snapped_fine((total / (real_t)MAX((double)wet, 1.0)).normalized()));
	}
	get_tree()->quit();
}

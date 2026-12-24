// WorldLab: the procedural world to walk in, and the checks that need it built.
#include "lab_world_native.h"

#include "climb_faces_native.h"
#include "planet_support_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/decal.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <map>

using namespace godot;

namespace {

constexpr int LAYER_COUNT = 5; // PlantSpecies::Layer

struct View {
	Vector3 from, to;
};

const View VIEWS[5] = {
	{ Vector3(0.0, 14.0, 40.0), Vector3(0.0, 4.0, -40.0) },
	{ Vector3(60.0, 40.0, 60.0), Vector3(-40.0, 0.0, -40.0) },
	{ Vector3(-80.0, 70.0, 80.0), Vector3(40.0, 10.0, -60.0) },
	{ Vector3(10.0, 5.2, 12.0), Vector3(40.0, 4.0, -30.0) },
	{ Vector3(-30.0, 9.0, 20.0), Vector3(-10.0, 4.0, -40.0) },
};

int weather_index(const String &p_name) {
	const PackedStringArray names = String("CLEAR,CLOUDY,RAIN,STORM,FOG,SNOW").split(",");
	return names.find(p_name.to_upper());
}

// The tiles of one square ring around the origin's tile, one after the other: `p_each` answers true to stop.
template <typename F>
bool over_rings(int p_rings, F &&p_each) {
	for (int ring = 0; ring < p_rings; ring++) {
		for (int dz = -ring; dz <= ring; dz++) {
			for (int dx = -ring; dx <= ring; dx++) {
				if (MAX(Math::abs(dx), Math::abs(dz)) == ring && p_each(Vector2i(dx, dz))) {
					return true;
				}
			}
		}
	}
	return false;
}

// Out from a wall hold, along the ground.
Vector3 outward(const Node3D *p_hold) {
	return p_hold->get_global_basis().get_column(2).slide(Vector3(0, 1, 0)).normalized();
}

int percent(double p_part, double p_whole) {
	return (int)Math::round(100.0 * p_part / p_whole);
}

} // namespace

void WorldLab::_ready() {
	checking = lab_flag("--world-check");
	shots = lab_flag("--world-shots");
	ground_views = lab_flag("--ground");
	fauna_view = lab_flag("--fauna");
	splash_view = lab_flag("--splash-view");
	prints_view = lab_flag("--prints-view");
	perf = lab_flag("--perf");
	tower_test = lab_flag("--tower-check");
	swim_test = lab_flag("--swim");
	out = lab_argument("--out", "/tmp");
	seed_value = lab_argument("--seed", "1337").to_int();
	const PackedStringArray parts = lab_argument("--at").split(",");
	if (parts.size() >= 2) {
		spot_at = Vector2(parts[0].to_float(), parts[1].to_float());
	}
	world = memnew(ProceduralWorld);
	Ref<WorldSettings> settings;
	settings.instantiate();
	settings->set_world_seed(seed_value);
	world->set_settings(settings);
	world->set_time_of_day(lab_argument("--hour", "10").to_float());
	world->set_autumn(lab_flag("--autumn") ? 1.0 : 0.0);
	world->set_realism(lab_flag("--realistic") ? 1.0 : 0.0);
	add_child(world);
	const int wanted = weather_index(lab_argument("--weather"));
	if (wanted >= 0) {
		world->get_weather()->snap(wanted);
	}
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<Player>(scene->instantiate());
	add_child(player);
	world->set_target(player);
	world->get_generator()->set_chunks_per_frame(4);
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	if (tower_test) {
		tower_spot = find_structure(WorldStructures::TOWER);
		spot_at = tower_spot + Vector2(0.0, 28.0);
	}
	if (swim_test) {
		spot_at = find_deep_water();
	}
	const Vector3 spot(spot_at.x, swim_test ? 1.5 : world->ground_height(spot_at.x, spot_at.y) + 0.5, spot_at.y);
	player->set_global_position(spot);
	world->build_around(spot);
	if (tower_test) {
		start_tower_test();
	}
	UtilityFunctions::print(vformat("WORLD built %d chunks in %d ms", world->get_generator()->get_chunks().size(), Time::get_singleton()->get_ticks_msec() - started));
	if (checking || lab_flag("--flora")) {
		print_flora();
	}
	if (checking || lab_flag("--calm")) {
		print_calm();
	}
	if (lab_flag("--biomes")) {
		print_biomes();
	}
	if (lab_flag("--structures")) {
		print_structures();
	}
	if (lab_flag("--lakes")) {
		print_lakes();
	}
	if (lab_flag("--rivers")) {
		print_rivers();
	}
	if (shots) {
		camera = memnew(Camera3D);
		camera->set_far(900.0);
		add_child(camera);
		camera->make_current();
	}
}

void WorldLab::_physics_process(double p_delta) {
	frame++;
	if (tower_test) {
		run_tower_test();
	}
	const Vector3 at = player->get_global_position();
	if (swim_test && frame == 300) {
		const double float_y = world->get_settings()->get_sea_level() - WorldSwim::float_depth();
		const bool swimming = world->get_swim()->get_swimming();
		UtilityFunctions::print(vformat("SWIM_CHECK %s swimming=%s y=%.2f (floats at %.2f) ground=%.1f", swimming && Math::abs(at.y - float_y) < 0.6 ? "PASS" : "FAIL",
				swimming, at.y, float_y, world->ground_height(at.x, at.z)));
		get_tree()->quit();
	}
	if (checking && frame == 90) {
		const double ground = world->ground_height(at.x, at.z);
		const bool standing = Math::abs(at.y - ground) < 0.3 && player->is_on_floor();
		UtilityFunctions::print(vformat("WORLD_CHECK %s chunks=%d player_y=%.2f ground=%.2f", standing ? "PASS" : "FAIL",
				world->get_generator()->get_chunks().size(), at.y, ground));
		get_tree()->quit();
	}
}

void WorldLab::_process(double p_delta) {
	if (perf) {
		run_perf(p_delta);
	}
	if (!shots || frame < 20) {
		return;
	}
	if (splash_view || prints_view) {
		special_view();
		return;
	}
	if (fauna_view) {
		const Node3D *animal = Object::cast_to<Node3D>(world->get_fauna()->get_animals()[shot_index % 2 * 9]);
		const Vector3 at = animal->get_global_position();
		camera->look_at_from_position(at + Vector3(5.0, 2.2, 5.0), at + Vector3(0.0, 1.0, 0.0));
	} else if (ground_views) {
		// eye height on the spot, looking along a compass direction
		const double yaw = (double)shot_index * Math_PI * 0.5;
		const Vector3 eye(spot_at.x, world->ground_height(spot_at.x, spot_at.y) + 2.2, spot_at.y);
		camera->look_at_from_position(eye, eye + Vector3(Math::sin(yaw), -0.05, -Math::cos(yaw)) * 30.0);
	} else {
		Vector3 from = VIEWS[shot_index].from + Vector3(spot_at.x, 0.0, spot_at.y);
		Vector3 to = VIEWS[shot_index].to + Vector3(spot_at.x, 0.0, spot_at.y);
		from.y += world->ground_height(from.x, from.z) - 3.0;
		to.y += world->ground_height(to.x, to.z) - 3.0;
		camera->look_at_from_position(from, to);
	}
	if (frame % 30 == 0) {
		save_view(vformat("world_%d.png", shot_index));
		shot_index++;
		if (shot_index >= (ground_views || fauna_view ? 4 : 5)) {
			get_tree()->quit();
		}
	}
}

// How many different species the built tiles grow, and in how many layers. A world that plants one or two species everywhere is a regression.
void WorldLab::print_flora() {
	std::map<int64_t, int64_t> seen; // species id -> instances
	const Ref<SpeciesRegistry> registry = SpeciesRegistry::for_settings(world->get_settings().ptr());
	const Array nodes = get_tree()->get_nodes_in_group("world_flora");
	for (int i = 0; i < nodes.size(); i++) {
		const MultiMeshInstance3D *node = Object::cast_to<MultiMeshInstance3D>(nodes[i]);
		const int64_t id = node->get_meta("species", 0);
		if (id > 0) {
			seen[id] += node->get_multimesh()->get_instance_count();
		}
	}
	Dictionary layers;
	PackedStringArray rows;
	for (const auto &[id, count] : seen) {
		const Ref<PlantSpecies> one = registry->by_id(id);
		layers[one->layer()] = true;
		rows.push_back(vformat("%s x%d", one->common_name, count));
	}
	rows.sort();
	const bool enough = seen.size() >= 14 && layers.size() == LAYER_COUNT;
	UtilityFunctions::print(vformat("FLORA_CHECK %s species=%d of %d layers=%d/%d", enough ? "PASS" : "FAIL", (int64_t)seen.size(), registry->get_species().size(),
			layers.size(), LAYER_COUNT));
	if (lab_flag("--flora")) {
		UtilityFunctions::print("  ", String(", ").join(rows));
	}
}

// The water calm map (how much of the sea's waves a spot gets): over maps scattered around the origin, open sea must come out lively and enclosed or
// shallow water calm. A map that is all one or the other is a regression. Only water texels (at least 1 m under the sea) are counted.
void WorldLab::print_calm() {
	const Ref<TerrainNoise> terrain = world->get_generator()->get_noise();
	Ref<ShaderMaterial> material;
	material.instantiate();
	const Ref<WaterCalmMap> calm = WaterCalmMap::create(material);
	const double sea = world->get_settings()->get_sea_level(), size = WaterCalmMap::cell_size();
	const int count = WaterCalmMap::cell_count();
	calm->set_terrain(terrain);
	calm->set_sea_level(sea);
	int lively = 0, quiet = 0, between = 0;
	for (int dz = -3; dz < 4; dz++) {
		for (int dx = -3; dx < 4; dx++) {
			const Vector2 middle = Vector2(dx, dz) * 900.0;
			const PackedByteArray cells = calm->cells(middle, terrain);
			const Vector2 corner = middle - Vector2(1, 1) * (real_t)(count * size * 0.5);
			for (int index = 0; index < cells.size(); index++) {
				const double x = corner.x + ((double)(index % count) + 0.5) * size;
				const double z = corner.y + ((double)(index / count) + 0.5) * size;
				if (terrain->base_height(x, z) > sea - 1.0) {
					continue;
				}
				(cells[index] >= 230 ? lively : (cells[index] <= 90 ? quiet : between))++;
			}
		}
	}
	UtilityFunctions::print(vformat("CALM_CHECK %s water texels: lively=%d calm=%d between=%d", lively > 3000 && quiet > 3000 ? "PASS" : "FAIL", lively, quiet, between));
}

// How much of the map each biome takes (a 70 x 70 sample over +-1400 m), and the height range.
void WorldLab::print_biomes() {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	const double sea = world->get_settings()->get_sea_level();
	Dictionary counts, examples; // (Dictionaries keep the order they were filled in, as the printed list wants)
	double lowest = INFINITY, highest = -INFINITY;
	const int samples = 70 * 70;
	int under = 0;
	for (int row = 0; row < 70; row++) {
		for (int column = 0; column < 70; column++) {
			const double x = ((double)column / 69.0 - 0.5) * 2800.0;
			const double z = ((double)row / 69.0 - 0.5) * 2800.0;
			const double ground = world->ground_height(x, z), slope = noise->slope(x, z);
			lowest = MIN(lowest, ground);
			highest = MAX(highest, ground);
			under += ground < sea ? 1 : 0;
			const String name = TerrainNoise::biome_name(noise->biome(x, z, ground, slope));
			counts[name] = (int64_t)counts.get(name, 0) + 1;
			if (slope < 0.25 && ground > sea + 2.0) {
				examples[name] = Vector2(Math::round(x), Math::round(z));
			}
		}
	}
	PackedStringArray parts;
	const Array names = counts.keys(), shown = examples.keys();
	for (int i = 0; i < names.size(); i++) {
		parts.push_back(vformat("%s %d%%", names[i], percent(counts[names[i]], samples)));
	}
	for (int i = 0; i < shown.size(); i++) {
		const Vector2 at = examples[shown[i]];
		UtilityFunctions::print(vformat("  AT %s --at=%d,%d", shown[i], (int64_t)at.x, (int64_t)at.y));
	}
	UtilityFunctions::print(vformat("BIOMES seed %d: %s  water %d%%  height %.1f..%.1f", seed_value, String(", ").join(parts), percent(under, samples), lowest, highest));
}

// Walks the player across the world (tiles stream in as it goes) and prints the frame times.
void WorldLab::run_perf(double p_delta) {
	const uint64_t now = Time::get_singleton()->get_ticks_usec();
	const double real = (double)(now - last_usec) / 1000.0;
	last_usec = now;
	walked += p_delta;
	const double x = walked * 8.0;
	player->set_global_position(Vector3(x, world->ground_height(x, 0.0) + 0.3, 0.0));
	player->set_velocity(Vector3());
	if (walked > 1.0) { // the first second is the start-up
		perf_times.push_back(real);
	}
	if (perf_times.size() >= 900) {
		std::sort(perf_times.begin(), perf_times.end());
		double total = 0.0;
		for (const double time : perf_times) {
			total += time;
		}
		UtilityFunctions::print(vformat("PERF avg %.1f ms  p99 %.1f ms  worst %.1f ms  tiles %d", total / (double)perf_times.size(),
				perf_times[(size_t)(perf_times.size() * 0.99)], perf_times.back(), world->get_generator()->get_chunks().size()));
		get_tree()->quit();
	}
}

// The nearest spot to the origin where the sea is more than 6 m deep (rings out from the origin).
Vector2 WorldLab::find_deep_water() {
	for (int radius = 20; radius < 1500; radius += 20) {
		for (int degrees = 0; degrees < 360; degrees += 20) {
			const Vector2 point = Vector2(radius, 0.0).rotated(Math::deg_to_rad((double)degrees));
			if (world->ground_height(point.x, point.y) < world->get_settings()->get_sea_level() - 6.0) {
				return point;
			}
		}
	}
	return Vector2();
}

// The nearest structure of each kind to the origin: `--at=x,z` shows where to look.
void WorldLab::print_structures() {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	Dictionary found;
	over_rings(25, [&](const Vector2i &p_tile) {
		const Dictionary plan = WorldStructures::plan(p_tile, noise);
		if (!plan.is_empty()) {
			const String name = WorldStructures::kind_name(plan["kind"]);
			if (!found.has(name)) {
				const Vector3 at = plan["position"];
				found[name] = at;
				UtilityFunctions::print(vformat("STRUCTURE %s --at=%d,%d", name, (int64_t)at.x, (int64_t)at.z));
			}
		}
		return false;
	});
}

// The nearest structure of a kind to the origin (x, z).
Vector2 WorldLab::find_structure(int p_kind) {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	Vector2 found;
	over_rings(25, [&](const Vector2i &p_tile) {
		const Dictionary plan = WorldStructures::plan(p_tile, noise);
		if (plan.is_empty() || (int)plan["kind"] != p_kind) {
			return false;
		}
		const Vector3 at = plan["position"];
		found = Vector2(at.x, at.z);
		return true;
	});
	return found;
}

// `--tower-check`: climbing the holds on the ruined tower (the first structure of that kind).
void WorldLab::start_tower_test() {
	PlayerClimbInstall::install(player);
	const Vector3 tower_at(tower_spot.x, 0.0, tower_spot.y);
	double best = INFINITY;
	const Array holds = get_tree()->get_nodes_in_group("climb_hold");
	for (int i = 0; i < holds.size(); i++) {
		Node3D *hold = Object::cast_to<Node3D>(holds[i]);
		if (hold != nullptr && hold->get_global_position().distance_to(tower_at) < best) {
			best = hold->get_global_position().distance_to(tower_at);
			tower_hold = hold;
		}
	}
	if (tower_hold == nullptr) {
		UtilityFunctions::print("TOWER_CHECK FAIL no climbing holds found on the tower");
		tower_test = false;
		get_tree()->quit();
		return;
	}
	const Vector3 away = outward(tower_hold);
	Vector3 start = tower_hold->get_global_position() + away * 2.2;
	start.y = world->ground_height(start.x, start.z) + 0.1;
	player->set_global_position(start);
	player->set_velocity(Vector3());
	Vector3 turned = player->get_rotation();
	turned.y = Math::atan2(away.x, away.z); // face the wall, view and body together
	player->set_rotation(turned);
	player->_look_yaw = 0.0;
	player->head->set_rotation(player->head->get_rotation() * Vector3(1, 0, 1));
	player->third_person_arm->set_rotation(player->third_person_arm->get_rotation() * Vector3(1, 0, 1));
	tower_start_y = start.y;
}

void WorldLab::run_tower_test() {
	tower_frame++;
	if (tower_frame < 90) { // settle on the ground first
		return;
	}
	switch (tower_state) {
		case TOWER_RUN: { // hop onto the wall: put the player in the air right at the holds, as a jump would
			Vector3 at = tower_hold->get_global_position() + outward(tower_hold) * 0.55;
			at.y = world->ground_height(at.x, at.z) + 1.0;
			player->set_global_position(at);
			player->set_velocity(Vector3());
			tower_state = TOWER_JUMP;
			tower_frame = 90;
		} break;
		case TOWER_JUMP:
			player->movement_input_override = Vector2();
			if (player->climb->state == PlayerClimb::WALL) {
				tower_state = TOWER_CLIMB;
				tower_frame = 90;
			} else if (tower_frame > 90 + 150) {
				finish_tower_test("never caught a hold");
			}
			break;
		case TOWER_CLIMB:
			player->movement_input_override = Vector2(0.0, -1.0);
			if (tower_frame > 90 + 420) {
				finish_tower_test("");
			}
			break;
	}
}

void WorldLab::finish_tower_test(String p_failure) {
	const double gained = player->get_global_position().y - tower_start_y;
	if (p_failure.is_empty() && gained < 3.0) {
		p_failure = vformat("climbed only %.1f m", gained);
	}
	UtilityFunctions::print(vformat("TOWER_CHECK %s gained=%.1f m state=%d %s", p_failure.is_empty() ? "PASS" : "FAIL", gained, player->climb->state, p_failure));
	tower_test = false;
	get_tree()->quit();
}

// The lakes in the 7 x 7 cells around the origin: `--at=x,z` puts the camera there.
void WorldLab::print_lakes() {
	for (int cz = -3; cz < 4; cz++) {
		for (int cx = -3; cx < 4; cx++) {
			const LakeInfo lake = world->get_generator()->get_noise()->lake_in(cx, cz);
			if (lake.valid) {
				UtilityFunctions::print(vformat("LAKE --at=%d,%d radius %.0f level %.1f", (int64_t)lake.center.x, (int64_t)lake.center.y, lake.radius, lake.level));
			}
		}
	}
}

// Where rivers run: a point on the water in each 256 m square within 1.5 km (`--at=x,z`), and the biggest drops.
void WorldLab::print_rivers() {
	const Ref<WorldRivers> rivers = world->get_generator()->get_noise()->get_rivers();
	const double side = 256.0;
	int shown = 0, falls = 0;
	for (const bool drops : { false, true }) {
		for (int gz = -6; gz < 6; gz++) {
			for (int gx = -6; gx < 6; gx++) {
				const Rect2 square(Vector2(gx, gz) * (real_t)side, Vector2(side, side));
				for (const RiverSegment &segment : rivers->segments_in(square.position, side)) {
					if (!square.has_point(segment.a)) {
						continue;
					}
					const int64_t x = (int64_t)segment.a.x, z = (int64_t)segment.a.y;
					const double drop = segment.surface_a - segment.surface_b;
					if (drops && drop > 2.2 && falls < 4) {
						UtilityFunctions::print(vformat("WATERFALL --at=%d,%d drop %.1f m", x, z, drop));
						falls++;
					} else if (!drops && shown < 12 && segment.width_a > 4.0) {
						UtilityFunctions::print(vformat("RIVER --at=%d,%d width %.1f surface %.1f", x, z, segment.width_a, segment.surface_a));
						shown++;
						break;
					}
				}
			}
		}
	}
	UtilityFunctions::print(vformat("RIVER_CHECK %s rivers=%d", shown > 0 ? "PASS" : "FAIL", shown));
}

// `--splash-view` (with `--swim`): beside the player as it hits the water. `--prints-view`: the player walks forward through fresh snow, then the camera
// looks back.
void WorldLab::special_view() {
	const Vector3 at = player->get_global_position();
	if (prints_view) {
		if (frame == 21) {
			world->get_weather()->snap(WorldWeather::SNOW);
		}
		player->movement_input_override = frame < 380 ? Vector2(0.0, -1.0) : Vector2();
		// from above the tree tops, looking down at the trail just walked
		const Array decals = world->get_footprints()->get_decals();
		const Decal *last = Object::cast_to<Decal>(decals[(world->get_footprints()->get_next() + 59) % 60]);
		const Vector3 trail = last->get_global_position() - Vector3(0.0, 0.5, 0.0) + player->get_global_basis().get_column(2) * 1.6;
		camera->look_at_from_position(trail + Vector3(0.0, 3.2, 1.2), trail);
		if (frame == 395) {
			get_tree()->call_group("world_flora", "hide"); // plants out of the way, only prints and snow
		}
		if (frame == 400 || frame == 420) {
			save_view(vformat("special_%d.png", frame));
		}
		if (frame == 430) {
			int shown = 0;
			for (int i = 0; i < decals.size(); i++) {
				shown += Object::cast_to<Decal>(decals[i])->is_visible() ? 1 : 0;
			}
			UtilityFunctions::print(vformat("PRINTS visible=%d", shown));
		}
	} else {
		camera->look_at_from_position(at + Vector3(3.0, 1.6, 3.0), at + Vector3(0.0, 0.2, 0.0));
		for (const int moment : { 64, 72, 84, 100, 140, 200 }) {
			if (frame == moment) {
				save_view(vformat("special_%d.png", frame));
			}
		}
	}
	if (frame > 430) {
		get_tree()->quit();
	}
}

void WorldLab::save_view(const String &p_name) {
	get_viewport()->get_texture()->get_image()->save_png(out.path_join(p_name));
}

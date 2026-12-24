// The checks of tests/manual/world: branches, character swap, ground surface, steep slopes, render cost, plant bench.
#include "check_world_native.h"

#include "character_catalog_native.h"
#include "foot_ik_modifier_native.h"
#include "plant_mesh_native.h"
#include "plant_species_native.h"
#include "player_body_native.h"
#include "species_registry_native.h"
#include "tree_archetypes_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/height_map_shape3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

ProceduralWorld *new_world(Node *p_parent, int64_t p_seed, double p_realism) {
	ProceduralWorld *world = memnew(ProceduralWorld);
	Ref<WorldSettings> settings;
	settings.instantiate();
	settings->set_world_seed(p_seed);
	world->set_settings(settings);
	if (p_realism >= 0.0) {
		world->set_realism(p_realism);
	}
	p_parent->add_child(world);
	return world;
}

Player *new_player(Node *p_parent) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	Player *player = Object::cast_to<Player>(scene->instantiate());
	p_parent->add_child(player);
	return player;
}

double mean_of(const std::vector<double> &p_values) {
	double total = 0.0;
	for (const double value : p_values) {
		total += value;
	}
	return total / MAX((double)p_values.size(), 1.0);
}

double worst_of(const std::vector<double> &p_values) {
	double worst = 0.0;
	for (const double value : p_values) {
		worst = MAX(worst, value);
	}
	return worst;
}

// The points of a search in rings round the start: 16 directions a ring, each ring turned a little.
Vector2 ring_point(int p_ring, int p_index, double p_twist) {
	return Vector2::from_angle(Math_TAU * (double)p_index / 16.0 + (double)p_ring * p_twist) * (real_t)p_ring;
}

} // namespace

int WorldBranchCheck::run() {
	bool ok = true;
	int trees = 0;
	Dictionary seen;
	const Array species = SpeciesRegistry::create(8, 36)->get_species();
	for (int s = 0; s < species.size(); s++) {
		const Ref<PlantSpecies> one = species[s];
		if (one->is_tree() ? trees >= 6 : seen.has(one->form)) {
			continue; // (six trees, and one of each other growth form)
		}
		seen[one->form] = true;
		trees++;
		const Ref<ArrayMesh> mesh = PlantMeshes::build(one, 0, true);
		const PackedFloat32Array table = mesh->get_meta("branches", PackedFloat32Array());
		if (table.is_empty()) {
			UtilityFunctions::print(vformat("BRANCH_CHECK (nothing to bend) %s", one->summary().substr(0, 40)));
			ok = ok && !one->is_tree();
			continue;
		}
		const Array arrays = mesh->surface_get_arrays(0);
		const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
		const PackedFloat32Array ids = arrays[Mesh::ARRAY_CUSTOM0];
		const int count = table.size() / 10;
		int moving = 0, near_ones = 0;
		double farthest = 0.0;
		for (int index = 0; index < points.size(); index++) {
			const int id = (int)ids[index];
			if (id <= 0) {
				continue;
			}
			if (id >= count) {
				UtilityFunctions::print(vformat("BRANCH_CHECK id %d out of %d", id, count));
				ok = false;
				break;
			}
			moving++;
			const int row = id * 10;
			const Vector3 foot(table[row + 2], table[row + 3], table[row + 4]);
			const Vector3 tip(table[row + 5], table[row + 6], table[row + 7]);
			const Vector3 closest = Geometry3D::get_singleton()->get_closest_point_to_segment(points[index], foot, tip);
			const double gap = points[index].distance_to(closest);
			farthest = MAX(farthest, gap);
			// (a leaf mass hangs about a branch tip)
			if (gap < 0.6 + (double)table[row + 8] * 2.0 + (double)table[row + 9] * 0.7) {
				near_ones++;
			}
		}
		const double share = (double)near_ones / MAX((double)moving, 1.0);
		UtilityFunctions::print(vformat("BRANCH_CHECK %-22s branches=%d vertices=%d moving=%.0f%% near=%.0f%% farthest=%.1f m", one->common_name, count - 1, points.size(),
				100.0 * moving / points.size(), 100.0 * share, farthest));
		ok = ok && count > 3 && share > 0.8 && moving > points.size() / 4;
	}
	UtilityFunctions::print("BRANCH_CHECK ", ok && trees > 0 ? "PASS" : "FAIL");
	return ok ? 0 : 1;
}

int WorldPlantBench::run() {
	const Array species = SpeciesRegistry::create(8, 36)->get_species();
	for (const bool detailed : { false, true }) {
		uint64_t spent = 0;
		int64_t triangles = 0;
		for (int s = 0; s < species.size(); s++) {
			const Ref<PlantSpecies> one = species[s];
			if (one->form == PlantSpecies::MUSHROOM) {
				continue;
			}
			for (int variant = 0; variant < 3; variant++) {
				Ref<RandomNumberGenerator> rng;
				rng.instantiate();
				rng->set_seed(one->seed * 31 + variant * 104729 + 17);
				const Ref<TreeGenome> genome = TreeArchetypes::for_species(one);
				Ref<PlantMeshNative> grower;
				const uint64_t start = Time::get_singleton()->get_ticks_usec();
				grower.instantiate();
				const Dictionary grown = grower->grow(genome->to_dictionary(), rng->get_seed(), detailed, false, one->is_tree() ? 0 : 1, true);
				spent += Time::get_singleton()->get_ticks_usec() - start;
				triangles += (int64_t)grown["triangles"];
			}
		}
		UtilityFunctions::print(vformat("detailed=%s native %d ms (%d tris)", detailed, spent / 1000, triangles));
	}
	return 0;
}

int WorldSwapCheck::v2_count(const Player *p_player) {
	int count = 0;
	const Array children = p_player->skeleton->get_children();
	for (int i = 0; i < children.size(); i++) {
		const FootIKV2Modifier *modifier = Object::cast_to<FootIKV2Modifier>(children[i]);
		count += modifier != nullptr && modifier->get_enabled() ? 1 : 0;
	}
	return count;
}

LabTask WorldSwapCheck::play() {
	co_await lab_process_frame(this);
	const Ref<PackedScene> level_scene = ResourceLoader::get_singleton()->load("res://levels/procedural_world.tscn");
	Node *level = level_scene->instantiate();
	add_child(level);
	co_await lab_physics_frames(this, 20);
	Player *player = Object::cast_to<Player>(level->get("player"));
	const int before = v2_count(player);
	int swaps = 0, after = before;
	const Array all = CharacterCatalog::list_all().values();
	for (int i = 0; i < all.size(); i++) {
		const Dictionary info = all[i];
		const String path = info.get("model_path", "");
		if (!ResourceLoader::get_singleton()->exists(path)) {
			continue;
		}
		const String name = info.get("display_name", path);
		const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(path);
		Node *probe = scene->instantiate();
		const bool has_skeleton = probe->find_child("Skeleton3D", true, false) != nullptr;
		memdelete(probe);
		if (!has_skeleton) {
			UtilityFunctions::print(vformat("  skipped %s (no Skeleton3D)", name));
			continue;
		}
		player->body->swap_character(scene);
		co_await lab_physics_frames(this, 10);
		swaps++;
		after = v2_count(player);
		UtilityFunctions::print(vformat("  swapped to %s: v2 modifiers %d", name, after));
		if (after != 1) {
			break;
		}
	}
	const bool ok = before == 1 && swaps > 0 && after == 1;
	UtilityFunctions::print(vformat("WORLD_SWAP_CHECK %s (v2 before %d, after %d, %d swaps)", ok ? "PASS" : "FAIL", before, after, swaps));
	get_tree()->quit(ok ? 0 : 1);
}

LabTask WorldSurfaceCheck::play() {
	const double limit = 0.01; // m the two surfaces may differ
	int failures = 0;
	ProceduralWorld *world = new_world(this, 1337, -1.0);
	Node3D *marker = memnew(Node3D);
	add_child(marker);
	world->set_target(marker);
	world->get_generator()->set_chunks_per_frame(8);
	const double step = world->get_settings()->get_cell_size();
	const Vector2 spots[4] = { Vector2(300, 300), Vector2(-420, 260), Vector2(800, -200), Vector2(120, -640) };
	for (const Vector2 &spot : spots) {
		marker->set_global_position(Vector3(spot.x, world->ground_height(spot.x, spot.y) + 1.0, spot.y));
		world->build_around(marker->get_global_position());
		co_await lab_physics_frames(this, 2);
		PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
		std::vector<double> diffs;
		const Vector2 origin(UtilityFunctions::snappedf(spot.x, step), UtilityFunctions::snappedf(spot.y, step));
		for (int row = -40; row < 40; row++) {
			for (int column = -40; column < 40; column++) {
				const double x = origin.x + ((double)column + 0.5) * step;
				const double z = origin.y + ((double)row + 0.5) * step;
				const Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(Vector3(x, 200.0, z), Vector3(x, -100.0, z), 1));
				if (hit.is_empty()) {
					continue;
				}
				CollisionObject3D *body = Object::cast_to<CollisionObject3D>(hit["collider"]);
				const Ref<HeightMapShape3D> ground = body->shape_owner_get_shape(body->shape_find_owner(hit["shape"]), 0);
				if (ground.is_null()) {
					continue;
				}
				const double seen = visible_height(world, x, z);
				if (!Math::is_nan(seen)) {
					diffs.push_back(Math::abs((double)Vector3(hit["position"]).y - seen));
				}
			}
		}
		if (diffs.empty()) {
			failures++;
			UtilityFunctions::print(vformat("  spot %s: no terrain cells found", spot));
			continue;
		}
		std::sort(diffs.begin(), diffs.end());
		const int over = std::count_if(diffs.begin(), diffs.end(), [](double p_diff) { return p_diff > 0.02; });
		const double worst = diffs.back();
		failures += worst > limit ? 1 : 0;
		UtilityFunctions::print(vformat("  spot %s cells=%d mean=%.2f cm  p95=%.2f cm  worst=%.2f cm  over 2 cm: %d", spot, (int64_t)diffs.size(), mean_of(diffs) * 100.0,
				diffs[(size_t)(diffs.size() * 0.95)] * 100.0, worst * 100.0, over));
	}
	UtilityFunctions::print("WORLD_SURFACE_CHECK ", failures == 0 ? String("PASS") : vformat("FAIL (%d spots)", failures));
	get_tree()->quit(failures == 0 ? 0 : 1);
}

// Height of the visible ground mesh at (x, z): a ray at the chunk's own terrain mesh (NAN if none).
double WorldSurfaceCheck::visible_height(ProceduralWorld *p_world, double p_x, double p_z) {
	const double size = p_world->get_settings()->get_chunk_size();
	const Vector2i coord((int)Math::floor(p_x / size), (int)Math::floor(p_z / size));
	const TerrainChunk *chunk = Object::cast_to<TerrainChunk>(p_world->get_generator()->get_chunks().get(coord, Variant()));
	if (chunk == nullptr) {
		return NAN;
	}
	if (!triangle_meshes.has(coord)) {
		triangle_meshes[coord] = Object::cast_to<MeshInstance3D>(chunk->get_child(0))->get_mesh()->generate_triangle_mesh();
	}
	const Ref<TriangleMesh> triangles = triangle_meshes[coord];
	const Vector3 local(p_x - chunk->get_position().x, 300.0, p_z - chunk->get_position().z);
	const Dictionary found = triangles->intersect_ray(local, Vector3(0, -1, 0));
	return found.is_empty() ? NAN : (double)Vector3(found["position"]).y;
}

LabTask WorldSteepCheck::play() {
	const int64_t seed_value = lab_argument("--seed", "1337").to_int();
	world = new_world(this, seed_value, -1.0);
	player = new_player(this);
	world->set_target(player);
	world->get_generator()->set_chunks_per_frame(8);
	co_await lab_process_frame(this);
	UtilityFunctions::print(vformat("WORLD_STEEP_CHECK seed %d floor_max_angle %.0f deg", seed_value, Math::rad_to_deg((double)player->get_floor_max_angle())));
	const Vector2 bands[5] = { Vector2(10.0, 25.0), Vector2(30.0, 40.0), Vector2(46.0, 55.0), Vector2(55.0, 65.0), Vector2(65.0, 80.0) };
	for (const Vector2 &band : bands) {
		const std::vector<Vector2> spots = find_spots(band.x, band.y);
		for (const Vector2 &spot : spots) {
			co_await walk_uphill(spot);
		}
	}
	UtilityFunctions::print(vformat("WORLD_STEEP_CHECK %s", failures == 0 ? String("PASS") : vformat("FAIL (%d slopes)", failures)));
	get_tree()->quit(failures == 0 ? 0 : 1);
}

Vector2 WorldSteepCheck::gradient(const Vector2 &p_at) const {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	const double x = p_at.x, y = p_at.y;
	return Vector2(noise->height(x + 0.5, y) - noise->height(x - 0.5, y), noise->height(x, y + 0.5) - noise->height(x, y - 0.5));
}

double WorldSteepCheck::angle_deg(const Vector2 &p_at) const {
	return Math::rad_to_deg(Math::atan((double)gradient(p_at).length()));
}

std::vector<Vector2> WorldSteepCheck::find_spots(double p_from, double p_to) const {
	std::vector<Vector2> spots;
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	for (int ring = 40; ring < 1800; ring += 23) {
		for (int index = 0; index < 16; index++) {
			const Vector2 at = ring_point(ring, index, 0.61);
			if (noise->height(at.x, at.y) < world->get_settings()->get_sea_level() + 5.0) {
				continue;
			}
			const double angle = angle_deg(at);
			if (angle >= p_from && angle < p_to) {
				spots.push_back(at);
				if (spots.size() >= 6) {
					return spots;
				}
			}
		}
	}
	return spots;
}

LabTask WorldSteepCheck::walk_uphill(Vector2 p_at) {
	const int walk_frames = 120;
	const Vector2 uphill = gradient(p_at).normalized();
	const Vector3 start(p_at.x, world->get_generator()->get_noise()->height(p_at.x, p_at.y) + 0.4, p_at.y);
	player->set_global_position(start);
	player->set_velocity(Vector3());
	Vector3 turned = player->get_rotation();
	turned.y = Math::atan2(-uphill.x, -uphill.y); // Godot's forward is -Z
	player->set_rotation(turned);
	world->build_around(start);
	co_await lab_physics_frames(this, 40);
	const Vector3 begin = player->get_global_position();
	int floor_frames = 0;
	double air_climb = 0.0, last_y = begin.y;
	Input::get_singleton()->action_press("move_forward", 1.0);
	for (int frame = 0; frame < walk_frames; frame++) {
		co_await lab_physics_frame(this);
		const double y = player->get_global_position().y;
		if (player->is_on_floor()) {
			floor_frames++;
		} else {
			air_climb += MAX(y - last_y, 0.0);
		}
		last_y = y;
	}
	Input::get_singleton()->action_release("move_forward");
	const Vector3 moved = player->get_global_position() - begin;
	const double along = Vector2(moved.x, moved.z).dot(uphill);
	const AnimationPlayer *anim = player->body->anim_player;
	failures += air_climb > 0.05 ? 1 : 0;
	UtilityFunctions::print(vformat("  slope %4.1f deg  uphill %+5.2f m  height %+5.2f m  on floor %3d%%  air climb %.2f m  anim %s", angle_deg(p_at), along, moved.y,
			floor_frames * 100 / walk_frames, air_climb, anim != nullptr ? String(anim->get_current_animation()) : String("?")));
}

LabTask WorldRenderStats::play() {
	const int64_t seed_value = lab_argument("--seed", "1337").to_int();
	const int count = lab_argument("--frames", "720").to_int();
	const bool realistic = lab_flag("--realistic");
	world = new_world(this, seed_value, realistic ? 1.0 : 0.0);
	Player *player = new_player(this);
	world->set_target(player);
	world->get_generator()->set_chunks_per_frame(8);
	co_await lab_process_frame(this);
	const Vector2 spot = find_forest();
	player->set_global_position(Vector3(spot.x, world->ground_height(spot.x, spot.y) + 0.5, spot.y));
	world->build_around(player->get_global_position());
	player->set_physics_process(false); // stand still; only the view turns
	co_await lab_process_frames(this, 120);
	const Performance *performance = Performance::get_singleton();
	std::vector<double> triangles, draws, times;
	for (int frame = 0; frame < count; frame++) {
		Vector3 turned = player->get_rotation();
		turned.y = Math_TAU * (double)frame / (double)count;
		player->set_rotation(turned);
		co_await lab_process_frame(this);
		triangles.push_back(performance->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME));
		draws.push_back(performance->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME));
		times.push_back(performance->get_monitor(Performance::TIME_PROCESS) * 1000.0);
	}
	UtilityFunctions::print(vformat("WORLD_RENDER_STATS seed=%d look=%s spot=(%.0f,%.0f) triangles avg=%.0f worst=%.0f draws avg=%.0f worst=%.0f  cpu_frame avg=%.2f ms fps=%.0f",
			seed_value, realistic ? "realistic" : "low-poly", spot.x, spot.y, mean_of(triangles), worst_of(triangles), mean_of(draws), worst_of(draws), mean_of(times),
			Engine::get_singleton()->get_frames_per_second()));
	get_tree()->quit();
}

// A land point well above the sea with gentle slope, away from the spawn, on a ring search.
Vector2 WorldRenderStats::find_forest() const {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	for (int ring = 60; ring < 1500; ring += 40) {
		for (int index = 0; index < 16; index++) {
			const Vector2 at = ring_point(ring, index, 0.43);
			if (noise->height(at.x, at.y) > world->get_settings()->get_sea_level() + 8.0 && noise->slope(at.x, at.y) < 0.2 && noise->moisture(at.x, at.y) > 0.5) {
				return at;
			}
		}
	}
	return Vector2(40.0, 40.0);
}

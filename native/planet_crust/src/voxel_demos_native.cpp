// VoxelRealPlanet and VoxelWalk: the voxel planet demos.
#include "voxel_demos_native.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const char *GENERATOR = "res://tests/manual/voxel/real_planet_generator.gd";

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

Variant instantiate(const char *p_class) {
	return ClassDBSingleton::get_singleton()->instantiate(p_class);
}

// (the script generator: it extends a voxel class the extension cannot)
Variant script_generator() {
	const Ref<Script> script = ResourceLoader::get_singleton()->load(GENERATOR);
	return script->call("new");
}

int64_t voxel_tasks() {
	Engine *engine = Engine::get_singleton();
	if (!engine->has_singleton("VoxelEngine")) {
		return 0;
	}
	const Dictionary stats = engine->get_singleton("VoxelEngine")->call("get_stats");
	int64_t total = 0;
	if (stats.has("tasks")) {
		const Dictionary queued = stats["tasks"];
		const Array kinds = queued.keys();
		for (int64_t i = 0; i < kinds.size(); i++) {
			total += (int64_t)queued[kinds[i]];
		}
	}
	return total;
}

double monitor(Performance::Monitor p_monitor) {
	return Performance::get_singleton()->get_monitor(p_monitor);
}

double height_of(Object *p_noise, const Vector3 &p_dir) {
	return p_noise->call("height", p_dir.x, p_dir.y, p_dir.z);
}

AABB planet_bounds(double p_radius) {
	return AABB(Vector3(1, 1, 1) * (real_t)-p_radius * (real_t)1.6, Vector3(1, 1, 1) * (real_t)p_radius * (real_t)3.2);
}

Ref<RandomNumberGenerator> seeded(int64_t p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed);
	return rng;
}

Vector3 random_direction(const Ref<RandomNumberGenerator> &p_rng) {
	const real_t x = (real_t)p_rng->randfn();
	const real_t y = (real_t)p_rng->randfn();
	const real_t z = (real_t)p_rng->randfn();
	return Vector3(x, y, z).normalized();
}

Variant planet_settings(double p_scale, int64_t p_seed) {
	const Variant settings = ClassDBSingleton::get_singleton()->class_call_static("PlanetSettings", "earth", p_scale);
	((Object *)settings)->set("world_seed", p_seed);
	return settings;
}

double snapped(double p_value, double p_step) {
	return Math::snapped(p_value, p_step);
}

} // namespace

// ---- the flight -------------------------------------------------------------------------------------------------------------------------------------------------

void VoxelRealPlanet::_ready() {
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		const String a = args[i];
		if (a.begins_with("--lods=")) {
			lods = a.substr(7).to_int();
		} else if (a.begins_with("--view=")) {
			view = a.substr(7).to_int();
		} else if (a.begins_with("--secs=")) {
			secs = a.substr(7).to_float();
		} else if (a.begins_with("--speed=")) {
			speed = a.substr(8).to_float();
		} else if (a.begins_with("--shot=")) {
			shot = a.substr(7);
		} else if (a.begins_with("--seed=")) {
			seed = a.substr(7).to_int();
		} else if (a.begins_with("--scale=")) {
			scale = a.substr(8).to_float();
		} else if (a.begins_with("--lattice=")) {
			lattice = a.substr(10).to_int();
		} else if (a.begins_with("--ball=")) {
			ball_on = a.substr(7) == "1";
		}
	}
	const Variant settings = planet_settings(scale, seed);
	radius = ((Object *)settings)->get("radius");
	const Variant noise = ClassDBSingleton::get_singleton()->class_call_static("PlanetNoise", "create", settings);
	pick_land(noise);
	gen = script_generator();
	Object *generator = gen;
	generator->set("radius", radius);
	generator->set("noise", noise);
	generator->set("lattice", lattice);
	terrain = Object::cast_to<Node>((Object *)instantiate("VoxelLodTerrain"));
	terrain->set("lod_count", lods);
	terrain->set("generator", gen);
	terrain->set("mesher", instantiate("VoxelMesherTransvoxel"));
	terrain->set("view_distance", view);
	terrain->set("bounds", planet_bounds(radius));
	add_child(terrain);
	cam = memnew(Camera3D);
	cam->set_far(60000.0);
	add_child(cam);
	place_camera();
	Node *viewer = Object::cast_to<Node>((Object *)instantiate("VoxelViewer"));
	viewer->set("view_distance", view);
	viewer->set("requires_collisions", true);
	cam->add_child(viewer);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50, 30, 0));
	add_child(sun);
	UtilityFunctions::print("REAL start radius=", radius, " lods=", lods, " view=", view, " up=", up, " ground=", snapped(ground, 1.0));
}

// A direction on land that is not too high (the camera and the ball start there).
void VoxelRealPlanet::pick_land(Object *p_noise) {
	const Ref<RandomNumberGenerator> rng = seeded(seed);
	double best_height = -1.0e9;
	for (int i = 0; i < 400; i++) {
		const Vector3 dir = random_direction(rng);
		const double h = height_of(p_noise, dir);
		if (h > 80.0 && h < 400.0) {
			up = dir;
			ground = h;
			return;
		}
		if (h > best_height) {
			best_height = h;
			up = dir;
			ground = h;
		}
	}
}

void VoxelRealPlanet::place_camera() {
	Vector3 side = up.cross(Vector3(0, 1, 0));
	if (side.length() < (real_t)0.01) {
		side = up.cross(Vector3(1, 0, 0));
	}
	forward = side.normalized().cross(up).normalized();
	cam->set_position(up * (real_t)(radius + ground + altitude));
	cam->look_at_from_position(cam->get_position(), cam->get_position() + forward * (real_t)100.0 - up * (real_t)60.0, up);
}

void VoxelRealPlanet::_physics_process(double p_delta) {
	if (ball != nullptr) {
		ball->apply_central_force(-ball->get_position().normalized() * (real_t)9.8 * ball->get_mass());
	}
}

void VoxelRealPlanet::_process(double p_delta) {
	Object *generator = gen;
	if (generator == nullptr) {
		return;
	}
	t += p_delta;
	if (loaded_at < 0.0) {
		stable = voxel_tasks() == 0 && t > 2.0 ? stable + p_delta : 0.0;
		if (stable > 2.0) {
			loaded_at = t;
			UtilityFunctions::print("REAL loaded after ", snapped(t, 0.1), " s  blocks=", generator->get("blocks_asked"), " ms_heights=", generator->get("msec_heights"), " ms_filling=",
					generator->get("msec_asking"));
			if (ball_on) {
				drop_ball();
			}
		}
	} else {
		const Vector3 moved = cam->get_position() + forward * (real_t)speed * (real_t)p_delta;
		const Vector3 above = moved.normalized();
		cam->set_position(above * (real_t)(radius + ground + altitude));
		forward = (forward - above * forward.dot(above)).normalized();
		samples.push_back(p_delta * 1000.0);
		if (ball != nullptr && std::fmod(t, 2.0) < p_delta) {
			UtilityFunctions::print("REAL ball height above radius=", snapped((double)ball->get_position().length() - radius, 0.1), " vel=", snapped(ball->get_linear_velocity().length(), 0.1));
		}
	}
	if ((loaded_at > 0.0 && t > loaded_at + secs) || t > 900.0) {
		report();
		get_tree()->quit();
	}
}

void VoxelRealPlanet::drop_ball() {
	ball = memnew(RigidBody3D);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<SphereShape3D> sphere;
	sphere.instantiate();
	sphere->set_radius(1.0);
	shape->set_shape(sphere);
	ball->add_child(shape);
	const Variant made = terrain->call("get_voxel_tool");
	const Vector3 from = up * (real_t)(radius + ground + 1500.0);
	const Variant found = ((Object *)made)->call("raycast", from, -up, 3000.0);
	Object *hit = found.get_type() == Variant::NIL ? nullptr : (Object *)found;
	double height = radius + ground;
	if (hit != nullptr) {
		const Vector3 at = hit->get("position");
		height = at.length();
		UtilityFunctions::print("REAL raycast hit ", snapped(height - radius, 0.1), " m above the radius (noise says ", snapped(ground, 0.1), ")");
	} else {
		UtilityFunctions::print("REAL raycast: no hit");
	}
	ball->set_position(up * (real_t)(height + 30.0));
	add_child(ball);
}

void VoxelRealPlanet::report() {
	Object *generator = gen;
	const int64_t n = samples.size();
	double sum = 0.0, worst = 0.0;
	for (int64_t i = 0; i < n; i++) {
		sum += samples[i];
		worst = MAX(worst, samples[i]);
	}
	PackedFloat64Array sorted = samples.duplicate();
	sorted.sort();
	const double p99 = n > 10 ? sorted[(int64_t)((double)n * 0.99)] : 0.0;
	UtilityFunctions::print("REAL flight frames=", n, " avg_ms=", snapped(sum / MAX((double)n, 1.0), 0.01), " p99_ms=", snapped(p99, 0.01), " worst_ms=", snapped(worst, 0.1));
	UtilityFunctions::print("REAL mem static_MB=", snapped(monitor(Performance::MEMORY_STATIC) / 1048576.0, 0.1), " video_MB=", snapped(monitor(Performance::RENDER_VIDEO_MEM_USED) / 1048576.0, 0.1),
			" tris=", (int64_t)monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME));
	UtilityFunctions::print("REAL generator: blocks=", generator->get("blocks_asked"), " ms_heights=", generator->get("msec_heights"), " ms_filling=", generator->get("msec_asking"));
	if (ball != nullptr) {
		UtilityFunctions::print("REAL ball final height above radius=", snapped((double)ball->get_position().length() - radius, 0.1));
	}
	if (!shot.is_empty()) {
		get_viewport()->get_texture()->get_image()->save_png(shot);
	}
}

// ---- the walk ---------------------------------------------------------------------------------------------------------------------------------------------------

void VoxelWalk::_ready() {
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		const String a = args[i];
		if (a.begins_with("--secs=")) {
			secs = a.substr(7).to_float();
		} else if (a.begins_with("--shot=")) {
			shot = a.substr(7);
		} else if (a.begins_with("--lattice=")) {
			lattice = a.substr(10).to_int();
		} else if (a.begins_with("--mid-lods=")) {
			mid_lods = a.substr(11).to_int();
		} else if (a.begins_with("--lattice-far=")) {
			lattice_far = a.substr(14).to_int();
		} else if (a.begins_with("--exact-lods=")) {
			exact_lods = a.substr(13).to_int();
		} else if (a.begins_with("--view=")) {
			view = a.substr(7).to_int();
		} else if (a == "--caves") {
			caves = true;
		} else if (a.begins_with("--fly=")) {
			fly = a.substr(6).to_float();
		} else if (a == "--seam-check") {
			seams = true;
		} else if (a == "--dig-many") {
			dig_many = true;
		} else if (a == "--jump") {
			jump = true;
		} else if (a == "--dig") {
			dig = true;
		} else if (a == "--cave-visit") {
			caves = true;
			visit = true;
		} else if (a.begins_with("--seed=")) {
			seed = a.substr(7).to_int();
		}
	}
	const Variant settings = planet_settings(1.0, seed);
	radius = ((Object *)settings)->get("radius");
	noise = ClassDBSingleton::get_singleton()->class_call_static("PlanetNoise", "create", settings);
	const Vector3 up = pick_land();
	Vector3 side = up.cross(Vector3(1, 0, 0));
	if (side.length() < (real_t)0.01) {
		side = up.cross(Vector3(0, 0, -1));
	}
	side = side.normalized();
	const Vector3 third = side.cross(up);
	frame = Basis(side.x, up.x, third.x, side.y, up.y, third.y, side.z, up.z, third.z); // turns +Y into the chosen direction
	native_gen = ClassDBSingleton::get_singleton()->class_exists("VoxelGeneratorPlanet") && !args.has("--gdscript-gen");
	if (native_gen) {
		gen = instantiate("VoxelGeneratorPlanet");
		Object *g = gen;
		g->call("set_radius", radius);
		g->call("set_noise", noise);
		g->call("set_frame", frame);
		g->call("set_caves", caves);
		g->call("set_cave_seed", seed);
		g->call("set_exact_lods", exact_lods);
		g->call("set_mid_lods", mid_lods);
		g->call("set_lattice_mid", lattice);
		g->call("set_lattice_far", lattice_far);
	} else {
		gen = script_generator();
		Object *g = gen;
		g->set("radius", radius);
		g->set("noise", noise);
		g->set("lattice", lattice);
		g->set("exact_lods", exact_lods);
		g->set("frame", frame);
		if (caves) {
			g->call("setup_caves", seed);
		}
	}
	if (visit) {
		find_cave();
	}
	UtilityFunctions::print("WALK generator: ", native_gen ? "C++ module" : "GDScript");
	terrain = Object::cast_to<Node>((Object *)instantiate("VoxelLodTerrain"));
	terrain->set("lod_count", lods);
	terrain->set("generator", gen);
	terrain->set("mesher", instantiate("VoxelMesherTransvoxel"));
	terrain->set("view_distance", view);
	Ref<ShaderMaterial> material;
	material.instantiate();
	const Ref<Shader> shader = ResourceLoader::get_singleton()->load("res://shaders/voxel/voxel_ground.gdshader");
	material->set_shader(shader);
	material->set_shader_parameter("planet_radius", radius);
	terrain->set("material", material);
	terrain->set("bounds", planet_bounds(radius));
	add_child(terrain);
	anchor = memnew(Node3D);
	add_child(anchor);
	anchor->set_position(visit ? cave_at : Vector3(0, (real_t)(radius + ground), 0));
	Node *viewer = Object::cast_to<Node>((Object *)instantiate("VoxelViewer"));
	viewer->set("view_distance", view);
	viewer->set("requires_collisions", true);
	anchor->add_child(viewer);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50, 30, 0));
	sun->set_shadow(true);
	add_child(sun);
	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_SKY);
	Ref<Sky> sky;
	sky.instantiate();
	Ref<ProceduralSkyMaterial> sky_material;
	sky_material.instantiate();
	sky->set_material(sky_material);
	environment->set_sky(sky);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(environment);
	add_child(world);
	UtilityFunctions::print("WALK start radius=", radius, " ground=", snapped(ground, 0.1), " lattice=", lattice);
}

Vector3 VoxelWalk::pick_land() {
	const Ref<RandomNumberGenerator> rng = seeded(seed);
	Vector3 best(0, 1, 0);
	double best_height = -1.0e9;
	for (int i = 0; i < 400; i++) {
		const Vector3 dir = random_direction(rng);
		const double h = height_of(noise, dir);
		if (h > 80.0 && h < 400.0) {
			ground = h;
			return dir;
		}
		if (h > best_height) {
			best_height = h;
			best = dir;
		}
	}
	ground = best_height;
	return best;
}

double VoxelWalk::ground_height_at(const Vector3 &p_world) const {
	return height_of(noise, frame.xform(p_world.normalized()));
}

double VoxelWalk::ground_above(const Vector3 &p_world) const {
	return (double)p_world.length() - radius - ground_height_at(p_world);
}

void VoxelWalk::_process(double p_delta) {
	if (terrain == nullptr) {
		return;
	}
	t += p_delta;
	if (loaded_at < 0.0) {
		stable = voxel_tasks() == 0 && t > 2.0 ? stable + p_delta : 0.0;
		if (stable > 2.0) {
			loaded_at = t;
			spawn_player();
		} else if (t > 600.0) {
			UtilityFunctions::print("WALK FAIL: the terrain did not finish loading");
			get_tree()->quit();
		}
		return;
	}
	Input *input = Input::get_singleton();
	anchor->set_global_position(player->get_global_position());
	frames++;
	worst_frame = MAX(worst_frame, p_delta);
	if (p_delta > 0.033) {
		slow++;
		if (p_delta > 0.05 && hitches.size() < 12) {
			hitches.push_back(vformat("%.0fs:%.0fms", t - loaded_at, p_delta * 1000.0));
		}
	}
	if (seams && !did_special && t > loaded_at + 4.0) {
		did_special = true;
		seam_check();
		return;
	}
	if (dig_many && !did_special && t > loaded_at + 3.0) {
		did_special = true;
		dig_many_holes();
	}
	if (jump && walk_t0 > 0.0 && (int64_t)((t - walk_t0) * 10.0) % 20 == 0 && player->is_on_floor()) {
		input->action_press("jump");
	} else if (jump) {
		input->action_release("jump");
	}
	if (walk_t0 < 0.0 && t > loaded_at + 3.0) {
		walk_t0 = t;
		start = player->get_global_position();
		mem0 = monitor(Performance::MEMORY_STATIC) / 1048576.0;
		if (fly > 0.0) {
			player->call("set_free_mode", true);
			player->set("free_mode_speed", fly);
		}
		input->action_press("move_forward");
		input->action_press("sprint");
	}
	if (dig && dig_at < 0.0 && t > loaded_at + 2.0) {
		dig_at = t;
		dig_y = player->get_global_position().y;
		const Variant made = terrain->call("get_voxel_tool");
		Object *tool = made;
		tool->set("mode", 1); // VoxelTool.MODE_REMOVE
		const Vector3 centre = player->get_global_position() + Vector3(0, -1, 0);
		const double before = tool->call("get_voxel_f", Vector3i(centre.round()));
		tool->call("do_sphere", centre, 3.0);
		const double after = tool->call("get_voxel_f", Vector3i(centre.round()));
		UtilityFunctions::print("WALK dig: voxel under the player ", snapped(before, 0.01), " -> ", snapped(after, 0.01));
	}
	if (dig && dig_at > 0.0 && t > dig_at + 3.0 && dig_y > 0.0) {
		UtilityFunctions::print("WALK dig: the player's height ", snapped(dig_y, 0.01), " -> ", snapped(player->get_global_position().y, 0.01), " m (on floor: ", player->is_on_floor(), ")");
		dig_y = -1.0;
	}
	if (walk_t0 > 0.0) {
		if (player->is_on_floor()) {
			on_floor++;
		}
		const double above = ground_above(player->get_global_position());
		worst_above = MAX(worst_above, std::abs(above));
		min_above = MIN(min_above, above);
		if (t > walk_t0 + next_report && next_report < secs) {
			next_report += 60.0;
			UtilityFunctions::print("WALK at ", snapped(t - walk_t0, 1.0), " s: travelled ", snapped(player->get_global_position().distance_to(start), 1.0), " m, memory ",
					snapped(monitor(Performance::MEMORY_STATIC) / 1048576.0, 0.1), " MB, voxel tasks ", voxel_tasks());
		}
		if (t > walk_t0 + secs) {
			report();
			get_tree()->quit();
		}
	}
}

void VoxelWalk::spawn_player() {
	const Variant made = terrain->call("get_voxel_tool");
	Object *tool = made;
	Vector3 from(0, (real_t)(radius + ground + 1500.0), 0);
	double reach = 3000.0;
	if (visit) {
		from = cave_at;
		reach = 60.0;
		UtilityFunctions::print("WALK cave voxel value at the target: ", snapped(tool->call("get_voxel_f", Vector3i(cave_at.round())), 0.01), " (positive: air)");
	}
	const Variant found = tool->call("raycast", from, Vector3(0, -1, 0), reach);
	Object *hit = found.get_type() == Variant::NIL ? nullptr : (Object *)found;
	double y = visit ? (double)from.y : radius + ground;
	if (hit != nullptr) {
		y = (double)((Vector3i)hit->get("position")).y;
	} else if (visit) {
		UtilityFunctions::print("WALK no floor found under the cave target");
	}
	UtilityFunctions::print("WALK loaded after ", snapped(t, 0.1), " s; ground hit ", snapped(y - radius, 0.1), " m (noise ", snapped(ground, 0.1), ")");
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<CharacterBody3D>(scene->instantiate());
	add_child(player);
	player->set_global_position(Vector3(visit ? cave_at.x : 0, (real_t)(y + (visit ? 2.0 : 3.0)), visit ? cave_at.z : 0));
}

void VoxelWalk::report() {
	const double travelled = player->get_global_position().distance_to(start);
	const double share = 100.0 * (double)on_floor / MAX((double)frames, 1.0);
	const char *verdict = travelled > 100.0 && share > 80.0 && worst_above < 4.0 ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("WALK %s travelled=%.0f m on_floor=%.0f%% worst_above_ground=%.2f m", verdict, travelled, share, worst_above));
	UtilityFunctions::print(vformat("WALK frames=%d worst_frame=%.1f ms over33ms=%d", frames, worst_frame * 1000.0, slow));
	UtilityFunctions::print("WALK lowest below the noise's ground: ", snapped(min_above, 0.01), " m; memory ", snapped(mem0, 0.1), " -> ", snapped(monitor(Performance::MEMORY_STATIC) / 1048576.0, 0.1),
			" MB; hitches ", String(", ").join(hitches));
	if (!shot.is_empty()) {
		get_viewport()->get_texture()->get_image()->save_png(shot);
	}
}

// The most tunnel-like point 20-100 m under the ground near the spawn.
void VoxelWalk::find_cave() {
	double best = 1.0e9;
	Object *g = gen;
	for (int x = -300; x < 301; x += 10) {
		for (int z = -300; z < 301; z += 10) {
			const double ground_y = radius + ground;
			for (int depth = 20; depth < 101; depth += 5) {
				Vector3 p(x, (real_t)(ground_y - depth), z);
				p.y = (real_t)(std::sqrt(MAX(radius * radius - x * x - z * z, 0.0)) + (ground - depth));
				if (ground_above(p) > -15.0) {
					continue;
				}
				const double c = g->call(native_gen ? "get_cave_field" : "cave_field", p);
				if (c < best) {
					best = c;
					cave_at = p;
				}
			}
		}
	}
	UtilityFunctions::print("WALK cave target ", cave_at.snapped(Vector3(1, 1, 1) * (real_t)0.1), " field ", snapped(best, 0.001), " ground above it ", snapped(-ground_above(cave_at), 0.1), " m");
}

// Physics rays from above over a grid round the player: where is there no ground, or ground that is not where the noise says?
void VoxelWalk::seam_check() {
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	int64_t rays = 0, misses = 0, off = 0;
	double worst = 0.0;
	Vector2 worst_at;
	const Vector3 centre = player->get_global_position();
	TypedArray<RID> excluded;
	excluded.push_back(player->get_rid());
	for (int gx = -300; gx < 301; gx += 3) {
		for (int gz = -300; gz < 301; gz += 3) {
			const Vector3 top(centre.x + gx, centre.y + (real_t)200.0, centre.z + gz);
			const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(top, top + Vector3(0, -400, 0));
			query->set_exclude(excluded);
			const Dictionary hit = space->intersect_ray(query);
			rays++;
			if (hit.is_empty()) {
				misses++;
				UtilityFunctions::print("SEAMS no ground at ", gx, ", ", gz);
				probe_gap(space, centre + Vector3(gx, 0, gz));
				continue;
			}
			const double err = std::abs(ground_above((Vector3)hit["position"]));
			if (err > 0.5) {
				off++;
			}
			if (err > worst) {
				worst = err;
				worst_at = Vector2(gx, gz);
			}
		}
	}
	UtilityFunctions::print("SEAMS rays=", rays, " no ground=", misses, " off by >0.5 m=", off, " worst error ", snapped(worst, 0.01), " m at ", worst_at);
	get_tree()->quit();
}

// 200 holes of 3 m round the player: the cost of the edits and of the colliders updating.
void VoxelWalk::dig_many_holes() {
	const Variant made = terrain->call("get_voxel_tool");
	Object *tool = made;
	tool->set("mode", 1);
	const Ref<RandomNumberGenerator> rng = seeded(7);
	const Vector3 centre = player->get_global_position();
	Time *time = Time::get_singleton();
	const int64_t started = time->get_ticks_usec();
	int64_t worst_call = 0;
	for (int i = 0; i < 200; i++) {
		const real_t x = (real_t)rng->randf_range(-60, 60);
		const real_t z = (real_t)rng->randf_range(-60, 60);
		Vector3 at = centre + Vector3(x, -1, z);
		at.y = (real_t)(radius + ground_height_at(at));
		const int64_t before = time->get_ticks_usec();
		tool->call("do_sphere", at, 3.0);
		worst_call = MAX(worst_call, (int64_t)time->get_ticks_usec() - before);
	}
	UtilityFunctions::print("WALK dig-many: 200 holes in ", ((int64_t)time->get_ticks_usec() - started) / 1000, " ms (worst call ", (double)worst_call / 1000.0, " ms)");
}

// Rays 0.1 m apart over 3 m x 3 m round a point that had no ground: how big is the gap?
void VoxelWalk::probe_gap(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_at) {
	int64_t misses = 0, total = 0;
	double min_x = 99.0, max_x = -99.0, min_z = 99.0, max_z = -99.0;
	TypedArray<RID> excluded;
	excluded.push_back(player->get_rid());
	for (int ix = -15; ix < 16; ix++) {
		for (int iz = -15; iz < 16; iz++) {
			const Vector3 top((real_t)(p_at.x + ix * 0.1), p_at.y + (real_t)200.0, (real_t)(p_at.z + iz * 0.1));
			const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(top, top + Vector3(0, -400, 0));
			query->set_exclude(excluded);
			total++;
			if (p_space->intersect_ray(query).is_empty()) {
				misses++;
				min_x = MIN(min_x, ix * 0.1);
				max_x = MAX(max_x, ix * 0.1);
				min_z = MIN(min_z, iz * 0.1);
				max_z = MAX(max_z, iz * 0.1);
			}
		}
	}
	UtilityFunctions::print("SEAMS gap probe: ", misses, " of ", total, " rays miss, x ", min_x, "..", max_x, " z ", min_z, "..", max_z);
}

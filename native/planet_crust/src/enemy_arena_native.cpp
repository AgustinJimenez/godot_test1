#include "enemy_arena_native.h"

#include "enemy_spawners_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/navigation_mesh.hpp>
#include <godot_cpp/classes/navigation_region3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const double kTau = 6.283185307179586476925286766559;
}

void EnemyArena::_bind_methods() {
	ClassDB::bind_method(D_METHOD("finish_setup"), &EnemyArena::finish_setup);
	ClassDB::bind_method(D_METHOD("get_player"), &EnemyArena::get_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "", "get_player");
}

void EnemyArena::_ready() {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int index = 0; index < args.size(); index++) {
		const String arg = args[index];
		if (arg.begins_with("--focus=")) {
			focus = arg.trim_prefix("--focus=");
		} else if (arg.begins_with("--capture=")) {
			capture = arg.trim_prefix("--capture=");
		} else if (arg.begins_with("--capture-frame=")) {
			capture_frame = arg.trim_prefix("--capture-frame=").to_int();
		} else if (arg == "--rush") {
			rush = true;
		}
	}
	build_world();
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<Node3D>(scene->instantiate());
	add_child(player);
	player->set_global_position(Vector3(0.0f, 0.1f, 0.0f));
	// after one physics frame (the navigation map and the player are in place)
	get_tree()->connect("physics_frame", Callable(this, "finish_setup"), CONNECT_ONE_SHOT);
}

void EnemyArena::finish_setup() {
	give_items();
	spawners();
}

void EnemyArena::build_world() {
	WorldEnvironment *env = memnew(WorldEnvironment);
	Ref<Environment> environment;
	environment.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	Ref<ProceduralSkyMaterial> sky_material;
	sky_material.instantiate();
	sky->set_material(sky_material);
	environment->set_sky(sky);
	environment->set("background_mode", (int)Environment::BG_SKY);
	environment->set("ambient_light_source", (int)Environment::AMBIENT_SOURCE_SKY);
	environment->set("tonemap_mode", (int)Environment::TONE_MAPPER_FILMIC);
	env->set_environment(environment);
	add_child(env);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-48, -35, 0));
	sun->set("shadow_enabled", true);
	add_child(sun);
	NavigationRegion3D *region = memnew(NavigationRegion3D);
	add_child(region);
	StaticBody3D *ground = memnew(StaticBody3D);
	ground->set_collision_layer(1);
	region->add_child(ground);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(400, 400));
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(Color(0.3f, 0.34f, 0.24f));
	material->set_roughness(1.0);
	plane->set_material(material);
	mesh->set_mesh(plane);
	ground->add_child(mesh);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(Vector3(400, 1, 400));
	shape->set_shape(box);
	shape->set_position(Vector3(0.0f, -0.5f, 0.0f));
	ground->add_child(shape);
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(7);
	Ref<StandardMaterial3D> stone;
	stone.instantiate();
	stone->set_albedo(Color(0.45f, 0.44f, 0.42f));
	stone->set_roughness(0.95);
	for (int i = 0; i < 40; i++) { // boulders and low walls: cover to run around and to path around
		StaticBody3D *block = memnew(StaticBody3D);
		block->set_collision_layer(1);
		const double sx = rng->randf_range(1.2, 5.0);
		const double sy = rng->randf_range(0.8, 2.6);
		const double sz = rng->randf_range(1.2, 5.0);
		const Vector3 size((real_t)sx, (real_t)sy, (real_t)sz);
		MeshInstance3D *block_mesh = memnew(MeshInstance3D);
		Ref<BoxMesh> cube;
		cube.instantiate();
		cube->set_size(size);
		cube->set_material(stone);
		block_mesh->set_mesh(cube);
		block->add_child(block_mesh);
		CollisionShape3D *block_shape = memnew(CollisionShape3D);
		Ref<BoxShape3D> block_box;
		block_box.instantiate();
		block_box->set_size(size);
		block_shape->set_shape(block_box);
		block->add_child(block_shape);
		const double angle = rng->randf() * kTau;
		const double distance = rng->randf_range(14.0, 110.0);
		block->set_position(Vector3((real_t)(std::cos(angle) * distance), (real_t)(size.y * 0.5), (real_t)(std::sin(angle) * distance)));
		block->set_rotation(Vector3(0.0f, (real_t)(rng->randf() * kTau), 0.0f));
		region->add_child(block);
	}
	Ref<NavigationMesh> navmesh;
	navmesh.instantiate();
	navmesh->set_agent_radius(0.5);
	navmesh->set_cell_size(0.25);
	navmesh->set_parsed_geometry_type(NavigationMesh::PARSED_GEOMETRY_STATIC_COLLIDERS);
	navmesh->set_collision_mask(1);
	region->set_navigation_mesh(navmesh);
	region->bake_navigation_mesh(false);
}

void EnemyArena::give_items() {
	Node *inventory = player->get_node_or_null(NodePath("Inventory"));
	if (inventory == nullptr) {
		return;
	}
	ResourceLoader *loader = ResourceLoader::get_singleton();
	inventory->call("add_item", loader->load("res://items/pistol_9mm.tres"), 1);
	inventory->call("add_item", loader->load("res://items/machine_gun.tres"), 1);
	inventory->call("add_item", loader->load("res://items/stick.tres"), 1);
	inventory->call("add_item", loader->load("res://items/ammo_9mm.tres"), 240);
	inventory->call("add_item", loader->load("res://items/bandage.tres"), 4);
}

void EnemyArena::spawn_group(const Vector3 &p_position, const PackedStringArray &p_ids, const PackedFloat32Array &p_weights, int p_count, double p_radius, bool p_alerted) {
	EnemySpawner *spawner = memnew(EnemySpawner);
	Array defs;
	for (int index = 0; index < p_ids.size(); index++) {
		defs.push_back(ResourceLoader::get_singleton()->load(String("res://systems/enemies/defs/") + p_ids[index] + String(".tres")));
	}
	spawner->set_defs(defs);
	spawner->set_weights(p_weights);
	spawner->set_spawn_at_start(p_count);
	spawner->set_max_alive(p_count);
	spawner->set_spawn_radius(p_radius);
	spawner->set_respawn_seconds(40.0);
	spawner->set_min_player_distance(16.0);
	spawner->set_start_alerted(p_alerted || rush);
	spawner->set_position(p_position);
	add_child(spawner);
}

static PackedFloat32Array floats(std::initializer_list<float> p_values) {
	PackedFloat32Array out;
	for (const float value : p_values) {
		out.push_back(value);
	}
	return out;
}

static PackedStringArray names(std::initializer_list<const char *> p_values) {
	PackedStringArray out;
	for (const char *value : p_values) {
		out.push_back(value);
	}
	return out;
}

void EnemyArena::spawners() {
	spawn_group(Vector3(0, 0, -60), names({ "zombie_walker", "zombie_runner", "zombie_spitter", "zombie_brute" }), floats({ 6, 2, 2, 1 }), 9, 30.0);
	spawn_group(Vector3(70, 0, 20), names({ "wolf" }), floats({ 1 }), 4, 14.0);
	spawn_group(Vector3(-70, 0, 10), names({ "boar" }), floats({ 1 }), 3, 16.0);
	spawn_group(Vector3(-40, 0, 70), names({ "bear" }), floats({ 1 }), 2, 14.0);
	spawn_group(Vector3(40, 0, 80), names({ "deer" }), floats({ 1 }), 5, 20.0);
}

void EnemyArena::_process(double) {
	frame++;
	if (rush && frame % 120 == 0) {
		double hp = -1.0;
		if (player != nullptr) {
			Node *health = player->get_node_or_null(NodePath("Health"));
			hp = health != nullptr ? (double)health->get("current") : -1.0;
		}
		int close = 0;
		int fighting = 0;
		const TypedArray<Node> found = get_tree()->get_nodes_in_group("enemies");
		for (int index = 0; index < found.size(); index++) {
			Enemy *enemy = Object::cast_to<Enemy>((Object *)found[index]);
			if (enemy == nullptr || player == nullptr) {
				continue;
			}
			if (enemy->get_global_position().distance_to(player->get_global_position()) < 12.0) {
				close++;
			}
			if (enemy->get_state() == Enemy::ATTACK) {
				fighting++;
			}
		}
		const int fps = (int)Engine::get_singleton()->get_frames_per_second();
		UtilityFunctions::print(String("ARENA_RUSH t=") + String::num_int64(frame / 60) + String("s fps=") + String::num_int64(fps) + String(" enemies=") + String::num_int64(found.size()) + String(" within12m=") + String::num_int64(close) +
				String(" attacking=") + String::num_int64(fighting) + String(" player_hp=") + String::num(hp, 0));
	}
	if (capture.is_empty()) {
		return;
	}
	if (!focus.is_empty() && camera == nullptr) {
		camera = memnew(Camera3D);
		add_child(camera);
		camera->set_current(true);
	}
	if (camera != nullptr) {
		const TypedArray<Node> found = get_tree()->get_nodes_in_group("enemies");
		for (int index = 0; index < found.size(); index++) {
			Enemy *enemy = Object::cast_to<Enemy>((Object *)found[index]);
			if (enemy != nullptr && String(enemy->get("def").operator Object *()->get("id")) == focus) {
				const Vector3 centre = enemy->get_global_position() + Vector3(0.0f, 0.9f, 0.0f);
				camera->set_global_position(centre + Vector3(-3.5f, 0.6f, 5.0f));
				camera->look_at(centre);
				break;
			}
		}
	}
	if (frame == capture_frame) {
		get_viewport()->get_texture()->get_image()->save_png(capture);
		UtilityFunctions::print(String("ARENA captured "), capture);
		get_tree()->quit();
	}
}

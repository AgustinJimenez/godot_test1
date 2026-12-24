#include "check_enemies_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/navigation_mesh.hpp>
#include <godot_cpp/classes/navigation_region3d.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

StaticBody3D *solid(Node *p_parent, const Ref<Mesh> &p_mesh, const Vector3 &p_size, double p_shape_y) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(p_mesh);
	body->add_child(mesh);
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(box);
	shape->set_position(Vector3(0.0, p_shape_y, 0.0));
	body->add_child(shape);
	p_parent->add_child(body);
	return body;
}

} // namespace

void EnemyLab::_ready() {
	capture = lab_argument("--capture");
	capture_frame = lab_argument("--capture-frame", "240").to_int();
	distance = lab_argument("--distance", "7").to_float();
	look_y = lab_argument("--look-y", "1").to_float();
	yaw = lab_argument("--yaw", "20").to_float();
	kill_at = lab_argument("--kill", "-1").to_int();
	sheet = lab_argument("--sheet", "0").to_int();
	sheet_step = MAX((int)lab_argument("--sheet-step", "4").to_int(), 1);
	build_world();
	spawn_enemies();
}

void EnemyLab::build_world() {
	Ref<ProceduralSkyMaterial> sky_material;
	sky_material.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(sky_material);
	Ref<Environment> environment;
	environment.instantiate();
	environment->set_sky(sky);
	environment->set_background(Environment::BG_SKY);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	environment->set_tonemapper(Environment::TONE_MAPPER_FILMIC);
	WorldEnvironment *air = memnew(WorldEnvironment);
	air->set_environment(environment);
	add_child(air);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50, -35, 0));
	sun->set_shadow(true);
	add_child(sun);
	NavigationRegion3D *region = memnew(NavigationRegion3D);
	add_child(region);
	Ref<StandardMaterial3D> grass;
	grass.instantiate();
	grass->set_albedo(Color(0.32, 0.36, 0.27));
	grass->set_roughness(1.0);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(120, 120));
	plane->set_material(grass);
	solid(region, plane, Vector3(120, 1, 120), -0.5);
	for (int i = 0; i < 6; i++) { // some obstacles to path around
		const Vector3 size(1.6, 1.4, 1.6);
		Ref<BoxMesh> cube;
		cube.instantiate();
		cube->set_size(size);
		solid(region, cube, size, 0.0)->set_position(Vector3(-12.0 + i * 4.8, 0.7, -22.0 + (i % 2) * 6.0));
	}
	Ref<NavigationMesh> navmesh;
	navmesh.instantiate();
	navmesh->set_agent_radius(0.5);
	navmesh->set_parsed_geometry_type(NavigationMesh::PARSED_GEOMETRY_STATIC_COLLIDERS);
	navmesh->set_collision_mask(1);
	region->set_navigation_mesh(navmesh);
	region->bake_navigation_mesh(false);
	camera = memnew(Camera3D);
	add_child(camera);
}

void EnemyLab::spawn_enemies() {
	const PackedStringArray ids = lab_argument("--enemy", "zombie_walker").split(",");
	const int count = lab_argument("--count", "3").to_int();
	const StringName clip = lab_argument("--clip");
	for (int i = 0; i < count; i++) {
		const String id = ids[i % ids.size()];
		Ref<EnemyDef> def = lab_load<EnemyDef>("res://systems/enemies/defs/" + id + ".tres");
		if (def.is_null()) {
			UtilityFunctions::push_error("no enemy def " + id);
			continue;
		}
		if (lab_flag("--still")) {
			def = def->duplicate();
			def->wander_radius = 0.0;
		}
		Enemy *enemy = EnemyFactory::spawn(def, i);
		enemy->set_position(Vector3((i - (count - 1) * 0.5) * 1.8, 0.0, 6.0 + (i % 2) * 1.2)); // faces -Z
		add_child(enemy);
		enemies.push_back(ObjectID(enemy->get_instance_id()));
		if (clip != StringName() && enemy->visual.is_valid()) {
			enemy->set_physics_process(false);
			enemy->visual->play(clip, 1.0, 0.0);
		}
	}
	target = lab_target(1000.0);
	Ref<StandardMaterial3D> blue;
	blue.instantiate();
	blue->set_albedo(Color(0.2, 0.4, 0.8));
	Ref<CylinderMesh> post;
	post.instantiate();
	post->set_top_radius(0.25);
	post->set_bottom_radius(0.25);
	post->set_height(1.8);
	post->set_material(blue);
	MeshInstance3D *marker = memnew(MeshInstance3D);
	marker->set_mesh(post);
	marker->set_position(Vector3(0.0, 0.9, 0.0));
	target->add_child(marker);
	target->set_position(lab_flag("--calm") ? Vector3(300, 0, 300) : Vector3(0.0, 0.0, 6.0 - lab_argument("--target", "9").to_float()));
	add_child(target);
}

std::vector<Enemy *> EnemyLab::living() const {
	std::vector<Enemy *> found;
	for (const ObjectID id : enemies) {
		if (Enemy *enemy = Object::cast_to<Enemy>(ObjectDB::get_instance(id))) {
			found.push_back(enemy);
		}
	}
	return found;
}

void EnemyLab::kill_all() {
	for (Enemy *enemy : living()) {
		enemy->health->apply_hit(DamageInfo::make(9999.0, DamageInfo::BULLET, target));
	}
}

void EnemyLab::_process(double p_delta) {
	frame++;
	if (kill_at >= 0 && frame == kill_at) {
		kill_all();
	}
	const Enemy *first = enemies.empty() ? nullptr : Object::cast_to<Enemy>(ObjectDB::get_instance(enemies[0]));
	const Vector3 centre = first != nullptr ? first->get_global_position() + Vector3(0.0, look_y, 0.0) : Vector3(0.0, look_y, 3.0);
	const double angle = Math::deg_to_rad(yaw);
	camera->set_position(centre + Vector3(Math::sin(angle), 0.15, -Math::cos(angle)) * -distance);
	camera->look_at(centre);
	if (capture.is_empty()) {
		return;
	}
	if (sheet > 0) {
		if (frame >= capture_frame && (frame - capture_frame) % sheet_step == 0) {
			const int index = (frame - capture_frame) / sheet_step;
			get_viewport()->get_texture()->get_image()->save_png(capture.replace(".png", vformat("_%02d.png", index)));
			if (index >= sheet - 1) {
				UtilityFunctions::print("ENEMY_LAB sheet done");
				get_tree()->quit();
			}
		}
	} else if (frame == capture_frame) {
		for (const Enemy *enemy : living()) {
			UtilityFunctions::print(vformat("ENEMY_LAB enemy %s state %d pos %s floor %s", enemy->def->id, enemy->state, enemy->get_global_position(), enemy->is_on_floor()));
		}
		UtilityFunctions::print("ENEMY_LAB camera ", camera->get_global_position());
		get_viewport()->get_texture()->get_image()->save_png(capture);
		UtilityFunctions::print("ENEMY_LAB captured ", capture);
		get_tree()->quit();
	}
}

void EnemyLab::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	const Vector3 at = target->get_global_position();
	if (key->get_keycode() == KEY_K) {
		kill_all();
	} else if (key->get_keycode() == KEY_SPACE) {
		Enemy *nearest = nullptr;
		for (Enemy *enemy : living()) {
			if (enemy->state != Enemy::DEAD && (nearest == nullptr || enemy->get_global_position().distance_to(at) < nearest->get_global_position().distance_to(at))) {
				nearest = enemy;
			}
		}
		if (nearest != nullptr) {
			nearest->health->apply_hit(DamageInfo::make(30.0, DamageInfo::BULLET, target)->at(nearest->get_global_position() + Vector3(0.0, 1.6, 0.0))->pushing(3.0, 0.3));
		}
	} else if (key->get_keycode() == KEY_N) {
		EnemyNoise::emit(get_tree(), at, 30.0, target);
	}
}

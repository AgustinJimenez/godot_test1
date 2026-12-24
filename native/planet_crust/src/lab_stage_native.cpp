#include "lab_stage_native.h"

#include "humanoid_retargeter_native.h"
#include "lab_check_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>

namespace godot {

Ref<StandardMaterial3D> lab_paint(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	return material;
}

MeshInstance3D *lab_mesh(Node *p_parent, const Ref<Mesh> &p_mesh, const Vector3 &p_at, const Ref<Material> &p_material) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_mesh);
	instance->set_material_override(p_material);
	instance->set_position(p_at);
	p_parent->add_child(instance);
	return instance;
}

MeshInstance3D *lab_box_mesh(Node *p_parent, const Vector3 &p_size, const Vector3 &p_at, const Ref<Material> &p_material) {
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	return lab_mesh(p_parent, mesh, p_at, p_material);
}

StaticBody3D *lab_box(Node *p_parent, const Vector3 &p_size, const Vector3 &p_at) {
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(box);
	StaticBody3D *body = memnew(StaticBody3D);
	body->add_child(shape);
	body->set_position(p_at);
	p_parent->add_child(body);
	return body;
}

StaticBody3D *lab_floor(Node *p_parent, double p_side) {
	return lab_box(p_parent, Vector3(p_side, 1.0, p_side), Vector3(0.0, -0.5, 0.0));
}

DirectionalLight3D *lab_sun(Node *p_parent, const Vector3 &p_degrees, double p_energy) {
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(p_degrees);
	sun->set_param(Light3D::PARAM_ENERGY, p_energy);
	p_parent->add_child(sun);
	return sun;
}

Ref<Environment> lab_sky(Node *p_parent, const Color &p_background, const Color &p_ambient, double p_ambient_energy) {
	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(p_background);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(p_ambient);
	environment->set_ambient_light_energy(p_ambient_energy);
	WorldEnvironment *node = memnew(WorldEnvironment);
	node->set_environment(environment);
	p_parent->add_child(node);
	return environment;
}

Player *lab_player(Node *p_parent, const Vector3 &p_at) {
	Player *player = lab_scene<Player>("res://actors/player/player.tscn");
	p_parent->add_child(player);
	player->set_global_position(p_at);
	return player;
}

Dictionary lab_roles(Skeleton3D *p_skeleton) {
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(p_skeleton);
	return prefix.get_type() == Variant::NIL || String(prefix) == "B-" ? HumanoidRigMap::auto_map(p_skeleton) : HumanoidRigMap::full_map_from_prefix(p_skeleton, prefix);
}

void lab_picture(const Node *p_node, const String &p_path) {
	p_node->get_viewport()->get_texture()->get_image()->save_png(p_path);
}

String lab_env(const char *p_name, const String &p_default) {
	const String value = OS::get_singleton()->get_environment(p_name);
	return value.is_empty() ? p_default : value;
}

} // namespace godot

#pragma once

// The plain stage most labs of tests/manual stand on: a floor, boxes, a sun, a flat sky, the player, a picture of the view.

#include "player_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

namespace godot {

Ref<StandardMaterial3D> lab_paint(const Color &p_color);
MeshInstance3D *lab_mesh(Node *p_parent, const Ref<Mesh> &p_mesh, const Vector3 &p_at = Vector3(), const Ref<Material> &p_material = Ref<Material>());
MeshInstance3D *lab_box_mesh(Node *p_parent, const Vector3 &p_size, const Vector3 &p_at = Vector3(), const Ref<Material> &p_material = Ref<Material>());
StaticBody3D *lab_box(Node *p_parent, const Vector3 &p_size, const Vector3 &p_at); // a body with a box shape and no mesh
StaticBody3D *lab_floor(Node *p_parent, double p_side); // its top at y 0
DirectionalLight3D *lab_sun(Node *p_parent, const Vector3 &p_degrees, double p_energy = 1.0);
Ref<Environment> lab_sky(Node *p_parent, const Color &p_background, const Color &p_ambient, double p_ambient_energy = 1.0);
Player *lab_player(Node *p_parent, const Vector3 &p_at = Vector3(0.0, 0.05, 0.0));
Dictionary lab_roles(Skeleton3D *p_skeleton); // humanoid role -> bone name, worked out from the bones
void lab_picture(const Node *p_node, const String &p_path); // saves the viewport
String lab_env(const char *p_name, const String &p_default = String()); // an environment variable, or the default when it is not set

} // namespace godot

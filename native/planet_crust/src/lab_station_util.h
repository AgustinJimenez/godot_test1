#pragma once

// Small builders the lab's stations share.

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

namespace godot {
namespace lab {

inline Ref<StandardMaterial3D> paint(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	return material;
}

inline MeshInstance3D *mesh_node(const Ref<Mesh> &p_mesh, const Ref<Material> &p_material) {
	MeshInstance3D *node = memnew(MeshInstance3D);
	node->set_mesh(p_mesh);
	node->set_material_override(p_material);
	return node;
}

inline MeshInstance3D *mesh_box(Node3D *p_parent, const Vector3 &p_size, const Vector3 &p_position, const Color &p_color) {
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	MeshInstance3D *node = mesh_node(mesh, paint(p_color));
	node->set_position(p_position);
	p_parent->add_child(node);
	return node;
}

inline CollisionShape3D *shape_node(const Ref<Shape3D> &p_shape) {
	CollisionShape3D *node = memnew(CollisionShape3D);
	node->set_shape(p_shape);
	return node;
}

inline Ref<BoxShape3D> box_shape(const Vector3 &p_size) {
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	return box;
}

// A solid, painted box on layer 1.
inline StaticBody3D *static_box(Node3D *p_parent, const Vector3 &p_size, const Vector3 &p_position, const Color &p_color, const Vector3 &p_rotation = Vector3()) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	body->add_child(shape_node(box_shape(p_size)));
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	body->add_child(mesh_node(mesh, paint(p_color)));
	body->set_position(p_position);
	body->set_rotation(p_rotation);
	p_parent->add_child(body);
	return body;
}

inline Label *hud_label(const Vector2 &p_position, const Color &p_color) {
	Label *label = memnew(Label);
	label->set_position(p_position);
	label->add_theme_font_size_override("font_size", 20);
	label->add_theme_color_override("font_color", p_color);
	label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
	label->add_theme_constant_override("outline_size", 5);
	return label;
}

} // namespace lab
} // namespace godot

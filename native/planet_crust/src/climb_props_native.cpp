#include "climb_props_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

#define PROP(CLS, TYPE, NAME) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CLS::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CLS::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);

void ClimbHoldWall::_bind_methods() {
	PROP(ClimbHoldWall, Variant::INT, columns)
	PROP(ClimbHoldWall, Variant::INT, rows)
	PROP(ClimbHoldWall, Variant::VECTOR2, spacing)
	PROP(ClimbHoldWall, Variant::VECTOR3, hold_size)
	PROP(ClimbHoldWall, Variant::FLOAT, depth)
}

// A patch of holds from a brick pattern: every other row shifted half a column; its +Z the way out of the wall.
void ClimbHoldWall::_ready() {
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(hold_size);
	for (int row = 0; row < rows; row++) {
		for (int column = 0; column < columns; column++) {
			const double x = (double(column) - double(columns - 1) * 0.5) * spacing.x + (row % 2 == 1 ? spacing.x * 0.5 : 0.0) - spacing.x * 0.25;
			MeshInstance3D *hold = memnew(MeshInstance3D);
			hold->set_mesh(mesh);
			hold->add_to_group("climb_hold");
			add_child(hold);
			hold->set_position(Vector3(x, double(row) * spacing.y, depth));
		}
	}
}

void ClimbLadder::_bind_methods() {
	PROP(ClimbLadder, Variant::FLOAT, height)
	PROP(ClimbLadder, Variant::FLOAT, width)
	PROP(ClimbLadder, Variant::FLOAT, rung_spacing)
	PROP(ClimbLadder, Variant::FLOAT, depth)
	PROP(ClimbLadder, Variant::FLOAT, first_rung)
}

// Two rails and rungs standing `depth` out of the wall; the rungs are the holds.
void ClimbLadder::_ready() {
	Ref<BoxMesh> rail_mesh;
	rail_mesh.instantiate();
	rail_mesh->set_size(Vector3(0.05, height, 0.05));
	Ref<BoxMesh> rung_mesh;
	rung_mesh.instantiate();
	rung_mesh->set_size(Vector3(width, 0.035, 0.035));
	for (double side : { -1.0, 1.0 }) {
		MeshInstance3D *rail = memnew(MeshInstance3D);
		rail->set_mesh(rail_mesh);
		add_child(rail);
		rail->set_position(Vector3(side * width * 0.5, height * 0.5, depth));
	}
	double y = first_rung;
	while (y < height - 0.1) {
		MeshInstance3D *rung = memnew(MeshInstance3D);
		rung->set_mesh(rung_mesh);
		rung->add_to_group("climb_hold");
		add_child(rung);
		rung->set_position(Vector3(0.0, y, depth));
		y += rung_spacing;
	}
}

void ClimbRope::_bind_methods() {
	PROP(ClimbRope, Variant::FLOAT, length)
	PROP(ClimbRope, Variant::FLOAT, radius)
}

// A thin vertical cylinder with a collider, hung from its origin down `length` m.
void ClimbRope::_ready() {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<CylinderShape3D> cylinder;
	cylinder.instantiate();
	cylinder->set_radius(radius);
	cylinder->set_height(length);
	shape->set_shape(cylinder);
	body->add_child(shape);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<CylinderMesh> cylinder_mesh;
	cylinder_mesh.instantiate();
	cylinder_mesh->set_top_radius(radius);
	cylinder_mesh->set_bottom_radius(radius);
	cylinder_mesh->set_height(length);
	mesh->set_mesh(cylinder_mesh);
	body->add_child(mesh);
	add_child(body);
	body->set_position(Vector3(0.0, -length * 0.5, 0.0));
}

#include "lab_climb_course_native.h"

#include "climb_faces_native.h"
#include "climb_props_native.h"
#include "climb_rope_swing_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

using namespace godot;

namespace {
StaticBody3D *solid(const Ref<Shape3D> &p_shape, const Ref<Mesh> &p_mesh, const Ref<Material> &p_material = Ref<Material>()) {
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(p_shape);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(p_mesh);
	mesh->set_material_override(p_material);
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	body->add_child(shape);
	body->add_child(mesh);
	return body;
}
} // namespace

double ClimbPlaygroundPool::_water_level(CharacterBody3D *p_player) {
	const Vector3 at = p_player->get_global_position();
	return area.has_point(Vector2(at.x, at.z)) ? surface : -1.0e6;
}

const std::vector<ClimbCourse::Station> &ClimbCourse::stations() {
	static const std::vector<Station> list = {
		{ "1  Wall of holds", Vector3(-24.0, 0.05, 6.0) },
		{ "2  Rope swing", Vector3(-16.0, 0.05, 6.0) },
		{ "3  Monkey bars", Vector3(-6.0, 0.05, 6.0) },
		{ "4  Beam", Vector3(0.0, 0.05, 7.0) },
		{ "5  Ledge walk", Vector3(8.0, 0.05, 6.0) },
		{ "6  Cover", Vector3(17.0, 0.05, 6.0) },
		{ "7  Zipline", Vector3(24.0, 0.05, 6.0) },
		{ "8  Pole and rope", Vector3(46.0, 0.05, 6.0) },
		{ "9  Tall ledge", Vector3(56.0, 0.05, 6.0) },
		{ "10 Pool and tower", Vector3(66.0, 0.05, 14.0) },
	};
	return list;
}

void ClimbCourse::_ready() {
	floor_and_pool();
	build_stations();
}

void ClimbCourse::build_stations() {
	// 1: a wall of holds: walk up to it and jump, then up / down / sideways with the move keys, up past the top to mantle
	box(Vector3(-24.0, 3.0, -3.0), Vector3(8.0, 6.0, 0.4));
	ClimbHoldWall *holds = memnew(ClimbHoldWall);
	add_child(holds);
	holds->set_position(Vector3(-24.0, 0.6, -2.8));
	sign(Vector3(-24.0, 2.2, 1.0), "1  WALL OF HOLDS\nJump at the wall, then move keys\n(up past the top to pull up)");
	// 2: a rope swing: stand under the rope's end and press jump, forward / back pump, jump lets go
	ClimbRopeSwing *swing = memnew(ClimbRopeSwing);
	swing->length = 10.0; // (it hangs down to the floor: the hands take it anywhere along it)
	add_child(swing);
	swing->set_position(Vector3(-16.0, 10.2, 0.0));
	box(Vector3(-16.0, 10.5, 0.0), Vector3(0.9, 0.6, 0.9), Color(0.62, 0.27, 0.2)); // (the brick block the rope hangs from)
	sign(Vector3(-16.0, 3.4, 2.0),
			"2  ROPE SWING\nJump at the rope anywhere along it to grab\nW / S climb up / down the rope\nsprint + W / S pump the swing, jump lets go, crouch drops");
	// 3: monkey bars: stand under the bar and press jump, W / S along it, jump lets go forward, crouch drops
	ClimbMonkeyBars *bars = memnew(ClimbMonkeyBars);
	bars->set_end(Vector3(8.0, 0.0, 0.0));
	add_child(bars);
	bars->set_position(Vector3(-10.0, 2.75, 0.0));
	box(Vector3(-10.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2));
	box(Vector3(-2.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2));
	sign(Vector3(-6.0, 3.4, 2.0), "3  MONKEY BARS\nStand under the bar, jump to grab\nW / S along it, jump lets go, crouch drops");
	// 4: a beam: steps up (jump), a 1 m platform, an 8 m beam 0.3 m wide, a far platform. Push sideways: a short push is caught, a held one falls. Walk back
	// (S) on the beam: it pivots.
	box(Vector3(0.0, 0.25, 1.1), Vector3(3.0, 0.5, 1.4));
	box(Vector3(0.0, 0.5, -1.0), Vector3(3.0, 1.0, 3.0));
	box(Vector3(0.0, 0.5, -6.5), Vector3(0.3, 1.0, 8.0));
	box(Vector3(0.0, 0.5, -12.5), Vector3(3.0, 1.0, 4.0));
	sign(Vector3(0.0, 2.6, 3.2), "4  BEAM\nSteps up to a platform, then the beam north\nA / D at the edge: caught if short, falls if held\nS on the beam: it pivots round");
	// 5: a ledge beside a wall: walk onto the 0.7 m ledge from the west end, face the wall and press crouch: it shuffles along it (A / D)
	box(Vector3(8.0, 1.2, -3.0), Vector3(12.0, 2.4, 0.4));
	box(Vector3(8.0, 0.5, -2.45), Vector3(8.0, 1.0, 0.7));
	box(Vector3(2.8, 0.25, -2.45), Vector3(2.0, 0.5, 0.7));
	sign(Vector3(8.0, 3.0, 1.0), "5  LEDGE WALK\nOnto the ledge by the wall (jump up the steps),\nface the wall, crouch: A / D shuffle, crouch lets go");
	// 6: cover: crouch beside the low wall, A / D slide, hold aim to stand up over it
	box(Vector3(17.0, 0.6, -3.0), Vector3(4.0, 1.2, 0.4));
	sign(Vector3(17.0, 2.4, 1.0), "6  COVER\nStand at the low wall facing it, press crouch\nA / D slide, hold aim to stand up, crouch leaves");
	// 7: a zipline: stand under the line near its start and press jump; jump lets go
	ClimbZipline *line = memnew(ClimbZipline);
	line->set_end(Vector3(16.0, -0.4, 0.0));
	add_child(line);
	line->set_position(Vector3(24.0, 2.8, 0.0));
	box(Vector3(24.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2));
	sign(Vector3(24.0, 3.8, 2.0), "7  ZIPLINE\nStand under the line, jump to grab it\nJump lets go early");
	// 8: a pole and a rope: hug them with jump, W / S climb, A / D round, jump kicks off
	pole(Vector3(44.0, 0.0, 0.0), 0.1, 5.0);
	pole(Vector3(48.0, 0.0, 0.0), 0.03, 5.0);
	sign(Vector3(46.0, 3.0, 2.0), "8  POLE and ROPE\nJump at them, W / S climb, A / D go round\nJump kicks off");
	// 10: a pool: a diving tower to jump from (grab its edge: 2.5 m), a 16 x 16 m basin 3 m deep. In the water: jump rises, crouch dives, the swim clips play.
	box(Vector3(60.5, 1.25, 0.0), Vector3(3.0, 2.5, 3.0)); // (x 59 .. 62: its edge is the pool's edge)
	for (int step = 0; step < 7; step++) { // (steps out of the pool, 0.375 m each (the player steps up 0.4 at most), the top one 0.375 m under the deck)
		const double top = -0.375 * (step + 1);
		box(Vector3(62.25 + 0.5 * step, (-3.0 + top) * 0.5, 0.0), Vector3(0.5, top + 3.0, 3.0), Color(0.6, 0.66, 0.72));
	}
	sign(Vector3(70.0, 3.2, 10.0),
			"10  POOL\nSwim: walk in (over 1 m deep you float), jump rises, crouch dives\nDive: catch the tower's edge (jump at it), walk off it into the water");
	// 9: a tall wall with a ledge: jump to grab the top edge, shimmy, hop up (jump + direction), pull up (W)
	box(Vector3(56.0, 1.5, -3.0), Vector3(8.0, 3.0, 2.0)); // (3 m: the climb catches an edge up to 3.2 m above the feet)
	sign(Vector3(56.0, 3.0, 1.0), "9  LEDGE\nJump at the edge to catch it, A / D shimmy,\nW pulls up, jump + direction hops");
}

// The floor, 4 m thick, with a hole 16 x 16 m and 3 m deep at x 62..78 for the pool, and the pool's swimming (the water stands at y = -0.3).
void ClimbCourse::floor_and_pool() {
	box(Vector3(-2.0, -2.0, 25.0), Vector3(128.0, 4.0, 110.0)); // x -66 .. 62, z -30 .. 80 (the ledge course stands at z 19..44)
	box(Vector3(70.0, -2.0, -19.0), Vector3(16.0, 4.0, 22.0)); // north of the pool
	box(Vector3(70.0, -2.0, 44.0), Vector3(16.0, 4.0, 72.0)); // south of it, z 8 .. 80
	box(Vector3(82.0, -2.0, 25.0), Vector3(8.0, 4.0, 110.0)); // east of it
	box(Vector3(70.0, -3.2, 0.0), Vector3(16.0, 0.4, 16.0), Color(0.55, 0.62, 0.7)); // the pool's floor, its top at y = -3
	Ref<BoxMesh> volume;
	volume.instantiate();
	volume->set_size(Vector3(16.0, 2.7, 16.0));
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(Color(0.15, 0.45, 0.75, 0.4));
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	MeshInstance3D *water = memnew(MeshInstance3D);
	water->set_mesh(volume);
	water->set_material_override(material);
	add_child(water);
	water->set_position(Vector3(70.0, -1.65, 0.0));
	pool = memnew(ClimbPlaygroundPool);
	add_child(pool);
	const Vector3 at = get_global_position(); // (the pool works in world coordinates: the course may stand anywhere)
	pool->surface = at.y - 0.3;
	pool->area = Rect2(at.x + 62.0, at.z - 8.0, 16.0, 16.0);
}

void ClimbCourse::pole(const Vector3 &p_at, double p_radius, double p_height) {
	Ref<CylinderShape3D> shape;
	shape.instantiate();
	shape->set_radius(p_radius);
	shape->set_height(p_height);
	Ref<CylinderMesh> mesh;
	mesh.instantiate();
	mesh->set_top_radius(p_radius);
	mesh->set_bottom_radius(p_radius);
	mesh->set_height(p_height);
	StaticBody3D *body = solid(shape, mesh);
	add_child(body);
	body->set_position(p_at + Vector3(0.0, p_height * 0.5, 0.0));
}

void ClimbCourse::box(const Vector3 &p_at, const Vector3 &p_size, const Color &p_color) {
	Ref<BoxShape3D> shape;
	shape.instantiate();
	shape->set_size(p_size);
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	Ref<StandardMaterial3D> material;
	if (p_color.r >= 0.0) {
		material.instantiate();
		material->set_albedo(p_color);
		material->set_roughness(0.95);
	}
	StaticBody3D *body = solid(shape, mesh, material);
	add_child(body);
	body->set_position(p_at);
}

void ClimbCourse::sign(const Vector3 &p_at, const String &p_text) {
	Label3D *label = memnew(Label3D);
	label->set_text(p_text);
	label->set_font_size(28);
	label->set_pixel_size(0.008);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	label->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
	label->set_modulate(Color(1.0, 0.95, 0.6));
	add_child(label);
	label->set_position(p_at);
}

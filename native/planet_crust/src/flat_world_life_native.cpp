#include "flat_world_native.h"

#include "climb_props_native.h"
#include "flora_meshes_native.h"
#include "plant_species_native.h"
#include "player_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/gradient_texture1_d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/particle_process_material.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

const double kTau = 6.283185307179586476925286766559;
const double kPi = 3.1415926535897932384626433832795;

uint64_t seed_of(int64_t p_a, int64_t p_b, int64_t p_c) {
	return (uint64_t)(int64_t)UtilityFunctions::hash(Vector3i((int32_t)p_a, (int32_t)p_b, (int32_t)p_c));
}

Ref<RandomNumberGenerator> make_rng(uint64_t p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed);
	return rng;
}

inline double ss(double p_from, double p_to, double p_x) {
	return Math::smoothstep(p_from, p_to, p_x);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Campfire

void Campfire::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_daylight"), &Campfire::get_daylight);
	ClassDB::bind_method(D_METHOD("set_daylight", "value"), &Campfire::set_daylight);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "daylight"), "set_daylight", "get_daylight");
	ClassDB::bind_method(D_METHOD("get_rain"), &Campfire::get_rain);
	ClassDB::bind_method(D_METHOD("set_rain", "value"), &Campfire::set_rain);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain"), "set_rain", "get_rain");
}

Campfire::Campfire() {
	light = memnew(OmniLight3D);
	flames = memnew(GPUParticles3D);
	time = UtilityFunctions::randf() * 10.0;
}

void Campfire::_ready() {
	light->set("light_color", Color(1.0f, 0.6f, 0.25f));
	light->set("omni_range", 16.0);
	light->set("shadow_enabled", false);
	light->set_position(Vector3(0.0f, 0.9f, 0.0f));
	add_child(light);
	flames->set_amount(28);
	flames->set_lifetime(0.9);
	flames->set_visibility_aabb(AABB(Vector3(-2, -1, -2), Vector3(4, 5, 4)));
	Ref<ParticleProcessMaterial> process;
	process.instantiate();
	process->set("emission_shape", (int)ParticleProcessMaterial::EMISSION_SHAPE_SPHERE);
	process->set("emission_sphere_radius", 0.22);
	process->set("gravity", Vector3(0.0f, 2.6f, 0.0f));
	process->set("initial_velocity_min", 0.2);
	process->set("initial_velocity_max", 0.6);
	process->set("scale_min", 0.6);
	process->set("scale_max", 1.3);
	Ref<Gradient> ramp;
	ramp.instantiate();
	PackedColorArray ramp_colors;
	ramp_colors.push_back(Color(1.0f, 0.85f, 0.3f, 1.0f));
	ramp_colors.push_back(Color(1.0f, 0.35f, 0.05f, 0.8f));
	ramp_colors.push_back(Color(0.3f, 0.05f, 0.0f, 0.0f));
	ramp->set_colors(ramp_colors);
	PackedFloat32Array offsets;
	offsets.push_back(0.0f);
	offsets.push_back(0.5f);
	offsets.push_back(1.0f);
	ramp->set_offsets(offsets);
	Ref<GradientTexture1D> ramp_texture;
	ramp_texture.instantiate();
	ramp_texture->set_gradient(ramp);
	process->set("color_ramp", ramp_texture);
	flames->set_process_material(process);
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(Vector3(0.16f, 0.2f, 0.16f));
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mesh->set_material(material);
	flames->set_draw_pass_mesh(0, mesh);
	flames->set_position(Vector3(0.0f, 0.35f, 0.0f));
	add_child(flames);
}

void Campfire::_process(double p_delta) {
	time += p_delta;
	const double strength = (1.0 - daylight * 0.9) * (1.0 - rain * 0.5);
	light->set("light_energy", (1.6 + std::sin(time * 13.0) * 0.25 + std::sin(time * 5.3) * 0.2) * (0.25 + strength));
	flames->set_emitting(true);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WaterfallMist

WaterfallMist::WaterfallMist() {
	set_amount(36);
	set_lifetime(2.4);
	set_visibility_aabb(AABB(Vector3(-8, -3, -8), Vector3(16, 12, 16)));
	set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	Ref<ParticleProcessMaterial> process;
	process.instantiate();
	process->set("emission_shape", (int)ParticleProcessMaterial::EMISSION_SHAPE_SPHERE);
	process->set("emission_sphere_radius", 1.8);
	process->set("gravity", Vector3(0.0f, 0.5f, 0.0f));
	process->set("initial_velocity_min", 0.3);
	process->set("initial_velocity_max", 1.0);
	process->set("scale_min", 1.2);
	process->set("scale_max", 2.6);
	Ref<Gradient> ramp;
	ramp.instantiate();
	PackedColorArray ramp_colors;
	ramp_colors.push_back(Color(1, 1, 1, 0.0f));
	ramp_colors.push_back(Color(1, 1, 1, 0.28f));
	ramp_colors.push_back(Color(1, 1, 1, 0.0f));
	ramp->set_colors(ramp_colors);
	PackedFloat32Array offsets;
	offsets.push_back(0.0f);
	offsets.push_back(0.3f);
	offsets.push_back(1.0f);
	ramp->set_offsets(offsets);
	Ref<GradientTexture1D> ramp_texture;
	ramp_texture.instantiate();
	ramp_texture->set_gradient(ramp);
	process->set("color_ramp", ramp_texture);
	set_process_material(process);
	Ref<SphereMesh> mesh;
	mesh.instantiate();
	mesh->set_radius(0.5);
	mesh->set_height(1.0);
	mesh->set_radial_segments(6);
	mesh->set_rings(3);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mesh->set_material(material);
	set_draw_pass_mesh(0, mesh);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldStructures

namespace {
const Color WOOD(0.45f, 0.31f, 0.19f);
const Color WOOD_DARK(0.3f, 0.2f, 0.13f);
const Color ROOF(0.55f, 0.22f, 0.16f);
const Color STONE(0.52f, 0.5f, 0.47f);
const Color STONE_DARK(0.38f, 0.37f, 0.36f);
} // namespace

void WorldStructures::_bind_methods() {
	ClassDB::bind_static_method("WorldStructures", D_METHOD("plan", "coord", "noise"), &WorldStructures::plan);
	ClassDB::bind_method(D_METHOD("build", "chunk", "plan", "world_seed"), &WorldStructures::build);
	ClassDB::bind_static_method("WorldStructures", D_METHOD("kind_name", "kind"), &WorldStructures::kind_name);
	BIND_ENUM_CONSTANT(CABIN);
	BIND_ENUM_CONSTANT(TOWER);
	BIND_ENUM_CONSTANT(CIRCLE);
	BIND_ENUM_CONSTANT(CAMP);
}

WorldStructures::WorldStructures() {
	builder.instantiate();
}

String WorldStructures::kind_name(int p_kind) {
	static const char *names[] = { "CABIN", "TOWER", "CIRCLE", "CAMP" };
	return p_kind >= 0 && p_kind < 4 ? String(names[p_kind]) : String();
}

// {} or {kind, position (world), radius, yaw}.
Dictionary WorldStructures::plan(const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise) {
	const StructurePlan found = plan_of(p_coord, *p_noise.ptr());
	Dictionary out;
	if (found.valid) {
		out["kind"] = found.kind;
		out["position"] = found.position;
		out["radius"] = found.radius;
		out["yaw"] = found.yaw;
	}
	return out;
}

StructurePlan WorldStructures::plan_of(const Vector2i &p_coord, TerrainNoise &p_noise) {
	const Ref<WorldSettings> &settings = p_noise.get_settings();
	StructurePlan none;
	const Ref<RandomNumberGenerator> rng = make_rng(seed_of(settings->get_world_seed() + 77, p_coord.x, p_coord.y));
	if (rng->randf() > CHANCE) {
		return none;
	}
	const double size = settings->get_chunk_size();
	const Vector2 origin = Vector2((real_t)p_coord.x, (real_t)p_coord.y) * (real_t)size;
	for (int attempt = 0; attempt < 8; attempt++) {
		const double x = origin.x + rng->randf_range(MARGIN, size - MARGIN);
		const double z = origin.y + rng->randf_range(MARGIN, size - MARGIN);
		const double ground = p_noise.height(x, z);
		if (ground < p_noise.water_level(x, z) + 1.5 || Vector2((real_t)x, (real_t)z).length() < 20.0) {
			continue;
		}
		bool flat = true; // the whole footprint is level (no cabin hanging off a slope)
		for (const Vector2 &offset : { Vector2(7, 0), Vector2(-7, 0), Vector2(0, 7), Vector2(0, -7) }) {
			if (std::abs(p_noise.height(x + offset.x, z + offset.y) - ground) > 1.2) {
				flat = false;
			}
		}
		if (!flat) {
			continue;
		}
		const int biome = p_noise.biome(x, z, ground, p_noise.slope(x, z));
		int kind = CIRCLE;
		const double pick = rng->randf();
		switch (biome) {
			case TerrainNoise::FOREST:
				kind = pick < 0.45 ? CABIN : (pick < 0.8 ? CAMP : TOWER);
				break;
			case TerrainNoise::MEADOW:
				kind = pick < 0.35 ? CABIN : (pick < 0.6 ? TOWER : CIRCLE);
				break;
			case TerrainNoise::ROCKY:
				kind = pick < 0.5 ? CIRCLE : TOWER;
				break;
			case TerrainNoise::BEACH:
				kind = CAMP;
				break;
			case TerrainNoise::DESERT:
				kind = pick < 0.6 ? CIRCLE : TOWER;
				break;
			default:
				continue;
		}
		StructurePlan found;
		found.valid = true;
		found.kind = kind;
		found.position = Vector3((real_t)x, (real_t)ground, (real_t)z);
		found.radius = 9.0;
		found.yaw = Math::snapped(rng->randf() * kTau, kPi * 0.5);
		return found;
	}
	return none;
}

void WorldStructures::build(Node3D *p_chunk, const Dictionary &p_plan, int64_t p_world_seed) {
	StructurePlan found;
	found.valid = true;
	found.kind = p_plan["kind"];
	found.position = p_plan["position"];
	found.radius = p_plan["radius"];
	found.yaw = p_plan["yaw"];
	build_plan(p_chunk, found, p_world_seed);
}

// Adds the structure of the plan under the chunk (which sits at its own world position).
void WorldStructures::build_plan(Node3D *p_chunk, const StructurePlan &p_plan, int64_t p_world_seed) {
	const Ref<RandomNumberGenerator> rng = make_rng(seed_of(p_world_seed + 5, (int)p_plan.position.x, (int)p_plan.position.z));
	const Vector3 local = p_plan.position - p_chunk->get_position();
	const Transform3D base(Basis(Vector3(0, 1, 0), (real_t)p_plan.yaw), local);
	Node3D *node = memnew(Node3D);
	node->set_transform(base);
	p_chunk->add_child(node);
	switch (p_plan.kind) {
		case CABIN:
			cabin(rng, node);
			break;
		case TOWER:
			tower(rng, node);
			break;
		case CIRCLE:
			circle(rng);
			break;
		case CAMP:
			camp(rng, node);
			break;
	}
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(builder->commit());
	instance->set_material_override(FloraMeshes::structure_material());
	node->add_child(instance);
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	node->add_child(body);
	for (const auto &entry : boxes) {
		Ref<BoxShape3D> shape;
		shape.instantiate();
		shape->set_size(entry.second);
		CollisionShape3D *collision = memnew(CollisionShape3D);
		collision->set_shape(shape);
		collision->set_transform(entry.first);
		body->add_child(collision);
	}
}

// A solid box: mesh and collider (centre, size, yaw about the structure's up axis, tilt about X).
void WorldStructures::box(const Vector3 &p_center, const Vector3 &p_size, const Color &p_color, double p_yaw, double p_tilt, bool p_collide) {
	const Transform3D transform(Basis(Vector3(0, 1, 0), (real_t)p_yaw) * Basis(Vector3(1, 0, 0), (real_t)p_tilt), p_center);
	builder->set_xf(transform);
	const Vector3 h = p_size * 0.5f;
	const Color c(p_color.r, p_color.g, p_color.b, 0.0f);
	const Color dark = c.darkened(0.2f);
	const Vector3 corners[8] = { Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, h.y, -h.z), Vector3(-h.x, h.y, -h.z),
		Vector3(-h.x, -h.y, h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) };
	// counter clockwise seen from outside: front (+z), back, left, right, top, bottom
	builder->add_quad(corners[4], corners[5], corners[6], corners[7], c);
	builder->add_quad(corners[1], corners[0], corners[3], corners[2], c.darkened(0.1f));
	builder->add_quad(corners[0], corners[4], corners[7], corners[3], dark);
	builder->add_quad(corners[5], corners[1], corners[2], corners[6], dark);
	builder->add_quad(corners[7], corners[6], corners[2], corners[3], c.lightened(0.08f));
	builder->add_quad(corners[0], corners[1], corners[5], corners[4], dark);
	builder->set_xf(Transform3D());
	if (p_collide) {
		boxes.push_back({ transform, p_size });
	}
}

void WorldStructures::cabin(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node) {
	const double width = p_rng->randf_range(5.5, 7.0);
	const double depth = p_rng->randf_range(4.0, 5.0);
	const double wall = 2.7;
	const double thick = 0.28;
	const double door = 1.2;
	auto v = [](double x, double y, double z) { return Vector3((real_t)x, (real_t)y, (real_t)z); };
	box(v(0.0, 0.05, 0.0), v(width, 0.3, depth), WOOD_DARK);
	box(v(0.0, wall * 0.5 + 0.2, -depth * 0.5), v(width, wall, thick), WOOD);
	box(v(-width * 0.5, wall * 0.5 + 0.2, 0.0), v(thick, wall, depth), WOOD);
	box(v(width * 0.5, wall * 0.5 + 0.2, 0.0), v(thick, wall, depth), WOOD);
	const double side = (width - door) * 0.5;
	const double post = (door + side) * 0.5;
	box(v(-post, wall * 0.5 + 0.2, depth * 0.5), v(side, wall, thick), WOOD);
	box(v(post, wall * 0.5 + 0.2, depth * 0.5), v(side, wall, thick), WOOD);
	box(v(0.0, wall - 0.35 + 0.2, depth * 0.5), v(door, 0.7, thick), WOOD);
	// the roof: two slabs leaning on a ridge, and the triangle gables under them
	const double pitch = 0.62;
	const double slab = (width * 0.5 + 0.5) / std::cos(pitch);
	const double ridge = wall + 0.2 + (width * 0.5) * std::tan(pitch);
	for (const double sign : { -1.0, 1.0 }) {
		roof_slab(v(sign * (width * 0.25 + 0.1), wall + 0.2 + width * 0.25 * std::tan(pitch), 0.0), v(slab, 0.2, depth + 0.8), -sign * pitch);
	}
	for (const double end : { -1.0, 1.0 }) {
		const double z = end * (depth * 0.5);
		const Color gable = end > 0.0 ? Color(WOOD.r, WOOD.g, WOOD.b, 0.0f) : Color(WOOD.r, WOOD.g, WOOD.b, 0.0f).darkened(0.1f);
		builder->add_tri(v(-width * 0.5, wall + 0.2, z), v(width * 0.5, wall + 0.2, z), v(0.0, ridge, z), gable);
		builder->add_tri(v(-width * 0.5, wall + 0.2, z), v(0.0, ridge, z), v(width * 0.5, wall + 0.2, z), Color(WOOD_DARK.r, WOOD_DARK.g, WOOD_DARK.b, 0.0f));
	}
	box(v(width * 0.3, ridge + 0.4, -depth * 0.25), v(0.7, 1.6, 0.7), STONE_DARK);
	// inside: a bed, a table with a stool, and a hearth under the chimney that lights the room
	const Color cloth(0.55f, 0.62f, 0.7f);
	box(v(-width * 0.5 + 1.0, 0.55, -depth * 0.5 + 1.1), v(1.0, 0.4, 2.0), WOOD_DARK);
	const Vector3 bedding = v(-width * 0.5 + 1.0, 0.8, -depth * 0.5 + 1.1);
	box(bedding, v(0.95, 0.15, 1.9), cloth, 0.0, 0.0, false);
	box(v(-0.4, 0.75, 0.1), v(1.3, 0.1, 0.8), WOOD);
	box(v(-0.4, 0.4, 0.1), v(0.2, 0.7, 0.6), WOOD_DARK);
	box(v(0.7, 0.45, 0.5), v(0.45, 0.35, 0.45), WOOD_DARK);
	Campfire *hearth = memnew(Campfire);
	hearth->set_position(v(width * 0.3, 0.35, -depth * 0.25 + 0.7));
	hearth->set_scale(Vector3(1, 1, 1) * 0.6f);
	hearth->add_to_group("campfire");
	p_node->add_child(hearth);
}

void WorldStructures::roof_slab(const Vector3 &p_center, const Vector3 &p_size, double p_roll) {
	// a slab tilted about the Z axis (ridge direction): built from a box rotated by hand
	const Basis basis(Vector3(0, 0, 1), (real_t)p_roll);
	const Transform3D transform(basis, p_center);
	builder->set_xf(transform);
	const Vector3 h = p_size * 0.5f;
	const Color c(ROOF.r, ROOF.g, ROOF.b, 0.0f);
	const Vector3 v[8] = { Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, h.y, -h.z), Vector3(-h.x, h.y, -h.z),
		Vector3(-h.x, -h.y, h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) };
	builder->add_quad(v[4], v[5], v[6], v[7], c.darkened(0.1f));
	builder->add_quad(v[1], v[0], v[3], v[2], c.darkened(0.1f));
	builder->add_quad(v[0], v[4], v[7], v[3], c.darkened(0.2f));
	builder->add_quad(v[5], v[1], v[2], v[6], c.darkened(0.2f));
	builder->add_quad(v[7], v[6], v[2], v[3], c.lightened(0.06f));
	builder->add_quad(v[0], v[1], v[5], v[4], c.darkened(0.3f));
	builder->set_xf(Transform3D());
	boxes.push_back({ transform, p_size });
}

void WorldStructures::tower(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node) {
	const double radius = p_rng->randf_range(2.8, 3.4);
	const int sides = 8;
	const double chord = 2.0 * radius * std::sin(kPi / (double)sides);
	const int climb_side = (int)(p_rng->randi() % sides);
	auto v = [](double x, double y, double z) { return Vector3((real_t)x, (real_t)y, (real_t)z); };
	for (int side = 0; side < sides; side++) {
		const double angle = kTau * (double)side / (double)sides;
		const double base_height = p_rng->randf_range(9.0, 13.0);
		double height = base_height - (double)(p_rng->randi() % 3) * 1.7; // jagged top
		if (side == climb_side) {
			height = 12.0; // the climbable wall is tall and whole
		}
		const Vector3 out((real_t)std::sin(angle), 0.0f, (real_t)std::cos(angle));
		const Vector3 center = out * (real_t)radius + v(0.0, height * 0.5 - 0.3, 0.0);
		if (side == (climb_side + 4) % sides) { // a doorway on the far side: wall only above it
			box(v(out.x * radius, (height + 2.2) * 0.5 - 0.3, out.z * radius), v(chord, height - 2.2, 0.7), STONE, angle);
			continue;
		}
		box(center, v(chord + 0.05, height, 0.7), side % 2 == 0 ? STONE : STONE_DARK, angle);
	}
	box(v(0.0, -0.1, 0.0), v(radius * 2.0, 0.4, radius * 2.0), STONE_DARK, 0.0, 0.0, false);
	ClimbHoldWall *holds = memnew(ClimbHoldWall);
	holds->set_columns(5);
	holds->set_rows(30);
	holds->set_spacing(Vector2(0.45f, 0.4f));
	const double angle = kTau * (double)climb_side / (double)sides;
	holds->set_position(Vector3((real_t)std::sin(angle), 0.0f, (real_t)std::cos(angle)) * (real_t)(radius + 0.35) + v(0.0, 0.6, 0.0));
	holds->set_rotation(Vector3(0.0f, (real_t)angle, 0.0f));
	p_node->add_child(holds);
}

void WorldStructures::circle(const Ref<RandomNumberGenerator> &p_rng) {
	const int count = (int)p_rng->randi_range(7, 10);
	auto v = [](double x, double y, double z) { return Vector3((real_t)x, (real_t)y, (real_t)z); };
	for (int index = 0; index < count; index++) {
		const double angle = kTau * (double)index / (double)count;
		const double height = p_rng->randf_range(2.4, 4.0);
		const double width = p_rng->randf_range(0.9, 1.4);
		const double depth = p_rng->randf_range(0.5, 0.8);
		const double yaw = angle + p_rng->randf_range(-0.12, 0.12);
		box(v(std::sin(angle) * 5.0, height * 0.5 - 0.3, std::cos(angle) * 5.0), v(width, height, depth), index % 2 == 0 ? STONE : STONE_DARK, yaw);
	}
	box(v(0.0, 0.2, 0.0), v(1.8, 0.9, 1.1), STONE_DARK, p_rng->randf() * kTau);
}

void WorldStructures::camp(const Ref<RandomNumberGenerator> &p_rng, Node3D *p_node) {
	auto v = [](double x, double y, double z) { return Vector3((real_t)x, (real_t)y, (real_t)z); };
	for (int index = 0; index < 8; index++) {
		const double angle = kTau * (double)index / 8.0;
		builder->set_xf(Transform3D(Basis(), v(std::sin(angle) * 0.85, 0.12, std::cos(angle) * 0.85)));
		builder->add_blob(Vector3(), Vector3(0.3f, 0.22f, 0.28f), Color(0.3f, 0.3f, 0.3f, 0.0f), Color(0.5f, 0.5f, 0.48f, 0.0f), p_rng, 0.3);
	}
	builder->set_xf(Transform3D());
	for (int index = 0; index < 3; index++) {
		const double angle = (double)index * kTau / 3.0 + 0.4;
		builder->set_xf(Transform3D(Basis(Vector3(0, 1, 0), (real_t)angle) * Basis(Vector3(0, 0, 1), (real_t)(kPi * 0.5)), v(0.0, 0.18, 0.0)));
		builder->add_frustum(Vector3(), 1.3, 0.1, 0.09, 5, Color(0.25f, 0.17f, 0.1f, 0.0f), Color(0.3f, 0.2f, 0.12f, 0.0f));
	}
	builder->set_xf(Transform3D());
	// a log to sit on, and a tent
	box(v(2.2, 0.25, 0.4), v(2.2, 0.45, 0.5), WOOD_DARK, 0.4, 0.0, true);
	builder->set_xf(Transform3D(Basis(Vector3(0, 1, 0), 0.3f), v(-3.4, 0.0, -1.6)));
	const Color cloth(0.72f, 0.62f, 0.4f, 0.0f);
	builder->add_tri(v(-1.2, 0.0, 1.4), v(1.2, 0.0, 1.4), v(0.0, 1.5, 1.4), cloth);
	builder->add_tri(v(-1.2, 0.0, -1.4), v(0.0, 1.5, -1.4), v(1.2, 0.0, -1.4), cloth.darkened(0.1f));
	builder->add_quad(v(-1.2, 0.0, 1.4), v(0.0, 1.5, 1.4), v(0.0, 1.5, -1.4), v(-1.2, 0.0, -1.4), cloth.darkened(0.15f));
	builder->add_quad(v(1.2, 0.0, 1.4), v(1.2, 0.0, -1.4), v(0.0, 1.5, -1.4), v(0.0, 1.5, 1.4), cloth.darkened(0.05f));
	builder->set_xf(Transform3D());
	Campfire *fire = memnew(Campfire);
	fire->set_position(Vector3());
	fire->add_to_group("campfire");
	p_node->add_child(fire);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldScatter

namespace {
std::atomic<float> focus_x{ 0.0f };
std::atomic<float> focus_z{ 0.0f };

const double SPACING[5] = { 6.5, 5.0, 1.7, 3.2, 2.6 };
const double MAX_CHANCE[5] = { 0.85, 0.4, 0.95, 0.7, 0.5 };
} // namespace

void WorldScatter::_bind_methods() {
	ClassDB::bind_static_method("WorldScatter", D_METHOD("get_focus"), &WorldScatter::get_focus);
	ClassDB::bind_static_method("WorldScatter", D_METHOD("set_focus", "value"), &WorldScatter::set_focus);
}

Vector2 WorldScatter::get_focus() {
	return Vector2(focus_x.load(), focus_z.load());
}

void WorldScatter::set_focus(const Vector2 &p_value) {
	focus_x.store(p_value.x);
	focus_z.store(p_value.y);
}

void WorldScatter::set_grid(const std::vector<float> &p_heights, double p_step) {
	heights = p_heights;
	grid_step = p_step;
	grid_cells = (int)Math::round(std::sqrt((double)p_heights.size())) - 1;
}

// A far (horizon) tile: only sparse, very cheap trees, no colliders.
void WorldScatter::populate_far(Node3D *p_chunk, const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, const std::vector<float> &p_heights, double p_step) {
	set_grid(p_heights, p_step);
	chunk = p_chunk;
	coord = p_coord;
	noise = p_noise;
	settings = noise->get_settings();
	species = SpeciesRegistry::for_settings(settings.ptr());
	rng = make_rng(seed_of(settings->get_world_seed(), coord.x, coord.y));
	body = nullptr;
	grid(13.0, [this](double x, double z, double ground, int, double steep) {
		const Ref<PlantSpecies> tree = pick(PlantSpecies::CANOPY, x, z, ground, steep);
		if (tree.is_null() || !PlantMeshes::has_far(tree)) {
			return;
		}
		if (rng->randf() > pick_chance * settings->get_tree_density()) {
			return;
		}
		const int variant = (int)(rng->randi() % 2);
		const double scale = rng->randf_range(0.8, 1.3);
		const double yaw = rng->randf_range(0.0, kTau);
		add_plant(tree, variant, x, z, ground - 0.2, scale, yaw, Color(1, 1, 1), true);
	}, false);
	flush(false);
}

void WorldScatter::populate(Node3D *p_chunk, const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, bool p_near, const std::vector<float> &p_heights, double p_step) {
	set_grid(p_heights, p_step);
	chunk = p_chunk;
	coord = p_coord;
	noise = p_noise;
	settings = noise->get_settings();
	species = SpeciesRegistry::for_settings(settings.ptr());
	rng = make_rng(seed_of(settings->get_world_seed(), coord.x, coord.y));
	clearing = WorldStructures::plan_of(coord, *noise.ptr());
	body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	chunk->add_child(body);
	scatter(PlantSpecies::CANOPY);
	rocks();
	scatter(PlantSpecies::UNDERSTORY);
	if (p_near) {
		scatter(PlantSpecies::GRASSLAND);
		scatter(PlantSpecies::MEADOW);
		scatter(PlantSpecies::COVER);
	}
	features();
	flush(p_near);
}

// Calls place(world_x, world_z, ground, biome, steep) for each jittered grid point. The biome is only worked out when `with_biome` is set.
void WorldScatter::grid(double p_spacing, const Place &p_place, bool p_with_biome) {
	const double size = settings->get_chunk_size();
	const int count = (int)(size / p_spacing);
	const Vector3 origin = chunk->get_position();
	for (int row = 0; row < count; row++) {
		for (int column = 0; column < count; column++) {
			const double rx = rng->randf();
			const double x = (double)origin.x + ((double)column + rx) * p_spacing;
			const double rz = rng->randf();
			const double z = (double)origin.z + ((double)row + rz) * p_spacing;
			const double ground = grid_height(x, z);
			water_here = noise->water_level(x, z);
			if (ground < water_here + 0.9) {
				continue;
			}
			if (clearing.valid && Vector2((real_t)x, (real_t)z).distance_to(Vector2(clearing.position.x, clearing.position.z)) < clearing.radius) {
				continue;
			}
			const double steep = grid_slope(x, z);
			p_place(x, z, ground, p_with_biome ? noise->biome(x, z, ground, steep) : -1, steep);
		}
	}
}

// One layer of plants over the tile.
void WorldScatter::scatter(int p_layer) {
	const double density = p_layer <= PlantSpecies::UNDERSTORY ? settings->get_tree_density() : settings->get_grass_density();
	grid(SPACING[p_layer], [this, p_layer, density](double x, double z, double ground, int, double steep) {
		if (p_layer == PlantSpecies::CANOPY && Vector2((real_t)x, (real_t)z).length() < 14.0) {
			return; // the spawn clearing
		}
		const Ref<PlantSpecies> plant = pick(p_layer, x, z, ground, steep);
		if (plant.is_valid() && rng->randf() <= pick_chance * density) {
			place_plant(plant, x, z, ground);
		}
	}, false);
}

// The species of `layer` that grows at this spot, chosen at random in proportion to how well each fits, or null for bare ground. Sets `pick_chance`.
Ref<PlantSpecies> WorldScatter::pick(int p_layer, double p_x, double p_z, double p_ground, double p_steep) {
	wet_here = noise->moisture(p_x, p_z);
	const double warm = noise->heat(p_x, p_z, p_ground);
	const double above = p_ground - water_here;
	const Array candidates = species->in_layer(p_layer);
	weights.assign((size_t)candidates.size(), 0.0);
	double total = 0.0;
	for (int index = 0; index < candidates.size(); index++) {
		const Ref<PlantSpecies> one = candidates[index];
		double weight = one->fitness(wet_here, warm, above, p_steep) * one->get_density();
		if (weight > 0.003 && one->get_patch_strength() > 0.0) { // some plants only grow in clumps
			const Vector2 offset = one->get_patch_offset();
			const double patch = noise->detail(p_x * one->get_patch_freq() + offset.x, p_z * one->get_patch_freq() + offset.y);
			weight *= Math::lerp(1.0, ss(0.5, 0.66, patch), one->get_patch_strength());
		}
		weights[index] = weight;
		total += weight;
	}
	pick_chance = std::min(total, MAX_CHANCE[p_layer]);
	if (total <= 0.0) {
		return Ref<PlantSpecies>();
	}
	double roll = rng->randf() * total;
	for (int index = 0; index < candidates.size(); index++) {
		roll -= weights[index];
		if (roll <= 0.0) {
			return candidates[index];
		}
	}
	return candidates[candidates.size() - 1];
}

// Plants one plant: size, turn, mesh variant and colour all differ from its neighbours.
void WorldScatter::place_plant(const Ref<PlantSpecies> &p_plant, double p_x, double p_z, double p_ground) {
	const double scale = 1.0 + rng->randf_range(-p_plant->get_size_spread(), p_plant->get_size_spread());
	const double yaw = rng->randf_range(0.0, kTau);
	const int variant = (int)(rng->randi() % (uint32_t)p_plant->get_variants());
	Color tint(1, 1, 1);
	if (p_plant->layer() == PlantSpecies::GRASSLAND) { // dry ground browns the grass
		tint = Color(1.0f, 1.0f, 1.0f).lerp(Color(1.25f, 1.05f, 0.7f), (real_t)((1.0 - wet_here) * 0.7));
		tint = tint.darkened((real_t)rng->randf_range(0.0, 0.2));
	} else {
		const double shade = rng->randf_range(0.9, 1.1);
		const double green = shade * rng->randf_range(0.97, 1.03);
		tint = Color((real_t)shade, (real_t)green, (real_t)shade);
	}
	add_plant(p_plant, variant, p_x, p_z, p_ground - (p_plant->is_tree() ? 0.15 : 0.03), scale, yaw, tint);
	const Vector2 foot = p_plant->footprint(); // trunks stop the player; the rest can be walked through
	if (foot != Vector2()) {
		add_cylinder((double)foot.x * scale, (double)foot.y * scale, Vector3((real_t)p_x, (real_t)(p_ground + (double)foot.y * scale * 0.5), (real_t)p_z));
	}
}

void WorldScatter::rocks() {
	grid(ROCK_SPACING, [this](double x, double z, double ground, int biome, double steep) {
		if (Vector2((real_t)x, (real_t)z).length() < 10.0) {
			return;
		}
		double chance = 0.1;
		double big = 1.0;
		switch (biome) {
			case TerrainNoise::ROCKY:
				chance = 0.55;
				big = 2.2;
				break;
			case TerrainNoise::SNOW:
				chance = 0.3;
				big = 1.8;
				break;
			case TerrainNoise::BEACH:
				chance = 0.1;
				big = 0.7;
				break;
			case TerrainNoise::DESERT:
				chance = 0.2;
				big = 1.4;
				break;
			default:
				break;
		}
		chance += steep * 0.3;
		if (rng->randf() > chance * settings->get_rock_density()) {
			return;
		}
		const double scale = rng->randf_range(0.5, 1.5) * big;
		const int kind = FloraMeshes::ROCK;
		const int variant = (int)(rng->randi() % (uint32_t)FloraMeshes::variant_count(kind));
		const double yaw = rng->randf_range(0.0, kTau);
		add(kind, x, z, ground - scale * 0.15, scale, yaw, Color(1, 1, 1), variant);
		add_box(Vector3(1.7f, 1.0f, 1.5f) * (real_t)scale, Vector3((real_t)x, (real_t)(ground + scale * 0.2), (real_t)z), yaw);
	});
}

// Bigger things that stand out from afar: fallen logs, stumps, rock spires, driftwood.
void WorldScatter::features() {
	grid(ROCK_SPACING * 1.4, [this](double x, double z, double ground, int biome, double) {
		int kind = FloraMeshes::LOG;
		double chance = 0.0;
		switch (biome) {
			case TerrainNoise::FOREST:
				chance = 0.16;
				kind = rng->randf() < 0.6 ? (int)FloraMeshes::LOG : (int)FloraMeshes::STUMP;
				break;
			case TerrainNoise::MARSH:
				chance = 0.1;
				kind = FloraMeshes::STUMP;
				break;
			case TerrainNoise::BEACH:
				chance = 0.06;
				break;
			case TerrainNoise::ROCKY:
				chance = 0.16;
				kind = FloraMeshes::SPIRE;
				break;
			case TerrainNoise::SNOW:
				chance = 0.16;
				kind = FloraMeshes::SPIRE;
				break;
			case TerrainNoise::DESERT:
				chance = 0.1;
				kind = FloraMeshes::SPIRE;
				break;
			default:
				break;
		}
		if (Vector2((real_t)x, (real_t)z).length() < 16.0 || rng->randf() > chance * settings->get_rock_density()) {
			return;
		}
		const double scale = rng->randf_range(0.8, 1.4);
		const double yaw = rng->randf_range(0.0, kTau);
		add(kind, x, z, ground - 0.08, scale, yaw, Color(1, 1, 1));
		Vector3 size;
		if (kind == FloraMeshes::LOG) {
			size = Vector3(3.6f, 0.6f, 0.6f) * (real_t)scale;
		} else if (kind == FloraMeshes::STUMP) {
			size = Vector3(0.8f, 0.8f, 0.8f) * (real_t)scale;
		} else {
			size = Vector3(1.6f, 5.0f, 1.6f) * (real_t)scale;
		}
		add_box(size, Vector3((real_t)x, (real_t)(ground + (double)size.y * 0.4), (real_t)z), yaw);
	});
}

void WorldScatter::add(int p_kind, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint, int p_variant) {
	if (p_variant < 0) {
		p_variant = (int)(rng->randi() % (uint32_t)FloraMeshes::variant_count(p_kind));
	}
	queue(p_kind * 100 + p_variant, p_x, p_z, p_ground, p_scale, p_yaw, p_tint);
}

void WorldScatter::add_plant(const Ref<PlantSpecies> &p_plant, int p_variant, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint, bool p_far) {
	queue((p_far ? FAR_KEY : PLANT_KEY) + (int)p_plant->get_id() * 100 + p_variant, p_x, p_z, p_ground, p_scale, p_yaw, p_tint);
}

void WorldScatter::queue(int p_key, double p_x, double p_z, double p_ground, double p_scale, double p_yaw, const Color &p_tint) {
	if (!batches.count(p_key)) {
		batches[p_key] = std::vector<Transform3D>();
		colors[p_key] = std::vector<Color>();
		order.push_back(p_key);
	}
	const Vector3 local = Vector3((real_t)p_x, (real_t)p_ground, (real_t)p_z) - chunk->get_position();
	batches[p_key].push_back(Transform3D(Basis(Vector3(0, 1, 0), (real_t)p_yaw).scaled(Vector3(1, 1, 1) * (real_t)p_scale), local));
	colors[p_key].push_back(p_tint);
}

void WorldScatter::add_box(const Vector3 &p_size, const Vector3 &p_at, double p_yaw) {
	Ref<BoxShape3D> shape;
	shape.instantiate();
	shape->set_size(p_size);
	CollisionShape3D *collision = memnew(CollisionShape3D);
	collision->set_shape(shape);
	collision->set_transform(Transform3D(Basis(Vector3(0, 1, 0), (real_t)p_yaw), p_at - chunk->get_position()));
	body->add_child(collision);
}

void WorldScatter::add_cylinder(double p_radius, double p_height, const Vector3 &p_at) {
	Ref<CylinderShape3D> shape;
	shape.instantiate();
	shape->set_radius(p_radius);
	shape->set_height(p_height);
	CollisionShape3D *collision = memnew(CollisionShape3D);
	collision->set_shape(shape);
	collision->set_transform(Transform3D(Basis(), p_at - chunk->get_position()));
	body->add_child(collision);
}

// 1 (the lighter tree) when this tile is further from the player than tree_lod_distance, else 0.
int WorldScatter::tree_lod() const {
	const double size = settings->get_chunk_size();
	const Vector2 middle((real_t)(((double)coord.x + 0.5) * size), (real_t)(((double)coord.y + 0.5) * size));
	return middle.distance_to(get_focus()) > settings->get_tree_lod_distance() ? 1 : 0;
}

void WorldScatter::flush(bool p_near) {
	for (const int key : order) {
		const std::vector<Transform3D> &transforms = batches[key];
		const std::vector<Color> &tints = colors[key];
		Ref<MultiMesh> multi;
		multi.instantiate();
		multi->set_transform_format(MultiMesh::TRANSFORM_3D);
		multi->set_use_colors(true);
		MultiMeshInstance3D *instance = memnew(MultiMeshInstance3D);
		bool short_range = false; // small plants are only drawn near the player
		if (key >= FAR_KEY) {
			const int id = (key - FAR_KEY) / 100;
			multi->set_mesh(species->far_mesh(id, key % 100));
		} else if (key >= PLANT_KEY) {
			const int id = (key - PLANT_KEY) / 100;
			const int variant = key % 100;
			const int layer = (int)species->by_id(id)->layer();
			const int lod = layer == PlantSpecies::CANOPY ? tree_lod() : 0;
			multi->set_mesh(species->mesh(id, variant, FloraMeshes::get_detailed(), lod));
			instance->set_meta("species", id);
			instance->set_meta("variant", variant);
			instance->set_meta("lod", lod);
			instance->set_meta("tree", layer == PlantSpecies::CANOPY);
			instance->add_to_group("world_flora");
			short_range = layer == PlantSpecies::GRASSLAND || layer == PlantSpecies::MEADOW;
		} else {
			const int kind = key / 100;
			multi->set_mesh(FloraMeshes::mesh(kind, key % 100, FloraMeshes::get_detailed()));
			instance->set_meta("kind", kind);
			instance->set_meta("variant", key % 100);
			instance->add_to_group("world_flora");
		}
		multi->set_instance_count((int64_t)transforms.size());
		for (size_t index = 0; index < transforms.size(); index++) {
			multi->set_instance_transform((int64_t)index, transforms[index]);
			multi->set_instance_color((int64_t)index, tints[index]);
		}
		instance->set_multimesh(multi);
		instance->set_material_override(FloraMeshes::material());
		if (short_range) {
			instance->set_visibility_range_end(GRASS_VISIBLE);
			instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		} else if (!p_near) {
			instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		}
		chunk->add_child(instance);
	}
}

// Ground height at a world point inside the tile, from the tile's own height grid, on the same triangles the terrain mesh and the physics heightmap use.
double WorldScatter::grid_height(double p_x, double p_z) const {
	const Vector3 here = chunk->get_position();
	const double fx = CLAMP(((double)p_x - (double)here.x) / grid_step, 0.0, (double)grid_cells - 0.001);
	const double fz = CLAMP(((double)p_z - (double)here.z) / grid_step, 0.0, (double)grid_cells - 0.001);
	const int column = (int)fx;
	const int row = (int)fz;
	const int stride = grid_cells + 1;
	const double tx = fx - (double)column;
	const double tz = fz - (double)row;
	const double h00 = heights[(size_t)row * stride + column];
	const double h10 = heights[(size_t)row * stride + column + 1];
	const double h01 = heights[(size_t)(row + 1) * stride + column];
	const double h11 = heights[(size_t)(row + 1) * stride + column + 1];
	if (tx + tz <= 1.0) {
		return h00 + (h10 - h00) * tx + (h01 - h00) * tz;
	}
	return h11 + (h01 - h11) * (1.0 - tx) + (h10 - h11) * (1.0 - tz);
}

double WorldScatter::grid_slope(double p_x, double p_z) const {
	const Vector3 here = chunk->get_position();
	const int column = CLAMP((int)(((double)p_x - (double)here.x) / grid_step), 0, grid_cells - 1);
	const int row = CLAMP((int)(((double)p_z - (double)here.z) / grid_step), 0, grid_cells - 1);
	const int stride = grid_cells + 1;
	const double h00 = heights[(size_t)row * stride + column];
	const double h10 = heights[(size_t)row * stride + column + 1];
	const double h01 = heights[(size_t)(row + 1) * stride + column];
	const double h11 = heights[(size_t)(row + 1) * stride + column + 1];
	const double dx = (h10 - h00 + h11 - h01) / (2.0 * grid_step);
	const double dz = (h01 - h00 + h11 - h10) / (2.0 * grid_step);
	return CLAMP((double)Vector2((real_t)dx, (real_t)dz).length(), 0.0, 1.0);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldAtmosphere

void WorldAtmosphere::_bind_methods() {
#define WAT_BIND(NAME, VT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WorldAtmosphere::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WorldAtmosphere::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VT, #NAME), "set_" #NAME, "get_" #NAME);
	WAT_BIND(time_of_day, Variant::FLOAT)
	WAT_BIND(day_seconds, Variant::FLOAT)
	WAT_BIND(overcast, Variant::FLOAT)
	WAT_BIND(flash, Variant::FLOAT)
	WAT_BIND(fog_extra, Variant::FLOAT)
	WAT_BIND(cloud_cover, Variant::FLOAT)
	WAT_BIND(cloud_dark, Variant::FLOAT)
	WAT_BIND(realism, Variant::FLOAT)
	WAT_BIND(underwater, Variant::BOOL)
	WAT_BIND(sun_direction, Variant::VECTOR3)
	WAT_BIND(moon_direction, Variant::VECTOR3)
	WAT_BIND(moon_lit, Variant::FLOAT)
#undef WAT_BIND
	ClassDB::bind_method(D_METHOD("get_sun"), &WorldAtmosphere::get_sun);
	ClassDB::bind_method(D_METHOD("get_moon"), &WorldAtmosphere::get_moon);
	ClassDB::bind_method(D_METHOD("get_environment"), &WorldAtmosphere::get_environment);
	ClassDB::bind_method(D_METHOD("get_sky_material"), &WorldAtmosphere::get_sky_material);
	ClassDB::bind_method(D_METHOD("get_sky3d_on"), &WorldAtmosphere::get_sky3d_on);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sun", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "DirectionalLight3D"), "", "get_sun");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "moon", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "DirectionalLight3D"), "", "get_moon");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "environment", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Environment"), "", "get_environment");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sky_material", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "ShaderMaterial"), "", "get_sky_material");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sky3d_on", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_sky3d_on");
	ClassDB::bind_method(D_METHOD("sun_height"), &WorldAtmosphere::sun_height);
	ClassDB::bind_method(D_METHOD("use_sky3d", "on"), &WorldAtmosphere::use_sky3d);
	ClassDB::bind_method(D_METHOD("night_amount"), &WorldAtmosphere::night_amount);
}

WorldAtmosphere::WorldAtmosphere() {
	sun = memnew(DirectionalLight3D);
	sun->set("shadow_enabled", true);
	sun->set("directional_shadow_max_distance", 220.0);
	sun->set("directional_shadow_mode", (int)DirectionalLight3D::SHADOW_ORTHOGONAL);
	add_child(sun);
	moon = memnew(DirectionalLight3D);
	moon->set("light_color", Color(0.55f, 0.65f, 1.0f));
	moon->set("sky_mode", (int)DirectionalLight3D::SKY_MODE_LIGHT_ONLY);
	moon->set("shadow_enabled", true);
	moon->set("directional_shadow_max_distance", 120.0);
	add_child(moon);
	sky_material.instantiate();
	sky_material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/world/world_sky.gdshader"));
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(sky_material);
	environment.instantiate();
	environment->set("background_mode", (int)Environment::BG_SKY);
	environment->set_sky(sky);
	environment->set("ambient_light_source", (int)Environment::AMBIENT_SOURCE_COLOR);
	environment->set("tonemap_mode", (int)Environment::TONE_MAPPER_FILMIC);
	environment->set("fog_enabled", true);
	environment->set("fog_density", BASE_FOG);
	environment->set("fog_sky_affect", 0.35);
	environment->set("glow_enabled", true);
	environment->set("glow_intensity", 0.4);
	environment->set("glow_bloom", 0.04);
	environment->set("ssao_enabled", true);
	own_environment = environment;
	world_environment = memnew(WorldEnvironment);
	world_environment->set_environment(environment);
	add_child(world_environment);
}

void WorldAtmosphere::_ready() {
	apply();
}

void WorldAtmosphere::_process(double p_delta) {
	if (day_seconds > 0.0) {
		time_of_day = Math::fposmod(time_of_day + p_delta * 24.0 / day_seconds, 24.0);
	}
	apply();
}

// 1 at noon, 0 at the horizon, negative below it.
double WorldAtmosphere::sun_height() const {
	if (sky3d_on && sky3d != nullptr) {
		Node3D *sky_sun = Object::cast_to<Node3D>((Object *)sky3d->get("sun"));
		if (sky_sun != nullptr) {
			return sky_sun->get_global_basis().get_column(2).y; // the sun's own height, from where Sky3D put it
		}
	}
	if (sun_direction != Vector3()) {
		return sun_direction.y;
	}
	return std::sin((time_of_day - 6.0) / 24.0 * kTau);
}

// Switches between our own sky (colour gradient / single-scattering shader) and the Sky3D add-on. Sky3D takes over the sun and moon lights and the environment.
void WorldAtmosphere::use_sky3d(bool p_on) {
	if (p_on == sky3d_on) {
		return;
	}
	sky3d_on = p_on;
	if (p_on) {
		enter_sky3d();
	} else {
		leave_sky3d();
	}
	apply();
}

void WorldAtmosphere::enter_sky3d() {
	remove_child(world_environment);
	sun->set_visible(false);
	moon->set_visible(false);
	const Ref<Script> script = ResourceLoader::get_singleton()->load("res://addons/sky_3d/src/Sky3D.gd");
	const Variant made = script->call("new");
	sky3d = Object::cast_to<Node>((Object *)made);
	sky3d->set_name("Sky3D");
	add_child(sky3d);
	sky3d->set("game_time_enabled", false); // `time_of_day` drives the clock
	sky3d->set("editor_time_enabled", false);
	sky3d->set("fog_enabled", false); // Godot's own fog is used (underwater, weather, volumetric)
	// equinox on the meridian: sunrise near 6:00 and sunset near 18:00, a 12 hour day like ours
	Object *tod = (Object *)sky3d->get("tod");
	tod->set("month", 3);
	tod->set("day", 21);
	tod->set("latitude", Math::deg_to_rad(30.0));
	tod->set("longitude", 0.0);
	tod->set("utc", 0.0); // the clock is local solar time (Sky3D's default zone is UTC+7)
	Object *sky_sun = (Object *)sky3d->get("sun");
	Object *sky_moon = (Object *)sky3d->get("moon");
	sky_sun->set("directional_shadow_max_distance", 220.0);
	sky_moon->set("directional_shadow_max_distance", 120.0);
	environment = sky3d->get("environment");
	environment->set("fog_enabled", true);
	environment->set("glow_enabled", true);
	environment->set("glow_intensity", 0.4);
	environment->set("glow_bloom", 0.04);
	environment->set("ssao_enabled", true);
	sky3d_time = -1.0;
}

void WorldAtmosphere::leave_sky3d() {
	if (sky3d != nullptr) {
		sky3d->queue_free();
		sky3d = nullptr;
	}
	environment = own_environment;
	add_child(world_environment);
	sun->set_visible(true);
	moon->set_visible(true);
}

void WorldAtmosphere::apply() {
	const double height = sun_height();
	const double angle = (time_of_day - 6.0) / 24.0 * kTau;
	// the sun climbs in the east (+x), crosses the south and sets in the west
	Vector3 direction = Vector3((real_t)std::cos(angle), (real_t)std::sin(angle), 0.35f).normalized();
	if (sun_direction != Vector3()) {
		direction = sun_direction;
	}
	if (!sky3d_on) {
		sun->look_at_from_position(direction * 100.0f, Vector3(), Vector3(0, 0, -1));
	}
	const double day = ss(-0.05, 0.35, height);
	const double dusk = 1.0 - ss(0.0, 0.35, std::abs(height));
	night_amount_value = 1.0 - ss(-0.25, 0.05, height);
	if (!sky3d_on) {
		sun->set("light_energy", Math::lerp(0.0, 0.95, ss(-0.02, 0.2, height)) * (1.0 - overcast * 0.7));
	}
	sun->set("light_color", Color(1.0f, 0.95f, 0.85f).lerp(Color(1.0f, 0.55f, 0.3f), (real_t)(dusk * (1.0 - day * 0.6))));
	const Color top_day(0.25f, 0.47f, 0.86f);
	const Color top_night(0.015f, 0.025f, 0.07f);
	const Color horizon_day(0.66f, 0.78f, 0.92f);
	const Color horizon_dusk(0.95f, 0.52f, 0.32f);
	const Color horizon_night(0.05f, 0.07f, 0.14f);
	Color top = top_night.lerp(top_day, (real_t)day);
	Color horizon = horizon_night.lerp(horizon_day, (real_t)day).lerp(horizon_dusk, (real_t)(dusk * 0.8));
	const Color grey_top = Color(0.38f, 0.4f, 0.45f) * (real_t)day + Color(0.02f, 0.02f, 0.03f);
	const Color grey_horizon = Color(0.55f, 0.57f, 0.6f) * (real_t)day + Color(0.03f, 0.03f, 0.04f);
	top = top.lerp(grey_top, (real_t)(overcast * 0.9));
	horizon = horizon.lerp(grey_horizon, (real_t)(overcast * 0.9));
	top = top.lerp(Color(0.8f, 0.82f, 1.0f), (real_t)(flash * 0.6));
	horizon = horizon.lerp(Color(0.85f, 0.87f, 1.0f), (real_t)(flash * 0.6));
	if (sky3d_on) {
		apply_sky3d();
	} else {
		sky_material->set_shader_parameter("top_color", top);
		sky_material->set_shader_parameter("horizon_color", horizon);
		sky_material->set_shader_parameter("ground_color", horizon.darkened(0.12f));
		sky_material->set_shader_parameter("night", night_amount_value);
		sky_material->set_shader_parameter("overcast", overcast);
		const Vector3 moon_toward = moon_direction != Vector3() ? moon_direction : -direction;
		sky_material->set_shader_parameter("moon_direction", moon_toward);
		sky_material->set_shader_parameter("moon_lit", moon_lit);
		sky_material->set_shader_parameter("sun_toward", direction);
		sky_material->set_shader_parameter("cloud_cover", cloud_cover);
		sky_material->set_shader_parameter("cloud_dark", cloud_dark);
		moon->look_at_from_position(moon_toward * 100.0f, Vector3(), Vector3(0, 0, -1));
		const double risen = moon_direction != Vector3() ? ss(-0.05, 0.15, moon_toward.y) : 1.0;
		moon->set("light_energy", night_amount_value * 0.32 * moon_lit * risen * (1.0 - overcast * 0.6));
	}
	environment->set("fog_light_color", horizon.lerp(Color(0.5f, 0.55f, 0.6f), 0.2f));
	// the realistic sky and the volumetric fog add haze of their own
	const double fog_scale = 1.0 - realism * 0.45;
	environment->set("fog_aerial_perspective", realism * 0.7);
	environment->set("fog_density", underwater ? UNDERWATER_FOG : (BASE_FOG + fog_extra) * fog_scale);
	// Sky3D's sky shader makes the volumetric fog pass fail every frame (uniform_set is null)
	environment->set("volumetric_fog_enabled", realism > 0.5 && !underwater && !sky3d_on);
	environment->set("volumetric_fog_density", 0.0016 + fog_extra * 0.4);
	environment->set("volumetric_fog_albedo", horizon.lerp(Color(1, 1, 1), 0.5f));
	environment->set("volumetric_fog_length", 140.0);
	const bool real = realism > 0.5;
	Object *lamp = sky3d_on && sky3d != nullptr ? (Object *)sky3d->get("sun") : (Object *)sun;
	if (!sky3d_on) {
		environment->set("tonemap_mode", real ? (int)Environment::TONE_MAPPER_ACES : (int)Environment::TONE_MAPPER_FILMIC);
	}
	lamp->set("light_volumetric_fog_energy", real ? 1.0 : 0.0);
	lamp->set("directional_shadow_mode", real ? (int)DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS : (int)DirectionalLight3D::SHADOW_ORTHOGONAL);
	if (underwater) {
		environment->set("fog_light_color", Color(0.05f, 0.3f, 0.4f) * (real_t)Math::lerp(0.25, 1.0, day));
	}
	environment->set("fog_sky_affect", underwater ? 1.0 : 0.35);
	if (sky3d_on) {
		return; // the add-on lights the ambient from its own sky
	}
	environment->set("ambient_light_color", Color(0.2f, 0.28f, 0.5f).lerp(Color(0.62f, 0.7f, 0.82f), (real_t)day));
	environment->set("ambient_light_energy", Math::lerp(0.7, 0.75, day) * (1.0 - overcast * 0.1) + flash * 1.5);
	environment->set("background_energy_multiplier", Math::lerp(0.25, 1.0, day));
}

// Weather and the clock into Sky3D: clouds thicken and darken, the sun dims under cover.
void WorldAtmosphere::apply_sky3d() {
	if (sky3d == nullptr) {
		return;
	}
	if (std::abs(time_of_day - sky3d_time) > 0.0005) {
		sky3d_time = time_of_day;
		sky3d->set("current_time", time_of_day);
	}
	Object *sky = (Object *)sky3d->get("sky");
	sky->set("cumulus_coverage", Math::lerp(0.3, 0.95, cloud_cover));
	sky->set("cirrus_coverage", Math::lerp(0.25, 0.8, std::max(cloud_cover, overcast)));
	sky3d->set("cloud_intensity", Math::lerp(0.6, 0.2, std::max(cloud_dark, overcast * 0.6)));
	sky3d->set("sun_energy", (1.0 - overcast * 0.7) + flash * 2.0);
	// Sky3D nights are very dark; lift the ambient and the moon so the world stays readable
	sky3d->set("ambient_energy", 1.0 + flash * 1.5 + night_amount_value * 2.6);
	sky3d->set("moon_energy", 1.0);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldFauna

void FaunaAnimal::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_is_deer"), &FaunaAnimal::get_is_deer);
	ClassDB::bind_method(D_METHOD("set_is_deer", "value"), &FaunaAnimal::set_is_deer);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_deer"), "set_is_deer", "get_is_deer");
	ClassDB::bind_method(D_METHOD("get_state"), &FaunaAnimal::get_state);
	ClassDB::bind_method(D_METHOD("set_state", "value"), &FaunaAnimal::set_state);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "state"), "set_state", "get_state");
}

void WorldFauna::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldFauna::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldFauna::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
	ClassDB::bind_method(D_METHOD("get_settings"), &WorldFauna::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &WorldFauna::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings", PROPERTY_USAGE_NO_EDITOR, "WorldSettings"), "set_settings", "get_settings");
	ClassDB::bind_method(D_METHOD("get_animals"), &WorldFauna::get_animals);
	ClassDB::bind_method(D_METHOD("update", "target", "daylight", "delta"), &WorldFauna::update);
}

WorldFauna::WorldFauna() {
	rng.instantiate();
}

Array WorldFauna::get_animals() const {
	Array out;
	for (FaunaAnimal *animal : animals) {
		out.push_back(animal);
	}
	return out;
}

void WorldFauna::_ready() {
	rng->set_seed(5150);
	deer_mesh = make_deer();
	leg_mesh = make_leg();
	rabbit_mesh = make_rabbit();
	for (int index = 0; index < DEER + RABBITS; index++) {
		FaunaAnimal *animal = make_animal(index < DEER);
		add_child(animal);
		animal->set_visible(false);
		animals.push_back(animal);
	}
}

void WorldFauna::update(const Vector3 &p_target, double p_daylight, double p_delta) {
	if (noise.is_null()) {
		return;
	}
	for (FaunaAnimal *animal : animals) {
		const Vector3 at = animal->get_global_position();
		const Vector2 away(at.x - p_target.x, at.z - p_target.z);
		if (!animal->is_visible() || away.length() > FAR) {
			place(animal, p_target);
			continue;
		}
		animal->set_visible(p_daylight > 0.25);
		think(animal, away, p_delta);
		move(animal, p_delta);
	}
}

FaunaAnimal *WorldFauna::make_animal(bool p_deer) {
	FaunaAnimal *animal = memnew(FaunaAnimal);
	animal->is_deer = p_deer;
	Node3D *body = memnew(Node3D);
	animal->body = body;
	animal->add_child(body);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_deer ? deer_mesh : rabbit_mesh);
	instance->set_material_override(FloraMeshes::material());
	body->add_child(instance);
	if (p_deer) {
		for (const Vector2 &corner : { Vector2(0.55f, 0.16f), Vector2(0.55f, -0.16f), Vector2(-0.5f, 0.16f), Vector2(-0.5f, -0.16f) }) {
			Node3D *pivot = memnew(Node3D);
			pivot->set_position(Vector3(corner.x, 0.95f, corner.y));
			MeshInstance3D *leg = memnew(MeshInstance3D);
			leg->set_mesh(leg_mesh);
			leg->set_material_override(FloraMeshes::material());
			pivot->add_child(leg);
			body->add_child(pivot);
			animal->legs.push_back(pivot);
		}
	}
	animal->heading = rng->randf() * kTau;
	animal->timer = rng->randf_range(1.0, 5.0);
	return animal;
}

void WorldFauna::place(FaunaAnimal *p_animal, const Vector3 &p_target) {
	for (int attempt = 0; attempt < 12; attempt++) {
		const double angle = rng->randf() * kTau;
		const double distance = rng->randf_range(NEAR, FAR * 0.9);
		const double x = (double)p_target.x + std::cos(angle) * distance;
		const double z = (double)p_target.z + std::sin(angle) * distance;
		const double ground = noise->height(x, z);
		if (ground < noise->water_level(x, z) + 1.0) {
			continue;
		}
		const int biome = noise->biome(x, z, ground, noise->slope(x, z));
		if (biome != TerrainNoise::MEADOW && biome != TerrainNoise::FOREST) {
			continue;
		}
		p_animal->set_global_position(Vector3((real_t)x, (real_t)ground, (real_t)z));
		p_animal->state = "idle";
		p_animal->timer = rng->randf_range(1.0, 6.0);
		p_animal->set_visible(true);
		return;
	}
	p_animal->set_visible(false); // nowhere suitable this time; try again next frame
}

void WorldFauna::think(FaunaAnimal *p_animal, const Vector2 &p_away, double p_delta) {
	const double scared = p_animal->is_deer ? FLEE_DEER : FLEE_RABBIT;
	if (p_away.length() < scared) {
		p_animal->state = "flee";
		p_animal->heading = std::atan2((double)p_away.y, (double)p_away.x);
		p_animal->timer = 1.2;
		return;
	}
	p_animal->timer -= p_delta;
	if (p_animal->timer > 0.0) {
		return;
	}
	if (p_animal->state == StringName("idle")) {
		p_animal->state = "walk";
		p_animal->heading += rng->randf_range(-1.5, 1.5);
		p_animal->timer = rng->randf_range(2.0, 6.0);
	} else {
		p_animal->state = "idle";
		p_animal->timer = rng->randf_range(2.0, 7.0);
	}
}

void WorldFauna::move(FaunaAnimal *p_animal, double p_delta) {
	double speed = 0.0;
	if (p_animal->state == StringName("walk")) {
		speed = p_animal->is_deer ? 1.3 : 0.7;
	} else if (p_animal->state == StringName("flee")) {
		speed = p_animal->is_deer ? 7.0 : 5.0;
	}
	const Vector2 step = Vector2::from_angle((real_t)p_animal->heading) * (real_t)(speed * p_delta);
	const Vector3 here = p_animal->get_global_position();
	Vector3 next((real_t)((double)here.x + step.x), 0.0f, (real_t)((double)here.z + step.y));
	next.y = (real_t)noise->height(next.x, next.z);
	// water ahead or a cliff: turn instead of going on
	const bool jump = std::abs((double)next.y - (double)here.y) > 0.9 * std::max(speed * p_delta, 0.01) + 0.15;
	if (next.y < noise->water_level(next.x, next.z) + 0.4 || jump) {
		p_animal->heading += kPi * 0.6;
		next = here;
	}
	p_animal->set_global_position(next);
	p_animal->set_rotation(Vector3(p_animal->get_rotation().x, (real_t)(-p_animal->heading + kPi * 0.5), p_animal->get_rotation().z));
	p_animal->phase += speed * p_delta * (p_animal->is_deer ? 3.2 : 4.0);
	if (p_animal->is_deer) {
		const double swing = std::min(speed, 4.0) * 0.14;
		for (size_t index = 0; index < p_animal->legs.size(); index++) {
			const Vector3 rotation = p_animal->legs[index]->get_rotation();
			p_animal->legs[index]->set_rotation(Vector3((real_t)(std::sin(p_animal->phase + (index % 3 != 0 ? kPi : 0.0)) * swing), rotation.y, rotation.z));
		}
		const Vector3 at = p_animal->body->get_position();
		p_animal->body->set_position(Vector3(at.x, (real_t)(std::abs(std::sin(p_animal->phase)) * 0.04 * std::min(speed, 3.0)), at.z));
	} else { // rabbits hop
		const double hop = speed > 0.1 ? std::max(std::sin(p_animal->phase), 0.0) : 0.0;
		const Vector3 at = p_animal->body->get_position();
		p_animal->body->set_position(Vector3(at.x, (real_t)(hop * 0.28), at.z));
		const Vector3 rotation = p_animal->body->get_rotation();
		p_animal->body->set_rotation(Vector3((real_t)(-hop * 0.3), rotation.y, rotation.z));
	}
}

Ref<ArrayMesh> WorldFauna::make_deer() {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const Ref<RandomNumberGenerator> local = make_rng(7);
	const Color fur(0.55f, 0.38f, 0.22f, 0.0f);
	const Color belly(0.82f, 0.72f, 0.55f, 0.0f);
	builder->add_blob(Vector3(0.0f, 1.1f, 0.0f), Vector3(0.75f, 0.38f, 0.3f), fur.darkened(0.15f), fur, local, 0.06);
	builder->add_blob(Vector3(0.0f, 0.95f, 0.0f), Vector3(0.6f, 0.2f, 0.26f), belly, belly, local, 0.04);
	// neck and head lean forward (+X), antlers on top
	builder->set_xf(Transform3D(Basis(Vector3(0, 0, 1), -0.9f), Vector3(0.6f, 1.2f, 0.0f)));
	builder->add_frustum(Vector3(), 0.6, 0.17, 0.11, 5, fur.darkened(0.1f), fur);
	builder->set_xf(Transform3D());
	builder->add_blob(Vector3(1.08f, 1.68f, 0.0f), Vector3(0.22f, 0.14f, 0.12f), fur, fur.lightened(0.1f), local, 0.05);
	builder->add_blob(Vector3(-0.72f, 1.18f, 0.0f), Vector3(0.1f, 0.1f, 0.1f), belly, belly, local, 0.05);
	for (const float side : { -1.0f, 1.0f }) {
		builder->set_xf(Transform3D(Basis(Vector3(1, 0, 0), side * 0.45f) * Basis(Vector3(0, 0, 1), 0.2f), Vector3(1.0f, 1.78f, side * 0.07f)));
		builder->add_frustum(Vector3(), 0.5, 0.025, 0.01, 4, Color(0.8f, 0.75f, 0.6f, 0.0f), Color(0.9f, 0.85f, 0.7f, 0.0f));
	}
	builder->set_xf(Transform3D());
	return builder->commit();
}

Ref<ArrayMesh> WorldFauna::make_leg() {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const Color fur(0.45f, 0.31f, 0.18f, 0.0f);
	builder->add_frustum(Vector3(0.0f, -0.95f, 0.0f), 0.95, 0.04, 0.07, 5, Color(0.2f, 0.15f, 0.1f, 0.0f), fur);
	return builder->commit();
}

Ref<ArrayMesh> WorldFauna::make_rabbit() {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const Ref<RandomNumberGenerator> local = make_rng(11);
	const Color fur(0.62f, 0.55f, 0.45f, 0.0f);
	builder->add_blob(Vector3(0.0f, 0.17f, 0.0f), Vector3(0.2f, 0.15f, 0.13f), fur.darkened(0.1f), fur, local, 0.05);
	builder->add_blob(Vector3(0.2f, 0.26f, 0.0f), Vector3(0.1f, 0.09f, 0.08f), fur, fur.lightened(0.1f), local, 0.05);
	for (const float side : { -1.0f, 1.0f }) {
		builder->set_xf(Transform3D(Basis(Vector3(1, 0, 0), side * 0.15f) * Basis(Vector3(0, 0, 1), -0.2f), Vector3(0.18f, 0.31f, side * 0.035f)));
		builder->add_frustum(Vector3(), 0.2, 0.025, 0.012, 4, fur, fur.lightened(0.2f));
	}
	builder->set_xf(Transform3D());
	builder->add_blob(Vector3(-0.22f, 0.2f, 0.0f), Vector3(0.05f, 0.05f, 0.05f), Color(1, 1, 1), Color(1, 1, 1), local, 0.0);
	return builder->commit();
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldLife

void WorldLife::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldLife::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldLife::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
	ClassDB::bind_method(D_METHOD("get_daylight"), &WorldLife::get_daylight);
	ClassDB::bind_method(D_METHOD("get_wetness"), &WorldLife::get_wetness);
	ClassDB::bind_method(D_METHOD("update", "target", "day", "rain", "delta"), &WorldLife::update);
}

WorldLife::WorldLife() {
	birds.instantiate();
	butterflies.instantiate();
	fireflies = memnew(GPUParticles3D);
	rng.instantiate();
}

void WorldLife::_ready() {
	rng->set_seed(99);
	make_birds();
	make_butterflies();
	make_fireflies();
}

void WorldLife::update(const Vector3 &p_target, double p_day, double p_rain, double p_delta) {
	time += p_delta;
	daylight = p_day;
	wetness = p_rain;
	const bool show = p_day > 0.25 && p_rain < 0.5;
	birds->set_visible_instance_count(show ? BIRD_COUNT : 0);
	butterflies->set_visible_instance_count(show && p_rain < 0.1 ? BUTTERFLY_COUNT : 0);
	fireflies->set_emitting(p_day < 0.2 && p_rain < 0.3);
	fireflies->set_global_position(p_target + Vector3(0.0f, 2.0f, 0.0f));
	if (show) {
		move_birds(p_target);
		move_butterflies(p_target, p_delta);
	}
}

void WorldLife::make_birds() {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const Color dark(0.12f, 0.12f, 0.14f);
	// a body and two wings, as a few flat triangles
	builder->add_tri(Vector3(0.0f, 0.0f, 0.5f), Vector3(-0.12f, 0.0f, -0.3f), Vector3(0.12f, 0.0f, -0.3f), dark);
	builder->add_tri(Vector3(-0.1f, 0.0f, 0.1f), Vector3(-1.1f, 0.0f, -0.25f), Vector3(-0.1f, 0.0f, -0.3f), dark);
	builder->add_tri(Vector3(0.1f, 0.0f, 0.1f), Vector3(0.1f, 0.0f, -0.3f), Vector3(1.1f, 0.0f, -0.25f), dark);
	birds->set_transform_format(MultiMesh::TRANSFORM_3D);
	birds->set_mesh(builder->commit());
	birds->set_instance_count(BIRD_COUNT);
	for (int index = 0; index < BIRD_COUNT; index++) {
		const double fx = rng->randf_range(-250.0, 250.0);
		const double fz = rng->randf_range(-250.0, 250.0);
		const double radius = rng->randf_range(30.0, 90.0);
		const double phase = rng->randf() * kTau;
		bird_seed.push_back(Vector4((real_t)fx, (real_t)fz, (real_t)radius, (real_t)phase));
	}
	add_child(instance(birds, 6.0, 0.6));
}

void WorldLife::make_butterflies() {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const Color hues[4] = { Color(0.98f, 0.8f, 0.2f), Color(0.95f, 0.5f, 0.15f), Color(0.9f, 0.95f, 1.0f), Color(0.55f, 0.65f, 1.0f) };
	const Color color = hues[rng->randi() % 4];
	builder->add_tri(Vector3(), Vector3(-0.1f, 0.0f, 0.06f), Vector3(-0.02f, 0.0f, -0.08f), color);
	builder->add_tri(Vector3(), Vector3(0.02f, 0.0f, -0.08f), Vector3(0.1f, 0.0f, 0.06f), color);
	butterflies->set_transform_format(MultiMesh::TRANSFORM_3D);
	butterflies->set_use_colors(true);
	butterflies->set_mesh(builder->commit());
	butterflies->set_instance_count(BUTTERFLY_COUNT);
	for (int index = 0; index < BUTTERFLY_COUNT; index++) {
		const double x = rng->randf_range(-22.0, 22.0);
		const double y = rng->randf_range(0.6, 2.2);
		const double z = rng->randf_range(-22.0, 22.0);
		butterfly_state.push_back(Vector3((real_t)x, (real_t)y, (real_t)z));
		butterfly_heading.push_back(rng->randf() * kTau);
		butterflies->set_instance_color(index, hues[index % 4]);
	}
	add_child(instance(butterflies, 16.0, 0.9));
}

MultiMeshInstance3D *WorldLife::instance(const Ref<MultiMesh> &p_multi, double p_speed, double p_size) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/world/flutter.gdshader"));
	material->set_shader_parameter("flap_speed", p_speed);
	material->set_shader_parameter("flap_size", p_size);
	MultiMeshInstance3D *node = memnew(MultiMeshInstance3D);
	node->set_multimesh(p_multi);
	node->set_material_override(material);
	node->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	node->set_extra_cull_margin(400.0);
	return node;
}

void WorldLife::make_fireflies() {
	fireflies->set_amount(90);
	fireflies->set_lifetime(7.0);
	fireflies->set_visibility_aabb(AABB(Vector3(-30, -10, -30), Vector3(60, 20, 60)));
	fireflies->set_use_local_coordinates(false);
	Ref<ParticleProcessMaterial> process;
	process.instantiate();
	process->set("emission_shape", (int)ParticleProcessMaterial::EMISSION_SHAPE_BOX);
	process->set("emission_box_extents", Vector3(26.0f, 3.0f, 26.0f));
	process->set("gravity", Vector3());
	process->set("initial_velocity_min", 0.1);
	process->set("initial_velocity_max", 0.5);
	process->set("direction", Vector3(0, 1, 0));
	process->set("spread", 180.0);
	process->set("turbulence_enabled", true);
	process->set("turbulence_noise_strength", 0.6);
	process->set("turbulence_noise_scale", 2.0);
	process->set("scale_min", 0.6);
	process->set("scale_max", 1.2);
	fireflies->set_process_material(process);
	Ref<SphereMesh> mesh;
	mesh.instantiate();
	mesh->set_radius(0.05);
	mesh->set_height(0.1);
	mesh->set_radial_segments(6);
	mesh->set_rings(3);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(0.85f, 1.0f, 0.4f));
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(Color(0.8f, 1.0f, 0.3f));
	material->set_emission_energy_multiplier(3.0);
	mesh->set_material(material);
	fireflies->set_draw_pass_mesh(0, mesh);
	fireflies->set_emitting(false);
	add_child(fireflies);
}

void WorldLife::move_birds(const Vector3 &p_target) {
	for (int index = 0; index < BIRD_COUNT; index++) {
		const Vector4 seed = bird_seed[index];
		const Vector3 flock(seed.x, 0.0f, seed.y);
		const double angle = time * (0.12 + 0.04 * (double)(index % 3)) + seed.w;
		Vector3 at = p_target + flock * 0.4f + Vector3((real_t)std::cos(angle), 0.0f, (real_t)std::sin(angle)) * seed.z;
		at.y = (real_t)((double)p_target.y + 40.0 + (double)(index % 5) * 9.0 + std::sin(angle * 2.0) * 4.0);
		const Vector3 heading((real_t)-std::sin(angle), 0.0f, (real_t)std::cos(angle));
		const Basis basis = Basis::looking_at(heading, Vector3(0, 1, 0)).rotated(heading, (real_t)(std::sin(angle * 3.0) * 0.25));
		birds->set_instance_transform(index, Transform3D(basis, at));
	}
}

void WorldLife::move_butterflies(const Vector3 &p_target, double p_delta) {
	for (int index = 0; index < BUTTERFLY_COUNT; index++) {
		const double heading = butterfly_heading[index] + std::sin(time * 1.3 + (double)index) * 2.0 * p_delta;
		butterfly_heading[index] = heading;
		Vector3 offset = butterfly_state[index];
		offset += Vector3((real_t)std::cos(heading), (real_t)(std::sin(time * 2.0 + (double)index) * 0.3), (real_t)std::sin(heading)) * (real_t)(1.1 * p_delta);
		offset.x = CLAMP(offset.x, -24.0f, 24.0f);
		offset.z = CLAMP(offset.z, -24.0f, 24.0f);
		butterfly_state[index] = offset;
		Vector3 at = p_target + Vector3(offset.x, 0.0f, offset.z);
		const double ground = noise.is_valid() ? noise->height(at.x, at.z) : (double)p_target.y;
		at.y = (real_t)(std::max(ground, 0.0) + CLAMP((double)offset.y, 0.5, 2.5));
		butterflies->set_instance_transform(index, Transform3D(Basis(Vector3(0, 1, 0), (real_t)-heading), at));
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldFootprints

void WorldFootprints::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldFootprints::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldFootprints::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
	ClassDB::bind_method(D_METHOD("get_settings"), &WorldFootprints::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &WorldFootprints::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings", PROPERTY_USAGE_NO_EDITOR, "WorldSettings"), "set_settings", "get_settings");
	ClassDB::bind_method(D_METHOD("get_decals"), &WorldFootprints::get_decals);
	ClassDB::bind_method(D_METHOD("get_next"), &WorldFootprints::get_next);
	ClassDB::bind_method(D_METHOD("update", "player", "snow", "wetness", "delta"), &WorldFootprints::update);
}

Array WorldFootprints::get_decals() const {
	Array out;
	for (Decal *decal : decals) {
		out.push_back(decal);
	}
	return out;
}

void WorldFootprints::_ready() {
	texture = make_texture();
	for (int index = 0; index < POOL; index++) {
		Decal *decal = memnew(Decal);
		decal->set_texture(Decal::TEXTURE_ALBEDO, texture);
		decal->set_size(Vector3(0.34f, 1.2f, 0.7f));
		decal->set_upper_fade(0.4);
		decal->set_lower_fade(0.4);
		decal->set_cull_mask(1); // the ground, not the plants
		decal->set_visible(false);
		add_child(decal);
		decals.push_back(decal);
		ages.push_back(LIFE);
		tints.push_back(Color(1, 1, 1));
	}
}

// Called every frame with the player: leaves a print each stride when the ground is soft.
void WorldFootprints::update(CharacterBody3D *p_player, double p_snow, double p_wetness, double p_delta) {
	for (int index = 0; index < POOL; index++) {
		ages[index] += p_delta;
		if (decals[index]->is_visible()) {
			const double fade = CLAMP((LIFE - ages[index]) / 12.0, 0.0, 1.0);
			const Color tint = tints[index];
			decals[index]->set_modulate(Color(tint.r, tint.g, tint.b, (real_t)((double)tint.a * fade)));
			if (ages[index] >= LIFE) {
				decals[index]->set_visible(false);
			}
		}
	}
	if (noise.is_null() || !p_player->is_on_floor()) {
		last = p_player->get_global_position();
		return;
	}
	const Vector3 here = p_player->get_global_position();
	distance += Vector2(here.x - last.x, here.z - last.z).length();
	last = here;
	const Vector3 velocity = p_player->get_velocity();
	const bool running = Vector2(velocity.x, velocity.z).length() > 3.0;
	if (distance < (running ? RUN_STRIDE : WALK_STRIDE)) {
		return;
	}
	distance = 0.0;
	const StringName kind = soft_ground(here, p_snow, p_wetness);
	if (kind == StringName("")) {
		return;
	}
	place(p_player, kind);
}

// "snow", "mud" or "" for what is under the feet.
StringName WorldFootprints::soft_ground(const Vector3 &p_at, double p_snow, double p_wetness) {
	if (p_snow > 0.35) {
		return "snow";
	}
	const double ground = noise->height(p_at.x, p_at.z);
	const int biome = noise->biome(p_at.x, p_at.z, ground, noise->slope(p_at.x, p_at.z));
	if (biome == TerrainNoise::MARSH || biome == TerrainNoise::BEACH) {
		return "mud";
	}
	if (p_wetness > 0.5 && biome != TerrainNoise::ROCKY) {
		return "mud";
	}
	return "";
}

void WorldFootprints::place(CharacterBody3D *p_player, const StringName &p_kind) {
	const int slot = next_slot;
	Decal *decal = decals[slot];
	next_slot = (next_slot + 1) % POOL;
	const double yaw = p_player->get_global_rotation().y;
	const Vector3 side = Basis(Vector3(0, 1, 0), (real_t)yaw).xform(Vector3(left ? 0.11f : -0.11f, 0.0f, 0.0f));
	left = !left;
	decal->set_global_position(p_player->get_global_position() + side + Vector3(0.0f, 0.5f, 0.0f));
	decal->set_global_rotation(Vector3(0.0f, (real_t)yaw, 0.0f));
	decal->set_albedo_mix(1.0);
	tints[slot] = p_kind == StringName("snow") ? Color(0.36f, 0.4f, 0.5f, 0.85f) : Color(0.08f, 0.05f, 0.03f, 0.9f);
	decal->set_modulate(tints[slot]);
	decal->set_visible(true);
	ages[slot] = 0.0;
}

// A drawn shoe print: a sole and a heel with a gap between, white on transparent.
Ref<ImageTexture> WorldFootprints::make_texture() {
	const Ref<Image> image = Image::create(32, 64, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < 64; y++) {
		for (int x = 0; x < 32; x++) {
			const double u = ((double)x - 15.5) / 15.5;
			const double v = ((double)y - 31.5) / 31.5;
			const bool sole = (u * u) / (0.85 * 0.85) + std::pow(v + 0.38, 2.0) / (0.55 * 0.55) < 1.0;
			const bool heel = (u * u) / (0.7 * 0.7) + std::pow(v - 0.62, 2.0) / (0.25 * 0.25) < 1.0;
			image->set_pixel(x, y, Color(1.0f, 1.0f, 1.0f, sole || heel ? 1.0f : 0.0f));
		}
	}
	return ImageTexture::create_from_image(image);
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// ProceduralWorld

void ProceduralWorld::_bind_methods() {
#define PW_BIND(NAME, VT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &ProceduralWorld::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &ProceduralWorld::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VT, #NAME), "set_" #NAME, "get_" #NAME);
	ClassDB::bind_method(D_METHOD("get_settings"), &ProceduralWorld::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &ProceduralWorld::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings"), "set_settings", "get_settings");
	PW_BIND(time_of_day, Variant::FLOAT)
	PW_BIND(day_seconds, Variant::FLOAT)
	ClassDB::bind_method(D_METHOD("get_autumn"), &ProceduralWorld::get_autumn);
	ClassDB::bind_method(D_METHOD("set_autumn", "value"), &ProceduralWorld::set_autumn);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "autumn", PROPERTY_HINT_RANGE, "0,1"), "set_autumn", "get_autumn");
	ClassDB::bind_method(D_METHOD("get_realism"), &ProceduralWorld::get_realism);
	ClassDB::bind_method(D_METHOD("set_realism", "value"), &ProceduralWorld::set_realism);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "realism", PROPERTY_HINT_RANGE, "0,1"), "set_realism", "get_realism");
#undef PW_BIND
#define PW_OBJ(NAME, CLS) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &ProceduralWorld::get_##NAME); \
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, CLS), "", "get_" #NAME);
	PW_OBJ(generator, "WorldGenerator")
	PW_OBJ(water, "WorldWater")
	PW_OBJ(atmosphere, "WorldAtmosphere")
	PW_OBJ(weather, "WorldWeather")
	PW_OBJ(life, "WorldLife")
	PW_OBJ(ambience, "WorldAmbience")
	PW_OBJ(swim, "WorldSwim")
	PW_OBJ(fauna, "WorldFauna")
	PW_OBJ(splash, "WaterSplash")
	PW_OBJ(footprints, "WorldFootprints")
#undef PW_OBJ
	ClassDB::bind_method(D_METHOD("set_target", "target"), &ProceduralWorld::set_target);
	ClassDB::bind_method(D_METHOD("build_around", "center"), &ProceduralWorld::build_around);
	ClassDB::bind_method(D_METHOD("ground_height", "x", "z"), &ProceduralWorld::ground_height);
	ClassDB::bind_method(D_METHOD("rebuild"), &ProceduralWorld::rebuild);
}

void ProceduralWorld::_ready() {
	if (settings.is_null()) {
		settings.instantiate();
	}
	detail_on = realism > 0.5; // a world that starts realistic builds its plants finely at once
	FloraMeshes::set_detailed(detail_on);
	atmosphere = memnew(WorldAtmosphere);
	atmosphere->set_time_of_day(time_of_day);
	atmosphere->set_day_seconds(day_seconds);
	add_child(atmosphere);
	generator = memnew(WorldGenerator);
	generator->set_settings(settings);
	add_child(generator);
	weather = memnew(WorldWeather);
	weather->set_atmosphere(atmosphere);
	weather->set_noise(generator->get_noise().is_valid() ? generator->get_noise() : TerrainNoise::create(settings));
	add_child(weather);
	life = memnew(WorldLife);
	life->set_noise(generator->get_noise());
	add_child(life);
	ambience = memnew(WorldAmbience);
	add_child(ambience);
	fauna = memnew(WorldFauna);
	fauna->set_noise(generator->get_noise());
	fauna->set_settings(settings);
	add_child(fauna);
	splash = memnew(WaterSplash);
	add_child(splash);
	footprints = memnew(WorldFootprints);
	footprints->set_noise(generator->get_noise());
	footprints->set_settings(settings);
	add_child(footprints);
	swim = memnew(WorldSwim);
	swim->set_splash(splash);
	swim->set_ambience(ambience);
	swim->set_level(settings->get_sea_level());
	swim->set_noise(generator->get_noise());
	add_child(swim);
	water = memnew(WorldWater);
	water->set_level(settings->get_sea_level());
	water->set_noise(generator->get_noise());
	add_child(water);
}

Vector3 ProceduralWorld::target_at() const {
	Node3D *node = target();
	return node != nullptr ? node->get_global_position() : Vector3();
}

void ProceduralWorld::_process(double p_delta) {
	WorldWind::set_autumn(autumn);
	WorldWind::set_realism(realism);
	atmosphere->set_realism(realism);
	update_detail();
	Node3D *clouds = Object::cast_to<Node3D>(weather->get_clouds());
	if (clouds != nullptr) {
		clouds->set_visible(realism < 0.5); // the realistic sky paints its own clouds
	}
	const Vector3 at = target_at();
	water->follow(at);
	atmosphere->set_global_position(at);
	weather->update(at, p_delta);
	atmosphere->set_underwater(swim->get_underwater());
	ambience->set_wind(weather->wind_strength());
	RainEffect *rain = Object::cast_to<RainEffect>(weather->get_rain());
	ambience->set_rain(rain != nullptr && rain->get_snowing() ? 0.0 : weather->rain_amount());
	ambience->set_daylight(1.0 - atmosphere->night_amount());
	ambience->set_underwater(swim->get_underwater());
	ambience->set_shore(shore_amount());
	if (weather->pop_thunder()) {
		ambience->thunder(UtilityFunctions::randf_range(0.3, 1.6));
	}
	Player *player = Object::cast_to<Player>(target());
	if (player != nullptr) {
		footprints->update(player, weather->get_snow(), weather->get_wetness(), p_delta);
	}
	fauna->update(at, 1.0 - atmosphere->night_amount(), p_delta);
	const TypedArray<Node> fires = get_tree()->get_nodes_in_group("campfire");
	for (int index = 0; index < fires.size(); index++) {
		Campfire *fire = Object::cast_to<Campfire>((Object *)fires[index]);
		if (fire != nullptr) {
			fire->set_daylight(1.0 - atmosphere->night_amount());
			fire->set_rain(weather->rain_amount());
		}
	}
	life->update(at, 1.0 - atmosphere->night_amount(), weather->rain_amount(), p_delta);
}

void ProceduralWorld::set_target(Node3D *p_target) {
	target_id = p_target != nullptr ? p_target->get_instance_id() : ObjectID();
	swim->set_target(Object::cast_to<Player>(p_target));
	generator->set_target(p_target);
}

// Builds the land around `center` now (labs and tests).
void ProceduralWorld::build_around(const Vector3 &p_center) {
	generator->build_around(p_center);
}

double ProceduralWorld::ground_height(double p_x, double p_z) {
	return generator->ground_height(p_x, p_z);
}

// Throws the land away and builds it again (after the settings, e.g. the seed, changed).
void ProceduralWorld::rebuild() {
	generator->clear();
	const Ref<TerrainNoise> fresh = TerrainNoise::create(settings);
	generator->set_noise(fresh);
	weather->set_noise(fresh);
	swim->set_noise(fresh);
	water->set_noise(fresh);
	life->set_noise(fresh);
	fauna->set_noise(fresh);
	footprints->set_noise(fresh);
}

// 0 far from any water .. 1 at the water's edge (samples the ground around the target).
double ProceduralWorld::shore_amount() const {
	if (target() == nullptr) {
		return 0.0;
	}
	const Vector3 here = target_at();
	double lowest = INFINITY;
	for (const Vector2 &offset : { Vector2(0, 0), Vector2(24, 0), Vector2(-24, 0), Vector2(0, 24), Vector2(0, -24) }) {
		lowest = std::min(lowest, generator->ground_height((double)here.x + offset.x, (double)here.z + offset.y));
	}
	return CLAMP(1.0 - std::max(lowest - settings->get_sea_level(), 0.0) / 10.0, 0.0, 1.0);
}

// Trees of a tile further from the target than `tree_lod_distance` use the lighter mesh, nearer ones the full one. This swaps the batches of tiles the player has
// since come closer to or moved away from (a few a frame, twice a second, from meshes that are cached once made).
void ProceduralWorld::update_tree_lod() {
	if (target() == nullptr) {
		return;
	}
	const Vector3 at = target_at();
	const Vector2 here(at.x, at.z);
	WorldScatter::set_focus(here);
	lod_time -= get_process_delta_time();
	if (lod_time > 0.0 && lod_queue.is_empty()) {
		return;
	}
	if (lod_queue.is_empty()) {
		lod_time = 0.5;
		const TypedArray<Node> flora = get_tree()->get_nodes_in_group("world_flora");
		for (int index = 0; index < flora.size(); index++) {
			Node *node = Object::cast_to<Node>((Object *)flora[index]);
			const int current = node->get_meta("lod", 0);
			if ((bool)node->get_meta("tree", false) && wanted_lod(Object::cast_to<Node3D>(node), here) != current) {
				lod_queue.push_back((int64_t)node->get_instance_id());
			}
		}
	}
	const Ref<SpeciesRegistry> registry = SpeciesRegistry::for_settings(settings.ptr());
	int budget = 6;
	while (budget > 0 && !lod_queue.is_empty()) {
		const uint64_t entry = (int64_t)lod_queue.pop_back();
		MultiMeshInstance3D *node = Object::cast_to<MultiMeshInstance3D>(ObjectDB::get_instance(entry));
		if (node == nullptr) {
			continue;
		}
		const int lod = wanted_lod(node, here);
		node->get_multimesh()->set_mesh(registry->mesh(node->get_meta("species"), node->get_meta("variant"), detail_on, lod));
		node->set_meta("lod", lod);
		budget--;
	}
}

int ProceduralWorld::wanted_lod(Node3D *p_batch, const Vector2 &p_here) const {
	Node3D *parent = Object::cast_to<Node3D>(p_batch->get_parent());
	if (parent == nullptr) {
		return 0;
	}
	const double size = settings->get_chunk_size();
	const Vector3 position = parent->get_position();
	const Vector2 middle((real_t)((double)position.x + size * 0.5), (real_t)((double)position.z + size * 0.5));
	return middle.distance_to(p_here) > settings->get_tree_lod_distance() ? 1 : 0;
}

// Past half way to the realistic look the plants switch to their finer meshes (many per frame, so there is no hitch), and back again.
void ProceduralWorld::update_detail() {
	update_tree_lod();
	const bool wanted = realism > 0.5;
	if (wanted != detail_on) {
		detail_on = wanted;
		FloraMeshes::set_detailed(wanted);
		remesh.clear();
		const TypedArray<Node> flora = get_tree()->get_nodes_in_group("world_flora");
		for (int index = 0; index < flora.size(); index++) {
			remesh.push_back((int64_t)Object::cast_to<Node>((Object *)flora[index])->get_instance_id());
		}
	}
	int budget = 80;
	while (budget > 0 && !remesh.is_empty()) {
		const uint64_t entry = (int64_t)remesh.pop_back();
		MultiMeshInstance3D *node = Object::cast_to<MultiMeshInstance3D>(ObjectDB::get_instance(entry));
		if (node != nullptr) {
			const int variant = node->get_meta("variant");
			const int species_id = node->get_meta("species", 0);
			const Ref<MultiMesh> multi = node->get_multimesh();
			if (species_id > 0) {
				multi->set_mesh(SpeciesRegistry::for_settings(settings.ptr())->mesh(species_id, variant, detail_on, node->get_meta("lod", 0)));
			} else {
				multi->set_mesh(FloraMeshes::mesh(node->get_meta("kind"), variant, detail_on));
			}
		}
		budget--;
	}
}

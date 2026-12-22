#include "flat_world_life_native_internal.h"

namespace {

uint64_t seed_of(int64_t p_a, int64_t p_b, int64_t p_c) {
	return (uint64_t)(int64_t)UtilityFunctions::hash(Vector3i((int32_t)p_a, (int32_t)p_b, (int32_t)p_c));
}
const Color WOOD(0.45f, 0.31f, 0.19f);
const Color WOOD_DARK(0.3f, 0.2f, 0.13f);
const Color ROOF(0.55f, 0.22f, 0.16f);
const Color STONE(0.52f, 0.5f, 0.47f);
const Color STONE_DARK(0.38f, 0.37f, 0.36f);
std::atomic<float> focus_x{ 0.0f };
std::atomic<float> focus_z{ 0.0f };

const double SPACING[5] = { 6.5, 5.0, 1.7, 3.2, 2.6 };
const double MAX_CHANCE[5] = { 0.85, 0.4, 0.95, 0.7, 0.5 };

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

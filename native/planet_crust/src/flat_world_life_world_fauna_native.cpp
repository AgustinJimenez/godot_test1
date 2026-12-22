#include "flat_world_life_native_internal.h"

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

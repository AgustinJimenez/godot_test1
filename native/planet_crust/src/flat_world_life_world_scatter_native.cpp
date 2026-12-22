#include "flat_world_life_native_internal.h"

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

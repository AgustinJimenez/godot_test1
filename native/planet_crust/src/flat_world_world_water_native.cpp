#include "flat_world_native_internal.h"

namespace {
std::mutex water_materials_lock;
Ref<ShaderMaterial> lake_material;
Ref<ShaderMaterial> river_material;

Ref<Shader> load_shader(const char *p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}
std::mutex ground_lock;
Ref<ShaderMaterial> ground_mat;

} // namespace

WorldWater::WorldWater() {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(load_shader("res://shaders/world/water_lowpoly.gdshader"));
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2((real_t)SIZE, (real_t)SIZE));
	plane->set_subdivide_width((int)(SIZE / FACET));
	plane->set_subdivide_depth((int)(SIZE / FACET));
	set_mesh(plane);
	set_material_override(material);
	set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	set_extra_cull_margin(4.0);
	far_mesh = memnew(MeshInstance3D);
	far_mesh->set_mesh(ring(FAR_SIZE, FAR_FACET, FAR_HOLE));
	far_mesh->set_material_override(material);
	far_mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	far_mesh->set_extra_cull_margin(4.0);
	far_mesh->set_as_top_level(true);
	add_child(far_mesh);
	calm.instantiate();
	calm->setup(material);
}

void WorldWater::set_noise(const Ref<TerrainNoise> &p_value) {
	noise = p_value;
	if (calm.is_valid()) {
		calm->set_terrain(p_value);
		calm->set_sea_level(level);
		calm->invalidate();
	}
}

void WorldWater::follow(const Vector3 &p_target) {
	calm->set_sea_level(level);
	set_position(Vector3((real_t)Math::snapped(p_target.x, FACET), (real_t)level, (real_t)Math::snapped(p_target.z, FACET)));
	far_mesh->set_global_position(Vector3((real_t)Math::snapped(p_target.x, FAR_FACET), (real_t)(level - FAR_SINK), (real_t)Math::snapped(p_target.z, FAR_FACET)));
	calm->update(Vector2(p_target.x, p_target.z));
}

// A flat square of facets like the plane, minus the cells of a square hole in the middle. Its centre is a vertex, so the hole follows the facet grid exactly.
Ref<ArrayMesh> WorldWater::ring(double p_size, double p_facet, double p_hole) {
	const int cells = (int)(p_size / p_facet);
	PackedVector3Array vertices;
	PackedVector3Array normals;
	for (int row = 0; row < cells + 1; row++) {
		for (int column = 0; column < cells + 1; column++) {
			vertices.push_back(Vector3((real_t)(-p_size * 0.5 + (double)column * p_facet), 0.0f, (real_t)(-p_size * 0.5 + (double)row * p_facet)));
			normals.push_back(Vector3(0, 1, 0));
		}
	}
	PackedInt32Array indices;
	for (int row = 0; row < cells; row++) {
		for (int column = 0; column < cells; column++) {
			const double middle_x = -p_size * 0.5 + ((double)column + 0.5) * p_facet;
			const double middle_z = -p_size * 0.5 + ((double)row + 0.5) * p_facet;
			if (std::abs(middle_x) < p_hole && std::abs(middle_z) < p_hole) {
				continue;
			}
			const int a = row * (cells + 1) + column;
			const int b = a + 1;
			const int c = a + cells + 1;
			const int d = c + 1;
			for (const int index : { a, b, c, b, d, c }) { // counter clockwise seen from above
				indices.push_back(index);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

// A flat round lake surface at the node's own height (rings of facets, so the water shader can roll waves across it). Small lakes roll less than big ones.
MeshInstance3D *WorldWater::lake_surface(double p_radius) {
	{
		std::lock_guard<std::mutex> guard(water_materials_lock);
		if (lake_material.is_null()) {
			lake_material.instantiate();
			lake_material->set_shader(load_shader("res://shaders/world/water_lowpoly.gdshader"));
		}
	}
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const int rings = 7;
	const int segments = 28;
	const Color white((real_t)Math::lerp(POND_ROLL, BIG_LAKE_ROLL, CLAMP((p_radius - SMALL_LAKE) / (BIG_LAKE - SMALL_LAKE), 0.0, 1.0)), 1.0f, 1.0f, 1.0f);
	for (int ring_index = 0; ring_index < rings; ring_index++) {
		const double inner = p_radius * (double)ring_index / (double)rings;
		const double outer = p_radius * (double)(ring_index + 1) / (double)rings;
		for (int index = 0; index < segments; index++) {
			const double a0 = kTau * (double)index / (double)segments;
			const double a1 = kTau * (double)(index + 1) / (double)segments;
			const Vector3 p00((real_t)(std::cos(a0) * inner), 0.0f, (real_t)(std::sin(a0) * inner));
			const Vector3 p01((real_t)(std::cos(a1) * inner), 0.0f, (real_t)(std::sin(a1) * inner));
			const Vector3 p10((real_t)(std::cos(a0) * outer), 0.0f, (real_t)(std::sin(a0) * outer));
			const Vector3 p11((real_t)(std::cos(a1) * outer), 0.0f, (real_t)(std::sin(a1) * outer));
			builder->add_tri(p00, p01, p10, white);
			builder->add_tri(p10, p01, p11, white);
		}
	}
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(builder->commit());
	instance->set_material_override(lake_material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

// The water of every river segment in a tile: flat strips following the current, at each segment's own surface height. The mesh is in tile space.
MeshInstance3D *WorldWater::river_surface(const std::vector<RiverSegment> &p_segments, const Vector2 &p_origin) {
	if (p_segments.empty()) {
		return nullptr;
	}
	{
		std::lock_guard<std::mutex> guard(water_materials_lock);
		if (river_material.is_null()) {
			river_material.instantiate();
			river_material->set_shader(load_shader("res://shaders/world/river_lowpoly.gdshader"));
		}
	}
	Ref<MeshBuilder> builder;
	builder.instantiate();
	for (const RiverSegment &segment : p_segments) {
		const Vector2 &a = segment.a;
		const Vector2 &b = segment.b;
		const Vector2 along = (b - a).normalized();
		const Vector2 side(-along.y, along.x);
		// the third channel is how steeply the water falls here (rapids, cascades)
		const double fall = CLAMP((segment.surface_a - segment.surface_b) / std::max((double)a.distance_to(b), 1.0) * 3.0, 0.0, 1.0);
		const Color tint(along.x * 0.5f + 0.5f, along.y * 0.5f + 0.5f, (real_t)fall, 1.0f);
		const real_t wa = (real_t)(segment.width_a * 1.05);
		const real_t wb = (real_t)(segment.width_b * 1.05);
		const Vector2 a0 = a - along * 2.0f; // a little overlap hides the cracks at the bends
		const Vector2 b0 = b + along * 2.0f;
		const Vector3 la(a0.x - p_origin.x - side.x * wa, (real_t)segment.surface_a, a0.y - p_origin.y - side.y * wa);
		const Vector3 ra(a0.x - p_origin.x + side.x * wa, (real_t)segment.surface_a, a0.y - p_origin.y + side.y * wa);
		const Vector3 lb(b0.x - p_origin.x - side.x * wb, (real_t)segment.surface_b, b0.y - p_origin.y - side.y * wb);
		const Vector3 rb(b0.x - p_origin.x + side.x * wb, (real_t)segment.surface_b, b0.y - p_origin.y + side.y * wb);
		builder->add_tri(la, ra, lb, tint);
		builder->add_tri(lb, ra, rb, tint);
	}
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(builder->commit());
	instance->set_material_override(river_material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

void TerrainChunk::_bind_methods() {
	ClassDB::bind_static_method("TerrainChunk", D_METHOD("ground_material"), &TerrainChunk::ground_material);
	ClassDB::bind_method(D_METHOD("build", "chunk_coord", "noise", "near"), &TerrainChunk::build, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_coord"), &TerrainChunk::get_coord);
	ClassDB::bind_method(D_METHOD("set_coord", "value"), &TerrainChunk::set_coord);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "coord"), "set_coord", "get_coord");
	ClassDB::bind_method(D_METHOD("get_far"), &TerrainChunk::get_far);
	ClassDB::bind_method(D_METHOD("set_far", "value"), &TerrainChunk::set_far);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far"), "set_far", "get_far");
}

// The ground shader material (made once, shared by every tile).
Ref<ShaderMaterial> TerrainChunk::ground_material() {
	std::lock_guard<std::mutex> guard(ground_lock);
	if (ground_mat.is_null()) {
		ground_mat.instantiate();
		ground_mat->set_shader(load_shader("res://shaders/world/ground_lowpoly.gdshader"));
	}
	return ground_mat;
}

TerrainChunk *TerrainChunk::build(const Vector2i &p_coord, const Ref<TerrainNoise> &p_noise, bool p_near) {
	coord = p_coord;
	far = !p_near;
	noise = p_noise;
	settings = p_noise->get_settings();
	step = settings->get_cell_size() * (p_near ? 1.0 : (double)FAR_FACTOR);
	set_name(String(p_near ? "Chunk_" : "Far_") + String::num_int64(coord.x) + String("_") + String::num_int64(coord.y));
	set_position(Vector3((real_t)coord.x, 0.0f, (real_t)coord.y) * (real_t)settings->get_chunk_size());
	cells = (int)Math::round(settings->get_chunk_size() / step);
	const std::vector<float> heights = sample_heights(cells);
	MeshInstance3D *mesh_instance = memnew(MeshInstance3D);
	mesh_instance->set_mesh(build_mesh(heights, cells));
	mesh_instance->set_material_override(ground_material());
	if (far) {
		mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	}
	add_child(mesh_instance);
	add_lakes();
	if (p_near) {
		add_rivers(); // far tiles are too coarse for a channel a few metres wide
		add_child(build_collider(heights, cells));
		Ref<WorldScatter> scatter;
		scatter.instantiate();
		scatter->populate(this, coord, noise, true, heights, step);
		const StructurePlan plan = WorldStructures::plan_of(coord, *noise.ptr());
		if (plan.valid) {
			Ref<WorldStructures> structures;
			structures.instantiate();
			structures->build_plan(this, plan, settings->get_world_seed());
		}
	} else {
		Ref<WorldScatter> scatter;
		scatter.instantiate();
		scatter->populate_far(this, coord, noise, heights, step);
	}
	return this;
}

// (cells + 1)^2 heights, row by row along z (and the padded copy kept for the normals).
std::vector<float> TerrainChunk::sample_heights(int p_cells) {
	const int side = p_cells + 3;
	padded.assign((size_t)side * side, 0.0f);
	const Vector3 here = get_position();
	for (int row = 0; row < side; row++) {
		for (int column = 0; column < side; column++) {
			padded[(size_t)row * side + column] = (float)noise->height((double)here.x + (double)(column - 1) * step, (double)here.z + (double)(row - 1) * step);
		}
	}
	std::vector<float> heights((size_t)(p_cells + 1) * (p_cells + 1));
	for (int row = 0; row < p_cells + 1; row++) {
		for (int column = 0; column < p_cells + 1; column++) {
			heights[(size_t)row * (p_cells + 1) + column] = padded[(size_t)(row + 1) * side + column + 1];
		}
	}
	return heights;
}

// The smooth normal of the grid point (column, row), from the padded heights around it.
Vector3 TerrainChunk::vertex_normal(int p_column, int p_row) const {
	const int side = cells + 3;
	const double left = padded[(size_t)(p_row + 1) * side + p_column];
	const double right = padded[(size_t)(p_row + 1) * side + p_column + 2];
	const double up = padded[(size_t)p_row * side + p_column + 1];
	const double down = padded[(size_t)(p_row + 2) * side + p_column + 1];
	return Vector3((real_t)(left - right), (real_t)(2.0 * step), (real_t)(up - down)).normalized();
}

Ref<ArrayMesh> TerrainChunk::build_mesh(const std::vector<float> &p_heights, int p_cells) {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	const int stride = p_cells + 1;
	const Vector3 here = get_position();
	// per grid point: the smooth normal and the palette colour there (once, not per triangle)
	std::vector<Vector3> normals;
	std::vector<Color> smooth;
	normals.reserve((size_t)stride * stride);
	smooth.reserve((size_t)stride * stride);
	for (int row = 0; row < stride; row++) {
		for (int column = 0; column < stride; column++) {
			const Vector3 normal = vertex_normal(column, row);
			normals.push_back(normal);
			smooth.push_back(TerrainColors::facet(*noise.ptr(), (double)here.x + (double)column * step, (double)here.z + (double)row * step,
					p_heights[(size_t)row * stride + column], 1.0 - (double)normal.y));
		}
	}
	for (int row = 0; row < p_cells; row++) {
		for (int column = 0; column < p_cells; column++) {
			const int i00 = row * stride + column;
			const int i10 = i00 + 1;
			const int i01 = i00 + stride;
			const int i11 = i01 + 1;
			const double x0 = (double)column * step;
			const double z0 = (double)row * step;
			const Vector3 p00((real_t)x0, p_heights[i00], (real_t)z0);
			const Vector3 p10((real_t)(x0 + step), p_heights[i10], (real_t)z0);
			const Vector3 p01((real_t)x0, p_heights[i01], (real_t)(z0 + step));
			const Vector3 p11((real_t)(x0 + step), p_heights[i11], (real_t)(z0 + step));
			// Every cell is split along p10-p01, because that is how the physics heightmap (HeightMapShape3D) splits it. A mesh that picked its own diagonal per
			// cell showed the ground 10-40 cm away from the ground the feet and the capsule stand on.
			const int t0[3] = { i00, i01, i10 };
			const Vector3 n0[3] = { normals[t0[0]], normals[t0[1]], normals[t0[2]] };
			const Color c0[3] = { smooth[t0[0]], smooth[t0[1]], smooth[t0[2]] };
			builder->add_tri_smooth_n(p00, p01, p10, facet_color(p00, p01, p10), n0, c0);
			const int t1[3] = { i10, i01, i11 };
			const Vector3 n1[3] = { normals[t1[0]], normals[t1[1]], normals[t1[2]] };
			const Color c1[3] = { smooth[t1[0]], smooth[t1[1]], smooth[t1[2]] };
			builder->add_tri_smooth_n(p10, p01, p11, facet_color(p10, p01, p11), n1, c1);
		}
	}
	if (far) {
		skirt(builder, p_heights, p_cells);
	}
	return builder->commit();
}

// Walls hanging under the four edges of a far tile.
void TerrainChunk::skirt(const Ref<MeshBuilder> &p_builder, const std::vector<float> &p_heights, int p_cells) {
	const int stride = p_cells + 1;
	const Vector3 drop(0.0f, (real_t)-SKIRT, 0.0f);
	const real_t length = (real_t)(step * (double)p_cells);
	const Vector3 here = get_position();
	for (int index = 0; index < p_cells; index++) {
		const real_t along = (real_t)((double)index * step);
		const real_t next = (real_t)((double)along + step);
		const Color color = TerrainColors::facet(*noise.ptr(), (double)here.x + (double)along, (double)here.z, p_heights[index], 0.3);
		// north (z = 0), then south, west and east; every wall faces away from the tile
		Vector3 a(along, p_heights[index], 0.0f);
		Vector3 b(next, p_heights[index + 1], 0.0f);
		wall(p_builder, b, a, drop, color);
		a = Vector3(along, p_heights[(size_t)p_cells * stride + index], length);
		b = Vector3(next, p_heights[(size_t)p_cells * stride + index + 1], length);
		wall(p_builder, a, b, drop, color);
		a = Vector3(0.0f, p_heights[(size_t)index * stride], along);
		b = Vector3(0.0f, p_heights[(size_t)(index + 1) * stride], next);
		wall(p_builder, a, b, drop, color);
		a = Vector3(length, p_heights[(size_t)index * stride + p_cells], along);
		b = Vector3(length, p_heights[(size_t)(index + 1) * stride + p_cells], next);
		wall(p_builder, b, a, drop, color);
	}
}

void TerrainChunk::wall(const Ref<MeshBuilder> &p_builder, const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_drop, const Color &p_color) {
	const Vector3 normal = (p_b - p_a).cross(p_drop).normalized();
	const Vector3 normals[3] = { normal, normal, normal };
	const Color colors[3] = { p_color, p_color, p_color };
	p_builder->add_tri_smooth_n(p_a, p_b, p_b + p_drop, p_color, normals, colors);
	p_builder->add_tri_smooth_n(p_a, p_b + p_drop, p_a + p_drop, p_color, normals, colors);
}

Color TerrainChunk::facet_color(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	const Vector3 middle = (p_a + p_b + p_c) / (real_t)3.0;
	const Vector3 normal = (p_b - p_a).cross(p_c - p_a).normalized();
	const Vector3 here = get_position();
	return TerrainColors::facet(*noise.ptr(), (double)here.x + (double)middle.x, (double)here.z + (double)middle.z, middle.y, 1.0 - std::abs((double)normal.y));
}

StaticBody3D *TerrainChunk::build_collider(const std::vector<float> &p_heights, int p_cells) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(1);
	Ref<HeightMapShape3D> shape;
	shape.instantiate();
	shape->set_map_width(p_cells + 1);
	shape->set_map_depth(p_cells + 1);
	PackedFloat32Array data;
	data.resize((int64_t)p_heights.size());
	float *out = data.ptrw();
	for (size_t index = 0; index < p_heights.size(); index++) {
		out[index] = p_heights[index];
	}
	shape->set("map_data", data); // float32 or float64 array, whichever build (double precision)
	CollisionShape3D *collision = memnew(CollisionShape3D);
	collision->set_shape(shape);
	body->add_child(collision);
	// the shape is centred on its node and spaced one unit per sample
	body->set_scale(Vector3((real_t)step, 1.0f, (real_t)step));
	body->set_position(Vector3((real_t)(settings->get_chunk_size() * 0.5), 0.0f, (real_t)(settings->get_chunk_size() * 0.5)));
	return body;
}

// The water of every lake whose middle lies in this tile (a lake may reach over the tile border).
void TerrainChunk::add_lakes() {
	const Vector3 here = get_position();
	const int cell_x = (int)Math::floor((double)here.x / TerrainNoise::LAKE_CELL);
	const int cell_z = (int)Math::floor((double)here.z / TerrainNoise::LAKE_CELL);
	const double size = settings->get_chunk_size();
	for (int dz = -1; dz < 2; dz++) {
		for (int dx = -1; dx < 2; dx++) {
			const LakeInfo lake = noise->lake_in(cell_x + dx, cell_z + dz);
			if (!lake.valid) {
				continue;
			}
			const Vector2 center = lake.center;
			if (center.x < here.x || center.x >= here.x + size || center.y < here.z || center.y >= here.z + size) {
				continue;
			}
			MeshInstance3D *surface = WorldWater::lake_surface(lake.radius * 1.02);
			surface->set_position(Vector3(center.x - here.x, (real_t)lake.level, center.y - here.z));
			add_child(surface);
		}
	}
}

// The river water running through this tile (flat strips under the carved channels).
void TerrainChunk::add_rivers() {
	const Vector3 here = get_position();
	const Vector2 origin(here.x, here.z);
	const double size = settings->get_chunk_size();
	const std::vector<RiverSegment> segments = noise->get_rivers()->segments_in(origin, size);
	MeshInstance3D *surface = WorldWater::river_surface(segments, origin);
	if (surface == nullptr) {
		return;
	}
	add_child(surface);
	for (const RiverSegment &segment : segments) {
		const double drop = segment.surface_a - segment.surface_b;
		const Vector2 middle = segment.a.lerp(segment.b, 0.5f);
		if (drop > 2.2 && middle.x >= origin.x && middle.x < origin.x + size && middle.y >= origin.y && middle.y < origin.y + size) {
			WaterfallMist *mist = memnew(WaterfallMist);
			mist->set_position(Vector3(middle.x - origin.x, (real_t)(segment.surface_b + 0.8), middle.y - origin.y));
			add_child(mist);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// WorldGenerator

void WorldGenerator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_settings"), &WorldGenerator::get_settings);
	ClassDB::bind_method(D_METHOD("set_settings", "value"), &WorldGenerator::set_settings);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "settings", PROPERTY_HINT_RESOURCE_TYPE, "WorldSettings"), "set_settings", "get_settings");
	ClassDB::bind_method(D_METHOD("get_follow"), &WorldGenerator::get_follow);
	ClassDB::bind_method(D_METHOD("set_follow", "value"), &WorldGenerator::set_follow);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "follow"), "set_follow", "get_follow");
	ClassDB::bind_method(D_METHOD("get_chunks_per_frame"), &WorldGenerator::get_chunks_per_frame);
	ClassDB::bind_method(D_METHOD("set_chunks_per_frame", "value"), &WorldGenerator::set_chunks_per_frame);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "chunks_per_frame"), "set_chunks_per_frame", "get_chunks_per_frame");
	ClassDB::bind_method(D_METHOD("get_noise"), &WorldGenerator::get_noise);
	ClassDB::bind_method(D_METHOD("set_noise", "value"), &WorldGenerator::set_noise);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise", PROPERTY_HINT_RESOURCE_TYPE, "TerrainNoise", PROPERTY_USAGE_NO_EDITOR, "TerrainNoise"), "set_noise", "get_noise");
	ClassDB::bind_method(D_METHOD("get_chunks"), &WorldGenerator::get_chunks);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "chunks", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "", "get_chunks");
	ClassDB::bind_method(D_METHOD("get_threaded"), &WorldGenerator::get_threaded);
	ClassDB::bind_method(D_METHOD("set_threaded", "value"), &WorldGenerator::set_threaded);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "threaded", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_threaded", "get_threaded");
	ClassDB::bind_method(D_METHOD("work"), &WorldGenerator::work);
	ClassDB::bind_method(D_METHOD("set_target", "target"), &WorldGenerator::set_target);
	ClassDB::bind_method(D_METHOD("build_around", "center", "with_far"), &WorldGenerator::build_around, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("ground_height", "x", "z"), &WorldGenerator::ground_height);
	ClassDB::bind_method(D_METHOD("chunk_of", "world_position"), &WorldGenerator::chunk_of);
	ClassDB::bind_method(D_METHOD("clear"), &WorldGenerator::clear);
}

void WorldGenerator::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE) {
		stop_thread();
	}
}

WorldGenerator::~WorldGenerator() {}

void WorldGenerator::_ready() {
	if (settings.is_null()) {
		settings.instantiate();
	}
	noise = TerrainNoise::create(settings);
	if (!follow.is_empty()) {
		Node3D *node = Object::cast_to<Node3D>(get_node_or_null(follow));
		if (node != nullptr) {
			follow_id = node->get_instance_id();
		}
	}
	if (threaded && DisplayServer::get_singleton()->get_name() != "headless") {
		semaphore.instantiate();
		thread.instantiate();
		thread->start(Callable(this, "work"));
	}
}

Vector3 WorldGenerator::target_position() const {
	Node3D *node = Object::cast_to<Node3D>(ObjectDB::get_instance(follow_id));
	return node != nullptr ? node->get_global_position() : Vector3();
}

void WorldGenerator::_process(double) {
	const Vector3 center = target_position();
	if (thread.is_valid()) {
		queue_jobs(center);
		collect(center);
	} else {
		int built = 0;
		for (const Vector2i &coord : wanted(center)) {
			if (!needs_build(coord, center)) {
				continue;
			}
			add_chunk(coord, center);
			built++;
			if (built >= chunks_per_frame) {
				break;
			}
		}
	}
	drop_far(center);
}

// Builds the fine tiles around the centre (and, with `with_far`, the horizon too) now: labs and tests, no waiting for the frames.
void WorldGenerator::build_around(const Vector3 &p_center, bool p_with_far) {
	if (noise.is_null()) {
		_ready();
	}
	for (const Vector2i &coord : wanted(p_center)) {
		if (needs_build(coord, p_center) && (p_with_far || is_near(coord, p_center))) {
			add_chunk(coord, p_center);
		}
	}
}

double WorldGenerator::ground_height(double p_x, double p_z) {
	return noise->height(p_x, p_z);
}

Vector2i WorldGenerator::chunk_of(const Vector3 &p_position) const {
	const double size = settings->get_chunk_size();
	return Vector2i((int32_t)Math::floor((double)p_position.x / size), (int32_t)Math::floor((double)p_position.z / size));
}

bool WorldGenerator::is_near(const Vector2i &p_coord, const Vector3 &p_center) const {
	const int64_t radius = settings->get_view_chunks();
	const Vector2i d = p_coord - chunk_of(p_center);
	return (int64_t)d.x * d.x + (int64_t)d.y * d.y <= radius * radius + 1;
}

// A tile is missing, or is a far tile that has come within the fine radius.
bool WorldGenerator::needs_build(const Vector2i &p_coord, const Vector3 &p_center) const {
	if (!chunks.has(p_coord)) {
		return true;
	}
	const TerrainChunk *chunk = Object::cast_to<TerrainChunk>((Object *)chunks[p_coord]);
	return chunk != nullptr && chunk->get_far() && is_near(p_coord, p_center);
}

// The chunks that should exist out to the horizon, nearest first.
std::vector<Vector2i> WorldGenerator::wanted(const Vector3 &p_center) const {
	const Vector2i middle = chunk_of(p_center);
	std::vector<Vector2i> out;
	const int radius = (int)settings->get_far_chunks();
	for (int dz = -radius; dz <= radius; dz++) {
		for (int dx = -radius; dx <= radius; dx++) {
			if (dx * dx + dz * dz <= radius * radius + 1) {
				out.push_back(middle + Vector2i(dx, dz));
			}
		}
	}
	std::stable_sort(out.begin(), out.end(), [&](const Vector2i &a, const Vector2i &b) {
		const Vector2i da = a - middle;
		const Vector2i db = b - middle;
		return da.x * da.x + da.y * da.y < db.x * db.x + db.y * db.y;
	});
	return out;
}

void WorldGenerator::add_chunk(const Vector2i &p_coord, const Vector3 &p_center) {
	if (chunks.has(p_coord)) {
		Node *old = Object::cast_to<Node>((Object *)chunks[p_coord]);
		if (old != nullptr) {
			old->queue_free();
		}
	}
	TerrainChunk *chunk = memnew(TerrainChunk);
	chunk->build(p_coord, noise, is_near(p_coord, p_center));
	add_child(chunk);
	chunks[p_coord] = chunk;
}

void WorldGenerator::drop_far(const Vector3 &p_center) {
	const Vector2i middle = chunk_of(p_center);
	const int limit = (int)settings->get_far_chunks() + 2;
	const Array keys = chunks.keys();
	for (int index = 0; index < keys.size(); index++) {
		const Vector2i coord = keys[index];
		if (std::abs(coord.x - middle.x) > limit || std::abs(coord.y - middle.y) > limit) {
			Node *old = Object::cast_to<Node>((Object *)chunks[coord]);
			if (old != nullptr) {
				old->queue_free();
			}
			chunks.erase(coord);
		}
	}
}

// Removes every tile (the world is rebuilt around the target by `_process`).
void WorldGenerator::clear() {
	const Array values = chunks.values();
	for (int index = 0; index < values.size(); index++) {
		Node *chunk = Object::cast_to<Node>((Object *)values[index]);
		if (chunk != nullptr) {
			chunk->queue_free();
		}
	}
	chunks.clear();
	generation++;
	pending.clear();
	std::lock_guard<std::mutex> guard(mutex);
	jobs.clear();
}

void WorldGenerator::stop_thread() {
	if (thread.is_null()) {
		return;
	}
	{
		std::lock_guard<std::mutex> guard(mutex);
		stop = true;
	}
	semaphore->post();
	thread->wait_to_finish();
	thread.unref();
	std::lock_guard<std::mutex> guard(mutex);
	for (const Done &item : done) {
		memdelete(item.chunk);
	}
	done.clear();
}

void WorldGenerator::_exit_tree() {
	stop_thread();
}

// Hands the nearest missing tiles to the worker (a few ahead, never a long line of stale ones).
void WorldGenerator::queue_jobs(const Vector3 &p_center) {
	size_t queued = 0;
	{
		std::lock_guard<std::mutex> guard(mutex);
		queued = jobs.size();
	}
	for (const Vector2i &coord : wanted(p_center)) {
		if (queued >= 6) {
			break;
		}
		if (pending.count({ coord.x, coord.y }) || !needs_build(coord, p_center)) {
			continue;
		}
		pending.insert({ coord.x, coord.y });
		{
			std::lock_guard<std::mutex> guard(mutex);
			Job job;
			job.coord = coord;
			job.near = is_near(coord, p_center);
			job.generation = generation;
			jobs.push_back(job);
		}
		semaphore->post();
		queued++;
	}
}

// Adds the tiles the worker finished (a few a frame), unless they went out of range meanwhile.
void WorldGenerator::collect(const Vector3 &p_center) {
	int64_t added = 0;
	while (added < chunks_per_frame) {
		Done item;
		{
			std::lock_guard<std::mutex> guard(mutex);
			if (done.empty()) {
				return;
			}
			item = done.front();
			done.erase(done.begin());
		}
		TerrainChunk *chunk = item.chunk;
		const Vector2i coord = chunk->get_coord();
		pending.erase({ coord.x, coord.y });
		const Vector2i middle = chunk_of(p_center);
		const int64_t far = settings->get_far_chunks();
		const Vector2i d = coord - middle;
		if (item.generation != generation || (int64_t)d.x * d.x + (int64_t)d.y * d.y > far * far + 4) {
			memdelete(chunk);
			continue;
		}
		if (chunks.has(coord)) {
			Node *old = Object::cast_to<Node>((Object *)chunks[coord]);
			if (old != nullptr) {
				old->queue_free();
			}
		}
		add_child(chunk);
		chunks[coord] = chunk;
		added++;
	}
}

void WorldGenerator::work() {
	while (true) {
		semaphore->wait();
		bool stopping = false;
		bool have = false;
		Job job;
		{
			std::lock_guard<std::mutex> guard(mutex);
			stopping = stop;
			if (!jobs.empty()) {
				job = jobs.front();
				jobs.erase(jobs.begin());
				have = true;
			}
		}
		if (stopping) {
			return;
		}
		if (!have) {
			continue;
		}
		TerrainChunk *chunk = memnew(TerrainChunk);
		chunk->build(job.coord, noise, job.near);
		Done item;
		item.chunk = chunk;
		item.generation = job.generation;
		std::lock_guard<std::mutex> guard(mutex);
		done.push_back(item);
	}
}

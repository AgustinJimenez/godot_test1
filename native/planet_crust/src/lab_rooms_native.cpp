#include "lab_rooms_native.h"

#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/csg_polygon3d.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
enum Side { NORTH, SOUTH, EAST, WEST }; // ProceduralRoomGenerator's: the opposite one is `side ^ 1`

constexpr double SLAB = 0.2; // m: a floor or a ceiling
constexpr double WALL_HEIGHT = 4.0;
constexpr double WALL_THICKNESS = 0.3;
constexpr double TILE = 1.2; // m: the ceiling tile wanted; each room's own is a little different (see build_ceiling)
constexpr double LIGHT_ODDS = 0.85; // most rooms are lit
constexpr double VENT_ODDS = 0.25; // of the rooms with space for one
constexpr double STAIR_RISE = 0.2; // m: a usual step
constexpr double RAMP_PLATE = 0.5; // m: the thickness of a ramp's floor and ceiling. More than a step's rise: a stepped profile offset by about that crosses itself, and CSGPolygon3D cannot triangulate it
constexpr double RAMP_INSET = 0.02; // m: they stop this exit_side inside the walls' outer faces, or the two would z-fight

Ref<ShaderMaterial> world_pattern(const char *p_shader, const char *p_texture) { // (by the place in the world, so the pattern has one size in all the rooms)
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(lab_load<Shader>(p_shader));
	material->set_shader_parameter("use_world_uv", true);
	material->set_shader_parameter("use_texture", true);
	material->set_shader_parameter("pattern_texture", lab_load<Texture2D>(p_texture));
	return material;
}

bool along_x(int p_side) {
	return p_side == NORTH || p_side == SOUTH;
}

Vector2 middle(const RoomRecord *p_room) {
	return p_room->rect.get_center();
}

// The heights along a ramp or a staircase, from (0, 0) to (run, rise).
PackedVector2Array profile_of(double p_run, double p_rise, bool p_stairs) {
	if (!p_stairs || Math::is_zero_approx(p_rise)) {
		return PackedVector2Array({ Vector2(), Vector2(p_run, p_rise) });
	}
	const int steps = CLAMP((int)Math::round(Math::abs(p_rise) / STAIR_RISE), 3, 24);
	PackedVector2Array points = { Vector2() };
	for (int i = 1; i <= steps; i++) {
		points.push_back(Vector2(p_run * i / steps, p_rise * (i - 1) / steps));
		points.push_back(Vector2(p_run * i / steps, p_rise * i / steps));
	}
	return points;
}

// The band between two profiles, each raised.
PackedVector2Array band(const PackedVector2Array &p_one, double p_one_up, const PackedVector2Array &p_other, double p_other_up) {
	PackedVector2Array points;
	for (int64_t i = 0; i < p_one.size(); i++) {
		points.push_back(p_one[i] + Vector2(0.0, p_one_up));
	}
	for (int64_t i = p_other.size() - 1; i >= 0; i--) {
		points.push_back(p_other[i] + Vector2(0.0, p_other_up));
	}
	return points;
}
} // namespace

void RoomGenerationViewer::_bind_methods() {
#define VIEWER_PROPERTY(m_type, m_name)                                                                            \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &RoomGenerationViewer::get_##m_name);                           \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &RoomGenerationViewer::set_##m_name);                  \
	ADD_PROPERTY(PropertyInfo(Variant::m_type, #m_name), "set_" #m_name, "get_" #m_name);
	VIEWER_PROPERTY(INT, target_room_count)
	VIEWER_PROPERTY(INT, generation_seed)
	VIEWER_PROPERTY(BOOL, debug_wall_colors)
	VIEWER_PROPERTY(INT, spawn_room_index)
#undef VIEWER_PROPERTY
}

void RoomGenerationViewer::_ready() {
	make_looks();
	if (debug_wall_colors) {
		brighten();
	}
	const Dictionary layout = ProceduralRoomGenerator::generate(target_room_count, generation_seed);
	const Array rooms = layout["rooms"], connections = layout["connections"];
	const int64_t seed = layout["seed_used"];
	const auto room_at = [&](int64_t p_index) { return Object::cast_to<RoomRecord>(rooms[p_index]); };
	UtilityFunctions::print("ProceduralRoomGenerator seed used: ", seed);
	UtilityFunctions::print("Rooms placed: ", rooms.size(), " / ", target_room_count);
	UtilityFunctions::print("Connections: ", connections.size());
	get_node<Label>("UI/SeedLabel")->set_text(vformat("Seed: %d  (rooms %d/%d)", seed, rooms.size(), target_room_count));
	if (spawn_room_index >= 0 && spawn_room_index < rooms.size()) {
		const RoomRecord *room = room_at(spawn_room_index);
		Player *player = get_node<Player>("Player"); // (dropped from above whatever the floor is there, a ramp's or a step's)
		player->set_global_position(Vector3(middle(room).x, room->elevation + room->rise * 0.5 + 1.5, middle(room).y));
		player->set_velocity(Vector3());
	}
	dressing.instantiate();
	dressing->set_seed(seed);

	// Every room draws all of its own walls, inside its own footprint, with a hole at every connection. (Two rooms that meet are not always lined up, so no one wall can stand for both without a gap.)
	std::vector<Openings> openings(rooms.size());
	for (int64_t i = 0; i < connections.size(); i++) {
		const ConnectionRecord *one = Object::cast_to<ConnectionRecord>(connections[i]);
		const Opening hole = { one->wall_axis_min, one->wall_axis_max, one->door_height };
		openings[one->room_a][one->side].push_back(hole);
		openings[one->room_b][one->side ^ 1].push_back(hole);
	}
	for (int64_t i = 0; i < rooms.size(); i++) {
		const RoomRecord *room = room_at(i);
		build_number(room, i);
		if (room->type_id == StringName("ramp")) {
			build_ramp(room, openings[i]);
			continue;
		}
		add_box(Vector3(room->rect.size.x, SLAB, room->rect.size.y), Vector3(middle(room).x, room->elevation - SLAB * 0.5, middle(room).y), floor_look);
		if (!debug_wall_colors) {
			build_ceiling(room);
		}
		for (const int side : { NORTH, SOUTH, EAST, WEST }) {
			build_wall(room, side, room->elevation, openings[i]);
		}
	}
}

void RoomGenerationViewer::make_looks() {
	const char *wallpaper = "res://shaders/damask_wallpaper.gdshader", *tiles = "res://shaders/ceiling_tile_grid.gdshader", *ceiling = "res://assets/textures/backrooms_ceiling_tile.png";
	const Ref<ShaderMaterial> wall = world_pattern(wallpaper, "res://assets/textures/backrooms_wallpaper.png");
	wall->set_shader_parameter("seam_width", 0.0); // (as in backrooms_level0.tscn)
	floor_look = world_pattern(tiles, "res://assets/textures/backrooms_carpet.png");
	ramp_floor_look = floor_look;
	ramp_ceiling_look = world_pattern(tiles, ceiling); // (CeilingTileGrid is flat: it cannot follow a slope)
	const Color colors[4] = { Color(0.8, 0.15, 0.15), Color(0.85, 0.75, 0.1), Color(0.15, 0.3, 0.85), Color(0.15, 0.7, 0.2) }; // north, south, east, west
	for (int side = 0; side < 4; side++) {
		walls[side] = debug_wall_colors ? Ref<Material>(lab_paint(colors[side])) : Ref<Material>(wall);
	}
	if (debug_wall_colors) { // (without the roofs the ends of a ramp's plates are seen, where the pattern would be stretched; and from both sides)
		const Ref<StandardMaterial3D> plates[] = { lab_paint(Color(0.5, 0.45, 0.35)), lab_paint(Color(0.75, 0.75, 0.7)) };
		for (const Ref<StandardMaterial3D> &plate : plates) {
			plate->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		}
		ramp_floor_look = plates[0];
		ramp_ceiling_look = plates[1];
	}
	tile_look = lab_paint(Color(1, 1, 1));
	tile_look->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, lab_load<Texture2D>(ceiling));
	tile_look->set_roughness(0.9);
	tile_look->set_uv1_scale(Vector3(6, 6, 1));
	grid_look = lab_paint(Color(0.68, 0.65, 0.55));
	grid_look->set_metallic(0.4);
	grid_look->set_roughness(0.3);
	const Ref<Texture2D> fixture = lab_load<Texture2D>("res://assets/textures/backrooms_light_fixture.png");
	light_look = lab_paint(Color(1, 1, 1));
	light_look->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, fixture);
	light_look->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	light_look->set_emission(Color(1, 0.95, 0.78));
	light_look->set_emission_energy_multiplier(1.6);
	light_look->set_texture(BaseMaterial3D::TEXTURE_EMISSION, fixture);
}

// The maze can be read from above, whichever rooms have a light.
void RoomGenerationViewer::brighten() {
	get_node<WorldEnvironment>("WorldEnvironment")->get_environment()->set_ambient_light_energy(1.2);
	lab_sun(this, Vector3(-63.0, 27.0, 0.0), 1.1);
}

CSGBox3D *RoomGenerationViewer::add_box(const Vector3 &p_size, const Vector3 &p_at, const Ref<Material> &p_look, bool p_solid) {
	CSGBox3D *box = memnew(CSGBox3D);
	box->set_size(p_size);
	box->set_position(p_at);
	box->set_material(p_look);
	box->set_use_collision(p_solid);
	add_child(box);
	return box;
}

// The room's number, always turned to the camera.
void RoomGenerationViewer::build_number(const RoomRecord *p_room, int p_index) {
	Label3D *label = memnew(Label3D);
	label->set_text(String::num_int64(p_index));
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	label->set_font_size(72);
	label->set_outline_size(14);
	label->set_position(Vector3(middle(p_room).x, p_room->elevation + p_room->rise * 0.5 + 1.2, middle(p_room).y));
	add_child(label);
}

// --- the ceiling ---

// A slab for the collision and the real tiles under it. A whole number of tiles fits each way, so the rooms' tiles differ a little, and no tile is cut by a wall; the light and the vent are each in the middle of one.
void RoomGenerationViewer::build_ceiling(const RoomRecord *p_room) {
	const Vector2 size = p_room->rect.size;
	const Vector3 at(middle(p_room).x, p_room->elevation + WALL_HEIGHT, middle(p_room).y);
	add_box(Vector3(size.x, SLAB, size.y), at + Vector3(0.0, SLAB * 0.5, 0.0), Ref<Material>());
	const int columns = MAX(1, (int)Math::round(size.x / TILE)), rows = MAX(1, (int)Math::round(size.y / TILE));
	const Vector2 tile(size.x / columns, size.y / rows);
	CeilingTileGrid *grid = memnew(CeilingTileGrid);
	grid->set_width(size.x);
	grid->set_depth(size.y);
	grid->set_tile_size(tile.x);
	grid->set_tile_size_z(tile.y);
	grid->set_tile_material(tile_look);
	grid->set_grid_material(grid_look);
	grid->set_position(at);
	add_child(grid);
	const auto cell = [&](int p_column, int p_row) { return at + Vector3((p_column + 0.5) * tile.x - size.x * 0.5, 0.0, (p_row + 0.5) * tile.y - size.y * 0.5); };
	const int column = (columns - 1) / 2, row = (rows - 1) / 2;
	if (dressing->randf() < LIGHT_ODDS) {
		build_light(cell(column, row), tile);
	}
	const int vent_column = column + 1 < columns ? column + 1 : column - 1, vent_row = row + 1 < rows ? row + 1 : row - 1; // (the next tile both ways)
	if (vent_column < 0 || vent_row < 0 || dressing->randf() >= VENT_ODDS) {
		return;
	}
	Node3D *vent = lab_scene<Node3D>("res://levels/props/ceiling_vent.tscn"); // (made for a tile of TILE)
	vent->set_position(cell(vent_column, vent_row) + Vector3(0.0, 0.03, 0.0));
	vent->set_scale(Vector3(tile.x / TILE, 1.0, tile.y / TILE));
	add_child(vent);
}

void RoomGenerationViewer::build_light(const Vector3 &p_at, const Vector2 &p_tile) {
	constexpr double GAP = 0.04; // m between tiles (CeilingTileGrid's)
	add_box(Vector3(p_tile.x - GAP, 0.08, p_tile.y - GAP), p_at + Vector3(0.0, 0.02, 0.0), light_look, false);
	OmniLight3D *light = memnew(OmniLight3D);
	light->set_position(p_at - Vector3(0.0, 0.1, 0.0));
	light->set_color(Color(1, 0.95, 0.78));
	light->set_param(Light3D::PARAM_ENERGY, 1.6);
	light->set_param(Light3D::PARAM_RANGE, 9.0);
	light->set_shadow(true);
	add_child(light);
}

// --- the walls ---

void RoomGenerationViewer::build_wall(const RoomRecord *p_room, int p_side, double p_elevation, const Openings &p_openings) {
	const bool x = along_x(p_side);
	const Rect2 rect = p_room->rect;
	const double inside = WALL_THICKNESS * 0.5; // (all of the wall is inside its own room)
	Vector2 at = middle(p_room);
	switch (p_side) {
		case NORTH:
			at.y = rect.position.y + inside;
			break;
		case SOUTH:
			at.y = rect.get_end().y - inside;
			break;
		case EAST:
			at.x = rect.get_end().x - inside;
			break;
		default:
			at.x = rect.position.x + inside;
	}
	const auto box = [x](double p_length, double p_height, double p_thickness) { return x ? Vector3(p_length, p_height, p_thickness) : Vector3(p_thickness, p_height, p_length); };
	CSGBox3D *wall = add_box(box(x ? rect.size.x : rect.size.y, WALL_HEIGHT, WALL_THICKNESS), Vector3(at.x, WALL_HEIGHT * 0.5 + p_elevation, at.y), walls[p_side]);
	const auto found = p_openings.find(p_side);
	if (found == p_openings.end()) {
		return;
	}
	for (const Opening &opening : found->second) {
		CSGBox3D *hole = memnew(CSGBox3D);
		hole->set_operation(CSGShape3D::OPERATION_SUBTRACTION);
		hole->set_material(walls[p_side]); // (it paints the faces the hole opens)
		hole->set_size(box(opening.to - opening.from, opening.height, WALL_THICKNESS + 0.2));
		const double along = (opening.from + opening.to) * 0.5 - (x ? at.x : at.y);
		hole->set_position(Vector3(x ? along : 0.0, (opening.height - WALL_HEIGHT) * 0.5, x ? 0.0 : along));
		wall->add_child(hole);
	}
}

// A ramp or a staircase: its floor, its ceiling (always a plain slope) and its two long walls follow the profile; the two ends are ordinary walls, each at its own height. No light or vent: those go in flat ceilings.
void RoomGenerationViewer::build_ramp(const RoomRecord *p_room, const Openings &p_openings) {
	const Rect2 rect = p_room->rect;
	const bool x = rect.size.x >= rect.size.y; // the way it runs
	const int exit_side = p_room->outgoing_side, entry_side = exit_side ^ 1;
	const bool forward = entry_side == (x ? WEST : NORTH);
	const double run = x ? rect.size.x : rect.size.y, width = x ? rect.size.y : rect.size.x, way = forward ? 1.0 : -1.0;
	const Vector2 start = x ? Vector2(forward ? rect.position.x : rect.get_end().x, middle(p_room).y) : Vector2(middle(p_room).x, forward ? rect.position.y : rect.get_end().y);
	const Vector3 origin(start.x, p_room->elevation, start.y);
	Basis basis; // the profile's x runs along the ramp, y is up, and CSGPolygon3D's depth goes across
	basis.set_columns(x ? Vector3(way, 0, 0) : Vector3(0, 0, way), Vector3(0, 1, 0), x ? Vector3(0, 0, 1) : Vector3(1, 0, 0));
	const PackedVector2Array ground = profile_of(run, p_room->rise, p_room->has_stairs), above = profile_of(run, p_room->rise, false);
	const auto plate = [&](const PackedVector2Array &p_shape, double p_depth, double p_across, const Ref<Material> &p_look) {
		CSGPolygon3D *piece = memnew(CSGPolygon3D);
		piece->set_polygon(p_shape);
		piece->set_mode(CSGPolygon3D::MODE_DEPTH);
		piece->set_depth(p_depth);
		piece->set_material(p_look);
		piece->set_use_collision(true);
		piece->set_transform(Transform3D(basis, origin + basis.get_column(2) * (p_across + p_depth * 0.5))); // (it extrudes towards -Z only)
		add_child(piece);
	};
	plate(band(ground, 0.0, ground, -RAMP_PLATE), width - RAMP_INSET * 2.0, 0.0, ramp_floor_look);
	plate(band(above, WALL_HEIGHT, above, WALL_HEIGHT + RAMP_PLATE), width - RAMP_INSET * 2.0, 0.0, ramp_ceiling_look);
	const double reach = (width - WALL_THICKNESS) * 0.5;
	const PackedVector2Array side = band(ground, 0.0, above, WALL_HEIGHT);
	plate(side, WALL_THICKNESS, -reach, walls[x ? NORTH : WEST]);
	plate(side, WALL_THICKNESS, reach, walls[x ? SOUTH : EAST]);
	build_wall(p_room, entry_side, p_room->elevation, p_openings);
	build_wall(p_room, exit_side, p_room->elevation + p_room->rise, p_openings);
}

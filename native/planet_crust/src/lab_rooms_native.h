#pragma once

// The viewer of ProceduralRoomGenerator (tests/manual/procedural/room_generation_viewer.tscn; see docs/procedural_room_generation_plan.md): it generates a layout and builds a quick debug volume for every
// room (floor, ceiling tiles, walls with a hole at every connection, a light in most rooms and a vent in some) with the looks of Backrooms Level 0, so that the layout can be walked and flown through
// (Free Mode) before there is any real dressed geometry. It is not the final way of building the rooms. The rooms' numbers and the seed are on the screen, to report a wrong one by.

#include "components_native.h"
#include "player_native.h"

#include <godot_cpp/classes/csg_box3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>

#include <map>
#include <vector>

namespace godot {

class RoomGenerationViewer : public Node3D {
	GDCLASS(RoomGenerationViewer, Node3D)

	struct Opening { // along the wall, in the world
		double from, to, height;
	};
	using Openings = std::map<int, std::vector<Opening>>; // by the side of the room

	int target_room_count = 60;
	int generation_seed = 0; // 0: a random one (it is printed)
	int spawn_room_index = -1; // -1: at the origin
	bool debug_wall_colors = false; // for looking at the structure: every wall in its side's colour, ordinary rooms without a roof, a brighter scene

	Ref<Material> walls[4]; // by side
	Ref<Material> floor_look, ramp_floor_look, ramp_ceiling_look;
	Ref<StandardMaterial3D> tile_look, grid_look, light_look;
	Ref<RandomNumberGenerator> dressing; // (not the generator's own: what a room is dressed with does not change the layout)

	void make_looks();
	void brighten();
	CSGBox3D *add_box(const Vector3 &p_size, const Vector3 &p_at, const Ref<Material> &p_look, bool p_solid = true);
	void build_ceiling(const RoomRecord *p_room);
	void build_light(const Vector3 &p_at, const Vector2 &p_tile);
	void build_wall(const RoomRecord *p_room, int p_side, double p_elevation, const Openings &p_openings);
	void build_ramp(const RoomRecord *p_room, const Openings &p_openings);
	void build_number(const RoomRecord *p_room, int p_index);

protected:
	static void _bind_methods();

public:
	int get_target_room_count() const { return target_room_count; }
	void set_target_room_count(int p_value) { target_room_count = p_value; }
	int get_generation_seed() const { return generation_seed; }
	void set_generation_seed(int p_value) { generation_seed = p_value; }
	int get_spawn_room_index() const { return spawn_room_index; }
	void set_spawn_room_index(int p_value) { spawn_room_index = p_value; }
	bool get_debug_wall_colors() const { return debug_wall_colors; }
	void set_debug_wall_colors(bool p_value) { debug_wall_colors = p_value; }

	void _ready() override;
};

} // namespace godot

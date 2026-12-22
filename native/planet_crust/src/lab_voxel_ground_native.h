#pragma once

// LabVoxelGround (was tests/manual/voxel/lab_voxel_ground.gd): `planet_lab --voxel` (task 096). The ground of the planet is a VoxelLodTerrain instead of the
// heightmap tiles. Needs the voxel-module engine; its classes are driven by name (ClassDB / call / set), the extension's headers do not have them. The terrain lives
// in the PLANET's space (its generator asks the lab's own PlanetNoise) and is moved with the lab's PlanetFrame, so the flat-world game around the player keeps
// working: world = rot * (q - anchor) + origin_w  ->  terrain transform (rot, origin_w - rot * anchor). The heightmap tiles keep being built but their ground and
// colliders are switched off; their plants stay. The player is held until the voxel ground under them has a collider.

#include "planet_world_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>

namespace godot {

class LabVoxelGround : public Node3D {
	GDCLASS(LabVoxelGround, Node3D)

	PlanetWorld *planet = nullptr;
	Node3D *player = nullptr;
	Node3D *terrain = nullptr;
	Ref<ShaderMaterial> material;
	String key;
	int64_t frame = 0, last_pct_log = -1, planet_done_at = -1, surface_frame = 0, dig_frame = 0, peak_tasks = 0, cover_started = 0;
	double stable = 0.0, ready_cap = 25.0, ready_left = 0.3, queue_best = 0.0, shown = 0.0, dig_y = 0.0, dig_radius = 2.5, map_steep = 0.0;
	Variant generator;
	Dictionary tiles_off;
	Array water; // the sea and the rivers: thin volumes over the ground
	bool ground_ready = false, rivers_wanted = false, dig_test = false, probe = false, saving = false, surface_test = false, find = false, quitting = false;
	CanvasLayer *cover = nullptr;
	Label *cover_label = nullptr;
	// the colour map of the whole planet, and a finer window round the walker, baked on worker threads
	int64_t map_task = -1, win_task = -1, map_rows = 0, map_started = 0, win_started = 0;
	Ref<Image> map_image, win_image;
	PackedInt32Array map_widths;
	Vector3 win_centre, win_east, win_north; // planet space (m)
	bool win_have = false;

	void follow_frame();
	void make_far_sea(const Ref<Material> &p_material);
	void make_water(int p_mode, int p_view, const Ref<Material> &p_material);
	void attach_stream(const PackedStringArray &p_args);
	void switch_tiles_off();
	void wait_for_ground(double p_delta);
	void make_cover();
	void update_cover();
	void lift_cover();
	void give_scans();
	// maps and checks
	void start_colour_map();
	void begin_map_stage();
	void bake_colour_map(int64_t p_width);
	void window_step();
	void bake_window(int64_t p_side, const Vector3 &p_middle, const Vector3 &p_east, const Vector3 &p_north);
	void push_material();
	void poll_colour_map();
	Vector3 planet_position(const Vector3 &p_world) const;
	bool march(Object *p_tool, const Vector3 &p_origin, const Vector3 &p_direction, double p_reach, Vector3 &r_hit) const;
	void probe_step();
	void dig_test_step();
	void surface_check();
	void find_places();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static bool available();
	// The lab's one call: the voxel ground, or none (and a message) on an engine without the module.
	static LabVoxelGround *attach(Node *p_lab, PlanetWorld *p_planet, Node3D *p_player);
	void setup(PlanetWorld *p_planet, Node3D *p_player, int p_view = 2048);

	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _exit_tree() override;

	bool get_ground_ready() const { return ground_ready; }
	Node3D *get_terrain() const { return terrain; }
	int64_t tasks() const;
	void save_edits();
	// Digs (or fills) a sphere where a ray from p_from along p_ahead (world space) meets the ground: the world position worked at, or INF.
	Vector3 edit(const Vector3 &p_from, const Vector3 &p_ahead, bool p_add);
};

} // namespace godot

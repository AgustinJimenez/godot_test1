#pragma once

// PlanetLab (was tests/manual/planet/planet_lab.gd): the planet lab.
//
// Planet lab. Plain run: the player walks a round planet.
//   -- --radius=N     planet radius in metres (default 20000)
//   -- --seed=N       planet seed
//   -- --dir=x,y,z   start there (a direction from the planet's centre) instead of the spawn
//   -- --view-alt=N   no player: a camera N metres above the ground, looking at the horizon
//   -- --view-pitch=N / --view-yaw=N degrees (negative pitch looks down; with --view-alt; --view-yaw also turns the walker)
//   -- --shot=PATH    (with a window) saves a picture after the tiles have loaded, then quits
//   -- --show-map [--map-zoom=N] [--map-layer=N]   the planet map open from the start (M in play)
//   -- --time-scale=N --hour=H --year=Y   time speed, the first hour (12 noon), the year share
//   -- --look-moon / --look-sun  the camera looks at the moon / the star (--view-alt)
//   -- --insolation=X  the star's light here against the Earth's (sun disc and climate)
//   -- --weather=rain  force a weather (clear, cloudy, rain, storm, fog, snow) from the start
//   -- --climb=N  (with the player) lift them N metres at frame 600, looking down
//   -- --no-shadow  no sun shadows   --no-clouds  hide the clouds
//   -- --procedural / --photos  the procedural surfaces (bark, rock, gravel, red soil, litter, wood) are ON for a person; --shot runs use the photographs unless --procedural; --photos forces them
//   -- --plants / --animals / --sea / --water  switch those on (off by default); --bare: no plants
//   -- --no-trees  no trees or shrubs (only the grass, rocks and the rest), to look at the ground; they grow by default
//   -- --tree-cards  the middle-distance trees as flat impostor cards (default: the lighter 3D tree)
//   -- --fake-trees  the lighter, impostor and far trees beyond 80 m (default for now: none, the full tree at every distance)
//   -- --earth  the Earth: 6,371 km, a real day and year (put it before the other arguments)
//   -- --tile-cells=N --tile-max=M  the ground resolution: quads a tile, widest finest tile (m)
//   -- --spawn-alt=N  start N metres above the ground there (up to the other side of space)
//   -- --free  start in free flight (the default is on foot since 2026-11-18)   --temp-spawn  the old debug spawn: a fixed spot (maybe over the sea), 50 m up in free flight
//   -- --grounded  walk (the default now; kept so the old recipes still read)
//   -- --hide=trees|plants|ground|water  not drawn (what each costs)
//   -- --voxel  the ground is a voxel terrain (only on the engine with the voxel module, task 096)
//   -- --foot-ik-v2  Foot IK v2 on the player (the planet runs v1 otherwise)   --ik-soak=SECONDS [--ik-soak-log=PATH]  the Foot IK soak (PlanetIKSoak, AGENT_TASKS/093)
//   -- --fps  print the frame rate every 300 frames
//   -- --star-mass=M [--star-readability=0..1]  the star in solar masses (0.15 red, 1.6 white)
//   -- --home=SEED [--any]  start on the home planet of that universe (Sun-like unless --any)
//   -- --universe=SEED [--systems=N]  (headless ok) print the table of N star systems and quit
//   -- --start-menu  the start menu first (saved planets, a new one); no arguments does it too
//   -- --world=NAME / --continue  open a saved universe (Planet page of the Esc menu saves them)
//   -- --planet-page  the Planet page of the Esc menu open from the start
//   -- --fly-check   the same in free mode at 100 m/s, 300 sprinting (the free speed slider)
//   -- --walk-check  (use --fixed-fps 60) the real player walks forward for 90 s (WALK_CHECK)
//   -- --plants --grounded --forest-walk[=SECONDS] --fixed-fps 60  a person walks round the forest
//      steering round trunks (FOREST_WALK: fps, 1% low, frame ms percentiles, GPU ms)
//   -- --planet-check (headless) stands the player on the planet, walks it in steps (turning the
//                     planet under them) and prints one PLANET_CHECK line.
//
// Parts: planet_lab_start (bindings, start, arguments), _reports (the headless table and map runs), _probe (what each kind of thing costs: F7 and the
// debugging switches), _process (every frame: timed switches, checks, walks and flights).

#include "planet_ik_soak_native.h"
#include "planet_noise_native.h"
#include "planet_settings_native.h"
#include "planet_world_native.h"
#include "player_native.h"

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class PlanetLab : public Node3D {
	GDCLASS(PlanetLab, Node3D)

	PlanetWorld *planet = nullptr;
	Player *player = nullptr;

	// switches
	bool checking = false, walking = false, flying = false, swim_check = false, map_check = false, map_layers = false;
	Ref<PlanetIKSoak> ik_soak; // --ik-soak=SECONDS
	String ik_soak_log, ik_soak_only, weather_name, hide, save_as, shot;
	double climb = 0.0, view_alt = 0.0, spawn_alt = 0.0, view_pitch = -18.0, view_yaw = 0.0, map_zoom = 0.0;
	int64_t map_layer = 0, shot_frame = 360;
	bool voxel = true, voxel_flag = false, perf_shown = false, loading_shot_done = false, no_shadow = false, report_fps = false, planet_page = false;
	bool look_sun = false, look_moon = false, show_map = false, no_clouds = false, grounded = false, temp_look = false;
	Dictionary restored_state; // the moment of a save to go back to (--world=, --continue, the menu)
	Vector3 start_dir, start_up;
	Node3D *voxel_node = nullptr; // LabVoxelGround

	// walking, flying and the planet check
	int64_t frame = 0, walk_floor = 0, side = 0, stuck_count = 0, slow_frames = 0, step = 0, settle = 0, floor_misses = 0;
	Vector3 walk_start, last_here;
	double walk_worst = 0.0, fly_lowest = 0.0, worst_frame = 0.0, worst_height = 0.0, walked = 0.0;
	bool stuck = false, placed = true;
	Vector3 free_from; // --free-dir-check
	PackedFloat64Array fly_spec;
	double fly_started = -1.0, fly_stopped = -1.0, fly_last = 0.0, fly_quiet = 0.0;
	int64_t fly_peak = 0;

	// the cost probe (F7)
	PackedStringArray probe_kinds;
	Array probe_samples, probe_hidden, probe_shown, probe_cost, probe_base;
	int64_t probe_frame = -1; // -1 = not running
	bool probe_shadow = true, probe_shafts = true;
	int64_t probe_shadow_quality = 2;
	Dictionary lod_cache, pop_state, pop_counts;
	int64_t pop_log_lines = 0;
	Ref<Material> probe_plain, probe_plain_unshaded;
	PackedFloat64Array drainage_view; // centre longitude, latitude and width (degrees) of the drainage picture

	// --sway-check
	double sway_worst = 0.0, sway_drift = 1.0;
	Vector3 sway_target;

	// the forest walk (--forest-walk)
	struct ForestWalk {
		double seconds = -1.0, side = 1.0, drift = 0.0, calls = 0.0, prims = 0.0, path = 0.0, render_cpu = 0.0, process_ms = 0.0, physics_ms = 0.0;
		double video_peak = 0.0, texture_peak = 0.0, buffer_peak = 0.0, static_peak = 0.0; // peaks over the walk, bytes
		double best_run = 0.0, above_sum = 0.0, above_max = 0.0; // above: the person's height over the ground over the samples
		int64_t last_us = 0, last_drawn = -1, stuck = 0, steers = 0, walk_frame = -1, floor_frames = 0; // walk_frame: the frame the person stood on the ground and set off
		int64_t wet_samples = 0, samples = 0; // a walk over the sea measures nothing
		Vector3 start, mark, prev;
		PackedFloat32Array frame_ms, gpu_ms;
	} forest;

	// checks
	bool water_check();
	bool spawn_check();
	static Dictionary plant_shapes(Node *p_node);
	void sway_step();
	void turf_step();
	void guard_step();
	String far_in_near() const;
	void forest_step();
	static void forest_wind(int64_t p_frame);
	double forest_survey();
	void forest_look_ahead(int64_t p_frame);
	void forest_report();
	void forest_memory_census();
	void forest_census();

	// start
	bool print_universe_table();
	void procedural_by_default(const PackedStringArray &p_args) const;
	bool voxel_from_settings() const;
	bool forest_walk_asked() const;
	bool is_check_run(const PackedStringArray &p_args) const;
	void trees_by_default(const PackedStringArray &p_args) const;
	void check_saving();
	Vector3 find_sea(const Ref<PlanetNoise> &p_noise) const;
	// reports
	bool drainage_check();
	bool terrain_check();
	bool climate_check();
	double monsoon_swing(const Ref<PlanetNoise> &p_noise) const;
	void save_relief_patch(const Ref<PlanetNoise> &p_noise, const PackedStringArray &p_parts) const;
	void save_height_picture(const Ref<PlanetNoise> &p_noise, const String &p_path, bool p_rock_colours) const;
	// probe
	Node *graphics() const;
	void set_graphics_in_memory(const char *p_key, const Variant &p_value) const;
	void probe_start();
	void probe_toggle(const String &p_kind, bool p_hidden);
	void grass_steps_old(bool p_old);
	void probe_far_trees(const String &p_mode, const String &p_kinds, bool p_on);
	void probe_lods(const String &p_size_prefix, bool p_simplified);
	void probe_tree_split(double p_metres, bool p_split);
	void probe_range(const String &p_size_kind, double p_metres, bool p_shorten);
	void probe_step();
	String probe_table() const;
	Dictionary kind_triangles();
	String size_kind(MultiMeshInstance3D *p_node) const;
	void hide_kind(bool p_restore = false);
	void print_triangle_groups();
	static int64_t mesh_triangles(const Ref<Mesh> &p_mesh);
	void frustum_census();
	void pop_step();
	// process
	void map_check_step();
	void ik_soak_step();
	void walk_step();
	void free_dir_step();
	void height_line(const PackedFloat64Array &p_spec);
	void fly_step(double p_delta);
	double ground_y();
	void timed_tests();
	void planet_check_step();

protected:
	static void _bind_methods();

public:
	PlanetLab();
	void _ready() override;
	void _input(const Ref<InputEvent> &p_event) override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;

	void on_planet_loaded(int64_t p_started_ms);
	void save_shot_and_quit(const String &p_path);
};

} // namespace godot

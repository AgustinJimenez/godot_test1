// LabVoxelGround: setup, the water, the loading screen.
#include "lab_voxel_ground_native.h"

#include "planet_tile_native.h"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/callback_tweener.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

// How far each level of detail of the WATER reaches (godot_voxel's lod_distance, 48 by default): the sea's coarse blocks cut the shore into bricks of sand and
// water; finer water pushed out removes them. Only the water: the same for the ground costs 8x the load time and 15x the frame time and changes nothing.
const double WATER_LOD_DISTANCE = 96.0;
// How far under the sea's level the far sea's sphere sits. Not less: its facets dip up to 6 cm under a true sphere and its waves move them.
const double FAR_SEA_DROP = 0.5;
// How far the voxel water of the sea is drawn (m; 0: all the way).
const double SEA_MESH_CUT = 0.0;

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

double env_or(const char *p_name, double p_default) {
	OS *os = OS::get_singleton();
	return os->has_environment(p_name) ? os->get_environment(p_name).to_float() : p_default;
}

int env_int(const char *p_name, int p_default) {
	OS *os = OS::get_singleton();
	return os->has_environment(p_name) ? (int)os->get_environment(p_name).to_int() : p_default;
}

Object *instantiate(const char *p_class) {
	return ClassDBSingleton::get_singleton()->instantiate(p_class);
}

Ref<ShaderMaterial> shader_material(const char *p_path) {
	Ref<ShaderMaterial> made;
	made.instantiate();
	const Ref<Shader> shader = ResourceLoader::get_singleton()->load(p_path);
	made->set_shader(shader);
	return made;
}

AABB planet_bounds(double p_radius) {
	return AABB(Vector3(1, 1, 1) * (real_t)-p_radius * (real_t)1.6, Vector3(1, 1, 1) * (real_t)p_radius * (real_t)3.2);
}

} // namespace

void LabVoxelGround::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_ground_ready"), &LabVoxelGround::get_ground_ready);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ground_ready", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_ground_ready");
	ClassDB::bind_method(D_METHOD("get_terrain"), &LabVoxelGround::get_terrain);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_terrain", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "", "get_terrain");
	ClassDB::bind_method(D_METHOD("_tasks"), &LabVoxelGround::tasks);
	ClassDB::bind_method(D_METHOD("save_edits"), &LabVoxelGround::save_edits);
	ClassDB::bind_method(D_METHOD("edit", "from", "ahead", "add"), &LabVoxelGround::edit);
	ClassDB::bind_method(D_METHOD("_bake_colour_map", "width"), &LabVoxelGround::bake_colour_map);
	ClassDB::bind_method(D_METHOD("_bake_window", "side", "middle", "east", "north"), &LabVoxelGround::bake_window);
}

bool LabVoxelGround::available() {
	ClassDBSingleton *classes = ClassDBSingleton::get_singleton();
	return classes->class_exists("VoxelLodTerrain") && classes->class_exists("VoxelViewer");
}

LabVoxelGround *LabVoxelGround::attach(Node *p_lab, PlanetWorld *p_planet, Node3D *p_player) {
	if (!available()) {
		UtilityFunctions::print("VOXEL this engine has no voxel module (E:/Godot/double/src/bin has one): ignored");
		return nullptr;
	}
	LabVoxelGround *node = memnew(LabVoxelGround);
	p_lab->add_child(node);
	node->setup(p_planet, p_player);
	return node;
}

void LabVoxelGround::setup(PlanetWorld *p_planet, Node3D *p_player, int p_view) {
	int view = p_view;
	// (task 101) the "Terrain distance" setting: 0 short 1 km, 1 normal 2 km, 2 far 4 km (--voxel-view= still wins)
	if (Node *settings = get_tree()->get_root()->get_node_or_null(NodePath("GraphicsSettings"))) {
		const int views[3] = { 1024, 2048, 4096 };
		view = views[CLAMP((int)settings->call("get_graphics_value", StringName("terrain_range")), 0, 2)];
	}
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--voxel-view=")) {
			view = args[i].trim_prefix("--voxel-view=").to_int();
		}
	}
	planet = p_planet;
	player = p_player;
	ready_cap = env_or("LAB_VOXEL_CAP", 25.0);
	ready_left = env_or("LAB_VOXEL_LEFT", 0.3); // the share of the queue's peak that may still be queued when the ground counts as ready
	const Ref<PlanetSettings> settings = planet->get_settings();
	// the tiles build no ground mesh nor collider, and the plants stand on the exact height
	settings->set("voxel_ground", true);
	const double radius = settings->get_radius();
	dig_test = args.has("--voxel-dig-test");
	probe = args.has("--voxel-probe");
	surface_test = args.has("--voxel-surface-check");
	find = args.has("--voxel-find");
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--voxel-steep=")) {
			map_steep = args[i].trim_prefix("--voxel-steep=").to_float();
		}
	}
	Object *made = nullptr;
	if (ClassDBSingleton::get_singleton()->class_exists("VoxelGeneratorPlanet") && !args.has("--voxel-gdscript")) {
		// (C++, built into the engine: scripts/install_voxel_planet_module.sh)
		generator = ClassDBSingleton::get_singleton()->instantiate("VoxelGeneratorPlanet");
		made = generator;
		made->call("set_radius", radius);
		made->call("set_noise", planet->get_noise());
		made->call("set_caves", !args.has("--no-voxel-caves")); // (on unless asked off: the lab is run with Play Scene, no flags)
		made->call("set_cave_seed", settings->get_world_seed());
	} else {
		// (the script generator: it extends a voxel class the extension cannot, and only this engine can load it)
		const Ref<Script> script = ResourceLoader::get_singleton()->load("res://tests/manual/voxel/real_planet_generator.gd");
		generator = script->call("new");
		made = generator;
		made->set("radius", radius);
		made->set("noise", planet->get_noise());
		made->set("lattice", env_int("LAB_VOXEL_LATTICE", 2));
		made->set("exact_lods", env_int("LAB_VOXEL_EXACT", 1));
		if (!args.has("--no-voxel-caves")) {
			made->call("setup_caves", settings->get_world_seed());
		}
	}
	UtilityFunctions::print("VOXEL generator: ", made->get_class() != "Resource" ? made->get_class() : String("GDScript"));
	terrain = Object::cast_to<Node3D>(instantiate("VoxelLodTerrain"));
	terrain->set("lod_count", radius > 1.0e6 ? 12 : 9);
	terrain->set("generator", generator);
	terrain->set("mesher", ClassDBSingleton::get_singleton()->instantiate("VoxelMesherTransvoxel"));
	terrain->set("view_distance", view);
	// (task 101) mesh blocks of 32 voxels instead of 16: the Low walk went 47 -> 52-54 fps (LAB_VOXEL_BLOCK=16 for the old one)
	terrain->set("mesh_block_size", env_int("LAB_VOXEL_BLOCK", 32));
	attach_stream(args);
	terrain->set("bounds", planet_bounds(radius));
	material = shader_material("res://shaders/voxel/voxel_ground.gdshader");
	material->set_shader_parameter("planet_radius", radius);
	give_scans();
	terrain->set("material", material);
	add_child(terrain);
	Object *viewer = instantiate("VoxelViewer");
	viewer->set("view_distance", view);
	viewer->set("requires_collisions", true);
	player->add_child(Object::cast_to<Node>(viewer));
	if (settings->get_sea_on() && !args.has("--voxel-no-sea")) {
		const Ref<ShaderMaterial> sea = PlanetTile::water_material();
		if (args.has("--voxel-calm")) {
			sea->set_shader_parameter("wave_height", 0.0);
		}
		if (!args.has("--voxel-no-water-mesh")) {
			const Ref<ShaderMaterial> near_sea = sea->duplicate();
			near_sea->set_shader_parameter("cut_beyond", SEA_MESH_CUT);
			make_water(1, 1024, near_sea);
		}
		if (!args.has("--voxel-no-far-sea")) {
			make_far_sea(sea);
		}
	}
	rivers_wanted = settings->get_hydrology_on() && !args.has("--voxel-no-rivers");
	follow_frame();
	player->set_process_mode(Node::PROCESS_MODE_DISABLED);
	make_cover();
	start_colour_map();
	UtilityFunctions::print("VOXEL ground on: radius ", radius, " lods ", terrain->get("lod_count"));
}

void LabVoxelGround::_physics_process(double p_delta) {
	if (planet == nullptr) {
		return;
	}
	frame++;
	follow_frame();
	// (task 101) the rivers start once the player is in, not under the black screen: half of the voxel load was their valley work (LAB_RIVERS_EARLY=1 = as before)
	if (rivers_wanted && (ground_ready || OS::get_singleton()->has_environment("LAB_RIVERS_EARLY")) && planet->get_noise()->get_drainage().is_valid()) { // (the valleys are solved on a worker thread: the water asks them)
		rivers_wanted = false;
		const Ref<ShaderMaterial> river = shader_material("res://shaders/voxel/voxel_river.gdshader");
		river->set_render_priority(1);
		river->set_shader_parameter("sea_radius", (double)planet->get_settings()->get_radius() + (double)planet->get_settings()->get_sea_level());
		make_water(2, 1024, river);
	}
	if (frame % 20 == 0) {
		switch_tiles_off();
	}
	poll_colour_map();
	window_step();
	if (map_task < 0 && ground_ready && !map_widths.is_empty()) {
		begin_map_stage();
	}
	if (dig_test && ground_ready) {
		dig_test_step();
	}
	if (probe && ground_ready) {
		surface_frame++;
		if (surface_frame == 150) {
			probe_step();
		}
	}
	if (find && ground_ready) {
		surface_frame++;
		if (surface_frame == 60) {
			find_places();
		}
	}
	if (surface_test && ground_ready) {
		surface_frame++;
		if (surface_frame == 240) {
			surface_check();
		}
	}
	if (!ground_ready) {
		wait_for_ground(p_delta);
		update_cover();
		if (!ground_ready && !planet->get_loading()) {
			player->set_process_mode(Node::PROCESS_MODE_DISABLED); // (the planet let them in: not yet)
		}
	}
}

void LabVoxelGround::follow_frame() {
	const Ref<PlanetFrame> at = planet->get_frame();
	const PackedFloat64Array anchor_values = at->get_anchor();
	const String now = vformat("%s|%s|%s", at->get_rot(), anchor_values, at->get_origin_w());
	if (now == key) {
		return;
	}
	key = now;
	const Vector3 anchor((real_t)anchor_values[0], (real_t)anchor_values[1], (real_t)anchor_values[2]);
	const Transform3D placed(at->get_rot(), at->get_origin_w() - at->get_rot().xform(anchor));
	terrain->set_global_transform(placed);
	for (int64_t i = 0; i < water.size(); i++) {
		Object::cast_to<Node3D>((Object *)water[i])->set_global_transform(placed);
	}
}

// The sea beyond the water terrain's view: a plain sphere at sea level (half a metre under the voxel water's surface, so the two never fight), drawn with the same
// water material. Without it the far sea is the seabed painted ocean blue.
void LabVoxelGround::make_far_sea(const Ref<Material> &p_material) {
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	const double level = planet->get_settings()->get_sea_level();
	sphere->set_radius((double)planet->get_settings()->get_radius() + level - FAR_SEA_DROP);
	sphere->set_height((double)sphere->get_radius() * 2.0);
	sphere->set_radial_segments(384);
	sphere->set_rings(192);
	MeshInstance3D *far_sea = memnew(MeshInstance3D);
	far_sea->set_mesh(sphere);
	const Ref<ShaderMaterial> sea = p_material->duplicate();
	sea->set_shader_parameter("thickness_bias", FAR_SEA_DROP); // (the depth tint matches the voxel water's)
	far_sea->set_material_override(sea);
	far_sea->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(far_sea);
	far_sea->set_global_transform(terrain->get_global_transform());
	water.append(far_sea);
}

// The sea (mode 1) or the rivers (mode 2) as a terrain of their own: a thin volume of water over the ground.
void LabVoxelGround::make_water(int p_mode, int p_view, const Ref<Material> &p_material) {
	const double radius = planet->get_settings()->get_radius();
	const Variant made = ClassDBSingleton::get_singleton()->instantiate("VoxelGeneratorPlanet");
	Object *water_generator = made;
	water_generator->call("set_radius", radius);
	water_generator->call("set_noise", planet->get_noise());
	water_generator->call("set_water", p_mode);
	water_generator->call("set_sea_level", planet->get_settings()->get_sea_level());
	Node3D *volume = Object::cast_to<Node3D>(instantiate("VoxelLodTerrain"));
	volume->set("lod_count", terrain->get("lod_count"));
	volume->set("generator", made);
	volume->set("mesher", ClassDBSingleton::get_singleton()->instantiate("VoxelMesherTransvoxel"));
	volume->set("view_distance", p_view);
	volume->set("lod_distance", WATER_LOD_DISTANCE);
	volume->set("bounds", planet_bounds(radius));
	volume->set("generate_collisions", false);
	volume->set("material", p_material);
	add_child(volume);
	volume->set_global_transform(terrain->get_global_transform());
	water.append(volume);
	UtilityFunctions::print("VOXEL water ", p_mode == 1 ? "sea" : "rivers", " on, view ", p_view);
}

// --voxel-save[=PATH]: what is dug or filled is kept in a database and comes back the next time. Saved on F5, on closing the window and after the dig test.
void LabVoxelGround::attach_stream(const PackedStringArray &p_args) {
	for (int i = 0; i < p_args.size(); i++) {
		const String arg = p_args[i];
		if (arg != "--voxel-save" && !arg.begins_with("--voxel-save=")) {
			continue;
		}
		if (!ClassDBSingleton::get_singleton()->class_exists("VoxelStreamSQLite")) {
			UtilityFunctions::print("VOXEL no VoxelStreamSQLite in this engine: edits are not kept");
			return;
		}
		String path = arg.begins_with("--voxel-save=") ? arg.trim_prefix("--voxel-save=") : String();
		if (path.is_empty()) {
			DirAccess::make_dir_recursive_absolute("user://voxel");
			path = ProjectSettings::get_singleton()->globalize_path(
					vformat("user://voxel/edits_%d_%d.sqlite", planet->get_settings()->get_world_seed(), (int64_t)(double)planet->get_settings()->get_radius()));
		}
		const Variant stream = ClassDBSingleton::get_singleton()->instantiate("VoxelStreamSQLite");
		((Object *)stream)->set("database_path", path);
		terrain->set("stream", stream);
		saving = true;
		UtilityFunctions::print("VOXEL edits are kept in ", path);
	}
}

void LabVoxelGround::save_edits() {
	if (saving) {
		terrain->call("save_modified_blocks");
		UtilityFunctions::print("VOXEL edits saved");
	}
}

void LabVoxelGround::_notification(int p_what) {
	if (p_what == NOTIFICATION_WM_CLOSE_REQUEST) {
		save_edits();
	}
}

// (task 101) The bakes run on worker threads: stop them and wait before the tree is taken down.
void LabVoxelGround::_exit_tree() {
	quitting = true;
	for (const int64_t task : { map_task, win_task }) {
		if (task >= 0) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		}
	}
}

void LabVoxelGround::switch_tiles_off() {
	// (only the tiles not seen before: a search of ~700 tiles cost a 29 ms frame every 20)
	const Array tiles = planet->get_surface()->get_tiles().values();
	for (int64_t i = 0; i < tiles.size(); i++) {
		Node *tile = Object::cast_to<Node>((Object *)tiles[i]);
		const int64_t id = tile->get_instance_id();
		if (tiles_off.has(id)) {
			continue;
		}
		tiles_off[id] = true;
		if (Node3D *ground = Object::cast_to<Node3D>((Object *)tile->get("ground_instance"))) {
			ground->set_visible(false);
		}
		const TypedArray<Node> bodies = tile->find_children("*", "CollisionObject3D", true, false);
		for (int64_t b = 0; b < bodies.size(); b++) {
			CollisionObject3D *body = Object::cast_to<CollisionObject3D>((Object *)bodies[b]);
			if (body->get_name() != StringName("Plants")) { // (the trunks, rocks and limbs stay solid: the voxels are only the ground)
				body->set_collision_layer(0);
			}
		}
	}
	if (tiles_off.size() > 4000) { // (tiles come and go: forget the old ones)
		tiles_off.clear();
	}
}

int64_t LabVoxelGround::tasks() const {
	Engine *engine_singletons = Engine::get_singleton();
	if (!engine_singletons->has_singleton("VoxelEngine")) {
		return 0;
	}
	const Dictionary stats = engine_singletons->get_singleton("VoxelEngine")->call("get_stats");
	int64_t total = 0;
	if (stats.has("tasks")) {
		const Dictionary queued = stats["tasks"];
		const Array kinds = queued.keys();
		for (int64_t i = 0; i < kinds.size(); i++) {
			total += (int64_t)queued[kinds[i]];
		}
	}
	return total;
}

void LabVoxelGround::wait_for_ground(double p_delta) {
	// (task 101) ready when most of the queue is done: the blocks load nearest first, so what is left is the far detail levels
	const int64_t left = tasks();
	const bool planet_done = (double)planet->call("get_load_fraction") >= 0.99;
	if (planet_done && planet_done_at < 0) {
		planet_done_at = ticks_ms();
	}
	// a time cap: LAB_VOXEL_CAP seconds after the planet's own loading is done the ground is ready as soon as the collision under the player is
	const bool capped = planet_done_at >= 0 && (double)(ticks_ms() - planet_done_at) / 1000.0 >= ready_cap;
	stable = (left <= (int64_t)(ready_left * (double)peak_tasks) && peak_tasks > 0 && planet_done) || capped ? stable + p_delta : 0.0;
	if (stable < 1.0) {
		return;
	}
	const Vector3 from = player->get_global_position() + Vector3(0, 60, 0);
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from, from + Vector3(0, -200, 0), 1);
	const Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(query);
	if (hit.is_empty()) {
		return;
	}
	ground_ready = true;
	lift_cover();
	if (planet->get_spawn_on_solid_ground()) { // (a swim check starts the player in the sea on purpose)
		player->set_global_position((Vector3)hit["position"] + Vector3(0, (real_t)0.05, 0));
	}
	player->set_process_mode(Node::PROCESS_MODE_INHERIT);
	UtilityFunctions::print(vformat("LOAD_VOXEL ground ready %.1f s after its loading screen came up (%d blocks at the peak)", (double)(ticks_ms() - cover_started) / 1000.0, peak_tasks));
	UtilityFunctions::print(vformat("VOXEL ground ready after %d ms (the process started): the player stands at %s", ticks_ms(), player->get_global_position().snapped(Vector3(1, 1, 1) * (real_t)0.1)));
}

// The loading screen: black and a percentage, over the lab's own, until the ground is there.
void LabVoxelGround::make_cover() {
	cover = memnew(CanvasLayer);
	cover->set_layer(100);
	ColorRect *rect = memnew(ColorRect);
	rect->set_color(Color(0, 0, 0));
	rect->set_anchors_preset(Control::PRESET_FULL_RECT);
	cover->add_child(rect);
	cover_label = memnew(Label);
	cover_label->set_anchors_preset(Control::PRESET_CENTER);
	cover_label->set_h_grow_direction(Control::GROW_DIRECTION_BOTH);
	cover_label->set_text("Generating the planet's ground...");
	cover_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	cover_started = ticks_ms();
	cover->add_child(cover_label);
	add_child(cover);
}

// (task 101) The percentage is the sum of real parts, each only ever growing: the planet's tiles (70 %), the voxel queue draining (20 %) and the colour map (10 %).
void LabVoxelGround::update_cover() {
	const int64_t queued = tasks();
	peak_tasks = MAX(peak_tasks, queued);
	const double planet_part = CLAMP((double)planet->call("get_load_fraction"), 0.0, 1.0);
	const double queue_part = peak_tasks == 0 || planet_part < 0.5 ? 0.0 : CLAMP((1.0 - (double)queued / (double)peak_tasks) / (1.0 - ready_left), 0.0, 1.0);
	queue_best = MAX(queue_best, queue_part);
	const double map_done = map_image.is_null() || map_task < 0 ? 1.0 : 0.0;
	shown = MAX(shown, MIN(0.7 * planet_part + 0.2 * queue_best + 0.1 * map_done, 0.99));
	const int64_t seconds = (ticks_ms() - cover_started) / 1000;
	if (seconds != last_pct_log) { // (the log shows how the percentage moves)
		last_pct_log = seconds;
		Object *made = generator;
		const int64_t blocks = made != nullptr && made->has_method("get_blocks_made") ? (int64_t)made->call("get_blocks_made") : -1;
		UtilityFunctions::print(vformat("LOAD_PCT %d s: %d %% (planet %.2f, queue %d of %d, best %.2f, map %s, blocks made %d)", seconds, (int64_t)(100.0 * shown), planet_part, queued, peak_tasks,
				queue_best, UtilityFunctions::str(map_done), blocks));
		if (seconds % 10 == 0 && Engine::get_singleton()->has_singleton("VoxelEngine")) {
			const Dictionary stats = Engine::get_singleton()->get_singleton("VoxelEngine")->call("get_stats");
			UtilityFunctions::print("LOAD_TASKS ", stats.get("tasks", Dictionary()));
		}
	}
	String text = vformat("Generating the planet's ground...  %d %%   %d:%02d", (int64_t)(100.0 * shown), seconds / 60, seconds % 60);
	text += vformat("\nVoxel terrain: %d blocks in the queue (most so far %d; it goes up and down while blocks hand over to meshing)", queued, peak_tasks);
	if (map_image.is_valid() && map_task >= 0) {
		text += vformat("\nColour map: %d px wide, baking %d s", map_image->get_width(), (ticks_ms() - map_started) / 1000);
	} else if (map_image.is_valid()) {
		text += "\nColour map: ready";
	}
	const String planet_text = planet->call("get_loading_text"); // (the planet's own stages, with their times)
	if (!planet_text.is_empty()) {
		text += String("\n\n") + planet_text;
	}
	cover_label->set_text(text);
}

void LabVoxelGround::lift_cover() {
	const Ref<Tween> fade = create_tween();
	for (int i = 0; i < cover->get_child_count(); i++) {
		if (CanvasItem *item = Object::cast_to<CanvasItem>(cover->get_child(i))) {
			fade->parallel()->tween_property(item, "modulate:a", 0.0, 0.8);
		}
	}
	fade->tween_callback(Callable(cover, "queue_free"));
}

// The near ground's scans (the tiles' own textures) and the switch for the lab's anchor globals.
void LabVoxelGround::give_scans() {
	ResourceLoader *loader = ResourceLoader::get_singleton();
	for (const char *scan : { "gravel", "red", "leaf" }) {
		for (const char *kind : { "c", "n" }) {
			material->set_shader_parameter(vformat("scan_%s_%s", scan, kind), loader->load(vformat("res://assets/textures/ground/scans/%s_%s.png", scan, kind)));
		}
	}
	for (const char *kind : { "c", "n" }) { // (the steep faces' slabs)
		material->set_shader_parameter(vformat("cliff_%s", kind), loader->load(vformat("res://assets/textures/ground/scans/cliff_%s.png", kind)));
	}
	material->set_shader_parameter("detail_on", true);
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--voxel-debug=")) {
			material->set_shader_parameter("debug_mode", args[i].trim_prefix("--voxel-debug=").to_int());
		}
	}
}

// G digs a hole where the camera looks, H fills one (a sphere of `dig_radius` m, up to 14 m away).
void LabVoxelGround::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> pressed = p_event;
	if (!ground_ready || pressed.is_null() || !pressed->is_pressed() || pressed->is_echo()) {
		return;
	}
	Camera3D *camera = get_viewport()->get_camera_3d();
	if (camera == nullptr) {
		return;
	}
	const Vector3 from = camera->get_global_position();
	const Vector3 ahead = -camera->get_global_basis().get_column(2);
	if (pressed->get_keycode() == KEY_F5) {
		save_edits();
	} else if (pressed->get_keycode() == KEY_G) {
		edit(from, ahead, false);
	} else if (pressed->get_keycode() == KEY_H) {
		edit(from, ahead, true);
	}
}

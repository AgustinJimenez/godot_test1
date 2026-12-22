// PlanetLab: the start and the command line.
#include "planet_lab_native.h"

#include "enemy_spawners_native.h"
#include "planet_chart_native.h"
#include "planet_clock_native.h"
#include "planet_map_ui_native.h"
#include "planet_menu_native.h"
#include "planet_scatter_script_native.h"
#include "planet_surface_script_native.h"
#include "planet_tile_native.h"
#include "universe_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

Ref<Script> lab_script(const char *p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}

double number(const String &p_arg, const char *p_prefix) {
	return p_arg.trim_prefix(p_prefix).to_float();
}

int64_t integer(const String &p_arg, const char *p_prefix) {
	return p_arg.trim_prefix(p_prefix).to_int();
}

} // namespace

PlanetLab::PlanetLab() {
	map_zoom = PlanetMap::get_max_zoom();
	map_layer = PlanetChart::ATLAS;
	fly_lowest = INFINITY;
}

void PlanetLab::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_planet_loaded", "started_ms"), &PlanetLab::on_planet_loaded);
	ClassDB::bind_method(D_METHOD("_save_shot_and_quit", "path"), &PlanetLab::save_shot_and_quit);
}

void PlanetLab::on_planet_loaded(int64_t p_started_ms) {
	PlanetSurface *surface = planet->get_surface();
	UtilityFunctions::print(vformat("LOADED after %d ms (%d tiles)", (int64_t)Time::get_singleton()->get_ticks_msec() - p_started_ms, surface->get_tiles().size()));
}

void PlanetLab::save_shot_and_quit(const String &p_path) {
	get_viewport()->get_texture()->get_image()->save_png(p_path);
	get_tree()->quit();
}

// `--universe=SEED [--systems=N] [--any]`: prints the star systems of that universe and quits.
bool PlanetLab::print_universe_table() {
	Ref<UniverseSettings> universe;
	universe.instantiate();
	bool asked = false;
	int64_t count = 5;
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		if (arg.begins_with("--universe=")) {
			universe->set_universe_seed(integer(arg, "--universe="));
			asked = true;
		} else if (arg.begins_with("--systems=")) {
			count = integer(arg, "--systems=");
		} else if (arg == "--any") {
			universe->set_sunlike_home(false);
		}
	}
	if (!asked) {
		return false;
	}
	const PackedStringArray lines = universe->table(count);
	for (int i = 0; i < lines.size(); i++) {
		UtilityFunctions::print(lines[i]);
	}
	UtilityFunctions::print(vformat("UNIVERSE_CHECK %s", universe->self_check() ? "PASS" : "FAIL"));
	get_tree()->quit();
	return true;
}

// The procedural surfaces are on by default for a person looking at the lab, not for the automatic pictures (`--shot`, compared with baselines made with the
// photographs): `--procedural` turns them on there, `--photos` turns them off anywhere.
void PlanetLab::procedural_by_default(const PackedStringArray &p_args) const {
	bool automatic = false;
	for (int i = 0; i < p_args.size(); i++) {
		automatic = automatic || p_args[i].begins_with("--shot");
	}
	if (p_args.has("--photos") || (automatic && !p_args.has("--procedural"))) {
		return;
	}
	OS::get_singleton()->set_environment("PLANET_PROCEDURAL_ALL", "1");
}

// The voxel ground follows the "Voxel ground" graphics setting (task 101); `--voxel` / `--no-voxel` still win.
bool PlanetLab::voxel_from_settings() const {
	Node *settings = graphics();
	if (settings == nullptr) {
		return true;
	}
	return (bool)settings->call("get_graphics_value", StringName("voxel_ground"));
}

bool PlanetLab::forest_walk_asked() const {
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--forest-walk")) {
			return true;
		}
	}
	return false;
}

bool PlanetLab::is_check_run(const PackedStringArray &p_args) const {
	for (int i = 0; i < p_args.size(); i++) {
		if (p_args[i].ends_with("-check") || p_args[i].contains("-check=")) {
			return true;
		}
	}
	return false;
}

// Trees and shrubs grow by default; `--no-trees` turns them off, to look at the ground.
void PlanetLab::trees_by_default(const PackedStringArray &p_args) const {
	PlanetScatter::set_trees_on(!p_args.has("--no-trees"));
	// TEMPORARY test: no fake trees (cards, far trees) and the full tree at every distance, to see what that costs; --fake-trees: the usual far forest
	PlanetScatter::set_fake_trees_on(p_args.has("--fake-trees"));
	PlanetScatter::set_full_trees_everywhere(!p_args.has("--fake-trees"));
	PlanetScatter::set_impostor_cards_on(p_args.has("--tree-cards"));
}

// Saves the planet, reads the save back and compares: the settings, the place and the clock.
void PlanetLab::check_saving() {
	const Dictionary before = planet->snapshot();
	bool ok = UniverseSave::save(planet, "_check");
	const Dictionary data = UniverseSave::load_data("_check");
	const Ref<PlanetSettings> settings = UniverseSave::settings_from(data);
	const Ref<PlanetSettings> mine = planet->get_settings();
	ok = ok && settings->get_world_seed() == mine->get_world_seed();
	ok = ok && Math::is_equal_approx((double)settings->get_radius(), (double)mine->get_radius());
	ok = ok && Math::is_equal_approx((double)settings->get_axial_tilt(), (double)mine->get_axial_tilt());
	ok = ok && settings->get_universe_seed() == mine->get_universe_seed();
	ok = ok && Math::is_equal_approx((double)settings->get_star_mass(), (double)mine->get_star_mass());
	ok = ok && Math::is_equal_approx((double)settings->get_insolation(), (double)mine->get_insolation());
	ok = ok && (int64_t)data.get("version", 0) == 3 && data.has("universe");
	const Dictionary state = data.get("state", Dictionary());
	const Array here = state.get("direction", Array::make(0, 0, 0));
	const Array was = before["direction"];
	for (int index = 0; index < 3; index++) {
		ok = ok && std::abs((double)here[index] - (double)was[index]) < 1.0e-6;
	}
	Ref<PlanetClock> clock;
	clock.instantiate();
	clock->restore(state.get("clock", Dictionary()));
	ok = ok && std::abs((double)clock->get_time() - (double)planet->get_clock()->get_time()) < 1.0e-3;
	ok = ok && UniverseSave::list().size() > 0;
	UniverseSave::delete_save("_check");
	UtilityFunctions::print(vformat("SAVE_CHECK %s", ok ? "PASS" : "FAIL"));
}

// A direction over open sea a few metres deep, near the planet's spawn.
Vector3 PlanetLab::find_sea(const Ref<PlanetNoise> &p_noise) const {
	const Vector3 spawn = p_noise->find_spawn();
	const Vector3 up(0, 1, 0);
	for (int index = 0; index < 4000; index++) {
		const double angle = (double)index * 2.399963;
		const double reach = 0.002 + 0.0000025 * (double)index;
		const Vector3 around = spawn.cross(up).normalized() * (real_t)std::cos(angle) + spawn.cross(spawn.cross(up)).normalized() * (real_t)std::sin(angle);
		const Vector3 dir = (spawn + around * (real_t)reach * (real_t)40.0).normalized();
		const double height = p_noise->height(dir.x, dir.y, dir.z);
		if (height < -4.0 && height > -14.0) {
			return dir;
		}
	}
	return spawn;
}

void PlanetLab::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	// no arguments (or LAB_PLAIN, for a picture of a plain open): the forest (LAB_DESERT: the dunes) at full ground detail
	double detail = user_args().is_empty() || OS::get_singleton()->has_environment("LAB_PLAIN") ? 3.0 : -1.0; // (per run, not saved)
	if (OS::get_singleton()->has_environment("LAB_GROUND")) {
		detail = OS::get_singleton()->get_environment("LAB_GROUND").to_float();
	}
	if (detail >= 0.0) {
		RenderingServer::get_singleton()->global_shader_parameter_set("ground_detail", detail);
	}
	bool report_run = drainage_check() || terrain_check();
	report_run = report_run || climate_check() || water_check();
	report_run = report_run || spawn_check();
	if (report_run || print_universe_table()) {
		return;
	}
	bool asked = PlanetMenu::get_pending().is_valid();
	const PackedStringArray args = user_args();
	procedural_by_default(args);
	trees_by_default(args);
	if (!asked && args.is_empty() && !UniverseStartMenu::get_requested() && OS::get_singleton()->has_environment("PLANET_NO_MENU")) {
		// no menu for now: the default planet (seed 1337, 20 km) on foot, with plants (PLANET_SCALE=0.1..1: a random-seed Earth that size instead)
		if (OS::get_singleton()->has_environment("PLANET_SCALE")) {
			const double scale = OS::get_singleton()->get_environment("PLANET_SCALE").to_float();
			PlanetMenu::set_pending(PlanetSettings::earth(CLAMP(scale, 0.02, 1.0)));
			PlanetMenu::get_pending()->set_world_seed(UtilityFunctions::randi() % 100000);
			PlanetMenu::get_pending()->vary(); // (an Earth-like world, but no two alike)
		} else {
			Ref<PlanetSettings> fresh;
			fresh.instantiate();
			PlanetMenu::set_pending(fresh);
		}
		PlanetMenu::get_pending()->set_plants_on(true); // (the game has plants, the other lab starts not)
		grounded = true;
		asked = true;
	}
	bool menu_first = UniverseStartMenu::get_requested() || args.is_empty();
	menu_first = menu_first || args.has("--start-menu");
	if (!asked && menu_first) {
		add_child(memnew(UniverseStartMenu)); // the saved planets and a new one, before anything is built
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--shot=")) {
				const String path = args[i].trim_prefix("--shot=");
				get_tree()->create_timer(1.0)->connect("timeout", Callable(this, "_save_shot_and_quit").bind(path));
			}
		}
		return;
	}
	Ref<PlanetSettings> settings;
	settings.instantiate();
	if (PlanetMenu::get_pending().is_valid()) { // a new planet asked for in the Planet page of the menu
		settings = PlanetMenu::get_pending();
		if (args.is_empty()) { // (chosen in the start menu of a plain Play: the game's own way, on foot, with plants)
			settings->set_plants_on(true);
			grounded = true;
		}
		PlanetMenu::set_pending(Ref<PlanetSettings>());
		restored_state = PlanetMenu::get_pending_state();
		PlanetMenu::set_pending_state(Dictionary());
	}
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		auto on = [&arg](const char *prefix) { return arg.begins_with(prefix); };
		if (arg == "--continue" || on("--world=")) {
			const String save_name = arg == "--continue" ? UniverseSave::latest() : arg.trim_prefix("--world=");
			const Dictionary data = UniverseSave::load_data(save_name);
			if (data.is_empty()) {
				UtilityFunctions::print(vformat("NO_SAVE '%s'", save_name));
			} else {
				settings = UniverseSave::settings_from(data);
				restored_state = data.get("state", Dictionary());
			}
		} else if (on("--save-as=")) {
			save_as = arg.trim_prefix("--save-as=");
		} else if (on("--radius=")) {
			settings->set_radius(number(arg, "--radius="));
		} else if (on("--seed=")) {
			settings->set_world_seed(integer(arg, "--seed="));
		} else if (on("--view-alt=")) {
			view_alt = number(arg, "--view-alt=");
		} else if (on("--dir=")) {
			const PackedStringArray parts = arg.trim_prefix("--dir=").split(",");
			start_dir = Vector3((real_t)parts[0].to_float(), (real_t)parts[1].to_float(), (real_t)parts[2].to_float()).normalized();
		} else if (on("--view-yaw=")) {
			view_yaw = number(arg, "--view-yaw=");
		} else if (on("--view-pitch=")) {
			view_pitch = number(arg, "--view-pitch=");
		} else if (on("--shot-frame=")) {
			shot_frame = integer(arg, "--shot-frame=");
		} else if (on("--shot=")) {
			shot = arg.trim_prefix("--shot=");
		} else if (on("--time-scale=")) {
			settings->set_time_scale(number(arg, "--time-scale="));
		} else if (on("--home=")) { // the home planet of a universe (add --any for any star)
			Ref<UniverseSettings> universe;
			universe.instantiate();
			universe->set_universe_seed(integer(arg, "--home="));
			universe->set_sunlike_home(!args.has("--any"));
			settings = universe->home_settings();
		} else if (on("--star-mass=")) {
			settings->set_star_mass(number(arg, "--star-mass="));
		} else if (on("--star-readability=")) {
			settings->set_star_readability(number(arg, "--star-readability="));
		} else if (on("--hour=")) {
			settings->set_start_hour(number(arg, "--hour="));
		} else if (on("--year=")) {
			settings->set_start_year(number(arg, "--year="));
		} else if (on("--map-layer=")) {
			map_layer = integer(arg, "--map-layer=");
		} else if (on("--map-zoom=")) {
			map_zoom = number(arg, "--map-zoom=");
		} else if (arg == "--show-map") {
			show_map = true;
		} else if (arg == "--look-sun") {
			look_sun = true;
		} else if (on("--insolation=")) {
			settings->set_insolation(number(arg, "--insolation="));
		} else if (arg == "--look-moon") {
			look_moon = true;
		} else if (on("--weather=")) {
			weather_name = arg.trim_prefix("--weather=").to_upper();
		} else if (on("--climb=")) {
			climb = number(arg, "--climb=");
		} else if (on("--hide=")) {
			hide = arg.trim_prefix("--hide=");
		} else if (arg == "--no-shadow") {
			no_shadow = true;
		} else if (arg == "--fps") {
			report_fps = true;
		} else if (arg == "--planet-page") {
			planet_page = true;
		} else if (arg == "--plants") {
			settings->set_plants_on(true);
		} else if (arg == "--animals") {
			settings->set_animals_on(true);
		} else if (arg == "--no-clouds") {
			no_clouds = true;
		} else if (on("--spawn-alt=")) {
			spawn_alt = number(arg, "--spawn-alt=");
		} else if (arg == "--grounded") {
			grounded = true;
		} else if (arg == "--voxel") {
			voxel = true;
			voxel_flag = true;
		} else if (arg == "--no-voxel") {
			voxel = false;
			voxel_flag = true;
		} else if (on("--patch=")) { // (the small forest lab: plants and trees only this many metres round the spawn, no voxel ground)
			OS::get_singleton()->set_environment("PLANET_PATCH", arg.trim_prefix("--patch="));
			if (!voxel_flag) {
				voxel = false;
				voxel_flag = true;
			}
		} else if (arg == "--earth") {
			const double es = OS::get_singleton()->get_environment("PLANET_SCALE").to_float(); // (0.1 is the game's size)
			settings = PlanetSettings::earth(es > 0.0 ? es : 1.0); // first: it replaces the rest
		} else if (on("--tile-cells=")) {
			settings->set_tile_cells(integer(arg, "--tile-cells="));
		} else if (on("--tile-max=")) {
			settings->set_tile_max(number(arg, "--tile-max="));
		} else if (on("--drainage=")) {
			settings->set_drainage_cells(integer(arg, "--drainage="));
		} else if (arg == "--map-layers") {
			map_layers = true;
		} else if (arg == "--map-check") {
			map_check = true;
		} else if (arg == "--sea") {
			settings->set_sea_on(true);
		} else if (arg == "--water") {
			settings->set_hydrology_on(true);
		} else if (arg == "--bare") {
			settings->set_plant_density(0.0);
		} else if (on("--ik-soak-log=")) {
			ik_soak_log = arg.trim_prefix("--ik-soak-log=");
		} else if (on("--ik-soak-only=")) {
			ik_soak_only = arg.trim_prefix("--ik-soak-only=");
		} else if (on("--ik-soak")) {
			ik_soak.instantiate();
			ik_soak->set_seconds(arg.contains("=") ? number(arg, "--ik-soak=") : 120.0);
		} else if (arg == "--walk-check") {
			walking = true;
		} else if (arg == "--swim-check") {
			swim_check = true;
			settings->set_sea_on(true);
		} else if (arg == "--fly-check") {
			walking = true;
			flying = true;
		} else if (arg == "--planet-check") {
			checking = true;
		}
	}
	planet = memnew(PlanetWorld);
	planet->set_map_first(args.has("--map-first")); // (else the world first)
	planet->set_start_in_desert(OS::get_singleton()->has_environment("LAB_DESERT")); // (plainly: the forest, else the dunes)
	planet->set_settings(settings);
	planet->set_restored(restored_state);
	add_child(planet);
	const int64_t started = (int64_t)Time::get_singleton()->get_ticks_msec();
	if (view_alt > 0.0) {
		Camera3D *camera = memnew(Camera3D);
		camera->set_far((double)settings->get_radius() * 4.0);
		camera->set_near(0.5);
		add_child(camera);
		camera->make_current();
		const Vector3 view_spawn = planet->start(camera, start_dir);
		Object *atmosphere = planet->get_atmosphere();
		atmosphere->set("clouds_hidden", no_clouds);
		Vector3 at = camera->get_global_position();
		at.y = (real_t)view_alt;
		camera->set_global_position(at);
		camera->set_rotation_degrees(Vector3((real_t)view_pitch, (real_t)view_yaw, 0.0f));
		planet->build_now(true);
		planet->update_now();
		if (look_sun) {
			planet->set_the_sun();
			camera->look_at(camera->get_global_position() + (Vector3)atmosphere->get("sun_direction") * 100.0f);
		}
		if (look_moon) {
			planet->set_the_sun();
			camera->look_at(camera->get_global_position() + (Vector3)atmosphere->get("moon_direction") * 100.0f);
		}
		UtilityFunctions::print(vformat("VIEW altitude %.0f m over %s", view_alt, view_spawn));
		return;
	}
	const Ref<PackedScene> player_scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<Player>(player_scene->instantiate());
	add_child(player);
	if (swim_check) {
		planet->set_spawn_on_solid_ground(false); // (the sea is the point)
		start_dir = find_sea(planet->get_noise());
	}
	// TEMPORARY (2026-11-14): spawn at the place of the last live log unless --dir says otherwise; `--no-temp-spawn` gives the normal spawn back.
	const bool temp_spawn = args.has("--temp-spawn") && start_dir == Vector3() && !swim_check && !args.has("--no-temp-spawn") && !is_check_run(args) && !forest_walk_asked();
	if (temp_spawn) {
		planet->set_spawn_on_solid_ground(false); // (the spot may be over the sea: the log was taken in free flight)
		start_dir = Vector3(0.0623f, 0.4287f, 0.9013f).normalized();
	}
	const Vector3 spawn = planet->start(player, start_dir, spawn_alt);
	temp_look = temp_spawn;
	Object(*planet->get_atmosphere()).set("clouds_hidden", no_clouds);
	const bool soaking = ik_soak.is_valid();
	// (walking is the default; `--free` starts in free flight, and the debug menu's toggle still flies)
	if (args.has("--free") && !(walking || checking || swim_check || climb > 0.0 || soaking)) {
		player->set_free_mode(true); // looking at the planet: fly (the debug menu's toggle follows)
		Object *hud = player->get_hud();
		Button *toggle = Object::cast_to<Button>((Object *)hud->get("free_mode_toggle"));
		toggle->set_pressed_no_signal(true);
	}
	planet->connect("loaded", Callable(this, "_on_planet_loaded").bind(started));
	// zombies and wild animals (task 107): on in ordinary play, off in the lab's automated checks and photographs; `--enemies` forces them on, `--no-enemies` off
	const bool plain_play = !(checking || walking || swim_check || climb > 0.0 || soaking || !shot.is_empty());
	if (args.has("--enemies") || (plain_play && !args.has("--no-enemies"))) {
		PlanetEnemies *enemies = memnew(PlanetEnemies);
		enemies->set("planet", planet);
		planet->add_child(enemies); // (it makes the zombie bodies now, during the loading screen, and starts spawning once the planet has loaded)
	}
	planet->build_now(!checking);
	PlanetSurface *surface = planet->get_surface();
	UtilityFunctions::print(vformat("PLANET radius %.0f m, max level %d, %d tiles in %d ms, spawn %s", settings->get_radius(), settings->max_level(), surface->get_tiles().size(),
			(int64_t)Time::get_singleton()->get_ticks_msec() - started, spawn));
	start_up = spawn;
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--view-yaw=")) { // (the walker turned that way: a picture of a place seen from the side)
			Vector3 rotation = player->get_rotation_degrees();
			rotation.y = (real_t)view_yaw;
			player->set_rotation_degrees(rotation);
		}
	}
	voxel_node = nullptr;
	if (voxel_flag ? voxel : voxel_from_settings()) {
		voxel_node = Object::cast_to<Node3D>((Object *)lab_script("res://tests/manual/voxel/lab_voxel_ground.gd")->call("attach", this, planet, player));
	}
	if (!save_as.is_empty()) {
		UtilityFunctions::print(vformat("SAVED %s %s", save_as, UniverseSave::save(planet, save_as)));
	}
	const Vector3 here = planet->planet_position().normalized();
	UtilityFunctions::print(vformat("LOCAL_HOUR %.2f year %.3f", planet->get_clock()->local_hour(here), planet->get_clock()->year_share()));
	if (checking) {
		check_saving();
		bool found = false;
		const TypedArray<Node> buttons = Object::cast_to<Node>(player->get_hud())->find_children("*", "Button", true, false);
		for (int64_t i = 0; i < buttons.size(); i++) {
			found = found || Object::cast_to<Button>((Object *)buttons[i])->get_text() == "Planet";
		}
		UtilityFunctions::print(vformat("MENU_PAGE %s", found ? "found" : "MISSING"));
	}
	int64_t colliders = 0;
	double nearest = INFINITY;
	const Array tiles = surface->get_tiles().values();
	for (int64_t i = 0; i < tiles.size(); i++) {
		PlanetTile *tile = Object::cast_to<PlanetTile>((Object *)tiles[i]);
		if (tile->get_has_collider()) {
			colliders++;
			nearest = MIN(nearest, (double)tile->get_global_position().length());
		}
	}
	UtilityFunctions::print(vformat("colliders=%d nearest tile centre %.1f m at %s", colliders, nearest, planet->get_frame()->get_origin_w()));
}

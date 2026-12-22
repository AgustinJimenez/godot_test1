// PlanetLab: every frame - the timed switches, the checks, the walks and the flights.
#include "planet_lab_native.h"

#include "flora_meshes_native.h"
#include "planet_surface_script_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_pan_gesture.hpp>
#include <godot_cpp/classes/kinematic_collision3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const int64_t FREE_DIR_SPAN = 150;

struct FreeDirCase {
	double yaw, pitch; // yaw step (degrees), pitch (degrees)
	const char *action;
};
const FreeDirCase FREE_DIR_CASES[] = { { 0.0, 0.0, "move_forward" }, { 90.0, 0.0, "move_forward" }, { 90.0, -40.0, "move_forward" }, { 90.0, 50.0, "move_forward" },
	{ 45.0, 0.0, "move_right" }, { 0.0, 0.0, "move_back" }, { 120.0, -70.0, "move_forward" }, { 0.0, 20.0, "move_left" }, { 0.0, 0.0, "jump" }, { 0.0, -30.0, "crouch" } };

PackedStringArray user_args() {
	return OS::get_singleton()->get_cmdline_user_args();
}

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

String env(const char *p_name) {
	return OS::get_singleton()->get_environment(p_name);
}

bool has_env(const char *p_name) {
	return OS::get_singleton()->has_environment(p_name);
}

Vector3 anchor_of(const Ref<PlanetFrame> &p_frame) {
	const PackedFloat64Array anchor = p_frame->get_anchor();
	return Vector3((real_t)anchor[0], (real_t)anchor[1], (real_t)anchor[2]);
}

Vector3 snapped_vector(const Vector3 &p_value) {
	return p_value.snapped(Vector3(1, 1, 1) * 0.01f);
}

} // namespace

void PlanetLab::_process(double p_delta) {
	const PackedStringArray args = user_args();
	for (int i = 0; i < args.size(); i++) { // `--loading-shot=PATH`: a picture of the black loading screen 27 s into the run
		if (args[i].begins_with("--loading-shot=") && planet != nullptr && planet->get_loading() && ticks_ms() > 27000 && !loading_shot_done) {
			loading_shot_done = true;
			get_viewport()->get_texture()->get_image()->save_png(args[i].trim_prefix("--loading-shot="));
		}
	}
	if (frame >= 1000 && frame % 120 == 0 && frame < 1400 && args.has("--gpu-passes")) { // per-pass GPU times, if the renderer exposes them
		RenderingDevice *device = RenderingServer::get_singleton()->get_rendering_device();
		if (device != nullptr) {
			const int64_t count = device->get_captured_timestamps_count();
			String line = vformat("GPU_PASSES count=%d:", count);
			for (int64_t index = 0; index < count; index++) {
				line += vformat(" [%s %.2f]", device->get_captured_timestamp_name(index), (double)device->get_captured_timestamp_gpu_time(index) / 1.0e6);
			}
			UtilityFunctions::print(line);
		}
	}
	if (frame >= 800 && !perf_shown && args.has("--perf-overlay") && player != nullptr) { // the detailed performance lines on the HUD
		perf_shown = true;
		player->get_hud()->call("_on_perf_detail_toggled", true);
	}
	if (frame == 700) { // the loading screen is over
		worst_frame = 0.0;
		slow_frames = 0;
	}
	worst_frame = MAX(worst_frame, p_delta);
	if (p_delta > 0.033) {
		slow_frames++;
	}
}

// `--map-check`: opens the map and sends it a wheel turn, a pinch, two fingers, and the + key, and prints the zoom after each.
void PlanetLab::map_check_step() {
	Object *map = planet->get_map();
	Input *input = Input::get_singleton();
	if (frame == 200) {
		map->call("toggle");
		map->call("show_zoom", 1.0);
	} else if (frame == 210) {
		Ref<InputEventMouseButton> wheel;
		wheel.instantiate();
		wheel->set_button_index(MOUSE_BUTTON_WHEEL_UP);
		wheel->set_pressed(true);
		wheel->set_position(Vector2(400, 300));
		input->parse_input_event(wheel);
	} else if (frame == 220) {
		Ref<InputEventMagnifyGesture> pinch;
		pinch.instantiate();
		pinch->set_factor(1.4);
		pinch->set_position(Vector2(400, 300));
		input->parse_input_event(pinch);
	} else if (frame == 230) {
		Ref<InputEventPanGesture> pan;
		pan.instantiate();
		pan->set_delta(Vector2(0.0f, -2.0f));
		input->parse_input_event(pan);
	} else if (frame == 240) {
		Ref<InputEventKey> plus;
		plus.instantiate();
		plus->set_physical_keycode(KEY_EQUAL);
		plus->set_pressed(true);
		input->parse_input_event(plus);
	} else if (frame == 250) {
		UtilityFunctions::print("MAP_CHECK zoom after wheel, pinch, pan, plus: ", map->get("_zoom"));
		get_tree()->quit();
	}
	if (frame == 205 || frame == 215 || frame == 225 || frame == 235 || frame == 245) {
		UtilityFunctions::print(vformat("MAP_ZOOM frame %d zoom %.3f", frame, map->get("_zoom")));
	}
}

void PlanetLab::_physics_process(double p_delta) {
	if (voxel_node != nullptr && !(bool)voxel_node->get("ground_ready")) {
		return; // (the checks count frames: they start once the voxel ground is there)
	}
	if (planet == nullptr) {
		return; // (a report run or the start menu)
	}
	frame++;
	const PackedStringArray args = user_args();
	if (frame == 2 && has_env("LAB_FADE_OLD")) { // the old fade (the leaf cards ignoring it), to compare
		FloraMeshes::material()->set_shader_parameter("range_fade_dither", 0.0);
	}
	fly_step(p_delta);
	pop_step();
	if (frame == 3300 && args.has("--frustum-census")) {
		frustum_census();
	}
	sway_step();
	turf_step();
	guard_step();
	forest_step();
	if (map_layers && frame >= 600 && (frame - 600) % 400 == 0) {
		const int64_t which = (frame - 600) / 400;
		if (which < 8) {
			Ref<InputEventKey> key;
			key.instantiate();
			key->set_physical_keycode((Key)(KEY_2 + which));
			key->set_pressed(true);
			UtilityFunctions::print("MAP_LAYERS frame ", frame, " key ", which + 2, " at ", ticks_ms(), " ms");
			Input::get_singleton()->parse_input_event(key);
		} else {
			UtilityFunctions::print("MAP_LAYERS end at ", ticks_ms(), " ms");
			get_tree()->quit();
		}
	}
	if (frame == 30) {
		if (args.has("--fixed-exposure")) { // (pictures to compare: auto exposure adapts over the frames elapsed; the saved settings are not touched)
			set_graphics_in_memory("auto_exposure", false);
			graphics()->call("apply");
		}
		for (int i = 0; i < args.size(); i++) { // --tonemapper=N: 0 linear, 1 reinhard, 2 filmic, 3 aces, 4 agx (in memory only)
			if (args[i].begins_with("--tonemapper=")) {
				set_graphics_in_memory("tone_mapper", args[i].trim_prefix("--tonemapper=").to_int());
			}
		}
		if (args.has("--ssao")) {
			set_graphics_in_memory("ssao", true);
			graphics()->call("apply");
		}
		if (args.has("--cloud-shadows")) {
			set_graphics_in_memory("cloud_shadows", true);
		}
	}
	if (frame == 200 && player != nullptr && temp_look) { // 50 m up in free flight, looking where the last log says (yaw 150.7, pitch -41.5)
		player->set_free_mode(true);
		Vector3 at = player->get_global_position();
		at.y += 48.0f;
		player->set_global_position(at);
		player->_look_pitch = Math::deg_to_rad(-41.5);
		Vector3 arm = player->third_person_arm->get_rotation();
		arm.x = (real_t)player->_look_pitch;
		player->third_person_arm->set_rotation(arm);
		player->_apply_yaw(Math::deg_to_rad(150.7));
	}
	if (frame == 200 && player != nullptr) {
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--pose=")) { // alt,pitch,yaw: the player lifted that many metres in free flight, looking that way
				const PackedFloat64Array pose = args[i].trim_prefix("--pose=").split_floats(",");
				player->set_free_mode(true);
				Vector3 at = player->get_global_position();
				at.y = (real_t)(at.y + pose[0]);
				player->set_global_position(at);
				player->_look_pitch = Math::deg_to_rad(pose.size() > 1 ? (double)pose[1] : 0.0);
				Vector3 arm = player->third_person_arm->get_rotation();
				arm.x = (real_t)player->_look_pitch;
				player->third_person_arm->set_rotation(arm);
				player->_apply_yaw(Math::deg_to_rad(pose.size() > 2 ? (double)pose[2] : 0.0));
			}
			if (args[i].begins_with("--walk=")) { // metres: the player moved that far the way it looks (level; after --pose)
				Vector3 ahead = -player->get_global_transform().basis.get_column(2);
				ahead.y = 0.0f;
				player->set_global_position(player->get_global_position() + ahead.normalized() * (real_t)args[i].trim_prefix("--walk=").to_float());
			}
		}
	}
	if (frame == 250 && player != nullptr) {
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--height-line=")) { // yaw,metres,step: the planet's exact ground height over the sea level along a line from the player
				height_line(args[i].trim_prefix("--height-line=").split_floats(","));
			}
		}
	}
	if (frame == shot_frame - 5 && player != nullptr && args.has("--verbose-check")) {
		Object *atmosphere = planet->get_atmosphere();
		const Ref<Environment> environment = atmosphere->get("environment");
		UtilityFunctions::print(vformat("AIR_STATE altitude %.0f m underwater %s fog density %.5f colour %s sky_affect %.2f sun_scatter %.2f volumetric %s (%.4f) camera %s", planet->altitude(),
				atmosphere->get("underwater"), environment->get_fog_density(), environment->get_fog_light_color(), environment->get_fog_sky_affect(), environment->get_fog_sun_scatter(),
				environment->is_volumetric_fog_enabled(), environment->get_volumetric_fog_density(), get_viewport()->get_camera_3d()->get_global_position()));
		const Vector3 sun_to = atmosphere->get("sun_direction");
		UtilityFunctions::print(vformat("SUN_YAW %.0f elevation %.0f", Math::rad_to_deg(std::atan2(-(double)sun_to.x, -(double)sun_to.z)),
				Math::rad_to_deg(std::asin(CLAMP((double)sun_to.y, -1.0, 1.0))))); // (the yaw for --pose that looks toward the star)
		Object *sun = atmosphere->get("sun");
		UtilityFunctions::print(vformat("LIGHT_STATE tonemap %d exposure %.2f white %.2f ambient energy %.2f sky share %.2f sun energy %.2f colour %s glow %s ssao %s ssil %s sdfgi %s adjust %s bg energy %.2f",
				(int64_t)environment->get_tonemapper(), environment->get_tonemap_exposure(), environment->get_tonemap_white(), environment->get_ambient_light_energy(),
				environment->get_ambient_light_sky_contribution(), sun->get("light_energy"), sun->get("light_color"), environment->is_glow_enabled(), environment->is_ssao_enabled(),
				environment->is_ssil_enabled(), environment->is_sdfgi_enabled(), environment->is_adjustment_enabled(), environment->get_bg_energy_multiplier()));
	}
	if (args.has("--free-dir-check")) {
		free_dir_step();
		return;
	}
	if (map_check) {
		map_check_step();
		return;
	}
	if (swim_check && frame == 300) {
		const double level = planet->water_at_world(player->get_global_position());
		Object *swim = planet->get_swim();
		const bool afloat = swim != nullptr && (bool)swim->get("swimming");
		const double y = player->get_global_position().y;
		UtilityFunctions::print(vformat("SWIM_CHECK %s swimming=%s water_y=%.2f player_y=%.2f", afloat && std::abs(y - level) < 2.5 ? "PASS" : "FAIL", afloat, level, y));
		get_tree()->quit();
	}
	if (ik_soak.is_valid() && player != nullptr) {
		ik_soak_step();
		return;
	}
	if (walking && player != nullptr) {
		walk_step();
		if (args.has("--tris") && frame == shot_frame - 1) {
			print_triangle_groups();
		}
		if (!shot.is_empty() && frame == shot_frame) { // (a picture of a walk, LAB_PLAIN for the sand)
			get_viewport()->get_texture()->get_image()->save_png(shot);
			get_tree()->quit();
		}
		return;
	}
	timed_tests();
	if (checking && player != nullptr) {
		planet_check_step();
	}
}

// The one-off measurements and pictures, each at its frame.
void PlanetLab::timed_tests() {
	const PackedStringArray args = user_args();
	RenderingServer *server = RenderingServer::get_singleton();
	const RID viewport = get_viewport()->get_viewport_rid();
	if (!weather_name.is_empty() && frame == 30) {
		const int64_t state = Array::make("CLEAR", "CLOUDY", "RAIN", "STORM", "FOG", "SNOW").find(weather_name.to_upper());
		if (state >= 0) {
			planet->set_weather_override(state);
			Object(*planet->get_weather()).call("snap", state);
		}
	}
	if (report_fps && frame % 60 == 0) { // no cap, to see what the frames cost
		DisplayServer::get_singleton()->window_set_vsync_mode(DisplayServer::VSYNC_DISABLED);
		Engine::get_singleton()->set_max_fps(0);
	}
	if (climb > 0.0 && frame == 600 && player != nullptr) {
		player->set_process_mode(Node::PROCESS_MODE_DISABLED);
		Vector3 at = player->get_global_position();
		at.y = (real_t)(at.y + climb);
		player->set_global_position(at);
		Vector3 head = player->head->get_rotation();
		head.x = -1.0f; // look down
		player->head->set_rotation(head);
	}
	if (frame == 3200 && args.has("--probe") && probe_frame < 0 && player != nullptr) { // (a test: start the probe by itself)
		player->set_process_mode(Node::PROCESS_MODE_DISABLED); // (frozen: the walker settles for a long while)
		player->get_hud()->call("_on_perf_detail_toggled", true);
		probe_start();
	}
	if (frame >= 2400 && frame < 3400 && args.has("--gpu-trace")) { // (a test: the GPU time of every frame, to look for a rhythm)
		if (frame == 2400) {
			player->get_hud()->call("_on_perf_detail_toggled", true);
		}
		UtilityFunctions::print(vformat("GPUTRACE %d %.2f %.2f", frame, server->viewport_get_measured_render_time_gpu(viewport), get_process_delta_time() * 1000.0));
		if (frame % 20 == 0) {
			UtilityFunctions::print(vformat("GPUKINDS %d %s", frame, kind_triangles()));
			const Dictionary passes = player->get_hud()->get("_gpu_passes");
			String line = vformat("GPUPASSES %d", frame);
			for (const char *wanted : { "Render Opaque Pass", "Render Depth Pre-Pass", "Render Directional/Spot Shadows", "Render 3D Transparent Pass" }) {
				const Array names = passes.keys();
				for (int64_t i = 0; i < names.size(); i++) {
					if (String(names[i]).begins_with(String(wanted).left(18))) {
						line += vformat(" %s=%.1f", String(names[i]).left(14), passes[names[i]]);
					}
				}
			}
			UtilityFunctions::print(line, " tris=", server->viewport_get_render_info(viewport, RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), " calls=",
					server->viewport_get_render_info(viewport, RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME));
		}
		if (frame == 3399) {
			get_tree()->quit();
		}
	}
	if (has_env("LAB_TONE_PAIR")) { // (a test: the same view with our filmic tone mapper and with AgX values, two pictures)
		const String prefix = env("LAB_TONE_PAIR");
		if (frame == 2650) {
			get_viewport()->get_texture()->get_image()->save_png(prefix + String("_filmic.png"));
		}
		if (frame == 2651) {
			const Ref<Environment> environment = Object(*planet->get_atmosphere()).get("environment");
			const PackedStringArray parts = env("LAB_TONE").split(","); // "4,1.12,1.32": mapper, exposure, AgX contrast
			environment->set_tonemapper((Environment::ToneMapper)parts[0].to_int());
			environment->set_tonemap_exposure(parts[1].to_float());
			environment->set("tonemap_agx_contrast", parts[2].to_float());
			set_graphics_in_memory("tone_mapper", parts[0].to_int()); // (the atmosphere re-applies the mapper from it)
		}
		if (frame == 2750) {
			get_viewport()->get_texture()->get_image()->save_png(prefix + String("_agx.png"));
			get_tree()->quit();
		}
	}
	if (has_env("LAB_SHADOW_TEST") && frame >= 2400) { // (a test: what the shadow filter and the shadow map size cost, 80 frames each, the last 40 kept)
		const int configs[7][2] = { { 3, 4096 }, { 1, 4096 }, { 5, 4096 }, { 3, 2048 }, { 3, 8192 }, { 0, 4096 }, { 3, 4096 } };
		const int64_t index = (frame - 2400) / 80;
		const int64_t local = (frame - 2400) % 80;
		if (index >= 7) {
			get_tree()->quit();
		} else {
			if (local == 0) {
				server->directional_soft_shadow_filter_set_quality((RenderingServer::ShadowQuality)configs[index][0]);
				server->directional_shadow_atlas_set_size(configs[index][1], true);
				if (index == 0) {
					player->get_hud()->call("_on_perf_detail_toggled", true);
				}
				probe_samples.clear();
			}
			if (local >= 40) {
				probe_samples.append(server->viewport_get_measured_render_time_gpu(viewport));
			}
			if (local == 79) {
				double total = 0.0;
				for (int64_t i = 0; i < probe_samples.size(); i++) {
					total += (double)probe_samples[i];
				}
				UtilityFunctions::print(vformat("SHADOW_TEST filter=%d atlas=%d gpu=%.2f", configs[index][0], configs[index][1], total / MAX((double)probe_samples.size(), 1.0)));
			}
		}
	}
	if (frame == 700 && args.has("--tree-lods")) { // (a test: triangles of the trees at lod 0..5, and the far mesh)
		Object *registry = planet->get_noise()->get("species");
		const Array species = registry->get("species");
		int64_t shown = 0;
		for (int64_t i = 0; i < species.size(); i++) {
			Object *one = species[i];
			if (!(bool)one->call("is_tree") || shown >= 12) {
				continue;
			}
			shown++;
			Array counts;
			for (int lod = 0; lod < 6; lod++) {
				counts.append(mesh_triangles(registry->call("mesh", (int64_t)one->get("id"), 0, true, lod)));
			}
			UtilityFunctions::print(vformat("TREE_LODS id=%d form=%s lod0..5 = %s far=%d", (int64_t)one->get("id"), UtilityFunctions::str(one->get("form")), UtilityFunctions::str(counts),
					mesh_triangles(registry->call("far_mesh", (int64_t)one->get("id"), 0))));
		}
		get_tree()->quit();
	}
	if (frame == 700 && args.has("--plant-lods")) { // (a test: triangles of each small plant species at lod 0..3)
		Object *registry = planet->get_noise()->get("species");
		const Array species = registry->get("species");
		Array totals = Array::make(0, 0, 0, 0);
		PackedStringArray lines;
		for (int64_t i = 0; i < species.size(); i++) {
			Object *one = species[i];
			if ((bool)one->call("is_tree")) {
				continue;
			}
			Array counts;
			for (int lod = 0; lod < 4; lod++) {
				const Ref<Mesh> mesh = registry->call("mesh", (int64_t)one->get("id"), 0, true, lod);
				counts.append(mesh_triangles(mesh));
				totals[lod] = (int64_t)totals[lod] + (int64_t)counts[lod];
			}
			const Ref<Mesh> full = registry->call("mesh", (int64_t)one->get("id"), 0, true, 0);
			lines.push_back(vformat("PLANT_LODS id=%d layer=%d form=%s h=%.2f tris lod0..3 = %s", (int64_t)one->get("id"), (int64_t)one->call("layer"), UtilityFunctions::str(one->get("form")),
					full->get_aabb().size.y, UtilityFunctions::str(counts)));
		}
		for (int i = 0; i < lines.size(); i++) {
			UtilityFunctions::print(lines[i]);
		}
		UtilityFunctions::print("PLANT_LODS totals ", totals);
		get_tree()->quit();
	}
	if (has_env("LAB_LOD_PAIR")) { // (a test: the same view before and after the small plants get automatic mesh levels, two pictures)
		const String prefix = env("LAB_LOD_PAIR");
		if (frame == 3100) {
			player->set_process_mode(Node::PROCESS_MODE_DISABLED); // (the walker still settles for a long while: freeze it, the view must not move)
			player->get_hud()->call("_on_perf_detail_toggled", true);
		}
		if (frame == 3140) {
			if (has_env("LAB_SPLIT")) {
				probe_tree_split(env("LAB_SPLIT").to_float(), false);
			} else {
				grass_steps_old(true);
			}
		}
		if (frame == 3200) {
			get_viewport()->get_texture()->get_image()->save_png(prefix + String("_before.png"));
		}
		if (frame == 3201) {
			if (has_env("LAB_SPLIT")) {
				probe_tree_split(env("LAB_SPLIT").to_float(), true);
			} else {
				grass_steps_old(false);
			}
		}
		if (frame == 3300) {
			get_viewport()->get_texture()->get_image()->save_png(prefix + String("_after.png"));
			get_tree()->quit();
		}
	}
	if (has_env("LAB_TINY_LOD") && frame >= 2000 && frame % 60 == 0) { // (a test: the small plants with automatic mesh levels of detail, for a picture)
		probe_lods("tiny", true);
	}
	if (probe_frame >= 0) {
		probe_step();
	}
	if (!hide.is_empty() && frame % 60 == 0) {
		hide_kind();
	}
	if (no_shadow && frame % 60 == 0) {
		Object *sun = Object(*planet->get_atmosphere()).get("sun");
		sun->set("shadow_enabled", false);
	}
	if (report_fps && frame == 900) {
		print_triangle_groups();
	}
	if (report_fps && frame % 300 == 0) {
		const RenderingServer::ViewportRenderInfoType visible = RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE;
		const int64_t calls = server->viewport_get_render_info(viewport, visible, RenderingServer::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME);
		const int64_t prims = server->viewport_get_render_info(viewport, visible, RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME);
		Performance *performance = Performance::get_singleton();
		const double cpu = performance->get_monitor(Performance::TIME_PROCESS) * 1000.0;
		server->viewport_set_measure_render_time(viewport, true);
		UtilityFunctions::print(vformat("FPS frame=%d fps=%d alt=%d tiles=%d draw_calls=%d primitives=%d process_ms=%.1f render_cpu_ms=%.1f render_gpu_ms=%.1f mem_mb=%.0f video_mb=%.0f", frame,
				Engine::get_singleton()->get_frames_per_second(), planet->altitude(), planet->get_surface()->get_tiles().size(), calls, prims, cpu, server->viewport_get_measured_render_time_cpu(viewport),
				server->viewport_get_measured_render_time_gpu(viewport), performance->get_monitor(Performance::MEMORY_STATIC) / 1048576.0,
				performance->get_monitor(Performance::RENDER_VIDEO_MEM_USED) / 1048576.0));
		UtilityFunctions::print("PLANT_COLLIDERS ", plant_shapes(planet->get_surface()));
		UtilityFunctions::print(vformat("HITCH worst_frame=%.1f ms, frames over 33 ms: %d", worst_frame * 1000.0, slow_frames));
		worst_frame = 0.0;
		slow_frames = 0;
	}
	if (planet_page && frame == 30) {
		Object *hud = player->get_hud();
		Object *overlay = hud->get("debug_overlay");
		overlay->call("show");
		const TypedArray<Node> buttons = Object::cast_to<Node>(hud)->find_children("*", "Button", true, false);
		for (int64_t i = 0; i < buttons.size(); i++) {
			Button *button = Object::cast_to<Button>((Object *)buttons[i]);
			if (button->get_text() == "Planet") {
				button->emit_signal("pressed");
			}
		}
	}
	for (int i = 0; i < args.size(); i++) { // --close-map=N closes the map at frame N (map first)
		if (args[i].begins_with("--close-map=") && frame == args[i].trim_prefix("--close-map=").to_int()) {
			Object(*planet->get_map()).call("toggle");
		}
	}
	if (show_map && frame == 30) {
		Object *map = planet->get_map();
		map->call("show_zoom", map_zoom);
		map->call("show_globe", args.has("--map-globe"));
		map->call("select_layer", map_layer);
	}
	if (!shot.is_empty() && frame == shot_frame) {
		int64_t animals = 0;
		const TypedArray<Node> children = Object::cast_to<Node>(planet->get_fauna())->get_children();
		for (int64_t i = 0; i < children.size(); i++) {
			if (Object::cast_to<Node3D>((Object *)children[i])->is_visible()) {
				animals++;
			}
		}
		UtilityFunctions::print(vformat("ANIMALS visible: %d", animals));
		get_viewport()->get_texture()->get_image()->save_png(shot);
		get_tree()->quit();
	}
}

// --planet-check: let the player land, then walk 60 m at a time along the world's +X, building as we go.
void PlanetLab::planet_check_step() {
	const bool verbose = user_args().has("--verbose-check");
	if (frame < 60) {
		return;
	}
	settle++;
	if (!placed && settle == 10) { // the new colliders are in: stand on the ground there
		if (verbose) {
			double near = INFINITY;
			int64_t count = 0;
			const Array tiles = planet->get_surface()->get_tiles().values();
			for (int64_t i = 0; i < tiles.size(); i++) {
				PlanetTile *tile = Object::cast_to<PlanetTile>((Object *)tiles[i]);
				if (tile->get_has_collider()) {
					count++;
					near = MIN(near, (double)(tile->get_global_position() - player->get_global_position()).length());
				}
			}
			UtilityFunctions::print(vformat("  placing: colliders=%d nearest=%.1f m ray_y=%.2f player=%s", count, near, ground_y(), player->get_global_position()));
		}
		Vector3 at = player->get_global_position();
		at.y = (real_t)(ground_y() + 1.0);
		player->set_global_position(at);
		player->set_velocity(Vector3());
		placed = true;
	}
	if (settle < 30) {
		return;
	}
	// how far the player is above the planet's ground by the noise itself (not by physics): near 0 when the frame, the tiles and the colliders all agree
	const Vector3 at = planet->planet_position().normalized();
	const double above = planet->altitude() - planet->get_noise()->height(at.x, at.y, at.z);
	worst_height = MAX(worst_height, std::abs(above));
	if (!player->is_on_floor()) {
		floor_misses++;
	}
	if (verbose) {
		UtilityFunctions::print(vformat("step %d y=%.2f vy=%.2f floor=%s alt=%.1f", step, player->get_global_position().y, player->get_velocity().y, player->is_on_floor(), planet->altitude()));
	}
	if (step >= 40) {
		const double up_error = Math::rad_to_deg((double)player->get_global_basis().get_column(1).angle_to(Vector3(0, 1, 0)));
		const double altitude = planet->altitude();
		const String verdict = worst_height < 3.0 ? "PASS" : "FAIL";
		UtilityFunctions::print(vformat("PLANET_CHECK %s steps=%d walked=%.0f m rebases=%d tiles=%d off_floor=%d", verdict, step, walked, planet->get_rebases(), planet->get_surface()->get_tiles().size(),
				floor_misses));
		UtilityFunctions::print(vformat("  worst_gap=%.2f m world_pos=%.0f up_error=%.2f deg altitude=%.1f m", worst_height, player->get_global_position().length(), up_error, altitude));
		get_tree()->quit();
		return;
	}
	settle = 0;
	step++;
	const Vector3 stride(59.3f, 0.0f, 0.41f); // not on a tile seam (a ray can slip through)
	player->set_global_position(player->get_global_position() + stride);
	walked += stride.length();
	Vector3 lifted = player->get_global_position();
	lifted.y += 60.0f;
	player->set_global_position(lifted);
	planet->update_now();
	planet->build_now();
	placed = false;
}

// The world height of the ground under the player, by asking physics (trunks are skipped).
double PlanetLab::ground_y() {
	const Vector3 up(0, 1, 0);
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(player->get_global_position() + up * 100.0f, player->get_global_position() - up * 200.0f, 1);
	TypedArray<RID> skipped;
	for (int attempt = 0; attempt < 12; attempt++) {
		query->set_exclude(skipped);
		const Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(query);
		if (hit.is_empty()) {
			return player->get_global_position().y;
		}
		Node *body = Object::cast_to<Node>((Object *)hit["collider"]);
		if (String(body->get_name()) != "Plants") {
			return ((Vector3)hit["position"]).y;
		}
		skipped.append(hit["rid"]);
	}
	return player->get_global_position().y;
}

// The Foot IK soak (PlanetIKSoak): after a minute for the ground to settle the player is driven through a script of moves, then the audit's summary is printed.
void PlanetLab::ik_soak_step() {
	const Ref<PlanetIKSoak> &soak = ik_soak;
	if (frame == 60) {
		soak->set_only(ik_soak_only);
		if (!soak->start(player, planet, ik_soak_log)) {
			get_tree()->quit();
			return;
		}
		soak->mark_start();
	}
	if (frame > 60) {
		soak->drive(frame);
	}
	if (soak->finished()) {
		soak->summary();
		get_tree()->quit();
	}
}

// Holds the player's forward and sprint keys and watches how the walk goes (real physics, the real player: the planet turns under it every 80 m).
void PlanetLab::walk_step() {
	const PackedStringArray args = user_args();
	Input *input = Input::get_singleton();
	// --walk-from=N: the walk/flight starts at frame N (for a video); --fly-height=M: the flight holds M metres over the ground
	int64_t from = 60;
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--walk-from=")) {
			from = args[i].trim_prefix("--walk-from=").to_int();
		}
	}
	if (frame == from) {
		input->action_press("move_forward");
		input->action_press("sprint");
		if (flying) {
			player->set_free_mode(true);
			player->free_mode_speed = 100.0;
			for (int i = 0; i < args.size(); i++) {
				if (args[i].begins_with("--fly-speed=")) { // metres a second (the sprint doubles it)
					player->free_mode_speed = args[i].trim_prefix("--fly-speed=").to_float();
				}
			}
			for (int i = 0; i < args.size(); i++) {
				if (args[i].begins_with("--fly-height=")) {
					player->free_mode_min_height = args[i].trim_prefix("--fly-height=").to_float();
				}
			}
			input->action_press(args.has("--fly-up") ? StringName("jump") : StringName("crouch")); // dive: the flight must hold off the ground
		}
		walk_start = planet->planet_position();
	}
	if (frame <= from) {
		return;
	}
	if (args.has("--flora-log") && frame % 60 == 0) { // how many tiles have plants (a drop between lines = trees vanishing)
		int64_t with_plants = 0;
		int64_t nodes = 0;
		const Array tiles = planet->get_surface()->get_tiles().values();
		for (int64_t i = 0; i < tiles.size(); i++) {
			PlanetTile *tile = Object::cast_to<PlanetTile>((Object *)tiles[i]);
			Node *holder = Object::cast_to<Node>((Object *)tile->get("plant_holder"));
			if (holder != nullptr) {
				with_plants++;
				nodes += holder->get_child_count();
			}
		}
		UtilityFunctions::print(vformat("FLORA frame=%d tiles=%d with_plants=%d plant_nodes=%d fps=%d", frame, planet->get_surface()->get_tiles().size(), with_plants, nodes,
				Engine::get_singleton()->get_frames_per_second()));
		UtilityFunctions::print("FLORA_KEEPUP ", planet->get_surface()->flora_report());
	}
	if (player->is_on_floor()) {
		walk_floor++;
	}
	if (args.has("--verbose-check") && frame % 60 == 0) {
		String touching;
		for (int index = 0; index < player->get_slide_collision_count(); index++) {
			const Ref<KinematicCollision3D> hit = player->get_slide_collision(index);
			touching += vformat(" %s n=%s", Object::cast_to<Node>(hit->get_collider())->get_name(), snapped_vector(hit->get_normal()));
		}
		UtilityFunctions::print(vformat("walk %d: pos %s floor %s%s", frame, snapped_vector(player->get_global_position()), player->is_on_floor(), touching));
	}
	// a tree or a rock in the way: sidestep it (left, then right, jumping), like a person would
	if (frame % 120 == 0) {
		const Vector3 here = planet->planet_position();
		stuck = here.distance_to(last_here) < 1.5f;
		last_here = here;
		for (const char *action : { "move_right", "move_left", "jump" }) {
			input->action_release(action);
		}
		if (stuck) {
			stuck_count++;
			if (stuck_count % 3 == 0) { // wedged between trunks: lift the player out of it
				player->set_global_position(player->get_global_position() + Vector3(3.0f, 1.0f, 3.0f));
			}
			side = 1 - side;
			input->action_press(side == 0 ? StringName("move_right") : StringName("move_left"));
			input->action_press("jump");
		}
	}
	const Vector3 at = planet->planet_position().normalized();
	const double above = planet->altitude() - planet->get_noise()->height(at.x, at.y, at.z);
	walk_worst = MAX(walk_worst, std::abs(above));
	if (player->get_process_mode() != Node::PROCESS_MODE_DISABLED) {
		fly_lowest = MIN(fly_lowest, above);
	}
	if (flying && frame % 300 == 0) {
		UtilityFunctions::print(vformat("FLY_RAY below=%.1f m (the clearance is %.0f)", player->free_mode_ray_distance, player->free_mode_clearance));
	}
	if (frame >= from + 90 * 60) {
		const double travelled = planet->planet_position().distance_to(walk_start);
		String verdict = travelled > 150.0 && walk_worst < 4.0 ? "PASS" : "FAIL";
		if (flying) {
			const bool held_off = fly_lowest > player->free_mode_min_height - 0.5;
			verdict = travelled > 10000.0 && held_off ? "PASS" : "FAIL";
		}
		UtilityFunctions::print(vformat("WALK_CHECK %s travelled=%.0f m rebases=%d on_floor=%.0f%% worst_above_ground=%.2f m world_pos=%.0f lowest=%.2f m", verdict, travelled, planet->get_rebases(),
				100.0 * (double)walk_floor / (double)(frame - 60), walk_worst, player->get_global_position().length(), fly_lowest));
		UtilityFunctions::print(vformat("HITCH worst_frame=%.1f ms, frames over 33 ms: %d", worst_frame * 1000.0, slow_frames));
		get_tree()->quit();
	}
}

// --free-dir-check: free flight in several look directions and keys; FREE_DIR lines give the angle between where the player went (over the planet, turned into
// the world) and where the key should take it by the camera on screen.
void PlanetLab::free_dir_step() {
	const PackedStringArray args = user_args();
	const int64_t index = (frame - 120) / FREE_DIR_SPAN;
	const int64_t within = (frame - 120) % FREE_DIR_SPAN;
	if (frame == 60) {
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--free-dir-alt=")) { // (lifted there: the flight high over the planet)
				player->set_free_mode(true);
				Vector3 at = player->get_global_position();
				at.y = (real_t)(at.y + args[i].trim_prefix("--free-dir-alt=").to_float());
				player->set_global_position(at);
			}
		}
	}
	if (frame < 120) {
		return;
	}
	if (index >= (int64_t)(sizeof(FREE_DIR_CASES) / sizeof(FREE_DIR_CASES[0]))) {
		get_tree()->quit();
		return;
	}
	const FreeDirCase &wanted_case = FREE_DIR_CASES[index];
	const StringName action(wanted_case.action);
	Input *input = Input::get_singleton();
	if (within == 0) {
		player->set_free_mode(true);
		player->free_mode_speed = 100.0;
		player->_apply_yaw(Math::deg_to_rad(wanted_case.yaw));
		player->_look_pitch = Math::deg_to_rad(wanted_case.pitch);
		Vector3 arm = player->third_person_arm->get_rotation();
		arm.x = (real_t)player->_look_pitch;
		player->third_person_arm->set_rotation(arm);
	} else if (within == 20) {
		input->action_press(action);
	} else if (within == 30) {
		free_from = planet->planet_position();
	} else if (within == FREE_DIR_SPAN - 10) {
		const Vector3 went = planet->get_frame()->get_rot().xform(planet->planet_position() - free_from);
		Camera3D *view = get_viewport()->get_camera_3d();
		const Vector3 forward = -view->get_global_basis().get_column(2);
		const Basis flat = Basis::looking_at(forward, Vector3(0, 1, 0));
		Vector3 wanted = forward;
		if (action == StringName("move_back")) {
			wanted = -forward;
		} else if (action == StringName("move_right")) {
			wanted = flat.get_column(0);
		} else if (action == StringName("move_left")) {
			wanted = -flat.get_column(0);
		} else if (action == StringName("jump")) {
			wanted = Vector3(0, 1, 0);
		} else if (action == StringName("crouch")) {
			wanted = Vector3(0, -1, 0);
		}
		const double off = Math::rad_to_deg((double)went.normalized().angle_to(wanted));
		UtilityFunctions::print(vformat("FREE_DIR %s yaw+%d pitch %d %s: went %s (%.0f m), wanted %s, off by %.1f deg, altitude %.0f m, camera %s", off < 3.0 ? "ok" : "WRONG", (int64_t)wanted_case.yaw,
				(int64_t)wanted_case.pitch, action, snapped_vector(went.normalized()), went.length(), snapped_vector(wanted), off, planet->altitude(), view->get_name()));
		input->action_release(action);
	}
}

void PlanetLab::height_line(const PackedFloat64Array &p_spec) {
	const Ref<PlanetFrame> at_frame = planet->get_frame();
	const Vector3 anchor = anchor_of(at_frame);
	const Basis inverse = at_frame->get_rot().inverse();
	const double yaw = Math::deg_to_rad((double)p_spec[0]);
	const Vector3 ahead((real_t)-std::sin(yaw), 0.0f, (real_t)-std::cos(yaw));
	const double spacing = p_spec.size() > 2 ? (double)p_spec[2] : 2.0;
	const double sea = planet->get_settings()->get_sea_level();
	PackedStringArray out;
	for (double d = 0.0; d <= p_spec[1]; d += spacing) {
		const Vector3 world = player->get_global_position() + ahead * (real_t)d;
		const Vector3 planet_point = inverse.xform(world - at_frame->get_origin_w()) + anchor;
		const Vector3 dir = planet_point.normalized();
		out.push_back(vformat("%.0f:%.3f", d, planet->get_noise()->height(dir.x, dir.y, dir.z) - sea));
	}
	UtilityFunctions::print(vformat("HEIGHT_LINE yaw=%.0f ", p_spec[0]), String(" ").join(out));
}

// --fly-test=speed,seconds: from frame 300 the player flies level (free mode, at that many m/s along the way it looks) for that long, then stops; once a second
// FLY prints the voxel engine's tasks, the tiles and the fps, and FLY_DRAINED how long after the stop the voxel tasks took to run out.
void PlanetLab::fly_step(double p_delta) {
	if (player == nullptr || frame < 300) {
		return;
	}
	const PackedStringArray args = user_args();
	if (fly_spec.is_empty()) {
		for (int i = 0; i < args.size(); i++) {
			if (args[i].begins_with("--fly-test=")) {
				fly_spec = args[i].trim_prefix("--fly-test=").split_floats(",");
			}
		}
		if (fly_spec.is_empty()) {
			fly_spec.push_back(0.0);
		}
	}
	if (fly_spec.size() < 2) {
		return;
	}
	const double now = (double)ticks_ms() / 1000.0;
	auto up_world = [this](const Ref<PlanetFrame> &at_frame) {
		const Vector3 planet_point = at_frame->get_rot().inverse().xform(player->get_global_position() - at_frame->get_origin_w()) + anchor_of(at_frame);
		return at_frame->get_rot().xform(planet_point.normalized());
	};
	if (fly_started < 0.0) {
		fly_started = now;
		player->set_free_mode(true);
		for (int i = 0; i < args.size(); i++) { // --fly-lift=M: up that many metres first (a path that does not follow the ground: the same on every run)
			if (args[i].begins_with("--fly-lift=")) {
				const Vector3 up = up_world(planet->get_frame());
				player->set_global_position(player->get_global_position() + up * (real_t)args[i].trim_prefix("--fly-lift=").to_float());
			}
		}
		UtilityFunctions::print(vformat("FLY start at %.1f s (engine frame %d): %.0f m/s for %.0f s", now, (int64_t)Engine::get_singleton()->get_frames_drawn(), fly_spec[0], fly_spec[1]));
	}
	const bool in_flight = now - fly_started < fly_spec[1];
	if (in_flight) {
		const Ref<PlanetFrame> at_frame = planet->get_frame();
		const double altitude_before = planet->altitude();
		Vector3 ahead = -player->get_global_transform().basis.get_column(2);
		const Vector3 up = up_world(at_frame);
		ahead = (ahead - up * ahead.dot(up)).normalized();
		player->set_global_position(player->get_global_position() + ahead * (real_t)fly_spec[0] * (real_t)p_delta);
		player->set_global_position(player->get_global_position() + up * (real_t)(altitude_before - planet->altitude()));
	} else if (fly_stopped < 0.0) {
		fly_stopped = now;
		UtilityFunctions::print(vformat("FLY stop at %.1f s", now));
	}
	const int64_t tasks = voxel_node != nullptr ? (int64_t)voxel_node->call("_tasks") : -1;
	fly_peak = MAX(fly_peak, tasks);
	if (now - fly_last >= 1.0) {
		fly_last = now;
		const int64_t since = (int64_t)(now - fly_started);
		if (voxel_node != nullptr && (since == 3 || since == 19 || since == 40 || since == 80 || since == 120)) {
			Object *engine = Engine::get_singleton()->get_singleton("VoxelEngine");
			UtilityFunctions::print(vformat("FLY_STATS t=%d engine=%s", since, engine->call("get_stats")));
			Object *terrain = voxel_node->get("_terrain");
			UtilityFunctions::print(vformat("FLY_STATS t=%d ground=%s", since, terrain->call("get_statistics")));
		}
		UtilityFunctions::print(vformat("FLY t=%.0f flying=%s tasks=%d peak=%d tiles=%d fps=%d altitude=%.0f", now - fly_started, in_flight, tasks, fly_peak, planet->get_surface()->get_tiles().size(),
				Engine::get_singleton()->get_frames_per_second(), planet->altitude()));
	}
	if (fly_stopped >= 0.0) {
		fly_quiet = tasks == 0 ? fly_quiet + p_delta : 0.0;
		if (fly_quiet > 2.0) {
			UtilityFunctions::print(vformat("FLY_DRAINED %.1f s after the stop (peak tasks %d)", now - fly_stopped, fly_peak));
			get_tree()->quit();
		} else if (now - fly_stopped > 240.0) {
			UtilityFunctions::print(vformat("FLY_NOT_DRAINED after 240 s: tasks %d", tasks));
			get_tree()->quit();
		}
	}
}

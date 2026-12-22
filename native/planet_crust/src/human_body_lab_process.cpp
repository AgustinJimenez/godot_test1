// HumanBodyLab: every frame (rebuilds, levels of detail, turning, captures and benchmarks), input, the frame rate label and the flash log.
#include "human_body_lab_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace godot;

namespace {

// A debug log for the flashes seen while the body is turned: one line a frame of a turn, and a frame that jumps is saved with the one before it.
const char *FLASH_DIR = "user://flash_debug";
const double FLASH_JUMP = 6.0; // the mean change (0..255, on a 64 x 40 grey copy) a frame needs to count as a jump
const int FLASH_MAX_SAVES = 24;

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

} // namespace

void HumanBodyLab::flash_log_step(double p_delta) {
	Input *input = Input::get_singleton();
	if (input->is_physical_key_pressed(KEY_F8) != flash_key_down) {
		flash_key_down = !flash_key_down;
		if (flash_key_down) {
			flash_log_on = !flash_log_on;
			if (readout != nullptr) {
				readout->set_text(readout->get_text() + String("\nFlash log ") + (flash_log_on ? String("ON: ") + ProjectSettings::get_singleton()->globalize_path(FLASH_DIR) : String("off")) + String(" (F8)"));
			}
		}
	}
	const bool turning = flash_log_on && (input->is_mouse_button_pressed(MOUSE_BUTTON_RIGHT) || (spin && spin_time > 3.0 && spin_time <= 7.0) || osc_period > 0.0);
	if (!turning) {
		flash_prev_small = PackedFloat32Array();
		flash_prev_image.unref();
		return;
	}
	if (flash_log_file.is_null()) {
		const String where = ProjectSettings::get_singleton()->globalize_path(FLASH_DIR);
		DirAccess::make_dir_recursive_absolute(where);
		flash_log_file = FileAccess::open(String(FLASH_DIR) + String("/flash_log.txt"), FileAccess::WRITE);
		if (flash_log_file.is_null()) {
			return;
		}
		flash_log_file->store_line("frame\tms\tdelta_ms\tyaw_deg\tpitch_deg\tcam\tbackground\tmsaa\tssaa\ttaa\thair_dirty\thair_task\tlandmarks_dirty\tmean\tchange\tjump");
		UtilityFunctions::print("FLASH_LOG writing to ", where);
		if (readout != nullptr) {
			readout->set_text(readout->get_text() + String("\nFlash log: ") + where);
		}
	}
	const Ref<Image> image = get_viewport()->get_texture()->get_image();
	const Ref<Image> small = image->duplicate();
	small->resize(64, 40, Image::INTERPOLATE_BILINEAR);
	small->convert(Image::FORMAT_L8);
	const PackedByteArray bytes = small->get_data();
	PackedFloat32Array values;
	values.resize(bytes.size());
	double total = 0.0;
	for (int64_t i = 0; i < bytes.size(); i++) {
		values.set(i, (float)bytes[i]);
		total += bytes[i];
	}
	const double mean = total / std::max((double)bytes.size(), 1.0);
	double change = 0.0;
	if (flash_prev_small.size() == values.size()) {
		for (int64_t i = 0; i < values.size(); i++) {
			change += std::abs(values[i] - flash_prev_small[i]);
		}
		change /= std::max((double)values.size(), 1.0);
	}
	const bool jump = change > FLASH_JUMP;
	const int64_t frame = Engine::get_singleton()->get_process_frames();
	if (jump && flash_saves < FLASH_MAX_SAVES && flash_prev_image.is_valid()) {
		flash_saves++;
		char name[128];
		snprintf(name, sizeof(name), "%s/jump%02d_frame%d_before.png", FLASH_DIR, (int)flash_saves, (int)(frame - 1));
		flash_prev_image->save_png(name);
		snprintf(name, sizeof(name), "%s/jump%02d_frame%d_after.png", FLASH_DIR, (int)flash_saves, (int)frame);
		image->save_png(name);
	}
	const Vector3 cam = camera != nullptr ? camera->get_global_position() : Vector3();
	char line[512];
	snprintf(line, sizeof(line), "%d\t%d\t%.1f\t%.1f\t%.1f\t%.2f,%.2f,%.2f\t%s\t%d\t%d\t%s\t%s\t%s\t%s\t%.1f\t%.2f\t%s", (int)frame, (int)ticks_ms(), p_delta * 1000.0, yaw * 180.0 / Math_PI, pitch * 180.0 / Math_PI,
			cam.x, cam.y, cam.z, background.utf8().get_data(), (int)get_viewport()->get_msaa_3d(), (int)get_viewport()->get_screen_space_aa(), get_viewport()->is_using_taa() ? "true" : "false",
			hair_dirty ? "true" : "false", hair_task_id >= 0 ? "busy" : "-", landmarks_dirty_ms >= 0 ? "true" : "false", mean, change, jump ? "JUMP" : "");
	flash_log_file->store_line(line);
	flash_log_file->flush();
	flash_prev_small = values;
	flash_prev_image = image;
}

void HumanBodyLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_RIGHT) && body != nullptr) {
			yaw += motion->get_relative().x * 0.01;
			body->set_rotation(Vector3(body->get_rotation().x, (real_t)yaw, body->get_rotation().z));
			pitch = CLAMP(pitch + motion->get_relative().y * 0.01, -0.6, 1.5); // drag down: look from above (to see the top of the head)
			update_camera();
		}
		return;
	}
	const Ref<InputEventMouseButton> wheel = p_event;
	if (wheel.is_valid()) {
		if (panel != nullptr && panel->get_global_rect().has_point(wheel->get_position())) {
			return;
		}
		if (wheel->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = CLAMP(distance * 0.9, 0.2, 8.0);
			update_camera();
		} else if (wheel->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = CLAMP(distance / 0.9, 0.2, 8.0);
			update_camera();
		}
	}
}

// Frames per second and the time the GPU and CPU spend on a frame: always visible (top right), even with the panel hidden.
void HumanBodyLab::make_fps_label() {
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(5);
	add_child(layer);
	Label *label = memnew(Label);
	fps_label = label;
	label->set_anchor(SIDE_LEFT, 1.0);
	label->set_anchor(SIDE_RIGHT, 1.0);
	label->set_offset(SIDE_LEFT, -330.0);
	label->set_offset(SIDE_RIGHT, -12.0);
	label->set_offset(SIDE_TOP, 8.0);
	label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	label->add_theme_color_override("font_color", Color(1, 1, 0.6f));
	label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
	label->add_theme_constant_override("outline_size", 5);
	layer->add_child(label);
	RenderingServer::get_singleton()->viewport_set_measure_render_time(get_viewport()->get_viewport_rid(), true);
}

void HumanBodyLab::update_fps_label(double p_delta) {
	fps_accum += p_delta;
	fps_frames++;
	if (fps_accum < 0.5) {
		return;
	}
	const RID viewport = get_viewport()->get_viewport_rid();
	const double gpu = RenderingServer::get_singleton()->viewport_get_measured_render_time_gpu(viewport);
	const double cpu = RenderingServer::get_singleton()->viewport_get_measured_render_time_cpu(viewport);
	fps_label_fps = (double)fps_frames / fps_accum;
	char text[160];
	snprintf(text, sizeof(text), "%d fps  (%.1f ms)\nGPU %.1f ms   CPU %.1f ms", (int)std::round(fps_label_fps), 1000.0 * fps_accum / (double)fps_frames, gpu, cpu);
	fps_label->set_text(text);
	fps_accum = 0.0;
	fps_frames = 0;
	if (bench_seconds <= 0.0) {
		return;
	}
	bench_time += 0.5;
	if (bench_time > 3.0) { // skip the first 3 s (shader compile, hair build)
		bench_n++;
		bench_gpu += gpu;
		bench_cpu += cpu;
		bench_fps += fps_label_fps;
	}
	if (bench_time >= 3.0 + bench_seconds) {
		const double tip = sim != nullptr ? (double)sim->call("get_mean_tip_offset") : -1.0;
		const int64_t n = std::max(bench_n, (int64_t)1);
		char line[320];
		snprintf(line, sizeof(line), " | tip offset %.4f m | build %.0f ms | longest frame %.0f ms | avg %.0f fps  GPU %.2f ms  CPU %.2f ms", tip, hair_build_ms, bench_spike, bench_fps / n, bench_gpu / n, bench_cpu / n);
		UtilityFunctions::print(String("HUMAN_LAB bench: ") + hair_info + String(line));
		get_tree()->quit();
	}
}

// --cloth-legs / --cloth-overlap: the overlap probe (debug script) on the render thread.
void HumanBodyLab::probe_cloth() {
	const int64_t frame = Engine::get_singleton()->get_process_frames();
	const bool legs = cloth_legs_arg && frame % 6 == 0;
	const bool overlap = cloth_overlap_arg && frame % 10 == 0;
	if (!legs && !overlap) {
		return;
	}
	const Ref<Script> probe = ResourceLoader::get_singleton()->load("res://tests/manual/humans/cloth_overlap_probe.gd");
	RenderingServer *server = RenderingServer::get_singleton();
	Object *legs_solver = nullptr; // (the garment covering the shins)
	for (int64_t i = 0; i < cloth_solvers.size(); i++) {
		Object *solver = cloth_solvers[i];
		if (solver != nullptr && ((Array)((Dictionary)solver->get_meta("garment", Dictionary())).get("covers", Array())).has("shin")) {
			legs_solver = solver;
		}
	}
	auto ready = [](Object *solver) { return solver != nullptr && solver->get("_rd").get_type() != Variant::NIL; };
	if (legs && cloth_rig != nullptr && ready(legs_solver)) {
		MeshInstance3D *collider = nullptr;
		const TypedArray<Node> meshes = cloth_rig->find_children("*", "MeshInstance3D", true, false);
		for (int64_t i = 0; i < meshes.size(); i++) {
			MeshInstance3D *candidate = Object::cast_to<MeshInstance3D>((Object *)meshes[i]);
			if (!candidate->is_visible() && (collider == nullptr || Ref<ArrayMesh>(candidate->get_mesh())->surface_get_array_len(0) > Ref<ArrayMesh>(collider->get_mesh())->surface_get_array_len(0))) {
				collider = candidate;
			}
		}
		server->call_on_render_thread(Callable(probe.ptr(), "legs").bind(legs_solver, collider));
	}
	if (overlap && cloth_solvers.size() >= 2 && ready(cloth_solvers[0])) {
		server->call_on_render_thread(Callable(probe.ptr(), "measure_layers").bind(cloth_solvers));
		for (int64_t i = 0; i < cloth_solvers.size(); i++) { // (every garment with a hem over the hips)
			Object *solver = cloth_solvers[i];
			if (solver != nullptr && ((Dictionary)solver->get_meta("garment", Dictionary())).has("bottom")) {
				server->call_on_render_thread(Callable(probe.ptr(), "back_hem").bind(solver));
			}
		}
	}
}

void HumanBodyLab::_process(double p_delta) {
	if (mesh == nullptr) {
		return;
	}
	if (Engine::get_singleton()->get_process_frames() < 2) {
		const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
		cloth_legs_arg = args.has("--cloth-legs");
		cloth_overlap_arg = args.has("--cloth-overlap");
	}
	flash_log_step(p_delta);
	probe_cloth();
	if (bump_recompute_ms >= 0 && ticks_ms() >= bump_recompute_ms) {
		bump_recompute_ms = -1;
		for (int64_t i = 0; i < garment_materials.size(); i++) {
			const Ref<ShaderMaterial> cloth = garment_materials[i];
			cloth->remove_meta("bump_tex"); // (computed again with the new detail size)
		}
		if (bump_debug) {
			apply_bump_debug();
		}
	}
	if (cloth_restart_ms >= 0 && ticks_ms() >= cloth_restart_ms) {
		restart_cloth();
	}
	if (!switch_gender_arg.is_empty() && !switch_gender_done && ticks_ms() > 2500) {
		switch_gender_done = true;
		on_gender_button(switch_gender_arg);
	}
	if (ticks_ms() < switch_watch_until_ms && p_delta > 0.05) {
		UtilityFunctions::print(String("GENDER_SWITCH slow frame ") + String::num(p_delta * 1000.0, 0) + String(" ms (hair dirty ") + (hair_dirty ? "true" : "false") + String(", task ") + (hair_task_id >= 0 ? "true" : "false") +
				String(", landmarks pending ") + (landmarks_dirty_ms >= 0 ? "true" : "false") + String(")"));
	}
	if (body_hair_dirty_ms >= 0 && ticks_ms() - body_hair_dirty_ms > 200) {
		body_hair_dirty_ms = -1;
		rebuild_body_hair();
	}
	if (landmarks_dirty_ms >= 0 && ticks_ms() - landmarks_dirty_ms > 150) {
		landmarks_dirty_ms = -1;
		if (flash_log_file.is_valid()) {
			flash_log_file->store_line(String("landmarks rebuilt at frame ") + String::num_int64(Engine::get_singleton()->get_process_frames()));
		}
		update_landmarks();
	}
	if (MeshInstance3D *old = fade_old) {
		fade_t = std::min(1.0, fade_t + p_delta / 0.45);
		const double shown = fade_hold >= 0.0 ? fade_hold : fade_t;
		old->set_instance_shader_parameter("lod_fade", 1.0 - shown);
		if (hair_mesh != nullptr) {
			hair_mesh->set_instance_shader_parameter("lod_fade", shown);
		}
		if (fade_t >= 1.0 && fade_hold < 0.0) {
			old->queue_free();
			fade_old = nullptr;
		}
	}
	if (lod_switch_to >= 0 && ticks_ms() > 4500) {
		lod_forced = lod_switch_to;
		lod_switch_to = -1;
	}
	const Array lods = table("HAIR_LODS");
	const int64_t wanted = std::min(std::max(lod_forced >= 0 ? lod_forced : lod_for_distance(distance), (int64_t)0), (int64_t)lods.size() - 1);
	if (wanted != lod && hair_task_id < 0 && hair_mesh != nullptr) {
		// (the first guess for the new level; the build then corrects it)
		strand_scale = CLAMP(strand_scale * (double)((Array)lods[wanted])[0] / (double)((Array)lods[lod])[0], 0.08, 3.0);
		lod = wanted;
		fade_pending = true;
		hair_retry = 0;
		hair_dirty = true;
	}
	slider_label_time += p_delta;
	if (slider_label_time > 0.25) { // a preset or a style change moves sliders without a signal: keep the labels right
		slider_label_time = 0.0;
		const Array keys = hair_slider_labels.keys();
		for (int64_t i = 0; i < keys.size(); i++) {
			show_slider_value(keys[i]);
		}
	}
	update_fps_label(p_delta);
	if (bench_seconds > 0.0 && bench_time > 2.0 && bench_rebuilds < 6) {
		// --bench: change the hair a few times (like dragging a slider) and keep the longest frame
		bench_spike = bench_rebuilds > 0 ? std::max(bench_spike, p_delta * 1000.0) : 0.0;
		bench_since += p_delta;
		if (bench_since > 0.5) {
			bench_since = 0.0;
			bench_rebuilds++;
			hair_style[StringName("length")] = (double)hair_style["length"] + 0.01;
			hair_dirty = true;
		}
	}
	auto turn_body = [this](double angle) {
		const Vector3 rotation = body->get_rotation();
		body->set_rotation(Vector3(rotation.x, (real_t)angle, rotation.z));
	};
	if (wiggle.y > 0.0 && body != nullptr && ticks_ms() > 3000) { // (after the cloth has settled)
		wiggle_time += p_delta;
		// right, left, right, left at a steady speed, turning back at once at each end
		const double phase = Math::fposmod(wiggle_time / wiggle.y + 0.5, 2.0); // (starts in the middle, going right)
		const double swing = phase < 1.0 ? -1.0 + 2.0 * phase : 3.0 - 2.0 * phase;
		turn_body(yaw + Math::deg_to_rad((double)wiggle.x) * 0.5 * swing);
	}
	if (osc_period > 0.0 && body != nullptr) {
		spin_time += p_delta;
		if (spin_time == p_delta) {
			osc_rng->set_seed(7);
		}
		if (osc_pause > 0.0) {
			osc_pause -= p_delta;
		} else if (osc_t >= osc_dur) {
			// the next turn: 90 to 180 degrees, either way (a little more often to the right), speed set by --osc
			osc_from = osc_to;
			const double magnitude = osc_rng->randf_range(Math_PI * 0.5, Math_PI);
			const double angle = magnitude * (osc_rng->randf() < 0.55 ? 1.0 : -1.0);
			osc_to = osc_from + angle;
			osc_dur = std::max(std::abs(angle) / Math_PI * osc_period, 0.05);
			osc_t = 0.0;
		}
		if (osc_pause <= 0.0 && osc_t < osc_dur) {
			osc_t = std::min(osc_t + p_delta, osc_dur);
			const double k = osc_t / osc_dur;
			yaw = Math::lerp(osc_from, osc_to, k * k * (3.0 - 2.0 * k));
			turn_body(yaw);
			if (osc_t >= osc_dur) {
				osc_pause = osc_rng->randf_range(0.0, 0.5); // a short rest before the next turn
			}
		}
	}
	if (spin && body != nullptr) {
		spin_time += p_delta;
		if (spin_time > 3.0 && spin_time <= 7.0) {
			yaw = 0.3 + Math_TAU * (spin_time - 3.0) / 4.0;
			turn_body(yaw);
		}
	}
	if (hair_task_id >= 0 && WorkerThreadPool::get_singleton()->is_task_completed(hair_task_id)) {
		finish_hair_task();
	}
	if (!switch_preset.is_empty() && !switch_done && ticks_ms() > 2500) {
		switch_done = true;
		on_hair_preset(switch_preset);
	}
	// while a hair slider is dragged, rebuild at most as often as the last build allows; the last value is always built
	if (hair_dirty && ticks_ms() >= hair_next_build_ms) {
		// while a slider moves, a cheap preview (a sixth of the hairs); a quarter of a second after the last move, the full hair
		const bool dragging = ticks_ms() - hair_last_change_ms < 300 && !beard_only_change;
		hair_preview = dragging;
		rebuild_hair();
		if (dragging) {
			hair_dirty = true; // (the full build still has to come)
		}
		hair_next_build_ms = ticks_ms() + (int64_t)(hair_build_ms * (dragging ? 1.5 : 2.0));
	}
	if (capture_path.is_empty()) {
		return;
	}
	capture_frames++;
	if (shake_on_capture && capture_frames == 3) {
		on_shake_pressed();
	}
	if (sim != nullptr && capture_frames >= capture_at - 4 && capture_frames < capture_at) {
		const Vector3 busiest = sim->call("get_busiest_guide");
		UtilityFunctions::print("HUMAN_LAB trace ", capture_frames, " ", busiest.z >= 0.0 && busiest.y >= 0.0 ? sim->call("get_guide_points", (int64_t)busiest.y) : Variant(Array()));
	}
	if (capture_frames != capture_at) {
		return;
	}
	get_viewport()->get_texture()->get_image()->save_png(capture_path);
	UtilityFunctions::print("HUMAN_LAB readout: ", readout->get_text().replace("\n", " | "));
	if (sim != nullptr) {
		UtilityFunctions::print("HUMAN_LAB sim: guides ", sim->call("get_guide_count"), " use_sim ", head_hair_material->get_shader_parameter("use_sim"), " tex ", head_hair_material->get_shader_parameter("sim_tex"), " hair ",
				sim->get("hair"), " material ", sim->get("material"), " tip ", sim->call("get_mean_tip_vector"), " busiest ", sim->call("get_busiest_guide"));
		MeshInstance3D *simulated = Object::cast_to<MeshInstance3D>((Object *)sim->get("hair"));
		if (simulated != nullptr) {
			const Vector3 busy = sim->call("get_busiest_guide");
			const Ref<ArrayMesh> meta = simulated->get_mesh();
			if (meta.is_valid() && busy.y >= 0.0 && meta->has_meta("hair_guides")) {
				const PackedVector3Array guides = meta->get_meta("hair_guides");
				const int64_t steps = meta->get_meta("hair_guide_steps");
				const int64_t first = (int64_t)busy.y * steps;
				UtilityFunctions::print("HUMAN_LAB busiest guide root ", guides[first], " tip ", guides[first + steps - 1]);
				UtilityFunctions::print("HUMAN_LAB busiest rest ", guides.slice(first, first + steps));
			}
		}
	}
	get_tree()->quit();
}

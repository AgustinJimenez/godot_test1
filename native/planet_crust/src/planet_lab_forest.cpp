// PlanetLab: the forest walk (was tests/manual/planet/planet_lab_forest.gd).
// `-- --plants --grounded --forest-walk[=SECONDS] --fixed-fps 60` (SECONDS: 60): the performance test of a person walking round the forest in a gusty wind
// (`--calm`: none; `--run`: jogging). The real player walks with the real physics; every frame it looks ahead with rays at chest height and steers round trunks and
// rocks to the side with the most room, wanders a little, and when it does not get on it turns round and jumps. After the plants have come in (WARM frames) it
// records the real time of every frame and the GPU time, and prints FOREST_WALK. Run it three times and compare the middle values: a single run is noisy.
#include "planet_lab_native.h"

#include "flora_meshes_native.h"
#include "planet_support_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const int64_t WARM = 420; // frames: the plants round the start come in during the first seconds
const double LOOK = 4.5; // m: how far ahead the person looks
const double FEELERS[] = { 0.0, 22.0, -22.0, 50.0, -50.0, 85.0, -85.0 }; // degrees from the heading

bool has_arg(const char *p_name) {
	return OS::get_singleton()->get_cmdline_user_args().has(p_name);
}

Vector3 heading_of(Player *p_player) {
	Vector3 heading = -p_player->get_global_basis().get_column(2);
	heading.y = 0.0f;
	return heading.normalized();
}

double monitor(Performance::Monitor p_monitor) {
	return Performance::get_singleton()->get_monitor(p_monitor);
}

// The keys of a Dictionary of numbers (or of Arrays, by one of their entries), the biggest first.
Array biggest_first(const Dictionary &p_values, int p_entry) {
	Array keys = p_values.keys();
	auto value = [&](const Variant &key) {
		return p_entry < 0 ? (double)p_values[key] : (double)((Array)p_values[key])[p_entry];
	};
	for (int64_t i = 1; i < keys.size(); i++) {
		const Variant key = keys[i];
		const double mine = value(key);
		int64_t at = i;
		while (at > 0 && value(keys[at - 1]) < mine) {
			keys[at] = keys[at - 1];
			at--;
		}
		keys[at] = key;
	}
	return keys;
}

String without_digits(const String &p_name) {
	String out;
	for (int64_t i = 0; i < p_name.length(); i++) {
		if (p_name[i] < '0' || p_name[i] > '9') {
			out += String::chr(p_name[i]);
		}
	}
	return out;
}

} // namespace

// A steady breeze with gusts that come and go, and a direction that slowly turns.
void PlanetLab::forest_wind(int64_t p_frame) {
	const double seconds = (double)p_frame / 60.0;
	const double strength = 0.4 + 0.25 * std::sin(seconds / 9.0 * Math_TAU) + 0.1 * std::sin(seconds / 3.1 * Math_TAU);
	const double angle = 0.5 + seconds * 0.03;
	WorldWind::set_wind(strength, Vector2((real_t)std::cos(angle), (real_t)std::sin(angle)));
}

void PlanetLab::forest_step() {
	if (frame == 1) {
		forest.seconds = -1.0;
		const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
		for (int i = 0; i < args.size(); i++) {
			if (args[i] == "--forest-walk") {
				forest.seconds = 60.0;
				break;
			}
			if (args[i].begins_with("--forest-walk=")) {
				forest.seconds = args[i].trim_prefix("--forest-walk=").to_float();
				break;
			}
		}
		UtilityFunctions::seed(1234); // (the same wander every run: the runs are compared)
		// `--bark=pom-off` (no parallax march), `--bark=photo-off` (the procedural bark): what they cost.
		const Ref<ShaderMaterial> material = FloraMeshes::material();
		for (int i = 0; i < args.size(); i++) {
			if (args[i] == "--bark=pom-off") {
				material->set_shader_parameter("bark_pom", 0.0);
			}
			if (args[i] == "--bark=photo-off") {
				material->set_shader_parameter("bark_photo_on", 0.0);
			}
		}
	}
	if (forest.seconds < 0.0 || player == nullptr) {
		return;
	}
	RenderingServer *server = RenderingServer::get_singleton();
	Input *input = Input::get_singleton();
	if (frame == 2) {
		server->viewport_set_measure_render_time(player->get_viewport()->get_viewport_rid(), true);
	}
	if (frame % 60 == 2) {
		Engine::get_singleton()->set_max_fps(0); // (no cap: the times are what the frames cost; set again, something resets it)
		DisplayServer::get_singleton()->window_set_vsync_mode(DisplayServer::VSYNC_DISABLED);
	}
	if (frame % 30 == 0 && !has_arg("--calm")) {
		forest_wind(frame);
	}
	if (frame < 60) {
		return;
	}
	if (forest.walk_frame < 0) {
		// the person must STAND on the ground first, and then look at the map before choosing a direction
		if (player->is_on_floor()) {
			forest.floor_frames++;
		} else {
			forest.floor_frames = 0;
		}
		if (forest.floor_frames < 30) {
			if (frame > 4000) {
				const Vector3 p = player->get_global_position();
				UtilityFunctions::print(vformat("FOREST_WALK FAIL never reached the ground (height over the ground %.0f m)", p.y - (double)planet->ground_at(p.x, p.z, p.y)["y"]));
				get_tree()->quit(1);
			}
			return;
		}
		forest.walk_frame = frame;
		const double bearing = forest_survey();
		UtilityFunctions::print(vformat("FOREST_WALK survey: head %.0f degrees toward the longest dry run (%.0f m of land)", Math::rad_to_deg(bearing), forest.best_run));
		player->_apply_yaw(bearing);
		if (!has_arg("--stand")) { // (--stand: the same place and frames without walking, to see what walking costs; the verdict is FAIL then)
			input->action_press("move_forward");
		}
		if (has_arg("--run")) {
			input->action_press("sprint");
		}
		forest.start = planet->planet_position();
		forest.mark = forest.start;
		forest.prev = forest.start;
		return;
	}
	const int64_t walked_frame = frame - (forest.walk_frame - 60); // (the walk's own count: the warm-up and the recording count from the moment it stands up)
	const bool standing = has_arg("--stand"); // (standing means the view stays too)
	if (walked_frame % 90 == 0 && !standing) {
		// water or a drop 14 m ahead: look at the map again and turn toward the longest dry run
		const Vector3 flat = (-player->get_global_basis().get_column(2) * Vector3(1, 0, 1)).normalized();
		const Vector3 ahead = player->get_global_position() + flat * 14.0f;
		const double ahead_y = planet->ground_at(ahead.x, ahead.z, player->get_global_position().y)["y"];
		const double ahead_water = planet->water_at_world(Vector3(ahead.x, (real_t)ahead_y, ahead.z));
		if (ahead_water > -INFINITY && ahead_water > ahead_y - 1.5) {
			player->_apply_yaw(forest_survey());
		}
	}
	if (!standing) {
		forest_look_ahead(walked_frame);
	}
	if (walked_frame % 20 == 0) {
		const Vector3 here = planet->planet_position();
		forest.path += here.distance_to(forest.prev);
		forest.prev = here;
		if (walked_frame >= WARM) {
			forest.samples++;
			const Vector3 at = player->get_global_position();
			const double ground_height = planet->ground_at(at.x, at.z, at.y)["y"];
			const double above = at.y - ground_height;
			forest.above_sum += above;
			forest.above_max = MAX(forest.above_max, above);
			const double water = planet->water_at_world(at);
			if (water > -INFINITY && water > at.y - 0.9) { // (the water reaches the waist: wading or swimming)
				forest.wet_samples++;
			}
		}
	}
	if (walked_frame < WARM) {
		return;
	}
	const int64_t drawn = Engine::get_singleton()->get_frames_drawn();
	if (drawn == forest.last_drawn) {
		return; // (a second physics step of the same picture: not a frame)
	}
	forest.last_drawn = drawn;
	const int64_t now = (int64_t)Time::get_singleton()->get_ticks_usec();
	if (forest.last_us > 0) {
		forest.frame_ms.push_back((float)((double)(now - forest.last_us) / 1000.0));
		if (OS::get_singleton()->has_environment("LAB_LEAN")) { // (frame times only: the render-info and GPU-time reads below may wait for the render thread)
			forest.gpu_ms.push_back(0.0f);
			forest.last_us = now;
			if (forest.frame_ms.size() >= (int64_t)(forest.seconds * 60.0)) {
				forest_report();
			}
			return;
		}
		const RID viewport = player->get_viewport()->get_viewport_rid();
		forest.gpu_ms.push_back((float)server->viewport_get_measured_render_time_gpu(viewport));
		forest.render_cpu += server->viewport_get_measured_render_time_cpu(viewport);
		forest.process_ms += monitor(Performance::TIME_PROCESS) * 1000.0;
		forest.physics_ms += monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0;
		const RenderingServer::ViewportRenderInfoType visible = RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE;
		forest.calls += server->viewport_get_render_info(viewport, visible, RenderingServer::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME);
		forest.prims += server->viewport_get_render_info(viewport, visible, RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME);
	}
	forest.last_us = now;
	if (forest.frame_ms.size() % 60 == 0) { // the video memory at its highest during the walk
		forest.video_peak = MAX(forest.video_peak, monitor(Performance::RENDER_VIDEO_MEM_USED));
		forest.texture_peak = MAX(forest.texture_peak, monitor(Performance::RENDER_TEXTURE_MEM_USED));
		forest.buffer_peak = MAX(forest.buffer_peak, monitor(Performance::RENDER_BUFFER_MEM_USED));
		forest.static_peak = MAX(forest.static_peak, monitor(Performance::MEMORY_STATIC));
	}
	if (forest.frame_ms.size() >= (int64_t)(forest.seconds * 60.0)) {
		forest_report();
	}
}

// The map before the walk: 24 headings, a ray of ground and water heights out to 240 m for each; the one with the longest run of dry land (above the water by
// 1.5 m, no step over 6 m between samples) wins. Returns the turn in radians from where the person faces.
double PlanetLab::forest_survey() {
	const Vector3 heading = heading_of(player);
	double best_turn = 0.0;
	forest.best_run = -1.0;
	for (int index = 0; index < 24; index++) {
		double turn = Math_TAU * (double)index / 24.0;
		if (turn > Math_PI) {
			turn -= Math_TAU;
		}
		const Vector3 way = heading.rotated(Vector3(0, 1, 0), (real_t)turn);
		double run = 0.0;
		double last_y = player->get_global_position().y;
		for (int stride = 1; stride < 25; stride++) {
			const Vector3 at = player->get_global_position() + way * (real_t)(10.0 * stride);
			const double ground_height = planet->ground_at(at.x, at.z, last_y)["y"];
			const double water = planet->water_at_world(Vector3(at.x, (real_t)ground_height, at.z));
			if ((water > -INFINITY && water > ground_height - 1.5) || std::abs(ground_height - last_y) > 6.0) {
				break;
			}
			last_y = ground_height;
			run = 10.0 * stride;
		}
		if (run > forest.best_run + 0.5 || (Math::is_equal_approx(run, forest.best_run) && std::abs(turn) < std::abs(best_turn))) {
			forest.best_run = run;
			best_turn = turn;
		}
	}
	return best_turn;
}

// Turns the person away from what is in the way (the mouse's own turn, so the camera follows).
void PlanetLab::forest_look_ahead(int64_t p_frame) {
	PhysicsDirectSpaceState3D *space = player->get_world_3d()->get_direct_space_state();
	const Vector3 heading = heading_of(player);
	const Vector3 chest = player->get_global_position() + Vector3(0, 1, 0) * 1.0f;
	double room[7];
	for (int i = 0; i < 7; i++) {
		const Vector3 way = heading.rotated(Vector3(0, 1, 0), (real_t)Math::deg_to_rad(FEELERS[i]));
		const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(chest, chest + way * (real_t)LOOK);
		TypedArray<RID> skip;
		skip.append(player->get_rid());
		query->set_exclude(skip);
		const Dictionary hit = space->intersect_ray(query);
		double free = LOOK;
		if (!hit.is_empty() && ((Vector3)hit["normal"]).y < 0.65f) { // (a slope is not a wall)
			free = chest.distance_to(hit["position"]);
		}
		room[i] = free;
	}
	double turn = 0.0;
	if (room[0] < 2.8) {
		// something ahead: toward the side with the most room (the nearer to the heading wins a tie)
		int best = 1;
		for (int index = 1; index < 7; index++) {
			if (room[index] > room[best] + 0.3) {
				best = index;
			}
		}
		turn = Math::deg_to_rad(FEELERS[best]) * 0.12;
		forest.steers++;
	} else {
		// open: a slow wander, a turn one way for a while then the other
		if (p_frame % 300 == 0) {
			forest.side = -forest.side;
			forest.drift = forest.side * UtilityFunctions::randf_range(0.0, 0.25);
		}
		turn = forest.drift * 0.02;
	}
	if (std::abs(turn) > 0.0001) {
		player->_apply_yaw(turn);
	}
	// no progress for two seconds: turn round and jump out of it
	if (p_frame % 120 == 0) {
		const Vector3 here = player->get_global_position();
		Input *input = Input::get_singleton();
		if (here.distance_to(forest.mark) < 0.8f) {
			forest.stuck++;
			player->_apply_yaw(Math::deg_to_rad(120.0 * forest.side));
			input->action_press("jump");
		} else {
			input->action_release("jump");
		}
		forest.mark = here;
	}
}

void PlanetLab::forest_report() {
	const int64_t count = forest.frame_ms.size();
	PackedFloat32Array sorted = forest.frame_ms.duplicate();
	sorted.sort();
	PackedFloat32Array gpu = forest.gpu_ms.duplicate();
	gpu.sort();
	double total = 0.0;
	int64_t slow = 0;
	double gpu_total = 0.0;
	for (int64_t index = 0; index < count; index++) {
		total += forest.frame_ms[index];
		gpu_total += forest.gpu_ms[index];
		if (forest.frame_ms[index] > 33.3f) {
			slow++;
		}
	}
	const PackedFloat32Array worst_one_percent = sorted.slice((int64_t)(count * 0.99));
	double one_percent_total = 0.0;
	for (int64_t i = 0; i < worst_one_percent.size(); i++) {
		one_percent_total += worst_one_percent[i];
	}
	const double low_fps = 1000.0 / MAX(one_percent_total / MAX((double)worst_one_percent.size(), 1.0), 0.001);
	if (count >= 300) { // first third against last third of the walk: what is only there while the world is still settling
		const int64_t third = count / 3;
		double first = 0.0;
		double last = 0.0;
		for (int64_t index = 0; index < third; index++) {
			first += forest.frame_ms[index];
			last += forest.frame_ms[count - 1 - index];
		}
		UtilityFunctions::print(vformat("FOREST_WALK thirds: first %.1f fps | last %.1f fps", 1000.0 * third / MAX(first, 0.001), 1000.0 * third / MAX(last, 0.001)));
	}
	const double travelled = forest.path;
	// the walk must be a walk on land: over 10 % of the samples in water means the start was in or by the sea (use --earth --seed=8)
	const double samples = MAX((double)forest.samples, 1.0);
	const double wet_share = (double)forest.wet_samples / samples;
	const String verdict = travelled > 40.0 && count > 100 && wet_share <= 0.1 ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("FOREST_WALK %s frames=%d travelled=%.0f m steers=%d stuck=%d in water=%.0f %% height over ground avg=%.1f max=%.1f m", verdict, count, travelled, forest.steers,
			forest.stuck, wet_share * 100.0, forest.above_sum / samples, forest.above_max));
	UtilityFunctions::print(vformat("FOREST_WALK fps avg=%.1f 1%%low=%.1f | frame ms p50=%.1f p95=%.1f p99=%.1f worst=%.1f | over 33 ms: %d", 1000.0 * count / MAX(total, 0.001), low_fps, sorted[count / 2],
			sorted[(int64_t)(count * 0.95)], sorted[(int64_t)(count * 0.99)], sorted[count - 1], slow));
	UtilityFunctions::print(vformat("FOREST_WALK gpu ms avg=%.1f p95=%.1f | draw calls avg=%.0f primitives avg=%.0f", gpu_total / count, gpu[(int64_t)(count * 0.95)], forest.calls / count,
			forest.prims / count));
	UtilityFunctions::print(vformat("FOREST_WALK cpu ms per frame: render %.1f | scripts %.1f | physics %.1f  (a frame is %.1f ms: gpu busy %.0f %%)", forest.render_cpu / count,
			forest.process_ms / count, forest.physics_ms / count, total / count, 100.0 * gpu_total / MAX(total, 0.001)));
	UtilityFunctions::print(vformat("FOREST_WALK video memory peak %.0f MB (textures %.0f MB, buffers %.0f MB) | system memory peak %.0f MB", forest.video_peak / 1048576.0,
			forest.texture_peak / 1048576.0, forest.buffer_peak / 1048576.0, forest.static_peak / 1048576.0));
	if (has_arg("--census")) {
		forest_memory_census();
		forest_census();
	}
	get_tree()->quit(verdict == "PASS" ? 0 : 1);
}

// (--census) where the buffer memory is: every multimesh's instance buffer (64 bytes an instance), and the distinct meshes (about 36 bytes a vertex, 4 an index).
void PlanetLab::forest_memory_census() {
	Dictionary instance_bytes;
	Dictionary mesh_bytes;
	Dictionary seen;
	TypedArray<Node> stack;
	stack.append(get_tree()->get_root());
	while (!stack.is_empty()) {
		Node *node = Object::cast_to<Node>((Object *)stack.pop_back());
		for (int i = 0; i < node->get_child_count(); i++) {
			stack.append(node->get_child(i));
		}
		Ref<Mesh> mesh;
		String kind = node->get_class();
		MultiMeshInstance3D *many = Object::cast_to<MultiMeshInstance3D>(node);
		MeshInstance3D *single = Object::cast_to<MeshInstance3D>(node);
		if (many != nullptr && many->get_multimesh().is_valid()) {
			const Ref<MultiMesh> multi = many->get_multimesh();
			mesh = multi->get_mesh();
			const double far = many->get_visibility_range_begin();
			const String group = vformat("multimesh instances, range begin %s", far <= 0.0 ? "0" : (far < 250.0 ? "<250 m" : (far < 1500.0 ? "<1500 m" : ">=1500 m")));
			instance_bytes[group] = (int64_t)instance_bytes.get(group, 0) + multi->get_instance_count() * 64;
		} else if (single != nullptr) {
			mesh = single->get_mesh();
			kind = vformat("MeshInstance3D (%s)", String(node->get_parent()->get_name()).rstrip("0123456789"));
		}
		if (mesh.is_null() || seen.has((int64_t)mesh->get_instance_id())) {
			continue;
		}
		seen[(int64_t)mesh->get_instance_id()] = true;
		int64_t bytes = 0;
		const Ref<ArrayMesh> arrays = mesh;
		if (arrays.is_valid()) {
			for (int surface = 0; surface < arrays->get_surface_count(); surface++) {
				bytes += (int64_t)arrays->surface_get_array_len(surface) * 36 + MAX((int64_t)arrays->surface_get_array_index_len(surface), (int64_t)0) * 4;
			}
		}
		mesh_bytes[kind] = (int64_t)mesh_bytes.get(kind, 0) + bytes;
	}
	const Array groups = instance_bytes.keys();
	for (int64_t i = 0; i < groups.size(); i++) {
		UtilityFunctions::print(vformat("FOREST_MEMORY %7.1f MB  %s", (double)instance_bytes[groups[i]] / 1048576.0, groups[i]));
	}
	const Array keys = biggest_first(mesh_bytes, -1);
	for (int64_t i = 0; i < MIN((int64_t)keys.size(), (int64_t)8); i++) {
		UtilityFunctions::print(vformat("FOREST_MEMORY %7.1f MB  distinct meshes: %s", (double)mesh_bytes[keys[i]] / 1048576.0, keys[i]));
	}
	UtilityFunctions::print(vformat("FOREST_MEMORY distinct meshes %d", seen.size()));
}

// What the draw calls are: every visible mesh node in the tree, grouped by kind, with the count of nodes, of draw calls (one per surface) and of triangles.
void PlanetLab::forest_census() {
	Dictionary groups;
	Window *root = get_tree()->get_root();
	TypedArray<Node> stack;
	stack.append(root);
	while (!stack.is_empty()) {
		Node *node = Object::cast_to<Node>((Object *)stack.pop_back());
		for (int i = 0; i < node->get_child_count(); i++) {
			stack.append(node->get_child(i));
		}
		GeometryInstance3D *geometry = Object::cast_to<GeometryInstance3D>(node);
		if (geometry == nullptr || !geometry->is_visible_in_tree()) {
			continue;
		}
		Ref<Mesh> mesh;
		int64_t instances = 1;
		if (MeshInstance3D *single = Object::cast_to<MeshInstance3D>(node)) {
			mesh = single->get_mesh();
		} else if (MultiMeshInstance3D *many = Object::cast_to<MultiMeshInstance3D>(node)) {
			if (many->get_multimesh().is_valid()) {
				mesh = many->get_multimesh()->get_mesh();
				instances = many->get_multimesh()->get_visible_instance_count();
				if (instances < 0) {
					instances = many->get_multimesh()->get_instance_count();
				}
			}
		}
		if (mesh.is_null()) {
			continue;
		}
		// only what a frame draws: inside its visibility range and (its middle, 5 m up) in the view
		Camera3D *eye = root->get_camera_3d();
		if (eye != nullptr) {
			const double away = eye->get_global_position().distance_to(geometry->get_global_position());
			const double end = geometry->get_visibility_range_end();
			if ((end > 0.0 && away >= end) || away < geometry->get_visibility_range_begin()) {
				continue;
			}
			if (!eye->is_position_in_frustum(geometry->get_global_position() + Vector3(0, 1, 0) * 5.0f)) {
				continue;
			}
		}
		String size_class = "tiny";
		const double tall = mesh->get_aabb().size.y;
		if (tall > 12.0) {
			size_class = "tree";
		} else if (tall > 2.5) {
			size_class = "shrub/small tree";
		} else if (tall > 0.6) {
			size_class = "plant";
		}
		if (OS::get_singleton()->has_environment("LAB_CENSUS_NAMES")) { // which species: the node's name without its numbers
			size_class += String(" | ") + without_digits(node->get_name());
		}
		const String key = vformat("%s | seen %.0f-%.0f m | shadows %s | %s", node->get_class().trim_suffix("Instance3D"), geometry->get_visibility_range_begin(), geometry->get_visibility_range_end(),
				geometry->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF ? "on" : "off", size_class);
		const int64_t calls = mesh->get_surface_count();
		int64_t triangles = 0;
		for (int surface = 0; surface < mesh->get_surface_count(); surface++) {
			const Array arrays = mesh->surface_get_arrays(surface);
			const Variant indices = arrays[Mesh::ARRAY_INDEX];
			const Variant vertices = arrays[Mesh::ARRAY_VERTEX];
			const int64_t index_count = indices.get_type() != Variant::NIL ? (int64_t)((PackedInt32Array)indices).size() : 0;
			triangles += (index_count > 0 ? index_count : (vertices.get_type() != Variant::NIL ? (int64_t)((PackedVector3Array)vertices).size() : 0)) / 3;
		}
		Array entry = groups.get(key, Array::make(0, 0, 0, 0));
		entry[0] = (int64_t)entry[0] + 1;
		entry[1] = (int64_t)entry[1] + calls;
		entry[2] = (int64_t)entry[2] + triangles * instances;
		entry[3] = (int64_t)entry[3] + instances;
		groups[key] = entry;
	}
	const Array keys = biggest_first(groups, 2);
	int64_t total_calls = 0;
	for (int64_t i = 0; i < keys.size(); i++) {
		total_calls += (int64_t)((Array)groups[keys[i]])[1];
	}
	UtilityFunctions::print(vformat("FOREST_CENSUS drawn mesh nodes (in range and view), by triangles: %d kinds, %d surfaces in all", keys.size(), total_calls));
	for (int64_t i = 0; i < MIN((int64_t)keys.size(), (int64_t)24); i++) {
		const Array entry = groups[keys[i]];
		UtilityFunctions::print(vformat("FOREST_CENSUS %5d surfaces %6d nodes %11d tris %8d instances | %s", entry[1], entry[0], entry[2], entry[3], keys[i]));
	}
}

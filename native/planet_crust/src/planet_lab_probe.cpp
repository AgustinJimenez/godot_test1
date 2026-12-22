// PlanetLab: what each kind of thing costs (the F7 probe, --hide=, the triangle counts and the other measuring switches).
#include "planet_lab_native.h"

#include "flora_meshes_native.h"
#include "planet_surface_script_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/importer_mesh.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const int64_t PROBE_CYCLE = 80; // frames of one hide/show cycle: 40 hidden, 40 shown (the GPU time of the last 20 of each is kept)
const int64_t PROBE_SAMPLE = 20;
const int64_t PROBE_CYCLES = 3; // a kind is flipped this many times (the view must not move: the walker steers and swings the camera unless --stand)
// tiny (< 0.6 m), plant (< 2.5 m), shrub (< 12 m) near (the range begins under 100 m), far_small (the same sizes, begin from 100 m), near_tree and far_tree (> 12 m)
const char *SIZE_KINDS[] = { "tiny", "plant", "shrub", "far_small", "near_tree", "far_tree", "ft_a", "ft_b", "ft_c", "ft_d", "tiny_turf", "tiny_near", "tiny_far" };

bool is_size_kind(const String &p_kind) {
	for (const char *kind : SIZE_KINDS) {
		if (p_kind == String(kind)) {
			return true;
		}
	}
	return false;
}

TypedArray<Node> below(Node *p_root, const char *p_type) {
	return p_root->find_children("*", p_type, true, false);
}

// A multimesh node with a mesh, or null.
MultiMeshInstance3D *planted(const Variant &p_node) {
	MultiMeshInstance3D *instance = Object::cast_to<MultiMeshInstance3D>((Object *)p_node);
	if (instance == nullptr || instance->get_multimesh().is_null() || instance->get_multimesh()->get_mesh().is_null()) {
		return nullptr;
	}
	return instance;
}

double mesh_height(MultiMeshInstance3D *p_instance) {
	return p_instance->get_multimesh()->get_mesh()->get_aabb().size.y;
}

double sum(const Array &p_values) {
	double total = 0.0;
	for (int64_t i = 0; i < p_values.size(); i++) {
		total += (double)p_values[i];
	}
	return total;
}

double mean(const Array &p_values) {
	return sum(p_values) / MAX((double)p_values.size(), 1.0);
}

String probe_line(const String &p_label, double p_cost, double p_baseline) {
	const double share = p_cost / MAX(p_baseline, 0.001);
	return vformat("\n%s %4.1f ms %3d %%  %s", p_label.rpad(8), p_cost, (int64_t)std::round(share * 100.0), String::utf8("█").repeat((int64_t)std::round(share * 14.0)));
}

double gpu_time(const RID &p_viewport) {
	return RenderingServer::get_singleton()->viewport_get_measured_render_time_gpu(p_viewport);
}

} // namespace

Node *PlanetLab::graphics() const {
	return get_tree()->get_root()->get_node_or_null(NodePath("GraphicsSettings"));
}

// Changes a graphics value for this run only: the saved settings are not touched.
void PlanetLab::set_graphics_in_memory(const char *p_key, const Variant &p_value) const {
	if (Node *settings = graphics()) {
		Dictionary values = settings->get("_values"); // (the same Dictionary the service holds)
		values[StringName(p_key)] = p_value;
	}
}

// F7: starts the cost probe (stand still: it takes about 12 s).
void PlanetLab::_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == KEY_F7 && probe_frame < 0 && player != nullptr) {
		player->get_hud()->call("_on_perf_detail_toggled", true); // (the GPU time and the pass list)
		probe_start();
	}
}

void PlanetLab::probe_start() {
	if (OS::get_singleton()->has_environment("LAB_PROBE_KINDS")) {
		probe_kinds = OS::get_singleton()->get_environment("LAB_PROBE_KINDS").split(",");
	} else if (probe_kinds.is_empty()) {
		for (const char *kind : { "trees", "plants", "ground", "water", "shadows", "clouds", "shafts" }) {
			probe_kinds.push_back(kind);
		}
	}
	probe_cost.clear();
	probe_base.clear();
	Object *atmosphere = planet->get_atmosphere();
	Object *sun = atmosphere->get("sun");
	probe_shadow = sun->get("shadow_enabled");
	probe_shadow_quality = graphics()->call("get_graphics_value", StringName("shadow_quality"));
	probe_shafts = (bool)graphics()->call("get_graphics_value", StringName("volumetric_fog"));
	probe_frame = 0;
}

// Hides (or shows again) the kinds the probe times that are not meshes: the sun's shadows, the clouds, the light shafts (volumetric fog).
void PlanetLab::probe_toggle(const String &p_kind, bool p_hidden) {
	if (p_kind == "shadows") {
		// (the atmosphere sets the sun's shadow from the setting every frame: go through the in-memory setting, not the light)
		set_graphics_in_memory("shadow_quality", p_hidden ? (int64_t)0 : probe_shadow_quality);
	} else if (p_kind == "clouds") {
		Object(*planet->get_atmosphere()).set("clouds_hidden", p_hidden || no_clouds);
	} else if (p_kind == "shafts") {
		set_graphics_in_memory("volumetric_fog", probe_shafts && !p_hidden);
	}
}

// The grass steps switched to the old way and back, live: old: the first step's node is drawn to its old reach and the two lighter steps are hidden.
void PlanetLab::grass_steps_old(bool p_old) {
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = Object::cast_to<MultiMeshInstance3D>((Object *)nodes[i]);
		if (instance->has_meta("step_part")) {
			instance->set_visible(!p_old);
		} else if (instance->has_meta("step_first")) {
			const Vector2 reach = instance->get_meta("step_first"); // x: where the first node ends with the steps, y: the old reach
			instance->set_visibility_range_end(p_old ? reach.y : reach.x);
		}
	}
}

void PlanetLab::probe_far_trees(const String &p_mode, const String &p_kinds, bool p_on) {
	if (probe_plain.is_null()) {
		Ref<StandardMaterial3D> lit;
		lit.instantiate();
		lit->set_albedo(Color(0.25f, 0.35f, 0.15f));
		lit->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		probe_plain = lit;
		Ref<StandardMaterial3D> flat;
		flat.instantiate();
		flat->set_albedo(Color(0.25f, 0.35f, 0.15f));
		flat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		flat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		probe_plain_unshaded = flat;
	}
	const Array wanted = p_kinds == "ft_cd" ? Array::make("ft_c", "ft_d") : Array::make(p_kinds);
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || !wanted.has(size_kind(instance))) {
			continue;
		}
		if (p_mode == "opaque") {
			instance->set_material_override(p_on ? probe_plain : Ref<Material>());
		} else if (p_mode == "unshaded") {
			instance->set_material_override(p_on ? probe_plain_unshaded : Ref<Material>());
		} else if (p_mode == "half") {
			if (!instance->has_meta("probe_count")) {
				instance->set_meta("probe_count", instance->get_multimesh()->get_instance_count());
			}
			const int64_t all = instance->get_meta("probe_count");
			instance->get_multimesh()->set_visible_instance_count(p_on ? (int32_t)(all / 2) : -1);
		}
	}
}

void PlanetLab::probe_lods(const String &p_size_prefix, bool p_simplified) {
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || !size_kind(instance).begins_with(p_size_prefix)) {
			continue;
		}
		const Ref<Mesh> original = instance->get_multimesh()->get_mesh();
		if (p_simplified) {
			if (!lod_cache.has(original)) {
				Ref<ImporterMesh> importer;
				importer.instantiate();
				const Ref<ArrayMesh> source = original;
				for (int surface = 0; surface < original->get_surface_count(); surface++) {
					importer->add_surface((Mesh::PrimitiveType)(int)original->call("surface_get_primitive_type", surface), original->surface_get_arrays(surface), TypedArray<Array>(), Dictionary(),
							original->surface_get_material(surface));
				}
				importer->generate_lods(60.0, 25.0, Array());
				lod_cache[original] = importer->get_mesh();
			}
			instance->set_meta("probe_mesh", original);
			instance->get_multimesh()->set_mesh(lod_cache[original]);
		} else if (instance->has_meta("probe_mesh")) {
			instance->get_multimesh()->set_mesh(instance->get_meta("probe_mesh"));
		}
	}
}

void PlanetLab::probe_tree_split(double p_metres, bool p_split) {
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr) {
			continue;
		}
		if (!(instance->has_meta("split_end") || instance->has_meta("split_begin"))) {
			const bool tall = mesh_height(instance) > 12.0;
			if (tall && Math::is_equal_approx((double)instance->get_visibility_range_begin(), 570.0)) {
				instance->set_meta("split_end", instance->get_visibility_range_end());
			} else if (tall && Math::is_equal_approx((double)instance->get_visibility_range_begin(), 1425.0)) {
				instance->set_meta("split_begin", instance->get_visibility_range_begin());
			}
		}
		if (instance->has_meta("split_end")) {
			instance->set_visibility_range_end(p_split ? p_metres : (double)instance->get_meta("split_end"));
		}
		if (instance->has_meta("split_begin")) {
			instance->set_visibility_range_begin(p_split ? p_metres * 0.95 : (double)instance->get_meta("split_begin"));
		}
	}
}

void PlanetLab::probe_range(const String &p_size_kind, double p_metres, bool p_shorten) {
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || size_kind(instance) != p_size_kind) {
			continue;
		}
		if (p_shorten) {
			if (!instance->has_meta("probe_end")) {
				instance->set_meta("probe_end", instance->get_visibility_range_end());
			}
			const double end = instance->get_visibility_range_end();
			instance->set_visibility_range_end(end > 0.0 ? MIN(p_metres, end) : p_metres);
		} else if (instance->has_meta("probe_end")) {
			instance->set_visibility_range_end(instance->get_meta("probe_end"));
		}
	}
}

// One frame of the probe: a kind is hidden for 40 frames and shown for 40, three times; the GPU time of the last 20 frames of each half is kept (the
// measurement lags a little). The cost of the kind is the mean shown minus the mean hidden. The VIEW must stay put.
void PlanetLab::probe_step() {
	const int64_t per_kind = PROBE_CYCLE * PROBE_CYCLES;
	const int64_t index = probe_frame / per_kind;
	const int64_t local = probe_frame % per_kind;
	Object *hud = player->get_hud();
	if (index >= probe_kinds.size()) {
		probe_frame = -1;
		hud->set("probe_text", probe_table());
		Array kinds;
		for (int i = 0; i < probe_kinds.size(); i++) {
			kinds.append(probe_kinds[i]);
		}
		UtilityFunctions::print("PROBE_COST ", kinds, probe_cost, probe_base);
		UtilityFunctions::print("PROBE", probe_table());
		if (OS::get_singleton()->get_cmdline_user_args().has("--probe")) {
			get_tree()->quit();
		}
		return;
	}
	const String kind = probe_kinds[index];
	const int64_t phase = local % PROBE_CYCLE;
	if (local == 0) {
		probe_hidden.clear();
		probe_shown.clear();
		hud->set("probe_text", vformat("\nprobing (stand still): %s  %d / %d", kind, index + 1, probe_kinds.size()));
	}
	const bool is_toggle = kind == "shadows" || kind == "clouds" || kind == "shafts";
	if (phase == 0 || phase == PROBE_CYCLE / 2) {
		const bool hidden = phase == 0;
		if (is_toggle) {
			probe_toggle(kind, hidden);
		} else if (kind.begins_with("param:")) { // "param:bark_pom:0:1": a shader parameter of the flora material, 0 while "hidden", 1 while shown
			const PackedStringArray bits = kind.split(":");
			FloraMeshes::material()->set_shader_parameter(bits[1], hidden ? bits[2].to_float() : bits[3].to_float());
		} else if (kind.begins_with("ft_split:")) { // "ft_split:900": the 4th tree step ends at 900 m and the 5th begins there, while "hidden"
			probe_tree_split(kind.get_slice(":", 1).to_float(), hidden);
		} else if (kind == "grass_steps_old") {
			grass_steps_old(hidden);
		} else if (kind.begins_with("opaque:") || kind.begins_with("half:") || kind.begins_with("unshaded:")) {
			probe_far_trees(kind.get_slice(":", 0), kind.get_slice(":", 1), hidden); // (far-tree cost test; kinds ft_c ft_d ft_cd)
		} else if (kind.ends_with("_lod")) { // "tiny_lod": the small plants get the engine's automatic mesh levels of detail
			probe_lods(kind.trim_suffix("_lod"), hidden);
		} else if (kind.contains(":")) { // "tiny_far:120": instead of hiding the kind, draw it only out to 120 m
			probe_range(kind.get_slice(":", 0), kind.get_slice(":", 1).to_float(), hidden);
		} else if (!kind.is_empty()) {
			hide = kind;
			hide_kind(!hidden);
			hide = String();
		}
	}
	const RID viewport = get_viewport()->get_viewport_rid();
	if (phase >= PROBE_CYCLE / 2 - PROBE_SAMPLE && phase < PROBE_CYCLE / 2) {
		probe_hidden.append(gpu_time(viewport));
	} else if (phase >= PROBE_CYCLE - PROBE_SAMPLE) {
		probe_shown.append(gpu_time(viewport));
	}
	if (local == per_kind - 1) {
		const double shown = mean(probe_shown);
		const double hidden = mean(probe_hidden);
		probe_cost.append(shown - hidden);
		probe_base.append(shown);
		if (is_toggle) {
			probe_toggle(kind, false);
		}
	}
	probe_frame++;
}

// The probe's result: the GPU time each kind of thing adds, as shares of the frame. The kinds overlap a little, so read it as a ranking.
String PlanetLab::probe_table() const {
	const double baseline = mean(probe_base);
	double named = 0.0;
	for (int64_t i = 0; i < probe_cost.size(); i++) {
		named += MAX((double)probe_cost[i], 0.0);
	}
	const double fit = MIN(1.0, baseline / MAX(named, 0.001));
	String text = vformat("\n-- GPU by item (hide test, F7; frame %.1f ms) --", baseline);
	for (int64_t i = 0; i < probe_cost.size(); i++) {
		text += probe_line(probe_kinds[i], MAX((double)probe_cost[i], 0.0) * fit, baseline);
	}
	text += probe_line("the rest", MAX(baseline - named * fit, 0.0), baseline);
	if (fit < 1.0) {
		text += "\n(the kinds overlap: scaled to fit the frame)";
	}
	return text;
}

// (a test) the triangles the camera sees, by size kind (in range and in the view): which group comes and goes while the player stands.
Dictionary PlanetLab::kind_triangles() {
	Dictionary result;
	Camera3D *eye = get_viewport()->get_camera_3d();
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || !instance->is_visible_in_tree()) {
			continue;
		}
		const double away = eye->get_global_position().distance_to(instance->get_global_position());
		const double end = instance->get_visibility_range_end();
		if ((end > 0.0 && away >= end) || away < instance->get_visibility_range_begin()) {
			continue;
		}
		if (!eye->is_position_in_frustum(instance->get_global_position() + Vector3(0, 1, 0) * 5.0f)) {
			continue;
		}
		const String kind = size_kind(instance);
		const int64_t tris = mesh_triangles(instance->get_multimesh()->get_mesh());
		const int64_t count = instance->get_multimesh()->get_visible_instance_count();
		result[kind] = (int64_t)result.get(kind, 0) + tris * (count < 0 ? (int64_t)instance->get_multimesh()->get_instance_count() : count) / 1000;
	}
	return result;
}

String PlanetLab::size_kind(MultiMeshInstance3D *p_node) const {
	const double height = mesh_height(p_node);
	const bool far = p_node->get_visibility_range_begin() >= 100.0;
	if (height > 12.0) {
		if (!far) {
			return "near_tree";
		}
		const double begin = p_node->get_visibility_range_begin(); // (the steps of the far trees: from 114, 238, 570, 1425 m)
		return begin < 200.0 ? "ft_a" : (begin < 500.0 ? "ft_b" : (begin < 1000.0 ? "ft_c" : "ft_d"));
	}
	if (far) {
		return "far_small";
	}
	if (height <= 0.6) { // the small ground cover by how far it is drawn: 68 m (turf), 143 m, 260 m
		const double finish = p_node->get_visibility_range_end();
		return finish <= 100.0 ? "tiny_turf" : (finish <= 200.0 ? "tiny_near" : "tiny_far");
	}
	return height <= 2.5 ? "plant" : "shrub";
}

// Hides one kind of thing (`--hide=`), the new tiles too: trees, plants, ground or water. (restore: show that kind again)
void PlanetLab::hide_kind(bool p_restore) {
	const TypedArray<Node> nodes = below(planet, "GeometryInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		GeometryInstance3D *node = Object::cast_to<GeometryInstance3D>((Object *)nodes[i]);
		if (is_size_kind(hide)) { // the plants by size and distance: the mesh's height class and where its range begins
			MultiMeshInstance3D *instance = planted(nodes[i]);
			if (instance != nullptr && size_kind(instance) == hide) {
				node->set_visible(p_restore);
			}
			continue;
		}
		int64_t tris = 0;
		if (MultiMeshInstance3D *instance = planted(nodes[i])) {
			tris = mesh_triangles(instance->get_multimesh()->get_mesh());
		}
		String kind = "ground";
		if (Object::cast_to<MultiMeshInstance3D>(node) != nullptr) {
			kind = tris >= 1500 ? "trees" : "plants";
			const double begin = node->get_visibility_range_begin();
			const double finish = node->get_visibility_range_end();
			if (tris >= 1500 && Math::is_equal_approx(finish, 100.0)) {
				kind = "full";
			} else if (tris >= 1500 && Math::is_equal_approx(begin, 95.0)) {
				kind = "light";
			} else if (Math::is_equal_approx(begin, 209.0)) {
				kind = "far";
			} else if (Math::is_equal_approx(finish, 110.0)) {
				kind = "grass";
			} else if (tris < 1500 && begin == 0.0 && finish == 0.0) {
				kind = "horizon";
			}
		} else if (String(node->get_name()).contains("ater") || String(node->get_parent()->get_name()).contains("ater")) {
			kind = "water";
		}
		if (kind == hide || (hide == "trees" && (kind == "full" || kind == "light" || kind == "midtrees"))) {
			node->set_visible(p_restore);
		}
	}
}

// The triangles the scene holds, by kind of node (a mesh's, times its instances for a multimesh): where a frame's geometry comes from.
void PlanetLab::print_triangle_groups() {
	Dictionary groups;
	const TypedArray<Node> nodes = below(planet, "VisualInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		Node3D *node = Object::cast_to<Node3D>((Object *)nodes[i]);
		int64_t tris = 0;
		String key = node->get_class();
		MeshInstance3D *single = Object::cast_to<MeshInstance3D>(node);
		if (MultiMeshInstance3D *instance = planted(nodes[i])) {
			const int64_t each = mesh_triangles(instance->get_multimesh()->get_mesh());
			const int64_t count = instance->get_multimesh()->get_visible_instance_count();
			tris = each * (count < 0 ? (int64_t)instance->get_multimesh()->get_instance_count() : count);
			const String kind = each < 1500 ? String("plants") : vformat("trees (%dk+ tris each)", each / 1000);
			key = vformat("multimesh of %s", kind);
		} else if (single != nullptr && single->get_mesh().is_valid()) {
			tris = mesh_triangles(single->get_mesh());
			const String parent_name = String(node->get_parent()->get_name()).rstrip("0123456789").trim_prefix("@");
			key = vformat("mesh %s", parent_name.get_slice("@", 0));
		}
		Camera3D *camera = get_viewport()->get_camera_3d();
		bool drawn = node->is_visible_in_tree() && tris > 0;
		GeometryInstance3D *geometry = Object::cast_to<GeometryInstance3D>(node);
		if (drawn && camera != nullptr && geometry != nullptr) {
			const double distance = camera->get_global_position().distance_to(node->get_global_position());
			const double range_end = geometry->get_visibility_range_end();
			bool in_range = range_end <= 0.0 || distance < range_end;
			in_range = in_range && distance >= geometry->get_visibility_range_begin();
			const bool in_view = camera->is_position_in_frustum(node->get_global_position() + Vector3(0, 1, 0) * 5.0f);
			drawn = in_range && in_view;
			const bool limited = range_end > 0.0 || geometry->get_visibility_range_begin() > 0.0;
			key += limited ? " (range-limited)" : " (always)";
		}
		if (drawn) {
			Array entry = groups.get(key, Array::make(0, 0));
			entry[0] = (int64_t)entry[0] + tris;
			entry[1] = (int64_t)entry[1] + 1;
			groups[key] = entry;
		}
	}
	Dictionary by_level;
	const Array tiles = planet->get_surface()->get_tiles().values();
	for (int64_t i = 0; i < tiles.size(); i++) {
		PlanetTile *tile = Object::cast_to<PlanetTile>((Object *)tiles[i]);
		const String label = vformat("level %d plants %d", tile->get_level(), tile->get_plant_detail());
		by_level[label] = (int64_t)by_level.get(label, 0) + 1;
	}
	UtilityFunctions::print(vformat("TILES %s  %s", by_level, far_in_near()));
	// the most triangles first
	Array keys = groups.keys();
	for (int64_t i = 1; i < keys.size(); i++) {
		const Variant key = keys[i];
		const int64_t mine = ((Array)groups[key])[0];
		int64_t at = i;
		while (at > 0 && (int64_t)((Array)groups[keys[at - 1]])[0] < mine) {
			keys[at] = keys[at - 1];
			at--;
		}
		keys[at] = key;
	}
	for (int64_t i = 0; i < MIN((int64_t)keys.size(), (int64_t)14); i++) {
		const Array entry = groups[keys[i]];
		UtilityFunctions::print(vformat("TRIS %10d in %5d nodes  %s", entry[0], entry[1], keys[i]));
	}
}

int64_t PlanetLab::mesh_triangles(const Ref<Mesh> &p_mesh) {
	int64_t total = 0;
	const Ref<ArrayMesh> arrays = p_mesh;
	if (arrays.is_null()) {
		return 0;
	}
	for (int surface = 0; surface < arrays->get_surface_count(); surface++) {
		const int64_t indices = arrays->surface_get_array_index_len(surface);
		total += (indices > 0 ? indices : (int64_t)arrays->surface_get_array_len(surface)) / 3;
	}
	return total;
}

// --frustum-census: of the multimesh nodes the engine draws (in their range), how many instances and triangles are really inside the camera's view? (A node is
// drawn whole: every instance in it is sent to the GPU.) FRUSTUM_CENSUS per size kind.
void PlanetLab::frustum_census() {
	Camera3D *eye = get_viewport()->get_camera_3d();
	Dictionary rows;
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || !instance->is_visible_in_tree() || !instance->is_visible()) {
			continue;
		}
		const double away = eye->get_global_position().distance_to(instance->get_global_position());
		const double end = instance->get_visibility_range_end();
		if ((end > 0.0 && away >= end + instance->get_visibility_range_end_margin()) || away < instance->get_visibility_range_begin() - instance->get_visibility_range_begin_margin()) {
			continue;
		}
		const int64_t tris = mesh_triangles(instance->get_multimesh()->get_mesh());
		int64_t count = instance->get_multimesh()->get_visible_instance_count();
		if (count < 0) {
			count = instance->get_multimesh()->get_instance_count();
		}
		int64_t inside = 0;
		for (int64_t index = 0; index < count; index++) {
			const Vector3 at = instance->get_global_transform().xform(instance->get_multimesh()->get_instance_transform(index).origin);
			if (eye->is_position_in_frustum(at + Vector3(0, 1, 0) * 2.0f) || eye->is_position_in_frustum(at)) {
				inside++;
			}
		}
		if (inside == 0) {
			continue; // (the node is probably culled whole: its box does not touch the view)
		}
		const String kind = size_kind(instance);
		Array row = rows.get(kind, Array::make(0, 0, 0, 0, 0));
		row[0] = (int64_t)row[0] + 1;
		row[1] = (int64_t)row[1] + count;
		row[2] = (int64_t)row[2] + inside;
		row[3] = (int64_t)row[3] + tris * count;
		row[4] = (int64_t)row[4] + tris * inside;
		rows[kind] = row;
	}
	const Array kinds = rows.keys();
	for (int64_t i = 0; i < kinds.size(); i++) {
		const Array row = rows[kinds[i]];
		UtilityFunctions::print(vformat("FRUSTUM_CENSUS %s nodes=%d instances_sent=%d in_view=%d (%.0f %%) tris_sent=%.1f M in_view_tris=%.1f M", kinds[i], row[0], row[1], row[2],
				100.0 * (double)row[2] / MAX((double)row[1], 1.0), (double)row[3] / 1.0e6, (double)row[4] / 1.0e6));
	}
}

// --pop-log: while the player flies, every big tree node that goes in or out of its visibility range is logged; POP_SUMMARY every 600 frames.
void PlanetLab::pop_step() {
	if (player == nullptr || frame < 400 || !OS::get_singleton()->get_cmdline_user_args().has("--pop-log")) {
		return;
	}
	Camera3D *eye = get_viewport()->get_camera_3d();
	if (eye == nullptr) {
		return;
	}
	const TypedArray<Node> nodes = below(planet, "MultiMeshInstance3D");
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *instance = planted(nodes[i]);
		if (instance == nullptr || !instance->is_visible_in_tree() || mesh_height(instance) < 12.0) {
			continue;
		}
		const AABB box = instance->get_global_transform().xform(instance->get_aabb());
		const double away = eye->get_global_position().distance_to(box.get_center());
		const double begin = instance->get_visibility_range_begin();
		const double end = instance->get_visibility_range_end();
		const bool inside = away >= begin && (end <= 0.0 || away < end);
		const int64_t id = instance->get_instance_id();
		if (pop_state.has(id) && (bool)pop_state[id] != inside) {
			const String kind = size_kind(instance);
			const String key = vformat("%s %s", kind, inside ? "in" : "out");
			pop_counts[key] = (int64_t)pop_counts.get(key, 0) + 1;
			const int64_t count = instance->get_multimesh()->get_instance_count();
			const String entry = vformat("%s trees=%d box=%.0fx%.0f m away=%.0f begin=%.0f end=%.0f fade=%d margins %.0f/%.0f", key, count, box.size.x, box.size.z, away, begin, end,
					(int64_t)instance->get_visibility_range_fade_mode(), instance->get_visibility_range_begin_margin(), instance->get_visibility_range_end_margin());
			// (a tree of the node is much nearer than the range end: the node's box centre is far, a tree of it is near)
			if (kind == "near_tree" && !inside && count <= 8) {
				double nearest = INFINITY;
				for (int64_t index = 0; index < count; index++) {
					const Vector3 at = instance->get_global_transform().xform(instance->get_multimesh()->get_instance_transform(index).origin);
					nearest = MIN(nearest, (double)eye->get_global_position().distance_to(at));
				}
				if (nearest < end * 0.8 && end > 0.0) {
					UtilityFunctions::print(vformat("POP_NEAR f=%d a tree of the node is at %.0f m, the node's centre at %.0f m, range end %.0f m, trees %d", frame, nearest, away, end, count));
				}
			}
			if (pop_log_lines < 60) {
				pop_log_lines++;
				UtilityFunctions::print(vformat("POP f=%d %s", frame, entry));
			}
		}
		pop_state[id] = inside;
	}
	if (frame % 600 == 0) {
		UtilityFunctions::print(vformat("POP_SUMMARY f=%d %s", frame, pop_counts));
	}
}

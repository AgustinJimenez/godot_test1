// The plant species check and the viewers of tests/manual/world that show plants: species, bark, scenery meshes.
#include "check_world_native.h"

#include "flora_meshes_native.h"
#include "planet_support_native.h"
#include "plant_flora_tools_native.h"
#include "plant_species_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr int64_t SEEDS[3] = { 1337, 42, 99999 };

// The lines that tell one generated world's species from another's.
String fingerprint(const Ref<SpeciesRegistry> &p_registry) {
	PackedStringArray lines;
	const Array species = p_registry->get_species();
	for (int i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		lines.push_back(vformat("%s|%d|%.4f|%s|%s", one->summary(), one->seed, one->height, one->leaf.to_html(), one->accent.to_html()));
	}
	return String("\n").join(lines);
}

int triangles_of(const Ref<ArrayMesh> &p_mesh) {
	if (p_mesh->get_surface_count() == 0) {
		return 0;
	}
	return PackedVector3Array(p_mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX]).size() / 3;
}

struct Page {
	const char *name;
	std::vector<int64_t> forms;
	double scale;
	double gap;
};

const std::vector<Page> &pages() {
	static const std::vector<Page> all = {
		{ "Trees", { PlantSpecies::CONIFER, PlantSpecies::BROADLEAF, PlantSpecies::PALM, PlantSpecies::BARE_TREE }, 1.0, 7.0 },
		{ "Shrubs and cacti", { PlantSpecies::SHRUB, PlantSpecies::CACTUS }, 1.6, 3.0 },
		{ "Grasses and reeds", { PlantSpecies::GRASS, PlantSpecies::TALL_GRASS, PlantSpecies::REED }, 2.0, 2.0 },
		{ "Flowers, ferns, mushrooms", { PlantSpecies::FLOWER, PlantSpecies::FERN, PlantSpecies::MUSHROOM }, 2.2, 1.6 },
	};
	return all;
}

// The kinds of bark of the shader, and which of them the game bakes itself (BarkBaker); the others show the photograph twice.
constexpr const char *BARKS[7] = { "oak", "birch", "pine", "ash", "maple", "palm (rings)", "cedar" };
constexpr bool BAKED_BARK[7] = { true, false, true, true, true, true, true };
constexpr int BARK_COUNT = 7;

MeshInstance3D *add_mesh(Node *p_parent, const Ref<Mesh> &p_mesh, const Ref<Material> &p_material, const Vector3 &p_at = Vector3(), double p_scale = 1.0) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_mesh);
	instance->set_material_override(p_material);
	instance->set_position(p_at);
	instance->set_scale(Vector3(1, 1, 1) * (real_t)p_scale);
	p_parent->add_child(instance);
	return instance;
}

void add_ground(Node *p_parent, const Vector2 &p_size, const Ref<Material> &p_material) {
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(p_size);
	add_mesh(p_parent, plane, p_material);
}

Ref<StandardMaterial3D> plain(const Color &p_color) {
	Ref<StandardMaterial3D> made;
	made.instantiate();
	made->set_albedo(p_color);
	return made;
}

void add_sun(Node *p_parent, const Vector3 &p_degrees, bool p_shadow) {
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(p_degrees);
	sun->set_shadow(p_shadow);
	p_parent->add_child(sun);
}

Ref<Environment> flat_air(const Color &p_sky, const Color &p_ambient) {
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(p_sky);
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(p_ambient);
	return air;
}

void save_view(const Node *p_node, const String &p_path) {
	p_node->get_viewport()->get_texture()->get_image()->save_png(p_path);
}

} // namespace

int WorldSpeciesCheck::run() {
	check_list();
	check_determinism();
	check_coverage();
	check_meshes();
	check_mushrooms();
	for (const String &failure : failures) {
		UtilityFunctions::print("SPECIES_CHECK FAIL ", failure);
	}
	UtilityFunctions::print("SPECIES_CHECK ", failures.is_empty() ? String("PASS") : vformat("FAIL (%d)", failures.size()));
	return failures.is_empty() ? 0 : 1;
}

// 36 species, unique names, every form and every layer present.
void WorldSpeciesCheck::check_list() {
	const int form_count = PlantSpecies::form_names().size();
	for (const int64_t seed_value : SEEDS) {
		const Ref<SpeciesRegistry> registry = SpeciesRegistry::create(seed_value, 36);
		const Array species = registry->get_species();
		if (species.size() != 36) {
			failures.push_back(vformat("seed %d: %d species, wanted 36", seed_value, species.size()));
		}
		Dictionary names, forms;
		for (int i = 0; i < species.size(); i++) {
			const Ref<PlantSpecies> one = species[i];
			if (names.has(one->common_name)) {
				failures.push_back(vformat("seed %d: duplicate name %s", seed_value, one->common_name));
			}
			names[one->common_name] = true;
			forms[one->form] = true;
		}
		if (forms.size() != form_count) {
			failures.push_back(vformat("seed %d: only %d of %d growth forms", seed_value, forms.size(), form_count));
		}
		for (int layer = 0; layer < 5; layer++) {
			if (registry->in_layer(layer).is_empty()) {
				failures.push_back(vformat("seed %d: layer %d has no species", seed_value, layer));
			}
		}
	}
	for (const int count : { 12, 20, 36, 60 }) {
		if (SpeciesRegistry::create(7, count)->get_species().size() != count) {
			failures.push_back(vformat("count %d did not give %d species", count, count));
		}
	}
	const Array first = SpeciesRegistry::create(1337, 36)->get_species();
	UtilityFunctions::print(vformat("SPECIES seed 1337 (%d):", first.size()));
	for (int i = 0; i < first.size(); i++) {
		UtilityFunctions::print("  ", Ref<PlantSpecies>(first[i])->summary());
	}
}

// The same seed twice gives the same species; different seeds give a different world.
void WorldSpeciesCheck::check_determinism() {
	PackedStringArray prints;
	for (const int64_t seed_value : SEEDS) {
		const String first = fingerprint(SpeciesRegistry::create(seed_value, 36));
		if (first != fingerprint(SpeciesRegistry::create(seed_value, 36))) {
			failures.push_back(vformat("seed %d: two runs differ", seed_value));
		}
		prints.push_back(first);
	}
	if (prints[0] == prints[1] || prints[1] == prints[2]) {
		failures.push_back("different seeds gave identical species");
	}
}

// Over ordinary land (not ice, not open water) every layer finds something that can grow.
void WorldSpeciesCheck::check_coverage() {
	for (const int64_t seed_value : SEEDS) {
		const Ref<SpeciesRegistry> registry = SpeciesRegistry::create(seed_value, 36);
		for (const int layer : { (int)PlantSpecies::CANOPY, (int)PlantSpecies::GRASSLAND }) {
			const Array growing = registry->in_layer(layer);
			int covered = 0, total = 0;
			for (const double wet : { 0.3, 0.45, 0.6, 0.75, 0.9 }) {
				for (const double warm : { 0.35, 0.5, 0.65 }) {
					for (const double above : { 4.0, 12.0, 25.0 }) {
						total++;
						double best = 0.0;
						for (int i = 0; i < growing.size(); i++) {
							const Ref<PlantSpecies> one = growing[i];
							best = MAX(best, one->fitness(wet, warm, above, 0.2) * one->density);
						}
						covered += best > 0.05 ? 1 : 0;
					}
				}
			}
			if (covered < total * 0.8) {
				failures.push_back(vformat("seed %d layer %d: only %d of %d ordinary spots can grow anything", seed_value, layer, covered, total));
			}
			UtilityFunctions::print(vformat("COVERAGE seed %d layer %d: %d / %d", seed_value, layer, covered, total));
		}
	}
}

// Every species builds a non-empty mesh in both looks, inside the triangle budget.
void WorldSpeciesCheck::check_meshes() {
	const int budget = 12000; // per mesh, detailed look included
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	const Ref<SpeciesRegistry> registry = SpeciesRegistry::create(1337, 36);
	int worst = 0, meshes = 0;
	const Array species = registry->get_species();
	for (int i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		for (int variant = 0; variant < one->variants; variant++) {
			for (const bool detailed : { false, true }) {
				const int triangles = triangles_of(registry->mesh(one->id, variant, detailed));
				meshes++;
				worst = MAX(worst, triangles);
				if (triangles == 0) {
					failures.push_back(vformat("%s variant %d (detailed %s) is empty", one->common_name, variant, detailed));
				} else if (triangles > budget) {
					failures.push_back(vformat("%s variant %d (detailed %s) has %d triangles", one->common_name, variant, detailed, triangles));
				}
			}
		}
		if (PlantMeshes::has_far(one) && triangles_of(registry->far_mesh(one->id, 0)) == 0) {
			failures.push_back(vformat("%s has an empty horizon mesh", one->common_name));
		}
	}
	UtilityFunctions::print(vformat("MESHES %d built in %d ms, most triangles in one: %d", meshes, Time::get_singleton()->get_ticks_msec() - started, worst));
}

// No two caps of one mushroom clump may intersect (their circles on the ground must not overlap), for every mushroom species over many random clumps.
void WorldSpeciesCheck::check_mushrooms() {
	int clumps = 0;
	double worst = INFINITY;
	for (const int64_t seed_value : SEEDS) {
		const Array species = SpeciesRegistry::create(seed_value, 36)->get_species();
		for (int i = 0; i < species.size(); i++) {
			const Ref<PlantSpecies> one = species[i];
			if (one->form != PlantSpecies::MUSHROOM) {
				continue;
			}
			for (int variant = 0; variant < 150; variant++) {
				Ref<RandomNumberGenerator> rng;
				rng.instantiate();
				rng->set_seed(variant * 7919 + one->id);
				const TypedArray<Dictionary> spots = PlantGroundBuilders::mushroom_layout(one, rng);
				clumps++;
				for (int first = 0; first < spots.size(); first++) {
					for (int second = first + 1; second < spots.size(); second++) {
						const Dictionary a = spots[first], b = spots[second];
						const Vector3 between = Vector3(a["at"]) - Vector3(b["at"]);
						const double room = (double)Vector2(between.x, between.z).length() - (double)a["radius"] - (double)b["radius"];
						worst = MIN(worst, room);
						if (room < 0.0) {
							failures.push_back(vformat("%s clump %d: two caps overlap by %.3f m", one->common_name, variant, -room));
						}
					}
				}
			}
		}
	}
	UtilityFunctions::print(vformat("MUSHROOMS %d clumps, least room between two caps %.3f m", clumps, worst));
}

void WorldSpeciesViewer::_ready() {
	seed_value = lab_argument("--seed", "1337").to_int();
	page = CLAMP((int)lab_argument("--page", "1").to_int() - 1, 0, (int)pages().size() - 1);
	detailed = lab_flag("--detailed");
	only = lab_argument("--only", "-1").to_int();
	soften = lab_argument("--soften", "0").to_float();
	autumn = lab_flag("--autumn");
	only_form = lab_argument("--form").to_lower();
	broadleaf_only = lab_flag("--broadleaf");
	build_stage();
	show_page();
	const String shot = lab_argument("--shot");
	if (!shot.is_empty()) {
		task = shoot(shot);
	}
}

void WorldSpeciesViewer::build_stage() {
	Ref<ProceduralSkyMaterial> sky_material;
	sky_material.instantiate();
	Ref<Sky> sky;
	sky.instantiate();
	sky->set_material(sky_material);
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_SKY);
	air->set_sky(sky);
	air->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	WorldEnvironment *world_environment = memnew(WorldEnvironment);
	world_environment->set_environment(air);
	add_child(world_environment);
	add_sun(this, Vector3(-50.0, -35.0, 0.0), true);
	add_ground(this, Vector2(400.0, 120.0), plain(Color(0.42, 0.52, 0.3)));
	camera = memnew(Camera3D);
	camera->set_fov(45.0);
	add_child(camera);
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(16, 12));
	layer->add_child(label);
}

void WorldSpeciesViewer::show_page() {
	if (plants != nullptr) {
		plants->queue_free();
	}
	WorldWind::set_realism(detailed ? 1.0 : 0.0);
	WorldWind::set_autumn(autumn ? 1.0 : 0.0);
	registry = SpeciesRegistry::create(seed_value, 36);
	plants = memnew(Node3D);
	add_child(plants);
	const Page &info = pages()[page];
	const PackedStringArray form_names = PlantSpecies::form_names();
	std::vector<Ref<PlantSpecies>> shown;
	const Array species = registry->get_species();
	for (int i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		bool wanted = false;
		for (const int64_t form : info.forms) {
			wanted = wanted || form == one->form;
		}
		wanted = wanted && (!broadleaf_only || one->form == PlantSpecies::BROADLEAF);
		wanted = wanted && (only_form.is_empty() || form_names[one->form].to_lower() == only_form);
		if (wanted) {
			shown.push_back(one);
		}
	}
	if (only >= 0 && only < (int)shown.size()) {
		const Ref<PlantSpecies> chosen = shown[only];
		shown = { chosen };
	}
	const Ref<ShaderMaterial> material = FloraMeshes::material();
	if (!shown.empty()) {
		material->set_shader_parameter("canopy_soften", soften);
		material->set_shader_parameter("canopy_center_y", shown[0]->height * 0.62);
	}
	const double middle = (double)((int)shown.size() - 1) * 0.5;
	double tallest = 1.0;
	for (size_t index = 0; index < shown.size(); index++) {
		const Ref<PlantSpecies> &one = shown[index];
		const double x = ((double)index - middle) * info.gap;
		for (int variant = 0; variant < one->variants; variant++) {
			add_mesh(plants, registry->mesh(one->id, variant, detailed), material, Vector3(x, 0.0, -(double)variant * info.gap * 0.9), info.scale);
		}
		tallest = MAX(tallest, one->height * info.scale);
		Label3D *tag = memnew(Label3D);
		tag->set_text(vformat("%s\n%s", one->common_name, form_names[one->form]));
		tag->set_font_size(48);
		tag->set_pixel_size(0.0016 * info.gap);
		tag->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
		tag->set_position(Vector3(x, 0.0, info.gap * 0.9));
		tag->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
		plants->add_child(tag);
	}
	shown_count = shown.size();
	focus = CLAMP(focus, 0, MAX(shown_count - 1, 0));
	if (closeup) {
		// eye level, close to one species' trunks (the variants stand behind each other)
		const double x = ((double)focus - middle) * info.gap;
		camera->set_position(Vector3(x, 1.5 * info.scale, 5.0 * info.scale));
		camera->look_at(Vector3(x, 1.8 * info.scale, 0.0));
	} else {
		const double distance = MAX((double)shown_count * info.gap * 0.6, tallest * 2.1);
		camera->set_position(Vector3(0.0, tallest * 0.55 + 1.0, distance * 0.9));
		camera->look_at(Vector3(0.0, tallest * 0.4, -info.gap));
	}
	label->set_text(vformat("%s  seed %d  %s%s   [1-4] page  [R] new seed  [D] realistic  [A] autumn  [C] close-up (Left / Right)", info.name, seed_value,
			detailed ? "realistic" : "low-poly", autumn ? "  autumn" : ""));
}

void WorldSpeciesViewer::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	switch (key->get_keycode()) {
		case KEY_1:
		case KEY_2:
		case KEY_3:
		case KEY_4:
			page = key->get_keycode() - KEY_1;
			break;
		case KEY_R:
			seed_value = UtilityFunctions::randi() % 100000;
			break;
		case KEY_D:
			detailed = !detailed;
			break;
		case KEY_A:
			autumn = !autumn;
			break;
		case KEY_C:
			closeup = !closeup;
			break;
		case KEY_LEFT:
			focus = MAX(focus - 1, 0);
			break;
		case KEY_RIGHT:
			focus = MIN(focus + 1, MAX(shown_count - 1, 0));
			break;
		default:
			return;
	}
	show_page();
}

LabTask WorldSpeciesViewer::shoot(String p_path) {
	co_await lab_seconds(this, 2.0);
	save_view(this, p_path);
	get_tree()->quit();
}

// Left / right arrow: the previous / next kind of bark, on both trees.
void WorldBarkViewer::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	if (key->get_keycode() == KEY_RIGHT) {
		show_kind((kind + 1) % BARK_COUNT);
	} else if (key->get_keycode() == KEY_LEFT) {
		show_kind((kind + BARK_COUNT - 1) % BARK_COUNT);
	}
}

void WorldBarkViewer::show_kind(int p_kind) {
	kind = p_kind;
	for (const Ref<ShaderMaterial> &material : materials) {
		material->set_shader_parameter("bark_style_force", Vector2(0.3, 0.4)); // (the same lichen on both)
		material->set_shader_parameter("bark_force", (double)kind);
	}
	if (label != nullptr) {
		label->set_text(vformat("%s [%d/%d]  left: photo  right: %s  (arrow keys: other bark)", BARKS[kind], kind + 1, BARK_COUNT,
				BAKED_BARK[kind] ? "procedural" : "(no procedural version yet)"));
	}
}

LabTask WorldBarkViewer::play() {
	FloraMeshes::set_detailed(true);
	WorldWind::set_realism(1.0);
	const bool no_options = OS::get_singleton()->get_cmdline_user_args().is_empty();
	const double height = lab_argument("--height", "1").to_float();
	const double dist = lab_argument("--dist", no_options ? "3.4" : "1.3").to_float();
	const Ref<SpeciesRegistry> registry = SpeciesRegistry::create(1337, 60);
	std::vector<Ref<PlantSpecies>> trees;
	const Array species = registry->get_species();
	for (int i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		if (one->is_tree()) {
			trees.push_back(one);
		}
	}
	const Ref<PlantSpecies> chosen = trees[lab_argument("--species", "0").to_int() % trees.size()];
	UtilityFunctions::print("BARK species ", chosen->id, " ", chosen->common_name);
	const Ref<ShaderMaterial> photographs = FloraMeshes::material();
	if (lab_flag("--stoch")) {
		photographs->set_shader_parameter("stoch_tiling", true);
	}
	const String debug = lab_argument("--debug");
	if (!debug.is_empty()) {
		photographs->set_shader_parameter("bark_debug", debug.to_float());
	}
	const int start_kind = lab_argument("--kind", "0").to_int();
	photographs->set_shader_parameter("bark_force", (double)start_kind);
	materials = { photographs };
	const Ref<ArrayMesh> tree = registry->mesh(chosen->id, 0, true, 0);
	MeshInstance3D *left = add_mesh(this, tree, photographs);
	if (no_options || lab_flag("--compare")) {
		left->set_position(Vector3(-0.9, 0, 0));
		const Ref<ShaderMaterial> procedural = photographs->duplicate();
		BarkBaker *baker = memnew(BarkBaker);
		add_child(baker);
		const Variant barks = co_await LabSignal(baker->make_array(true));
		procedural->set_shader_parameter("bark_photo", barks);
		procedural->set_shader_parameter("tall_slot", 1.0); // (the baked cedar is a square metre)
		procedural->set_shader_parameter("tall_palm", 1.0); // (and so are the baked palm rings)
		materials.push_back(procedural);
		add_mesh(this, tree, procedural, Vector3(0.9, 0, 0));
	}
	add_ground(this, Vector2(40.0, 40.0), Ref<Material>());
	add_sun(this, Vector3(-35.0, -30.0, 0.0), true);
	Camera3D *camera = memnew(Camera3D);
	camera->set_environment(flat_air(Color(0.6, 0.75, 0.95), Color(0.55, 0.6, 0.7)));
	camera->set_fov(40.0);
	add_child(camera);
	camera->look_at_from_position(Vector3(dist * 0.6, height + lab_argument("--rise", "0").to_float(), dist), Vector3(0.0, height, 0.0));
	CanvasLayer *layer = memnew(CanvasLayer);
	label = memnew(Label);
	label->set_position(Vector2(16.0, 12.0));
	label->add_theme_font_size_override("font_size", 22);
	label->add_theme_color_override("font_shadow_color", Color(0, 0, 0));
	layer->add_child(label);
	add_child(layer);
	show_kind(CLAMP(start_kind, 0, BARK_COUNT - 1));
	const String shot = lab_argument("--shot");
	if (!shot.is_empty()) {
		co_await lab_seconds(this, 1.5);
		save_view(this, shot);
		get_tree()->quit();
	}
}

LabTask WorldRockLab::play() {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	const String path = args.size() > 0 ? args[0] : String("rock_lab.png");
	const String what = args.size() > 1 ? args[1] : String("rock");
	RenderingServer::get_singleton()->global_shader_parameter_set("realism", 1.0);
	FloraMeshes::set_detailed(!OS::get_singleton()->has_environment("LAB_LOW"));
	int kind = FloraMeshes::ROCK;
	double shown = 0.0; // the height of the plants shown, for the camera
	if (what.begins_with("form:") || what.begins_with("arch:")) { // the plants of one growth form or tree kind
		const int64_t form = PlantSpecies::form_names().find(what.trim_prefix("form:"));
		const String archetype = what.begins_with("arch:") ? what.trim_prefix("arch:") : String();
		int found = 0;
		const Array species = SpeciesRegistry::create(8, 36)->get_species();
		for (int i = 0; i < species.size() && found < 5; i++) {
			const Ref<PlantSpecies> one = species[i];
			if (archetype.is_empty() ? one->form != form : one->archetype != archetype) {
				continue;
			}
			add_mesh(this, PlantMeshes::build(one, 0, true), FloraMeshes::material(), Vector3(((double)found - 2.0) * MAX(one->crown * 2.2, 2.4), 0.0, 0.0));
			UtilityFunctions::print(one->summary());
			shown = MAX(shown, one->height);
			found++;
		}
	} else {
		Dictionary kinds;
		kinds["rock"] = FloraMeshes::ROCK;
		kinds["pebbles"] = FloraMeshes::PEBBLES;
		kinds["litter"] = FloraMeshes::LITTER;
		kinds["twigs"] = FloraMeshes::TWIGS;
		kinds["spire"] = FloraMeshes::SPIRE;
		kinds["log"] = FloraMeshes::LOG;
		kinds["stump"] = FloraMeshes::STUMP;
		kind = kinds.get(what, FloraMeshes::ROCK);
		const int count = FloraMeshes::variant_count(kind);
		for (int index = 0; index < count; index++) {
			const double x = ((double)index - (double)(count - 1) * 0.5) * (kind == FloraMeshes::SPIRE ? 6.0 : 2.4);
			add_mesh(this, FloraMeshes::mesh(kind, index, true), FloraMeshes::material(), Vector3(x, 0.0, 0.0));
		}
	}
	add_ground(this, Vector2(40.0, 20.0), plain(Color(0.25, 0.4, 0.15)));
	add_sun(this, Vector3(-40.0, -35.0, 0.0), false);
	WorldEnvironment *air = memnew(WorldEnvironment);
	air->set_environment(flat_air(Color(0.6, 0.75, 0.9), Color(0.6, 0.65, 0.75)));
	add_child(air);
	Camera3D *camera = memnew(Camera3D);
	add_child(camera);
	if (shown > 0.0 && args.size() > 2) {
		const PackedStringArray parts = args[2].split(",");
		const Vector3 eye(parts[0].to_float(), parts[1].to_float(), parts[2].to_float());
		camera->look_at_from_position(eye, Vector3(eye.x, eye.y, 0.0));
	} else if (shown > 0.0) {
		camera->look_at_from_position(Vector3(0.0, shown * 0.7, shown * 1.1 + 3.0), Vector3(0.0, shown * 0.75, 0.0));
	} else {
		const double away = kind == FloraMeshes::SPIRE ? 15.0 : (kind == FloraMeshes::ROCK ? 6.5 : 7.0);
		camera->look_at_from_position(Vector3(0.0, away * 0.3, away), Vector3(0.0, kind == FloraMeshes::SPIRE ? 2.0 : 0.4, 0.0));
	}
	get_window()->set_size(Vector2i(1600, 700));
	co_await lab_process_frames(this, 20);
	save_view(this, path);
	get_tree()->quit();
}

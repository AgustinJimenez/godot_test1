// TreeBuilderLab: one tree and a slider for every trait that makes it.
#include "lab_world_native.h"

#include "flora_meshes_native.h"
#include "planet_support_native.h"
#include "plant_mesh_native.h"
#include "species_registry_native.h"
#include "tree_archetypes_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/capsule_mesh.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_flow_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

// One slider: a trait of the TreeGenome (`index`: the place in a trait that is a list, else -1). A row with no trait is a heading.
struct Row {
	const char *name;
	const char *trait;
	double low, high, step;
	int index = -1;
};

const std::vector<Row> &rows() {
	static const std::vector<Row> all = {
		{ "Trunk", nullptr, 0, 0, 0 },
		{ "height", "height", 0.1, 45.0, 0.05 },
		{ "girth (trunk radius)", "girth", 0.01, 2.6, 0.005 },
		{ "root flare", "root_flare", 0.0, 1.0, 0.01 },
		{ "column top (leader, <0 cone)", "column", -0.01, 1.0, 0.01 },
		{ "taper", "taper", 0.25, 0.95, 0.01 },
		{ "trunk flutes", "flutes", 0, 8, 1 },
		{ "flute depth", "flute_depth", 0.0, 0.4, 0.01 },
		{ "trunk bend", "trunk_bend", 0.0, 1.0, 0.01 },
		{ "trunk lumps", "trunk_lumps", 0.0, 1.0, 0.01 },
		{ "roots", "roots", 0, 10, 1 },
		{ "root reach", "root_reach", 0.5, 3.0, 0.05 },
		{ "stems (a clump)", "stems", 1, 6, 1 },
		{ "stem spread", "stem_spread", 0.05, 0.5, 0.01 },
		{ "lean", "lean", 0.0, 0.3, 0.01 },
		{ "bare trunk part", "trunk_part", 0.05, 1.0, 0.01 },
		{ "Where the branches leave", nullptr, 0, 0, 0 },
		{ "crown radius", "crown", 0.15, 14.0, 0.05 },
		{ "crown height / width", "aspect", 0.4, 2.0, 0.01 },
		{ "droop", "droop", 0.0, 1.0, 0.01 },
		{ "limbs / per node", "limbs", 3, 10, 1 },
		{ "limb angle", "limb_angle", 15.0, 90.0, 1.0 },
		{ "limb length", "limb_length", 0.5, 3.0, 0.01 },
		{ "limb thickness", "limb_thickness", 0.3, 1.3, 0.01 },
		{ "node spacing (leader)", "nodes_spacing", 0.3, 2.0, 0.05 },
		{ "Branches", nullptr, 0, 0, 0 },
		{ "twist (S-curves)", "twist", 0.0, 1.0, 0.01 },
		{ "limb curve", "curve", 0.0, 3.0, 0.01, 0 },
		{ "limb lift", "lift", -0.1, 0.4, 0.01, 0 },
		{ "limb sag", "sag", 0.0, 0.3, 0.01, 0 },
		{ "branch curve", "curve", 0.0, 2.5, 0.01, 1 },
		{ "twig curve", "curve", 0.0, 2.0, 0.01, 2 },
		{ "limb tip thickness", "tip_radius", 0.05, 0.8, 0.01, 0 },
		{ "branches per limb", "children", 1, 7, 1, 0 },
		{ "twigs per branch", "children", 0, 7, 1, 1 },
		{ "twig thickness", "twig_radius", 0.2, 1.0, 0.01 },
		{ "child thickness", "child_radius", 0.3, 0.9, 0.01 },
		{ "branch length", "child_length", 0.2, 0.9, 0.01, 0 },
		{ "twig length", "child_length", 0.2, 0.9, 0.01, 1 },
		{ "child: along parent", "child_forward", 0.0, 1.5, 0.01 },
		{ "child: away", "child_side", 0.0, 1.5, 0.01 },
		{ "child: up", "child_up", -0.5, 1.0, 0.01 },
		{ "Leaves", nullptr, 0, 0, 0 },
		{ "leaf length / width", "leaf_aspect", 0.8, 5.0, 0.05 },
		{ "leaf size", "leaf_size", 0.08, 0.45, 0.005 },
		{ "lobes", "leaf_lobes", 0, 4, 1 },
		{ "needle size", "needle_size", 0.2, 1.5, 0.01 },
		{ "fronds (palm)", "fronds", 6, 24, 1 },
		{ "frond length", "frond_length", 0.2, 8.0, 0.05 },
		{ "frond arch", "frond_arch", 0.1, 1.0, 0.01 },
		{ "frond droop", "frond_droop", 0.1, 1.0, 0.01 },
		{ "leaflet length", "leaflet", 0.0, 0.4, 0.01 },
		{ "blade width", "rib_width", 0.005, 0.06, 0.001 },
		{ "flower size", "flower_size", 0.02, 0.15, 0.005 },
		{ "bark roughness", "bark_rough", 0.5, 3.0, 0.05 },
		{ "petals", "petals", 4, 10, 1 },
		{ "flower cup (0 flat .. 1 tulip)", "flower_cup", 0.0, 1.0, 0.01 },
		{ "blossom size", "blossom_size", 0.03, 0.4, 0.005 },
		{ "blossom share of twigs", "blossom_density", 0.1, 1.0, 0.01 },
		{ "foliage clumps", "foliage_mass", 0.0, 1.0, 0.01 },
		{ "clump size", "mass_size", 0.5, 4.0, 0.05 },
		{ "leaf density", "leaf_density", 0.0, 1.0, 0.01 },
	};
	return all;
}

struct Option {
	const char *name;
	const char *trait;
	const char *items; // comma separated, in the order of the trait's enum
};
constexpr Option OPTIONS[] = {
	{ "leaf shape", "leaf_shape", "oval,lobed,palmate,heart,narrow,diamond" },
	{ "leaf edge", "leaf_edge", "smooth,serrated,wavy" },
	{ "leaf pattern", "leaf_pattern", "alternate,opposite,spiral" },
	{ "foliage", "foliage", "blades,needles,fronds" },
	{ "blossom kind", "blossom_kind", "single,raceme,umbel" },
};

struct Flag {
	const char *name;
	const char *trait;
};
constexpr Flag FLAGS[] = {
	{ "one trunk to the top (leader)", "leader" },
	{ "branches in whorls", "whorled" },
	{ "children left / right (fir)", "children_planar" },
	{ "last child carries on", "carry_on" },
	{ "frosted needles", "frosted" },
	{ "needles only at the tips", "tips_only" },
	{ "branches avoid each other", "avoid" },
	{ "feathery compound leaves", "compound" },
};

enum Look { REALISTIC, NO_LEAVES, DISTANCE, WIND };

String shown_value(const Row &p_row, double p_value) {
	return p_row.step >= 1.0 ? vformat("%d", (int64_t)p_value) : vformat("%.2f", p_value);
}

// The names of an enum trait, for the copied text ("" when the trait is no enum).
String enum_name(const String &p_trait, int p_value) {
	static const char *const NAMES[][2] = {
		{ "leaf_shape", "OVAL,LOBED,PALMATE,HEART,LANCEOLATE,DIAMOND" },
		{ "leaf_edge", "SMOOTH,SERRATED,WAVY" },
		{ "leaf_pattern", "ALTERNATE,OPPOSITE,SPIRAL" },
		{ "foliage", "BLADE,NEEDLE,FROND" },
		{ "profile", "CONE,DOME" },
	};
	for (const auto &entry : NAMES) {
		if (p_trait == entry[0]) {
			const PackedStringArray names = String(entry[1]).split(",");
			return p_value >= 0 && p_value < names.size() ? names[p_value] : String();
		}
	}
	return String();
}

Label *add_label(Node *p_parent, const String &p_text, double p_width) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_custom_minimum_size(Vector2(p_width, 0));
	p_parent->add_child(label);
	return label;
}

} // namespace

void TreeBuilderLab::_ready() {
	const int64_t seed_value = lab_argument("--seed", "1337").to_int();
	detailed = !lab_flag("--lowpoly");
	random.instantiate();
	random->set_seed(seed_value);
	distance = lab_argument("--dist", "14").to_float();
	const String asked_yaw = lab_argument("--yaw"), asked_pitch = lab_argument("--pitch");
	yaw = asked_yaw.is_empty() ? yaw : Math::deg_to_rad(asked_yaw.to_float());
	pitch = asked_pitch.is_empty() ? pitch : Math::deg_to_rad(asked_pitch.to_float());
	const Array species = SpeciesRegistry::create(seed_value, 36)->get_species();
	for (int i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		if (one->form == PlantSpecies::BROADLEAF && species_leafy.is_null()) {
			species_leafy = one;
		} else if (one->form == PlantSpecies::CONIFER && species_conifer.is_null()) {
			species_conifer = one;
		}
	}
	build_stage();
	build_panel();
	press_preset(false);
	const String kind = lab_argument("--kind");
	if (!kind.is_empty()) {
		press_kind(kind);
		const double focus = lab_argument("--focus", "-1").to_float();
		if (focus >= 0.0) { // (a trunk or leaf closeup)
			target = Vector3(0.0, genome->height * focus, 0.0);
			place_camera();
		}
	}
	const String shot = lab_argument("--shot");
	if (!shot.is_empty()) {
		task = shoot(shot);
	}
}

LabTask TreeBuilderLab::shoot(String p_path) {
	co_await lab_seconds(this, 2.5);
	get_viewport()->get_texture()->get_image()->save_png(p_path);
	get_tree()->quit();
}

// A person (about 1.8 m) standing beside the tree, to judge its size; a capsule if the model fails.
void TreeBuilderLab::add_scale_figure() {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://assets/models/universal_animation_library/UAL1_Standard.glb");
	Node3D *figure = scene.is_valid() ? Object::cast_to<Node3D>(scene->instantiate()) : nullptr;
	if (figure == nullptr || figure->find_children("*", "MeshInstance3D").is_empty()) {
		if (figure != nullptr) {
			memdelete(figure);
		}
		Ref<CapsuleMesh> shape;
		shape.instantiate();
		shape->set_height(1.8);
		MeshInstance3D *capsule = memnew(MeshInstance3D);
		capsule->set_mesh(shape);
		capsule->set_position(Vector3(0.0, 0.9, 0.0));
		figure = memnew(Node3D);
		figure->add_child(capsule);
	}
	figure->set_position(Vector3(2.0, 0.0, 0.0));
	add_child(figure);
}

void TreeBuilderLab::build_stage() {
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
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50.0, -35.0, 0.0));
	sun->set_shadow(true);
	add_child(sun);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(200.0, 200.0));
	Ref<StandardMaterial3D> ground_material;
	ground_material.instantiate();
	ground_material->set_albedo(Color(0.5, 0.5, 0.42));
	MeshInstance3D *ground = memnew(MeshInstance3D);
	ground->set_mesh(plane);
	ground->set_material_override(ground_material);
	add_child(ground);
	add_scale_figure();
	tree = memnew(MeshInstance3D);
	tree->set_material_override(FloraMeshes::material());
	add_child(tree);
	camera = memnew(Camera3D);
	camera->set_fov(45.0);
	add_child(camera);
}

void TreeBuilderLab::build_panel() {
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_position(Vector2(8, 8));
	panel->set_custom_minimum_size(Vector2(400, 0));
	panel->set_size(Vector2(400, 1000));
	layer->add_child(panel);
	VBoxContainer *outer = memnew(VBoxContainer);
	panel->add_child(outer);
	panel_info = memnew(Label);
	outer->add_child(panel_info);
	HFlowContainer *buttons = memnew(HFlowContainer);
	outer->add_child(buttons);
	add_button(buttons, "Generate random", callable_mp(this, &TreeBuilderLab::press_random));
	OptionButton *pools = memnew(OptionButton);
	for (const char *name : { "any kind", "trees only", "plants only" }) {
		pools->add_item(name);
	}
	pools->set_focus_mode(Control::FOCUS_NONE);
	pools->connect("item_selected", callable_mp(this, &TreeBuilderLab::pick_pool));
	buttons->add_child(pools);
	add_button(buttons, "New dice", callable_mp(this, &TreeBuilderLab::press_dice));
	add_button(buttons, "Leafy preset", callable_mp(this, &TreeBuilderLab::press_preset).bind(false));
	add_button(buttons, "Conifer preset", callable_mp(this, &TreeBuilderLab::press_preset).bind(true));
	add_button(buttons, "Copy properties", callable_mp(this, &TreeBuilderLab::press_copy));
	CheckButton *kinds_toggle = memnew(CheckButton);
	kinds_toggle->set_text("Kinds");
	kinds_toggle->set_focus_mode(Control::FOCUS_NONE);
	outer->add_child(kinds_toggle);
	HFlowContainer *kinds = memnew(HFlowContainer);
	kinds->set_visible(false);
	outer->add_child(kinds);
	kinds_toggle->connect("toggled", Callable(kinds, "set_visible"));
	const Array names = TreeArchetypes::names();
	for (int i = 2; i < names.size(); i++) { // (the first two are the presets)
		add_button(kinds, String(names[i]).capitalize(), callable_mp(this, &TreeBuilderLab::press_kind).bind(names[i]));
	}
	add_share(outer, "randomness", randomness);
	add_share(outer, "exoticness", exotic);
	HFlowContainer *checks = memnew(HFlowContainer);
	outer->add_child(checks);
	add_check(checks, "realistic", detailed, callable_mp(this, &TreeBuilderLab::toggle_look).bind((int)REALISTIC));
	add_check(checks, "no leaves", leafless, callable_mp(this, &TreeBuilderLab::toggle_look).bind((int)NO_LEAVES));
	add_check(checks, "distance version", lod == 1, callable_mp(this, &TreeBuilderLab::toggle_look).bind((int)DISTANCE));
	add_check(checks, "wind", windy, callable_mp(this, &TreeBuilderLab::toggle_look).bind((int)WIND));
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_custom_minimum_size(Vector2(390, 820));
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	outer->add_child(scroll);
	VBoxContainer *list = memnew(VBoxContainer);
	list->set_custom_minimum_size(Vector2(370, 0));
	scroll->add_child(list);
	for (int index = 0; index < (int)std::size(OPTIONS); index++) {
		add_option(list, index);
	}
	for (int index = 0; index < (int)std::size(FLAGS); index++) {
		flag_boxes.push_back(add_check(list, FLAGS[index].name, false, callable_mp(this, &TreeBuilderLab::toggle_flag).bind(index)));
	}
	for (int index = 0; index < (int)rows().size(); index++) {
		add_slider(list, index);
	}
}

void TreeBuilderLab::add_button(Node *p_parent, const String &p_text, const Callable &p_action) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_focus_mode(Control::FOCUS_NONE);
	button->connect("pressed", p_action);
	p_parent->add_child(button);
}

CheckBox *TreeBuilderLab::add_check(Node *p_parent, const String &p_text, bool p_on, const Callable &p_action) {
	CheckBox *box = memnew(CheckBox);
	box->set_text(p_text);
	box->set_pressed(p_on);
	box->set_focus_mode(Control::FOCUS_NONE);
	box->connect("toggled", p_action);
	p_parent->add_child(box);
	return box;
}

// A 0..1 slider of the "Generate random" button.
void TreeBuilderLab::add_share(Node *p_parent, const String &p_title, double p_start) {
	HBoxContainer *line = memnew(HBoxContainer);
	p_parent->add_child(line);
	Label *label = add_label(line, vformat("%s %.2f", p_title, p_start), 130);
	HSlider *slider = memnew(HSlider);
	slider->set_max(1.0);
	slider->set_step(0.01);
	slider->set_value(p_start);
	slider->set_custom_minimum_size(Vector2(240, 0));
	slider->set_focus_mode(Control::FOCUS_NONE);
	slider->connect("value_changed", callable_mp(this, &TreeBuilderLab::slide_share).bind(label, p_title));
	line->add_child(slider);
}

void TreeBuilderLab::slide_share(double p_value, Label *p_label, const String &p_title) {
	(p_title == "randomness" ? randomness : exotic) = p_value;
	p_label->set_text(vformat("%s %.2f", p_title, p_value));
}

void TreeBuilderLab::add_slider(Node *p_list, int p_index) {
	const Row &row = rows()[p_index];
	if (row.trait == nullptr) {
		Label *heading = add_label(p_list, String::utf8("— ") + row.name + String::utf8(" —"), 0);
		heading->add_theme_color_override("font_color", Color(0.7, 0.9, 1.0));
		sliders.push_back(nullptr);
		value_labels.push_back(nullptr);
		return;
	}
	HBoxContainer *line = memnew(HBoxContainer);
	p_list->add_child(line);
	add_label(line, row.name, 150);
	HSlider *slider = memnew(HSlider);
	slider->set_min(row.low);
	slider->set_max(row.high);
	slider->set_step(row.step);
	slider->set_custom_minimum_size(Vector2(150, 0));
	slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slider->set_focus_mode(Control::FOCUS_NONE);
	slider->connect("value_changed", callable_mp(this, &TreeBuilderLab::slide_trait).bind(p_index));
	line->add_child(slider);
	sliders.push_back(slider);
	value_labels.push_back(add_label(line, String(), 46));
}

void TreeBuilderLab::add_option(Node *p_list, int p_index) {
	HBoxContainer *line = memnew(HBoxContainer);
	p_list->add_child(line);
	add_label(line, OPTIONS[p_index].name, 150);
	OptionButton *button = memnew(OptionButton);
	const PackedStringArray items = String(OPTIONS[p_index].items).split(",");
	for (const String &item : items) {
		button->add_item(item);
	}
	button->set_focus_mode(Control::FOCUS_NONE);
	button->connect("item_selected", callable_mp(this, &TreeBuilderLab::pick_option).bind(p_index));
	line->add_child(button);
	option_buttons.push_back(button);
}

void TreeBuilderLab::pick_option(int p_selected, int p_index) {
	if (!filling) {
		genome->set(OPTIONS[p_index].trait, p_selected);
		regrow();
	}
}

void TreeBuilderLab::toggle_flag(bool p_on, int p_index) {
	if (!filling) {
		genome->set(FLAGS[p_index].trait, p_on);
		regrow();
	}
}

void TreeBuilderLab::toggle_look(bool p_on, int p_which) {
	switch (p_which) {
		case REALISTIC:
			detailed = p_on;
			break;
		case NO_LEAVES:
			leafless = p_on;
			break;
		case DISTANCE:
			lod = p_on ? 1 : 0;
			break;
		case WIND:
			windy = p_on;
			apply_globals();
			return;
	}
	regrow();
}

double TreeBuilderLab::read_trait(int p_index) const {
	const Row &row = rows()[p_index];
	const Variant value = genome->get(row.trait);
	return row.index >= 0 ? (double)Array(value)[row.index] : (double)value;
}

void TreeBuilderLab::slide_trait(double p_value, int p_index) {
	if (filling) {
		return;
	}
	const Row &row = rows()[p_index];
	const Variant current = genome->get(row.trait);
	if (row.index >= 0) {
		Array list = current; // (shared with the genome)
		const bool whole = list[row.index].get_type() == Variant::INT;
		list[row.index] = whole ? Variant((int64_t)p_value) : Variant(p_value);
	} else {
		genome->set(row.trait, current.get_type() == Variant::INT ? Variant((int64_t)p_value) : Variant(p_value));
	}
	value_labels[p_index]->set_text(shown_value(row, p_value));
	regrow();
}

// The traits of a leafy tree or a conifer (read off the first such species of the seed).
void TreeBuilderLab::press_preset(bool p_conifer) {
	genome = TreeGenome::from_species(p_conifer ? species_conifer : species_leafy);
	show_genome();
	regrow();
}

// One of the named kinds of tree in TreeArchetypes (umbrella, giant, oak, dragon, ancient...).
void TreeBuilderLab::press_kind(const String &p_kind) {
	genome = TreeArchetypes::make(p_kind, species_leafy, species_conifer);
	recipe = p_kind;
	dice = random->randi();
	show_genome();
	regrow();
}

void TreeBuilderLab::press_dice() {
	dice = random->randi();
	regrow();
}

// A new tree drawn from the archetypes (see TreeArchetypes::draw).
void TreeBuilderLab::press_random() {
	Array info, kinds;
	const Array names = TreeArchetypes::names(), plants = TreeArchetypes::plants();
	for (int i = 0; i < names.size(); i++) {
		if (pool == 0 || plants.has(names[i]) == (pool == 2)) {
			kinds.push_back(names[i]);
		}
	}
	genome = TreeArchetypes::draw(random, species_leafy, species_conifer, randomness, exotic, info, kinds);
	recipe = info[0];
	dice = random->randi();
	show_genome();
	regrow();
}

// Every slider, option and flag takes its value from the genome.
void TreeBuilderLab::show_genome() {
	filling = true;
	for (int index = 0; index < (int)sliders.size(); index++) {
		if (sliders[index] != nullptr) {
			const double value = read_trait(index);
			sliders[index]->set_value(value);
			value_labels[index]->set_text(shown_value(rows()[index], value));
		}
	}
	for (int index = 0; index < (int)option_buttons.size(); index++) {
		option_buttons[index]->select(genome->get(OPTIONS[index].trait));
	}
	for (int index = 0; index < (int)flag_boxes.size(); index++) {
		flag_boxes[index]->set_pressed(genome->get(FLAGS[index].trait));
	}
	filling = false;
}

// Every trait of the tree as text, onto the clipboard (to paste into a note or a message).
void TreeBuilderLab::press_copy() {
	PackedStringArray lines;
	lines.push_back("TreeGenome (tree_builder_lab)");
	const Dictionary traits = genome->to_dictionary();
	const Array names = traits.keys();
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i];
		const Variant value = traits[names[i]];
		const String choice = value.get_type() == Variant::INT ? enum_name(name, value) : String();
		if (!choice.is_empty()) {
			lines.push_back(vformat("%s = %s", name, choice));
		} else if (value.get_type() == Variant::COLOR) {
			lines.push_back(vformat("%s = #%s", name, Color(value).to_html(false)));
		} else if (value.get_type() == Variant::FLOAT) {
			lines.push_back(vformat("%s = %.3f", name, value));
		} else {
			lines.push_back(vformat("%s = %s", name, value));
		}
	}
	lines.push_back(vformat("dice (random seed of the branches) = %d", dice));
	lines.push_back(vformat("look = %s, %s, %s", detailed ? "realistic" : "low-poly", leafless ? "no leaves" : "leaves", lod == 1 ? "distance version" : "full"));
	lines.push_back(vformat("triangles = %d", triangles));
	DisplayServer::get_singleton()->clipboard_set(String("\n").join(lines));
	panel_info->set_text(vformat("copied %d lines to the clipboard", lines.size()));
}

void TreeBuilderLab::apply_globals() {
	WorldWind::set_realism(detailed ? 1.0 : 0.0);
	WorldWind::set_wind(windy ? 0.6 : 0.0, Vector2(1.0, 0.3).normalized());
}

// Grows the tree from the genome and shows it.
void TreeBuilderLab::regrow() {
	if (genome.is_null()) {
		return;
	}
	apply_globals();
	Ref<PlantMeshNative> grower;
	grower.instantiate();
	const Dictionary grown = grower->grow(genome->to_dictionary(), dice, detailed, leafless, lod, true);
	tree->set_mesh(PlantMeshes::mesh_from(grown));
	triangles = grown["triangles"];
	target = Vector3(0.0, genome->height * 0.45, 0.0);
	place_camera();
	panel_info->set_text(vformat("%d triangles%s   (%s, %s)   %s", triangles, (bool)grown["capped"] ? "  CAPPED: too many branches and leaves" : "",
			detailed ? "realistic" : "low-poly", lod == 1 ? "distance version" : "full", recipe));
}

// How big the plant is, for framing: 1 for a tree of 9 m.
double TreeBuilderLab::plant_size() const {
	if (genome->foliage == TreeGenome::FROND) {
		return MAX(genome->height / 9.0, genome->frond_length / 3.0);
	}
	return MAX(MAX(genome->height / 9.0, genome->crown * genome->limb_length / 1.2), 0.12);
}

void TreeBuilderLab::place_camera() {
	const Vector3 offset(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch));
	Vector3 at = target + offset * (real_t)(distance * plant_size());
	at.y = MAX((double)at.y, 0.1);
	camera->set_position(at);
	camera->look_at(target);
}

void TreeBuilderLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = MAX(distance * 0.9, 2.0);
			place_camera();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 60.0);
			place_camera();
		}
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null()) {
		return;
	}
	const Input *input = Input::get_singleton();
	if (input->is_mouse_button_pressed(MOUSE_BUTTON_LEFT)) {
		yaw -= motion->get_relative().x * 0.006;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.006, -0.2, 1.45);
		place_camera();
	} else if (input->is_mouse_button_pressed(MOUSE_BUTTON_RIGHT)) {
		target.y = CLAMP(target.y + motion->get_relative().y * 0.02, 0.2, 20.0);
		place_camera();
	}
}

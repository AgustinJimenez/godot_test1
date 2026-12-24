// LeafLab: one leaf, one card of leaves or a crown, big and close, under a light you can move.
#include "lab_plants_native.h"

#include "flora_meshes_native.h"
#include "mesh_builder_native.h"
#include "planet_support_native.h"
#include "plant_flora_tools_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr const char *MODES[3] = { "LEAF", "CARD", "CROWN" };
constexpr const char *SHAPES[6] = { "OVAL", "LOBED", "PALMATE", "HEART", "LANCEOLATE", "DIAMOND" }; // PlantSpecies::LeafShape
constexpr const char *EDGES[3] = { "SMOOTH", "SERRATED", "WAVY" }; // PlantSpecies::LeafEdge

// How a lab leaf stands: a little tilted, facing the camera.
Vector3 leaf_axis() {
	return Vector3(0.0, 0.1, -1.0).normalized();
}
Vector3 leaf_normal() {
	return Vector3(0.0, 1.0, 0.1).normalized();
}

Color base_color(const Ref<PlantSpecies> &p_one) {
	Color made = p_one->leaf.darkened(0.3);
	made.a = 0.5;
	return made;
}

Color tip_color(const Ref<PlantSpecies> &p_one) {
	Color made = p_one->leaf_tip.lerp(p_one->leaf, 0.4);
	made.a = 0.6;
	return made;
}

} // namespace

void LeafLab::_ready() {
	read_arguments();
	build_stage();
	load_species();
	show_leaf();
	const String folder = lab_argument("--all"), path = lab_argument("--shot");
	if (!folder.is_empty()) {
		task = shoot_all(folder);
	} else if (!path.is_empty()) {
		task = shoot(path);
	}
}

void LeafLab::read_arguments() {
	seed_value = lab_argument("--seed", "1337").to_int();
	species_index = lab_argument("--species", "0").to_int();
	mode = CLAMP((int)lab_argument("--mode", "1").to_int() - 1, 0, 2);
	detailed = !lab_flag("--low");
	autumn = lab_flag("--autumn");
	backlight = lab_flag("--backlight");
	if (backlight) {
		light_yaw = 150.0;
		light_pitch = -12.0;
	}
	const PackedStringArray angles = lab_argument("--light").split(",");
	if (angles.size() >= 2) {
		light_yaw = angles[0].to_float();
		light_pitch = angles[1].to_float();
	}
	const String wind = lab_argument("--wind");
	if (!wind.is_empty()) { // (a leaf folds a little in a gust)
		WorldWind::set_wind(wind.to_float(), Vector2(1.0, 0.3).normalized());
	}
	const String view = lab_argument("--view");
	top_view = view == "top";
	if (view == "front") {
		pitch = -5.0;
		yaw = 0.0;
	}
	const PackedStringArray cam = lab_argument("--cam").split(",");
	if (cam.size() >= 3) {
		yaw = cam[0].to_float();
		pitch = cam[1].to_float();
		distance = cam[2].to_float();
	}
	const String away = lab_argument("--distance");
	distance = away.is_empty() ? distance : away.to_float();
	no_ground = lab_flag("--noground");
	wet = lab_argument("--wet", "0").to_float();
	veins_only = lab_flag("--veins");
	wire = lab_flag("--wire");
}

void LeafLab::build_stage() {
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(Color(0.46, 0.62, 0.82));
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(Color(0.55, 0.6, 0.7));
	air->set_ambient_light_energy(0.7);
	WorldEnvironment *world_environment = memnew(WorldEnvironment);
	world_environment->set_environment(air);
	add_child(world_environment);
	sun = memnew(DirectionalLight3D);
	sun->set_param(Light3D::PARAM_ENERGY, 2.2); // about a noon sun of the planet (the default 1.0 made a backlit leaf look dim)
	sun->set_shadow(!lab_flag("--noshadow"));
	sun->set_visible(!lab_flag("--nosun"));
	add_child(sun);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(12.0, 12.0));
	Ref<StandardMaterial3D> ground_material;
	ground_material.instantiate();
	ground_material->set_albedo(Color(0.62, 0.6, 0.55));
	ground_material->set_roughness(1.0);
	ground = memnew(MeshInstance3D);
	ground->set_mesh(plane);
	ground->set_material_override(ground_material);
	add_child(ground);
	Ref<SphereMesh> ball;
	ball.instantiate();
	ball->set_radius(0.04);
	ball->set_height(0.08);
	Ref<StandardMaterial3D> glow;
	glow.instantiate();
	glow->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	glow->set_albedo(Color(1.0, 0.95, 0.7));
	light_marker = memnew(MeshInstance3D);
	light_marker->set_mesh(ball);
	light_marker->set_material_override(glow);
	light_marker->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(light_marker);
	camera = memnew(Camera3D);
	camera->set_fov(40.0);
	camera->set_near(0.01);
	add_child(camera);
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(16, 12));
	label->add_theme_color_override("font_shadow_color", Color(0, 0, 0));
	label->add_theme_constant_override("shadow_offset_x", 1);
	label->add_theme_constant_override("shadow_offset_y", 1);
	layer->add_child(label);
}

void LeafLab::load_species() {
	registry = SpeciesRegistry::create(seed_value, 60);
	species.clear();
	const Array all = registry->get_species();
	for (int i = 0; i < all.size(); i++) {
		const Ref<PlantSpecies> one = all[i];
		if (one->form == PlantSpecies::BROADLEAF || one->form == PlantSpecies::SHRUB) {
			species.push_back(one);
		}
	}
	species_index = Math::posmod(species_index, MAX((int64_t)species.size(), (int64_t)1));
}

void LeafLab::show_leaf() {
	if (stage != nullptr) {
		stage->queue_free();
	}
	WorldWind::set_realism(detailed ? 1.0 : 0.0);
	WorldWind::set_surface(wet, 0.0, wet);
	WorldWind::set_autumn(autumn ? 1.0 : 0.0);
	stage = memnew(Node3D);
	add_child(stage);
	if (species.empty()) {
		label->set_text("no broadleaf species for this seed");
		return;
	}
	const Ref<PlantSpecies> &one = species[species_index];
	const Ref<ShaderMaterial> material = FloraMeshes::material();
	material->set_shader_parameter("debug_veins", veins_only ? 1.0 : 0.0);
	material->set_shader_parameter("leaf_fold_scale", mode == LEAF ? 6.5 : 1.0); // (the lab leaf is a metre long, a real one 15 cm)
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_material_override(material);
	instance->set_mesh(mode == LEAF ? leaf_mesh(one) : (mode == CARD ? card_mesh(one) : registry->mesh(one->id, variant, detailed)));
	target = mode == CROWN ? Vector3(0.0, 4.0, 0.0) : Vector3(0.0, 0.05, -0.5);
	stage->add_child(instance);
	ground->set_visible(!no_ground);
	ground->set_position(Vector3(0.0, mode == CROWN ? 0.0 : -0.55, 0.0));
	update_light();
	label->set_text(describe(one));
	get_viewport()->set_debug_draw(wire ? Viewport::DEBUG_DRAW_WIREFRAME : Viewport::DEBUG_DRAW_DISABLED);
	place_camera();
}

Ref<ArrayMesh> LeafLab::leaf_mesh(const Ref<PlantSpecies> &p_one) const {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	builder->set_detailed(detailed);
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(seed_value * 31 + variant);
	const double asymmetry = rng->randf_range(-0.2, 0.2); // (one after the other: a call's arguments have no order in C++)
	const double skew = rng->randf_range(-0.14, 0.14);
	const double dice_x = rng->randf();
	const double dice_y = rng->randf();
	PlantLeafShapes::add_leaf(builder, PlantLeafShapes::outline(p_one, detailed), Vector3(), leaf_axis(), leaf_normal(), 1.0, 0.1, -0.12, base_color(p_one),
			tip_color(p_one), asymmetry, skew, 1.0, Vector2(dice_x, dice_y));
	return builder->commit();
}

Ref<ArrayMesh> LeafLab::card_mesh(const Ref<PlantSpecies> &p_one) const {
	Ref<MeshBuilder> builder;
	builder.instantiate();
	builder->set_detailed(detailed);
	PlantLeafShapes::add_leaf_card(builder, Vector3(), leaf_axis(), leaf_normal(), 1.35, base_color(p_one), tip_color(p_one),
			Math::fmod((double)variant * 0.37 + 0.11, 1.0), PlantLeafShapes::card_look(p_one->leaf_shape, p_one->leaf_aspect, p_one->leaf_lobes, p_one->leaf_edge));
	return builder->commit();
}

String LeafLab::describe(const Ref<PlantSpecies> &p_one) const {
	return vformat("species   species %d / %d  (id %d)   variant %d   seed %d\n", species_index + 1, (int64_t)species.size(), p_one->id, variant, seed_value) +
			vformat("shape %s  aspect %.2f  lobes %d  edge %s\n", SHAPES[p_one->leaf_shape], p_one->leaf_aspect, p_one->leaf_lobes, EDGES[p_one->leaf_edge]) +
			vformat("%s   %s%s%s%s\n", MODES[mode], detailed ? "realistic" : "low-poly", autumn ? "  autumn" : "", backlight ? "  backlight" : "", wire ? "  wire" : "") +
			"[1] leaf [2] card [3] crown  [W] wire [D] realistic [A] autumn [B] backlight [L] sun [T] top [R] seed [P] picture";
}

void LeafLab::place_camera() {
	const double around = Math::deg_to_rad(yaw), down = Math::deg_to_rad(top_view ? -90.0 : pitch);
	const Vector3 offset(Math::sin(around) * Math::cos(down), -Math::sin(down), Math::cos(around) * Math::cos(down));
	camera->set_position(target + offset * (real_t)distance);
	camera->look_at(target, top_view ? Vector3(0, 0, 1) : Vector3(0, 1, 0));
}

void LeafLab::_process(double p_delta) {
	place_camera();
	update_light();
}

// The sun follows the light's two angles; the ball shows where it is; the leaf glow (the shader's `cloud_sun_world`) gets its direction.
void LeafLab::update_light() {
	sun->set_rotation_degrees(Vector3(light_pitch, light_yaw, 0.0));
	const Vector3 toward = sun->get_global_transform().basis.get_column(2);
	light_marker->set_global_position(target + toward * 2.2);
	RenderingServer::get_singleton()->global_shader_parameter_set("cloud_sun_world", toward * 1000.0);
}

void LeafLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> key = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = MAX(distance * 0.9, 0.1);
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 60.0);
		} else {
			drag = button->is_pressed() ? (int)button->get_button_index() : 0;
		}
	} else if (motion.is_valid() && drag != 0) {
		const Vector2 moved = motion->get_relative();
		if (drag == MOUSE_BUTTON_LEFT && Input::get_singleton()->is_key_pressed(KEY_SHIFT)) {
			light_yaw -= moved.x * 0.4;
			light_pitch = CLAMP(light_pitch - moved.y * 0.4, -89.0, 89.0);
		} else if (drag == MOUSE_BUTTON_LEFT) {
			yaw -= moved.x * 0.4;
			pitch = CLAMP(pitch - moved.y * 0.4, -89.0, 89.0);
		} else {
			const Basis basis = camera->get_global_transform().basis;
			target += (basis.get_column(1) * moved.y - basis.get_column(0) * moved.x) * (real_t)(distance * 0.0016);
		}
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		press(key->get_keycode());
	}
}

void LeafLab::press(Key p_code) {
	const int64_t count = MAX((int64_t)species.size(), (int64_t)1);
	switch (p_code) {
		case KEY_LEFT:
			species_index = Math::posmod(species_index - 1, count);
			variant = 0;
			break;
		case KEY_RIGHT:
			species_index = Math::posmod(species_index + 1, count);
			variant = 0;
			break;
		case KEY_UP:
			variant++;
			break;
		case KEY_DOWN:
			variant = MAX(variant - 1, 0);
			break;
		case KEY_1:
			mode = LEAF;
			distance = 1.6;
			break;
		case KEY_2:
			mode = CARD;
			distance = 1.8;
			break;
		case KEY_3:
			mode = CROWN;
			distance = 12.0;
			break;
		case KEY_W:
			wire = !wire;
			break;
		case KEY_D:
			detailed = !detailed;
			break;
		case KEY_A:
			autumn = !autumn;
			break;
		case KEY_B:
			backlight = !backlight;
			light_yaw = backlight ? 150.0 : -35.0;
			light_pitch = backlight ? -12.0 : -50.0;
			break;
		case KEY_T:
			top_view = !top_view;
			break;
		case KEY_V:
			veins_only = !veins_only;
			break;
		case KEY_K:
			wet = wet > 0.0 ? 0.0 : 1.0;
			break;
		case KEY_G:
			no_ground = !no_ground;
			break;
		case KEY_L:
			light_yaw += 30.0;
			return;
		case KEY_R:
			seed_value = UtilityFunctions::randi() % 100000;
			load_species();
			break;
		case KEY_P:
			save(vformat("user://leaf_lab_%d.png", pictures));
			pictures++;
			return;
		default:
			return;
	}
	show_leaf();
}

void LeafLab::save(const String &p_path) const {
	get_viewport()->get_texture()->get_image()->save_png(p_path);
	UtilityFunctions::print("LEAF_LAB picture ", ProjectSettings::get_singleton()->globalize_path(p_path));
}

LabTask LeafLab::shoot(String p_path) {
	co_await lab_process_frames(this, 20);
	save(p_path);
	get_tree()->quit();
}

// One picture per species, leaf and card.
LabTask LeafLab::shoot_all(String p_folder) {
	co_await lab_process_frames(this, 10);
	DirAccess::make_dir_recursive_absolute(p_folder);
	for (int index = 0; index < (int)species.size(); index++) {
		species_index = index;
		for (const int pick : { LEAF, CARD }) {
			mode = pick;
			show_leaf();
			co_await lab_process_frames(this, 8);
			save(vformat("%s/species_%02d_%s.png", p_folder, index, String(MODES[pick]).to_lower()));
		}
	}
	get_tree()->quit();
}

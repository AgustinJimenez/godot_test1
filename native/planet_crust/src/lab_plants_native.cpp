// PlantLab: random plants of one growth form at a time, with a camera that turns around one of them.
#include "lab_plants_native.h"

#include "flora_meshes_native.h"
#include "planet_support_native.h"
#include "species_generator_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr int COLUMNS = 6;
constexpr size_t MAX_ROWS = 5;
constexpr double TURN_SPEED = 0.005; // radians per pixel of mouse movement
constexpr int KIND_COUNT = 9;
constexpr const char *KINDS[KIND_COUNT] = { "Oak", "Maple", "Beech", "Elm", "Ash", "Linden", "Poplar", "Birch", "Willow" };
constexpr const char *LEAF_NAMES[6] = { "oval", "lobed", "palmate", "heart", "lanceolate", "diamond" }; // PlantSpecies::LeafShape in order
constexpr const char *VIEW_NAMES[5] = { "individual", "trunk", "crown", "branches", "overview" };
constexpr const char *WINDS[3] = { "calm", "breeze", "gale" };

double scale_of(int64_t p_form) {
	switch (p_form) {
		case PlantSpecies::SHRUB:
		case PlantSpecies::CACTUS:
			return 1.6;
		case PlantSpecies::GRASS:
		case PlantSpecies::TALL_GRASS:
		case PlantSpecies::REED:
			return 2.0;
		case PlantSpecies::FLOWER:
		case PlantSpecies::FERN:
		case PlantSpecies::MUSHROOM:
			return 2.2;
	}
	return 1.0;
}

double held(Key p_key) {
	return Input::get_singleton()->is_key_pressed(p_key) ? 1.0 : 0.0;
}

} // namespace

void PlantLab::_ready() {
	world_seed = lab_argument("--seed", "1337").to_int();
	const int64_t asked = PlantSpecies::form_names().find(lab_argument("--form").to_upper());
	form = asked >= 0 ? asked : form;
	detailed = lab_flag("--detailed");
	view = lab_argument("--view") == "overview" ? OVERVIEW : INDIVIDUAL;
	build_stage();
	generate_species();
	roll_variants();
	rebuild();
}

void PlantLab::build_stage() {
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
	plane->set_size(Vector2(300.0, 300.0));
	Ref<StandardMaterial3D> ground_material;
	ground_material.instantiate();
	ground_material->set_albedo(Color(0.5, 0.5, 0.42));
	MeshInstance3D *ground = memnew(MeshInstance3D);
	ground->set_mesh(plane);
	ground->set_material_override(ground_material);
	add_child(ground);
	camera = memnew(Camera3D);
	camera->set_fov(45.0);
	add_child(camera);
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(16, 12));
	layer->add_child(label);
}

// The species of this form from the registry of the world's seed; seeds are tried one after the other until a few have been found (a seed holds only a
// handful of each form).
void PlantLab::generate_species() {
	species.clear();
	for (int attempt = 0; attempt < 40 && species.size() < MAX_ROWS; attempt++) {
		const Array found = SpeciesRegistry::create(world_seed + attempt, 36)->get_species();
		for (int i = 0; i < found.size(); i++) {
			const Ref<PlantSpecies> one = found[i];
			if (one->form == form && species.size() < MAX_ROWS) {
				species.push_back(one);
			}
		}
	}
	if (kind >= 0 && form == PlantSpecies::BROADLEAF) {
		for (const Ref<PlantSpecies> &one : species) {
			Ref<RandomNumberGenerator> dice;
			dice.instantiate();
			dice->set_seed(one->seed ^ 0x1EAF);
			SpeciesGenerator::apply_leaf_traits(one, KINDS[kind], dice);
		}
	}
	focus_row = form == PlantSpecies::BROADLEAF ? 0 : CLAMP(focus_row, 0, MAX((int)species.size() - 1, 0));
}

void PlantLab::roll_variants() {
	variants.clear();
	for (int index = 0; index < COLUMNS; index++) {
		variants.push_back(UtilityFunctions::randi() % 1000000);
	}
}

// Builds every plant (the meshes) for the current species, individuals and look.
void PlantLab::rebuild() {
	if (plants != nullptr) {
		plants->queue_free();
	}
	plants = memnew(Node3D);
	add_child(plants);
	instances.clear();
	tags.clear();
	plant_scale = scale_of(form);
	gap = plant_scale > 1.0 ? 3.0 * plant_scale : 7.0;
	row_gap = gap * 1.4;
	tallest = 1.0;
	for (int row = 0; row < (int)species.size(); row++) {
		const Ref<PlantSpecies> &one = species[row];
		for (int column = 0; column < COLUMNS; column++) {
			MeshInstance3D *instance = memnew(MeshInstance3D);
			instance->set_mesh(PlantMeshes::build(one, variants[column], detailed, leafless, lod));
			instance->set_material_override(FloraMeshes::material());
			instance->set_scale(Vector3(1, 1, 1) * (real_t)plant_scale);
			instance->set_position(cell(row, column));
			plants->add_child(instance);
			instances.push_back(instance);
		}
		String text = vformat("%s  (species %d)", one->common_name, one->id);
		if (one->form == PlantSpecies::BROADLEAF) {
			text += vformat("\n%s leaf, %d limbs", LEAF_NAMES[one->leaf_shape], one->limb_count);
		}
		Label3D *tag = memnew(Label3D);
		tag->set_text(text);
		tag->set_font_size(48);
		tag->set_pixel_size(0.0016 * gap);
		tag->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
		tag->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
		tag->set_position(cell(row, -1) + Vector3(0.0, 0.3, 0.0));
		plants->add_child(tag);
		tags.push_back(tag);
		tallest = MAX(tallest, one->height * plant_scale);
	}
	show_view();
}

Vector3 PlantLab::cell(int p_row, int p_column) const {
	return Vector3(((double)p_column - (double)(COLUMNS - 1) * 0.5) * gap, 0.0, -(double)p_row * row_gap);
}

// The globals the plants read (look, autumn, wind), the visibility and the camera, the label.
void PlantLab::show_view() {
	WorldWind::set_realism(detailed ? 1.0 : 0.0);
	WorldWind::set_autumn(autumn ? 1.0 : 0.0);
	WorldWind::set_wind(wind * 0.5, Vector2(1.0, 0.3).normalized());
	const bool orbit = orbiting();
	for (int index = 0; index < (int)instances.size(); index++) {
		instances[index]->set_visible(!orbit || index == focus_row * COLUMNS + focus_column);
	}
	for (Label3D *tag : tags) {
		tag->set_visible(!orbit);
	}
	if (orbit) {
		place_orbit_camera();
	} else {
		place_overview_camera();
	}
	finish_framing();
	sync_mouse();
	update_label();
}

// Heights and distances follow the size of the plant (a mushroom is a few centimetres).
PlantLab::Framing PlantLab::framing() const {
	const Ref<PlantSpecies> &one = species[focus_row];
	const double tall = one->height * plant_scale;
	switch (view) {
		case TRUNK:
			return { CLAMP(tall * 0.35, 0.12, 1.5 * plant_scale), CLAMP(tall * 4.0, 1.5, 5.0 * plant_scale), 0.0 };
		case CROWN:
			return { tall * 0.68, MAX(tall * 1.6, 2.0), 0.05 };
		case BRANCHES: {
			const double join = one->height * one->bare * plant_scale; // where the limbs leave the trunk
			const double close = MAX(tall * 0.28, 1.5);
			return { join + close * 0.1, close * 1.5, 0.0 };
		}
	}
	return { tall * 0.45, MAX(tall * 1.8, 1.2), 0.15 };
}

void PlantLab::place_orbit_camera() {
	const Framing frame = framing();
	const Vector3 target = cell(focus_row, focus_column) + Vector3(0.0, frame.height, 0.0);
	const Vector3 offset(Math::sin(orbit_yaw) * Math::cos(orbit_pitch), Math::sin(orbit_pitch), Math::cos(orbit_yaw) * Math::cos(orbit_pitch));
	Vector3 at = target + offset * (real_t)(frame.distance * zoom);
	at.y = MAX((double)at.y, 0.05); // not under the ground
	camera->set_position(at);
	camera->look_at(target);
}

// From above and in front, so every row shows over the one before it.
void PlantLab::place_overview_camera() {
	const double width = (double)(COLUMNS - 1) * gap;
	const Vector3 centre(0.0, tallest * 0.3, -(double)MAX((int)species.size() - 1, 0) * row_gap * 0.5);
	const double back = MAX(width * 0.62, tallest * 2.4) + (double)species.size() * row_gap * 0.35;
	camera->set_position(centre + Vector3(0.0, back * 0.55, back * 0.85));
	camera->look_at(centre);
}

// Remembers where this view puts the camera; a free camera stays where it is.
void PlantLab::finish_framing() {
	frame_pose = camera->get_global_transform();
	if (free_camera) {
		camera->set_global_transform(free_pose);
	}
}

void PlantLab::sync_mouse() {
	const bool captured = orbiting() && mouse_turns && !free_camera;
	Input::get_singleton()->set_mouse_mode(captured ? Input::MOUSE_MODE_CAPTURED : Input::MOUSE_MODE_VISIBLE);
}

void PlantLab::set_free_camera(bool p_on) {
	free_camera = p_on;
	flying = false;
	if (p_on) {
		free_pose = camera->get_global_transform();
		yaw = camera->get_rotation().y;
		pitch = camera->get_rotation().x;
	} else {
		camera->set_global_transform(frame_pose);
	}
	sync_mouse();
}

// The view's own angle and distance again (and the free camera back on the view).
void PlantLab::reset_camera() {
	orbit_yaw = 0.4;
	orbit_pitch = orbiting() ? framing().pitch : 0.15;
	zoom = 1.0;
	show_view();
	free_pose = frame_pose;
	camera->set_global_transform(frame_pose);
	yaw = camera->get_rotation().y;
	pitch = camera->get_rotation().x;
}

// The previous / next individual, through every plant of every row.
void PlantLab::step_individual(int p_step) {
	const int count = (int)species.size() * COLUMNS;
	if (count > 0) {
		const int index = Math::posmod(focus_row * COLUMNS + focus_column + p_step, count);
		focus_row = index / COLUMNS;
		focus_column = index % COLUMNS;
	}
}

void PlantLab::_process(double p_delta) {
	if (!free_camera) {
		return;
	}
	const Vector3 move(held(KEY_D) - held(KEY_A), held(KEY_E) - held(KEY_Q), held(KEY_S) - held(KEY_W));
	if (move == Vector3()) {
		return;
	}
	const double fast = held(KEY_SHIFT) > 0.0 ? 3.0 : 1.0;
	const Vector3 world_move = camera->get_global_basis().xform(Vector3(move.x, 0.0, move.z)) + Vector3(0, move.y, 0);
	camera->set_global_position(camera->get_global_position() + world_move.normalized() * (real_t)(fly_speed * fast * p_delta));
	free_pose = camera->get_global_transform();
}

void PlantLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (free_camera) {
		free_camera_input(p_event);
	} else if (orbiting()) {
		orbit_input(p_event);
	}
}

void PlantLab::orbit_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			zoom = MAX(zoom * 0.9, 0.15);
			show_view();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			zoom = MIN(zoom * 1.1, 5.0);
			show_view();
		}
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	const Input *input = Input::get_singleton();
	if (motion.is_valid() && (input->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED || input->is_mouse_button_pressed(MOUSE_BUTTON_LEFT))) {
		orbit_yaw -= motion->get_relative().x * TURN_SPEED;
		orbit_pitch = CLAMP(orbit_pitch + motion->get_relative().y * TURN_SPEED, -0.3, 1.45);
		place_orbit_camera();
		finish_framing();
	}
}

void PlantLab::free_camera_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MOUSE_BUTTON_RIGHT) {
			flying = button->is_pressed();
			Input::get_singleton()->set_mouse_mode(flying ? Input::MOUSE_MODE_CAPTURED : Input::MOUSE_MODE_VISIBLE);
		} else if (button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			fly_speed = MIN(fly_speed * 1.25, 200.0);
		} else if (button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			fly_speed = MAX(fly_speed / 1.25, 0.2);
		}
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && flying) {
		yaw -= motion->get_relative().x * 0.003;
		pitch = CLAMP(pitch - motion->get_relative().y * 0.003, -1.5, 1.5);
		camera->set_rotation(Vector3(pitch, yaw, 0.0));
		free_pose = camera->get_global_transform();
	}
}

void PlantLab::update_label() {
	String where;
	if (orbiting()) {
		const Ref<PlantSpecies> &one = species[focus_row];
		String crown;
		if (form == PlantSpecies::BROADLEAF) {
			crown = vformat(" leaf: %s", LEAF_NAMES[one->leaf_shape]);
			if (kind >= 0) {
				crown += vformat(" as %s", KINDS[kind]);
			}
		}
		where = vformat("  %s: %s%s  plant %d of %d", VIEW_NAMES[view], one->common_name, crown, focus_row * COLUMNS + focus_column + 1,
				(int64_t)species.size() * COLUMNS);
		if (lod == 1 && (form == PlantSpecies::BROADLEAF || form == PlantSpecies::CONIFER)) {
			where += "  [distance version]";
		}
	}
	label->set_text(vformat("%s  world seed %d  %s%s  %d species  wind: %s%s%s\n", PlantSpecies::form_names()[form], world_seed, detailed ? "realistic" : "low-poly",
							autumn ? "  autumn" : "", (int64_t)species.size(), WINDS[wind], free_camera ? "  FREE CAMERA" : "", where) +
			"[Left / Right] plant  [Up / Down] species  [mouse] turn around it  [wheel] zoom  [M] mouse free\n"
			"[C] view  [F] form  [G] new species  [V] new individuals  [L] realistic  [U] autumn  [T] wind  [H] leaves  [R] reset camera\n"
			"[X] free camera: W A S D fly, Q down, E up, Shift fast, wheel speed, hold right mouse to look");
}

void PlantLab::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	const Key code = key->get_keycode();
	if (free_camera && (code == KEY_W || code == KEY_A || code == KEY_S || code == KEY_D || code == KEY_Q || code == KEY_E)) {
		return; // these fly the camera in free mode (the lab's A and D wait; L and U do the same)
	}
	const int forms = PlantSpecies::form_names().size();
	bool build = false;
	switch (code) {
		case KEY_F:
			form = (form + (key->is_shift_pressed() ? forms - 1 : 1)) % forms;
			generate_species();
			build = true;
			break;
		case KEY_G:
			world_seed = UtilityFunctions::randi() % 100000;
			generate_species();
			build = true;
			break;
		case KEY_V:
			roll_variants();
			build = true;
			break;
		case KEY_D:
		case KEY_L:
			detailed = !detailed;
			build = true;
			break;
		case KEY_A:
		case KEY_U:
			autumn = !autumn;
			break;
		case KEY_T:
			wind = (wind + 1) % 3;
			break;
		case KEY_H:
			leafless = !leafless;
			build = true;
			break;
		case KEY_B:
			lod = 1 - lod;
			build = true;
			break;
		case KEY_K:
			kind = (kind + 2) % (KIND_COUNT + 1) - 1;
			generate_species();
			build = true;
			break;
		case KEY_C:
			view = (view + 1) % VIEW_COUNT;
			break;
		case KEY_X:
			set_free_camera(!free_camera);
			break;
		case KEY_R:
			reset_camera();
			return;
		case KEY_M:
		case KEY_ESCAPE:
			mouse_turns = code == KEY_M && !mouse_turns;
			break;
		case KEY_LEFT:
			step_individual(-1);
			break;
		case KEY_RIGHT:
			step_individual(1);
			break;
		case KEY_UP:
			focus_row = MAX(focus_row - 1, 0);
			break;
		case KEY_DOWN:
			focus_row = MIN(focus_row + 1, MAX((int)species.size() - 1, 0));
			break;
		default:
			return;
	}
	if (build) {
		rebuild();
	} else {
		show_view();
	}
}

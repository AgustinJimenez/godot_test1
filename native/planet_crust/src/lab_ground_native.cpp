#include "lab_ground_native.h"

#include "flora_meshes_native.h"
#include "lab_script.h"
#include "lab_stage_native.h"
#include "planet_scatter_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
constexpr double SIZE = 12.0; // m: the side of the patch
const Vector3 MIDDLE(0.0, 0.0, -2.0);

struct Soil {
	const char *name;
	Color colour;
	double iron, organic, stones, depth, pale; // pale: the rock it came from
};
const Soil SOILS[] = {
	{ "laterite", Color(0.55, 0.27, 0.17), 0.9, 0.45, 0.7, 0.4, 0.35 },
	{ "brown", Color(0.38, 0.27, 0.17), 0.15, 0.55, 0.5, 0.6, 0.4 },
	{ "sand", Color(0.78, 0.68, 0.46), 0.1, 0.3, 0.25, 0.5, 0.6 },
	{ "black", Color(0.17, 0.12, 0.09), 0.0, 0.9, 0.2, 0.9, 0.3 },
	{ "grey", Color(0.46, 0.44, 0.4), 0.0, 0.45, 0.8, 0.3, 0.7 },
	{ "forest", Color(0.22, 0.16, 0.1), 0.05, 0.8, 0.3, 0.8, 0.4 },
};

const Soil &soil_of(const String &p_name) {
	for (const Soil &soil : SOILS) {
		if (p_name == soil.name) {
			return soil;
		}
	}
	return SOILS[0];
}

enum Remakes { VIEW, SUN, STONES, GROUND, SHADER }; // what a slider changes

struct Row {
	const char *key, *label;
	double low, high, step;
	Remakes remakes;
	double start; // (stones, iron, organic, pale and depth start as the soil has them)
};
const Row ROWS[] = {
	{ "sun_elevation", "sun height (deg)", 2.0, 88.0, 1.0, SUN, 38.0 },
	{ "sun_azimuth", "sun direction (deg)", 0.0, 360.0, 1.0, SUN, 215.0 },
	{ "detail", "ground detail (0-3)", 0.0, 3.0, 1.0, GROUND, 1.0 },
	{ "strength", "detail strength", 0.0, 1.0, 0.05, GROUND, 0.8 },
	{ "stones", "how stony", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "iron", "iron (red soil)", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "organic", "organic matter", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "pale", "pale rock", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "woodland", "woodland (litter of leaves, twigs)", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "sand_ripples", "sand: ripples", 0.0, 1.0, 0.05, SHADER, 1.0 },
	{ "sand_ripple_height", "sand: ripple height (m)", 0.0, 0.03, 0.001, SHADER, 0.02 },
	{ "sand_ripple_length", "sand: ripple spacing (m)", 0.03, 0.3, 0.005, SHADER, 0.24 },
	{ "sand_swell_height", "sand: hummock height (m)", 0.0, 0.25, 0.01, SHADER, 0.05 },
	{ "sand_glitter", "sand: glitter", 0.0, 1.0, 0.05, SHADER, 0.35 },
	{ "sand_wind_turn", "sand: wind turn (rad)", -1.57, 1.57, 0.05, SHADER, 0.0 },
	{ "depth", "soil depth", 0.0, 1.0, 0.05, GROUND, 0.0 },
	{ "spacing", "stone grid (m)", 0.04, 0.4, 0.01, STONES, 0.12 },
	{ "density", "stone odds", 0.0, 3.0, 0.1, STONES, 1.0 },
	{ "tilt", "lean the patch (-90 = cliff)", -90.0, 90.0, 1.0, GROUND, 0.0 },
	{ "seed", "patch (seed)", 1.0, 99.0, 1.0, GROUND, 1.0 },
	{ "fov", "field of view", 20.0, 100.0, 1.0, VIEW, 55.0 },
	{ "mosaic_strength", "mosaic: strength", 0.0, 1.0, 0.05, SHADER, 0.9 },
	{ "mosaic_big_per_m", "mosaic: large per m", 2.0, 40.0, 0.5, SHADER, 15.0 },
	{ "mosaic_mid_per_m", "mosaic: medium per m", 8.0, 100.0, 1.0, SHADER, 42.0 },
	{ "mosaic_small_per_m", "mosaic: small per m", 30.0, 300.0, 5.0, SHADER, 150.0 },
	{ "mosaic_big_cover", "mosaic: large cover", 0.0, 1.0, 0.05, SHADER, 0.13 },
	{ "mosaic_mid_cover", "mosaic: medium cover", 0.0, 1.0, 0.05, SHADER, 0.42 },
	{ "mosaic_angular", "mosaic: sharpness", 0.0, 1.0, 0.05, SHADER, 0.8 },
	{ "mosaic_gap", "mosaic: dark gaps", 0.0, 1.0, 0.05, SHADER, 0.75 },
	{ "mosaic_tilt", "mosaic: plate lean", 0.0, 2.0, 0.05, SHADER, 1.4 },
	{ "mosaic_tone", "mosaic: tone spread", 0.0, 1.0, 0.05, SHADER, 0.7 },
	{ "mosaic_pebbles", "mosaic: pebbles", 0.0, 0.5, 0.01, SHADER, 0.11 },
	{ "mosaic_shadow", "mosaic: plate shadows", 0.0, 1.0, 0.05, SHADER, 0.6 },
	{ "mosaic_side_dark", "mosaic: side darkness", 0.0, 1.0, 0.05, SHADER, 0.35 },
	{ "mosaic_pom_min_steps", "mosaic: parallax steps (down)", 2.0, 12.0, 1.0, SHADER, 3.0 },
	{ "mosaic_pom_max_steps", "mosaic: parallax steps", 3.0, 32.0, 1.0, SHADER, 16.0 },
	{ "scan_blend_depth", "scans: blend softness (height blend)", 0.02, 1.0, 0.02, SHADER, 0.25 },
	{ "mosaic_height", "mosaic: height (m, parallax)", 0.0, 0.15, 0.005, SHADER, 0.055 },
	{ "mosaic_range", "mosaic: parallax range (m)", 1.0, 12.0, 0.5, SHADER, 6.0 },
	{ "mosaic_size_var", "mosaic: size variation", 0.0, 1.0, 0.05, SHADER, 0.7 },
	{ "mosaic_shape_var", "mosaic: shape variation", 0.0, 1.0, 0.05, SHADER, 0.7 },
	{ "mosaic_desat", "mosaic: desaturation", 0.0, 1.0, 0.05, SHADER, 0.6 },
	{ "mosaic_grain", "mosaic: fine grain", 0.0, 1.0, 0.05, SHADER, 0.85 },
	{ "mosaic_relief_light", "mosaic: light follows relief", 0.0, 1.0, 0.05, SHADER, 0.7 },
	{ "mosaic_slab_tilt", "mosaic: leaning tops", 0.0, 1.0, 0.05, SHADER, 0.35 },
	{ "mosaic_top_detail", "mosaic: rough tops", 0.0, 1.0, 0.05, SHADER, 0.3 },
	{ "mosaic_cracks", "mosaic: cracks", 0.0, 1.0, 0.05, SHADER, 0.25 },
	{ "mosaic_veins", "mosaic: veins", 0.0, 1.0, 0.05, SHADER, 0.4 },
	{ "mosaic_dust", "mosaic: dust on tops", 0.0, 1.0, 0.05, SHADER, 0.5 },
	{ "mosaic_side_strata", "mosaic: strata on sides", 0.0, 1.0, 0.05, SHADER, 0.5 },
	{ "mosaic_seed", "mosaic: layout (seed)", 1.0, 99.0, 1.0, SHADER, 1.0 },
	{ "cliff_row_height", "cliff: bed thickness (m)", 0.15, 1.5, 0.01, SHADER, 0.45 },
	{ "cliff_col_width", "cliff: slab width (m)", 0.3, 3.0, 0.05, SHADER, 1.1 },
	{ "cliff_warp", "cliff: edge wander (m)", 0.0, 1.0, 0.01, SHADER, 0.4 },
	{ "cliff_lip", "cliff: lip width (m)", 0.01, 0.3, 0.005, SHADER, 0.09 },
	{ "cliff_terraces", "cliff: terracing", 0.0, 1.0, 0.05, SHADER, 0.5 },
	{ "cliff_cracks", "cliff: cracked slabs", 0.0, 1.0, 0.05, SHADER, 0.55 },
	{ "cliff_sand", "cliff: sand shelves", 0.0, 1.0, 0.05, SHADER, 0.5 },
	{ "cliff_tone", "cliff: tone patches", 0.0, 1.0, 0.05, SHADER, 0.6 },
	{ "cliff_relief", "cliff: relief", 0.0, 4.0, 0.1, SHADER, 1.0 },
	{ "cliff_seed", "cliff: layout (seed)", 1.0, 99.0, 1.0, SHADER, 3.0 },
	{ "cliff_hue", "cliff: sandstone hue", 0.0, 1.0, 0.05, SHADER, 0.5 },
};

struct Layer {
	const char *key, *label; // a switch of the ground material, "chips": the real stones, "scans": the photograph scans
};
const Layer LAYERS[] = { { "chips", "real 3D stones" }, { "mosaic_on", "packed fragments (mosaic)" }, { "scans", "photograph scans (CC0)" }, { "cliff_procedural", "cliff: computed (off: baked pictures)" },
	{ "layer_patches", "colour patches" }, { "layer_bump", "broad bump" }, { "layer_micro", "fine bump" }, { "layer_surface", "rock/soil/sand texture maps" }, { "layer_meadow", "painted meadow and flowers" } };

const char *const ANTIALIASING[] = { "off", "fxaa", "smaa", "taa", "msaa" };

double option(const String &p_key, double p_default) {
	const String given = lab_argument(p_key);
	return given.is_empty() ? p_default : given.to_float();
}

void shader(const String &p_key, const Variant &p_value) {
	PlanetTile::ground_material()->set_shader_parameter(p_key, p_value);
}

bool mouse_down(MouseButton p_button) {
	return Input::get_singleton()->is_mouse_button_pressed(p_button);
}

Label *label(Node *p_parent, const String &p_text, double p_width = 0.0) {
	Label *out = memnew(Label);
	out->set_text(p_text);
	out->set_custom_minimum_size(Vector2(p_width, 0.0));
	p_parent->add_child(out);
	return out;
}
} // namespace

void GroundLab::_ready() {
	Window *root = get_tree()->get_root();
	live = lab_argument("out").is_empty();
	if (live) { // a frame only when something changes, and never more than 60 a second: a still picture does not need the GPU running flat out
		OS::get_singleton()->set_low_processor_usage_mode(true);
		OS::get_singleton()->set_low_processor_usage_mode_sleep_usec(16000);
		Engine::get_singleton()->set_max_fps(60);
	} else {
		const PackedStringArray size = lab_argument("size", "1600x900").split("x");
		root->set_size(Vector2i(size[0].to_int(), size[1].to_int()));
	}
	for (const Row &row : ROWS) {
		values[row.key] = row.start;
	}
	choose_soil(lab_argument("soil", "laterite"));
	const PackedFloat64Array sun_at = lab_argument("sun").split_floats(",", false);
	if (!sun_at.is_empty()) {
		values["sun_elevation"] = sun_at[0];
		values["sun_azimuth"] = sun_at.size() > 1 ? sun_at[1] : 215.0;
	}
	for (auto &entry : values) {
		entry.second = option(entry.first, entry.second);
	}
	chips_on = lab_argument("chips", "1") != "0";

	RenderingServer *server = RenderingServer::get_singleton(); // the globals the planet sets
	server->global_shader_parameter_set("realism", 1.0);
	server->global_shader_parameter_set("snow_cover", 0.0);
	server->global_shader_parameter_set("anchor_from_world", Projection());
	server->global_shader_parameter_set("anchor_wrap", Vector3());
	server->global_shader_parameter_set("anchor_up", Vector3(0, 1, 0));
	server->global_shader_parameter_set("anchor_phase", 0.0);
	server->global_shader_parameter_set("cloud_centre", Vector3(0.0, -20000.0, 0.0));

	chips = memnew(Node3D);
	add_child(chips);
	sun = lab_sun(this, Vector3());
	sun->set_shadow(true);
	sun->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 30.0);
	environment = lab_sky(this, Color(0.62, 0.74, 0.9), Color(0.55, 0.62, 0.75), 0.7);
	camera = memnew(Camera3D);
	camera->set_fov(values["fov"]);
	add_child(camera);
	set_antialiasing(lab_argument("aa", "off"));
	choose_view(lab_argument("view", "eye"));
	pitch = Math::deg_to_rad(option("pitch", Math::rad_to_deg(pitch)));
	distance = option("dist", distance);
	yaw = Math::deg_to_rad(option("yaw", 0.0));
	focus = Vector3(option("fx", focus.x), 0.0, option("fz", focus.z));
	place_camera();
	place_sun();

	for (const Row &row : ROWS) {
		if (row.remakes == SHADER) {
			shader(row.key, values[row.key]);
		}
	}
	for (const Layer &layer : LAYERS) {
		const String on = lab_argument(layer.key);
		if (!on.is_empty() && String(layer.key) != "chips") {
			shader(layer.key, on != "0");
		}
	}
	if (!lab_argument("scan_strength").is_empty()) {
		shader("scan_strength", option("scan_strength", 0.0));
	}
	const int pixels = option("bake", 0.0);
	if (pixels > 0) {
		const double metres = option("bakesize", 12.0);
		bake = memnew(PlanetGroundBake);
		bake->hdr = lab_argument("bakehdr", "1") != "0";
		add_child(bake);
		bake->setup(PlanetTile::ground_material(), pixels, metres);
		send_bake();
		UtilityFunctions::print(vformat("GROUND_LAB bake %d px over %.1f m: %.1f mm a pixel", pixels, metres, metres / pixels * 1000.0));
	}
	dents = PlanetDents::create(PlanetTile::ground_material());
	dents->clock = 1000.0;
	if (!lab_argument("dents").is_empty()) {
		add_footprints();
	}
	rebuild();
	if (live) {
		build_panel();
	}
	String numbers;
	for (const Row &row : ROWS) {
		numbers += vformat(" %s=%s", row.key, String::num(values[row.key], 3));
	}
	UtilityFunctions::print(vformat("GROUND_LAB soil=%s view=%s%s chips=%s", soil_name, lab_argument("view", "eye"), numbers, chips_on));
}

// --- the camera and the light ---

void GroundLab::choose_view(const String &p_view) {
	const struct {
		const char *name;
		double z, pitch, distance;
	} views[] = { { "eye", -0.5, 0.9, 2.2 }, { "low", -2.0, 0.07, 3.8 }, { "top", 0.0, 1.4, 2.4 }, { "macro", 0.0, 0.75, 0.56 }, { "photo", 0.0, 1.54, 0.7 }, // (about 70 cm across)
		{ "down", 0.0, 1.34, 1.5 }, { "far", -2.2, 0.43, 3.9 } };
	for (const auto &view : views) {
		if (p_view == view.name) {
			focus = Vector3(0.0, 0.0, view.z);
			pitch = view.pitch;
			distance = view.distance;
		}
	}
}

void GroundLab::place_camera() {
	camera->look_at_from_position(focus + Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance, focus);
}

void GroundLab::place_sun() {
	const double elevation = Math::deg_to_rad(values["sun_elevation"]), azimuth = Math::deg_to_rad(values["sun_azimuth"]);
	const Vector3 toward(Math::cos(elevation) * Math::sin(azimuth), Math::sin(elevation), Math::cos(elevation) * Math::cos(azimuth));
	RenderingServer::get_singleton()->global_shader_parameter_set("cloud_sun_world", toward);
	sun->look_at_from_position(Vector3(), -toward);
}

// For this run only (not saved with the game's graphics settings).
void GroundLab::set_antialiasing(const String &p_mode) {
	Viewport *viewport = get_tree()->get_root();
	viewport->set_use_taa(p_mode == "taa");
	viewport->set_screen_space_aa(p_mode == "fxaa" ? Viewport::SCREEN_SPACE_AA_FXAA : p_mode == "smaa" ? Viewport::SCREEN_SPACE_AA_SMAA : Viewport::SCREEN_SPACE_AA_DISABLED);
	viewport->set_msaa_3d(p_mode == "msaa" ? Viewport::MSAA_4X : Viewport::MSAA_DISABLED);
}

// The view as the command line options that bring it back.
String GroundLab::view_text() const {
	const Vector3 at = camera->get_global_position();
	const Viewport *viewport = get_tree()->get_root();
	return vformat("pitch=%.1f yaw=%.1f dist=%.2f fx=%.2f fz=%.2f fov=%.0f view=far  (camera height %.3f m, at %.2f %.2f %.2f, ground detail %.0f, aa %s)", Math::rad_to_deg(pitch), Math::rad_to_deg(yaw), distance, focus.x, focus.z,
			camera->get_fov(), at.y, at.x, at.y, at.z, values.at("detail"), viewport->is_using_taa() ? "taa" : (viewport->get_msaa_3d() != Viewport::MSAA_DISABLED ? "msaa" : "off"));
}

// --- the ground ---

void GroundLab::choose_soil(const String &p_name) {
	const Soil &soil = soil_of(p_name);
	soil_name = p_name;
	const std::pair<const char *, double> numbers[] = { { "iron", soil.iron }, { "organic", soil.organic }, { "stones", soil.stones }, { "depth", soil.depth }, { "pale", soil.pale } };
	for (const auto &entry : numbers) {
		values[entry.first] = entry.second;
		const auto found = sliders.find(entry.first);
		if (found != sliders.end()) {
			found->second.slider->set_value_no_signal(entry.second);
			found->second.number->set_text(vformat("%.2f", entry.second));
		}
	}
}

void GroundLab::rebuild() {
	RenderingServer::get_singleton()->global_shader_parameter_set("ground_detail", values["detail"]);
	if (ground != nullptr) {
		ground->queue_free();
	}
	ground = make_ground();
	add_child(ground);
	const Basis lean(Vector3(1, 0, 0), -Math::deg_to_rad(values["tilt"]));
	for (Node3D *node : { ground, chips }) {
		node->set_transform(Transform3D(lean, MIDDLE - lean.xform(MIDDLE)));
	}
	shader("detail_strength", values["strength"]);
	rebuild_chips();
}

// 96 x 96 quads, every vertex with the soil's numbers (what PlanetTile and the crust give the real ground).
MeshInstance3D *GroundLab::make_ground() const {
	constexpr int CELLS = 96;
	const Color colour = soil_of(soil_name).colour;
	const auto byte = [](double p_share) { return (uint8_t)(p_share * 255.0); };
	const uint8_t smooth[4] = { byte(colour.r), byte(colour.g), byte(colour.b), byte(values.at("organic")) };
	const uint8_t geology[4] = { byte(0.6), byte(0.5), byte(values.at("pale")), byte(0.3) };
	const uint8_t lie[4] = { byte(values.at("stones")), byte(values.at("depth")), 0, byte(CLAMP(0.5 + 0.5 * (values.at("woodland") - (soil_name == "sand" ? 1.0 : 0.0)), 0.01, 1.0)) };
	PackedVector3Array vertices, normals;
	PackedColorArray colours;
	PackedByteArray custom[3];
	PackedInt32Array indices;
	Ref<FastNoiseLite> noise;
	noise.instantiate();
	noise->set_seed((int)values.at("seed"));
	noise->set_frequency(0.08);
	for (int row = 0; row <= CELLS; row++) {
		for (int column = 0; column <= CELLS; column++) {
			const double x = ((double)column / CELLS - 0.5) * SIZE, z = ((double)row / CELLS - 0.5) * SIZE + MIDDLE.z;
			vertices.push_back(Vector3(x, 0.025 * noise->get_noise_2d(x, z), z)); // (a very gentle swell)
			normals.push_back(Vector3(0, 1, 0));
			colours.push_back(Color(colour.r, colour.g, colour.b, values.at("iron")));
			for (int k = 0; k < 4; k++) {
				custom[0].push_back(smooth[k]);
				custom[1].push_back(geology[k]);
				custom[2].push_back(lie[k]);
			}
			if (row < CELLS && column < CELLS) {
				const int i = row * (CELLS + 1) + column, below = i + CELLS + 1;
				for (const int index : { i, i + 1, below, i + 1, below + 1, below }) {
					indices.push_back(index);
				}
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = colours;
	arrays[Mesh::ARRAY_CUSTOM0] = custom[0];
	arrays[Mesh::ARRAY_CUSTOM1] = custom[1];
	arrays[Mesh::ARRAY_CUSTOM2] = custom[2];
	arrays[Mesh::ARRAY_INDEX] = indices;
	const int64_t rgba = Mesh::ARRAY_CUSTOM_RGBA8_UNORM;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(),
			BitField<Mesh::ArrayFormat>((rgba << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) | (rgba << Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT) | (rgba << Mesh::ARRAY_FORMAT_CUSTOM2_SHIFT)));
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(mesh);
	instance->set_material_override(PlanetTile::ground_material());
	return instance;
}

// The real small stones, placed as the planet places them, with the same shadows.
void GroundLab::rebuild_chips() {
	const TypedArray<Node> old = chips->get_children();
	for (int64_t i = 0; i < old.size(); i++) {
		Object::cast_to<Node>(old[i])->queue_free();
	}
	if (!chips_on) {
		return;
	}
	constexpr int CELLS = 12;
	PackedVector3Array positions;
	PackedFloat32Array field;
	for (int row = 0; row < CELLS + 3; row++) {
		for (int column = 0; column < CELLS + 3; column++) {
			positions.push_back(Vector3(((double)(column - 1) / CELLS - 0.5) * SIZE, 0.0, ((double)(row - 1) / CELLS - 0.5) * SIZE + MIDDLE.z));
			field.push_back(1.0 - values["stones"]); // (the more stones, the less grass: the more chips)
		}
	}
	Ref<PlanetScatterNative> scatter;
	scatter.instantiate();
	const Array buffers = scatter->gravel_chunk(positions, field, CELLS, SIZE, 0.0, 0.0, SIZE, SIZE, values["spacing"], values["density"], (int64_t)values["seed"], FloraMeshes::CHIP_VARIANTS);
	const bool shadows = lab_argument("no_patch").is_empty();
	PackedStringArray counts;
	for (int64_t variant = 0; variant < buffers.size(); variant++) {
		const PackedFloat32Array buffer = buffers[variant];
		counts.push_back(String::num_int64(buffer.size() / 16));
		if (buffer.is_empty()) {
			continue;
		}
		Ref<MultiMesh> many;
		many.instantiate();
		many->set_transform_format(MultiMesh::TRANSFORM_3D);
		many->set_use_colors(true);
		many->set_mesh(FloraMeshes::chip(variant));
		many->set_instance_count(buffer.size() / 16);
		many->set_buffer(buffer);
		MultiMeshInstance3D *instance = memnew(MultiMeshInstance3D);
		instance->set_multimesh(many);
		instance->set_material_override(FloraMeshes::chip_material());
		chips->add_child(instance);
		if (shadows) {
			chips->add_child(FloraMeshes::chip_shadow(buffer));
		}
	}
	UtilityFunctions::print("GROUND_LAB stones ", String(", ").join(counts));
}

// New footprints near the camera and older ones further away.
void GroundLab::add_footprints() {
	const double oldest = option("dent_age", 150.0);
	for (int step = 0; step < 9; step++) {
		const double side = step % 2 == 0 ? 1.0 : -1.0;
		dents->add(PackedFloat64Array({ 0.11 * side, 0.0, -3.0 + 0.85 * step }), Vector3(0, 0, -1), Vector3(0, 1, 0), side, oldest * (8 - step) / 8.0);
	}
}

void GroundLab::send_bake() {
	for (const auto &entry : values) {
		if (entry.first.begins_with("mosaic_")) {
			bake->set_parameter(entry.first, entry.second);
		}
	}
}

// The baked picture follows the focus.
void GroundLab::follow_bake() {
	if (bake == nullptr) {
		return;
	}
	if (bake_dirty && !mouse_down(MOUSE_BUTTON_LEFT)) {
		bake_dirty = false;
		send_bake();
	}
	Vector2 centre(focus.z, focus.x);
	const PackedFloat64Array away = lab_argument("bake_scroll").split_floats(",", false);
	if (away.size() == 2 && frames < 2 && !live) {
		centre += Vector2(away[1], away[0]);
	}
	bake->follow(centre, lab_argument("bake_redraw").is_empty() ? 1 : frames + 2); // (a new key every frame: all of the picture is drawn every frame)
}

// --- the panel ---

void GroundLab::build_panel() {
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_position(Vector2(10.0, 10.0));
	layer->add_child(panel);
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_custom_minimum_size(Vector2(370.0, MIN(get_tree()->get_root()->get_size().y - 30.0, 760.0)));
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	panel->add_child(scroll);
	VBoxContainer *column = memnew(VBoxContainer);
	column->set_custom_minimum_size(Vector2(345.0, 0.0));
	scroll->add_child(column);
	OptionButton *soils = memnew(OptionButton);
	for (const Soil &soil : SOILS) {
		soils->add_item(soil.name);
		if (soil_name == soil.name) {
			soils->select(soils->get_item_count() - 1);
		}
	}
	soils->connect("item_selected", callable_mp(this, &GroundLab::on_soil));
	column->add_child(soils);
	readout = label(column, "");
	readout->add_theme_font_size_override("font_size", 13);
	HBoxContainer *line = memnew(HBoxContainer);
	column->add_child(line);
	label(line, "antialiasing");
	OptionButton *smoothing = memnew(OptionButton);
	for (const char *mode : ANTIALIASING) {
		smoothing->add_item(mode);
		if (lab_argument("aa", "off") == mode) {
			smoothing->select(smoothing->get_item_count() - 1);
		}
	}
	smoothing->connect("item_selected", callable_mp(this, &GroundLab::on_antialiasing));
	line->add_child(smoothing);
	const auto tick = [column](const String &p_text, bool p_on, const Callable &p_toggled) {
		CheckBox *box = memnew(CheckBox);
		box->set_text(p_text);
		box->set_pressed_no_signal(p_on);
		box->connect("toggled", p_toggled);
		column->add_child(box);
	};
	const std::pair<const char *, const char *> effects[] = { { "ssao_enabled", "screen space occlusion (SSAO)" }, { "glow_enabled", "glow" }, { "ssr_enabled", "reflections (SSR)" }, { "fog_enabled", "fog" },
		{ "volumetric_fog_enabled", "volumetric fog" }, { "sdfgi_enabled", "global illumination (SDFGI)" } };
	for (const auto &effect : effects) {
		tick(effect.second, environment->get(effect.first), Callable(environment.ptr(), vformat("set_%s", effect.first)));
	}
	label(column, "layers (untick to hide)");
	for (const Layer &one : LAYERS) {
		tick(one.label, String(one.key) != "chips" || chips_on, callable_mp(this, &GroundLab::on_layer).bind(String(one.key)));
	}
	for (const Row &row : ROWS) {
		line = memnew(HBoxContainer);
		column->add_child(line);
		label(line, row.label, 150.0);
		HSlider *slider = memnew(HSlider);
		slider->set_min(row.low);
		slider->set_max(row.high);
		slider->set_step(row.step);
		slider->set_value(values[row.key]);
		slider->set_custom_minimum_size(Vector2(120.0, 0.0));
		slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		slider->connect("value_changed", callable_mp(this, &GroundLab::on_slider).bind(String(row.key)));
		line->add_child(slider);
		sliders[row.key] = { slider, label(line, vformat("%.2f", slider->get_value()), 44.0) };
	}
	label(column, "drag: orbit   wheel: zoom   middle drag: move focus   C: copy the view");
}

void GroundLab::on_slider(double p_value, const String &p_key) {
	values[p_key] = p_value;
	sliders[p_key].number->set_text(vformat("%.2f", p_value));
	for (const Row &row : ROWS) {
		if (p_key != row.key) {
			continue;
		}
		switch (row.remakes) {
			case VIEW:
				camera->set_fov(p_value);
				break;
			case SUN:
				place_sun();
				break;
			case STONES:
				chips_wanted = true;
				break;
			case GROUND:
				rebuild_wanted = true;
				break;
			case SHADER:
				shader(p_key, p_value);
				bake_dirty = bake_dirty || p_key.begins_with("mosaic_");
				break;
		}
	}
}

void GroundLab::on_soil(int p_index) {
	choose_soil(SOILS[p_index].name);
	rebuild();
}

void GroundLab::on_antialiasing(int p_index) {
	set_antialiasing(ANTIALIASING[p_index]);
}

void GroundLab::on_layer(bool p_on, const String &p_layer) {
	if (p_layer == "chips") {
		chips_on = p_on;
		rebuild_chips();
	} else if (p_layer == "scans") {
		shader("scan_strength", p_on ? 0.85 : 0.0);
	} else {
		shader(p_layer, p_on);
	}
}

void GroundLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (!live) {
		return;
	}
	const Ref<InputEventKey> key = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMouseButton> button = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == KEY_C) {
		DisplayServer::get_singleton()->clipboard_set(view_text());
		UtilityFunctions::print("GROUND_LAB_VIEW ", view_text());
	} else if (motion.is_valid()) {
		const Vector2 moved = motion->get_relative();
		if (mouse_down(MOUSE_BUTTON_LEFT) || mouse_down(MOUSE_BUTTON_RIGHT)) {
			yaw -= moved.x * 0.005;
			pitch = CLAMP(pitch + moved.y * 0.005, 0.05, 1.55);
		} else if (mouse_down(MOUSE_BUTTON_MIDDLE)) {
			const Vector3 side(Math::cos(yaw), 0.0, -Math::sin(yaw)), ahead(-Math::sin(yaw), 0.0, -Math::cos(yaw));
			focus += (ahead * moved.y - side * moved.x) * 0.002 * distance;
		}
	} else if (button.is_valid() && button->is_pressed()) {
		const double zoom = button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? 0.9 : button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN ? 1.1 : 1.0;
		distance = CLAMP(distance * zoom, 0.25, 14.0);
	}
}

// --- every frame ---

void GroundLab::_process(double p_delta) {
	dents->update(p_delta, focus);
	if (live) {
		place_camera();
		readout->set_text(view_text().replace("  (", "\n("));
		follow_bake();
		if (!mouse_down(MOUSE_BUTTON_LEFT)) {
			if (rebuild_wanted) {
				rebuild();
			} else if (chips_wanted) {
				rebuild_chips();
			}
			rebuild_wanted = chips_wanted = false;
		}
		return;
	}
	yaw += Math::deg_to_rad(option("sweep", 0.0));
	place_camera();
	follow_bake();
	frames++;
	const String ssao = lab_argument("ssao");
	if (frames == 3 && !ssao.is_empty()) {
		environment->set_ssao_enabled(ssao != "0");
		environment->set_ssil_enabled(ssao != "0");
	}
	if (frames == (int)option("frames", 40.0)) {
		save_picture();
	}
}

void GroundLab::save_picture() {
	Ref<Image> image = get_tree()->get_root()->get_texture()->get_image();
	const String path = lab_argument("ref");
	const Ref<Image> photo = !path.is_empty() && FileAccess::file_exists(path) ? Image::load_from_file(path) : Ref<Image>();
	if (photo.is_valid()) {
		photo->convert(Image::FORMAT_RGB8);
		image->convert(Image::FORMAT_RGB8);
		photo->resize((int)(photo->get_width() * ((double)image->get_height() / photo->get_height())), image->get_height(), Image::INTERPOLATE_LANCZOS);
		const Ref<Image> both = Image::create(image->get_width() + photo->get_width(), image->get_height(), false, Image::FORMAT_RGB8);
		both->blit_rect(image, Rect2i(Vector2i(), image->get_size()), Vector2i());
		both->blit_rect(photo, Rect2i(Vector2i(), photo->get_size()), Vector2i(image->get_width(), 0));
		image = both;
	}
	image->save_png(lab_argument("out"));
	get_tree()->quit();
}

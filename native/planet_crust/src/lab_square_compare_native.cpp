#include "lab_square_compare_native.h"

#include "bakers_native.h"
#include "flora_meshes_native.h"
#include "planet_support_native.h"

#include <godot_cpp/classes/base_button.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

constexpr const char *PHOTOS = "res://tools/bark/bark_downloads/%s_%s";
constexpr const char *GROOVES = "PLANET_BARK_GROOVES";
constexpr const char *BOULDER = "rock_boulder_dry";
constexpr int RESOLUTIONS[3] = { 512, 1024, 2048 };

// `rock`: the slot of the rock array and `bark`: the bark kind of the plant shader, for the surfaces that also have an object (O).
struct Surface {
	const char *label;
	const char *photo;
	const char *kind;
	const char *baked;
	int rock = -1;
	int bark = -1;
};
constexpr Surface SURFACES[] = {
	{ "oak bark (willow photo)", "bark_willow_02", "bark", "bark_willow_02", -1, 0 },
	{ "maple bark", "trident_maple_bark", "bark", "trident_maple_bark", -1, 4 },
	{ "cedar bark", "japanese_cedar_bark", "bark", "japanese_cedar_bark", -1, 6 },
	{ "ash bark", "tree_bark_03", "bark", "tree_bark_03", -1, 3 },
	{ "pine bark", "pine_bark", "bark", "pine_bark", -1, 2 },
	{ "palm bark (rings)", "palm_tree_bark", "ring", "palm_tree_bark", -1, 5 },
	{ "leaf litter", "forest_leaves_03", "litter", "" },
	{ "gravel", "gravel_soil", "chip", "gravel_soil" },
	{ "red soil", "red_soil", "soil", "red_soil" },
	{ "rock: boulder", BOULDER, "lump", BOULDER, 0 },
	{ "rock: face", "rock_face_04", "lump", "rock_face_04", 1 },
	{ "rock: mottled", "rock_08", "lump", "rock_08", 2 },
	{ "rock: webbed", "rock_06", "lump", "rock_06", 3 },
	{ "rock: pitted (cells)", "rock_pitted_mossy", "plate", "rock_pitted_mossy", 4 },
	{ "wood boards", "oak_wood_planks", "wood", "oak_wood_planks" },
};
constexpr int SURFACE_COUNT = std::size(SURFACES);

Ref<Image> photograph(const String &p_name, const char *p_map) {
	return Image::load_from_file(vformat(PHOTOS, p_name, p_map));
}

Ref<ImageTexture> texture_of(const Ref<Image> &p_image) {
	return p_image.is_valid() ? ImageTexture::create_from_image(p_image) : Ref<ImageTexture>();
}

// The lowest and highest value of a height picture.
Vector2 range_of(const Ref<Image> &p_image) {
	if (p_image.is_null()) {
		return Vector2(0.0, 1.0);
	}
	const Ref<Image> small = p_image->duplicate();
	small->resize(96, 96, Image::INTERPOLATE_BILINEAR);
	double low = 1.0, high = 0.0;
	for (int y = 0; y < 96; y++) {
		for (int x = 0; x < 96; x++) {
			const double value = small->get_pixel(x, y).r;
			low = MIN(low, value);
			high = MAX(high, value);
		}
	}
	return Vector2(low, MAX(high, low + 0.001));
}

// The six slots of the rock array all hold this picture (rock_force picks the slot).
Ref<Texture2DArray> rock_array(const Ref<Image> &p_image) {
	const Ref<Image> layer = p_image->duplicate();
	layer->convert(Image::FORMAT_RGBA8);
	layer->generate_mipmaps();
	TypedArray<Ref<Image>> layers;
	for (int slot = 0; slot < 6; slot++) {
		layers.push_back(layer);
	}
	Ref<Texture2DArray> array;
	array.instantiate();
	array->create_from_images(layers);
	return array;
}

String number_text(int p_index, double p_value) {
	return vformat("%s  %.3f", Array(BoulderParams::list()[p_index])[0], p_value);
}

template <typename T>
T *without_focus() { // (no control takes the keyboard focus, so the arrow keys still change the surface)
	T *made = memnew(T);
	made->set_focus_mode(Control::FOCUS_NONE);
	return made;
}

} // namespace

void SquareCompareViewer::_ready() {
	set_anchors_preset(PRESET_FULL_RECT);
	ColorRect *back = memnew(ColorRect);
	back->set_color(Color(0.12, 0.12, 0.13));
	back->set_anchors_preset(PRESET_FULL_RECT);
	back->set_mouse_filter(MOUSE_FILTER_IGNORE); // (a drag on the object view must reach _input)
	add_child(back);
	VBoxContainer *column = memnew(VBoxContainer);
	column->set_anchors_preset(PRESET_FULL_RECT);
	column->add_theme_constant_override("separation", 6);
	add_child(column);
	title = memnew(Label);
	title->add_theme_font_size_override("font_size", 20);
	title->set_clip_text(true); // (a long or changing title must not change the layout)
	title->set_custom_minimum_size(Vector2(0.0, 28.0));
	title->set_h_size_flags(SIZE_EXPAND_FILL);
	title->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	column->add_child(title);
	column->add_child(build_settings());
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_v_size_flags(SIZE_EXPAND_FILL);
	row->add_theme_constant_override("separation", 10);
	column->add_child(row);
	left = add_square(row);
	right = add_square(row);
	for (Side &side : sides) {
		side = add_object_view(row);
	}
	build_panel();
	read_arguments();
	task = play();
}

void SquareCompareViewer::read_arguments() {
	index = CLAMP((int)lab_argument("--surface", "0").to_int(), 0, SURFACE_COUNT - 1);
	shot = lab_argument("--shot");
	save_maps = lab_argument("--save-maps");
	const Array numbers = BoulderParams::list();
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (const String &argument : args) { // (as many --param as wanted)
		if (argument.begins_with("--param=")) {
			const PackedStringArray pair = argument.substr(8).split(":");
			for (int i = 0; i < numbers.size(); i++) {
				if (pair.size() > 1 && String(Array(numbers[i])[0]) == pair[0]) {
					BoulderParams::set_value(i, pair[1].to_float());
				}
			}
		}
	}
	object_mode = lab_flag("--object");
	seed_value = lab_argument("--seed", "1").to_float();
	resolution = lab_argument("--res", "1024").to_int();
	if (lab_flag("--no-match")) {
		ColourMatch::set_enabled(false);
	}
	turn = !lab_flag("--no-turn");
	pom = !lab_flag("--no-pom");
	pom_depth = lab_argument("--pom-depth", "0.05").to_float();
	variant = lab_argument("--variant", "0").to_int();
	const PackedStringArray angles = lab_argument("--orbit").split(",");
	if (angles.size() >= 3) {
		orbit = Vector3(angles[0].to_float(), angles[1].to_float(), angles[2].to_float());
	}
	height_mode = lab_flag("--height");
	zoom = lab_argument("--zoom", "1").to_float();
}

LabTask SquareCompareViewer::play() {
	co_await show_surface();
	const int asked = lab_argument("--extra", "0").to_int();
	if (asked > 0) {
		extra = asked;
		apply();
	}
	if (shot.is_empty()) {
		co_return;
	}
	while (object_busy) {
		co_await lab_process_frame(this);
	}
	co_await lab_seconds(this, object_mode ? 1.0 : 0.5);
	get_viewport()->get_texture()->get_image()->save_png(shot);
	const String save_bake = lab_argument("--save-bake");
	if (!save_bake.is_empty()) {
		baked->get_image()->save_png(save_bake);
	}
	get_tree()->quit();
}

TextureRect *SquareCompareViewer::add_square(Control *p_parent) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/world/square_lit.gdshader"));
	TextureRect *square = memnew(TextureRect);
	square->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	square->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	square->set_h_size_flags(SIZE_EXPAND_FILL);
	square->set_v_size_flags(SIZE_EXPAND_FILL);
	square->set_material(material);
	p_parent->add_child(square);
	return square;
}

void SquareCompareViewer::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || busy || object_busy) {
		return;
	}
	switch (key->get_keycode()) {
		case KEY_RIGHT:
			index = (index + 1) % SURFACE_COUNT;
			task = show_surface();
			break;
		case KEY_LEFT:
			index = (index + SURFACE_COUNT - 1) % SURFACE_COUNT;
			task = show_surface();
			break;
		case KEY_H:
			height_mode = !height_mode;
			extra = 0;
			apply();
			break;
		case KEY_M:
			cycle_map();
			break;
		case KEY_O:
			object_mode = !object_mode;
			apply();
			break;
		case KEY_V:
			variant++;
			apply();
			break;
		case KEY_P:
			pom = !pom;
			apply();
			break;
		case KEY_T:
			turn = !turn;
			sync_settings();
			break;
		case KEY_X:
			resolution = resolution < 2000 ? 2048 : 1024;
			start_rebake();
			break;
		case KEY_BRACKETLEFT:
			pom_depth *= 0.5;
			apply();
			break;
		case KEY_BRACKETRIGHT:
			pom_depth *= 2.0;
			apply();
			break;
		case KEY_Z:
			zoom = zoom < 1.5 ? 2.0 : (zoom < 3.0 ? 4.0 : 1.0);
			apply();
			break;
		case KEY_G:
			if (OS::get_singleton()->has_environment(GROOVES)) {
				OS::get_singleton()->unset_environment(GROOVES);
			} else {
				OS::get_singleton()->set_environment(GROOVES, "1");
			}
			task = show_surface();
			break;
		case KEY_C: {
			String text;
			const Array numbers = BoulderParams::list();
			for (int i = 0; i < numbers.size(); i++) {
				text += vformat("%s=%.4f ", Array(numbers[i])[0], BoulderParams::get_value(i));
			}
			DisplayServer::get_singleton()->clipboard_set(text);
		} break;
		case KEY_R:
			BoulderParams::set_values(BoulderParams::defaults());
			for (int i = 0; i < (int)sliders.size(); i++) {
				sliders[i]->set_value(BoulderParams::get_value(i));
			}
			start_rebake();
			break;
		case KEY_ESCAPE:
			get_tree()->quit();
			break;
		default:
			break;
	}
}

LabTask SquareCompareViewer::show_surface() {
	busy = true;
	const Surface &entry = SURFACES[index];
	title->set_text(vformat("%s  [%d/%d]   left: photograph   right: procedural", entry.label, index + 1, SURFACE_COUNT) +
			vformat("   (arrows: surface, H: colour or height, M: other maps, O: object, V: other object, P: parallax %s ([ ] depth %.0f mm), T: turn, G: grooves %s)",
					pom ? "on" : "off", pom_depth * 1000.0, OS::get_singleton()->has_environment(GROOVES) ? "ON" : "off"));
	const Ref<Image> height = photograph(entry.photo, "disp.png");
	photo_colour = texture_of(photograph(entry.photo, "diff.jpg"));
	photo_height = texture_of(height);
	photo_range = range_of(height);
	load_extra_maps(entry.photo);
	const Ref<Image> image = co_await bake(entry.kind, entry.baked);
	baked = ImageTexture::create_from_image(image);
	panel->set_visible(entry.rock == 0 && shot.is_empty());
	apply();
	busy = false;
}

// The boulder's numbers as sliders (BoulderParams.list()); the bake is redone when one is let go.
void SquareCompareViewer::build_panel() {
	panel = memnew(PanelContainer);
	panel->set_anchors_preset(PRESET_RIGHT_WIDE);
	panel->set_offset(SIDE_LEFT, -270.0);
	panel->set_offset(SIDE_TOP, 40.0);
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(0.1, 0.1, 0.11, 0.97));
	panel->add_theme_stylebox_override("panel", style);
	add_child(panel);
	ScrollContainer *scroll = memnew(ScrollContainer);
	panel->add_child(scroll);
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_custom_minimum_size(Vector2(250.0, 0.0));
	scroll->add_child(box);
	Label *hint = memnew(Label);
	hint->set_text("boulder numbers (R reset, C copy): only those that change the bake");
	box->add_child(hint);
	const Array numbers = BoulderParams::list();
	for (int i = 0; i < numbers.size(); i++) {
		const Array entry = numbers[i]; // name, default, lowest, highest
		const double low = entry[2], high = entry[3];
		Label *label = memnew(Label);
		label->set_text(number_text(i, BoulderParams::get_value(i)));
		label->add_theme_font_size_override("font_size", 12);
		box->add_child(label);
		labels.push_back(label);
		HSlider *slider = memnew(HSlider);
		slider->set_min(low);
		slider->set_max(high);
		slider->set_step(BoulderParams::switches().has(entry[0]) ? 1.0 : (high - low) / 200.0);
		slider->connect("value_changed", callable_mp(this, &SquareCompareViewer::slide_number).bind(i));
		slider->connect("drag_ended", callable_mp(this, &SquareCompareViewer::end_slide));
		box->add_child(slider);
		sliders.push_back(slider);
	}
	show_live_sliders();
	panel->set_visible(false);
}

void SquareCompareViewer::slide_number(double p_value, int p_index) {
	BoulderParams::set_value(p_index, p_value);
	labels[p_index]->set_text(number_text(p_index, p_value));
	if (p_index == BoulderParams::traced_index()) {
		show_live_sliders();
	}
}

void SquareCompareViewer::show_live_sliders() {
	const Array numbers = BoulderParams::list();
	for (int i = 0; i < (int)sliders.size(); i++) {
		const bool live = BoulderParams::is_live(Array(numbers[i])[0]);
		sliders[i]->set_visible(live);
		labels[i]->set_visible(live);
	}
}

void SquareCompareViewer::start_rebake() {
	if (busy) {
		rebake_queued = true; // (released during a bake: bake again with the newest values after)
	} else {
		task = rebake();
	}
}

LabTask SquareCompareViewer::rebake() {
	busy = true;
	do {
		rebake_queued = false;
		const Surface &entry = SURFACES[index];
		title->set_text(vformat("baking at %d px ... (a few seconds)", resolution));
		const uint64_t started = Time::get_singleton()->get_ticks_msec();
		const Ref<Image> image = co_await bake(entry.kind, entry.baked);
		baked = ImageTexture::create_from_image(image);
		apply();
		title->set_text(vformat("%s  [%d/%d]   %d px, baked in %.1f s with the sliders' values (X: 1024 / 2048)", entry.label, index + 1, SURFACE_COUNT,
				baked->get_width(), (double)(Time::get_singleton()->get_ticks_msec() - started) / 1000.0));
	} while (rebake_queued);
	busy = false;
}

void SquareCompareViewer::apply() {
	sync_settings();
	start_objects();
	const Ref<ShaderMaterial> left_material = left->get_material(), right_material = right->get_material();
	Ref<ImageTexture> left_texture = height_mode ? photo_height : photo_colour, right_texture = baked;
	int left_mode = height_mode ? 2 : 0;
	if (extra > 0 && extra <= (int)extra_maps.size()) {
		left_texture = extra_maps[extra - 1].texture;
		left_mode = 0; // (a plain picture of that map)
	}
	if (extra > 0 && extra <= (int)derived.size()) {
		right_texture = derived[extra - 1]; // (our version of the map the left square shows)
	}
	left->set_texture(left_texture);
	right->set_texture(right_texture);
	left_material->set_shader_parameter("tex", left_texture);
	left_material->set_shader_parameter("mode", left_mode);
	left_material->set_shader_parameter("height_range", photo_range);
	left_material->set_shader_parameter("zoom", zoom);
	right_material->set_shader_parameter("zoom", zoom);
	right_material->set_shader_parameter("tex", right_texture);
	right_material->set_shader_parameter("mode", extra == 0 && height_mode ? 1 : 0);
	right_material->set_shader_parameter("height_range", Vector2(0.0, 1.0));
}

LabValue<Ref<Image>> SquareCompareViewer::bake(String p_kind, String p_surface) {
	// (every baker has its own bake(): they share no virtual one)
	const auto start = [&](auto *p_baker) {
		add_child(p_baker);
		return std::make_pair((Node *)p_baker, p_baker->bake(p_surface));
	};
	std::pair<Node *, Signal> job;
	LumpBaker *lump = nullptr;
	if (p_kind == "bark") {
		job = start(memnew(BarkBaker));
	} else if (p_kind == "ring") {
		job = start(memnew(RingBaker));
	} else if (p_kind == "chip") {
		job = start(memnew(ChipBaker));
	} else if (p_kind == "soil") {
		job = start(memnew(SoilBaker));
	} else if (p_kind == "plate") {
		job = start(memnew(PlateBaker));
	} else if (p_kind == "wood") {
		job = start(memnew(WoodBaker));
	} else if (p_kind == "lump") {
		lump = memnew(LumpBaker);
		lump->set_resolution(resolution);
		add_child(lump);
		job = { lump, lump->bake(p_surface, seed_value) };
	} else {
		GroundBaker *ground = memnew(GroundBaker);
		add_child(ground);
		job = { ground, ground->litter_tile() };
	}
	const Ref<Image> image = co_await LabSignal(job.second);
	derived.clear();
	if (lump != nullptr && p_surface == BOULDER) {
		// the other maps of our bake, in the photograph's order (roughness, AO, normal, ARM)
		for (const int mode : { 2, 1, 0, 3 }) {
			const Ref<Image> map = co_await LabSignal(lump->derive_map(image, mode));
			derived.push_back(ImageTexture::create_from_image(map));
			if (!save_maps.is_empty()) {
				map->save_png(vformat("%s_%d.png", save_maps, mode));
			}
		}
	}
	job.first->queue_free();
	co_return image;
}

// M: the left square shows the photograph's other maps in turn, the right one our bake's own where it has them.
void SquareCompareViewer::cycle_map() {
	if (extra_maps.empty()) {
		return;
	}
	extra = (extra + 1) % ((int)extra_maps.size() + 1);
	apply();
	title->set_text(vformat("%s  [%d/%d]   left: the photograph's %s   right: ours (derived)", SURFACES[index].label, index + 1, SURFACE_COUNT,
			extra > 0 ? extra_maps[extra - 1].name : String("colour or height (H)")));
}

void SquareCompareViewer::load_extra_maps(const String &p_photo) {
	static const char *const MAPS[4][2] = {
		{ "roughness", "rough.jpg" }, { "ambient occlusion", "ao.jpg" }, { "normal map (OpenGL)", "nor_gl.jpg" }, { "packed arm map", "arm.jpg" }
	};
	extra = 0;
	extra_maps.clear();
	for (const auto &pair : MAPS) {
		const Ref<Image> image = photograph(p_photo, pair[1]);
		if (image.is_valid()) {
			extra_maps.push_back({ pair[0], ImageTexture::create_from_image(image) });
		}
	}
}

// One side of the object view: a viewport with its own world (the same scene, another material).
SquareCompareViewer::Side SquareCompareViewer::add_object_view(Control *p_row) {
	Side side;
	side.container = memnew(SubViewportContainer);
	side.container->set_stretch(true);
	side.container->set_h_size_flags(SIZE_EXPAND_FILL);
	side.container->set_v_size_flags(SIZE_EXPAND_FILL);
	side.container->set_mouse_filter(MOUSE_FILTER_IGNORE);
	side.container->set_visible(false);
	p_row->add_child(side.container);
	SubViewport *port = memnew(SubViewport);
	port->set_use_own_world_3d(true);
	port->set_msaa_3d(Viewport::MSAA_4X);
	side.container->add_child(port);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(40.0, 40.0));
	Ref<StandardMaterial3D> sand;
	sand.instantiate();
	sand->set_albedo(Color(0.8, 0.72, 0.52));
	MeshInstance3D *ground = memnew(MeshInstance3D);
	ground->set_mesh(plane);
	ground->set_material_override(sand);
	port->add_child(ground);
	side.instance = memnew(MeshInstance3D);
	port->add_child(side.instance);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-35.0, -40.0, 0.0));
	sun->set_shadow(true);
	port->add_child(sun);
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(Color(0.5, 0.7, 0.95));
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(Color(0.6, 0.65, 0.75));
	side.camera = memnew(Camera3D);
	side.camera->set_environment(air);
	side.camera->set_fov(40.0);
	port->add_child(side.camera);
	return side;
}

void SquareCompareViewer::start_objects() {
	if (object_busy) {
		object_again = true; // (the newest settings once this one is done)
	} else {
		object_task = update_objects();
	}
}

// O: shows the surface as an object when it has one (the rock of that slot, a trunk of that bark), the photograph's version left and ours right; the
// other surfaces keep the flat squares.
LabTask SquareCompareViewer::update_objects() {
	do {
		object_again = false;
		const Surface &entry = SURFACES[index];
		const bool shown = object_mode && (entry.rock >= 0 || entry.bark >= 0);
		left->set_visible(!shown);
		right->set_visible(!shown);
		for (const Side &side : sides) {
			side.container->set_visible(shown);
		}
		if (!shown) {
			co_return;
		}
		object_busy = true;
		if (entry.rock >= 0) {
			show_rock(entry.rock);
		} else {
			co_await show_tree(entry.bark);
		}
		orbit_cameras();
		object_busy = false;
	} while (object_again);
}

void SquareCompareViewer::show_rock(int p_slot) {
	FloraMeshes::set_detailed(true);
	WorldWind::set_realism(1.0);
	if (atlas.is_null()) {
		atlas = Image::load_from_file("res://assets/textures/rock/rock_atlas.png");
	}
	const int size = 1024; // a tile of the rock atlas (RockBaker bakes at this size)
	const Ref<Image> photo = atlas->get_region(Rect2i((p_slot % 3) * size, (p_slot / 3) * size, size, size));
	const Ref<Image> ours = baked.is_valid() ? baked->get_image() : photo;
	const Ref<ArrayMesh> mesh = FloraMeshes::mesh(FloraMeshes::ROCK, variant % FloraMeshes::variant_count(FloraMeshes::ROCK), true);
	target = Vector3(0.0, 0.5, 0.0);
	for (int side = 0; side < 2; side++) {
		const Ref<ShaderMaterial> material = FloraMeshes::material()->duplicate();
		material->set_shader_parameter("rock_photo", rock_array(side == 0 ? photo : ours));
		material->set_shader_parameter("rock_force", (double)p_slot);
		material->set_shader_parameter("rock_pom", pom ? 1.0 : 0.0);
		material->set_shader_parameter("rock_pom_depth", pom_depth);
		put_object(side, mesh, material, 1.4);
	}
}

LabTask SquareCompareViewer::show_tree(int p_kind) {
	FloraMeshes::set_detailed(true);
	WorldWind::set_realism(1.0);
	const bool grooves = OS::get_singleton()->has_environment(GROOVES);
	if (bark_array.is_null() || grooves != bark_grooves) {
		title->set_text("baking the bark of every tree ... (a few seconds)");
		BarkBaker *baker = memnew(BarkBaker);
		add_child(baker);
		bark_array = co_await LabSignal(baker->make_array(true));
		bark_grooves = grooves;
		baker->queue_free();
		title->set_text(vformat("%s  [%d/%d]   left: photograph   right: procedural", SURFACES[index].label, index + 1, SURFACE_COUNT));
	}
	if (registry.is_null()) {
		registry = SpeciesRegistry::create(1337, 60);
		const Array species = registry->get_species();
		for (int i = 0; i < species.size(); i++) {
			const Ref<PlantSpecies> one = species[i];
			if (one->is_tree()) {
				trees.push_back(one);
			}
		}
	}
	const Ref<ArrayMesh> mesh = registry->mesh(trees[variant % trees.size()]->id, 0, true, 0);
	target = Vector3(0.0, 1.0, 0.0);
	for (int side = 0; side < 2; side++) {
		const Ref<ShaderMaterial> material = FloraMeshes::material()->duplicate();
		material->set_shader_parameter("bark_style_force", Vector2(0.3, 0.4)); // (the same lichen on both)
		material->set_shader_parameter("bark_force", (double)p_kind);
		if (side == 1) {
			material->set_shader_parameter("bark_photo", bark_array);
			material->set_shader_parameter("tall_slot", 1.0); // (the baked cedar is a square metre)
			material->set_shader_parameter("tall_palm", 1.0);
		}
		put_object(side, mesh, material, 1.0);
	}
}

void SquareCompareViewer::put_object(int p_side, const Ref<Mesh> &p_mesh, const Ref<Material> &p_material, double p_scale) {
	MeshInstance3D *instance = sides[p_side].instance;
	instance->set_mesh(p_mesh);
	instance->set_material_override(p_material);
	instance->set_scale(Vector3(1, 1, 1) * (real_t)p_scale);
}

void SquareCompareViewer::orbit_cameras() {
	const double yaw = orbit.x, pitch = orbit.y;
	const Vector3 offset(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch));
	for (const Side &side : sides) {
		side.camera->look_at_from_position(target + offset * orbit.z, target);
	}
}

// Dragging and the wheel turn and zoom the camera. _input, not _unhandled_input: the viewports and containers of the layout take mouse motion before it
// gets there. Not over a slider or a button.
void SquareCompareViewer::_input(const Ref<InputEvent> &p_event) {
	if (!object_mode) {
		return;
	}
	Control *hovered = get_viewport()->gui_get_hovered_control();
	if (hovered != nullptr && (Object::cast_to<Range>(hovered) || Object::cast_to<BaseButton>(hovered) || panel->is_ancestor_of(hovered))) {
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	dragging = motion.is_valid() && motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT);
	if (dragging) {
		orbit.x -= motion->get_relative().x * 0.01;
		orbit.y = CLAMP(orbit.y + motion->get_relative().y * 0.01, 0.05, 1.4);
		orbit_cameras();
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			orbit.z = MAX(orbit.z * 0.9, 0.8);
			orbit_cameras();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			orbit.z = MIN(orbit.z * 1.1, 12.0);
			orbit_cameras();
		}
	}
}

// The turntable: a slow turn round the object (T stops it, a drag takes over while the button is down).
void SquareCompareViewer::_process(double p_delta) {
	if (object_mode && turn && !dragging && !object_busy && shot.is_empty()) {
		orbit.x += p_delta * 0.35;
		orbit_cameras();
	}
}

CheckBox *SquareCompareViewer::add_check(Node *p_row, const String &p_text, const Callable &p_action) {
	CheckBox *box = without_focus<CheckBox>();
	box->set_text(p_text);
	box->connect("toggled", p_action);
	p_row->add_child(box);
	return box;
}

// The settings row: the lump bake's resolution (it rebakes), the variation seed, parallax, the relief depth and the turntable.
HBoxContainer *SquareCompareViewer::build_settings() {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 14);
	Label *res_label = memnew(Label);
	res_label->set_text("bake resolution (px)");
	row->add_child(res_label);
	res_option = without_focus<OptionButton>();
	for (const int value : RESOLUTIONS) {
		res_option->add_item(String::num_int64(value), value);
	}
	res_option->connect("item_selected", callable_mp(this, &SquareCompareViewer::pick_resolution));
	row->add_child(res_option);
	Label *seed_label = memnew(Label);
	seed_label->set_text("variation seed");
	row->add_child(seed_label);
	seed_box = memnew(SpinBox);
	seed_box->set_min(1.0);
	seed_box->set_max(999.0);
	seed_box->set_step(1.0);
	seed_box->get_line_edit()->set_focus_mode(FOCUS_NONE);
	seed_box->connect("value_changed", callable_mp(this, &SquareCompareViewer::change_seed));
	row->add_child(seed_box);
	pom_check = add_check(row, "parallax + self-shadow (rocks)", callable_mp(this, &SquareCompareViewer::toggle_pom));
	depth_label = memnew(Label);
	row->add_child(depth_label);
	depth_slider = without_focus<HSlider>();
	depth_slider->set_custom_minimum_size(Vector2(140.0, 0.0));
	depth_slider->set_v_size_flags(SIZE_SHRINK_CENTER);
	depth_slider->set_min(5.0);
	depth_slider->set_max(300.0);
	depth_slider->set_step(1.0);
	depth_slider->connect("value_changed", callable_mp(this, &SquareCompareViewer::slide_depth));
	depth_slider->connect("drag_ended", callable_mp(this, &SquareCompareViewer::end_depth));
	row->add_child(depth_slider);
	turn_check = add_check(row, "turntable", callable_mp(this, &SquareCompareViewer::toggle_turn));
	return row;
}

void SquareCompareViewer::pick_resolution(int p_index) {
	resolution = RESOLUTIONS[p_index];
	start_rebake();
}

void SquareCompareViewer::change_seed(double p_value) {
	seed_value = p_value;
	start_rebake();
}

void SquareCompareViewer::toggle_pom(bool p_on) {
	pom = p_on;
	start_objects();
}

void SquareCompareViewer::slide_depth(double p_value) {
	depth_label->set_text(vformat("relief depth %d mm", (int64_t)p_value));
}

void SquareCompareViewer::end_depth(bool p_changed) {
	pom_depth = depth_slider->get_value() / 1000.0;
	start_objects();
}

void SquareCompareViewer::sync_settings() {
	int chosen = 0;
	for (int i = 0; i < 3; i++) {
		chosen = RESOLUTIONS[i] == resolution ? i : chosen;
	}
	const bool lump = String(SURFACES[index].kind) == "lump"; // (only the lump rocks have a resolution and a seed)
	res_option->select(chosen);
	res_option->set_disabled(!lump);
	seed_box->set_editable(lump);
	seed_box->set_value_no_signal(seed_value);
	pom_check->set_pressed_no_signal(pom);
	turn_check->set_pressed_no_signal(turn);
	depth_slider->set_value_no_signal(pom_depth * 1000.0);
	slide_depth(pom_depth * 1000.0);
}

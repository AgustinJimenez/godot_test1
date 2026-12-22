// HumanBodyLab: head hair and beard - styles, zones, the worker build, levels of detail, the simulation and the debug views.
#include "human_body_lab_native.h"

#include "character_store_native.h"
#include "human_hair_native.h"
#include "human_lab_hair_native.h"
#include "human_lab_tools_native.h"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace godot;

namespace {

const int64_t DEFAULT_TARGET_HAIRS = 170000; // the real number of hairs every style aims for (a head has 100,000-150,000)
const int64_t MAX_HAIR_VERTICES = 4150000; // the vertex limit of one hair surface (65,535 compute groups x 64 vertices)

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

String thousands(int64_t p_number) {
	String digits = String::num_int64(p_number < 0 ? -p_number : p_number);
	String out;
	while (digits.length() > 3) {
		out = String(",") + digits.substr(digits.length() - 3) + out;
		digits = digits.substr(0, digits.length() - 3);
	}
	return String(p_number < 0 ? "-" : "") + digits + out;
}

bool is_zone_key(const Array &p_keys, const StringName &p_key) {
	for (int64_t i = 0; i < p_keys.size(); i++) {
		if (StringName(p_keys[i]) == p_key) {
			return true;
		}
	}
	return false;
}

HSlider *slider_of(const Dictionary &p_sliders, const Variant &p_key) {
	return Object::cast_to<HSlider>((Object *)p_sliders[p_key]);
}

} // namespace

void HumanBodyLab::show_slider_value(const StringName &p_key) {
	const Array entry = hair_slider_labels[p_key];
	const double value = slider_of(hair_sliders, p_key)->get_value();
	char buffer[48];
	snprintf(buffer, sizeof(buffer), std::abs(value) < 0.01 && value != 0.0 ? "%.5f" : "%.3f", value);
	String text = String(entry[1]) + String(": ") + String(buffer);
	if (!hair_zone_edit.is_empty() && is_zone_key(table("ZONE_KEYS"), p_key) && !((Dictionary)hair_zones.get(hair_zone_edit, Dictionary())).has(p_key)) {
		text += " (head)"; // (this zone does not change it: the whole head's value)
	}
	if (p_key == StringName("beard_length")) {
		snprintf(buffer, sizeof(buffer), "%.2f", value * 100.0);
		text = String(entry[1]) + String(": ") + String(buffer) + String(" cm");
	}
	Label *label = Object::cast_to<Label>((Object *)entry[0]);
	if (label->get_text() != text) {
		label->set_text(text);
	}
}

void HumanBodyLab::on_hair_param(double p_value, const StringName &p_key) {
	if (!hair_zone_edit.is_empty() && is_zone_key(table("ZONE_KEYS"), p_key)) {
		Dictionary zone = hair_zones.get(hair_zone_edit, Dictionary());
		zone[p_key] = p_value; // (the zone's own value from now on)
		hair_zones[hair_zone_edit] = zone;
	} else {
		hair_style[p_key] = p_value;
	}
	show_slider_value(p_key);
	hair_retry = 0;
	hair_last_change_ms = ticks_ms();
	beard_only_change = p_key == StringName("beard_length") || p_key == StringName("beard_curl") || p_key == StringName("neck_beard") || p_key == StringName("beard");
	hair_dirty = true;
}

// Every hair slider (and the style of the current body) back to what the lab starts with.
void HumanBodyLab::on_hair_reset() {
	hair_style = hair_defaults.duplicate();
	on_hair_preset(((Dictionary)table("DEFAULT_STYLE")).get(gender, "Dapper"));
	const Array keys = hair_sliders.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		if (hair_style.has(keys[i])) {
			slider_of(hair_sliders, keys[i])->set_value_no_signal((double)hair_style[keys[i]]);
		}
		show_slider_value(keys[i]);
	}
	hair_retry = 0;
	hair_dirty = true;
}

void HumanBodyLab::on_preset_index(int64_t p_index) {
	on_hair_preset(hair_preset_option->get_item_text((int32_t)p_index));
}

void HumanBodyLab::on_hair_preset(const String &p_name) {
	beard_only_change = false;
	hair_preset_name = p_name;
	hair_zones.clear(); // (a hairstyle is a whole-head style: picking one drops the zone changes)
	hair_zone_edit = String();
	if (hair_preset_option != nullptr) {
		// the dropdown shows the style however it was chosen
		for (int index = 0; index < hair_preset_option->get_item_count(); index++) {
			if (!hair_preset_option->is_item_separator(index) && hair_preset_option->get_item_text(index) == p_name) {
				hair_preset_option->select(index);
			}
		}
	}
	const Dictionary presets = table("HAIR_PRESETS");
	Dictionary preset = presets.get(p_name, Dictionary());
	saved_zones = Dictionary();
	if (!presets.has(p_name)) {
		// a saved hairstyle: its settings (as a preset names them), its zones and its wet look
		const Dictionary saved = HairStyleStore::load_style(styles_dir, p_name);
		if (saved.is_empty()) {
			return;
		}
		preset = ((Dictionary)saved["style"]).duplicate();
		preset[StringName("wet")] = (double)saved["wet"];
		saved_zones = saved["zones"];
	}
	// what a preset does not name goes back to off
	for (const char *name : { "quiff", "swept", "spike", "hug", "sweep", "strands", "points", "messy", "wave", "gaps", "wisps", "strips", "back_length", "tousle" }) {
		const StringName key(name);
		if (!preset.has(key)) {
			hair_style[key] = 0.0;
			if (hair_sliders.has(key)) {
				slider_of(hair_sliders, key)->set_value_no_signal(0.0);
			}
		}
	}
	const Array keys = preset.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		hair_style[keys[i]] = preset[keys[i]];
		if (hair_sliders.has(keys[i])) {
			slider_of(hair_sliders, keys[i])->set_value_no_signal((double)preset[keys[i]]);
		}
	}
	// (a hairstyle never changes the hair colour)
	const int64_t new_target = preset.get("target_hairs", DEFAULT_TARGET_HAIRS);
	// (keep what the lab learned about hairs per lock: only the target changes)
	strand_scale = CLAMP(strand_scale * (double)new_target / (double)target_hairs, 0.08, 3.0);
	target_hairs = new_target;
	hair_style[StringName("wet")] = (double)preset.get("wet", 0.0);
	scalp_layer = preset.get("scalp_layer", 1.0); // (a solid hair-coloured layer under the hair: wet, swept hair leaves bare patches)
	head_hair_material->set_shader_parameter("scalp_layer", scalp_layer);
	wet = preset.get("wet", 0.0); // (a preset with a wet look sets it; every other preset dries the hair)
	head_hair_material->set_shader_parameter("wet", wet);
	head_hair_material->set_shader_parameter("shine", (double)preset.get("shine", 0.25));
	if (wet_slider != nullptr) {
		wet_slider->set_value_no_signal(wet);
	}
	hair_zones = saved_zones.duplicate(true); // (a saved style brings its zones; a built-in one has none)
	if (style_delete_button != nullptr) {
		style_delete_button->set_disabled(presets.has(p_name));
	}
	refresh_zone_ui();
	hair_dirty = true;
}

// The Hairstyle dropdown: the built-in styles, then the saved ones; the current style is selected.
void HumanBodyLab::fill_hairstyle_dropdown() {
	if (hair_preset_option == nullptr) {
		return;
	}
	hair_preset_option->clear();
	const Array names = ((Dictionary)table("HAIR_PRESETS")).keys();
	for (int64_t i = 0; i < names.size(); i++) {
		hair_preset_option->add_item(names[i]);
	}
	const PackedStringArray saved = HairStyleStore::list_styles(styles_dir);
	if (!saved.is_empty()) {
		hair_preset_option->add_separator("Your hairstyles");
		for (int i = 0; i < saved.size(); i++) {
			hair_preset_option->add_item(saved[i]);
		}
	}
	for (int index = 0; index < hair_preset_option->get_item_count(); index++) {
		if (!hair_preset_option->is_item_separator(index) && hair_preset_option->get_item_text(index) == hair_preset_name) {
			hair_preset_option->select(index);
		}
	}
	if (style_delete_button != nullptr) {
		style_delete_button->set_disabled(preset_exists(hair_preset_name));
	}
}

// Saves the whole-head settings (with the hair count target, shine and scalp layer the style was made with), the zones and the wet look. Never the colour.
void HumanBodyLab::save_current_style(const String &p_name) {
	const String clean = HairStyleStore::clean_name(p_name);
	if (clean.is_empty() || preset_exists(clean)) {
		return; // (no name, or a built-in style's name)
	}
	Dictionary style = hair_style.duplicate();
	const Array keys = style.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (key.begins_with("beard") || key == "neck_beard") {
			style.erase(keys[i]); // (the beard is not part of a hairstyle)
		}
	}
	style[StringName("target_hairs")] = target_hairs;
	style[StringName("scalp_layer")] = scalp_layer;
	const Variant shine = head_hair_material->get_shader_parameter("shine");
	style[StringName("shine")] = shine.get_type() != Variant::NIL ? (double)shine : 0.25; // (unset until a style sets it: the shader default)
	if (HairStyleStore::save_style(styles_dir, clean, style, hair_zones, wet) == OK) {
		hair_preset_name = clean;
		fill_hairstyle_dropdown();
		UtilityFunctions::print("HUMAN_LAB saved hairstyle ", clean, " in ", styles_dir);
	}
}

void HumanBodyLab::on_save_style_pressed() {
	save_current_style(style_name_edit->get_text());
}

void HumanBodyLab::on_delete_style() {
	if (preset_exists(hair_preset_name)) {
		return;
	}
	HairStyleStore::delete_style(styles_dir, hair_preset_name);
	on_hair_preset(((Dictionary)table("DEFAULT_STYLE")).get(gender, "Dapper"));
	fill_hairstyle_dropdown();
}

void HumanBodyLab::on_zone_selected(int64_t p_index) {
	hair_zone_edit = p_index == 0 ? String() : String(((Array)((Array)table("ZONES"))[p_index - 1])[0]);
	refresh_zone_ui();
}

void HumanBodyLab::on_zone_reset() {
	hair_zones.erase(hair_zone_edit);
	refresh_zone_ui();
	hair_retry = 0;
	hair_dirty = true;
}

void HumanBodyLab::on_zone_show(bool) {
	refresh_zone_ui();
}

// The Hair sliders show the zone being edited, the controls that only fit the whole head are disabled meanwhile, and the zone's hair is tinted.
void HumanBodyLab::refresh_zone_ui() {
	if (zone_option == nullptr) {
		return;
	}
	const Array zones = table("ZONES");
	const Array zone_keys = table("ZONE_KEYS");
	const Array head_only = table("HEAD_ONLY_KEYS");
	int zone_index = -1;
	for (int i = 0; i < zones.size(); i++) {
		if (String(((Array)zones[i])[0]) == hair_zone_edit) {
			zone_index = i;
		}
	}
	zone_option->select(zone_index + 1);
	zone_reset_button->set_disabled(hair_zone_edit.is_empty());
	const Dictionary overrides = hair_zones.get(hair_zone_edit, Dictionary());
	const Array keys = hair_sliders.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const StringName key = keys[i];
		HSlider *slider = slider_of(hair_sliders, keys[i]);
		if (!hair_zone_edit.is_empty() && is_zone_key(zone_keys, key)) {
			slider->set_value_no_signal((double)overrides.get(key, hair_style.get(key, 1.0)));
		} else if (hair_style.has(key)) {
			slider->set_value_no_signal((double)hair_style[key]);
		}
		slider->set_editable(!(!hair_zone_edit.is_empty() && is_zone_key(head_only, key)));
		show_slider_value(key);
	}
	const StringName amount("amount");
	if (hair_sliders.has(amount)) {
		slider_of(hair_sliders, amount)->set_visible(!hair_zone_edit.is_empty());
		Object::cast_to<Label>((Object *)((Array)hair_slider_labels[amount])[0])->set_visible(!hair_zone_edit.is_empty());
	}
	if (wet_slider != nullptr) {
		wet_slider->set_editable(hair_zone_edit.is_empty());
	}
	head_hair_material->set_shader_parameter("zone_tint", zone_show_check->is_pressed() ? zone_index : -1);
}

void HumanBodyLab::on_hair_shine_changed(double p_value) {
	head_hair_material->set_shader_parameter("shine", p_value);
}

// The wind pushes the simulated hair (so the head stops it); without the simulation it is the old vertex-shader bend.
void HumanBodyLab::apply_wind() {
	const Vector3 direction(1.0f, 0.0f, 0.35f);
	if (sim_enabled && sim != nullptr && hair_mesh != nullptr) {
		sim->set("wind", direction * (real_t)wind * 100.0f); // 0.08 -> about 8 m/s2, near gravity
		head_hair_material->set_shader_parameter("wind", Vector3());
	} else {
		head_hair_material->set_shader_parameter("wind", direction * (real_t)wind);
	}
}

#define SIM_HANDLER(NAME, MEMBER, PROPERTY) \
	void HumanBodyLab::NAME(double p_value) { \
		MEMBER = p_value; \
		if (sim != nullptr) { \
			sim->set(PROPERTY, p_value); \
		} \
	}
SIM_HANDLER(on_hair_max_swing_changed, hair_max_swing, "max_swing")
SIM_HANDLER(on_hair_tip_changed, hair_tip, "tip_stiffness")
SIM_HANDLER(on_hair_air_changed, hair_air, "air_drag")
SIM_HANDLER(on_hair_strand_damp_changed, hair_strand_damp, "strand_damping")
SIM_HANDLER(on_hair_local_changed, hair_local, "local_stiffness")
SIM_HANDLER(on_hair_bend_changed, hair_bend, "bend_stiffness")
SIM_HANDLER(on_hair_root_stiffness_changed, hair_root_stiffness, "root_stiffness")
SIM_HANDLER(on_hair_weight_changed, hair_weight, "weight")
#undef SIM_HANDLER

void HumanBodyLab::on_hair_friction_changed(double p_value) {
	hair_friction = p_value;
	if (sim != nullptr) {
		sim->set("calm_damping", 1.0 - p_value);
	}
}

void HumanBodyLab::on_wind_changed(double p_value) {
	wind = p_value;
	apply_wind(); // the wind blows from the character's right, a little from the front, in the body's own space
}

void HumanBodyLab::on_shake_pressed() {
	hair_sway->call("kick", Vector3((real_t)(0.9 * shake_side), 0.25f, 0.5f));
	shake_side = -shake_side;
}

void HumanBodyLab::on_new_hair_seed() {
	hair_style[StringName("seed")] = (int64_t)hair_style["seed"] + 1;
	hair_dirty = true;
}

void HumanBodyLab::on_follicles_toggled(bool p_pressed) {
	show_follicles = p_pressed;
	update_follicles();
}

void HumanBodyLab::on_beard_follicles_toggled(bool p_pressed) {
	beard_follicles_shown = p_pressed;
	update_beard_follicles();
}

void HumanBodyLab::on_beard_area_toggled(bool p_pressed) {
	beard_area_shown = p_pressed;
	update_beard_area();
}

void HumanBodyLab::on_scalp_debug_toggled(bool p_pressed) {
	scalp_debug_shown = p_pressed;
	update_scalp_debug();
}

void HumanBodyLab::on_extras_toggled(bool p_pressed) {
	hair_style["extras"] = p_pressed ? 1.0 : 0.0;
	hair_last_change_ms = ticks_ms();
	hair_dirty = true;
}

// The guide strands' roots as small dots; the hair itself is hidden while they show.
void HumanBodyLab::update_follicles() {
	if (MultiMeshInstance3D *old = follicle_node) {
		old->queue_free();
	}
	follicle_node = nullptr;
	MeshInstance3D *hair = hair_mesh;
	if (hair != nullptr) {
		hair->set_visible(!(show_follicles || beard_follicles_shown || scalp_debug_shown));
	}
	if (!show_follicles || hair == nullptr) {
		return;
	}
	MultiMeshInstance3D *made = HumanLabTools::follicles(hair->get_mesh());
	follicle_node = made;
	if (made == nullptr) {
		return;
	}
	body->add_child(made);
	hair_info = String("Follicles: ") + thousands(HumanLabTools::guide_count(hair->get_mesh())) + String(" (the roots of the guide strands)");
	apply();
}

void HumanBodyLab::update_beard_area() {
	if (MeshInstance3D *old = beard_area_node) {
		old->queue_free();
	}
	beard_area_node = nullptr;
	if (!beard_area_shown || hair_mesh == nullptr) {
		return;
	}
	MeshInstance3D *made = HumanLabTools::beard_area(hair_mesh->get_mesh());
	beard_area_node = made;
	if (made != nullptr) {
		body->add_child(made);
	}
}

void HumanBodyLab::update_scalp_debug() {
	if (Node3D *old = scalp_debug_node) {
		old->queue_free();
	}
	scalp_debug_node = nullptr;
	MeshInstance3D *hair = hair_mesh;
	if (hair != nullptr) {
		hair->set_visible(!(scalp_debug_shown || show_follicles || beard_follicles_shown));
	}
	if (!scalp_debug_shown || hair == nullptr) {
		return;
	}
	Node3D *made = HumanLabTools::scalp_debug(hair->get_mesh());
	scalp_debug_node = made;
	if (made != nullptr) {
		body->add_child(made);
	}
}

// Where each beard hair group is rooted (orange dots); the hair is hidden while they show. Rebuilt with the hair.
void HumanBodyLab::update_beard_follicles() {
	if (MultiMeshInstance3D *old = beard_follicle_node) {
		old->queue_free();
	}
	beard_follicle_node = nullptr;
	MeshInstance3D *hair = hair_mesh;
	if (hair != nullptr) {
		hair->set_visible(!(beard_follicles_shown || show_follicles || scalp_debug_shown));
	}
	if (!beard_follicles_shown || hair == nullptr) {
		return;
	}
	MultiMeshInstance3D *made = HumanLabTools::beard_follicles(hair->get_mesh());
	beard_follicle_node = made;
	if (made == nullptr) {
		hair_info = "Beard follicles: none (the beard amount is 0)";
		apply();
		return;
	}
	body->add_child(made);
}

void HumanBodyLab::on_scalp_layer_changed(double p_value) {
	scalp_layer = p_value;
	head_hair_material->set_shader_parameter("scalp_layer", p_value);
}

void HumanBodyLab::update_scalp_colour() {
	if (material.is_valid()) {
		material->set_shader_parameter("scalp_color", head_hair_color * 0.55f);
	}
}

void HumanBodyLab::on_beard_style(const Array &p_entry) {
	beard_only_change = true;
	hair_style[StringName("beard")] = (double)p_entry[1];
	hair_style[StringName("beard_length")] = (double)p_entry[2];
	hair_style[StringName("beard_zone")] = (double)p_entry[3];
	hair_style[StringName("neck_beard")] = (double)p_entry[4];
	hair_style[StringName("beard_curl")] = p_entry.size() > 5 ? (double)p_entry[5] : 0.0;
	if (hair_sliders.has(StringName("beard_curl"))) {
		slider_of(hair_sliders, StringName("beard_curl"))->set_value_no_signal((double)hair_style[StringName("beard_curl")]);
	}
	if (hair_sliders.has(StringName("neck_beard"))) {
		slider_of(hair_sliders, StringName("neck_beard"))->set_value_no_signal((double)p_entry[4]);
	}
	for (const char *name : { "beard", "beard_length" }) {
		const StringName key(name);
		if (hair_sliders.has(key)) {
			slider_of(hair_sliders, key)->set_value_no_signal((double)hair_style[key]);
		}
		if (hair_slider_labels.has(key)) {
			show_slider_value(key);
		}
	}
	hair_retry = 0;
	hair_last_change_ms = ticks_ms();
	hair_dirty = true;
}

void HumanBodyLab::on_wet_changed(double p_value) {
	wet = p_value;
	hair_style[StringName("wet")] = p_value; // (the shape of wet hair is built in C++: clumps, pointed tips, heavy fall)
	hair_last_change_ms = ticks_ms();
	hair_retry = 0;
	hair_dirty = true;
	head_hair_material->set_shader_parameter("wet", p_value);
}

// The dropdown shows the head hair's colour: its entry, or "Custom" when the colour is not one of the natural ones.
void HumanBodyLab::sync_hair_colour_option() {
	if (hair_colour_option == nullptr) {
		return;
	}
	const Array colours = table("HAIR_COLOURS");
	int index = colours.size();
	for (int i = 0; i < colours.size(); i++) {
		const Color swatch = ((Array)colours[i])[1];
		if (std::abs(swatch.r - head_hair_color.r) + std::abs(swatch.g - head_hair_color.g) + std::abs(swatch.b - head_hair_color.b) < 0.01) {
			index = i;
			break;
		}
	}
	hair_colour_option->select(index); // (select() sends no signal)
}

void HumanBodyLab::on_head_hair_color_changed(const Color &p_color) {
	head_hair_color = p_color;
	sync_hair_colour_option();
	hair_color = HumanLabHair::brow_colour_for(p_color); // brows and lashes follow the head hair; the Brows tab picker can still override
	apply_hair_parameters();
	update_scalp_colour();
	if (tressfx) {
		hair_dirty = true; // (the scalp layer and the TressFX hair take the colour when they are made)
	}
	head_hair_material->set_shader_parameter("hair_color", p_color);
}

void HumanBodyLab::on_colour_selected(int64_t p_index) {
	const Array colours = table("HAIR_COLOURS");
	if (p_index < colours.size()) {
		on_head_hair_color_changed(((Array)colours[p_index])[1]);
	}
}

void HumanBodyLab::on_hair_grey_changed(double p_value) {
	hair_grey = p_value;
	head_hair_material->set_shader_parameter("hair_grey", p_value);
}

void HumanBodyLab::on_beard_grey_changed(double p_value) {
	beard_grey = p_value;
	head_hair_material->set_shader_parameter("beard_grey", p_value);
}

void HumanBodyLab::on_beard_ginger_changed(double p_value) {
	beard_ginger = p_value;
	head_hair_material->set_shader_parameter("beard_ginger", p_value);
}

void HumanBodyLab::on_head_hair_density_changed(double p_value) {
	head_hair_density = p_value;
	head_hair_material->set_shader_parameter("density", p_value);
}

// --solo: look at the one hair from close by.
void HumanBodyLab::frame_solo_hair(const Ref<ArrayMesh> &p_built) {
	const Array arrays = p_built->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
	Vector3 low(INFINITY, INFINITY, INFINITY);
	Vector3 high(-INFINITY, -INFINITY, -INFINITY);
	for (int64_t i = 0; i < vertices.size(); i++) {
		if (colors[i].b < 0.5f) { // the hair itself, not the scalp layer
			low = low.min(vertices[i]);
			high = high.max(vertices[i]);
		}
	}
	if (std::isinf(low.x)) {
		UtilityFunctions::print("SOLO no hair grown (the one lock was dropped); try another --hair-set=seed:N");
		return;
	}
	const Vector3 centre = (low + high) * 0.5f;
	UtilityFunctions::print(String("SOLO hair: ") + String::num((double)(high - low).length() * 100.0, 1) + String(" cm long, root at y ") + String::num(high.y, 3));
	face_mode = false;
	cam_y = centre.y;
	look_y = centre.y;
	distance = std::max(0.22, (double)(high - low).length() * 2.2);
	if (solo_root) {
		// the root is the end of the hair nearest the scalp (lowest strand position in the UV)
		const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
		Vector3 root;
		double best = INFINITY;
		for (int64_t i = 0; i < vertices.size(); i++) {
			if (colors[i].b < 0.5f && uvs[i].y < best) {
				best = uvs[i].y;
				root = vertices[i];
			}
		}
		aim = root + Vector3(0.0f, -0.004f, 0.0f);
		use_aim = true;
		distance = 0.15;
		UtilityFunctions::print("SOLO root at ", root);
	}
	update_camera();
}

// The simulation drives the hair through the texture `sim_tex` of its material (the shader moves every hair by its guide).
void HumanBodyLab::attach_sim() {
	if (sim == nullptr) {
		Node *made = Object::cast_to<Node>(ClassDB::instantiate("HairSim"));
		sim = made;
		add_child(made);
	}
	if (!sim_enabled) {
		sim->set("hair", Variant());
		head_hair_material->set_shader_parameter("use_sim", false);
		return;
	}
	// looser than the defaults: the pull back to the style is what makes hair look stiff
	sim->set("root_stiffness", hair_root_stiffness);
	sim->set("bend_stiffness", hair_bend);
	sim->set("local_stiffness", hair_local);
	sim->set("tip_stiffness", hair_tip);
	sim->set("damping", 0.998);
	sim->set("air_drag", hair_air);
	sim->set("max_swing", hair_max_swing);
	sim->set("strand_damping", hair_strand_damp);
	sim->set("weight", hair_weight);
	apply_wind();
	sim->set("calm_damping", 1.0 - hair_friction);
	if (settle_override >= 0) {
		sim->set("settle_steps", settle_override);
	}
	const Array keys = sim_overrides.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		sim->call(StringName(String("set_") + String(keys[i])), sim_overrides[keys[i]]); // --sim=prop:value,...
	}
	sim->set("hair", hair_mesh.get());
	sim->set("material", head_hair_material);
}

int64_t HumanBodyLab::effective_target() const {
	return std::max((int64_t)((double)target_hairs * (double)((Array)((Array)table("HAIR_LODS"))[lod])[0]), (int64_t)1500);
}

int64_t HumanBodyLab::lod_for_distance(double p_distance) const {
	const Array distances = table("LOD_DISTANCES");
	int64_t level = 0;
	for (int64_t i = 0; i < distances.size(); i++) {
		if (p_distance > (double)distances[i] * (level >= lod ? 1.0 : 0.9)) { // (a little hysteresis: no flicker at a border)
			level++;
		}
	}
	return level;
}

// A cost test for several characters: copies of the body and of the current hair mesh in a grid (shared meshes and materials; only the first hair is simulated).
void HumanBodyLab::make_crowd() {
	for (int64_t i = 0; i < crowd_nodes.size(); i++) {
		if (Node *node = Object::cast_to<Node>(ObjectDB::get_instance((uint64_t)(int64_t)crowd_nodes[i]))) {
			node->queue_free();
		}
	}
	crowd_nodes.clear();
	if (hair_mesh == nullptr || mesh == nullptr) {
		return;
	}
	const int64_t columns = 4;
	for (int64_t index = 1; index < crowd; index++) {
		Node3D *holder = memnew(Node3D);
		holder->set_position(Vector3((float)(index % columns - 1) * 0.9f - 0.45f, 0.0f, -(float)(index / columns + 1) * 0.9f));
		body->get_parent()->add_child(holder);
		MeshInstance3D *copy = memnew(MeshInstance3D);
		copy->set_mesh(mesh->get_mesh());
		copy->set_material_override(mesh->get_material_override());
		copy->set_skeleton_path(NodePath());
		holder->add_child(copy);
		MeshInstance3D *hair = memnew(MeshInstance3D);
		hair->set_mesh(hair_mesh->get_mesh());
		hair->set_material_override(head_hair_material);
		holder->add_child(hair);
		crowd_nodes.append((int64_t)(uint64_t)holder->get_instance_id());
	}
}

// Starts a build on a worker thread; the dirty flag stays set while one is running, so the next one starts when it is done.
void HumanBodyLab::rebuild_hair() {
	if (hair_task_id >= 0) {
		return;
	}
	hair_dirty = false;
	if (!hair_enabled || mesh == nullptr) {
		if (MeshInstance3D *old = hair_mesh) {
			old->queue_free();
			hair_mesh = nullptr;
		}
		return;
	}
	const Dictionary params = HumanLabHair::build_params(hair_style, hair_zones, hair_preview, gender, lod, ((Array)table("HAIR_LODS"))[lod], strand_scale);
	// (the lower levels have fewer hairs: a solid hair-coloured layer under them keeps the scalp from showing)
	const double under = std::max(scalp_layer, lod > 0 ? 1.0 : 0.0);
	head_hair_material->set_shader_parameter("scalp_layer", scalp_arg >= 0.0 ? scalp_arg : under);
	head_hair_material->set_shader_parameter("single_hairs", (int64_t)hair_style.get("strands", 0) > 0);
	const Ref<HumanHairBody> data = HumanHair::prepare(face_baked(mesh->get_mesh())); // (on this thread: it reads the body mesh)
	hair_task_started_us = Time::get_singleton()->get_ticks_usec();
	hair_task_body = body.id;
	hair_task_id = WorkerThreadPool::get_singleton()->add_task(Callable(this, "_hair_task_run").bind(data, params), false, "hair build");
	// the first hair, a capture and a benchmark wait for the result; while the lab runs the old hair stays until the new one is ready
	if ((hair_mesh == nullptr && !hair_ever_built) || !capture_path.is_empty()) {
		finish_hair_task();
	}
}

void HumanBodyLab::hair_task_run(const Variant &p_body, const Dictionary &p_params) {
	const Ref<HumanHairBody> data = p_body;
	hair_task_result = HumanHair::build_arrays(data, p_params);
}

void HumanBodyLab::finish_hair_task() {
	if (hair_task_id < 0) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_task_completion(hair_task_id);
	hair_task_id = -1;
	if (hair_task_body != body.id) {
		hair_task_result = Dictionary(); // (built for the body before a gender switch: thrown away, and built again for this one)
		hair_dirty = true;
		return;
	}
	hair_ever_built = true;
	const Ref<ArrayMesh> built = HumanHair::make_mesh(hair_task_result);
	hair_task_result = Dictionary();
	if (MeshInstance3D *old = fade_old) {
		old->queue_free(); // (a build finished in the middle of a cross-fade: drop the old level)
		fade_old = nullptr;
	}
	bool fading = false;
	if (MeshInstance3D *old = hair_mesh) {
		if (fade_pending && built.is_valid() && !tressfx) {
			// keep the old level on screen (static, without the simulation) and fade it out while the new one fades in
			const Ref<ShaderMaterial> old_material = head_hair_material->duplicate();
			old_material->set_shader_parameter("use_sim", false);
			old_material->set_shader_parameter("wind", Vector3());
			old->set_material_override(old_material);
			fade_old = old;
			fading = true;
		} else {
			old->queue_free();
		}
		hair_mesh = nullptr;
	}
	fade_pending = false;
	const String level = String("LOD ") + String::num_int64(lod) + String("  Hair: ");
	if (built.is_null()) {
		hair_info = level + String("none (bald)");
		if (sim != nullptr) {
			sim->set("hair", Variant());
		}
		return;
	}
	const int64_t strands = hair_style.get("strands", 0);
	const int64_t guides = built->get_meta("hair_guide_count", 0);
	int64_t vertices = 0;
	int64_t biggest = 0;
	for (int i = 0; i < built->get_surface_count(); i++) {
		vertices += built->surface_get_array_len(i);
		biggest = std::max(biggest, (int64_t)built->surface_get_array_len(i));
	}
	if (biggest > MAX_HAIR_VERTICES && hair_guard_retry < 6) {
		// above the device's limit for one surface the hair fails and the head comes out bald
		hair_guard_retry++;
		strand_scale = CLAMP(strand_scale * (double)MAX_HAIR_VERTICES / (double)biggest * 0.93, 0.08, 3.0);
		UtilityFunctions::print("HUMAN_LAB hair guard: ", vertices, " vertices is over the limit, hairs per lock scale -> ", Math::snapped(strand_scale, 0.001));
		hair_info = String("Hair: too many vertices (") + thousands(vertices) + String("), rebuilding with fewer hairs");
		hair_dirty = true;
		return;
	}
	hair_guard_retry = 0;
	if (strands > 0 && guides > 0) {
		const int64_t real = HumanLabHair::real_hairs(built, vertices);
		hair_info = level + thousands(real) + String(" hairs (") + thousands(guides) + String(" guides, up to ") + String::num_int64(strands) + String(" each)   ") + thousands(vertices) + String(" vertices");
		// aim for the target: when the count is off by more than 8%, learn a better scale and build again (five times at most)
		UtilityFunctions::print("HUMAN_LAB hair count: LOD ", lod, " real ", real, " target ", effective_target(), " scale ", Math::snapped(strand_scale, 0.001), " retry ", hair_retry);
		const double tolerance = (int64_t)std::round(40.0 * strand_scale) >= 12 ? 0.08 : 0.3; // (a few hairs per lock: one more or less is a big step)
		const double off = std::abs((double)real / (double)effective_target() - 1.0);
		if (!hair_preview && hair_retry < 5 && off > tolerance) {
			const int64_t used = CLAMP((int64_t)std::round(40.0 * strand_scale), (int64_t)3, (int64_t)96);
			if (used < 96 || real > effective_target()) {
				strand_scale = CLAMP(strand_scale * (double)effective_target() / (double)std::max(real, (int64_t)1), 0.08, 3.0);
				hair_retry++;
				hair_dirty = true;
			}
		} else if (off <= tolerance) {
			hair_retry = 0;
		}
	} else {
		hair_info = level + String("ribbon locks, ") + thousands(vertices) + String(" vertices");
	}
	MeshInstance3D *made = memnew(MeshInstance3D);
	made->set_mesh(built);
	hair_mesh = made;
	if (solo) {
		frame_solo_hair(built);
	}
	made->set_material_override(head_hair_material);
	attach_sim();
	body->add_child(made);
	if (fading) {
		fade_t = 0.0;
		UtilityFunctions::print("HUMAN_LAB lod cross-fade started, new level ", lod);
		made->set_instance_shader_parameter("lod_fade", 0.0);
	}
	hair_sway->set("hair", made); // (the swing goes to this mesh's own `sway` instance uniform)
	if (crowd > 1) {
		make_crowd();
	}
	if (tressfx) {
		// the same guide strands, drawn and simulated by the TressFX addon instead of ours
		if (Node3D *old = tfx_root) {
			old->queue_free();
		}
		tfx_root = nullptr;
		const Ref<Script> bridge = ResourceLoader::get_singleton()->load("res://tests/manual/humans/tressfx_bridge.gd");
		// our own locks are not drawn, but the solid dark scalp layer under them is (TressFX draws only strands)
		const Ref<ShaderMaterial> scalp_only = head_hair_material->duplicate();
		scalp_only->set_shader_parameter("density", 0.0);
		scalp_only->set_shader_parameter("use_sim", false);
		scalp_only->set_shader_parameter("wind", Vector3());
		if ((double)((Dictionary)bridge->get("options")).get("showours", 0.0) < 0.5) {
			made->set_material_override(scalp_only);
		}
		if (sim != nullptr) {
			sim->set("hair", Variant());
		}
		Variant attached;
		if (tfx_library) {
			const Ref<ShaderMaterial> library_scalp = head_hair_material->duplicate();
			library_scalp->set_shader_parameter("hair_color", Color(0.36f, 0.11f, 0.04f));
			library_scalp->set_shader_parameter("density", 0.0);
			library_scalp->set_shader_parameter("use_sim", false);
			library_scalp->set_shader_parameter("wind", Vector3());
			made->set_material_override(library_scalp);
			attached = bridge->call("attach_library", body.get(), built, mesh->get_mesh());
		} else {
			attached = bridge->call("attach", body.get(), built, mesh->get_mesh(), head_hair_color);
		}
		tfx_root = Object::cast_to<Node3D>((Object *)attached);
		hair_info = String("TressFX: ") + thousands(guides) + String(" strands (guides x 8)");
	}
	apply();
	hair_build_ms = (double)(Time::get_singleton()->get_ticks_usec() - hair_task_started_us) / 1000.0;
	if (ticks_ms() < switch_watch_until_ms) {
		UtilityFunctions::print(String("GENDER_SWITCH hair ready after ") + String::num(hair_build_ms, 0) + String(" ms (") + String::num_int64(built->get_surface_count() > 0 ? built->surface_get_array_len(0) : 0) + String(" vertices)"));
	}
	HumanLabHair::upload_scalp(material, built, mesh != nullptr ? (int64_t)Ref<ArrayMesh>(mesh->get_mesh())->surface_get_array_len(0) : -1);
	update_scalp_colour();
	if (show_follicles) {
		update_follicles();
	}
	if (scalp_debug_shown) {
		update_scalp_debug();
	}
	if (beard_follicles_shown) {
		update_beard_follicles();
	}
	if (beard_area_shown) {
		update_beard_area();
	}
}

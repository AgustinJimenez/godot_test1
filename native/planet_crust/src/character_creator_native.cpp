#include "character_creator_native.h"

#include "outfit_fit_view_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/method_tweener.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace godot;

namespace {

#define FEMALE_DIR "res://assets/models/imported_characters/402453fc-7d0e-4139-9cb0-f2dbe6276161/"
#define MALE_DIR "res://assets/models/imported_characters/8bcc06df-6c6e-42f0-b2c1-5f37ccf2b28b/"
#define HAIR_DIR "res://assets/models/universal_base_characters/hairstyles/"
#define OUTFIT_DIR "res://assets/models/modular_outfits_fantasy/"

const char *DISCARD_SURFACE_SHADER = "res://shaders/discard_surface.gdshader";
const char *NEXT_SCENE = "res://levels/nature_playground.tscn";
const double ORBIT_SENS = 0.006;
const double ZOOM_STEP = 0.15;
const double MIN_ORBIT_DISTANCE = 0.5;
const double MAX_ORBIT_DISTANCE = 6.0;
const double FACE_ORBIT_DISTANCE = 0.8;
const double COMPARISON_SPACING = 1.35;
const double COMPARISON_DISTANCE_BONUS = 0.9;

enum { SLOT_HAIR, SLOT_BEARD, SLOT_BROWS };

struct Named {
	const char *id;
	const char *label;
};
struct Body {
	const char *kind_id;
	const char *label;
	const char *dir;
	const char *model_path;
	const char *mesh_name;
	const char *base_texture;
	const char *peasant;
	const char *ranger;
};
struct Tone {
	const char *id;
	const char *label;
	float r, g, b;
};
struct Part {
	const char *id;
	const char *label;
	const char *path;
	const char *only_body; // nullptr: every body
};

const Named OUTFITS[] = { { "none", "None" }, { "peasant", "Peasant" }, { "ranger", "Ranger" } };

// Both bodies come from the "Universal Base Characters" pack, with a hand built humanoid_map in their catalog manifests.
const Body BODIES[] = {
	{ "custom_superhero_female_fullbody", "Female", FEMALE_DIR, FEMALE_DIR "Superhero_Female_FullBody.gltf", "Superhero_Female", FEMALE_DIR "T_Superhero_Female_Light_BaseColor.png",
			OUTFIT_DIR "Female_Peasant.gltf", OUTFIT_DIR "Female_Ranger.gltf" },
	{ "custom_superhero_male_fullbody", "Male", MALE_DIR, MALE_DIR "Superhero_Male_FullBody.gltf", "SuperHero_Male", MALE_DIR "T_Superhero_Male_Light_BaseColor.png",
			OUTFIT_DIR "Male_Peasant.gltf", OUTFIT_DIR "Male_Ranger.gltf" },
};

// The pack has no light or dark skin art: tones tint the one base texture, and a multiply tint can only darken, so "Tan" (no tint) is the lightest.
const Tone SKIN_TONES[] = { { "tan", "Tan", 1.0f, 1.0f, 1.0f }, { "caramel", "Caramel", 0.82f, 0.68f, 0.56f }, { "brown", "Brown", 0.62f, 0.48f, 0.38f }, { "deep", "Deep", 0.42f, 0.31f, 0.24f } };

// Real texture variants (T_Eye_<Label>.png next to each body), made once by recolouring the iris of the shipped brown eye texture.
const Named EYE_COLORS[] = { { "brown", "Brown" }, { "blue", "Blue" }, { "green", "Green" }, { "gray", "Gray" }, { "hazel", "Hazel" } };

// (Hair_Buns and Hair_BuzzedFemale are left out: their files bake vertices in another scale and axis convention and do not place with the same offset)
const Part HAIRSTYLES[] = { { "none", "None", "", nullptr }, { "long", "Long", HAIR_DIR "Hair_Long.gltf", nullptr }, { "simple_parted", "Simple Parted", HAIR_DIR "Hair_SimpleParted.gltf", nullptr },
	{ "buzzed", "Buzzed", HAIR_DIR "Hair_Buzzed.gltf", nullptr } };
const Part FACIAL_HAIR[] = { { "none", "None", "", nullptr }, { "beard", "Beard", HAIR_DIR "Hair_Beard.gltf", "custom_superhero_male_fullbody" } };
// (no "None": the skin texture already bakes eyebrows in, so it would look like Regular)
const Part EYEBROWS[] = { { "eyebrows_regular", "Regular", HAIR_DIR "Eyebrows_Regular.gltf", nullptr }, { "eyebrows_female", "Female", HAIR_DIR "Eyebrows_Female.gltf", "custom_superhero_female_fullbody" } };

// The hair meshes share a near white texture made for tinting, so this palette reaches real blonde and gray. It applies to all three parts.
const Tone HAIR_COLORS[] = { { "black", "Black", 0.05f, 0.045f, 0.045f }, { "dark_brown", "Dark Brown", 0.22f, 0.14f, 0.09f }, { "brown", "Brown", 0.4f, 0.26f, 0.15f },
	{ "blonde", "Blonde", 0.82f, 0.68f, 0.42f }, { "auburn", "Auburn", 0.45f, 0.16f, 0.09f }, { "gray", "Gray", 0.75f, 0.75f, 0.75f } };

const Part *parts_of(int p_kind, int64_t &r_count) {
	switch (p_kind) {
		case SLOT_HAIR:
			r_count = 4;
			return HAIRSTYLES;
		case SLOT_BEARD:
			r_count = 2;
			return FACIAL_HAIR;
		default:
			r_count = 2;
			return EYEBROWS;
	}
}

// Each hair mesh is baked against one body's head; on the other it needs a small vertical nudge, found by rendering this screen.
double hair_y_correction(const String &p_kind, const String &p_item) {
	if (p_kind == "custom_superhero_male_fullbody") {
		return p_item == "long" ? 0.05 : (p_item == "eyebrows_female" ? 0.03 : 0.0);
	}
	if (p_kind == "custom_superhero_female_fullbody") {
		if (p_item == "buzzed") {
			return -0.03;
		}
		if (p_item == "simple_parted") {
			return -0.05;
		}
		if (p_item == "eyebrows_regular") {
			return -0.04;
		}
	}
	return 0.0;
}

String one_decimal(double p_value) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.1f", p_value);
	return String(buffer);
}

Ref<Resource> load_resource(const String &p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}

} // namespace

void CharacterCreator::_bind_methods() {
#define CC_METHOD(NAME, BOUND, ...) ClassDB::bind_method(D_METHOD(BOUND, ##__VA_ARGS__), &CharacterCreator::NAME);
	CC_METHOD(on_body_selected, "_on_body_selected", "index")
	CC_METHOD(on_slot_selected, "_on_slot_selected", "option_index", "slot")
	CC_METHOD(on_hair_color_selected, "_on_hair_color_selected", "index")
	CC_METHOD(on_eye_color_selected, "_on_eye_color_selected", "index")
	CC_METHOD(on_skin_tone_selected, "_on_skin_tone_selected", "index")
	CC_METHOD(on_outfit_selected, "_on_outfit_selected", "index")
	CC_METHOD(on_outfit_debug_colors_toggled, "_on_outfit_debug_colors_toggled", "enabled")
	CC_METHOD(on_outfit_show_clipping_toggled, "_on_outfit_show_clipping_toggled", "enabled")
	CC_METHOD(on_edit_fit_toggled, "_on_edit_fit_toggled", "enabled")
	CC_METHOD(on_fit_show_control_points_toggled, "_on_fit_show_control_points_toggled", "enabled")
	CC_METHOD(on_fit_selection_changed, "_on_fit_selection_changed", "label", "distance", "radius")
	CC_METHOD(on_fit_selection_cleared, "_on_fit_selection_cleared")
	CC_METHOD(on_fit_value_changed, "_on_fit_value_changed", "value")
	CC_METHOD(on_fit_slider_changed, "_on_fit_slider_changed", "value", "input")
	CC_METHOD(on_fit_reset_distance, "_on_fit_reset_distance")
	CC_METHOD(on_fit_reset_radius, "_on_fit_reset_radius")
	CC_METHOD(on_fit_reset_all, "_on_fit_reset_all")
	CC_METHOD(on_fit_auto_clearance_changed, "_on_fit_auto_clearance_changed", "value")
	CC_METHOD(on_fit_reset_auto_clearance, "_on_fit_reset_auto_clearance")
	CC_METHOD(on_fit_auto_adjust, "_on_fit_auto_adjust")
	CC_METHOD(auto_adjust_wait, "_auto_adjust_wait")
	CC_METHOD(auto_adjust_run, "_auto_adjust_run")
	CC_METHOD(on_fit_surface_selected, "_on_fit_surface_selected", "index")
	CC_METHOD(on_fit_component_selected, "_on_fit_component_selected", "index")
	CC_METHOD(on_fit_isolate_selected_toggled, "_on_fit_isolate_selected_toggled", "enabled")
	CC_METHOD(on_fit_save, "_on_fit_save")
	CC_METHOD(on_fit_status_changed, "_on_fit_status_changed", "message")
	CC_METHOD(on_start_pressed, "_on_start_pressed")
	CC_METHOD(focus_step, "_focus_step", "position", "focus")
	CC_METHOD(comparison_body_mesh_name, "_comparison_body_mesh_name")
	CC_METHOD(sync_fit_isolation_control, "_sync_fit_isolation_control")
	CC_METHOD(apply_body_debug_material, "_apply_body_debug_material", "mesh_instance")
	CC_METHOD(apply_outfit_materials, "_apply_outfit_materials", "root")
	CC_METHOD(update_orbit_camera, "_update_orbit_camera")
	CC_METHOD(comparison_enabled, "_comparison_enabled")
#undef CC_METHOD
#define CC_PROPERTY(NAME, PROPERTY, VT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CharacterCreator::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CharacterCreator::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VT, PROPERTY, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_" #NAME, "get_" #NAME);
	CC_PROPERTY(orbit_yaw, "_orbit_yaw", Variant::FLOAT)
	CC_PROPERTY(orbit_pitch, "_orbit_pitch", Variant::FLOAT)
	CC_PROPERTY(orbit_distance, "_orbit_distance", Variant::FLOAT)
	CC_PROPERTY(orbit_target, "_orbit_target", Variant::VECTOR3)
	CC_PROPERTY(face_focused, "_face_focused", Variant::BOOL)
	CC_PROPERTY(camera_tween, "_camera_tween", Variant::OBJECT)
#undef CC_PROPERTY
#define CC_READ(NAME, PROPERTY, CLS) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CharacterCreator::get_##NAME); \
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, PROPERTY, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, CLS), "", "get_" #NAME);
	CC_READ(preview_body, "_preview_body", "Node3D")
	CC_READ(preview_outfit, "_preview_outfit", "Node3D")
	CC_READ(fit_editor, "_fit_editor", "OutfitFitEditor")
	CC_READ(outfit_debug_colors, "outfit_debug_colors", "CheckButton")
#undef CC_READ
	ClassDB::bind_static_method("CharacterCreator", D_METHOD("default_orbit_target"), &CharacterCreator::default_orbit_target);
	ClassDB::bind_static_method("CharacterCreator", D_METHOD("default_orbit_distance"), &CharacterCreator::default_orbit_distance);
}

CharacterCreator::CharacterCreator() {
	fit_camera.instantiate();
	fit_comparison.instantiate();
}

void CharacterCreator::_ready() {
	auto node = [this](const char *p_path) { return get_node_or_null(NodePath(p_path)); };
#define CC_NODE(NAME, TYPE, PATH) NAME = Object::cast_to<TYPE>(node(PATH));
	CC_NODE(camera, Camera3D, "Camera")
	CC_NODE(preview_root, Node3D, "PreviewRoot")
	CC_NODE(body_option, OptionButton, "UI/Panel/Margin/VBox/BodyRow/BodyOption")
	CC_NODE(hair_option, OptionButton, "UI/Panel/Margin/VBox/HairRow/HairOption")
	CC_NODE(facial_hair_row, VBoxContainer, "UI/Panel/Margin/VBox/FacialHairRow")
	CC_NODE(facial_hair_option, OptionButton, "UI/Panel/Margin/VBox/FacialHairRow/FacialHairOption")
	CC_NODE(eyebrows_row, VBoxContainer, "UI/Panel/Margin/VBox/EyebrowsRow")
	CC_NODE(eyebrows_option, OptionButton, "UI/Panel/Margin/VBox/EyebrowsRow/EyebrowsOption")
	CC_NODE(hair_color_option, OptionButton, "UI/Panel/Margin/VBox/HairColorRow/HairColorOption")
	CC_NODE(eye_color_option, OptionButton, "UI/Panel/Margin/VBox/EyeColorRow/EyeColorOption")
	CC_NODE(skin_tone_option, OptionButton, "UI/Panel/Margin/VBox/SkinToneRow/SkinToneOption")
	CC_NODE(outfit_option, OptionButton, "UI/Panel/Margin/VBox/OutfitRow/OutfitOption")
	CC_NODE(outfit_debug_colors, CheckButton, "UI/Panel/Margin/VBox/OutfitRow/DebugColors")
	CC_NODE(outfit_show_clipping, CheckButton, "UI/Panel/Margin/VBox/OutfitRow/ShowClipping")
	CC_NODE(edit_fit_button, Button, "UI/Panel/Margin/VBox/OutfitRow/EditFit")
	CC_NODE(start_button, Button, "UI/Panel/Margin/VBox/StartButton")
	CC_NODE(fit_panel, PanelContainer, "UI/FitPanel")
	CC_NODE(fit_show_control_points, CheckButton, "UI/FitPanel/Margin/VBox/ShowControlPoints")
	CC_NODE(fit_selection, Label, "UI/FitPanel/Margin/VBox/Selection")
	CC_NODE(fit_surface_selector, OptionButton, "UI/FitPanel/Margin/VBox/SurfaceRow/SurfaceSelector")
	CC_NODE(fit_component_selector, OptionButton, "UI/FitPanel/Margin/VBox/ComponentRow/ComponentSelector")
	CC_NODE(fit_isolate_selected, CheckButton, "UI/FitPanel/Margin/VBox/IsolateSelected")
	CC_NODE(fit_compare_original, CheckButton, "UI/FitPanel/Margin/VBox/CompareOriginal")
	CC_NODE(fit_free_camera, CheckButton, "UI/FitPanel/Margin/VBox/FreeCamera")
	CC_NODE(fit_distance, SpinBox, "UI/FitPanel/Margin/VBox/Grid/Distance")
	CC_NODE(fit_distance_slider, HSlider, "UI/FitPanel/Margin/VBox/Grid/DistanceSlider")
	CC_NODE(fit_reset_distance, Button, "UI/FitPanel/Margin/VBox/Grid/ResetDistance")
	CC_NODE(fit_radius, SpinBox, "UI/FitPanel/Margin/VBox/Grid/Radius")
	CC_NODE(fit_radius_slider, HSlider, "UI/FitPanel/Margin/VBox/Grid/RadiusSlider")
	CC_NODE(fit_reset_radius, Button, "UI/FitPanel/Margin/VBox/Grid/ResetRadius")
	CC_NODE(fit_auto_clearance, SpinBox, "UI/FitPanel/Margin/VBox/Grid/AutoClearance")
	CC_NODE(fit_auto_clearance_slider, HSlider, "UI/FitPanel/Margin/VBox/Grid/AutoClearanceSlider")
	CC_NODE(fit_reset_auto_clearance, Button, "UI/FitPanel/Margin/VBox/Grid/ResetAutoClearance")
	CC_NODE(fit_auto_adjust, Button, "UI/FitPanel/Margin/VBox/ButtonRow/AutoAdjust")
	CC_NODE(fit_reset_all, Button, "UI/FitPanel/Margin/VBox/ButtonRow/ResetAll")
	CC_NODE(fit_save, Button, "UI/FitPanel/Margin/VBox/Save")
	CC_NODE(fit_status, Label, "UI/FitPanel/Margin/VBox/Status")
	CC_NODE(auto_adjust_overlay, Control, "UI/AutoAdjustOverlay")
	CC_NODE(auto_adjust_message, Label, "UI/AutoAdjustOverlay/Center/Panel/Margin/VBox/Message")
#undef CC_NODE
	for (const Body &body : BODIES) {
		body_option->add_item(body.label);
	}
	for (const Tone &tone : SKIN_TONES) {
		skin_tone_option->add_item(tone.label);
	}
	for (const Tone &color : HAIR_COLORS) {
		hair_color_option->add_item(color.label);
	}
	for (const Named &color : EYE_COLORS) {
		eye_color_option->add_item(color.label);
	}
	for (int i = 0; i < 3; i++) {
		outfit_option->add_item(OUTFITS[i].label);
		if (outfit_id == OUTFITS[i].id) {
			outfit_option->select(i);
		}
	}
	hair_slot.kind = SLOT_HAIR;
	hair_slot.option = hair_option;
	find_slot_index(hair_slot, "simple_parted");
	facial_hair_slot.kind = SLOT_BEARD;
	facial_hair_slot.option = facial_hair_option;
	eyebrows_slot.kind = SLOT_BROWS;
	eyebrows_slot.option = eyebrows_option;
	find_slot_index(eyebrows_slot, "eyebrows_regular");
	auto on = [this](Object *p_from, const char *p_signal, const char *p_method) { p_from->connect(p_signal, Callable(this, p_method)); };
	on(body_option, "item_selected", "_on_body_selected");
	hair_option->connect("item_selected", Callable(this, "_on_slot_selected").bind(SLOT_HAIR));
	facial_hair_option->connect("item_selected", Callable(this, "_on_slot_selected").bind(SLOT_BEARD));
	eyebrows_option->connect("item_selected", Callable(this, "_on_slot_selected").bind(SLOT_BROWS));
	on(hair_color_option, "item_selected", "_on_hair_color_selected");
	on(eye_color_option, "item_selected", "_on_eye_color_selected");
	on(skin_tone_option, "item_selected", "_on_skin_tone_selected");
	on(outfit_option, "item_selected", "_on_outfit_selected");
	on(outfit_debug_colors, "toggled", "_on_outfit_debug_colors_toggled");
	on(outfit_show_clipping, "toggled", "_on_outfit_show_clipping_toggled");
	on(edit_fit_button, "toggled", "_on_edit_fit_toggled");
	on(fit_show_control_points, "toggled", "_on_fit_show_control_points_toggled");
	on(fit_distance, "value_changed", "_on_fit_value_changed");
	on(fit_radius, "value_changed", "_on_fit_value_changed");
	fit_distance_slider->connect("value_changed", Callable(this, "_on_fit_slider_changed").bind(fit_distance));
	fit_radius_slider->connect("value_changed", Callable(this, "_on_fit_slider_changed").bind(fit_radius));
	on(fit_reset_distance, "pressed", "_on_fit_reset_distance");
	on(fit_reset_radius, "pressed", "_on_fit_reset_radius");
	on(fit_auto_clearance, "value_changed", "_on_fit_auto_clearance_changed");
	on(fit_auto_clearance_slider, "value_changed", "_on_fit_auto_clearance_changed");
	on(fit_reset_auto_clearance, "pressed", "_on_fit_reset_auto_clearance");
	on(fit_auto_adjust, "pressed", "_on_fit_auto_adjust");
	on(fit_surface_selector, "item_selected", "_on_fit_surface_selected");
	on(fit_component_selector, "item_selected", "_on_fit_component_selected");
	on(fit_isolate_selected, "toggled", "_on_fit_isolate_selected_toggled");
	on(fit_reset_all, "pressed", "_on_fit_reset_all");
	on(fit_save, "pressed", "_on_fit_save");
	on(start_button, "pressed", "_on_start_pressed");
	fit_editor = memnew(OutfitFitEditor);
	add_child(fit_editor);
	fit_editor->setup(camera);
	Dictionary config;
	config["orbit_sensitivity"] = ORBIT_SENS;
	config["zoom_step"] = ZOOM_STEP;
	config["minimum_distance"] = MIN_ORBIT_DISTANCE;
	config["maximum_distance"] = MAX_ORBIT_DISTANCE;
	config["face_target"] = Vector3(0.0f, 1.65f, 0.0f);
	config["face_distance"] = FACE_ORBIT_DISTANCE;
	config["default_target"] = default_orbit_target();
	config["default_distance"] = default_orbit_distance();
	config["comparison_spacing"] = COMPARISON_SPACING;
	config["comparison_distance_bonus"] = COMPARISON_DISTANCE_BONUS;
	fit_camera->setup(this, camera, fit_editor, Callable(this, "_comparison_enabled"), config);
	fit_free_camera->connect("toggled", Callable(fit_camera.ptr(), "toggle"));
	fit_comparison->setup(this, fit_editor, COMPARISON_SPACING, COMPARISON_DISTANCE_BONUS, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
	fit_compare_original->connect("toggled", Callable(fit_comparison.ptr(), "toggle"));
	on(fit_editor, "selection_changed", "_on_fit_selection_changed");
	on(fit_editor, "selection_cleared", "_on_fit_selection_cleared");
	on(fit_editor, "status_changed", "_on_fit_status_changed");
	Node *stored = profile();
	if (stored != nullptr && (bool)stored->get("has_profile")) {
		select_stored_profile();
	}
	body_option->select(body_index);
	for (int i = 0; i < 6; i++) {
		if (hair_color == HAIR_COLORS[i].id) {
			hair_color_option->select(i);
			break;
		}
	}
	for (int i = 0; i < 5; i++) {
		if (eye_color == EYE_COLORS[i].id) {
			eye_color_option->select(i);
			break;
		}
	}
	for (int i = 0; i < 4; i++) {
		if (skin_tone == SKIN_TONES[i].id) {
			skin_tone_option->select(i);
			break;
		}
	}
	populate_and_select_slots();
	update_orbit_camera();
	rebuild_preview();
}

void CharacterCreator::_process(double p_delta) {
	fit_camera->process(p_delta);
}

void CharacterCreator::_exit_tree() {
	fit_camera->release();
}

void CharacterCreator::_unhandled_input(const Ref<InputEvent> &p_event) {
	fit_camera->handle_input(p_event);
}

Node *CharacterCreator::profile() const {
	return get_node_or_null(NodePath("/root/PlayerProfile"));
}

MeshInstance3D *CharacterCreator::base_mesh() const {
	Node3D *body = preview_body();
	return body != nullptr ? Object::cast_to<MeshInstance3D>(body->find_child(BODIES[body_index].mesh_name, true, false)) : nullptr;
}

CharacterCreator::Slot *CharacterCreator::slot_of(int p_kind) {
	return p_kind == SLOT_HAIR ? &hair_slot : (p_kind == SLOT_BEARD ? &facial_hair_slot : &eyebrows_slot);
}

// Defaults (Male, Simple Parted, no beard, Regular eyebrows, brown hair and eyes, Caramel skin) stand unless a stored profile has an opinion.
void CharacterCreator::select_stored_profile() {
	Node *stored = profile();
	for (int i = 0; i < 2; i++) {
		if (String(stored->get("character_kind")) == BODIES[i].kind_id) {
			body_index = i;
			break;
		}
	}
	find_slot_index(hair_slot, stored->get("hairstyle_id"));
	find_slot_index(facial_hair_slot, stored->get("facial_hair_id"));
	find_slot_index(eyebrows_slot, stored->get("eyebrows_id"));
	hair_color = stored->get("hair_color_id");
	eye_color = stored->get("eye_color_id");
	skin_tone = stored->get("skin_tone");
}

void CharacterCreator::find_slot_index(Slot &p_slot, const String &p_id) {
	int64_t count = 0;
	const Part *parts = parts_of(p_slot.kind, count);
	for (int64_t i = 0; i < count; i++) {
		if (p_id == parts[i].id) {
			p_slot.index = i;
			return;
		}
	}
}

String CharacterCreator::slot_id(const Slot &p_slot) const {
	int64_t count = 0;
	return parts_of(p_slot.kind, count)[p_slot.index].id;
}

// Repopulates the three dropdowns for the current body (no beard for Female) and re-selects each slot's target, or its first row when it is not valid here.
void CharacterCreator::populate_and_select_slots() {
	const String kind = BODIES[body_index].kind_id;
	for (Slot *slot : { &hair_slot, &facial_hair_slot, &eyebrows_slot }) {
		slot->option->clear();
		slot->indices.clear();
		int64_t count = 0;
		const Part *parts = parts_of(slot->kind, count);
		for (int64_t i = 0; i < count; i++) {
			if (parts[i].only_body == nullptr || kind == parts[i].only_body) {
				slot->option->add_item(parts[i].label);
				slot->indices.push_back(i);
			}
		}
		const auto found = std::find(slot->indices.begin(), slot->indices.end(), slot->index);
		int64_t option_index = 0;
		if (found != slot->indices.end()) {
			option_index = found - slot->indices.begin();
		} else {
			slot->index = slot->indices.empty() ? 0 : slot->indices[0];
		}
		slot->option->select((int32_t)option_index);
	}
	facial_hair_row->set_visible(facial_hair_slot.indices.size() > 1);
	eyebrows_row->set_visible(eyebrows_slot.indices.size() > 1);
}

void CharacterCreator::on_body_selected(int64_t p_index) {
	body_index = p_index;
	populate_and_select_slots();
	rebuild_preview();
}

void CharacterCreator::on_slot_selected(int64_t p_option_index, int p_slot) {
	Slot *slot = slot_of(p_slot);
	slot->index = slot->indices[p_option_index];
	rebuild_cosmetic(*slot);
	fit_comparison->rebuild();
}

// Re-tints whichever parts are attached: the three share one hair colour.
void CharacterCreator::on_hair_color_selected(int64_t p_index) {
	hair_color = HAIR_COLORS[p_index].id;
	for (Slot *slot : { &hair_slot, &facial_hair_slot, &eyebrows_slot }) {
		rebuild_cosmetic(*slot);
	}
	fit_comparison->rebuild();
}

void CharacterCreator::on_eye_color_selected(int64_t p_index) {
	eye_color = EYE_COLORS[p_index].id;
	apply_eye_color();
	fit_comparison->rebuild();
}

void CharacterCreator::on_skin_tone_selected(int64_t p_index) {
	skin_tone = SKIN_TONES[p_index].id;
	apply_skin_tone();
	if (outfit_id != "none") {
		rebuild_outfit();
	}
}

void CharacterCreator::on_outfit_selected(int64_t p_index) {
	outfit_id = OUTFITS[p_index].id;
	rebuild_outfit();
}

void CharacterCreator::on_outfit_debug_colors_toggled(bool p_enabled) {
	debug_colors = p_enabled;
	outfit_show_clipping->set_disabled(!p_enabled);
	refresh_outfit_debug_preview();
}

void CharacterCreator::on_outfit_show_clipping_toggled(bool p_enabled) {
	show_clipping = p_enabled;
	refresh_outfit_debug_preview();
}

void CharacterCreator::refresh_outfit_debug_preview() {
	if (preview_body() == nullptr || preview_outfit() == nullptr) {
		return;
	}
	MeshInstance3D *base = base_mesh();
	if (base == nullptr) {
		return;
	}
	fit_editor->set_clipping_visualization(debug_colors && show_clipping);
	apply_body_debug_material(base);
	apply_outfit_materials(preview_outfit());
	fit_comparison->refresh_materials();
}

void CharacterCreator::on_edit_fit_toggled(bool p_enabled) {
	if (p_enabled && !fit_editor->has_outfit()) {
		edit_fit_button->set_pressed_no_signal(false);
		return;
	}
	fit_panel->set_visible(p_enabled);
	fit_editor->set_editing(p_enabled);
	if (!p_enabled) {
		fit_camera->release();
	}
	if (!p_enabled && fit_comparison->get_enabled()) {
		fit_compare_original->set_pressed_no_signal(false);
		fit_comparison->toggle(false);
	}
	if (p_enabled) {
		face_focused = false;
		orbit_target = default_orbit_target();
		orbit_distance = default_orbit_distance();
		update_orbit_camera();
	}
}

void CharacterCreator::on_fit_show_control_points_toggled(bool p_enabled) {
	fit_editor->set_control_points_visible(p_enabled);
}

void CharacterCreator::on_fit_selection_changed(const String &p_label, double p_distance, double p_radius) {
	updating_fit_controls = true;
	fit_selection->set_text(p_label);
	fit_distance->set_value(p_distance * 100.0);
	fit_radius->set_value(p_radius);
	fit_distance_slider->set_value(p_distance * 100.0);
	fit_radius_slider->set_value(p_radius);
	set_fit_controls_enabled(true);
	sync_surface_selector_to_selection();
	sync_fit_isolation_control();
	updating_fit_controls = false;
	MeshInstance3D *base = base_mesh();
	if (base != nullptr) {
		apply_body_debug_material(base);
	}
	apply_outfit_materials(preview_outfit());
	fit_comparison->refresh_materials();
	focus_camera_on_selected_surface();
}

void CharacterCreator::focus_camera_on_selected_surface() {
	if (fit_camera->get_enabled()) {
		return;
	}
	const Vector3 center = fit_editor->get_selected_surface_center();
	if (center.is_zero_approx()) {
		return;
	}
	Vector3 focus = center;
	if (fit_comparison->get_enabled()) {
		focus.x -= (real_t)(COMPARISON_SPACING * 0.5);
	}
	const Vector3 current = camera->get_global_position();
	Vector3 flat = (focus - current) * Vector3(1, 0, 1);
	flat = (double)flat.length_squared() < 0.0001 ? Vector3(0, 0, -1) : flat.normalized();
	const double distance = fit_comparison->get_enabled() ? 1.2 + COMPARISON_DISTANCE_BONUS : 1.2;
	Vector3 target = focus - flat * (real_t)distance;
	target.y = focus.y;
	const Vector3 offset = target - focus;
	face_focused = false;
	orbit_target = focus;
	orbit_distance = offset.length();
	if (orbit_distance > 0.0001) {
		orbit_yaw = std::atan2((double)offset.x, (double)offset.z);
		orbit_pitch = std::asin(CLAMP((double)offset.y / orbit_distance, -1.0, 1.0));
	}
	if (camera_tween.is_valid()) {
		camera_tween->kill();
	}
	camera_tween = create_tween();
	camera_tween->set_ease(Tween::EASE_OUT)->set_trans(Tween::TRANS_CUBIC);
	camera_tween->tween_method(Callable(this, "_focus_step").bind(focus), current, target, 0.35);
}

void CharacterCreator::focus_step(const Vector3 &p_position, const Vector3 &p_focus) {
	camera->set_global_position(p_position);
	camera->look_at(p_focus, Vector3(0, 1, 0));
}

void CharacterCreator::on_fit_selection_cleared() {
	fit_selection->set_text("No point selected");
	set_fit_controls_enabled(false);
	if (fit_surface_selector->get_item_count() > 0) {
		fit_surface_selector->select(0);
	}
	refresh_component_selector();
	sync_fit_isolation_control();
	MeshInstance3D *base = base_mesh();
	if (base != nullptr) {
		apply_body_debug_material(base);
	}
	if (preview_outfit() != nullptr) {
		apply_outfit_materials(preview_outfit());
	}
	fit_comparison->refresh_materials();
}

void CharacterCreator::on_fit_value_changed(double) {
	if (updating_fit_controls) {
		return;
	}
	updating_fit_controls = true;
	fit_distance_slider->set_value(fit_distance->get_value());
	fit_radius_slider->set_value(fit_radius->get_value());
	updating_fit_controls = false;
	apply_fit_control_values();
}

void CharacterCreator::on_fit_slider_changed(double p_value, SpinBox *p_input) {
	if (updating_fit_controls) {
		return;
	}
	updating_fit_controls = true;
	p_input->set_value(p_value);
	updating_fit_controls = false;
	apply_fit_control_values();
}

void CharacterCreator::apply_fit_control_values() {
	fit_editor->set_selected_distance(fit_distance->get_value() / 100.0, fit_radius->get_value());
}

void CharacterCreator::on_fit_reset_distance() {
	fit_editor->reset_selected_distance();
}

void CharacterCreator::on_fit_reset_radius() {
	updating_fit_controls = true;
	fit_radius->set_value(0.08);
	fit_radius_slider->set_value(0.08);
	updating_fit_controls = false;
	apply_fit_control_values();
}

void CharacterCreator::on_fit_reset_all() {
	fit_editor->reset_all();
}

void CharacterCreator::on_fit_auto_clearance_changed(double p_value) {
	if (updating_fit_controls) {
		return;
	}
	updating_fit_controls = true;
	fit_auto_clearance->set_value(p_value);
	fit_auto_clearance_slider->set_value(p_value);
	updating_fit_controls = false;
}

void CharacterCreator::on_fit_reset_auto_clearance() {
	fit_auto_clearance->set_value(0.5);
}

void CharacterCreator::on_fit_auto_adjust() {
	fit_auto_adjust->set_disabled(true);
	const Dictionary selected = fit_editor->get_selected_surface();
	const String clearance = one_decimal(fit_auto_clearance->get_value() * 10.0);
	String scope = "the complete outfit";
	if (selected.is_empty()) {
		fit_status->set_text(String("Contact-fitting all surfaces with ") + clearance + String(" mm clearance..."));
	} else if ((int64_t)selected.get("component_index", -1) >= 0) {
		scope = "the selected component";
		fit_status->set_text(String("Contact-fitting selected component with ") + clearance + String(" mm clearance..."));
	} else {
		scope = "the selected surface";
		fit_status->set_text(String("Contact-fitting selected surface with ") + clearance + String(" mm clearance..."));
	}
	auto_adjust_message->set_text(String("Fitting ") + scope + String(".\nPlease wait; this can take about a minute."));
	auto_adjust_overlay->set_visible(true);
	Input::get_singleton()->set_default_cursor_shape(Input::CURSOR_WAIT);
	// two frames so the overlay is drawn before the (blocking) fit
	get_tree()->connect("process_frame", Callable(this, "_auto_adjust_wait"), CONNECT_ONE_SHOT);
}

void CharacterCreator::auto_adjust_wait() {
	get_tree()->connect("process_frame", Callable(this, "_auto_adjust_run"), CONNECT_ONE_SHOT);
}

void CharacterCreator::auto_adjust_run() {
	// (the selection as it was when the button was pressed: nothing can change it in the two frames under the overlay)
	if (fit_editor->get_selected_surface().is_empty()) {
		fit_editor->auto_adjust(fit_auto_clearance->get_value() / 100.0);
	} else {
		fit_editor->fit_selected_surface(fit_auto_clearance->get_value() / 100.0);
	}
	auto_adjust_overlay->set_visible(false);
	Input::get_singleton()->set_default_cursor_shape(Input::CURSOR_ARROW);
	fit_auto_adjust->set_disabled(false);
}

void CharacterCreator::on_fit_surface_selected(int64_t p_index) {
	if (updating_fit_controls) {
		return;
	}
	if (p_index == 0) {
		fit_editor->clear_surface_selection();
		refresh_component_selector();
		return;
	}
	const TypedArray<Dictionary> items = fit_editor->get_clothing_surfaces();
	const int64_t index = p_index - 1;
	if (index < 0 || index >= items.size()) {
		return;
	}
	const Dictionary item = items[index];
	fit_editor->select_surface(item["mesh_key"], item["surface_index"]);
	refresh_component_selector(item["mesh_key"], item["surface_index"]);
}

void CharacterCreator::on_fit_component_selected(int64_t p_index) {
	if (updating_fit_controls) {
		return;
	}
	const Dictionary selected = fit_editor->get_selected_surface();
	if (selected.is_empty()) {
		return;
	}
	const String mesh_key = selected["mesh_key"];
	const int64_t surface = selected["surface_index"];
	if (p_index == 0) {
		fit_editor->select_surface(mesh_key, surface);
		return;
	}
	const TypedArray<Dictionary> items = fit_editor->get_surface_components(mesh_key, surface);
	const int64_t index = p_index - 1;
	if (index < 0 || index >= items.size()) {
		return;
	}
	fit_editor->select_surface(mesh_key, surface, ((Dictionary)items[index])["component_index"]);
}

void CharacterCreator::on_fit_isolate_selected_toggled(bool p_enabled) {
	if (updating_fit_controls) {
		return;
	}
	fit_editor->set_isolate_selected(p_enabled);
	sync_fit_isolation_control();
	MeshInstance3D *base = base_mesh();
	if (base != nullptr) {
		apply_body_debug_material(base);
	}
	if (preview_outfit() != nullptr) {
		apply_outfit_materials(preview_outfit());
	}
}

String CharacterCreator::comparison_body_mesh_name() const {
	return BODIES[body_index].mesh_name;
}

bool CharacterCreator::comparison_enabled() const {
	return fit_comparison->get_enabled();
}

void CharacterCreator::sync_fit_isolation_control() {
	const Dictionary selected = fit_editor->get_selected_surface();
	const bool can = !selected.is_empty() && (int64_t)selected.get("component_index", -1) >= 0 && !fit_comparison->get_enabled();
	fit_isolate_selected->set_disabled(!can);
	fit_isolate_selected->set_pressed_no_signal(can && fit_editor->get_isolate_selected());
}

void CharacterCreator::refresh_component_selector(const String &p_mesh_key, int64_t p_surface, int64_t p_selected) {
	updating_fit_controls = true;
	fit_component_selector->clear();
	fit_component_selector->add_item("All components");
	TypedArray<Dictionary> items;
	if (!p_mesh_key.is_empty() && p_surface >= 0) {
		items = fit_editor->get_surface_components(p_mesh_key, p_surface);
	}
	for (int64_t i = 0; i < items.size(); i++) {
		fit_component_selector->add_item(((Dictionary)items[i])["name"]);
	}
	fit_component_selector->set_disabled(items.size() <= 1);
	fit_component_selector->select(0);
	if (p_selected >= 0) {
		for (int64_t i = 0; i < items.size(); i++) {
			if ((int64_t)((Dictionary)items[i])["component_index"] == p_selected) {
				fit_component_selector->select((int32_t)(i + 1));
				break;
			}
		}
	}
	updating_fit_controls = false;
}

void CharacterCreator::refresh_surface_selector() {
	fit_surface_selector->clear();
	fit_surface_selector->add_item("All surfaces");
	const TypedArray<Dictionary> items = fit_editor->get_clothing_surfaces();
	for (int64_t i = 0; i < items.size(); i++) {
		fit_surface_selector->add_item(((Dictionary)items[i])["name"]);
	}
	fit_surface_selector->select(0);
	refresh_component_selector();
	sync_fit_isolation_control();
	if (items.is_empty()) {
		fit_status->set_text("No clothing surfaces found");
		return;
	}
	PackedStringArray names;
	for (int64_t i = 0; i < items.size(); i++) {
		names.push_back(String("\"") + String(((Dictionary)items[i])["name"]) + String("\""));
	}
	fit_status->set_text(String("Surfaces: ") + String(", ").join(names));
}

void CharacterCreator::sync_surface_selector_to_selection() {
	const Dictionary selected = fit_editor->get_selected_surface();
	if (selected.is_empty()) {
		fit_surface_selector->select(-1);
		refresh_component_selector();
		return;
	}
	const String mesh_key = selected["mesh_key"];
	const int64_t surface = selected["surface_index"];
	const int64_t component = selected.get("component_index", -1);
	const TypedArray<Dictionary> items = fit_editor->get_clothing_surfaces();
	for (int64_t i = 0; i < items.size(); i++) {
		const Dictionary item = items[i];
		if ((String)item["mesh_key"] == mesh_key && (int64_t)item["surface_index"] == surface) {
			fit_surface_selector->select((int32_t)(i + 1));
			refresh_component_selector(mesh_key, surface, component);
			return;
		}
	}
	fit_surface_selector->select(0);
	refresh_component_selector();
}

void CharacterCreator::on_fit_save() {
	fit_editor->save_profile();
}

void CharacterCreator::on_fit_status_changed(const String &p_message) {
	fit_status->set_text(p_message);
}

void CharacterCreator::set_fit_controls_enabled(bool p_enabled) {
	fit_distance->set_editable(p_enabled);
	fit_radius->set_editable(p_enabled);
	fit_distance_slider->set_editable(p_enabled);
	fit_radius_slider->set_editable(p_enabled);
	fit_reset_distance->set_disabled(!p_enabled);
	fit_reset_radius->set_disabled(!p_enabled);
}

void CharacterCreator::on_start_pressed() {
	Node *stored = profile();
	if (stored != nullptr) {
		Array args;
		args.push_back(String(BODIES[body_index].kind_id));
		args.push_back(slot_id(hair_slot));
		args.push_back(slot_id(facial_hair_slot));
		args.push_back(slot_id(eyebrows_slot));
		args.push_back(hair_color);
		args.push_back(eye_color);
		args.push_back(skin_tone);
		stored->callv("set_profile", args);
	}
	get_tree()->change_scene_to_file(NEXT_SCENE);
}

void CharacterCreator::rebuild_preview() {
	Node3D *old = preview_body();
	if (old != nullptr) {
		old->queue_free();
	}
	const Ref<PackedScene> scene = load_resource(BODIES[body_index].model_path);
	Node3D *body = Object::cast_to<Node3D>(scene->instantiate());
	preview_body_id = body->get_instance_id();
	preview_root->add_child(body);
	hide_builtin_eyebrows();
	apply_skin_tone();
	apply_eye_color();
	for (Slot *slot : { &hair_slot, &facial_hair_slot, &eyebrows_slot }) {
		rebuild_cosmetic(*slot);
	}
	rebuild_outfit();
}

// Baseline preview: the complete body with the clothing layered over it; the outfit's own duplicate skin is hidden.
void CharacterCreator::rebuild_outfit() {
	fit_comparison->clear();
	if (fit_editor != nullptr) {
		fit_editor->clear_outfit();
	}
	edit_fit_button->set_disabled(true);
	Node3D *old = preview_outfit();
	if (old != nullptr) {
		old->queue_free();
		preview_outfit_id = ObjectID();
	}
	MeshInstance3D *base = base_mesh();
	const Body &body = BODIES[body_index];
	const String path = outfit_id == "peasant" ? String(body.peasant) : (outfit_id == "ranger" ? String(body.ranger) : String());
	if (base != nullptr) {
		apply_body_debug_material(base);
	}
	if (path.is_empty()) {
		if (fit_comparison->get_enabled()) {
			fit_compare_original->set_pressed_no_signal(false);
			fit_comparison->toggle(false);
		}
		edit_fit_button->set_pressed_no_signal(false);
		fit_panel->set_visible(false);
		fit_editor->set_editing(false);
		return;
	}
	const Ref<PackedScene> scene = load_resource(path);
	if (scene.is_null()) {
		return;
	}
	Node3D *instance = Object::cast_to<Node3D>(scene->instantiate());
	if (instance == nullptr) {
		return;
	}
	preview_root->add_child(instance);
	preview_outfit_id = instance->get_instance_id();
	apply_outfit_materials(instance);
	fit_editor->load_outfit(instance, base, body.kind_id, outfit_id, debug_colors && show_clipping);
	refresh_surface_selector();
	edit_fit_button->set_disabled(!fit_editor->has_outfit());
	fit_comparison->rebuild();
}

void CharacterCreator::apply_body_debug_material(MeshInstance3D *p_mesh) {
	OutfitFitPresentation::apply_body_debug_material(p_mesh, debug_colors, show_clipping, !fit_editor->get_selected_surface().is_empty());
}

void CharacterCreator::apply_outfit_materials(Node3D *p_root) {
	const Ref<Shader> discard = load_resource(DISCARD_SURFACE_SHADER);
	OutfitFitPresentation::apply_outfit_materials(p_root, discard, debug_colors, show_clipping, fit_editor->get_selected_surface());
}

void CharacterCreator::update_orbit_camera() {
	fit_camera->update_orbit_camera();
}

// The imported body ships its own always visible, never tinted "Eyebrows" mesh, which showed through as a second eyebrow.
void CharacterCreator::hide_builtin_eyebrows() {
	Node *builtin = preview_body()->find_child("Eyebrows", true, false);
	if (builtin != nullptr) {
		builtin->queue_free();
	}
}

void CharacterCreator::apply_eye_color() {
	if (preview_body() == nullptr) {
		return;
	}
	MeshInstance3D *eyes = Object::cast_to<MeshInstance3D>(preview_body()->find_child("Eyes", true, false));
	if (eyes == nullptr) {
		return;
	}
	String suffix = "Brown";
	for (const Named &color : EYE_COLORS) {
		if (eye_color == color.id) {
			suffix = color.label;
			break;
		}
	}
	const Ref<Texture2D> texture = load_resource(String(BODIES[body_index].dir) + String("T_Eye_") + suffix + String(".png"));
	for (int i = 0; i < eyes->get_mesh()->get_surface_count(); i++) {
		const Ref<BaseMaterial3D> material = eyes->get_active_material(i);
		if (material.is_valid()) {
			material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
		}
	}
}

void CharacterCreator::apply_skin_tone() {
	if (preview_body() == nullptr) {
		return;
	}
	MeshInstance3D *base = base_mesh();
	if (base == nullptr) {
		return;
	}
	const Ref<Texture2D> texture = load_resource(BODIES[body_index].base_texture);
	Color tint(1, 1, 1);
	for (const Tone &tone : SKIN_TONES) {
		if (skin_tone == tone.id) {
			tint = Color(tone.r, tone.g, tone.b);
			break;
		}
	}
	for (int i = 0; i < base->get_mesh()->get_surface_count(); i++) {
		// the mesh's own material, not the active one: that can be the outfit's head mask shader
		const Ref<BaseMaterial3D> material = base->get_mesh()->surface_get_material(i);
		if (material.is_valid()) {
			material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
			material->set_albedo(tint);
		}
	}
}

// Frees the slot's previous attachment and hangs its current choice from the body's Head bone, re-expressed in the bone's rest space (the mesh is baked in world
// space), so it also follows animated poses.
void CharacterCreator::rebuild_cosmetic(Slot &p_slot) {
	Node *previous = Object::cast_to<Node>(ObjectDB::get_instance(p_slot.preview));
	if (previous != nullptr) {
		previous->queue_free();
	}
	p_slot.preview = ObjectID();
	int64_t count = 0;
	const Part &item = parts_of(p_slot.kind, count)[p_slot.index];
	if (String(item.path).is_empty() || preview_body() == nullptr) {
		return;
	}
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(preview_body()->find_child("Skeleton3D", true, false));
	const int bone = skeleton != nullptr ? skeleton->find_bone("Head") : -1;
	if (bone < 0) {
		return;
	}
	const Ref<PackedScene> scene = load_resource(item.path);
	if (scene.is_null()) {
		return;
	}
	Node3D *instance = Object::cast_to<Node3D>(scene->instantiate());
	if (instance == nullptr) {
		return;
	}
	Color tint(1, 1, 1);
	for (const Tone &color : HAIR_COLORS) {
		if (hair_color == color.id) {
			tint = Color(color.r, color.g, color.b);
			break;
		}
	}
	const TypedArray<Node> meshes = instance->find_children("*", "MeshInstance3D", true, false);
	for (int64_t m = 0; m < meshes.size(); m++) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)meshes[m]);
		for (int i = 0; i < mesh->get_mesh()->get_surface_count(); i++) {
			const Ref<BaseMaterial3D> material = mesh->get_active_material(i);
			if (material.is_valid()) {
				material->set_albedo(tint);
			}
		}
	}
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_bone_name("Head");
	skeleton->add_child(attachment);
	const double correction = hair_y_correction(BODIES[body_index].kind_id, item.id);
	instance->set_transform(skeleton->get_bone_global_rest(bone).affine_inverse() * Transform3D(Basis(), Vector3(0.0f, (real_t)correction, 0.0f)));
	attachment->add_child(instance);
	p_slot.preview = attachment->get_instance_id();
}

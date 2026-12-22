#include "character_creator_native_internal.h"

namespace {
const double ORBIT_SENS = 0.006;
const double ZOOM_STEP = 0.15;
const double MIN_ORBIT_DISTANCE = 0.5;
const double MAX_ORBIT_DISTANCE = 6.0;
const double FACE_ORBIT_DISTANCE = 0.8;
const double COMPARISON_SPACING = 1.35;
const double COMPARISON_DISTANCE_BONUS = 0.9;

const Named OUTFITS[] = { { "none", "None" }, { "peasant", "Peasant" }, { "ranger", "Ranger" } };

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

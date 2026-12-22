#include "character_creator_native_internal.h"

namespace {

const char *DISCARD_SURFACE_SHADER = "res://shaders/discard_surface.gdshader";
const char *NEXT_SCENE = "res://levels/nature_playground.tscn";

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

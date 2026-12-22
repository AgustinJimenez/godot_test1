// CharacterEditor: the panel - layout, controls, pickers and the stages.
#include "character_editor_native.h"

#include "gvhmr_pack_native.h"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/popup_menu.hpp>
#include <godot_cpp/classes/viewport.hpp>

#include <cmath>

using namespace godot;

namespace {

const double BASE_UI_HEIGHT = 900.0;
const double MIN_PANEL_WIDTH = 720.0;
const double MAX_PANEL_WIDTH = 1000.0;
const double MIN_PANEL_HEIGHT = 680.0;
const double MAX_PANEL_HEIGHT = 1000.0;
const double PANEL_WIDTH_RATIO = 0.62;
const double MAX_UI_SCALE = 1.5;
const Vector2 MIN_USER_PANEL_SIZE(620.0, 560.0);
const double MIN_BONE_SCROLL_HEIGHT = 150.0;
const double COLLAPSED_PANEL_HEIGHT = 58.0;
const double ZOOM_STEP = 0.88;
const double TOGGLE_ICON_SCALE = 1.45;
const Vector3 CHARACTER_SPAWN_POSITION(0, 0.1, 0);
const int CAMERA_MODE_ORBIT = 0;
const int CAMERA_MODE_MOVE = 1;

const Color CURRENT_STEP_COLOR(0.96, 0.98, 1.0, 1.0);
const Color AVAILABLE_STEP_COLOR(0.42, 0.76, 1.0, 1.0);
const Color VISITED_STEP_COLOR(0.72, 0.8, 0.9, 1.0);
const Color DISABLED_STEP_COLOR(0.38, 0.43, 0.5, 1.0);

const Color AXIS_COLORS[3] = { Color(0.95, 0.25, 0.22), Color(0.3, 0.9, 0.38), Color(0.25, 0.55, 1.0) };

Vector2 clamped_size(const Vector2 &p_size, const Vector2 &p_available) {
	return Vector2((real_t)CLAMP((double)p_size.x, MIN((double)MIN_USER_PANEL_SIZE.x, (double)p_available.x), (double)p_available.x),
			(real_t)CLAMP((double)p_size.y, MIN((double)MIN_USER_PANEL_SIZE.y, (double)p_available.y), (double)p_available.y));
}

} // namespace

// Triangles, vertices, parts, bones and file size: "is this character heavy".
void CharacterEditor::update_mesh_stats_label() {
	int64_t vertices = 0, triangles = 0;
	const TypedArray<MeshInstance3D> meshes = body->get_meshes();
	for (int64_t m = 0; m < meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>(meshes[m].get_validated_object());
		if (part == nullptr || part->get_mesh().is_null()) {
			continue;
		}
		const Ref<Mesh> mesh = part->get_mesh();
		for (int surface = 0; surface < mesh->get_surface_count(); surface++) {
			const Array arrays = mesh->surface_get_arrays(surface);
			const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
			vertices += points.size();
			const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
			triangles += !indices.is_empty() ? indices.size() / 3 : points.size() / 3;
		}
	}
	int64_t file_size = 0;
	if (!body->get_model_path().is_empty()) {
		const Ref<FileAccess> file = FileAccess::open(body->get_model_path(), FileAccess::READ);
		if (file.is_valid()) {
			file_size = file->get_length();
		}
	}
	Node *grid = mesh_stats_panel->get_node_or_null(NodePath("Grid"));
	ERR_FAIL_NULL(grid);
	auto set = [grid](const char *p_name, const String &p_text) {
		if (Label *label = Object::cast_to<Label>(grid->get_node_or_null(NodePath(p_name)))) {
			label->set_text(p_text);
		}
	};
	set("TrianglesValue", String::num_int64(triangles));
	set("VertsValue", String::num_int64(vertices));
	set("MeshPartsValue", String::num_int64(meshes.size()));
	set("BonesValue", String::num_int64(skeleton()->get_bone_count()));
	set("FileSizeValue", String::humanize_size(file_size));
}

Vector2 CharacterEditor::logical_viewport_size() const {
	return get_viewport()->get_visible_rect().size / (real_t)ui_scale;
}

void CharacterEditor::update_responsive_layout() {
	const Vector2 viewport_size = get_viewport()->get_visible_rect().size;
	ui_scale = CLAMP((double)viewport_size.y / BASE_UI_HEIGHT, 1.0, MAX_UI_SCALE);
	ui_layer->set_transform(Transform2D().scaled(Vector2(1, 1) * (real_t)ui_scale));
	const Vector2 logical = viewport_size / (real_t)ui_scale;
	const double width = CLAMP((double)logical.x * PANEL_WIDTH_RATIO, MIN_PANEL_WIDTH, MAX_PANEL_WIDTH);
	const double height = CLAMP((double)logical.y - 32.0, MIN_PANEL_HEIGHT, MAX_PANEL_HEIGHT);
	if (!panel_user_layout) {
		panel->set_position(Vector2(16, 16));
		panel->set_size(Vector2((real_t)width, (real_t)height));
		expanded_panel_size = panel->get_size();
	} else {
		clamp_panel_to_viewport(logical);
	}
	// the empty-state message sits in the unused panel space, outside the scroll, so it stays centred
	const double margin = 24.0;
	const double top = (double)panel->get_position().y + 178.0;
	empty_state->set_position(Vector2((real_t)((double)panel->get_position().x + margin), (real_t)top));
	empty_state->set_size(Vector2((real_t)MAX((double)panel->get_size().x - margin * 2.0, 1.0), (real_t)MAX((double)panel->get_position().y + (double)panel->get_size().y - top - margin, 1.0)));
	// the minimum size is computed from the buttons; .size may still be the stale one, overflowing the window
	const Vector2 toolbar = viewport_toolbar->get_combined_minimum_size();
	viewport_toolbar->set_size(toolbar);
	viewport_toolbar->set_position(Vector2((real_t)((double)logical.x - (double)toolbar.x - 16.0), 16));
	const Vector2 playback = playback_toolbar->get_combined_minimum_size();
	playback_toolbar->set_size(playback);
	playback_toolbar->set_position(Vector2((real_t)((double)logical.x - (double)playback.x - 16.0), (real_t)((double)logical.y - (double)playback.y - 16.0)));
	update_reference_layout(logical);
	update_panel_dependent_layout();
	update_panel_resize_handle();
}

void CharacterEditor::clamp_panel_to_viewport(const Vector2 &p_viewport) {
	const Vector2 maximum((real_t)MAX(16.0, (double)p_viewport.x - 240.0), (real_t)MAX(16.0, (double)p_viewport.y - COLLAPSED_PANEL_HEIGHT));
	panel->set_position(panel->get_position().clamp(Vector2(), maximum));
	const Vector2 available = p_viewport - panel->get_position() - Vector2(8, 8);
	if (panel_collapsed) {
		panel->set_size(Vector2((real_t)MIN((double)panel->get_size().x, (double)available.x), (real_t)COLLAPSED_PANEL_HEIGHT));
	} else {
		panel->set_size(clamped_size(panel->get_size(), available));
		expanded_panel_size = panel->get_size();
	}
}

void CharacterEditor::update_panel_dependent_layout() {
	if (!panel_collapsed) {
		Vector2 minimum = bone_scroll->get_custom_minimum_size();
		minimum.y = (real_t)(MIN_BONE_SCROLL_HEIGHT + MAX((double)panel->get_size().y - MIN_PANEL_HEIGHT, 0.0));
		bone_scroll->set_custom_minimum_size(minimum);
	}
}

void CharacterEditor::update_panel_resize_handle() {
	panel_resize_handle->set_visible(!panel_collapsed);
	panel_resize_handle->set_position(panel->get_position() + panel->get_size() - panel_resize_handle->get_size());
}

void CharacterEditor::setup_controls() {
	style_binary_toggles();
	character_picker->add_item("Select character...");
	character_picker->set_item_metadata(0, "");
	auto add_character = [this](const String &p_name, const String &p_kind) {
		character_picker->add_item(p_name);
		character_picker->set_item_metadata(character_picker->get_item_count() - 1, p_kind);
	};
	for (const char *name : { "player", "y_bot", "x_bot" }) {
		const String kind = name;
		const Dictionary info = custom_characters.get(kind, Dictionary());
		add_character(info.get("display_name", kind.capitalize()), kind);
	}
	const Array kinds = custom_characters.keys();
	for (int64_t i = 0; i < kinds.size(); i++) {
		const String kind = kinds[i];
		// "builtin_" entries mirror an already listed kind (for the game's character swap): listing them would show each one twice
		if (kind == "player" || kind == "y_bot" || kind == "x_bot" || kind.begins_with("builtin_")) {
			continue;
		}
		const Dictionary info = custom_characters[kind];
		add_character(info.get("display_name", kind.capitalize()), kind);
	}
	character_picker->connect("item_selected", callable_mp(this, &CharacterEditor::on_character_selected));
	animation_group_picker->connect("item_selected", callable_mp(this, &CharacterEditor::on_animation_group_selected));
	animation_picker->connect("item_selected", callable_mp(this, &CharacterEditor::on_animation_selected));
	attachment_picker->connect("item_selected", callable_mp(this, &CharacterEditor::on_attachment_selected));
	edit_mode_button->connect("pressed", callable_mp(this, &CharacterEditor::on_editor_mode_pressed).bind(false));
	compare_mode_button->connect("pressed", callable_mp(this, &CharacterEditor::on_editor_mode_pressed).bind(true));
	view_picker->add_item("Full body");
	view_picker->add_item("Attachment close-up");
	view_picker->add_item("Isolated attachment");
	view_picker->connect("item_selected", callable_mp(this, &CharacterEditor::on_view_selected));
	pause_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_pause_toggled));
	show_bones_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_show_bones_toggled));
	free_camera_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_free_camera_toggled));
	root_motion_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_root_motion_toggled));
	camera_mode_button->connect("pressed", callable_mp(this, &CharacterEditor::on_camera_mode_button_pressed));
	side_view_button->connect("pressed", callable_mp(this, &CharacterEditor::on_side_view_pressed));
	vertical_view_button->connect("pressed", callable_mp(this, &CharacterEditor::on_vertical_view_pressed));
	zoom_out_button->connect("pressed", callable_mp(this, &CharacterEditor::on_zoom_out_pressed));
	zoom_in_button->connect("pressed", callable_mp(this, &CharacterEditor::on_zoom_in_pressed));
	reset_view_button->connect("pressed", callable_mp(this, &CharacterEditor::on_reset_camera_view_pressed));
	collapse_panel_button->connect("pressed", callable_mp(this, &CharacterEditor::on_collapse_panel_pressed));
	title_bar->connect("gui_input", callable_mp(this, &CharacterEditor::on_title_bar_gui_input));
	panel_resize_handle->connect("gui_input", callable_mp(this, &CharacterEditor::on_panel_resize_gui_input));
	for (int axis = 0; axis < 3; axis++) {
		axis_ring_toggles[axis]->connect("toggled", callable_mp(this, &CharacterEditor::on_axis_ring_toggled).bind(axis));
		position_sliders[axis]->connect("value_changed", callable_mp(this, &CharacterEditor::on_object_position_changed).bind(axis));
		rotation_sliders[axis]->connect("value_changed", callable_mp(this, &CharacterEditor::on_object_rotation_changed).bind(axis));
		color_axis_slider(position_sliders[axis], position_values[axis], axis);
		color_axis_slider(rotation_sliders[axis], rotation_values[axis], axis);
	}
	scale_slider->connect("value_changed", callable_mp(this, &CharacterEditor::on_object_scale_changed));
	preset_path_field->set_text(current_pose_path);
	update_camera_mode_button();
	update_editor_mode_buttons();
	auto pressed = [this](const char *p_path, const Callable &p_call) {
		if (Node *button = get_node_or_null(NodePath(String("UI/Panel/PanelScroll/Margin/VBox/") + p_path))) {
			button->connect("pressed", p_call);
		}
	};
	pressed("BoneButtons/ResetBone", callable_mp(this, &CharacterEditor::on_reset_bone_pressed));
	pressed("BoneButtons/ResetAll", callable_mp(this, &CharacterEditor::on_reset_all_pressed));
	pressed("ObjectRow/BrowseObject", callable_mp(this, &CharacterEditor::on_browse_object_pressed));
	pressed("PresetRow/NewPreset", callable_mp(this, &CharacterEditor::on_new_preset_pressed));
	pressed("PresetRow/OpenPreset", callable_mp(this, &CharacterEditor::on_open_preset_pressed));
	pressed("PresetRow/SavePresetAs", callable_mp(this, &CharacterEditor::on_save_preset_as_pressed));
	save_pose_button->connect("pressed", callable_mp(this, &CharacterEditor::on_save_pose_pressed));
	load_pose_button->connect("pressed", callable_mp(this, &CharacterEditor::on_load_pose_pressed));
	pressed("PoseActions/SaveImage", callable_mp(this, &CharacterEditor::on_save_image_pressed));
	pressed("PoseActions/Copy", callable_mp(this, &CharacterEditor::on_copy_pressed));
	import_character_button->connect("pressed", callable_mp(this, &CharacterEditor::on_import_character_pressed));
	import_animation_button->connect("pressed", callable_mp(this, &CharacterEditor::on_import_animation_pressed));
	object_dialog->connect("file_selected", callable_mp(this, &CharacterEditor::on_object_file_selected));
	open_preset_dialog->connect("file_selected", callable_mp(this, &CharacterEditor::on_preset_file_selected));
	save_preset_dialog->connect("file_selected", callable_mp(this, &CharacterEditor::on_save_preset_file_selected));
	import_dialog->connect("file_selected", callable_mp(this, &CharacterEditor::on_import_file_selected));
}

// The check buttons at 1.45x, green when on and red when off.
void CharacterEditor::style_binary_toggles() {
	const TypedArray<Node> toggles = panel->find_children("*", "CheckButton", true, false);
	if (toggles.is_empty()) {
		return;
	}
	CheckButton *source = Object::cast_to<CheckButton>((Object *)toggles[0]);
	Dictionary scaled;
	for (const char *name : { "checked", "unchecked", "checked_disabled", "unchecked_disabled", "checked_mirrored", "unchecked_mirrored", "checked_disabled_mirrored",
				 "unchecked_disabled_mirrored" }) {
		const Ref<Texture2D> icon = source->get_theme_icon(name, "CheckButton");
		if (icon.is_null()) {
			continue;
		}
		const Ref<Image> image = icon->get_image();
		if (image.is_null() || image->is_empty()) {
			continue;
		}
		image->resize(MAX((int)Math::round(image->get_width() * TOGGLE_ICON_SCALE), 1), MAX((int)Math::round(image->get_height() * TOGGLE_ICON_SCALE), 1), Image::INTERPOLATE_LANCZOS);
		scaled[StringName(name)] = ImageTexture::create_from_image(image);
	}
	const Array names = scaled.keys();
	for (int64_t i = 0; i < toggles.size(); i++) {
		CheckButton *toggle = Object::cast_to<CheckButton>((Object *)toggles[i]);
		Vector2 minimum = toggle->get_custom_minimum_size();
		minimum.y = (real_t)MAX((double)minimum.y, 42.0);
		toggle->set_custom_minimum_size(minimum);
		toggle->add_theme_color_override("button_checked_color", Color(0.22, 0.82, 0.42, 1.0));
		toggle->add_theme_color_override("button_unchecked_color", Color(0.95, 0.28, 0.3, 1.0));
		for (int64_t n = 0; n < names.size(); n++) {
			toggle->add_theme_icon_override(names[n], scaled[names[n]]);
		}
	}
}

void CharacterEditor::on_editor_mode_pressed(bool p_compare) {
	if (body.is_null() || !body->get_supports_comparison()) {
		return;
	}
	view_picker->select(0);
	view_picker->set_disabled(p_compare);
	if (body->get_supports_isolated_attachment() && body->get_mesh() != nullptr && full_body_mesh.is_valid()) {
		body->get_mesh()->set_mesh(full_body_mesh);
	}
	joint_focus_active = false;
	orbiting = false;
	orbiting_joint = false;
	const String status = comparison->set_enabled(p_compare, current_animation);
	comparison->set_paused(pause_toggle->is_pressed());
	update_editor_mode_buttons();
	frame_full_body();
	status_label->set_text(status);
}

void CharacterEditor::update_editor_mode_buttons() {
	edit_mode_button->set_pressed_no_signal(!comparison->get_enabled());
	compare_mode_button->set_pressed_no_signal(comparison->get_enabled());
}

// Before a toolbar preset jumps the camera: drop whatever gesture is mid-drag, and Free Camera.
void CharacterEditor::reset_camera_interaction_state() {
	captured = false;
	orbiting = false;
	orbiting_joint = false;
	end_camera_move();
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	if (free_camera_toggle->is_pressed()) {
		free_camera_toggle->set_pressed_no_signal(false);
	}
}

void CharacterEditor::on_camera_mode_button_pressed() {
	camera_mode = camera_mode == CAMERA_MODE_ORBIT ? CAMERA_MODE_MOVE : CAMERA_MODE_ORBIT;
	reset_camera_interaction_state();
	update_camera_mode_button();
	status_label->set_text("");
}

void CharacterEditor::update_camera_mode_button() {
	const bool orbit = camera_mode == CAMERA_MODE_ORBIT;
	camera_mode_button->set_button_icon(orbit ? orbit_icon : move_icon);
	camera_mode_button->set_tooltip_text(orbit ? "Orbit camera (click to switch to Move)" : "Move camera (click to switch to Orbit)");
}

void CharacterEditor::on_side_view_pressed() {
	const char *names[4] = { "front", "right", "back", "left" };
	reset_camera_interaction_state();
	snap_side_view(side_view_index);
	const String current = names[side_view_index];
	side_view_index = (side_view_index + 1) % 4;
	side_view_button->set_tooltip_text(vformat("Snap to %s view (click to cycle to %s)", current, names[side_view_index]));
	status_label->set_text("");
}

void CharacterEditor::on_vertical_view_pressed() {
	vertical_view_is_top = !vertical_view_is_top;
	reset_camera_interaction_state();
	snap_vertical_view(vertical_view_is_top);
	vertical_view_button->set_tooltip_text(vertical_view_is_top ? "Snap to top view (click to switch to bottom)" : "Snap to bottom view (click to switch to top)");
	status_label->set_text("");
}

void CharacterEditor::on_zoom_out_pressed() {
	apply_camera_zoom(1.0 / ZOOM_STEP);
}

void CharacterEditor::on_zoom_in_pressed() {
	apply_camera_zoom(ZOOM_STEP);
}

void CharacterEditor::on_reset_camera_view_pressed() {
	view_picker->select(0);
	on_view_selected(0);
	status_label->set_text("");
}

void CharacterEditor::on_collapse_panel_pressed() {
	panel_collapsed = !panel_collapsed;
	panel_user_layout = true;
	if (panel_collapsed) {
		expanded_panel_size = panel->get_size();
	}
	for (int i = 0; i < panel_vbox->get_child_count(); i++) {
		Control *child = Object::cast_to<Control>(panel_vbox->get_child(i));
		if (child != nullptr && child != title_bar) {
			child->set_visible(!panel_collapsed);
		}
	}
	collapse_panel_button->set_button_icon(panel_collapsed ? expand_icon : collapse_icon);
	collapse_panel_button->set_tooltip_text(panel_collapsed ? "Restore panel" : "Minimize panel");
	if (panel_collapsed) {
		panel->set_size(Vector2(panel->get_size().x, (real_t)COLLAPSED_PANEL_HEIGHT));
	} else {
		panel->set_size(expanded_panel_size);
		update_stage();
	}
	update_panel_dependent_layout();
	update_panel_resize_handle();
}

void CharacterEditor::on_title_bar_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid() && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		dragging_panel = button->is_pressed();
		if (button->is_pressed()) {
			panel_user_layout = true;
		}
	} else if (motion.is_valid() && dragging_panel) {
		panel->set_position(panel->get_position() + motion->get_relative() / (real_t)ui_scale);
		clamp_panel_to_viewport(logical_viewport_size());
		update_panel_resize_handle();
	}
}

void CharacterEditor::on_panel_resize_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid() && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		resizing_panel = button->is_pressed();
		if (button->is_pressed()) {
			panel_user_layout = true;
		}
	} else if (motion.is_valid() && resizing_panel) {
		const Vector2 available = logical_viewport_size() - panel->get_position() - Vector2(8, 8);
		const Vector2 desired = clamped_size(panel->get_size() + motion->get_relative() / (real_t)ui_scale, available);
		Vector2 minimum = bone_scroll->get_custom_minimum_size();
		minimum.y = (real_t)(MIN_BONE_SCROLL_HEIGHT + MAX((double)desired.y - MIN_PANEL_HEIGHT, 0.0));
		bone_scroll->set_custom_minimum_size(minimum);
		panel->set_size(desired);
		expanded_panel_size = panel->get_size();
		update_panel_resize_handle();
	}
}

void CharacterEditor::color_axis_slider(HSlider *p_slider, Label *p_value, int p_axis) {
	p_slider->set_modulate(AXIS_COLORS[p_axis]);
	p_value->add_theme_color_override("font_color", AXIS_COLORS[p_axis]);
	if (Label *axis_label = Object::cast_to<Label>(p_slider->get_parent()->get_node_or_null(NodePath("Axis")))) {
		axis_label->add_theme_color_override("font_color", AXIS_COLORS[p_axis]);
	}
}

// ---- pickers ----------------------------------------------------------------------------------------------------------------------------------------------------

// Per character: the groups and the current clip.
void CharacterEditor::populate_animation_controls() {
	animation_group_picker->clear();
	animation_group_picker->add_item("Select animation package...");
	animation_group_picker->set_item_metadata(0, StringName());
	animation_groups = body->get_animation_groups();
	animation_groups[StringName("Base Pose")] = Array::make(StringName());
	const Dictionary from_packages = package_groups();
	const Array package_names = from_packages.keys();
	for (int64_t i = 0; i < package_names.size(); i++) {
		animation_groups[package_names[i]] = from_packages[package_names[i]];
	}
	const Array names = animation_groups.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		animation_group_picker->add_item(String(names[i]));
		animation_group_picker->set_item_metadata(animation_group_picker->get_item_count() - 1, StringName(names[i]));
	}
	if (!animation_exists_in_groups(current_animation)) {
		current_animation = StringName();
	}
	animation_group_picker->select(0);
	animation_picker->clear();
	animation_picker->hide();
	if (current_animation != StringName()) {
		select_animation_in_ui(current_animation);
	}
	set_animation(current_animation);
}

bool CharacterEditor::animation_exists_in_groups(const StringName &p_name) const {
	const Array names = animation_groups.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		const Array clips = animation_groups[names[i]];
		if (clips.has(p_name)) {
			return true;
		}
	}
	return false;
}

// Per character: the bones an object can be attached to.
void CharacterEditor::populate_attachment_controls() {
	attachment_picker->clear();
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		const String name = skeleton()->get_bone_name(bone);
		attachment_picker->add_item(name);
		attachment_picker->set_item_metadata(attachment_picker->get_item_count() - 1, StringName(name));
	}
	if (skeleton()->find_bone(attachment_bone) < 0 && skeleton()->get_bone_count() > 0) {
		attachment_bone = skeleton()->get_bone_name(0);
	}
	select_attachment_in_ui(attachment_bone);
	isolated_attachment_mesh = body->get_supports_isolated_attachment() ? build_isolated_attachment_mesh() : Ref<ArrayMesh>();
}

void CharacterEditor::on_character_selected(int p_index) {
	const String kind = character_picker->get_item_metadata(p_index);
	if (kind.is_empty()) {
		unload_character();
		return;
	}
	if (kind != character_kind) {
		load_character(kind);
	}
}

void CharacterEditor::select_character_in_ui(const String &p_kind) {
	for (int i = 0; i < character_picker->get_item_count(); i++) {
		if (String(character_picker->get_item_metadata(i)) == p_kind) {
			character_picker->select(i);
			return;
		}
	}
}

void CharacterEditor::on_animation_group_selected(int p_index) {
	const StringName group = animation_group_picker->get_item_metadata(p_index);
	select_package_group(group);
	if (group == StringName()) {
		animation_picker->clear();
		animation_picker->hide();
		set_animation(StringName());
		return;
	}
	ensure_group_loaded(group);
	populate_animation_picker(group);
	set_animation(StringName());
}

void CharacterEditor::populate_animation_picker(const StringName &p_group) {
	animation_picker->clear();
	animation_picker->show();
	const Array clips = animation_groups.get(p_group, Array());
	if (p_group != StringName("Base Pose")) {
		animation_picker->add_item("No animation");
		animation_picker->set_item_metadata(0, StringName());
	}
	for (int64_t i = 0; i < clips.size(); i++) {
		const StringName clip = clips[i];
		animation_picker->add_item(clip == StringName() ? String("Base pose") : animation_display_name(clip));
		animation_picker->set_item_metadata(animation_picker->get_item_count() - 1, clip);
	}
}

void CharacterEditor::on_animation_selected(int p_index) {
	set_animation(animation_picker->get_item_metadata(p_index));
}

void CharacterEditor::reset_animation_state() {
	animation_group_picker->select(0);
	animation_picker->clear();
	animation_picker->hide();
	select_package_group(StringName());
	set_animation(StringName());
}

void CharacterEditor::set_animation(const StringName &p_name) {
	if (body.is_null()) {
		return;
	}
	const StringName previous = current_animation;
	current_animation = p_name;
	body->get_node3d()->set_position(CHARACTER_SPAWN_POSITION);
	AnimationPlayer *player = body->get_anim_player();
	if (p_name == StringName()) {
		pause_toggle->set_pressed_no_signal(false);
		pause_toggle->set_disabled(true);
		root_motion_toggle->set_disabled(true);
		if (previous != StringName()) {
			player->stop();
		}
		skeleton()->reset_bone_poses();
		skeleton()->advance(0.0);
		if (comparison->get_enabled()) {
			on_editor_mode_pressed(false);
		}
		status_label->set_text("");
		refresh_transport();
		return;
	}
	pause_toggle->set_disabled(false);
	root_motion_toggle->set_disabled(false);
	const StringName custom = String("custom/") + String(p_name);
	if (player->has_animation(custom)) {
		player->play(custom, 0.0);
	} else {
		body->play_debug_anim(p_name, 0.0);
	}
	const String status = comparison->play_animation(p_name);
	if (pause_toggle->is_pressed()) {
		player->pause();
		comparison->set_paused(true);
	}
	status_label->set_text(status);
	refresh_transport();
}

void CharacterEditor::select_animation_in_ui(const StringName &p_name) {
	for (int g = 0; g < animation_group_picker->get_item_count(); g++) {
		const StringName group = animation_group_picker->get_item_metadata(g);
		const Array clips = animation_groups.get(group, Array());
		if (!clips.has(p_name)) {
			continue;
		}
		animation_group_picker->select(g);
		populate_animation_picker(group);
		for (int a = 0; a < animation_picker->get_item_count(); a++) {
			if (StringName(animation_picker->get_item_metadata(a)) == p_name) {
				animation_picker->select(a);
				return;
			}
		}
	}
}

void CharacterEditor::on_attachment_selected(int p_index) {
	set_attachment_bone(attachment_picker->get_item_metadata(p_index), true);
}

void CharacterEditor::set_attachment_bone(const StringName &p_bone, bool p_update_view) {
	if (skeleton()->find_bone(p_bone) < 0 || object_attachment.get() == nullptr) {
		return;
	}
	attachment_bone = p_bone;
	object_attachment->set_bone_name(p_bone);
	const Ref<CharacterEditorAttachmentSlot> slot = selected_slot();
	if (slot.is_valid()) {
		slot->set_bone_name(p_bone);
	}
	isolated_attachment_mesh = build_isolated_attachment_mesh();
	if (p_update_view && view_picker->get_selected() == 2) {
		body->get_mesh()->set_mesh(isolated_attachment_mesh.is_valid() ? Ref<Mesh>(isolated_attachment_mesh) : full_body_mesh);
	}
	if (p_update_view && view_picker->get_selected() != 0) {
		frame_attachment();
	}
	status_label->set_text(vformat("Object attached to %s", p_bone));
}

void CharacterEditor::select_attachment_in_ui(const StringName &p_bone) {
	for (int i = 0; i < attachment_picker->get_item_count(); i++) {
		if (StringName(attachment_picker->get_item_metadata(i)) == p_bone) {
			attachment_picker->select(i);
			return;
		}
	}
}

// ---- stages -----------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::setup_stages() {
	for (size_t i = 0; i < stage_buttons.size(); i++) {
		stage_buttons[i]->connect("pressed", callable_mp(this, &CharacterEditor::on_stage_button).bind((int)i));
	}
	stage_controls = { character_row, mesh_stats_panel, rig_section, animation_row, editor_mode_row, attachment_slots_row, object_row, attachment_row, preset_row, view_row, display_options,
		bone_section, pose_helpers, bone_scroll, bone_buttons, pose_actions };
	stage_controls.insert(stage_controls.end(), object_transform_controls.begin(), object_transform_controls.end());
	enter_empty_stage();
}

void CharacterEditor::enter_empty_stage() {
	current_stage = STAGE_CHARACTER;
	highest_unlocked = STAGE_CHARACTER;
	viewport_toolbar->hide();
	playback_toolbar->hide();
	update_stage();
}

void CharacterEditor::stage_on_character_loaded() {
	empty_state->hide();
	viewport_toolbar->show();
	current_stage = STAGE_CHARACTER;
	highest_unlocked = is_rig_ready() ? STAGE_ANIMATION : STAGE_RIG;
	update_stage();
}

void CharacterEditor::set_rig_ready(bool p_ready) {
	highest_unlocked = p_ready ? MAX(highest_unlocked, (int)STAGE_ANIMATION) : MIN(highest_unlocked, (int)STAGE_RIG);
	update_stage();
}

void CharacterEditor::set_stage(int p_stage, bool p_allow_locked) {
	if (p_stage < STAGE_CHARACTER || p_stage > STAGE_REVIEW) {
		return;
	}
	if (p_stage != STAGE_CHARACTER && body.is_null()) {
		return;
	}
	if (p_stage > highest_unlocked && !p_allow_locked) {
		return;
	}
	if (p_allow_locked) {
		highest_unlocked = MAX(highest_unlocked, p_stage);
	}
	if (p_stage == STAGE_RIG) {
		reset_animation_state();
	}
	current_stage = p_stage;
	if (current_stage < STAGE_REVIEW) {
		highest_unlocked = MAX(highest_unlocked, current_stage + 1);
	}
	update_stage();
}

void CharacterEditor::update_stage() {
	for (Control *control : stage_controls) {
		control->hide();
	}
	const bool empty = body.is_null();
	empty_state->set_visible(current_stage == STAGE_CHARACTER && empty && !panel_collapsed);
	status_label->set_visible(!empty && current_stage != STAGE_CHARACTER);
	for (size_t i = 0; i < stage_buttons.size(); i++) {
		Button *button = stage_buttons[i];
		button->set_disabled((int)i > highest_unlocked);
		button->set_pressed_no_signal((int)i == current_stage);
		style_stage_button(button, (int)i);
	}
	switch (current_stage) {
		case STAGE_CHARACTER:
			character_row->show();
			if (!empty) {
				mesh_stats_panel->show();
			}
			break;
		case STAGE_RIG:
			rig_section->show();
			if (!empty && !show_bones_toggle->is_pressed()) {
				show_bones_toggle->set_pressed_no_signal(true);
				on_show_bones_toggled(true);
			}
			break;
		case STAGE_ANIMATION:
			animation_row->show();
			editor_mode_row->set_visible(body.is_valid() && body->get_supports_comparison());
			break;
		case STAGE_ATTACHMENTS:
			attachment_slots_row->show();
			object_row->show();
			attachment_row->show();
			for (Control *control : object_transform_controls) {
				control->show();
			}
			break;
		case STAGE_POSE:
			bone_section->show();
			bone_scroll->show();
			bone_buttons->show();
			update_pose_helpers();
			break;
		case STAGE_REVIEW:
			preset_row->show();
			view_row->show();
			pose_actions->show();
			break;
	}
	set_reference_stage_active(current_stage == STAGE_RIG && !empty);
	update_display_options();
}

void CharacterEditor::style_stage_button(Button *p_button, int p_index) {
	Color color = VISITED_STEP_COLOR;
	if (p_button->is_disabled()) {
		color = DISABLED_STEP_COLOR;
	} else if (p_index == current_stage) {
		color = CURRENT_STEP_COLOR;
	} else if (p_index == current_stage + 1) {
		color = AVAILABLE_STEP_COLOR;
	}
	p_button->add_theme_color_override("font_color", color);
	p_button->add_theme_color_override("font_hover_color", color.lightened(0.12));
	p_button->add_theme_color_override("font_pressed_color", CURRENT_STEP_COLOR);
	p_button->add_theme_color_override("font_focus_color", color);
	p_button->add_theme_color_override("font_hover_pressed_color", CURRENT_STEP_COLOR);
	p_button->add_theme_color_override("font_disabled_color", DISABLED_STEP_COLOR);
}

void CharacterEditor::update_display_options() {
	pause_toggle->hide();
	root_motion_toggle->set_visible(current_stage == STAGE_ANIMATION);
	free_camera_toggle->set_visible(current_stage == STAGE_REVIEW);
	display_options->set_visible(root_motion_toggle->is_visible() || free_camera_toggle->is_visible());
}

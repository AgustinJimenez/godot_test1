// CharacterEditor: the Rig tab (mapping an imported humanoid, generating a first rig).
#include "character_editor_native.h"

#include "character_catalog_native.h"
#include "character_editor_autorigger_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/popup_menu.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/viewport.hpp>

using namespace godot;

namespace {

const int MENU_RENAME = 1;
const int MENU_RESET_RIG = 2;
const int MENU_REMOVE = 3;
const int MENU_DELETE = 4;
const char *MIXAMO_URL = "https://www.mixamo.com/";
const char *BLENDER_URL = "https://docs.blender.org/manual/en/latest/animation/armatures/skinning/parenting.html";
const Color AXIS_COLORS[3] = { Color(0.95, 0.25, 0.22), Color(0.3, 0.9, 0.38), Color(0.25, 0.55, 1.0) };
const char *AXES[3] = { "X", "Y", "Z" };

bool is_builtin_kind(const String &p_kind) {
	return p_kind == "player" || p_kind == "y_bot" || p_kind == "x_bot";
}

Array origin_values(const Vector3 &p_value) {
	return Array::make(p_value.x, p_value.y, p_value.z);
}

void free_rows(Node *p_node) {
	const TypedArray<Node> children = p_node->get_children();
	for (int64_t i = 0; i < children.size(); i++) {
		Object *child = children[i];
		child->call("free");
	}
}

} // namespace

// Some kinds have a richer catalog entry under "builtin_<kind>": every read and write goes through this, so they cannot fork.
String CharacterEditor::resolved_custom_kind() const {
	const String builtin = String("builtin_") + character_kind;
	return custom_characters.has(builtin) ? builtin : character_kind;
}

void CharacterEditor::setup_rig() {
	reference_panel = Object::cast_to<PanelContainer>(get_node_or_null(NodePath("UI/RigReference")));
	reference_toggle = Object::cast_to<Button>(get_node_or_null(NodePath("UI/ViewportToolbar/Margin/Buttons/RigReference")));
	reference_resize_handle = Object::cast_to<Button>(get_node_or_null(NodePath("UI/RigReferenceResizeHandle")));
	reference_image = Object::cast_to<TextureRect>(get_node_or_null(NodePath("UI/RigReference/Margin/Content/Image")));
	reference_page_label = Object::cast_to<Label>(get_node_or_null(NodePath("UI/RigReference/Margin/Content/TitleBar/Page")));
	ERR_FAIL_COND(reference_panel == nullptr || reference_toggle == nullptr || reference_resize_handle == nullptr);
	reference_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_reference_toggled));
	reference_panel->get_node<Node>(NodePath("Margin/Content/TitleBar/Previous"))->connect("pressed", callable_mp(this, &CharacterEditor::on_reference_page_changed).bind(-1));
	reference_panel->get_node<Node>(NodePath("Margin/Content/TitleBar/Next"))->connect("pressed", callable_mp(this, &CharacterEditor::on_reference_page_changed).bind(1));
	reference_panel->get_node<Node>(NodePath("Margin/Content/TitleBar"))->connect("gui_input", callable_mp(this, &CharacterEditor::on_reference_title_gui_input));
	reference_resize_handle->connect("gui_input", callable_mp(this, &CharacterEditor::on_reference_resize_gui_input));
	joint_editor = Object::cast_to<VBoxContainer>(get_node_or_null(NodePath("UI/Panel/PanelScroll/Margin/VBox/RigSection/JointEditor")));
	ERR_FAIL_NULL(joint_editor);
	joint_name_label = joint_editor->get_node<Label>(NodePath("JointName"));
	for (int axis = 0; axis < 3; axis++) {
		joint_sliders[axis] = joint_editor->get_node<HSlider>(NodePath(String(AXES[axis]) + String("/Slider")));
		joint_value_labels[axis] = joint_editor->get_node<Label>(NodePath(String(AXES[axis]) + String("/Value")));
	}
	save_rig_button = joint_editor->get_node<Button>(NodePath("Actions/SaveRig"));
	reset_joint_button = joint_editor->get_node<Button>(NodePath("Actions/ResetJoint"));
	character_menu = Object::cast_to<MenuButton>(get_node_or_null(NodePath("UI/Panel/PanelScroll/Margin/VBox/CharacterRow/CharacterMenu")));
	rename_dialog = Object::cast_to<ConfirmationDialog>(get_node_or_null(NodePath("UI/RenameCharacterDialog")));
	action_modal = Object::cast_to<Control>(get_node_or_null(NodePath("UI/CharacterActionModal")));
	ERR_FAIL_COND(character_menu == nullptr || rename_dialog == nullptr || action_modal == nullptr);
	rename_field = rename_dialog->get_node<LineEdit>(NodePath("Name"));
	Node *box = action_modal->get_node<Node>(NodePath("Center/ActionPanel/Margin/VBox"));
	action_title = box->get_node<Label>(NodePath("Title"));
	action_message = box->get_node<Label>(NodePath("Message"));
	action_cancel_button = box->get_node<Button>(NodePath("Buttons/Cancel"));
	action_confirm_button = box->get_node<Button>(NodePath("Buttons/Confirm"));
	action_cancel_button->connect("pressed", callable_mp(this, &CharacterEditor::cancel_action_modal));
	action_confirm_button->connect("pressed", callable_mp(this, &CharacterEditor::on_action_modal_confirmed));
	PopupMenu *popup = character_menu->get_popup();
	popup->add_item("Rename...", MENU_RENAME);
	popup->add_item("Reset Generated Rig...", MENU_RESET_RIG);
	popup->add_separator();
	popup->add_item("Unlink from Editor...", MENU_REMOVE);
	popup->add_item("Delete Permanently...", MENU_DELETE);
	popup->connect("id_pressed", callable_mp(this, &CharacterEditor::on_character_menu_pressed));
	character_menu->connect("about_to_popup", callable_mp(this, &CharacterEditor::update_character_menu));
	rename_dialog->connect("confirmed", callable_mp(this, &CharacterEditor::on_rename_confirmed));
	rig_auto_map_button->connect("pressed", callable_mp(this, &CharacterEditor::on_auto_map_pressed));
	rig_apply_button->connect("pressed", callable_mp(this, &CharacterEditor::on_apply_pressed));
	rig_generate_button->connect("pressed", callable_mp(this, &CharacterEditor::on_generate_rig_pressed));
	for (int axis = 0; axis < 3; axis++) {
		joint_sliders[axis]->connect("value_changed", callable_mp(this, &CharacterEditor::on_joint_axis_changed).bind(axis));
	}
	save_rig_button->connect("pressed", callable_mp(this, &CharacterEditor::on_save_rig_pressed));
	reset_joint_button->connect("pressed", callable_mp(this, &CharacterEditor::on_reset_joint_pressed));
	rig_mixamo_button->connect("pressed", callable_mp(this, &CharacterEditor::open_url).bind(MIXAMO_URL));
	rig_blender_button->connect("pressed", callable_mp(this, &CharacterEditor::open_url).bind(BLENDER_URL));
	setup_custom_rig();
	update_reference_layout(logical_viewport_size());
}

void CharacterEditor::open_url(const String &p_url) {
	OS::get_singleton()->shell_open(p_url);
}

void CharacterEditor::set_reference_stage_active(bool p_active) {
	if (reference_panel == nullptr) {
		return;
	}
	const bool was_visible = reference_panel->is_visible();
	reference_stage_active = p_active;
	reference_toggle->set_visible(p_active);
	reference_panel->set_visible(p_active && reference_toggle->is_pressed());
	reference_resize_handle->set_visible(reference_panel->is_visible());
	update_reference_resize_handle();
	// the toggle changed the toolbar's width: lay it out again, or it overflows the window's edge
	update_responsive_layout();
	if (was_visible != reference_panel->is_visible() && body.is_valid()) {
		frame_full_body();
	}
}

void CharacterEditor::update_reference_layout(const Vector2 &p_viewport) {
	if (reference_panel == nullptr) {
		return;
	}
	if (!reference_user_layout) {
		const double width = CLAMP((double)p_viewport.x * 0.21, 240.0, 360.0);
		const double height = MIN((double)p_viewport.y - 112.0, width * 1.5 + 48.0);
		reference_panel->set_size(Vector2((real_t)width, (real_t)MAX(height, 400.0)));
		reference_panel->set_position(Vector2((real_t)((double)p_viewport.x - width - 16.0), (real_t)MAX(76.0, ((double)p_viewport.y - (double)reference_panel->get_size().y) * 0.5)));
	} else {
		clamp_reference_to_viewport(p_viewport);
	}
	update_reference_resize_handle();
}

double CharacterEditor::visible_right_edge(double p_width) const {
	if (reference_panel != nullptr && reference_panel->is_visible()) {
		return (double)reference_panel->get_position().x * ui_scale;
	}
	return p_width;
}

bool CharacterEditor::is_pointer_over_reference(const Vector2 &p_position) const {
	return (reference_panel != nullptr && reference_panel->is_visible() && Rect2(reference_panel->get_position(), reference_panel->get_size()).has_point(p_position)) ||
			(reference_resize_handle != nullptr && reference_resize_handle->is_visible() && Rect2(reference_resize_handle->get_position(), reference_resize_handle->get_size()).has_point(p_position));
}

void CharacterEditor::on_reference_toggled(bool p_enabled) {
	reference_panel->set_visible(reference_stage_active && p_enabled);
	reference_resize_handle->set_visible(reference_panel->is_visible());
	update_reference_resize_handle();
	if (body.is_valid() && !comparison->get_enabled()) {
		frame_full_body();
	}
}

void CharacterEditor::on_reference_page_changed(int p_direction) {
	reference_page = Math::wrapi(reference_page + p_direction, 0, 2);
	reference_image->set_texture(reference_page == 0 ? t_pose_reference : a_pose_reference);
	reference_page_label->set_text(reference_page == 0 ? "T-POSE  1 / 2" : "A-POSE  2 / 2");
}

void CharacterEditor::on_reference_title_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid() && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		dragging_reference = button->is_pressed();
		if (button->is_pressed()) {
			reference_user_layout = true;
		} else if (body.is_valid()) {
			frame_full_body();
		}
	} else if (motion.is_valid() && dragging_reference) {
		reference_panel->set_position(reference_panel->get_position() + motion->get_relative() / (real_t)ui_scale);
		clamp_reference_position(logical_viewport_size());
		update_reference_resize_handle();
	}
}

void CharacterEditor::on_reference_resize_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid() && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		resizing_reference = button->is_pressed();
		if (button->is_pressed()) {
			reference_user_layout = true;
		} else if (body.is_valid()) {
			frame_full_body();
		}
	} else if (motion.is_valid() && resizing_reference) {
		reference_panel->set_size(reference_panel->get_size() + motion->get_relative() / (real_t)ui_scale);
		clamp_reference_to_viewport(logical_viewport_size());
		update_reference_resize_handle();
	}
}

void CharacterEditor::clamp_reference_to_viewport(const Vector2 &p_viewport) {
	const Vector2 available = p_viewport - reference_panel->get_position() - Vector2(8, 8);
	const Vector2 size = reference_panel->get_size();
	reference_panel->set_size(Vector2((real_t)CLAMP((double)size.x, MIN(220.0, (double)available.x), (double)available.x), (real_t)CLAMP((double)size.y, MIN(360.0, (double)available.y), (double)available.y)));
	clamp_reference_position(p_viewport);
}

void CharacterEditor::clamp_reference_position(const Vector2 &p_viewport) {
	const Vector2 maximum((real_t)MAX(8.0, (double)p_viewport.x - (double)reference_panel->get_size().x - 8.0), (real_t)MAX(68.0, (double)p_viewport.y - (double)reference_panel->get_size().y - 8.0));
	reference_panel->set_position(reference_panel->get_position().clamp(Vector2(8, 68), maximum));
}

void CharacterEditor::update_reference_resize_handle() {
	if (reference_resize_handle == nullptr) {
		return;
	}
	reference_resize_handle->set_position(reference_panel->get_position() + reference_panel->get_size() - reference_resize_handle->get_size() - Vector2(4, 4));
}

void CharacterEditor::restore_generated_characters() {
	const Dictionary found = CharacterCatalog::list_all();
	const Array kinds = found.keys();
	for (int64_t i = 0; i < kinds.size(); i++) {
		custom_characters[kinds[i]] = found[kinds[i]];
	}
}

void CharacterEditor::rig_on_character_loaded() {
	custom_rig_on_character_loaded();
	character_menu->set_disabled(Dictionary(custom_characters.get(resolved_custom_kind(), Dictionary())).is_empty());
	populate_rig();
	set_rig_ready(is_rig_ready());
}

bool CharacterEditor::is_rig_ready() const {
	return body.is_valid() && body->get_humanoid_ready();
}

void CharacterEditor::populate_rig() {
	free_rows(rig_mapping_list);
	selectors.clear();
	if (body.is_null()) {
		return;
	}
	const int bone_count = skeleton()->get_bone_count();
	const Dictionary info = custom_characters.get(resolved_custom_kind(), Dictionary());
	const bool custom = !info.is_empty();
	const bool has_skin = custom ? body->get_has_skin() : true;
	const int mapped = HumanoidRigMap::mapped_required_count(body->get_humanoid_map());
	if (!custom) {
		rig_summary->set_text(vformat(String::utf8("Ready · %d bones · skinned mesh · built-in humanoid mapping"), bone_count));
		rig_mapping_scroll->hide();
		rig_auto_map_button->hide();
		rig_apply_button->hide();
		rig_external_actions->hide();
		joint_editor->hide();
		return;
	}
	if (bone_count == 0) {
		rig_summary->set_text(String::utf8("Not rigged · generate a native humanoid rig from this neutral-pose mesh."));
	} else if (!has_skin) {
		rig_summary->set_text(String::utf8("Not skinned · generate a replacement rig, or finish the existing weights externally."));
	} else {
		rig_summary->set_text(vformat(String::utf8("%s · %d bones · %d/%d required roles mapped"), body->get_humanoid_ready() ? "Ready" : "Mapping required", bone_count, mapped,
				HumanoidRigMap::required_count()));
	}
	rig_mapping_scroll->set_visible(bone_count > 0);
	rig_auto_map_button->set_visible(bone_count > 0);
	rig_apply_button->set_visible(bone_count > 0 && has_skin);
	rig_external_actions->set_visible(bone_count == 0 || !has_skin);
	rig_generate_button->set_visible(bone_count == 0 || !has_skin);
	joint_editor->set_visible((bool)info.get("generated_rig", false) && has_skin);
	if (bone_count > 0) {
		build_mapping_rows();
	}
	if (joint_editor->is_visible()) {
		on_bone_selected_for_rig(selected_bone);
	}
}

void CharacterEditor::build_mapping_rows() {
	PackedStringArray names;
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		names.push_back(skeleton()->get_bone_name(bone));
	}
	const Array roles = HumanoidRigMap::all_roles();
	for (int64_t r = 0; r < roles.size(); r++) {
		const Dictionary role = roles[r];
		HBoxContainer *row = memnew(HBoxContainer);
		row->add_theme_constant_override("separation", 8);
		rig_mapping_list->add_child(row);
		Label *label = memnew(Label);
		label->set_custom_minimum_size(Vector2(150, 0));
		label->set_text(role["label"]);
		row->add_child(label);
		OptionButton *picker = memnew(OptionButton);
		picker->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		picker->add_item("Not mapped");
		picker->set_item_metadata(0, "");
		for (int64_t i = 0; i < names.size(); i++) {
			picker->add_item(names[i]);
			picker->set_item_metadata(picker->get_item_count() - 1, names[i]);
		}
		const String mapped = body->get_humanoid_map().get(role["role"], "");
		for (int i = 0; i < picker->get_item_count(); i++) {
			if (String(picker->get_item_metadata(i)) == mapped) {
				picker->select(i);
				break;
			}
		}
		row->add_child(picker);
		selectors[role["role"]] = picker;
	}
}

void CharacterEditor::on_auto_map_pressed() {
	const Dictionary suggestions = HumanoidRigMap::auto_map(skeleton());
	const Array roles = selectors.keys();
	for (int64_t r = 0; r < roles.size(); r++) {
		OptionButton *picker = Object::cast_to<OptionButton>((Object *)selectors[roles[r]]);
		const String suggested = suggestions.get(roles[r], "");
		for (int i = 0; i < picker->get_item_count(); i++) {
			if (String(picker->get_item_metadata(i)) == suggested) {
				picker->select(i);
				break;
			}
		}
	}
	rig_summary->set_text(vformat(String::utf8("Auto-map suggestion · %d/%d required roles found"), HumanoidRigMap::mapped_required_count(mapping_from_selectors()), HumanoidRigMap::required_count()));
}

void CharacterEditor::on_apply_pressed() {
	const Dictionary mapping = mapping_from_selectors();
	if (HumanoidRigMap::mapped_required_count(mapping) != HumanoidRigMap::required_count()) {
		rig_summary->set_text(String::utf8("Mapping incomplete · assign every required humanoid role"));
		return;
	}
	const String kind = resolved_custom_kind();
	Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty()) {
		return;
	}
	info["humanoid_map"] = mapping;
	custom_characters[kind] = info;
	save_profile(info["model_path"], mapping);
	const String current = character_kind;
	load_character(current);
	set_stage(STAGE_RIG, false);
}

void CharacterEditor::on_generate_rig_pressed() {
	const String kind = resolved_custom_kind();
	const Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty()) {
		rig_summary->set_text("Native generation is available for imported characters");
		return;
	}
	const String source = info.get("source_model_path", info.get("model_path", ""));
	if (source.is_empty()) {
		rig_summary->set_text("The imported character has no source model path");
		return;
	}
	const String output = CharacterCatalog::generated_output_path(CharacterCatalog::ensure_id(info), source);
	rig_generate_button->set_disabled(true);
	rig_summary->set_text("Generating skeleton and anatomical skin weights...");
	after_frames(1, callable_mp(this, &CharacterEditor::generate_rig).bind(kind, info, source, output));
}

void CharacterEditor::generate_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output) {
	const Dictionary result = CharacterEditorAutorigger::generate(p_source, p_output);
	rig_generate_button->set_disabled(false);
	if (!(bool)result.get("ok", false)) {
		rig_summary->set_text(vformat(String::utf8("Could not generate rig · %s"), result.get("error", "unknown error")));
		return;
	}
	Dictionary info = p_info;
	info["source_model_path"] = p_source;
	info["kind_id"] = p_kind;
	info["model_path"] = result["path"];
	info["bone_prefix"] = Variant();
	info["has_skin"] = true;
	info["humanoid_map"] = result["humanoid_map"];
	info["generated_rig"] = true;
	info["joint_positions"] = result["joint_positions"];
	info["default_joint_positions"] = Dictionary(result["joint_positions"]).duplicate(true);
	info["rig_landmarks"] = result.get("landmarks", Dictionary());
	custom_characters[p_kind] = info;
	save_profile(result["path"], result["humanoid_map"]);
	save_generated_character(info);
	const Dictionary landmarks = result.get("landmarks", Dictionary());
	status_label->set_text(vformat(String::utf8("Generated %d-bone native rig · pelvis %.0f%% (%s) · inspect before animation"), (int64_t)result["bone_count"],
			(double)landmarks.get("pelvis_height", CharacterEditorAutorigger::default_pelvis_height()) * 100.0, (bool)landmarks.get("detection_valid", false) ? "geometry analysis" : "fallback"));
	load_character(character_kind);
	show_bones_toggle->set_pressed_no_signal(true);
	on_show_bones_toggled(true);
	set_stage(STAGE_RIG, false);
}

void CharacterEditor::on_bone_selected_for_rig(const StringName &p_bone) {
	if (joint_editor == nullptr || !joint_editor->is_visible() || body.is_null()) {
		return;
	}
	const int bone = skeleton()->find_bone(p_bone);
	if (bone < 0) {
		return;
	}
	const Vector3 position = skeleton()->get_bone_global_rest(bone).origin;
	syncing_joint_controls = true;
	joint_name_label->set_text(vformat("%s rest position", p_bone));
	for (int axis = 0; axis < 3; axis++) {
		joint_sliders[axis]->set_value_no_signal(position[axis]);
		joint_value_labels[axis]->set_text(vformat("%+.3f", (double)position[axis]));
	}
	syncing_joint_controls = false;
}

// One joint moves; every descendant keeps its place in the model, as regenerating from the saved overrides will have it.
void CharacterEditor::on_joint_axis_changed(double p_value, int p_axis) {
	if (syncing_joint_controls || body.is_null()) {
		return;
	}
	Skeleton3D *bones = skeleton();
	const int bone = bones->find_bone(selected_bone);
	if (bone < 0) {
		return;
	}
	std::vector<Vector3> kept;
	for (int i = 0; i < bones->get_bone_count(); i++) {
		kept.push_back(bones->get_bone_global_rest(i).origin);
	}
	Vector3 position = bones->get_bone_global_rest(bone).origin;
	position[p_axis] = (real_t)p_value;
	const int parent = bones->get_bone_parent(bone);
	Transform3D rest = bones->get_bone_rest(bone);
	rest.origin = parent >= 0 ? bones->get_bone_global_rest(parent).affine_inverse().xform(position) : position;
	bones->set_bone_rest(bone, rest);
	for (int i = 0; i < bones->get_bone_count(); i++) {
		if (i == bone) {
			continue;
		}
		const int above = bones->get_bone_parent(i);
		if (above < 0) {
			continue;
		}
		Transform3D other = bones->get_bone_rest(i);
		other.origin = bones->get_bone_global_rest(above).affine_inverse().xform(kept[i]);
		bones->set_bone_rest(i, other);
	}
	bones->reset_bone_poses();
	update_skin_binds();
	const String kind = resolved_custom_kind();
	ERR_FAIL_COND(!custom_characters.has(kind));
	Dictionary info = custom_characters[kind];
	Dictionary positions = info.get("joint_positions", Dictionary());
	positions[String(selected_bone)] = origin_values(position);
	info["joint_positions"] = positions;
	custom_characters[kind] = info;
	joint_value_labels[p_axis]->set_text(vformat("%+.3f", p_value));
	refresh_skeleton();
	update_bone_gizmo();
}

void CharacterEditor::update_skin_binds() {
	Array updated;
	const TypedArray<MeshInstance3D> meshes = body->get_meshes();
	for (int64_t m = 0; m < meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)meshes[m]);
		const Ref<Skin> skin = part->get_skin();
		if (skin.is_null() || updated.has(skin)) {
			continue;
		}
		updated.append(skin);
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			const int bone = skeleton()->find_bone(skin->get_bind_name(bind));
			if (bone >= 0) {
				skin->set_bind_pose(bind, skeleton()->get_bone_global_rest(bone).affine_inverse());
			}
		}
	}
}

void CharacterEditor::on_reset_joint_pressed() {
	const Dictionary info = custom_characters.get(resolved_custom_kind(), Dictionary());
	const Dictionary defaults = info.get("default_joint_positions", Dictionary());
	const String bone = selected_bone;
	if (!defaults.has(bone)) {
		return;
	}
	const Array saved = defaults[bone];
	syncing_joint_controls = true;
	for (int axis = 0; axis < 3; axis++) {
		joint_sliders[axis]->set_value(saved[axis]);
	}
	syncing_joint_controls = false;
	for (int axis = 0; axis < 3; axis++) {
		on_joint_axis_changed(saved[axis], axis);
	}
}

void CharacterEditor::on_save_rig_pressed() {
	const String kind = resolved_custom_kind();
	const Dictionary info = custom_characters.get(kind, Dictionary());
	const String source = info.get("source_model_path", "");
	if (source.is_empty()) {
		return;
	}
	const String output = CharacterCatalog::generated_output_path(CharacterCatalog::ensure_id(info), source);
	save_rig_button->set_disabled(true);
	rig_summary->set_text("Saving adjusted rig...");
	after_frames(1, callable_mp(this, &CharacterEditor::save_rig).bind(kind, info, source, output));
}

void CharacterEditor::save_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output) {
	Dictionary info = p_info;
	const Dictionary result = CharacterEditorAutorigger::generate(p_source, p_output, info.get("joint_positions", Dictionary()));
	save_rig_button->set_disabled(false);
	if (!(bool)result.get("ok", false)) {
		rig_summary->set_text(vformat(String::utf8("Could not save rig · %s"), result.get("error", "unknown error")));
		return;
	}
	ResourceLoader::get_singleton()->load(p_output, "", ResourceLoader::CACHE_MODE_REPLACE);
	info["model_path"] = p_output;
	info["humanoid_map"] = result["humanoid_map"];
	info["joint_positions"] = result["joint_positions"];
	info["rig_landmarks"] = result.get("landmarks", Dictionary());
	custom_characters[p_kind] = info;
	save_profile(p_output, result["humanoid_map"]);
	save_generated_character(info);
	load_character(character_kind);
	set_stage(STAGE_RIG, false);
	status_label->set_text("Saved adjusted native rig");
}

void CharacterEditor::save_generated_character(const Dictionary &p_info) {
	const String output = p_info.get("model_path", "");
	if (output.is_empty()) {
		return;
	}
	persist_character(p_info, output.get_basename() + String(".character.json"));
}

void CharacterEditor::persist_character(const Dictionary &p_info, const String &p_manifest) {
	if (!CharacterCatalog::persist_character(p_info, p_manifest)) {
		rig_summary->set_text("Rig saved, but its character manifest could not be written");
	}
}

void CharacterEditor::update_character_menu() {
	const Dictionary info = custom_characters.get(resolved_custom_kind(), Dictionary());
	PopupMenu *popup = character_menu->get_popup();
	popup->set_item_disabled(popup->get_item_index(MENU_RENAME), info.is_empty());
	popup->set_item_disabled(popup->get_item_index(MENU_RESET_RIG), !(bool)info.get("generated_rig", false));
	popup->set_item_disabled(popup->get_item_index(MENU_REMOVE), is_builtin_kind(character_kind));
	popup->set_item_disabled(popup->get_item_index(MENU_DELETE), is_builtin_kind(character_kind));
}

void CharacterEditor::on_character_menu_pressed(int p_action) {
	const Dictionary info = custom_characters.get(resolved_custom_kind(), Dictionary());
	if (info.is_empty()) {
		return;
	}
	if (p_action == MENU_RENAME) {
		rename_field->set_text(info.get("display_name", ""));
		rename_dialog->popup_centered();
		rename_field->grab_focus();
		rename_field->select_all();
		return;
	}
	pending_catalog_action = p_action;
	if (p_action == MENU_RESET_RIG) {
		open_action_modal("Reset Generated Rig", "Delete the generated rig and return to the original unrigged source? The source model will be preserved.", "Reset Rig");
	} else if (p_action == MENU_REMOVE) {
		open_action_modal("Unlink from Editor", "Unlink this character from the editor catalog? Its source and generated asset files stay on disk untouched, and it can be re-imported later.", "Unlink");
	} else if (p_action == MENU_DELETE) {
		open_action_modal("Delete Permanently", vformat("Permanently delete \"%s\" and its asset files from disk? This cannot be undone.", info.get("display_name", "this character")),
				"Delete Permanently");
	}
}

void CharacterEditor::open_action_modal(const String &p_title, const String &p_message, const String &p_confirm) {
	action_title->set_text(p_title);
	action_message->set_text(p_message);
	action_confirm_button->set_text(p_confirm);
	action_modal->set_visible(true);
}

void CharacterEditor::cancel_action_modal() {
	pending_catalog_action = 0;
	action_modal->set_visible(false);
}

void CharacterEditor::on_action_modal_confirmed() {
	action_modal->set_visible(false);
	if (pending_catalog_action == MENU_RESET_RIG) {
		reset_generated_rig();
	} else if (pending_catalog_action == MENU_REMOVE) {
		remove_character_registration(false);
	} else if (pending_catalog_action == MENU_DELETE) {
		remove_character_registration(true);
	}
	pending_catalog_action = 0;
}

void CharacterEditor::on_rename_confirmed() {
	const String name = rename_field->get_text().strip_edges();
	if (name.is_empty()) {
		return;
	}
	const String kind = resolved_custom_kind();
	Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty()) {
		return;
	}
	info["display_name"] = name;
	custom_characters[kind] = info;
	persist_character(info, info.get("manifest_path", CharacterCatalog::manifest_path_for_info(info)));
	character_picker->set_item_text(character_picker->get_selected(), name);
	body->set_display_name(name);
	status_label->set_text(vformat("Renamed character to %s", name));
}

void CharacterEditor::reset_generated_rig() {
	const String kind = character_kind;
	Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty() || !(bool)info.get("generated_rig", false)) {
		return;
	}
	CharacterCatalog::delete_character_assets(info.get("model_path", ""), info.get("id", ""));
	CharacterCatalog::remove_file(info.get("manifest_path", ""));
	const String source = info.get("source_model_path", "");
	info["model_path"] = source;
	info["has_skin"] = false;
	info["bone_prefix"] = Variant();
	info["humanoid_map"] = HumanoidRigMap::load_profile(source);
	info["generated_rig"] = false;
	info.erase("joint_positions");
	info.erase("default_joint_positions");
	info.erase("manifest_path");
	persist_character(info, source.get_basename() + String(".character.json"));
	custom_characters[kind] = info;
	load_character(kind);
	set_stage(STAGE_RIG, false);
	status_label->set_text(String::utf8("Generated rig deleted · source model restored"));
}

// Unlinks the character; with p_delete_files also deletes everything it owns: the imported source and, if generated, the rig (a different folder and basename).
void CharacterEditor::remove_character_registration(bool p_delete_files) {
	const String kind = character_kind;
	const Dictionary info = custom_characters.get(kind, Dictionary());
	if (info.is_empty() || is_builtin_kind(kind)) {
		return;
	}
	const String name = info.get("display_name", kind);
	if (p_delete_files) {
		const String id = info.get("id", "");
		CharacterCatalog::delete_character_assets(info.get("source_model_path", ""), id);
		if ((bool)info.get("generated_rig", false)) {
			CharacterCatalog::delete_character_assets(info.get("model_path", ""), id);
		}
	}
	CharacterCatalog::remove_file(info.get("manifest_path", ""));
	const int selected = character_picker->get_selected();
	custom_characters.erase(kind);
	character_picker->remove_item(selected);
	unload_character();
	status_label->set_text(p_delete_files ? vformat("Deleted %s and its asset files", name) : String::utf8("Character unlinked from editor · asset files preserved"));
}

Dictionary CharacterEditor::mapping_from_selectors() const {
	Dictionary mapping = body->get_humanoid_map().duplicate(true);
	const Array roles = selectors.keys();
	for (int64_t r = 0; r < roles.size(); r++) {
		OptionButton *picker = Object::cast_to<OptionButton>((Object *)selectors[roles[r]]);
		mapping[roles[r]] = picker->get_item_metadata(picker->get_selected());
	}
	return mapping;
}

void CharacterEditor::save_profile(const String &p_model_path, const Dictionary &p_mapping) {
	const Ref<FileAccess> file = FileAccess::open(HumanoidRigMap::profile_path(p_model_path), FileAccess::WRITE);
	if (file.is_null()) {
		rig_summary->set_text("Could not save rig profile");
		return;
	}
	Dictionary profile;
	profile["version"] = 1;
	profile["humanoid_bones"] = p_mapping;
	file->store_string(JSON::stringify(profile, "  "));
}

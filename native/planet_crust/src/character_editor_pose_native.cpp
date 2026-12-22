// CharacterEditor: the bone control list, the attachments and the pose files.
#include "character_editor_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

const double DEFAULT_OBJECT_SCALE = 0.12;
const Color AXIS_COLORS[3] = { Color(0.95, 0.25, 0.22), Color(0.3, 0.9, 0.38), Color(0.25, 0.55, 1.0) };
const char *AXES[3] = { "X", "Y", "Z" };

struct Section {
	const char *key;
	const char *label;
	const char *parent;
	int depth;
};

const Section SECTIONS[] = {
	{ "body", "Body", "", 0 },
	{ "right_arm", "Right arm", "body", 1 },
	{ "right_hand", "Hand", "right_arm", 2 },
	{ "right_thumb", "Thumb", "right_hand", 3 },
	{ "right_index", "Index finger", "right_hand", 3 },
	{ "right_middle", "Middle finger", "right_hand", 3 },
	{ "right_ring", "Ring finger", "right_hand", 3 },
	{ "right_pinky", "Little finger", "right_hand", 3 },
	{ "left_arm", "Left arm", "body", 1 },
	{ "left_hand", "Hand", "left_arm", 2 },
	{ "left_thumb", "Thumb", "left_hand", 3 },
	{ "left_index", "Index finger", "left_hand", 3 },
	{ "left_middle", "Middle finger", "left_hand", 3 },
	{ "left_ring", "Ring finger", "left_hand", 3 },
	{ "left_pinky", "Little finger", "left_hand", 3 },
	{ "right_leg", "Right leg", "body", 1 },
	{ "right_foot", "Foot", "right_leg", 2 },
	{ "left_leg", "Left leg", "body", 1 },
	{ "left_foot", "Foot", "left_leg", 2 },
	{ "other", "Other joints", "body", 1 },
};

// (Object.free(), which refuses a locked object as a script's free() does)
void free_children(Node *p_node) {
	const TypedArray<Node> children = p_node->get_children();
	for (int64_t i = 0; i < children.size(); i++) {
		Object *child = children[i];
		child->call("free");
	}
}

Array vector_values(const Vector3 &p_value) {
	return Array::make(p_value.x, p_value.y, p_value.z);
}

Vector3 vector_from(const Array &p_values) {
	return Vector3((real_t)(double)p_values[0], (real_t)(double)p_values[1], (real_t)(double)p_values[2]);
}

} // namespace

// ---- bone controls ----------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::populate_bone_controls() {
	bone_rows.clear();
	section_headers.clear();
	section_contents.clear();
	section_expanded.clear();
	section_parents.clear();
	free_children(bone_controls);
	HashMap<StringName, PackedStringArray> section_bones;
	for (const Section &section : SECTIONS) {
		section_bones[section.key] = PackedStringArray();
		section_parents[section.key] = section.parent;
		section_expanded[section.key] = true;
	}
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		const String name = skeleton()->get_bone_name(bone);
		section_bones[bone_section_of(name)].push_back(name);
	}
	for (const Section &section : SECTIONS) {
		const StringName key = section.key;
		const PackedStringArray bones = section_bones[key];
		if (bones.is_empty()) {
			continue;
		}
		Button *header = memnew(Button);
		header->set_custom_minimum_size(Vector2(0, 34));
		header->set_toggle_mode(true);
		header->set_pressed(true);
		header->set_flat(true);
		header->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		header->add_theme_font_size_override("font_size", 13);
		header->connect("toggled", callable_mp(this, &CharacterEditor::on_bone_section_toggled).bind(key));
		bone_controls->add_child(header);
		section_headers[key] = header;
		VBoxContainer *content = memnew(VBoxContainer);
		content->add_theme_constant_override("separation", 3);
		bone_controls->add_child(content);
		section_contents[key] = content;
		for (int64_t i = 0; i < bones.size(); i++) {
			add_bone_control_row(content, bones[i]);
		}
	}
	refresh_bone_section_visibility();
	update_selected_bone_ui();
	update_pose_helpers();
}

void CharacterEditor::add_bone_control_row(VBoxContainer *p_container, const StringName &p_bone) {
	BoneRow entry;
	PanelContainer *row_panel = memnew(PanelContainer);
	row_panel->set_custom_minimum_size(Vector2(0, 52));
	row_panel->set_default_cursor_shape(Control::CURSOR_POINTING_HAND);
	row_panel->connect("gui_input", callable_mp(this, &CharacterEditor::on_bone_row_gui_input).bind(p_bone));
	p_container->add_child(row_panel);
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_mouse_filter(Control::MOUSE_FILTER_PASS);
	row->add_theme_constant_override("separation", 8);
	row_panel->add_child(row);
	Label *joint_label = memnew(Label);
	joint_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	joint_label->set_custom_minimum_size(Vector2(140, 0));
	joint_label->set_text(display_bone_name(p_bone));
	joint_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	row->add_child(joint_label);
	ERR_FAIL_NULL(modifier.get());
	const Vector3 rotation = modifier->get_bone_rotation(p_bone);
	for (int axis = 0; axis < 3; axis++) {
		VBoxContainer *box = memnew(VBoxContainer);
		box->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		box->add_theme_constant_override("separation", 0);
		row->add_child(box);
		Label *value_label = memnew(Label);
		value_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		value_label->set_text(vformat("%s  %+.0f", AXES[axis], (double)rotation[axis]));
		value_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		value_label->add_theme_font_size_override("font_size", 11);
		value_label->add_theme_color_override("font_color", AXIS_COLORS[axis]);
		box->add_child(value_label);
		HSlider *slider = memnew(HSlider);
		slider->set_min(-180.0);
		slider->set_max(180.0);
		slider->set_step(1.0);
		slider->set_value(rotation[axis]);
		slider->set_modulate(AXIS_COLORS[axis]);
		slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		slider->connect("value_changed", callable_mp(this, &CharacterEditor::on_bone_slider_changed).bind(p_bone, axis, value_label));
		box->add_child(slider);
		entry.sliders[axis] = slider;
		entry.labels[axis] = value_label;
	}
	entry.row = row_panel;
	entry.joint_label = joint_label;
	bone_rows[p_bone] = entry;
}

void CharacterEditor::on_bone_section_toggled(bool p_expanded, const StringName &p_section) {
	section_expanded[p_section] = p_expanded;
	refresh_bone_section_visibility();
}

void CharacterEditor::refresh_bone_section_visibility() {
	for (const Section &section : SECTIONS) {
		const StringName key = section.key;
		if (!section_headers.has(key)) {
			continue;
		}
		bool ancestors = true;
		StringName parent = section_parents[key];
		while (parent != StringName()) {
			if (section_expanded.has(parent) && !section_expanded[parent]) {
				ancestors = false;
				break;
			}
			parent = section_parents.has(parent) ? section_parents[parent] : StringName();
		}
		const bool expanded = section_expanded[key];
		Button *header = section_headers[key];
		header->set_visible(ancestors);
		header->set_text(vformat("%s%s  %s", String("  ").repeat(section.depth), expanded ? "-" : "+", section.label));
		section_contents[key]->set_visible(ancestors && expanded);
	}
}

StringName CharacterEditor::bone_section_of(const StringName &p_bone) {
	const String name = p_bone;
	for (const char *body_bone : { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head" }) {
		if (name == body_bone) {
			return "body";
		}
	}
	for (const char *side_name : { "Right", "Left" }) {
		const String side = side_name;
		const String key = side.to_lower();
		if (name == side + String("Shoulder") || name == side + String("Arm") || name == side + String("ForeArm")) {
			return key + String("_arm");
		}
		if (name == side + String("Hand")) {
			return key + String("_hand");
		}
		if (name.begins_with(side + String("Hand"))) {
			for (const char *finger : { "Thumb", "Index", "Middle", "Ring", "Pinky" }) {
				if (name.contains(finger)) {
					return key + String("_") + String(finger).to_lower();
				}
			}
			return key + String("_hand");
		}
		if (name == side + String("UpLeg") || name == side + String("Leg")) {
			return key + String("_leg");
		}
		if (name.begins_with(side + String("Foot")) || name.begins_with(side + String("Toe"))) {
			return key + String("_foot");
		}
	}
	return "other";
}

String CharacterEditor::display_bone_name(const String &p_bone) {
	if (p_bone == "RightShoulder" || p_bone == "LeftShoulder") {
		return "Shoulder";
	}
	if (p_bone == "RightArm" || p_bone == "LeftArm") {
		return "Upper arm";
	}
	if (p_bone == "RightForeArm" || p_bone == "LeftForeArm") {
		return "Forearm";
	}
	if (p_bone == "RightHand" || p_bone == "LeftHand") {
		return "Wrist";
	}
	String label = p_bone.trim_prefix("RightHand").trim_prefix("LeftHand").replace("Pinky", "Little");
	for (int joint = 1; joint < 5; joint++) {
		label = label.replace(String::num_int64(joint), String(" joint ") + String::num_int64(joint));
	}
	return label;
}

void CharacterEditor::expand_finger_sections(const String &p_side) {
	for (const char *finger : { "thumb", "index", "middle", "ring", "pinky" }) {
		const StringName key = p_side.to_lower() + String("_") + String(finger);
		section_expanded[key] = true;
		if (section_headers.has(key)) {
			section_headers[key]->set_pressed_no_signal(true);
		}
	}
	refresh_bone_section_visibility();
}

void CharacterEditor::update_pose_helpers() {
	free_children(pose_helper_controls);
	hand_openness_slider = nullptr;
	if (current_stage != STAGE_POSE || body.is_null()) {
		pose_helpers->hide();
		return;
	}
	const String bone = selected_bone;
	const String side = bone.begins_with("Right") ? "Right" : (bone.begins_with("Left") ? "Left" : "");
	auto is = [&bone](const String &p_name) { return bone == p_name; };
	if (bone.contains("Hand")) {
		setup_hand_pose_helper(side);
	} else if (is(side + String("Shoulder")) || is(side + String("Arm")) || is(side + String("ForeArm"))) {
		setup_animation_pose_helpers(vformat("%s ARM", side.to_upper()), Array::make("Relaxed", "unarmed_idle", "Aim Front", "Pistol_Aim_Neutral", "Carry", "Walk_Carry", "Hand to Face", "Idle_TalkingPhone"));
	} else if (is("Head") || is("Neck")) {
		setup_animation_pose_helpers("HEAD / NECK", Array::make("Neutral", "unarmed_idle", "Look Up", "Pistol_Aim_Up", "Look Down", "Pistol_Aim_Down", "Phone", "Idle_TalkingPhone"));
	} else if (bone.contains("Leg") || bone.contains("Foot") || bone.contains("Toe") || is("Hips")) {
		setup_animation_pose_helpers("LEGS / STANCE", Array::make("Idle", "unarmed_idle", "Crouch", "unarmed_crouch_idle", "Jump", "unarmed_jump", "Run", "unarmed_sprint"));
	} else if (is("Spine") || is("Spine1") || is("Spine2")) {
		setup_animation_pose_helpers("BODY POSE", Array::make("Idle", "unarmed_idle", "Crouch", "unarmed_crouch_idle", "Jump", "unarmed_jump", "Run", "unarmed_sprint"));
	} else {
		pose_helpers->set_visible(false);
	}
}

// p_presets: label, clip, label, clip...
void CharacterEditor::setup_animation_pose_helpers(const String &p_title, const Array &p_presets) {
	pose_helpers->set_visible(true);
	pose_helper_title->set_text(p_title);
	for (int64_t i = 0; i + 1 < p_presets.size(); i += 2) {
		Button *button = memnew(Button);
		button->set_custom_minimum_size(Vector2(92, 32));
		button->set_text(p_presets[i]);
		button->connect("pressed", callable_mp(this, &CharacterEditor::apply_reference_pose).bind(StringName(p_presets[i + 1])));
		pose_helper_controls->add_child(button);
	}
}

void CharacterEditor::apply_reference_pose(const StringName &p_animation) {
	select_animation_in_ui(p_animation);
	set_animation(p_animation);
}

void CharacterEditor::setup_hand_pose_helper(const String &p_side) {
	if (p_side.is_empty()) {
		pose_helpers->set_visible(false);
		return;
	}
	pose_helpers->set_visible(true);
	pose_helper_title->set_text(vformat("%s HAND", p_side.to_upper()));
	hand_helper_side = p_side;
	hand_helper_baseline.clear();
	ERR_FAIL_NULL(modifier.get());
	for (const char *finger : { "Thumb", "Index", "Middle", "Ring", "Pinky" }) {
		for (int joint = 1; joint < 4; joint++) {
			const StringName bone = vformat("%sHand%s%d", p_side, finger, joint);
			if (skeleton()->find_bone(bone) >= 0) {
				hand_helper_baseline[bone] = modifier->get_bone_rotation(bone);
			}
		}
	}
	Label *open_label = memnew(Label);
	open_label->set_text("Open");
	pose_helper_controls->add_child(open_label);
	HSlider *slider = memnew(HSlider);
	hand_openness_slider = slider;
	slider->set_custom_minimum_size(Vector2(300, 32));
	slider->set_min(-1.0);
	slider->set_max(1.0);
	slider->set_step(0.01);
	slider->set_value(0.0);
	slider->connect("value_changed", callable_mp(this, &CharacterEditor::on_hand_openness_changed));
	pose_helper_controls->add_child(slider);
	Label *close_label = memnew(Label);
	close_label->set_text("Close");
	pose_helper_controls->add_child(close_label);
	Button *center = memnew(Button);
	center->set_custom_minimum_size(Vector2(76, 32));
	center->set_text("Center");
	center->connect("pressed", callable_mp(this, &CharacterEditor::center_hand_openness));
	pose_helper_controls->add_child(center);
}

void CharacterEditor::center_hand_openness() {
	if (hand_openness_slider.get() != nullptr) {
		hand_openness_slider->set_value(0.0);
	}
}

void CharacterEditor::on_hand_openness_changed(double p_value) {
	ERR_FAIL_NULL(modifier.get());
	const double open_amounts[3] = { 35.0, 25.0, 15.0 };
	const double close_amounts[3] = { 12.0, 18.0, 24.0 };
	for (const char *finger : { "Index", "Middle", "Ring", "Pinky" }) {
		for (int joint = 0; joint < 3; joint++) {
			const StringName bone = vformat("%sHand%s%d", hand_helper_side, finger, joint + 1);
			if (!hand_helper_baseline.has(bone)) {
				continue;
			}
			Vector3 rotation = hand_helper_baseline[bone];
			rotation.z = (real_t)((double)rotation.z + (p_value >= 0.0 ? close_amounts[joint] * p_value : open_amounts[joint] * p_value));
			modifier->set_bone_rotation(bone, rotation);
		}
	}
	const StringName thumb = vformat("%sHandThumb1", hand_helper_side);
	if (hand_helper_baseline.has(thumb)) {
		Vector3 rotation = hand_helper_baseline[thumb];
		rotation.z = (real_t)((double)rotation.z - p_value * 10.0);
		modifier->set_bone_rotation(thumb, rotation);
	}
	sync_bone_controls();
	refresh_skeleton();
	update_bone_gizmo();
}

void CharacterEditor::expand_section_for_bone(const StringName &p_bone) {
	StringName key = bone_section_of(p_bone);
	while (key != StringName()) {
		section_expanded[key] = true;
		if (section_headers.has(key)) {
			section_headers[key]->set_pressed_no_signal(true);
		}
		key = section_parents.has(key) ? section_parents[key] : StringName();
	}
	refresh_bone_section_visibility();
}

void CharacterEditor::update_selected_bone_ui() {
	for (const KeyValue<StringName, BoneRow> &entry : bone_rows) {
		const BoneRow &row = entry.value;
		if (entry.key == selected_bone) {
			Ref<StyleBoxFlat> style;
			style.instantiate();
			style->set_bg_color(Color(0.12, 0.42, 0.68, 0.55));
			style->set_corner_radius_all(3);
			row.row->add_theme_stylebox_override("panel", style);
			row.joint_label->add_theme_color_override("font_color", Color(0.75, 0.9, 1.0));
		} else {
			Ref<StyleBoxEmpty> empty;
			empty.instantiate();
			row.row->add_theme_stylebox_override("panel", empty);
			row.joint_label->remove_theme_color_override("font_color");
		}
	}
}

void CharacterEditor::sync_bone_controls() {
	if (modifier.get() == nullptr) {
		return;
	}
	for (const KeyValue<StringName, BoneRow> &entry : bone_rows) {
		const Vector3 rotation = modifier->get_bone_rotation(entry.key);
		for (int axis = 0; axis < 3; axis++) {
			entry.value.sliders[axis]->set_value_no_signal(rotation[axis]);
			entry.value.labels[axis]->set_text(vformat("%s  %+.0f", AXES[axis], (double)rotation[axis]));
		}
	}
}

void CharacterEditor::on_reset_bone_pressed() {
	ERR_FAIL_NULL(modifier.get());
	modifier->reset_bone(selected_bone);
	sync_bone_controls();
	refresh_skeleton();
	status_label->set_text("Selected bone reset");
}

void CharacterEditor::on_reset_all_pressed() {
	ERR_FAIL_NULL(modifier.get());
	modifier->reset_all();
	if (body->get_supports_held_object()) {
		reset_attachment_transforms();
	}
	sync_bone_controls();
	refresh_skeleton();
	status_label->set_text("All values reset");
}

// ---- attachments ------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::setup_attachments() {
	attachment_slot_picker->connect("item_selected", callable_mp(this, &CharacterEditor::select_attachment_slot));
	add_attachment_button->connect("pressed", callable_mp(this, &CharacterEditor::begin_add_attachment));
	remove_attachment_button->connect("pressed", callable_mp(this, &CharacterEditor::remove_selected_attachment));
	attachment_visible_toggle->connect("toggled", callable_mp(this, &CharacterEditor::on_attachment_visibility_toggled));
	object_dialog->connect("canceled", callable_mp(this, &CharacterEditor::cancel_add_attachment));
	refresh_attachment_ui();
}

void CharacterEditor::clear_attachments() {
	for (const Ref<CharacterEditorAttachmentSlot> &slot : slots) {
		if (slot->get_attachment_node() != nullptr) {
			slot->get_attachment_node()->queue_free();
		}
	}
	slots.clear();
	selected_slot_index = -1;
	clear_selected_aliases();
	refresh_attachment_ui();
}

bool CharacterEditor::add_attachment(const String &p_path, const StringName &p_bone, bool p_select) {
	const String resource_path = localize_resource_path(p_path);
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(resource_path);
	if (scene.is_null()) {
		status_label->set_text("Object must import as a PackedScene");
		return false;
	}
	Node *instance = scene->instantiate();
	Node3D *object = Object::cast_to<Node3D>(instance);
	if (object == nullptr) {
		if (instance != nullptr) {
			memdelete(instance);
		}
		status_label->set_text("Object scene root must be Node3D");
		return false;
	}
	const StringName bone = skeleton()->find_bone(p_bone) < 0 ? StringName("RightHand") : p_bone;
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_name(vformat("ObjectAttachment%d", (int64_t)slots.size() + 1));
	attachment->set_bone_name(bone);
	skeleton()->add_child(attachment);
	object->set_name("AttachedObject");
	attachment->add_child(object);
	Ref<CharacterEditorAttachmentSlot> slot;
	slot.instantiate();
	slot->set_display_name(unique_slot_name(resource_path.get_file().get_basename().capitalize(), -1));
	slot->set_object_path(resource_path);
	slot->set_bone_name(bone);
	slot->set_attachment_node(attachment);
	slot->set_object_node(object);
	slots.push_back(slot);
	if (p_select) {
		select_attachment_slot((int)slots.size() - 1);
	} else {
		refresh_attachment_ui();
	}
	return true;
}

void CharacterEditor::begin_add_attachment() {
	adding_attachment = true;
	object_dialog->set_title("Add attachment");
	object_dialog->popup_centered_ratio(0.82);
}

void CharacterEditor::cancel_add_attachment() {
	adding_attachment = false;
	object_dialog->set_title("Choose held object");
}

bool CharacterEditor::handle_object_selected(const String &p_path) {
	if (!adding_attachment && selected_slot_index >= 0) {
		return false;
	}
	adding_attachment = false;
	object_dialog->set_title("Choose held object");
	add_attachment(p_path, "RightHand", true);
	return true;
}

void CharacterEditor::remove_selected_attachment() {
	if (selected_slot().is_null()) {
		return;
	}
	const Ref<CharacterEditorAttachmentSlot> removed = slots[selected_slot_index];
	if (removed->get_attachment_node() != nullptr) {
		removed->get_attachment_node()->queue_free();
	}
	slots.erase(slots.begin() + selected_slot_index);
	if (slots.empty()) {
		selected_slot_index = -1;
		clear_selected_aliases();
	} else {
		select_attachment_slot(MIN(selected_slot_index, (int)slots.size() - 1));
	}
	refresh_attachment_ui();
	status_label->set_text("Attachment removed");
}

void CharacterEditor::select_attachment_slot(int p_index) {
	if (p_index < 0 || p_index >= (int)slots.size()) {
		return;
	}
	selected_slot_index = p_index;
	const Ref<CharacterEditorAttachmentSlot> slot = slots[p_index];
	held_object = slot->get_object_node();
	object_attachment = slot->get_attachment_node();
	attachment_bone = slot->get_bone_name();
	current_object_path = slot->get_object_path();
	refresh_attachment_ui();
	select_attachment_in_ui(slot->get_bone_name());
	sync_object_controls();
	isolated_attachment_mesh = build_isolated_attachment_mesh();
	if (view_picker->get_selected() != 0) {
		frame_attachment();
	}
}

Ref<CharacterEditorAttachmentSlot> CharacterEditor::selected_slot() const {
	if (selected_slot_index < 0 || selected_slot_index >= (int)slots.size()) {
		return Ref<CharacterEditorAttachmentSlot>();
	}
	return slots[selected_slot_index];
}

void CharacterEditor::sync_selected_object(Node3D *p_object, const String &p_path) {
	const Ref<CharacterEditorAttachmentSlot> slot = selected_slot();
	if (slot.is_null()) {
		return;
	}
	slot->set_object_node(p_object);
	slot->set_object_path(p_path);
	slot->set_display_name(unique_slot_name(p_path.get_file().get_basename().capitalize(), selected_slot_index));
	refresh_attachment_ui();
}

Array CharacterEditor::serialize_attachments() const {
	Array result;
	for (const Ref<CharacterEditorAttachmentSlot> &slot : slots) {
		result.append(slot->serialize());
	}
	return result;
}

bool CharacterEditor::load_attachment_pose_data(const Dictionary &p_data) {
	if (p_data.has("attachments")) {
		clear_attachments();
		const Array serialized = p_data.get("attachments", Array());
		for (int64_t i = 0; i < serialized.size(); i++) {
			if (serialized[i].get_type() == Variant::DICTIONARY && !add_serialized_attachment(serialized[i])) {
				return false;
			}
		}
		if (!slots.empty()) {
			select_attachment_slot(0);
		}
		return true;
	}
	const String legacy_path = p_data.get("object_scene", current_object_path);
	if (legacy_path.is_empty()) {
		clear_attachments();
		return true;
	}
	clear_attachments();
	const StringName legacy_bone = String(p_data.get("attachment_bone", p_data.get("hand", "RightHand")));
	if (!add_attachment(legacy_path, legacy_bone, true)) {
		return false;
	}
	Dictionary legacy;
	legacy["position"] = p_data.get("object_position", p_data.get("flashlight_position", Array()));
	legacy["rotation_degrees"] = p_data.get("object_rotation_degrees", p_data.get("flashlight_rotation_degrees", Array()));
	legacy["scale"] = p_data.get("object_scale", slots[0]->get_object_node()->get_scale().x);
	legacy["visible"] = true;
	apply_slot_transform(slots[0], legacy);
	select_attachment_slot(0);
	return true;
}

void CharacterEditor::reset_attachment_transforms() {
	for (const Ref<CharacterEditorAttachmentSlot> &slot : slots) {
		if (Node3D *object = slot->get_object_node()) {
			object->set_position(Vector3());
			object->set_rotation(Vector3());
			object->set_scale(Vector3(1, 1, 1) * (real_t)DEFAULT_OBJECT_SCALE);
		}
	}
	if (selected_slot_index >= 0) {
		sync_object_controls();
	}
}

bool CharacterEditor::add_serialized_attachment(const Dictionary &p_data) {
	const String path = p_data.get("object_scene", "");
	if (path.is_empty()) {
		return true;
	}
	if (!add_attachment(path, StringName(String(p_data.get("attachment_bone", "RightHand"))), false)) {
		return false;
	}
	const Ref<CharacterEditorAttachmentSlot> slot = slots.back();
	slot->set_display_name(p_data.get("name", slot->get_display_name()));
	slot->set_role(StringName(String(p_data.get("role", "prop"))));
	apply_slot_transform(slot, p_data);
	return true;
}

void CharacterEditor::apply_slot_transform(const Ref<CharacterEditorAttachmentSlot> &p_slot, const Dictionary &p_data) {
	Node3D *object = p_slot->get_object_node();
	ERR_FAIL_NULL(object);
	const Array position = p_data.get("position", Array());
	if (position.size() >= 3) {
		object->set_position(vector_from(position));
	}
	const Array rotation = p_data.get("rotation_degrees", Array());
	if (rotation.size() >= 3) {
		object->set_rotation_degrees(vector_from(rotation));
	}
	const double scale = p_data.get("scale", object->get_scale().x);
	object->set_scale(Vector3(1, 1, 1) * (real_t)scale);
	p_slot->set_visible(p_data.get("visible", true));
	object->set_visible(p_slot->get_visible());
}

void CharacterEditor::on_attachment_visibility_toggled(bool p_visible) {
	const Ref<CharacterEditorAttachmentSlot> slot = selected_slot();
	if (slot.is_null()) {
		return;
	}
	slot->set_visible(p_visible);
	if (slot->get_object_node() != nullptr) {
		slot->get_object_node()->set_visible(p_visible);
	}
}

void CharacterEditor::clear_selected_aliases() {
	held_object = nullptr;
	object_attachment = nullptr;
	attachment_bone = "RightHand";
	current_object_path = "";
}

void CharacterEditor::refresh_attachment_ui() {
	attachment_slot_picker->clear();
	for (const Ref<CharacterEditorAttachmentSlot> &slot : slots) {
		attachment_slot_picker->add_item(slot->get_display_name());
	}
	const Ref<CharacterEditorAttachmentSlot> slot = selected_slot();
	if (slot.is_valid()) {
		attachment_slot_picker->select(selected_slot_index);
		object_path_field->set_text(slot->get_object_path());
		attachment_visible_toggle->set_pressed_no_signal(slot->get_visible());
	} else {
		object_path_field->set_text("(no attachments)");
		attachment_visible_toggle->set_pressed_no_signal(false);
	}
	const bool has_selection = selected_slot_index >= 0;
	attachment_slot_picker->set_disabled(!has_selection);
	remove_attachment_button->set_disabled(!has_selection);
	attachment_visible_toggle->set_disabled(!has_selection);
	attachment_picker->set_disabled(!has_selection);
	scale_slider->set_editable(has_selection);
	for (int axis = 0; axis < 3; axis++) {
		position_sliders[axis]->set_editable(has_selection);
		rotation_sliders[axis]->set_editable(has_selection);
	}
}

String CharacterEditor::unique_slot_name(const String &p_base, int p_ignore) const {
	String candidate = !p_base.is_empty() ? p_base : String("Attachment");
	auto exists = [this, p_ignore](const String &p_name) {
		for (int i = 0; i < (int)slots.size(); i++) {
			if (i != p_ignore && slots[i]->get_display_name() == p_name) {
				return true;
			}
		}
		return false;
	};
	int suffix = 2;
	while (exists(candidate)) {
		candidate = vformat("%s %d", p_base, suffix);
		suffix++;
	}
	return candidate;
}

// ---- pose files -------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::on_copy_pressed() {
	DisplayServer::get_singleton()->clipboard_set(JSON::stringify(get_pose_data(), "  "));
	status_label->set_text("Values copied to clipboard");
}

Dictionary CharacterEditor::get_pose_data() {
	Dictionary data;
	data["format_version"] = 3;
	data["animation"] = String(current_animation);
	data["bone_rotations_degrees"] = modifier.get() != nullptr ? modifier->get_serializable_values() : Dictionary();
	data["attachments"] = serialize_attachments();
	// the primary slot is mirrored into the schema-2 fields, for PlayerBody and older tools
	if (!slots.empty() && slots[0]->get_object_node() != nullptr) {
		const Ref<CharacterEditorAttachmentSlot> primary = slots[0];
		Node3D *object = primary->get_object_node();
		data["object_scene"] = primary->get_object_path();
		data["attachment_bone"] = String(primary->get_bone_name());
		data["object_position"] = vector_values(object->get_position());
		data["object_rotation_degrees"] = vector_values(object->get_rotation_degrees());
		data["object_scale"] = object->get_scale().x;
		data["hand"] = String(primary->get_bone_name());
		data["flashlight_position"] = vector_values(object->get_position());
		data["flashlight_rotation_degrees"] = vector_values(object->get_rotation_degrees());
	}
	const Variant thumbnail = read_existing_thumbnail_rotation();
	if (thumbnail.get_type() == Variant::ARRAY && !Array(thumbnail).is_empty()) {
		data["thumbnail_rotation_degrees"] = thumbnail;
	}
	return data;
}

Variant CharacterEditor::read_existing_thumbnail_rotation() const {
	if (current_pose_path.is_empty()) {
		return Array();
	}
	const Ref<FileAccess> file = FileAccess::open(current_pose_path, FileAccess::READ);
	if (file.is_null()) {
		return Array();
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Array();
	}
	return Dictionary(parsed).get("thumbnail_rotation_degrees", Array());
}

void CharacterEditor::on_save_pose_pressed() {
	if (current_pose_path.is_empty()) {
		on_save_preset_as_pressed();
		return;
	}
	save_pose_to_path(current_pose_path);
}

bool CharacterEditor::save_pose_to_path(const String &p_path) {
	if (p_path.is_empty()) {
		return false;
	}
	const Dictionary data = get_pose_data(); // (before opening: it reads the file for its thumbnail rotation)
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		status_label->set_text(vformat("Could not save pose: %s", UtilityFunctions::error_string(FileAccess::get_open_error())));
		return false;
	}
	file->store_string(JSON::stringify(data, "  ") + String("\n"));
	file->close();
	current_pose_path = p_path;
	preset_path_field->set_text(p_path);
	status_label->set_text(vformat("Pose saved to %s", p_path.get_file()));
	register_saved_pose(p_path);
	callable_mp(this, &CharacterEditor::capture_object_preview).call_deferred(p_path);
	return true;
}

void CharacterEditor::on_load_pose_pressed() {
	if (current_pose_path.is_empty()) {
		status_label->set_text("This pose has not been saved yet");
		return;
	}
	load_pose_from_path(current_pose_path, true);
}

void CharacterEditor::on_new_preset_pressed() {
	ERR_FAIL_NULL(modifier.get());
	modifier->reset_all();
	if (body->get_supports_held_object()) {
		reset_attachment_transforms();
	}
	current_pose_path = "";
	sync_bone_controls();
	preset_path_field->set_text("(unsaved pose)");
	refresh_skeleton();
	status_label->set_text("New pose; choose Save or Save As when ready");
}

void CharacterEditor::on_browse_object_pressed() {
	object_dialog->set_current_path(current_object_path);
	object_dialog->popup_centered_ratio(0.82);
}

void CharacterEditor::on_object_file_selected(const String &p_path) {
	if (handle_object_selected(p_path)) {
		sync_object_controls();
		status_label->set_text(vformat("Added attachment %s", p_path.get_file()));
		return;
	}
	if (load_object(p_path, true)) {
		sync_object_controls();
		status_label->set_text(vformat("Loaded object %s", current_object_path.get_file()));
	}
}

void CharacterEditor::on_open_preset_pressed() {
	open_library();
}

void CharacterEditor::browse_preset_file() {
	const String current = globalize_if_resource(current_pose_path);
	DisplayServer *display = DisplayServer::get_singleton();
	if (display->has_feature(DisplayServer::FEATURE_NATIVE_DIALOG_FILE)) {
		const Error error = display->file_dialog_show("Open pose preset", current.is_empty() ? String() : current.get_base_dir(), current.is_empty() ? String() : current.get_file(), false,
				DisplayServer::FILE_DIALOG_MODE_OPEN_FILE, PackedStringArray({ "*.json ; Pose presets" }), callable_mp(this, &CharacterEditor::on_native_preset_file_selected));
		if (error == OK) {
			return;
		}
		status_label->set_text(vformat("Native file dialog failed (%s) - using built-in picker", UtilityFunctions::error_string(error)));
	}
	open_preset_dialog->set_current_path(current);
	open_preset_dialog->popup_centered_ratio(0.82);
}

void CharacterEditor::on_native_preset_file_selected(bool p_status, const PackedStringArray &p_paths, int p_filter) {
	DisplayServer::get_singleton()->window_move_to_foreground(get_window()->get_window_id());
	if (p_status && !p_paths.is_empty()) {
		on_preset_file_selected(p_paths[0]);
	}
}

void CharacterEditor::on_save_preset_as_pressed() {
	save_preset_dialog->set_current_path(globalize_if_resource(current_pose_path));
	save_preset_dialog->popup_centered_ratio(0.82);
}

void CharacterEditor::on_preset_file_selected(const String &p_path) {
	const String localized = localize_resource_path(p_path);
	if (load_pose_from_path(localized, true)) {
		register_saved_pose(localized);
		close_library();
	}
}

void CharacterEditor::on_save_preset_file_selected(const String &p_path) {
	save_pose_to_path(localize_resource_path(p_path));
}

bool CharacterEditor::load_pose_from_path(const String &p_path, bool p_update_ui) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		if (p_update_ui) {
			status_label->set_text(vformat("Could not load pose: %s", UtilityFunctions::error_string(FileAccess::get_open_error())));
		}
		return false;
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		if (p_update_ui) {
			status_label->set_text("Pose file is not valid JSON");
		}
		return false;
	}
	if (body.is_null()) {
		return false;
	}
	const Dictionary data = parsed;
	if (body->get_supports_held_object() && !load_attachment_pose_data(data)) {
		return false;
	}
	const StringName animation = String(data.get("animation", "unarmed_torch_idle"));
	select_animation_in_ui(animation);
	set_animation(animation);
	ERR_FAIL_NULL_V(modifier.get(), false);
	modifier->reset_all();
	const Dictionary rotations = data.get("bone_rotations_degrees", Dictionary());
	const Array bones = rotations.keys();
	for (int64_t i = 0; i < bones.size(); i++) {
		const String bone = bones[i];
		const Array values = rotations[bone];
		if (values.size() >= 3 && skeleton()->find_bone(bone) >= 0) {
			modifier->set_bone_rotation(bone, vector_from(values));
		}
	}
	current_pose_path = p_path;
	if (p_update_ui) {
		sync_bone_controls();
		if (body->get_supports_held_object() && held_object.get() != nullptr) {
			sync_object_controls();
		}
		refresh_skeleton();
		update_bone_gizmo();
		status_label->set_text(vformat("Pose loaded from %s", p_path.get_file()));
	}
	return true;
}

void CharacterEditor::on_save_image_pressed() {
	const String directory = ProjectSettings::get_singleton()->globalize_path("user://pose_captures");
	DirAccess::make_dir_recursive_absolute(directory);
	const String stamp = Time::get_singleton()->get_datetime_string_from_system().replace(":", "-");
	const String path = directory.path_join(vformat("character_pose_%s.png", stamp));
	capture_pose_image(path, false, callable_mp(this, &CharacterEditor::image_saved).bind(path));
}

void CharacterEditor::image_saved(int p_error, const String &p_path) {
	status_label->set_text(vformat("Image saved: %s", p_path));
}

// The script's coroutine: hide the UI, wait a frame and the end of its drawing, save. p_done is called with the Error first, then whatever it binds.
void CharacterEditor::capture_pose_image(const String &p_path, bool p_include_ui, const Callable &p_done) {
	const bool was_visible = ui_layer->is_visible();
	if (!p_include_ui) {
		ui_layer->set_visible(false);
	}
	after_frames(1, callable_mp(this, &CharacterEditor::capture_after_frame).bind(p_path, was_visible, p_done));
}

void CharacterEditor::capture_after_frame(const String &p_path, bool p_ui_was_visible, const Callable &p_done) {
	RenderingServer::get_singleton()->connect("frame_post_draw", callable_mp(this, &CharacterEditor::capture_after_draw).bind(p_path, p_ui_was_visible, p_done), CONNECT_ONE_SHOT);
}

void CharacterEditor::capture_after_draw(const String &p_path, bool p_ui_was_visible, const Callable &p_done) {
	const Ref<Image> image = get_viewport()->get_texture()->get_image();
	const Error result = image.is_valid() ? image->save_png(ProjectSettings::get_singleton()->globalize_path(p_path)) : ERR_CANT_CREATE;
	ui_layer->set_visible(p_ui_was_visible);
	p_done.call((int)result);
}

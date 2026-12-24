// CharacterEditor: the node, loading characters, input.
#include "character_editor_native.h"

#include "character_catalog_native.h"
#include "player_body_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/engine_debugger.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const Vector3 CHARACTER_SPAWN_POSITION(0, 0.1, 0);
const double MOVE_SPEED = 1.0;
const double LOOK_SENS = 0.003;
const double ORBIT_SENS = 0.006;
const double ZOOM_STEP = 0.88;
const double JOINT_RADIUS = 0.015;
const double ROTATION_RING_RADIUS = 0.085;
const double ROTATION_RING_THICKNESS = 0.0035;
const int CAMERA_MODE_MOVE = 1;

bool is_character_kind(const String &p_kind) {
	return p_kind == "player" || p_kind == "y_bot" || p_kind == "x_bot";
}

} // namespace

void CharacterEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_mcp_debugger_message", "message", "data"), &CharacterEditor::on_mcp_message);
	ClassDB::bind_method(D_METHOD("load_character", "kind"), &CharacterEditor::load_character);
	ClassDB::bind_method(D_METHOD("get_body"), &CharacterEditor::get_body);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "body", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "CharacterAdapter"), "", "get_body");
	ClassDB::bind_method(D_METHOD("get_animation_group_picker"), &CharacterEditor::get_animation_group_picker);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "animation_group_picker", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "OptionButton"), "", "get_animation_group_picker");
	ClassDB::bind_method(D_METHOD("get_animation_picker"), &CharacterEditor::get_animation_picker);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "animation_picker", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "OptionButton"), "", "get_animation_picker");
	ClassDB::bind_method(D_METHOD("get_current_animation_name"), &CharacterEditor::get_current_animation_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "_current_animation", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_current_animation_name");
	ClassDB::bind_method(D_METHOD("on_animation_group_selected", "index"), &CharacterEditor::on_animation_group_selected);
	ClassDB::bind_method(D_METHOD("on_animation_selected", "index"), &CharacterEditor::on_animation_selected);
}

void CharacterEditor::find_scene_nodes() {
#define NODE(MEMBER, TYPE, PATH) MEMBER = Object::cast_to<TYPE>(get_node_or_null(NodePath(PATH)));
#define VBOX "UI/Panel/PanelScroll/Margin/VBox/"
#define LIBRARY "UI/PoseLibraryOverlay/Center/LibraryPanel/Margin/VBox/"
	NODE(target_compare_label, Label3D, "CompareLabel")
	NODE(raw_source_ual1, Node3D, "RawSourceUAL1")
	NODE(raw_source_ual2, Node3D, "RawSourceUAL2")
	NODE(camera, Camera3D, "Camera")
	NODE(ui_layer, CanvasLayer, "UI")
	NODE(panel, Panel, "UI/Panel")
	NODE(viewport_toolbar, PanelContainer, "UI/ViewportToolbar")
	NODE(playback_toolbar, PanelContainer, "UI/PlaybackToolbar")
	NODE(playback_button, Button, "UI/PlaybackToolbar/Margin/Controls/PlayPause")
	NODE(playback_slider, HSlider, "UI/PlaybackToolbar/Margin/Controls/Timeline")
	NODE(playback_time_label, Label, "UI/PlaybackToolbar/Margin/Controls/Time")
	NODE(inspection_floor, MeshInstance3D, "InspectionFloor")
	NODE(panel_vbox, VBoxContainer, "UI/Panel/PanelScroll/Margin/VBox")
	NODE(title_bar, HBoxContainer, VBOX "TitleBar")
	NODE(collapse_panel_button, Button, VBOX "TitleBar/Collapse")
	stage_buttons.clear();
	for (const char *name : { "Character", "Rig", "Animation", "Attachments", "Pose", "Review" }) {
		stage_buttons.push_back(Object::cast_to<Button>(get_node_or_null(NodePath(String(VBOX "StageRow/") + name))));
	}
	NODE(empty_state, Label, "UI/EmptyState")
	NODE(panel_resize_handle, Button, "UI/PanelResizeHandle")
	NODE(camera_mode_button, Button, "UI/ViewportToolbar/Margin/Buttons/Orbit")
	NODE(side_view_button, Button, "UI/ViewportToolbar/Margin/Buttons/SideView")
	NODE(vertical_view_button, Button, "UI/ViewportToolbar/Margin/Buttons/VerticalView")
	NODE(zoom_out_button, Button, "UI/ViewportToolbar/Margin/Buttons/ZoomOut")
	NODE(zoom_in_button, Button, "UI/ViewportToolbar/Margin/Buttons/ZoomIn")
	NODE(reset_view_button, Button, "UI/ViewportToolbar/Margin/Buttons/ResetView")
	NODE(character_row, HBoxContainer, VBOX "CharacterRow")
	NODE(mesh_stats_panel, VBoxContainer, VBOX "MeshStats")
	NODE(rig_section, VBoxContainer, VBOX "RigSection")
	NODE(rig_summary, Label, VBOX "RigSection/Summary")
	NODE(rig_mapping_scroll, ScrollContainer, VBOX "RigSection/MappingScroll")
	NODE(rig_mapping_list, VBoxContainer, VBOX "RigSection/MappingScroll/MappingList")
	NODE(rig_auto_map_button, Button, VBOX "RigSection/MappingActions/AutoMap")
	NODE(rig_apply_button, Button, VBOX "RigSection/MappingActions/Apply")
	NODE(rig_external_actions, VBoxContainer, VBOX "RigSection/ExternalActions")
	NODE(rig_generate_button, Button, VBOX "RigSection/ExternalActions/GenerateRig")
	NODE(rig_mixamo_button, Button, VBOX "RigSection/ExternalActions/Buttons/Mixamo")
	NODE(rig_blender_button, Button, VBOX "RigSection/ExternalActions/Buttons/Blender")
	NODE(animation_row, HBoxContainer, VBOX "AnimationRow")
	NODE(editor_mode_row, HBoxContainer, VBOX "EditorModeRow")
	NODE(character_picker, OptionButton, VBOX "CharacterRow/CharacterPicker")
	NODE(animation_group_picker, OptionButton, VBOX "AnimationRow/GroupPicker")
	NODE(animation_picker, OptionButton, VBOX "AnimationRow/AnimationPicker")
	NODE(animation_package_menu, MenuButton, VBOX "AnimationRow/PackageMenu")
	NODE(edit_mode_button, Button, VBOX "EditorModeRow/Edit")
	NODE(compare_mode_button, Button, VBOX "EditorModeRow/Compare")
	NODE(attachment_slots_row, HBoxContainer, VBOX "AttachmentSlotsRow")
	NODE(attachment_slot_picker, OptionButton, VBOX "AttachmentSlotsRow/SlotPicker")
	NODE(add_attachment_button, Button, VBOX "AttachmentSlotsRow/Add")
	NODE(remove_attachment_button, Button, VBOX "AttachmentSlotsRow/Remove")
	NODE(attachment_visible_toggle, CheckButton, VBOX "AttachmentSlotsRow/Visible")
	NODE(object_path_field, LineEdit, VBOX "ObjectRow/ObjectPath")
	NODE(attachment_picker, OptionButton, VBOX "AttachmentRow/AttachmentPicker")
	NODE(scale_slider, HSlider, VBOX "AttachmentRow/ScaleSlider")
	NODE(scale_value, Label, VBOX "AttachmentRow/ScaleValue")
	NODE(preset_path_field, LineEdit, VBOX "PresetRow/PresetPath")
	NODE(object_row, HBoxContainer, VBOX "ObjectRow")
	NODE(attachment_row, HBoxContainer, VBOX "AttachmentRow")
	NODE(preset_row, HBoxContainer, VBOX "PresetRow")
	NODE(view_row, HBoxContainer, VBOX "ViewRow")
	NODE(display_options, HBoxContainer, VBOX "DisplayOptions")
	NODE(bone_section, HBoxContainer, VBOX "BoneSection")
	NODE(bone_buttons, HBoxContainer, VBOX "BoneButtons")
	NODE(pose_actions, HBoxContainer, VBOX "PoseActions")
	NODE(save_pose_button, Button, VBOX "PoseActions/SavePose")
	NODE(load_pose_button, Button, VBOX "PoseActions/LoadPose")
	object_transform_controls.clear();
	for (const char *name : { "ObjectPositionSection", "PositionX", "PositionY", "PositionZ", "RotationSection", "RotationX", "RotationY", "RotationZ" }) {
		object_transform_controls.push_back(Object::cast_to<Control>(get_node_or_null(NodePath(String(VBOX) + name))));
	}
	NODE(view_picker, OptionButton, VBOX "ViewRow/ViewPicker")
	NODE(pause_toggle, CheckButton, VBOX "DisplayOptions/PauseAnimation")
	NODE(show_bones_toggle, Button, "UI/ViewportToolbar/Margin/Buttons/ShowBones")
	NODE(free_camera_toggle, CheckButton, VBOX "DisplayOptions/FreeCamera")
	NODE(root_motion_toggle, CheckButton, VBOX "DisplayOptions/RootMotionMoving")
	const char *axes[3] = { "X", "Y", "Z" };
	for (int axis = 0; axis < 3; axis++) {
		const String name = axes[axis];
		axis_ring_toggles[axis] = Object::cast_to<CheckButton>(get_node_or_null(NodePath(String(VBOX "BoneSection/") + name + String("Ring"))));
		position_sliders[axis] = Object::cast_to<HSlider>(get_node_or_null(NodePath(String(VBOX "Position") + name + String("/Slider"))));
		position_values[axis] = Object::cast_to<Label>(get_node_or_null(NodePath(String(VBOX "Position") + name + String("/Value"))));
		rotation_sliders[axis] = Object::cast_to<HSlider>(get_node_or_null(NodePath(String(VBOX "Rotation") + name + String("/Slider"))));
		rotation_values[axis] = Object::cast_to<Label>(get_node_or_null(NodePath(String(VBOX "Rotation") + name + String("/Value"))));
	}
	NODE(pose_helpers, HBoxContainer, VBOX "PoseHelpers")
	NODE(pose_helper_title, Label, VBOX "PoseHelpers/Title")
	NODE(pose_helper_controls, FlowContainer, VBOX "PoseHelpers/Controls")
	NODE(bone_scroll, ScrollContainer, VBOX "BoneScroll")
	NODE(bone_controls, VBoxContainer, VBOX "BoneScroll/BoneControls")
	NODE(status_label, Label, VBOX "Status")
	NODE(pose_library_overlay, Control, "UI/PoseLibraryOverlay")
	NODE(pose_library_search, LineEdit, LIBRARY "Content/Browser/Search")
	NODE(pose_library_grid, GridContainer, LIBRARY "Content/Browser/Scroll/PoseGrid")
	NODE(pose_library_viewport, SubViewport, "%Viewport")
	NODE(pose_library_viewport_container, SubViewportContainer, LIBRARY "Content/Preview/ViewportContainer")
	NODE(pose_library_rotate_left, Button, "%RotateLeft")
	NODE(pose_library_rotate_right, Button, "%RotateRight")
	NODE(pose_library_rotate_up, Button, "%RotateUp")
	NODE(pose_library_rotate_down, Button, "%RotateDown")
	NODE(pose_library_zoom_out, Button, "%ZoomOut")
	NODE(pose_library_zoom_in, Button, "%ZoomIn")
	NODE(pose_library_preview_name, Label, LIBRARY "Content/Preview/PoseName")
	NODE(pose_library_preview_details, Label, LIBRARY "Content/Preview/Details")
	NODE(pose_library_browse_button, Button, LIBRARY "Actions/Browse")
	NODE(pose_library_load_button, Button, LIBRARY "Actions/LoadSelected")
	NODE(pose_library_close_button, Button, LIBRARY "Actions/Close")
	NODE(object_dialog, FileDialog, "UI/ObjectDialog")
	NODE(open_preset_dialog, FileDialog, "UI/OpenPresetDialog")
	NODE(import_dialog, FileDialog, "UI/ImportDialog")
	NODE(import_character_button, Button, VBOX "CharacterRow/ImportCharacter")
	NODE(import_animation_button, Button, VBOX "AnimationRow/ImportAnimation")
	NODE(save_preset_dialog, FileDialog, "UI/SavePresetDialog")
	NODE(animation_package_name_dialog, ConfirmationDialog, "UI/AnimationPackageNameDialog")
	NODE(animation_package_name_field, LineEdit, "UI/AnimationPackageNameDialog/Margin/Name")
	NODE(animation_package_delete_dialog, ConfirmationDialog, "UI/AnimationPackageDeleteDialog")
#undef NODE
#undef VBOX
#undef LIBRARY
	ResourceLoader *loader = ResourceLoader::get_singleton();
	const String icons = "res://assets/ui/icons/lucide/";
	play_icon = loader->load(icons + String("play.svg"));
	pause_icon = loader->load(icons + String("pause.svg"));
	collapse_icon = loader->load(icons + String("chevron-up.svg"));
	expand_icon = loader->load(icons + String("chevron-down.svg"));
	orbit_icon = loader->load(icons + String("rotate-3d.svg"));
	move_icon = loader->load(icons + String("move-3d.svg"));
	t_pose_reference = loader->load("res://tools/character_editor/reference/rig_reference_t_pose.png");
	a_pose_reference = loader->load("res://tools/character_editor/reference/rig_reference.png");
}

// p_then runs after that many process frames (the script's `await get_tree().process_frame`).
void CharacterEditor::after_frames(int p_frames, const Callable &p_then) {
	get_tree()->connect("process_frame", callable_mp(this, &CharacterEditor::frame_passed).bind(p_frames - 1, p_then), CONNECT_ONE_SHOT);
}

void CharacterEditor::frame_passed(int p_left, const Callable &p_then) {
	if (p_left > 0) {
		after_frames(p_left, p_then);
	} else {
		p_then.call();
	}
}

void CharacterEditor::_ready() {
	find_scene_nodes();
	ERR_FAIL_COND_MSG(camera == nullptr || panel == nullptr, "CharacterEditor is meant to be the root of character_editor.tscn");
	restore_generated_characters();
	get_viewport()->connect("size_changed", callable_mp(this, &CharacterEditor::update_responsive_layout));
	update_responsive_layout();
	camera->set_current(true);
	comparison.instantiate();
	setup_controls();
	setup_attachments();
	setup_library();
	setup_packages();
	setup_transport();
	setup_rig();
	setup_stages();
	const PackedStringArray arguments = OS::get_singleton()->get_cmdline_user_args();
	String initial_kind;
	for (int i = 0; i < arguments.size(); i++) {
		if (arguments[i].begins_with("character=")) {
			initial_kind = arguments[i].get_slice("=", 1);
		}
	}
	if (initial_kind.is_empty() && !arguments.is_empty()) {
		initial_kind = "player";
	}
	if (!initial_kind.is_empty()) {
		load_character(initial_kind);
	}
	if (arguments.has("show_bones")) {
		show_bones_toggle->set_pressed_no_signal(true);
		on_show_bones_toggled(true);
	}
	if (EngineDebugger::get_singleton()->is_active()) {
		// (addons/mcp_bridge asks this running instance over the editor's debugger channel)
		EngineDebugger::get_singleton()->register_message_capture("mcp", callable_mp(this, &CharacterEditor::on_mcp_message));
	}
	after_frames(1, callable_mp(this, &CharacterEditor::finish_startup));
}

void CharacterEditor::finish_startup() {
	if (body.is_valid()) {
		frame_full_body();
	}
	run_automation_args();
}

// Builds (or rebuilds) the character p_kind, tearing the previous one down first.
void CharacterEditor::load_character(const String &p_kind) {
	String kind = p_kind;
	if (!is_character_kind(kind) && !custom_characters.has(kind)) {
		kind = "player";
	}
	clear_loaded_character();
	custom_clips.clear();
	// "builtin_<kind>" (the catalog's mirror of this asset) wins over the plain adapters, so the Rig tab shows full mapping controls
	if (kind == "player") {
		body = PlayerBodyAdapter::create(this, CHARACTER_SPAWN_POSITION);
	} else if (custom_characters.has(String("builtin_") + kind)) {
		body = create_custom_adapter(custom_characters[String("builtin_") + kind]);
	} else if (custom_characters.has(kind)) {
		body = create_custom_adapter(custom_characters[kind]);
	} else {
		const bool y_bot = kind == "y_bot";
		body = MixamoCharacterAdapter::create(this, CHARACTER_SPAWN_POSITION, y_bot ? "res://assets/models/mixamo_characters/Y Bot.fbx" : "res://assets/models/mixamo_characters/X Bot.fbx",
				y_bot ? "Y Bot" : "X Bot");
	}
	ERR_FAIL_COND(body.is_null() || body->get_skeleton() == nullptr);
	character_kind = kind;
	current_animation = StringName();
	packages_on_character_changed();
	setup_root_motion_track();
	setup_modifier();
	full_body_mesh.unref();
	if (body->get_supports_held_object()) {
		body->set_held_flashlight_visible(false);
		if (body->get_supports_isolated_attachment() && body->get_mesh() != nullptr) {
			full_body_mesh = body->get_mesh()->get_mesh();
		}
	}
	setup_bone_debug();
	if (body->get_supports_comparison()) {
		comparison->setup(body->get_node3d(), target_compare_label, raw_source_ual1, raw_source_ual2);
	} else {
		// (not set_enabled(false): that touches the target, which is unset if setup() never ran)
		comparison->set_enabled_flag(false);
		comparison->set_has_raw_reference(false);
		target_compare_label->hide();
		raw_source_ual1->hide();
		raw_source_ual2->hide();
	}
	const bool held = body->get_supports_held_object();
	compare_mode_button->set_visible(body->get_supports_comparison());
	attachment_slots_row->set_visible(held);
	object_row->set_visible(held);
	attachment_row->set_visible(held);
	preset_row->set_visible(held);
	for (Control *control : object_transform_controls) {
		control->set_visible(held);
	}
	// Save / Reload act on a held-object pose preset; Save Image and Copy Values are generic
	save_pose_button->set_visible(held);
	load_pose_button->set_visible(held);
	// "Isolated attachment" cuts the mesh away round the held object: meaningless without one
	view_picker->set_item_disabled(2, !body->get_supports_isolated_attachment());
	if (!body->get_supports_isolated_attachment() && view_picker->get_selected() == 2) {
		view_picker->select(0);
		on_view_selected(0);
	}
	attachment_bone = "RightHand";
	populate_attachment_controls();
	populate_animation_controls();
	populate_bone_controls();
	// the selected bone otherwise carries over from the previous character, a name the new skeleton may not have
	if (skeleton()->get_bone_count() > 0) {
		select_bone(skeleton()->get_bone_name(0), false);
	}
	sync_bone_controls();
	refresh_skeleton();
	select_character_in_ui(character_kind);
	position_inspection_floor();
	frame_full_body();
	rig_on_character_loaded();
	stage_on_character_loaded();
	update_mesh_stats_label();
}

void CharacterEditor::unload_character() {
	clear_loaded_character();
	character_menu->set_disabled(true);
	custom_clips.clear();
	character_kind = "";
	current_animation = StringName();
	current_pose_path = "";
	current_object_path = "";
	animation_groups.clear();
	packages_on_character_changed();
	animation_group_picker->clear();
	animation_picker->clear();
	attachment_picker->clear();
	character_picker->select(0);
	compare_mode_button->hide();
	preset_path_field->set_text("");
	status_label->set_text("Select a character model");
	enter_empty_stage();
}

void CharacterEditor::clear_loaded_character() {
	if (body.is_valid() && body->get_supports_comparison() && comparison->get_enabled()) {
		comparison->set_enabled(false, current_animation);
	}
	comparison->set_enabled_flag(false);
	comparison->set_has_raw_reference(false);
	target_compare_label->hide();
	raw_source_ual1->hide();
	raw_source_ual2->hide();
	if (modifier.get() != nullptr) {
		modifier->queue_free();
	}
	modifier = nullptr;
	clear_attachments();
	if (bone_debug_root.get() != nullptr) {
		bone_debug_root->queue_free();
	}
	bone_debug_root = nullptr;
	if (body.is_valid()) {
		body->free_node();
	}
	body.unref();
	bone_segments.clear();
	joint_instances.clear();
	rotation_rings.clear();
	visible_bone_indices.clear();
	joint_focus_active = false;
}

// The adapter for a session-imported character, from the bone prefix detected at import: "mixamorig_" reuses the Mixamo path, another prefix retargets, a mapped
// skeleton uses its map, and an unknown one is only posable.
Ref<CharacterAdapter> CharacterEditor::create_custom_adapter(const Dictionary &p_info) {
	const String model_path = p_info["model_path"];
	const String name = p_info["display_name"];
	const Variant prefix_value = p_info["bone_prefix"];
	const bool has_prefix = prefix_value.get_type() != Variant::NIL;
	const String prefix = has_prefix ? (String)prefix_value : String();
	const Dictionary humanoid_map = p_info.get("humanoid_map", Dictionary());
	Ref<CharacterAdapter> adapter;
	if (has_prefix && prefix == "mixamorig_" && (bool)p_info.get("has_skin", true)) {
		adapter = MixamoCharacterAdapter::create(this, CHARACTER_SPAWN_POSITION, model_path, name);
	} else if (has_prefix && prefix != "B-" && (bool)p_info.get("has_skin", true)) {
		adapter = RetargetedMixamoAdapter::create(this, CHARACTER_SPAWN_POSITION, model_path, name, prefix);
	} else if (rig_mapping_complete(humanoid_map) && (bool)p_info.get("has_skin", false)) {
		Ref<CharacterMappedHumanoidAdapter> mapped;
		mapped.instantiate();
		adapter = mapped->bind(this, CHARACTER_SPAWN_POSITION, model_path, name, humanoid_map);
	} else {
		adapter = create_posable_only_adapter(model_path, name, p_info);
	}
	ERR_FAIL_COND_V(adapter.is_null(), adapter);
	adapter->set_model_path(model_path);
	adapter->set_humanoid_map(humanoid_map.duplicate(true));
	adapter->set_has_skin(p_info.get("has_skin", true));
	adapter->set_humanoid_ready(adapter->get_has_skin() && rig_mapping_complete(adapter->get_humanoid_map()));
	CharacterImportMaterialFixups::disable_mesh_transparency(adapter->get_meshes());
	CharacterImportMaterialFixups::fix_unwired_textures(adapter->get_meshes(), model_path);
	return adapter;
}

Ref<CharacterAdapter> CharacterEditor::create_posable_only_adapter(const String &p_model_path, const String &p_name, const Dictionary &p_info) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_model_path);
	ERR_FAIL_COND_V(scene.is_null(), Ref<CharacterAdapter>());
	Node3D *instance = Object::cast_to<Node3D>(scene->instantiate());
	ERR_FAIL_NULL_V(instance, Ref<CharacterAdapter>());
	instance->set_position(CHARACTER_SPAWN_POSITION);
	add_child(instance);
	Ref<CharacterAdapter> adapter;
	adapter.instantiate();
	adapter->set_node3d(instance);
	Skeleton3D *found = Object::cast_to<Skeleton3D>(instance->find_child("Skeleton3D", true, false));
	if (found == nullptr) {
		found = memnew(Skeleton3D);
		found->set_name("Skeleton3D");
		instance->add_child(found);
	}
	adapter->set_skeleton(found);
	TypedArray<MeshInstance3D> meshes;
	const TypedArray<Node> parts = instance->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < parts.size(); i++) {
		meshes.append(Object::cast_to<MeshInstance3D>((Object *)parts[i]));
	}
	adapter->set_meshes(meshes);
	adapter->set_mesh(meshes.is_empty() ? nullptr : Object::cast_to<MeshInstance3D>((Object *)meshes[0]));
	// character-only exports often have no animation at all, and other code attaches libraries to the player
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(instance->find_child("AnimationPlayer", true, false));
	if (player == nullptr) {
		player = memnew(AnimationPlayer);
		player->set_name("AnimationPlayer");
		instance->add_child(player);
	}
	adapter->set_anim_player(player);
	adapter->set_display_name(p_name);
	adapter->set_model_path(p_model_path);
	adapter->set_has_skin(p_info.get("has_skin", false));
	adapter->set_humanoid_map(Dictionary(p_info.get("humanoid_map", Dictionary())).duplicate(true));
	adapter->set_humanoid_ready(false);
	adapter->set_supports_held_object(found->get_bone_count() > 0);
	return adapter;
}

bool CharacterEditor::rig_mapping_complete(const Dictionary &p_mapping) {
	const Array roles = HumanoidRigMap::required_roles();
	for (int64_t i = 0; i < roles.size(); i++) {
		const Dictionary role = roles[i];
		if (String(p_mapping.get(role["role"], "")).is_empty()) {
			return false;
		}
	}
	return true;
}

// The player's root motion track on the hips: the mixer then strips that bone's translation, so every clip plays in place. _process() opts back in by reading
// the same delta when "root motion" is on. Found by name: the player's rig has a "Root" bone above the hips.
void CharacterEditor::setup_root_motion_track() {
	Skeleton3D *bones = skeleton();
	int root = -1;
	for (int i = 0; i < bones->get_bone_count(); i++) {
		if (bones->get_bone_name(i).ends_with("Hips")) {
			root = i;
			break;
		}
	}
	if (root < 0 && bones->get_bone_count() > 0) {
		root = 0;
	}
	AnimationPlayer *player = body->get_anim_player();
	if (root < 0) {
		player->set_root_motion_track(NodePath());
		return;
	}
	player->set_root_motion_track(NodePath(String(bones->get_name()) + String(":") + bones->get_bone_name(root)));
}

// The delta is drained every frame whatever the toggle says, so switching it mid-clip never applies a backlog.
void CharacterEditor::process_root_motion() {
	if (body.is_null() || body->get_anim_player() == nullptr) {
		return;
	}
	const Vector3 delta = body->get_anim_player()->get_root_motion_position();
	Node3D *node = body->get_node3d();
	if (root_motion_moving && node != nullptr) {
		node->set_position(node->get_position() + delta);
	}
}

void CharacterEditor::setup_modifier() {
	PlayerHandGripModifier *made = memnew(PlayerHandGripModifier);
	made->set_name("HeldObjectPoseModifier");
	skeleton()->add_child(made);
	modifier = made;
}

Ref<ArrayMesh> CharacterEditor::build_isolated_attachment_mesh() {
	MeshInstance3D *part = body->get_mesh();
	ERR_FAIL_NULL_V(part, Ref<ArrayMesh>());
	const Ref<Mesh> source = part->get_mesh();
	const Ref<Skin> skin = part->get_skin();
	if (source.is_null() || skin.is_null()) {
		UtilityFunctions::push_warning("Character editor could not isolate the attachment mesh");
		return Ref<ArrayMesh>();
	}
	const int attachment = skeleton()->find_bone(attachment_bone);
	if (attachment < 0) {
		return Ref<ArrayMesh>();
	}
	HashMap<int, bool> binds;
	for (int bind = 0; bind < skin->get_bind_count(); bind++) {
		if (bone_is_descendant_of(skeleton()->find_bone(skin->get_bind_name(bind)), attachment)) {
			binds[bind] = true;
		}
	}
	Ref<ArrayMesh> isolated;
	isolated.instantiate();
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
		const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
		const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
		if (vertices.is_empty() || bones.is_empty() || indices.is_empty()) {
			continue;
		}
		const int64_t per_vertex = bones.size() / vertices.size();
		std::vector<bool> attached(vertices.size(), false);
		for (int64_t v = 0; v < vertices.size(); v++) {
			double weight = 0.0;
			for (int64_t i = 0; i < per_vertex; i++) {
				const int64_t offset = v * per_vertex + i;
				if (binds.has(bones[offset])) {
					weight += weights[offset];
				}
			}
			attached[v] = weight >= 0.25;
		}
		PackedInt32Array kept;
		for (int64_t t = 0; t + 2 < indices.size(); t += 3) {
			if (attached[indices[t]] && attached[indices[t + 1]] && attached[indices[t + 2]]) {
				kept.push_back(indices[t]);
				kept.push_back(indices[t + 1]);
				kept.push_back(indices[t + 2]);
			}
		}
		if (kept.is_empty()) {
			continue;
		}
		arrays[Mesh::ARRAY_INDEX] = kept;
		isolated->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		isolated->surface_set_material(isolated->get_surface_count() - 1, source->surface_get_material(surface));
	}
	if (isolated->get_surface_count() == 0) {
		UtilityFunctions::push_warning(vformat("Character editor found no mesh weighted to %s", attachment_bone));
		return Ref<ArrayMesh>();
	}
	return isolated;
}

bool CharacterEditor::bone_is_descendant_of(int p_bone, int p_ancestor) const {
	while (p_bone >= 0) {
		if (p_bone == p_ancestor) {
			return true;
		}
		p_bone = skeleton()->get_bone_parent(p_bone);
	}
	return false;
}

bool CharacterEditor::load_object(const String &p_path, bool p_reset_transform) {
	if (selected_slot().is_null()) {
		return add_attachment(p_path, "RightHand", true);
	}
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
	if (Node3D *previous = held_object) {
		memdelete(previous);
	}
	held_object = object;
	object->set_name("HeldObject");
	ERR_FAIL_NULL_V(object_attachment.get(), false);
	object_attachment->add_child(object);
	current_object_path = resource_path;
	sync_selected_object(object, resource_path);
	if (p_reset_transform) {
		object->set_position(Vector3());
		object->set_rotation(Vector3());
		object->set_scale(Vector3(1, 1, 1));
	}
	object_path_field->set_text(current_object_path);
	return true;
}

String CharacterEditor::localize_resource_path(const String &p_path) {
	if (p_path.begins_with("res://") || p_path.begins_with("user://")) {
		return p_path;
	}
	return ProjectSettings::get_singleton()->localize_path(p_path);
}

void CharacterEditor::setup_bone_debug() {
	Node3D *root = memnew(Node3D);
	root->set_name("BoneRotationGizmo");
	root->set_visible(show_bones_toggle->is_pressed());
	bone_debug_root = root;
	skeleton()->add_child(root);
	bone_segment_mesh = make_bone_segment_mesh();
	joint_mesh.instantiate();
	joint_mesh->set_radius(JOINT_RADIUS);
	joint_mesh->set_height(JOINT_RADIUS * 2.0);
	joint_mesh->set_radial_segments(12);
	joint_mesh->set_rings(8);
	rotation_ring_mesh.instantiate();
	rotation_ring_mesh->set_inner_radius(ROTATION_RING_RADIUS - ROTATION_RING_THICKNESS);
	rotation_ring_mesh->set_outer_radius(ROTATION_RING_RADIUS + ROTATION_RING_THICKNESS);
	rotation_ring_mesh->set_rings(48);
	rotation_ring_mesh->set_ring_segments(8);
	bone_segment_material = make_debug_material(Color(0.12, 0.72, 0.95, 0.9));
	joint_material = make_debug_material(Color(0.2, 0.86, 1.0, 1.0));
	selected_joint_material = make_debug_material(Color(1.0, 0.72, 0.12, 1.0));
	selected_bone_material = make_debug_material(Color(1.0, 0.64, 0.12, 0.95));
	setup_bone_debug_materials();
	const Color axis_colors[3] = { Color(0.95, 0.25, 0.22), Color(0.3, 0.9, 0.38), Color(0.25, 0.55, 1.0) };
	const char *ring_names[3] = { "RotationRingX", "RotationRingY", "RotationRingZ" };
	for (int axis = 0; axis < 3; axis++) {
		MeshInstance3D *ring = make_debug_mesh_instance(rotation_ring_mesh, make_debug_material(axis_colors[axis]));
		ring->set_name(ring_names[axis]);
		rotation_rings.push_back(ring);
		root->add_child(ring);
	}
	skeleton()->connect("skeleton_updated", callable_mp(this, &CharacterEditor::update_bone_gizmo));
	rebuild_bone_gizmo();
}

void CharacterEditor::_input(const Ref<InputEvent> &p_event) {
	if (pose_library_overlay == nullptr || pose_library_overlay->is_visible() || action_modal->is_visible() || body.is_null()) {
		return;
	}
	const bool placing = custom_rig_active && current_stage == STAGE_RIG;
	const Ref<InputEventMouseButton> button = p_event;
	if ((!placing && current_stage != STAGE_POSE) || button.is_null()) {
		return;
	}
	if (!button->is_pressed() || button->get_button_index() != MOUSE_BUTTON_LEFT || captured || is_pointer_over_tuner_ui(button->get_position())) {
		return;
	}
	if (placing) {
		custom_rig_click(button->get_position());
		get_viewport()->set_input_as_handled();
		return;
	}
	if (show_bones_toggle->is_pressed() && begin_ring_drag(button->get_position())) {
		get_viewport()->set_input_as_handled();
	} else if (button->is_double_click() && select_character_bone_at(button->get_position())) {
		get_viewport()->set_input_as_handled();
	}
}

bool CharacterEditor::is_pointer_over_tuner_ui(const Vector2 &p_position) const {
	const Vector2 logical = p_position / (real_t)ui_scale;
	return Rect2(panel->get_position(), panel->get_size()).has_point(logical) || Rect2(viewport_toolbar->get_position(), viewport_toolbar->get_size()).has_point(logical) ||
			(playback_toolbar->is_visible() && Rect2(playback_toolbar->get_position(), playback_toolbar->get_size()).has_point(logical)) ||
			(panel_resize_handle->is_visible() && Rect2(panel_resize_handle->get_position(), panel_resize_handle->get_size()).has_point(logical)) || is_pointer_over_reference(logical);
}

void CharacterEditor::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (pose_library_overlay == nullptr) {
		return;
	}
	if (pose_library_overlay->is_visible() || action_modal->is_visible()) {
		if (p_event->is_action_pressed("ui_cancel") && pose_library_overlay->is_visible()) {
			close_library();
		} else if (p_event->is_action_pressed("ui_cancel")) {
			cancel_action_modal();
		}
		get_viewport()->set_input_as_handled();
		return;
	}
	if (body.is_null()) {
		return;
	}
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const bool zoomable = !free_camera_toggle->is_pressed() && (view_picker->get_selected() == 0 || joint_focus_active);
	if (p_event->is_action_pressed("ui_cancel")) {
		drag_axis = -1;
		orbiting = false;
		orbiting_joint = false;
		end_camera_move();
		captured = false;
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	} else if (magnify.is_valid() && zoomable) {
		apply_camera_zoom(1.0 / MAX((double)magnify->get_factor(), 0.01));
		get_viewport()->set_input_as_handled();
	} else if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (button->is_pressed() && (index == MOUSE_BUTTON_WHEEL_UP || index == MOUSE_BUTTON_WHEEL_DOWN) && zoomable) {
			apply_camera_zoom(index == MOUSE_BUTTON_WHEEL_UP ? ZOOM_STEP : 1.0 / ZOOM_STEP);
			get_viewport()->set_input_as_handled();
			return;
		}
		if (index != MOUSE_BUTTON_LEFT) {
			return;
		}
		const bool pressed = button->is_pressed();
		if (!pressed && drag_axis >= 0) {
			drag_axis = -1;
			status_label->set_text(vformat("%s rotation set", display_bone_name(selected_bone)));
			get_viewport()->set_input_as_handled();
		} else if (!pressed && orbiting) {
			orbiting = false;
			orbiting_joint = false;
			get_viewport()->set_input_as_handled();
		} else if (!pressed && moving_camera) {
			end_camera_move();
			get_viewport()->set_input_as_handled();
		} else if (pressed && !captured) {
			if (show_bones_toggle->is_pressed() && begin_ring_drag(button->get_position())) {
				get_viewport()->set_input_as_handled();
			} else if (free_camera_toggle->is_pressed()) {
				captured = true;
				Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
			} else if (camera_mode == CAMERA_MODE_MOVE) {
				begin_camera_move(button->get_position());
			} else if (joint_focus_active) {
				begin_focused_joint_orbit();
			} else {
				orbiting = true;
				orbiting_joint = false;
				status_label->set_text("");
			}
		}
	} else if (motion.is_valid() && drag_axis >= 0) {
		drag_rotation_ring(motion->get_position());
		get_viewport()->set_input_as_handled();
	} else if (motion.is_valid() && orbiting) {
		orbit_yaw -= (double)motion->get_relative().x * ORBIT_SENS;
		orbit_pitch = CLAMP(orbit_pitch + (double)motion->get_relative().y * ORBIT_SENS, -Math::deg_to_rad(80.0), Math::deg_to_rad(80.0));
		if (orbiting_joint) {
			focused_camera_offset = orbit_direction() * (real_t)orbit_distance;
			update_focused_camera();
		} else {
			update_orbit_camera();
		}
		get_viewport()->set_input_as_handled();
	} else if (motion.is_valid() && moving_camera) {
		move_camera_from_drag(motion->get_position());
		get_viewport()->set_input_as_handled();
	} else if (motion.is_valid() && captured) {
		yaw -= (double)motion->get_relative().x * LOOK_SENS;
		pitch = CLAMP(pitch - (double)motion->get_relative().y * LOOK_SENS, -Math::deg_to_rad(89.0), Math::deg_to_rad(89.0));
		camera->set_rotation(Vector3((real_t)pitch, (real_t)yaw, 0.0));
	}
}

void CharacterEditor::_process(double p_delta) {
	if (camera == nullptr || panel == nullptr) {
		return;
	}
	update_transport();
	if (body.is_null()) {
		return;
	}
	process_root_motion();
	if (!free_camera_toggle->is_pressed()) {
		process_arrow_key_camera(p_delta);
		if (joint_focus_active) {
			update_focused_camera();
		}
		return;
	}
	if (!captured) {
		return;
	}
	Input *input = Input::get_singleton();
	const Vector2 move = input->get_vector("move_left", "move_right", "move_forward", "move_back");
	const double vertical = input->get_axis("crouch", "jump");
	const double speed = MOVE_SPEED * (input->is_action_pressed("sprint") ? 3.0 : 1.0);
	const Vector3 direction = camera->get_global_basis().xform(Vector3(move.x, (real_t)vertical, move.y)).normalized();
	camera->set_global_position(camera->get_global_position() + direction * (real_t)speed * (real_t)p_delta);
}

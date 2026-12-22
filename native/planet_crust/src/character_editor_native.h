#pragma once

// The character editor (was tools/character_editor/character_editor.gd and its handler scripts). One node; its parts are in separate files:
//   character_editor_native.cpp      loading characters, input, the node itself
//   character_editor_panel_native.cpp   the panel: controls, pickers, stages
//   character_editor_view_native.cpp    camera, playback bar, bone gizmo
//   character_editor_pose_native.cpp    bone controls, attachments, pose files
//   character_editor_content_native.cpp animation packages and imports
//   character_editor_library_native.cpp the pose library
//   character_editor_rig_native.cpp     the Rig tab
//   character_editor_custom_rig_native.cpp  Build Custom Rig
//   character_editor_mcp_native.cpp     the MCP live bridge and the command-line automation

#include "character_editor_adapters_native.h"
#include "character_editor_leaves_native.h"
#include "player_modifiers_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/popup_menu.hpp>
#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/engine_debugger.hpp>
#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/confirmation_dialog.hpp>
#include <godot_cpp/classes/file_dialog.hpp>
#include <godot_cpp/classes/flow_container.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/menu_button.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/torus_mesh.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/templates/hash_map.hpp>

#include <vector>

namespace godot {

class CharacterEditor : public Node3D {
	GDCLASS(CharacterEditor, Node3D)

public:
	enum Stage { STAGE_CHARACTER, STAGE_RIG, STAGE_ANIMATION, STAGE_ATTACHMENTS, STAGE_POSE, STAGE_REVIEW };
	enum ImportMode { IMPORT_CHARACTER, IMPORT_ANIMATION };

private:
	struct BoneRow {
		HSlider *sliders[3] = {};
		Label *labels[3] = {};
		PanelContainer *row = nullptr;
		Label *joint_label = nullptr;
	};

	// ---- scene nodes ---------------------------------------------------------------------------------------------------------------------------------------
	Label3D *target_compare_label = nullptr;
	Node3D *raw_source_ual1 = nullptr, *raw_source_ual2 = nullptr;
	Camera3D *camera = nullptr;
	CanvasLayer *ui_layer = nullptr;
	Panel *panel = nullptr;
	PanelContainer *viewport_toolbar = nullptr, *playback_toolbar = nullptr;
	Button *playback_button = nullptr;
	HSlider *playback_slider = nullptr;
	Label *playback_time_label = nullptr, *empty_state = nullptr;
	MeshInstance3D *inspection_floor = nullptr;
	Ref<Texture2D> play_icon, pause_icon, collapse_icon, expand_icon, orbit_icon, move_icon, t_pose_reference, a_pose_reference;
	VBoxContainer *panel_vbox = nullptr, *mesh_stats_panel = nullptr, *rig_section = nullptr, *rig_mapping_list = nullptr, *rig_external_actions = nullptr, *bone_controls = nullptr;
	HBoxContainer *title_bar = nullptr, *character_row = nullptr, *animation_row = nullptr, *editor_mode_row = nullptr, *attachment_slots_row = nullptr, *object_row = nullptr,
				  *attachment_row = nullptr, *preset_row = nullptr, *view_row = nullptr, *display_options = nullptr, *bone_section = nullptr, *bone_buttons = nullptr, *pose_actions = nullptr,
				  *pose_helpers = nullptr;
	Button *collapse_panel_button = nullptr, *panel_resize_handle = nullptr, *camera_mode_button = nullptr, *side_view_button = nullptr, *vertical_view_button = nullptr,
		   *zoom_out_button = nullptr, *zoom_in_button = nullptr, *reset_view_button = nullptr, *show_bones_toggle = nullptr;
	std::vector<Button *> stage_buttons;
	Label *rig_summary = nullptr, *scale_value = nullptr, *status_label = nullptr, *pose_helper_title = nullptr, *pose_library_preview_name = nullptr, *pose_library_preview_details = nullptr;
	ScrollContainer *rig_mapping_scroll = nullptr, *bone_scroll = nullptr;
	Button *rig_auto_map_button = nullptr, *rig_apply_button = nullptr, *rig_generate_button = nullptr, *rig_mixamo_button = nullptr, *rig_blender_button = nullptr;
	OptionButton *character_picker = nullptr, *animation_group_picker = nullptr, *animation_picker = nullptr, *attachment_slot_picker = nullptr, *attachment_picker = nullptr,
				 *view_picker = nullptr;
	MenuButton *animation_package_menu = nullptr;
	Button *edit_mode_button = nullptr, *compare_mode_button = nullptr, *add_attachment_button = nullptr, *remove_attachment_button = nullptr, *save_pose_button = nullptr,
		   *load_pose_button = nullptr, *import_character_button = nullptr, *import_animation_button = nullptr;
	CheckButton *attachment_visible_toggle = nullptr, *pause_toggle = nullptr, *free_camera_toggle = nullptr, *root_motion_toggle = nullptr;
	LineEdit *object_path_field = nullptr, *preset_path_field = nullptr, *pose_library_search = nullptr, *animation_package_name_field = nullptr;
	HSlider *scale_slider = nullptr;
	std::vector<Control *> object_transform_controls;
	CheckButton *axis_ring_toggles[3] = {};
	FlowContainer *pose_helper_controls = nullptr;
	HSlider *position_sliders[3] = {}, *rotation_sliders[3] = {};
	Label *position_values[3] = {}, *rotation_values[3] = {};
	Control *pose_library_overlay = nullptr;
	GridContainer *pose_library_grid = nullptr;
	SubViewport *pose_library_viewport = nullptr;
	SubViewportContainer *pose_library_viewport_container = nullptr;
	Button *pose_library_rotate_left = nullptr, *pose_library_rotate_right = nullptr, *pose_library_rotate_up = nullptr, *pose_library_rotate_down = nullptr,
		   *pose_library_zoom_out = nullptr, *pose_library_zoom_in = nullptr, *pose_library_browse_button = nullptr, *pose_library_load_button = nullptr, *pose_library_close_button = nullptr;
	FileDialog *object_dialog = nullptr, *open_preset_dialog = nullptr, *import_dialog = nullptr, *save_preset_dialog = nullptr;
	ConfirmationDialog *animation_package_name_dialog = nullptr, *animation_package_delete_dialog = nullptr;

	// ---- state ---------------------------------------------------------------------------------------------------------------------------------------------
	Ref<CharacterAdapter> body;
	String character_kind;
	bool root_motion_moving = false, import_in_progress = false;
	Dictionary pending_import_result, custom_characters, custom_clips;
	int import_mode = IMPORT_CHARACTER;
	ObjectRef<PlayerHandGripModifier> modifier;
	Ref<RawAnimationComparison> comparison;
	ObjectRef<Node3D> held_object;
	ObjectRef<BoneAttachment3D> object_attachment;
	Ref<Mesh> full_body_mesh;
	Ref<ArrayMesh> isolated_attachment_mesh, bone_segment_mesh;
	ObjectRef<Node3D> bone_debug_root;
	Ref<SphereMesh> joint_mesh;
	Ref<TorusMesh> rotation_ring_mesh;
	Ref<StandardMaterial3D> bone_segment_material, joint_material, selected_joint_material, selected_bone_material;
	Dictionary bone_section_materials, joint_section_materials;
	HashMap<int, MeshInstance3D *> bone_segments, joint_instances;
	std::vector<MeshInstance3D *> rotation_rings;
	std::vector<int> visible_bone_indices;
	HashMap<StringName, BoneRow> bone_rows;
	HashMap<StringName, Button *> section_headers;
	HashMap<StringName, VBoxContainer *> section_contents;
	HashMap<StringName, bool> section_expanded;
	HashMap<StringName, StringName> section_parents;
	StringName selected_bone = "RightArm", attachment_bone = "RightHand", current_animation;
	String current_object_path = "res://assets/models/flashlight/flashlight.glb", current_pose_path;
	Dictionary animation_groups, hand_helper_baseline;
	String hand_helper_side;
	ObjectRef<HSlider> hand_openness_slider;
	bool joint_focus_active = false;
	Vector3 focused_camera_offset, drag_start_rotation, drag_start_vector, drag_plane_normal, drag_center, orbit_target;
	int drag_axis = -1, camera_mode = 0, side_view_index = 0;
	bool captured = false, orbiting = false, orbiting_joint = false, moving_camera = false, vertical_view_is_top = true, syncing_controls = false;
	double orbit_distance = 2.5, orbit_yaw = 0.0, orbit_pitch = 0.0, yaw = 0.0, pitch = 0.0, ui_scale = 1.0;
	bool panel_user_layout = false, panel_collapsed = false, resizing_panel = false, dragging_panel = false;
	Vector2 expanded_panel_size;

	// camera
	Vector2 camera_move_press_position, camera_move_previous_position;
	bool camera_move_started = false;
	// playback bar
	bool timeline_dragging = false, resume_after_drag = false;
	// attachments
	std::vector<Ref<CharacterEditorAttachmentSlot>> slots;
	int selected_slot_index = -1;
	bool adding_attachment = false;
	// animation packages
	std::vector<Ref<CharacterAnimationPackage>> packages;
	Ref<CharacterAnimationPackage> selected_package;
	Dictionary package_paths, clip_display_names;
	int package_dialog_mode = 0;
	// stages
	int current_stage = STAGE_CHARACTER, highest_unlocked = STAGE_CHARACTER;
	std::vector<Control *> stage_controls;
	// pose library
	std::vector<Dictionary> library_entries;
	String selected_library_pose;
	HashMap<String, ObjectRef<Button>> card_buttons;
	HashMap<String, ObjectRef<TextureRect>> preview_textures;
	ObjectRef<Node3D> live_preview_root;
	ObjectRef<Camera3D> live_camera;
	ObjectRef<OmniLight3D> live_fill_light;
	bool generating_previews = false, preview_dragging = false;
	int64_t preview_queue_index = 0;
	double preview_yaw = 0.0, preview_pitch = 0.0, preview_distance = 1.0, preview_extent = 1.0;
	Timer *preview_control_timer = nullptr;
	StringName held_preview_action;
	// rig tab
	Dictionary selectors;
	bool syncing_joint_controls = false;
	VBoxContainer *joint_editor = nullptr;
	Label *joint_name_label = nullptr;
	HSlider *joint_sliders[3] = {};
	Label *joint_value_labels[3] = {};
	Button *save_rig_button = nullptr, *reset_joint_button = nullptr;
	MenuButton *character_menu = nullptr;
	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_field = nullptr;
	Control *action_modal = nullptr;
	Label *action_title = nullptr, *action_message = nullptr;
	Button *action_confirm_button = nullptr, *action_cancel_button = nullptr;
	int pending_catalog_action = 0, reference_page = 0;
	PanelContainer *reference_panel = nullptr;
	Button *reference_toggle = nullptr, *reference_resize_handle = nullptr;
	TextureRect *reference_image = nullptr;
	Label *reference_page_label = nullptr;
	bool reference_stage_active = false, reference_user_layout = false, dragging_reference = false, resizing_reference = false;
	// custom rig
	bool custom_rig_active = false;
	std::vector<Dictionary> custom_bones;
	StringName custom_active_parent;
	int custom_next_number = 1;
	VBoxContainer *custom_rig_builder = nullptr, *custom_rig_bone_list = nullptr;
	Label *custom_rig_instructions = nullptr, *custom_rig_parent_label = nullptr;
	Button *custom_rig_finish_button = nullptr, *custom_rig_cancel_button = nullptr, *build_custom_rig_button = nullptr;
	Array cached_mesh_triangles;

	// ---- the node ------------------------------------------------------------------------------------------------------------------------------------------
	void find_scene_nodes();
	void after_frames(int p_frames, const Callable &p_then);
	void frame_passed(int p_left, const Callable &p_then);
	void finish_startup();
	void load_character(const String &p_kind);
	void unload_character();
	void clear_loaded_character();
	Ref<CharacterAdapter> create_custom_adapter(const Dictionary &p_info);
	Ref<CharacterAdapter> create_posable_only_adapter(const String &p_model_path, const String &p_name, const Dictionary &p_info);
	static bool rig_mapping_complete(const Dictionary &p_mapping);
	void setup_root_motion_track();
	void process_root_motion();
	void setup_modifier();
	Ref<ArrayMesh> build_isolated_attachment_mesh();
	bool bone_is_descendant_of(int p_bone, int p_ancestor) const;
	bool load_object(const String &p_path, bool p_reset_transform);
	static String localize_resource_path(const String &p_path);
	void setup_bone_debug();
	bool is_pointer_over_tuner_ui(const Vector2 &p_position) const;
	Skeleton3D *skeleton() const { return body->get_skeleton(); }

	// ---- panel ---------------------------------------------------------------------------------------------------------------------------------------------
	void update_mesh_stats_label();
	void update_responsive_layout();
	void clamp_panel_to_viewport(const Vector2 &p_viewport);
	void update_panel_dependent_layout();
	void update_panel_resize_handle();
	Vector2 logical_viewport_size() const;
	void setup_controls();
	void style_binary_toggles();
	void on_editor_mode_pressed(bool p_compare);
	void update_editor_mode_buttons();
	void reset_camera_interaction_state();
	void on_camera_mode_button_pressed();
	void update_camera_mode_button();
	void on_side_view_pressed();
	void on_vertical_view_pressed();
	void on_zoom_out_pressed();
	void on_zoom_in_pressed();
	void on_reset_camera_view_pressed();
	void on_collapse_panel_pressed();
	void on_title_bar_gui_input(const Ref<InputEvent> &p_event);
	void on_panel_resize_gui_input(const Ref<InputEvent> &p_event);
	void color_axis_slider(HSlider *p_slider, Label *p_value, int p_axis);
	void populate_animation_controls();
	bool animation_exists_in_groups(const StringName &p_name) const;
	void populate_attachment_controls();
	void on_character_selected(int p_index);
	void select_character_in_ui(const String &p_kind);
	void on_animation_group_selected(int p_index);
	void populate_animation_picker(const StringName &p_group);
	void on_animation_selected(int p_index);
	void reset_animation_state();
	void set_animation(const StringName &p_name);
	void select_animation_in_ui(const StringName &p_name);
	void on_attachment_selected(int p_index);
	void set_attachment_bone(const StringName &p_bone, bool p_update_view);
	void select_attachment_in_ui(const StringName &p_bone);
	// stages
	void setup_stages();
	void enter_empty_stage();
	void stage_on_character_loaded();
	void set_rig_ready(bool p_ready);
	void set_stage(int p_stage, bool p_allow_locked);
	void on_stage_button(int p_stage) { set_stage(p_stage, false); }
	void update_stage();
	void style_stage_button(Button *p_button, int p_index);
	void update_display_options();

	// ---- view ----------------------------------------------------------------------------------------------------------------------------------------------
	void on_view_selected(int p_index);
	void on_free_camera_toggled(bool p_enabled);
	void on_root_motion_toggled(bool p_moving);
	void focus_character_general();
	void on_pause_toggled(bool p_paused);
	void frame_full_body();
	void position_inspection_floor();
	void process_arrow_key_camera(double p_delta);
	void update_orbit_camera();
	void snap_side_view(int p_index);
	void snap_vertical_view(bool p_from_top);
	Vector3 orbit_direction() const;
	void begin_focused_joint_orbit();
	void apply_camera_zoom(double p_factor);
	void frame_attachment();
	void frame_target_in_visible_area(const Vector3 &p_target);
	void frame_selected_joint();
	void update_focused_camera();
	void begin_camera_move(const Vector2 &p_position);
	void end_camera_move();
	void move_camera_from_drag(const Vector2 &p_position);
	void activate_camera_move();
	void store_orbit_angles(const Vector3 &p_offset);
	// playback bar
	void setup_transport();
	void update_transport();
	void refresh_transport();
	void on_playback_pressed();
	void on_timeline_drag_started();
	void on_timeline_drag_ended(bool p_changed);
	void on_timeline_changed(double p_value);
	void seek_preview(double p_time);
	void update_playback_icon();
	void update_time_label(double p_position, double p_length);
	// gizmo
	Ref<ArrayMesh> make_bone_segment_mesh() const;
	static Ref<StandardMaterial3D> make_debug_material(const Color &p_color);
	static MeshInstance3D *make_debug_mesh_instance(const Ref<Mesh> &p_mesh, const Ref<Material> &p_material);
	void setup_bone_debug_materials();
	void on_bone_slider_changed(double p_value, const StringName &p_bone, int p_axis, Label *p_label);
	void on_bone_row_gui_input(const Ref<InputEvent> &p_event, const StringName &p_bone);
	void select_bone(const StringName &p_bone, bool p_focus);
	void set_bone_axis_from_gizmo(const StringName &p_bone, int p_axis, double p_value);
	void on_show_bones_toggled(bool p_enabled);
	void on_axis_ring_toggled(bool p_enabled, int p_axis);
	void rebuild_bone_gizmo();
	void update_bone_gizmo();
	static StringName bone_visual_group(const StringName &p_bone);
	bool is_technical_root(int p_bone) const;
	static double joint_visual_scale(const StringName &p_bone);
	static double rotation_ring_scale(const StringName &p_bone);
	void update_rotation_rings(int p_selected);
	void on_object_position_changed(double p_value, int p_axis);
	void on_object_rotation_changed(double p_value, int p_axis);
	void on_object_scale_changed(double p_value);
	void refresh_skeleton();
	void sync_object_controls();
	StringName bone_at_screen_position(const Vector2 &p_position) const;
	bool select_character_bone_at(const Vector2 &p_position);
	bool begin_ring_drag(const Vector2 &p_position);
	void drag_rotation_ring(const Vector2 &p_position);

	// ---- bones, attachments, pose files ----------------------------------------------------------------------------------------------------------------
	void populate_bone_controls();
	void add_bone_control_row(VBoxContainer *p_container, const StringName &p_bone);
	void on_bone_section_toggled(bool p_expanded, const StringName &p_section);
	void refresh_bone_section_visibility();
	static StringName bone_section_of(const StringName &p_bone);
	static String display_bone_name(const String &p_bone);
	void expand_finger_sections(const String &p_side);
	void update_pose_helpers();
	void setup_animation_pose_helpers(const String &p_title, const Array &p_presets);
	void apply_reference_pose(const StringName &p_animation);
	void setup_hand_pose_helper(const String &p_side);
	void center_hand_openness();
	void on_hand_openness_changed(double p_value);
	void expand_section_for_bone(const StringName &p_bone);
	void update_selected_bone_ui();
	void sync_bone_controls();
	void on_reset_bone_pressed();
	void on_reset_all_pressed();

	void setup_attachments();
	void clear_attachments();
	bool add_attachment(const String &p_path, const StringName &p_bone, bool p_select);
	void begin_add_attachment();
	void cancel_add_attachment();
	bool handle_object_selected(const String &p_path);
	void remove_selected_attachment();
	void select_attachment_slot(int p_index);
	Ref<CharacterEditorAttachmentSlot> selected_slot() const;
	void sync_selected_object(Node3D *p_object, const String &p_path);
	Array serialize_attachments() const;
	bool load_attachment_pose_data(const Dictionary &p_data);
	void reset_attachment_transforms();
	bool add_serialized_attachment(const Dictionary &p_data);
	void apply_slot_transform(const Ref<CharacterEditorAttachmentSlot> &p_slot, const Dictionary &p_data);
	void on_attachment_visibility_toggled(bool p_visible);
	void clear_selected_aliases();
	void refresh_attachment_ui();
	String unique_slot_name(const String &p_base, int p_ignore) const;

	void on_copy_pressed();
	Dictionary get_pose_data();
	Variant read_existing_thumbnail_rotation() const;
	void on_save_pose_pressed();
	bool save_pose_to_path(const String &p_path);
	void on_load_pose_pressed();
	void on_new_preset_pressed();
	void on_browse_object_pressed();
	void on_object_file_selected(const String &p_path);
	void on_open_preset_pressed();
	void browse_preset_file();
	void on_native_preset_file_selected(bool p_status, const PackedStringArray &p_paths, int p_filter);
	void on_save_preset_as_pressed();
	void on_preset_file_selected(const String &p_path);
	void on_save_preset_file_selected(const String &p_path);
	bool load_pose_from_path(const String &p_path, bool p_update_ui);
	void on_save_image_pressed();
	void image_saved(int p_error, const String &p_path);
	// p_done gets the Error of the capture appended
	void capture_pose_image(const String &p_path, bool p_include_ui, const Callable &p_done);
	void capture_after_frame(const String &p_path, bool p_ui_was_visible, const Callable &p_done);
	void capture_after_draw(const String &p_path, bool p_ui_was_visible, const Callable &p_done);

	// ---- animation packages and imports ----------------------------------------------------------------------------------------------------------------
	void setup_packages();
	Dictionary package_groups();
	String animation_display_name(const StringName &p_clip) const;
	void select_package_group(const StringName &p_group);
	void refresh_package_selection();
	StringName add_package_source(const String &p_path);
	void ensure_group_loaded(const StringName &p_group);
	void ensure_gvhmr_loaded();
	Dictionary gvhmr_humanoid_map() const;
	static StringName clip_name_for_path(const Ref<CharacterAnimationPackage> &p_package, const String &p_path);
	void packages_on_character_changed();
	void load_packages();
	void sort_packages();
	void on_package_menu_action(int p_action);
	void open_package_name_dialog(const String &p_title, const String &p_value);
	void on_package_name_confirmed();
	void create_package(const String &p_name);
	void on_package_delete_confirmed();
	void refresh_groups_and_select(const String &p_group);
	void save_package(const Ref<CharacterAnimationPackage> &p_package);
	Ref<CharacterAnimationPackage> find_package(const String &p_name) const;
	bool is_reserved_package_name(const String &p_name);
	String unique_package_id(const String &p_candidate) const;

	void on_import_character_pressed();
	void on_import_animation_pressed();
	void open_import_dialog(const String &p_title);
	void on_native_import_file_selected(bool p_status, const PackedStringArray &p_paths, int p_filter);
	void on_import_file_selected(const String &p_path);
	void import_file(const String &p_path, const Callable &p_done);
	void import_finished(const Callable &p_done);
	void import_character(const Dictionary &p_result, const String &p_source, const String &p_destination, const Callable &p_done);
	void import_animation(const Dictionary &p_result, const String &p_destination, const Callable &p_done);
	Ref<Animation> retarget_animation_source(const String &p_path);
	void rebuild_custom_clip_library();
	String current_bone_prefix() const;
	static String sanitize_filename(const String &p_name);
	static String globalize_if_resource(const String &p_path);
	// p_then gets the editor's reply appended
	void request_import_asset(const String &p_source, const String &p_destination, const Callable &p_then);
	void poll_import_reply(int64_t p_started, const Callable &p_then);

	// ---- pose library --------------------------------------------------------------------------------------------------------------------------------------
	void setup_library();
	void open_library();
	void close_library();
	void register_saved_pose(const String &p_path);
	void capture_object_preview(const String &p_path);
	void object_preview_captured(int p_error, const String &p_path);
	void setup_live_preview();
	void show_live_preview(const String &p_path);
	void on_preview_gui_input(const Ref<InputEvent> &p_event);
	void rotate_live_preview(double p_pitch, double p_yaw);
	void connect_preview_control(Button *p_button, const StringName &p_action);
	void start_preview_control(const StringName &p_action);
	void stop_preview_control();
	void on_preview_control_timeout();
	void apply_preview_control(const StringName &p_action);
	void zoom_live_preview(double p_factor);
	void update_live_preview_camera();
	// p_done gets the Error appended
	void render_object_preview(const String &p_pose, const String &p_output, const Callable &p_done);
	void preview_first_draw(SubViewport *p_viewport, const String &p_output, const Callable &p_done);
	void preview_second_draw(SubViewport *p_viewport, const String &p_output, const Callable &p_done);
	static String read_object_path(const String &p_pose);
	static Vector3 read_thumbnail_rotation(const String &p_pose);
	static AABB object_bounds(Node3D *p_root);
	void on_library_browse_pressed() { browse_preset_file(); }
	void add_library_pose(const String &p_path);
	static Dictionary read_pose_metadata(const String &p_path);
	void load_persisted_paths();
	void save_library_paths();
	static String preview_path(const String &p_pose);
	static Ref<Texture2D> load_preview(const String &p_pose);
	void generate_missing_previews();
	void generate_next_preview();
	void preview_generated(int p_error, const String &p_path);
	void update_cached_preview(const String &p_path);
	void rebuild_grid(const String &p_query = String());
	void add_card(const Dictionary &p_entry);
	void select_card(const String &p_path);
	void update_card_highlights();
	Dictionary find_entry(const String &p_path) const;
	void load_selected_pose();

	// ---- rig -----------------------------------------------------------------------------------------------------------------------------------------------
	String resolved_custom_kind() const;
	void setup_rig();
	void open_url(const String &p_url);
	void set_reference_stage_active(bool p_active);
	void update_reference_layout(const Vector2 &p_viewport);
	double visible_right_edge(double p_width) const;
	bool is_pointer_over_reference(const Vector2 &p_position) const;
	void on_reference_toggled(bool p_enabled);
	void on_reference_page_changed(int p_direction);
	void on_reference_title_gui_input(const Ref<InputEvent> &p_event);
	void on_reference_resize_gui_input(const Ref<InputEvent> &p_event);
	void clamp_reference_to_viewport(const Vector2 &p_viewport);
	void clamp_reference_position(const Vector2 &p_viewport);
	void update_reference_resize_handle();
	void restore_generated_characters();
	void rig_on_character_loaded();
	bool is_rig_ready() const;
	void populate_rig();
	void build_mapping_rows();
	void on_auto_map_pressed();
	void on_apply_pressed();
	void on_generate_rig_pressed();
	void generate_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output);
	void on_bone_selected_for_rig(const StringName &p_bone);
	void on_joint_axis_changed(double p_value, int p_axis);
	void update_skin_binds();
	void on_reset_joint_pressed();
	void on_save_rig_pressed();
	void save_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output);
	void save_generated_character(const Dictionary &p_info);
	void persist_character(const Dictionary &p_info, const String &p_manifest);
	void update_character_menu();
	void on_character_menu_pressed(int p_action);
	void open_action_modal(const String &p_title, const String &p_message, const String &p_confirm);
	void cancel_action_modal();
	void on_action_modal_confirmed();
	void on_rename_confirmed();
	void reset_generated_rig();
	void remove_character_registration(bool p_delete_files);
	Dictionary mapping_from_selectors() const;
	void save_profile(const String &p_model_path, const Dictionary &p_mapping);
	// custom rig
	void setup_custom_rig();
	void custom_rig_on_character_loaded();
	void on_build_custom_rig_pressed();
	void place_custom_bone(const Vector3 &p_point);
	void custom_rig_click(const Vector2 &p_position);
	void on_custom_bone_set_parent(const String &p_bone);
	void on_custom_bone_renamed(const String &p_new_name, const String &p_old_name);
	void on_custom_bone_position_changed(double p_value, const String &p_bone, int p_axis);
	void on_custom_bone_delete(const String &p_bone);
	void update_finish_button();
	bool custom_bone_has_children(const String &p_bone) const;
	Dictionary find_custom_bone(const String &p_bone) const;
	String next_custom_bone_name();
	void replace_skeleton(Skeleton3D *p_new);
	void rebuild_custom_rig_skeleton();
	void rebuild_custom_bone_list();
	void add_custom_bone_row(const Dictionary &p_entry);
	void select_custom_bone(const String &p_bone);
	void style_custom_bone_row(PanelContainer *p_row, bool p_selected);
	void update_custom_parent_label();
	void on_cancel_custom_rig_pressed();
	void exit_custom_rig_mode();
	// p_done (may be empty) is called once the rig is saved or has failed
	void on_finish_custom_rig_pressed() { finish_custom_rig(Callable()); }
	void finish_custom_rig(const Callable &p_done);
	void weight_custom_rig(const String &p_kind, const Dictionary &p_info, const String &p_source, const String &p_output, const Callable &p_done);

	// ---- MCP and automation --------------------------------------------------------------------------------------------------------------------------------
	static Dictionary automation_options();
	void run_automation_args();
	void automation_pick(const Dictionary &p_options);
	void automation_after_pick(const Dictionary &p_options);
	void automation_captured(int p_error);
	void automation_dump(const String &p_filter);
	bool pick_bone_at(const Vector2 &p_position);
	bool set_camera_angle(const String &p_angle);
	Dictionary build_bone_pose_dump(const String &p_filter) const;
	bool on_mcp_message(const String &p_message, const Array &p_data);
	static void reply(const Dictionary &p_reply);
	static void reply_ok(const Variant &p_result);
	static void reply_error(const String &p_error);
	void reply_status();
	void mcp_character_bounds();
	void mcp_custom_rig_action(const String &p_action, const String &p_bone, const String &p_extra);
	void mcp_click_custom_rig(double p_x, double p_y);
	void mcp_bone_screen_positions();
	void mcp_import_done(int64_t p_before);
	void mcp_retarget_parity(const String &p_glb, const StringName &p_source_clip, const StringName &p_clip, const String &p_manifest);
	void mcp_object_state();
	Dictionary build_penetration_report();
	void mcp_pick_bone(double p_x, double p_y);
	void mcp_pick_now(double p_x, double p_y);
	void mcp_set_bone_rotation(const Array &p_data);
	void mcp_set_object_transform(const Array &p_data);
	void mcp_captured(int p_error, const String &p_path);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _input(const Ref<InputEvent> &p_event) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _process(double p_delta) override;

	// (what the checks and tools read)
	Ref<CharacterAdapter> get_body() const { return body; }
	OptionButton *get_animation_group_picker() const { return animation_group_picker; }
	OptionButton *get_animation_picker() const { return animation_picker; }
	StringName get_current_animation_name() const { return current_animation; }
};

} // namespace godot

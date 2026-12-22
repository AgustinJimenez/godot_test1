#pragma once

// Native port of tests/manual/humans/human_body_lab.gd, the game's character editor: the two base bodies (female, male) with sliders for height, weight, muscle,
// proportions, face and feet, eyes, brows, head hair, skin, beard, body hair and clothes; saved characters; and the command line switches the checks and captures use.
// Drag with the right mouse button to turn the body, the mouse wheel zooms. Capture mode: `-- --capture=<png path>` saves one frame and quits.
//
// The bodies come from MPFB in Blender (docs/blender_workflow.md): one mesh each with blend shapes; a slider only sets how much of a shape to apply.
// The members the checks read by name keep the script's names (with the underscore) as bound properties and methods.
//
// Parts: human_body_lab_start.cpp (bindings, start, arguments), _scene (background, materials, body, face, camera), _hair, _clothes, _ui, _state, _process.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/tab_container.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

namespace godot {

// A node that may be freed with the body it hangs from: kept by id, so a stale one reads as null.
template <class T>
struct LabRef {
	uint64_t id = 0;
	T *get() const { return id != 0 ? Object::cast_to<T>(ObjectDB::get_instance(id)) : nullptr; }
	LabRef &operator=(T *p_node) {
		id = p_node != nullptr ? (uint64_t)p_node->get_instance_id() : 0;
		return *this;
	}
	operator T *() const { return get(); }
	T *operator->() const { return get(); }
};

class HumanBodyLab : public Node3D {
	GDCLASS(HumanBodyLab, Node3D)

	Dictionary tables; // the script's table constants (human_body_lab_tables.inc)

	LabRef<Node3D> body;
	LabRef<MeshInstance3D> mesh, underwear_mesh, eyes_mesh, brows_mesh, lashes_mesh, hair_mesh, body_hair_mesh, fade_old, beard_area_node;
	LabRef<Node3D> tfx_root, env_root, cloth_rig, scalp_debug_node;
	LabRef<MultiMeshInstance3D> follicle_node, beard_follicle_node;
	Ref<ShaderMaterial> cloth_material, head_hair_material, brow_material, lash_material, eye_material, material;

	// hair
	Dictionary hair_style, hair_sliders, hair_defaults, hair_slider_labels; // labels: key -> [Label, base text]
	double slider_label_time = 0.0;
	Color head_hair_color = Color(0.15f, 0.09f, 0.05f);
	LabRef<OptionButton> hair_colour_option;
	double scalp_layer = 1.0, head_hair_density = 1.0;
	bool hair_dirty = false;
	double hair_friction = 0.05, hair_max_swing = 0.4, hair_tip = 0.25, hair_air = 0.15, hair_strand_damp = 0.2, hair_local = 0.3, hair_bend = 0.8, hair_root_stiffness = 0.35;
	bool tressfx = false, tfx_library = false;
	double hair_weight = 1.0, hair_build_ms = 0.0;
	int64_t hair_last_change_ms = -100000;
	bool show_follicles = false, scalp_debug_shown = false, beard_only_change = false, beard_follicles_shown = false, beard_area_shown = false;
	LabRef<VBoxContainer> beard_tab;
	String style_gender = "Male";
	int64_t lod = 0, lod_forced = -1, target_hairs = 170000;
	double strand_scale = 1.0;
	int64_t hair_guard_retry = 0, crowd = 0;
	Array crowd_nodes; // instance ids
	double fade_t = 1.0;
	bool fade_pending = false;
	int64_t lod_switch_to = -1;
	double fade_hold = -1.0;
	int64_t hair_retry = 0, hair_task_id = -1;
	Dictionary hair_task_result;
	uint64_t hair_task_started_us = 0, hair_task_body = 0;
	bool hair_ever_built = false, hair_preview = false, hair_enabled = true;
	int64_t hair_next_build_ms = 0;
	LabRef<Node> sim, hair_sway;
	bool sim_enabled = true, solo = false, solo_root = false;
	Vector3 aim;
	bool use_aim = false;
	String hair_preset_name = "Dapper";
	Dictionary hair_zones;
	String hair_zone_edit, hair_zone_arg, zone_edit_arg;
	LabRef<OptionButton> zone_option;
	LabRef<Button> zone_reset_button;
	LabRef<CheckBox> zone_show_check;
	String styles_dir = "user://hair_styles", pending_saved_style, save_style_arg;
	Dictionary saved_zones;
	LabRef<LineEdit> style_name_edit;
	LabRef<Button> style_delete_button;
	LabRef<OptionButton> hair_preset_option;
	double wind = 0.0, shake_side = 1.0;
	Color tip_color = Color(0.8f, 0.2f, 0.45f);
	double tip_mix = 0.0;
	bool shake_on_capture = false;
	double shine_override = -1.0;
	Color hair_color = Color(0.16f, 0.1f, 0.06f); // brows and lashes
	String mh_hair;
	int64_t settle_override = -1;
	Dictionary sim_overrides;
	double wet = 0.0;
	LabRef<HSlider> wet_slider;
	double hair_grey = 0.0, beard_grey = 0.0, beard_ginger = 0.0, brow_grey = 0.0;
	LabRef<HSlider> hair_grey_slider, beard_grey_slider;

	// body, face, skin, eyes
	Dictionary face_values;
	String face_arg, beard_colour_arg, skin_file;
	Dictionary skin_values, skin_sliders, shape_sliders, rig_cache;
	bool skin_shave_set = false;
	int64_t landmarks_dirty_ms = -1;
	String face_hair_suffix = "_mf";
	double brow_density = 0.8, brow_height_mm = 3.0, brow_thickness = 1.0, lash_length = 1.0, lash_curl = 0.6;
	bool brow_given = false;
	String brow_info, hair_info;
	Dictionary lash_binds;
	Color eye_color = Color(0.32f, 0.2f, 0.1f), eye_color_other = Color(0.25f, 0.45f, 0.7f);
	bool different_eyes = false;
	double iris_deg = 26.0, pupil = 0.38, sclera_tint = 0.0, veins = 0.25;
	LabRef<Control> second_eye_row;
	LabRef<ColorPickerButton> eye_picker;
	String gender = "Male";
	double height = 0.0, weight = 0.0, muscle = 0.0, yaw = 0.3, pitch = 0.0;
	Dictionary feet_lengths;
	LabRef<Label> feet_label;
	Dictionary body_hair; // HumanBodyHair's settings
	int64_t body_hair_dirty_ms = -1;
	double whole_age_arg = -9.0;
	int64_t test_brow_style = -1, random_face_seed = -1, random_character_seed = -1;

	// clothes
	bool cloth_sim = true;
	Array cloth_solvers, cloth_pieces, garment_meshes, garment_materials, clothes_list;
	int64_t cloth_restart_ms = -1;
	String cloth_shape_key, cloth_pending_key, clothes = "villager"; // pending: the shape a scheduled restart is waiting for
	Vector3 sun_dir = Vector3(0.35f, 0.8f, 0.45f);
	Dictionary outfit, cloth_flaws;
	bool bump_debug = false;
	Array bump_checks; // instance ids
	int64_t bump_passes = 12, bump_recompute_ms = -1;
	double bump_range = 0.001;

	// saved characters
	String characters_dir = "user://characters", character_name, load_character_arg, save_character_arg;
	Variant character_zones_pending;
	LabRef<OptionButton> character_option;
	LabRef<LineEdit> character_name_edit;

	// camera, panel, environment
	LabRef<CanvasLayer> ui_layer;
	LabRef<Control> panel;
	LabRef<Camera3D> camera;
	LabRef<Label> readout, fps_label;
	double distance = 3.6, look_y = 0.95, cam_y = 1.0;
	bool face_mode = false, face_hair = false, beard_view = false, feet_view = false;
	double beard_look_dy = -0.03;
	String start_tab, shadows_arg, ssao_arg, skin_tex_path, background = "Forest";
	double wrap_arg = -1.0, sun_gain_arg = -1.0, shadow_dist = 1.2, shadow_bias = 0.05, shadow_normal_bias = 0.05, scalp_arg = -1.0;
	bool real_env = true, bark_baked = false;

	// start-up switches and measurements
	String capture_path, switch_gender_arg, switch_preset;
	int64_t capture_frames = 0, capture_at = 20;
	bool switch_gender_done = false, switch_done = false, hide_panel = false, spin = false;
	int64_t switch_watch_until_ms = 0;
	double spin_time = 0.0, wiggle_time = 0.0, osc_period = 0.0, osc_from = 0.3, osc_to = 0.3, osc_t = 0.0, osc_dur = 0.0, osc_pause = 1.0;
	Vector2 wiggle;
	Ref<RandomNumberGenerator> osc_rng;
	double fps_accum = 0.0, fps_label_fps = 0.0;
	int64_t fps_frames = 0, bench_n = 0, bench_rebuilds = 0;
	double bench_seconds = 0.0, bench_time = 0.0, bench_since = 0.0, bench_spike = 0.0, bench_gpu = 0.0, bench_cpu = 0.0, bench_fps = 0.0;
	bool cloth_legs_arg = false, cloth_overlap_arg = false;
	// the flash log (F8 or --flash-log)
	Ref<FileAccess> flash_log_file;
	PackedFloat32Array flash_prev_small;
	Ref<Image> flash_prev_image;
	int64_t flash_saves = 0;
	bool flash_key_down = false, flash_log_on = false;

	Variant table(const char *p_name) const { return tables[p_name]; }
	bool preset_exists(const String &p_name) const;

	// start
	void load_tables();
	void parse_argument(const String &p_arg);
	// scene
	void build_environment();
	void apply_light_parameters();
	void build_material();
	void set_gender(String p_gender); // by value: it is called with `gender` itself, and a godot-cpp self-assignment empties it
	void update_beard_enabled();
	void set_disabled_deep(Node *p_node, bool p_disabled);
	void load_face_hair();
	Ref<ArrayMesh> face_baked(const Ref<ArrayMesh> &p_source) const;
	void build_generated_brows();
	Dictionary lash_rows();
	void build_generated_lashes();
	void apply_eye_parameters();
	void apply_hair_parameters();
	void apply_face_shapes();
	void set_shape(const StringName &p_name, double p_value);
	void update_camera();
	void update_feet_readout();
	void update_landmarks();
	void rebuild_body_hair();
	void apply_skin_tone();
	// hair
	void update_follicles();
	void update_beard_area();
	void update_scalp_debug();
	void update_beard_follicles();
	void update_scalp_colour();
	void show_slider_value(const StringName &p_key);
	void refresh_zone_ui();
	void fill_hairstyle_dropdown();
	void save_current_style(const String &p_name);
	void apply_wind();
	void sync_hair_colour_option();
	void attach_sim();
	int64_t effective_target() const;
	int64_t lod_for_distance(double p_distance) const;
	void make_crowd();
	void rebuild_hair();
	void frame_solo_hair(const Ref<ArrayMesh> &p_built);
	void finish_hair_task();
	// clothes
	String clothes_name(const String &p_wanted);
	void load_clothes();
	void apply_bump_debug();
	void apply_cloth_flaws();
	void stop_cloth();
	String cloth_key(const Dictionary &p_weights) const;
	// ui
	void build_ui();
	void add_section_label(Control *p_parent, const String &p_text);
	Ref<Theme> panel_theme() const;
	VBoxContainer *add_tab(TabContainer *p_tabs, const String &p_name);
	void add_slider(Control *p_parent, const String &p_text, const Callable &p_callback, double p_start);
	Control *add_color_row(Control *p_parent, const String &p_text, const Color &p_color, const Callable &p_callback);
	void add_range_slider(Control *p_parent, const String &p_text, double p_low, double p_high, double p_value, const Callable &p_callback);
	void add_hair_slider(Control *p_parent, const String &p_text, const StringName &p_key, double p_low, double p_high);
	HSlider *add_value_slider(Control *p_parent, const String &p_text, double p_low, double p_high, double p_value, const Callable &p_callback);
	void add_shape_sliders(Control *p_parent, const Array &p_entries);
	void add_skin_slider(Control *p_parent, const String &p_text, const StringName &p_key, double p_low, double p_high, double p_value);
	// state
	Dictionary character_state() const;
	void apply_character_state(const Dictionary &p_state);
	void fill_character_list();
	// process
	void flash_log_step(double p_delta);
	void make_fps_label();
	void update_fps_label(double p_delta);
	void probe_cloth();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	HumanBodyLab();
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;

	// signal handlers
	void on_background_selected(int64_t p_index);
	void on_gender_button(const String &p_gender);
	void on_lash_length_changed(double p_value);
	void on_lash_curl_changed(double p_value);
	void on_brow_height_changed(double p_value);
	void on_brow_thickness_changed(double p_value);
	void on_brow_style(int64_t p_index);
	void on_brow_density_changed(double p_value);
	void on_hair_color_changed(const Color &p_color);
	void on_height_changed(double p_value);
	void on_weight_changed(double p_value);
	void on_muscle_changed(double p_value);
	void apply();
	void on_tab_changed(int64_t p_index, TabContainer *p_tabs);
	void on_face_toggled(bool p_pressed);
	void on_hair_param(double p_value, const StringName &p_key);
	void on_hair_reset();
	void on_hair_preset(const String &p_name);
	void on_preset_index(int64_t p_index);
	void on_save_style_pressed();
	void on_delete_style();
	void on_zone_selected(int64_t p_index);
	void on_zone_reset();
	void on_zone_show(bool p_on);
	void on_hair_shine_changed(double p_value);
	void on_hair_max_swing_changed(double p_value);
	void on_hair_tip_changed(double p_value);
	void on_hair_air_changed(double p_value);
	void on_hair_strand_damp_changed(double p_value);
	void on_hair_local_changed(double p_value);
	void on_hair_bend_changed(double p_value);
	void on_hair_root_stiffness_changed(double p_value);
	void on_hair_friction_changed(double p_value);
	void on_hair_weight_changed(double p_value);
	void on_head_hair_density_changed(double p_value);
	void on_wind_changed(double p_value);
	void on_shake_pressed();
	void on_new_hair_seed();
	void on_follicles_toggled(bool p_pressed);
	void on_beard_follicles_toggled(bool p_pressed);
	void on_beard_area_toggled(bool p_pressed);
	void on_scalp_debug_toggled(bool p_pressed);
	void on_extras_toggled(bool p_pressed);
	void on_scalp_layer_changed(double p_value);
	void on_beard_style(const Array &p_entry);
	void on_head_hair_color_changed(const Color &p_color);
	void on_colour_selected(int64_t p_index);
	void on_hair_grey_changed(double p_value);
	void on_beard_grey_changed(double p_value);
	void on_beard_ginger_changed(double p_value);
	void on_wet_changed(double p_value);
	void on_body_hair_changed(double p_value, const String &p_key);
	void on_body_hair_length_changed(double p_value);
	void on_cloth_flaw_changed(double p_value, const String &p_key);
	void on_new_flaws();
	void on_cloth_toggled(bool p_on);
	void on_bump_debug_toggled(bool p_on);
	void on_bump_range_changed(double p_value);
	void on_bump_passes_changed(double p_value);
	void on_clothes_selected(int64_t p_index);
	void restart_cloth();
	void on_eye_color_changed(const Color &p_color);
	void on_eye_color_other_changed(const Color &p_color);
	void on_eye_swatch(const Color &p_color);
	void on_different_eyes_toggled(bool p_pressed);
	void on_iris_changed(double p_value);
	void on_pupil_changed(double p_value);
	void on_sclera_changed(double p_value);
	void on_veins_changed(double p_value);
	void on_skin_value(double p_value, const StringName &p_key, Label *p_label, const String &p_text);
	void on_skin_colour(const Color &p_color, const StringName &p_key);
	void on_skin_debug(bool p_on);
	void on_skin_chosen(const String &p_file);
	void on_value_label(double p_value, Label *p_label, const String &p_text);
	void on_face_slider(double p_value, const Array &p_entry, Label *p_label);
	void on_whole_age(double p_value);
	void on_random_face();
	void on_reset_face();
	void on_random_character();
	void save_character(const String &p_name);
	void on_save_pressed();
	void on_save_and_continue();
	void on_character_selected(int64_t p_index);
	void on_delete_character();
	void reload_with_saved(const String &p_name);
	void hair_task_run(const Variant &p_body, const Dictionary &p_params);

	// read and set by name (the checks and captures)
#define LAB_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	LAB_ACCESS(background, String)
	LAB_ACCESS(cloth_sim, bool)
	LAB_ACCESS(garment_meshes, Array)
	LAB_ACCESS(clothes_list, Array)
	LAB_ACCESS(cloth_solvers, Array)
	LAB_ACCESS(cloth_pieces, Array)
	LAB_ACCESS(outfit, Dictionary)
	LAB_ACCESS(clothes, String)
	LAB_ACCESS(height, double)
	LAB_ACCESS(weight, double)
	LAB_ACCESS(muscle, double)
#undef LAB_ACCESS
	Node3D *get_cloth_rig() const { return cloth_rig; }
	MeshInstance3D *get_underwear_mesh() const { return underwear_mesh; }
	void load_clothes_again() { load_clothes(); }
};

} // namespace godot

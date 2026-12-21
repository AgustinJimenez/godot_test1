#pragma once

// Native port of ui/character_creator.gd: the player-facing customization screen (body, hairstyle, facial hair, eyebrows, hair colour, eye colour, skin tone, a
// live preview with the outfit preview and its fit tools), then spawning into the game as that combination. The PlayerProfile autoload stores the choice;
// PlayerBody reads it and swaps to the matching catalog character.
//
// The outfit preview is a temporary debug feature over Quaternius's "Modular Character Outfits - Fantasy" pack: each outfit ships its own rest-pose skeleton,
// and the complete base body is drawn under the clothing so the overlap can be judged.

#include "outfit_fit_editor_native.h"

#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/spin_box.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

#include <vector>

namespace godot {

class CharacterCreator : public Node3D {
	GDCLASS(CharacterCreator, Node3D)

	// One independent choice (hairstyle, facial hair or eyebrows); `indices` maps each dropdown row back to an item, since some are filtered by body.
	struct Slot {
		int kind = 0; // HAIR, BEARD, BROWS
		OptionButton *option = nullptr;
		int64_t index = 0;
		std::vector<int64_t> indices;
		ObjectID preview;
	};

	Camera3D *camera = nullptr;
	Node3D *preview_root = nullptr;
	OptionButton *body_option = nullptr;
	OptionButton *hair_option = nullptr;
	VBoxContainer *facial_hair_row = nullptr;
	OptionButton *facial_hair_option = nullptr;
	VBoxContainer *eyebrows_row = nullptr;
	OptionButton *eyebrows_option = nullptr;
	OptionButton *hair_color_option = nullptr;
	OptionButton *eye_color_option = nullptr;
	OptionButton *skin_tone_option = nullptr;
	OptionButton *outfit_option = nullptr;
	CheckButton *outfit_debug_colors = nullptr;
	CheckButton *outfit_show_clipping = nullptr;
	Button *edit_fit_button = nullptr;
	Button *start_button = nullptr;
	PanelContainer *fit_panel = nullptr;
	CheckButton *fit_show_control_points = nullptr;
	Label *fit_selection = nullptr;
	OptionButton *fit_surface_selector = nullptr;
	OptionButton *fit_component_selector = nullptr;
	CheckButton *fit_isolate_selected = nullptr;
	CheckButton *fit_compare_original = nullptr;
	CheckButton *fit_free_camera = nullptr;
	SpinBox *fit_distance = nullptr;
	HSlider *fit_distance_slider = nullptr;
	Button *fit_reset_distance = nullptr;
	SpinBox *fit_radius = nullptr;
	HSlider *fit_radius_slider = nullptr;
	Button *fit_reset_radius = nullptr;
	SpinBox *fit_auto_clearance = nullptr;
	HSlider *fit_auto_clearance_slider = nullptr;
	Button *fit_reset_auto_clearance = nullptr;
	Button *fit_auto_adjust = nullptr;
	Button *fit_reset_all = nullptr;
	Button *fit_save = nullptr;
	Label *fit_status = nullptr;
	Control *auto_adjust_overlay = nullptr;
	Label *auto_adjust_message = nullptr;

	int64_t body_index = 1;
	String hair_color = "brown";
	String eye_color = "brown";
	String skin_tone = "caramel";
	String outfit_id = "peasant";
	bool debug_colors = true;
	bool show_clipping = true;
	ObjectID preview_body_id;
	ObjectID preview_outfit_id;
	Slot hair_slot;
	Slot facial_hair_slot;
	Slot eyebrows_slot;
	double orbit_yaw = 0.0;
	double orbit_pitch = -0.05;
	double orbit_distance = 0.8;
	Vector3 orbit_target = Vector3(0.0f, 1.65f, 0.0f);
	bool face_focused = true;
	OutfitFitEditor *fit_editor = nullptr;
	Ref<OutfitFitFreeCamera> fit_camera;
	Ref<OutfitFitComparison> fit_comparison;
	bool updating_fit_controls = false;
	Ref<Tween> camera_tween;

	Node3D *preview_body() const { return Object::cast_to<Node3D>(ObjectDB::get_instance(preview_body_id)); }
	Node3D *preview_outfit() const { return Object::cast_to<Node3D>(ObjectDB::get_instance(preview_outfit_id)); }
	MeshInstance3D *base_mesh() const;
	Node *profile() const;
	Slot *slot_of(int p_kind);
	void select_stored_profile();
	void find_slot_index(Slot &p_slot, const String &p_id);
	String slot_id(const Slot &p_slot) const;
	void populate_and_select_slots();
	void rebuild_preview();
	void rebuild_outfit();
	void hide_builtin_eyebrows();
	void apply_eye_color();
	void apply_skin_tone();
	void rebuild_cosmetic(Slot &p_slot);
	void refresh_outfit_debug_preview();
	void focus_camera_on_selected_surface();
	void apply_fit_control_values();
	void refresh_component_selector(const String &p_mesh_key = String(), int64_t p_surface = -1, int64_t p_selected = -1);
	void refresh_surface_selector();
	void sync_surface_selector_to_selection();
	void set_fit_controls_enabled(bool p_enabled);

protected:
	static void _bind_methods();

public:
	CharacterCreator();
	void _ready() override;
	void _process(double p_delta) override;
	void _exit_tree() override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;

	void on_body_selected(int64_t p_index);
	void on_slot_selected(int64_t p_option_index, int p_slot);
	void on_hair_color_selected(int64_t p_index);
	void on_eye_color_selected(int64_t p_index);
	void on_skin_tone_selected(int64_t p_index);
	void on_outfit_selected(int64_t p_index);
	void on_outfit_debug_colors_toggled(bool p_enabled);
	void on_outfit_show_clipping_toggled(bool p_enabled);
	void on_edit_fit_toggled(bool p_enabled);
	void on_fit_show_control_points_toggled(bool p_enabled);
	void on_fit_selection_changed(const String &p_label, double p_distance, double p_radius);
	void on_fit_selection_cleared();
	void on_fit_value_changed(double p_value);
	void on_fit_slider_changed(double p_value, SpinBox *p_input);
	void on_fit_reset_distance();
	void on_fit_reset_radius();
	void on_fit_reset_all();
	void on_fit_auto_clearance_changed(double p_value);
	void on_fit_reset_auto_clearance();
	void on_fit_auto_adjust();
	void auto_adjust_wait();
	void auto_adjust_run();
	void on_fit_surface_selected(int64_t p_index);
	void on_fit_component_selected(int64_t p_index);
	void on_fit_isolate_selected_toggled(bool p_enabled);
	void on_fit_save();
	void on_fit_status_changed(const String &p_message);
	void on_start_pressed();
	void focus_step(const Vector3 &p_position, const Vector3 &p_focus);

	// (read and called by name by the comparison view and the free camera)
	String comparison_body_mesh_name() const;
	void sync_fit_isolation_control();
	void apply_body_debug_material(MeshInstance3D *p_mesh);
	void apply_outfit_materials(Node3D *p_root);
	void update_orbit_camera();
	bool comparison_enabled() const;
	double get_orbit_yaw() const { return orbit_yaw; }
	void set_orbit_yaw(double p_value) { orbit_yaw = p_value; }
	double get_orbit_pitch() const { return orbit_pitch; }
	void set_orbit_pitch(double p_value) { orbit_pitch = p_value; }
	double get_orbit_distance() const { return orbit_distance; }
	void set_orbit_distance(double p_value) { orbit_distance = p_value; }
	Vector3 get_orbit_target() const { return orbit_target; }
	void set_orbit_target(const Vector3 &p_value) { orbit_target = p_value; }
	bool get_face_focused() const { return face_focused; }
	void set_face_focused(bool p_value) { face_focused = p_value; }
	Ref<Tween> get_camera_tween() const { return camera_tween; }
	void set_camera_tween(const Ref<Tween> &p_value) { camera_tween = p_value; }
	Node3D *get_preview_body() const { return preview_body(); }
	Node3D *get_preview_outfit() const { return preview_outfit(); }
	OutfitFitEditor *get_fit_editor() const { return fit_editor; }
	CheckButton *get_outfit_debug_colors() const { return outfit_debug_colors; }
	static Vector3 default_orbit_target() { return Vector3(0.0f, 1.0f, 0.0f); }
	static double default_orbit_distance() { return 3.0; }
};

} // namespace godot

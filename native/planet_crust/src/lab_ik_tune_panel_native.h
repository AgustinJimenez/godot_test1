#pragma once

// The foot-IK tuning lab's panel (it was ik_tune_panel.gd); see the .cpp.

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <map>
#include <vector>

namespace godot {

class LabIkTunePanel : public CanvasLayer {
	GDCLASS(LabIkTunePanel, CanvasLayer)

	int64_t tick = 0, steps_left = 0;
	bool fast = false, dragging = false, record_run = false, playing = false, selftest_started = false;
	Label *readout = nullptr;
	HSlider *slider = nullptr;
	std::vector<HSlider *> knob_sliders;
	std::vector<Label *> knob_labels;
	Button *follow_button = nullptr;
	int64_t pause_at = -1, settle = 0, view_tick = -1, last_rec = -1, seekshot = -1, paused_frames_st = 0, step_presses = 0, paused_frames = 0;
	Dictionary live_frame;
	Array hidden_nodes, modifiers_off, frozen; // (node ids and their former state)
	ColorRect *cover = nullptr;
	Label *cover_label = nullptr;
	double accum = 0.0;
	int64_t play_start_ms = 0, play_last_s = -1;
	int rt_stage = 0, rt_wait = 0;

	bool arg(const char *p_flag) const;
	String arg_value(const char *p_prefix) const; // "" when absent
	int64_t rt_arg(const char *p_prefix, int64_t p_default) const;
	Node3D *lab_player() const;
	Object *lab_session() const;
	String session_detail() const;
	void session_set_detail(const String &p_text) const;

	void build();
	Label *small_label(const String &p_text, double p_width);
	void on_drag_started() { dragging = true; }
	void on_drag_ended(bool p_changed);
	void on_speed(double p_value, Object *p_label);
	void on_knob(double p_value, int64_t p_index);
	void set_knob(const String &p_name, double p_value);
	void refresh_follow_text();
	void on_follow();
	void on_reset();
	void on_toggle();
	void on_forward();
	void on_back();
	void on_restart();
	void on_record();

	void set_paused(bool p_value);
	void cloth_always(bool p_on);
	void apply_seek_speed();
	void freeze_always_nodes(Node *p_node);
	int64_t view() const { return view_tick >= 0 ? view_tick : tick; }
	bool stale() const;
	void navigate(int64_t p_tick);
	void show_view(int64_t p_tick);
	void enter_replay();
	void exit_replay();
	void top_meshes(Node *p_node, std::vector<MeshInstance3D *> &r_out);
	Dictionary snapshot();
	Ref<Material> material_like(const Color &p_color, const Ref<Material> &p_fallback);
	void apply(const Dictionary &p_frame);
	void show_detail(const String &p_text);
	void fast_mode(bool p_on);
	void show_root_cover(const String &p_text);
	void hide_root_cover();
	void go_to(int64_t p_tick);
	void arrive();

	String dump_side() const;
	void dump_ticks();
	void dump_summary();
	void replay_test();

protected:
	static void _bind_methods();

public:
	// What the lab reads each tick; kept across the scene reloads of a seek.
	static double get_orbit_yaw();
	static double get_orbit_pitch();
	static double get_orbit_zoom();
	static int64_t get_follow();
	static bool is_replaying();

	void _ready() override;
	void _physics_process(double p_delta) override;
	void _process(double p_delta) override;
	void _input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot

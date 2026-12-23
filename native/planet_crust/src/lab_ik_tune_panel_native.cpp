// LabIkTunePanel, the foot-IK tuning lab: sliders for the native IK knobs (FootIKV2CoreNative::set_tunable), pause, step one tick forward, scrub to any tick.
// Run: godot --path . res://tests/manual/foot_ik_v2/foot_ik_v2_session.tscn -- --from=4 --to=4 --cam-feet-flip --ik-tune
// A slider takes effect at once (the next tick). Going BACK is a deterministic replay: the scene restarts and runs fast to the tick asked for, with the knobs as
// they are NOW, so "change a value, go back 40 ticks, watch the step again" works. The knob values survive the restart, the stairs walk is scripted and
// repeatable. This file: the panel's widgets, what the buttons do, and the per-frame machinery; lab_ik_tune_replay.cpp: recording, showing and the test hooks.

#include "foot_ik_core_native.h"
#include "lab_ik_tune_state.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;
using namespace godot::ik_tune;

namespace godot {
namespace ik_tune {

namespace {
State *kept = nullptr; // (not a static object: its Godot values must not be destroyed after the engine has shut down)
}

State &state() {
	if (kept == nullptr) {
		kept = new State();
	}
	return *kept;
}

void release_state() {
	delete kept;
	kept = nullptr;
}

const Knob KNOBS[KNOB_COUNT] = {
	{ "TOE_TIP_FWD", "toe tip forward past the toe bone (m)", 0.085, 0.0, 0.12, 0.005 },
	{ "TOE_CAP_DROP", "toe cap underside below the tip point (m)", 0.0, -0.02, 0.03, 0.001 },
	{ "LOOK_MARGIN", "look-ahead clearance margin (m)", 0.05, 0.0, 0.10, 0.005 },
	{ "LZ_MF", "landing zone front margin (m)", 0.05, 0.0, 0.12, 0.005 },
	{ "LZ_RAMP", "landing zone ramp (m)", 0.25, 0.0, 0.6, 0.01 },
	{ "ZONE_RATE", "landing zone max shift per tick (m)", 0.035, 0.005, 0.1, 0.005 },
	{ "SUPPORT_WALK_RATE", "support shift max per tick (m)", 0.03, 0.005, 0.1, 0.005 },
	{ "LAND_ZONE", "landing zone ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0 },
	{ "LOOK_LIFT", "look-ahead lift ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0 },
	{ "TOE_PIVOT", "toe pivot ON (1) / off (0)", 1.0, 0.0, 1.0, 1.0 },
};

} // namespace ik_tune
} // namespace godot

namespace {
const Rect2 PANEL_RECT(0.0, 225.0, 700.0, 385.0); // the panel's area: drags there are for the sliders, not the camera

void draw_spinner(Object *p_spinner) {
	Control *spinner = Object::cast_to<Control>(p_spinner);
	const double turn = (double)Time::get_singleton()->get_ticks_msec() * 0.006;
	spinner->draw_arc(Vector2(), 30.0, turn, turn + 4.4, 32, Color(1.0, 0.9, 0.2), 6.0, true);
}

Object *object_of(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}
} // namespace

void LabIkTunePanel::_bind_methods() {
	ClassDB::bind_static_method("LabIkTunePanel", D_METHOD("get_orbit_yaw"), &LabIkTunePanel::get_orbit_yaw);
	ClassDB::bind_static_method("LabIkTunePanel", D_METHOD("get_orbit_pitch"), &LabIkTunePanel::get_orbit_pitch);
	ClassDB::bind_static_method("LabIkTunePanel", D_METHOD("get_orbit_zoom"), &LabIkTunePanel::get_orbit_zoom);
	ClassDB::bind_static_method("LabIkTunePanel", D_METHOD("get_follow"), &LabIkTunePanel::get_follow);
	ClassDB::bind_static_method("LabIkTunePanel", D_METHOD("is_replaying"), &LabIkTunePanel::is_replaying);
}

double LabIkTunePanel::get_orbit_yaw() { return state().orbit_yaw; }
double LabIkTunePanel::get_orbit_pitch() { return state().orbit_pitch; }
double LabIkTunePanel::get_orbit_zoom() { return state().orbit_zoom; }
int64_t LabIkTunePanel::get_follow() { return state().follow; }
bool LabIkTunePanel::is_replaying() { return state().replaying; }

bool LabIkTunePanel::arg(const char *p_flag) const {
	return OS::get_singleton()->get_cmdline_user_args().has(p_flag);
}

String LabIkTunePanel::arg_value(const char *p_prefix) const {
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a.begins_with(p_prefix)) {
			return a.get_slice("=", 1);
		}
	}
	return String();
}

int64_t LabIkTunePanel::rt_arg(const char *p_prefix, int64_t p_default) const {
	const String value = arg_value(p_prefix);
	return value.is_empty() ? p_default : value.to_int();
}

void LabIkTunePanel::_ready() {
	State &shared = state();
	set_layer(101);
	shared.is_paused = false;
	set_process_mode(Node::PROCESS_MODE_ALWAYS);
	for (const Knob &knob : KNOBS) {
		if (shared.values.has(knob.name)) {
			FootIKV2CoreNative::set_tunable(knob.name, shared.values[knob.name]);
		}
	}
	build();
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	get_viewport()->set_disable_3d(false);
	if (shared.target_tick > 0) {
		fast_mode(true);
		set_paused(false);
	} else if (!arg("--ik-tune-run") && shared.paused_at_end) { // (--ik-tune-run: a headless check, run to the end of the walk)
		pause_at = 60; // (not earlier: the character is still dropping onto the floor and the cloth of the clothes settling until about tick 42)
	}
}

Label *LabIkTunePanel::small_label(const String &p_text, double p_width) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_custom_minimum_size(Vector2(p_width, 0.0));
	label->add_theme_font_size_override("font_size", 12);
	return label;
}

void LabIkTunePanel::build() {
	State &shared = state();
	const String follow_arg = arg_value("--ik-tune-follow="); // (test hook: =1|2 starts on a foot)
	if (!follow_arg.is_empty()) {
		shared.follow = follow_arg.to_int();
	}
	cover = memnew(ColorRect); // (hides the picture while the lab replays to the tick asked for, so that it does not look like it is playing by itself)
	cover->set_color(Color(0.05, 0.06, 0.08, 1.0));
	cover->set_anchors_preset(Control::PRESET_FULL_RECT);
	cover->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	cover->set_visible(false);
	add_child(cover);
	cover_label = memnew(Label);
	cover_label->set_position(Vector2(700.0, 450.0));
	cover_label->add_theme_font_size_override("font_size", 28);
	cover->add_child(cover_label);
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_position(Vector2(8.0, 230.0)); // (under the lab's overlay text)
	panel->set_modulate(Color(1, 1, 1, 0.93));
	add_child(panel);
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_custom_minimum_size(Vector2(430.0, 0.0));
	panel->add_child(box);
	readout = memnew(Label);
	box->add_child(readout);
	slider = memnew(HSlider);
	slider->set_min(MIN_TICK);
	slider->set_max(shared.total_ticks);
	slider->set_step(1);
	slider->connect("drag_started", callable_mp(this, &LabIkTunePanel::on_drag_started));
	slider->connect("drag_ended", callable_mp(this, &LabIkTunePanel::on_drag_ended));
	box->add_child(slider);
	HBoxContainer *row = memnew(HBoxContainer);
	box->add_child(row);
	const auto button = [this, row](const String &p_text, const Callable &p_pressed) {
		Button *made = memnew(Button);
		made->set_text(p_text);
		made->connect("pressed", p_pressed);
		made->set_focus_mode(Control::FOCUS_NONE);
		row->add_child(made);
		return made;
	};
	button("Pause / Play", callable_mp(this, &LabIkTunePanel::on_toggle));
	button("Tick -1", callable_mp(this, &LabIkTunePanel::on_back));
	button("Tick +1", callable_mp(this, &LabIkTunePanel::on_forward));
	button("Restart", callable_mp(this, &LabIkTunePanel::on_restart));
	button("Reset knobs", callable_mp(this, &LabIkTunePanel::on_reset));
	follow_button = button("", callable_mp(this, &LabIkTunePanel::on_follow));
	refresh_follow_text();
	button("Record to end", callable_mp(this, &LabIkTunePanel::on_record));
	HBoxContainer *speed_line = memnew(HBoxContainer);
	speed_line->add_child(small_label("slow motion: 1/x of real time (24 = the videos)", 250.0));
	HSlider *speed_slider = memnew(HSlider);
	speed_slider->set_min(1.0);
	speed_slider->set_max(48.0);
	speed_slider->set_step(1.0);
	speed_slider->set_value(shared.slow);
	speed_slider->set_custom_minimum_size(Vector2(120.0, 0.0));
	speed_slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	speed_slider->set_focus_mode(Control::FOCUS_NONE);
	Label *speed_value = small_label(vformat("1/%d", (int64_t)shared.slow), 50.0);
	speed_slider->connect("value_changed", callable_mp(this, &LabIkTunePanel::on_speed).bind(speed_value));
	speed_line->add_child(speed_slider);
	speed_line->add_child(speed_value);
	box->add_child(speed_line);
	for (int index = 0; index < KNOB_COUNT; ++index) {
		const Knob &knob = KNOBS[index];
		HBoxContainer *line = memnew(HBoxContainer);
		line->add_child(small_label(knob.label, 250.0));
		HSlider *knob_slider = memnew(HSlider);
		knob_slider->set_min(knob.min);
		knob_slider->set_max(knob.max);
		knob_slider->set_step(knob.step);
		knob_slider->set_value(shared.values.get(knob.name, knob.initial));
		knob_slider->set_custom_minimum_size(Vector2(120.0, 0.0));
		knob_slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		knob_slider->set_focus_mode(Control::FOCUS_NONE);
		knob_slider->connect("value_changed", callable_mp(this, &LabIkTunePanel::on_knob).bind((int64_t)index));
		line->add_child(knob_slider);
		Label *value_label = small_label(vformat("%.3f", knob_slider->get_value()), 50.0);
		line->add_child(value_label);
		box->add_child(line);
		knob_sliders.push_back(knob_slider);
		knob_labels.push_back(value_label);
	}
}

void LabIkTunePanel::on_drag_ended(bool p_changed) {
	dragging = false;
	if (p_changed) {
		navigate((int64_t)slider->get_value());
	}
}

void LabIkTunePanel::on_speed(double p_value, Object *p_label) {
	State &shared = state();
	shared.slow = p_value;
	Object::cast_to<Label>(p_label)->set_text(vformat("1/%d", (int64_t)p_value));
	if (playing && shared.is_paused && shared.slow <= 1.0) {
		set_paused(false);
	} else if (playing && !shared.is_paused && shared.slow > 1.0 && !fast) {
		steps_left = 1;
	}
}

void LabIkTunePanel::on_knob(double p_value, int64_t p_index) {
	State &shared = state();
	shared.values[KNOBS[p_index].name] = p_value;
	shared.rec.clear(); // (another value, another walk: the recorded ticks no longer show what the lab would do)
	FootIKV2CoreNative::set_tunable(KNOBS[p_index].name, p_value);
	knob_labels[p_index]->set_text(vformat("%.3f", p_value));
}

void LabIkTunePanel::set_knob(const String &p_name, double p_value) {
	for (int index = 0; index < KNOB_COUNT; ++index) {
		if (p_name == KNOBS[index].name) {
			on_knob(p_value, index);
		}
	}
}

void LabIkTunePanel::refresh_follow_text() {
	const char *names[] = { "both feet", "LEFT foot", "RIGHT foot" };
	follow_button->set_text(String("Camera: ") + names[state().follow]);
}

void LabIkTunePanel::on_follow() {
	state().follow = (state().follow + 1) % 3;
	refresh_follow_text();
}

void LabIkTunePanel::on_reset() {
	State &shared = state();
	shared.values.clear();
	shared.rec.clear();
	FootIKV2CoreNative::clear_tunables();
	for (int index = 0; index < KNOB_COUNT; ++index) {
		knob_sliders[index]->set_value_no_signal(KNOBS[index].initial);
		knob_labels[index]->set_text(vformat("%.3f", KNOBS[index].initial));
	}
}

void LabIkTunePanel::set_paused(bool p_value) {
	state().is_paused = p_value;
	apply_seek_speed();
	get_tree()->set_pause(p_value);
	if (p_value) { // (the animation player of the character is PROCESS_MODE_ALWAYS, for the debug menu's preview: left alone it kept playing while the cloth froze)
		freeze_always_nodes(get_parent());
	} else {
		for (int i = 0; i < frozen.size(); ++i) {
			Node *node = Object::cast_to<Node>(object_of((uint64_t)(int64_t)frozen[i]));
			if (node != nullptr) {
				node->set_process_mode(Node::PROCESS_MODE_ALWAYS);
			}
		}
		frozen.clear();
	}
}

void LabIkTunePanel::cloth_always(bool p_on) {
	const TypedArray<Node> solvers = get_tree()->get_root()->find_children("*", "GPUClothSolver", true, false);
	for (int i = 0; i < solvers.size(); ++i) {
		Object::cast_to<Node>((Object *)solvers[i])->set_process_mode(p_on ? Node::PROCESS_MODE_ALWAYS : Node::PROCESS_MODE_PAUSABLE);
	}
}

void LabIkTunePanel::apply_seek_speed() {
	const int boost = (fast && !state().is_paused && tick < state().target_tick - SEEK_TAIL) ? SEEK_BOOST : 1;
	Engine *engine = Engine::get_singleton();
	if (engine->get_physics_ticks_per_second() != 60 * boost) {
		engine->set_physics_ticks_per_second(60 * boost);
	}
	engine->set_time_scale((double)boost);
}

void LabIkTunePanel::freeze_always_nodes(Node *p_node) {
	if (p_node != this && p_node->get_process_mode() == Node::PROCESS_MODE_ALWAYS) {
		p_node->set_process_mode(Node::PROCESS_MODE_PAUSABLE);
		frozen.append((int64_t)p_node->get_instance_id());
	}
	for (int i = 0; i < p_node->get_child_count(); ++i) {
		freeze_always_nodes(p_node->get_child(i));
	}
}

bool LabIkTunePanel::stale() const { // the view shows a recording that a knob change has since deleted
	return view_tick >= 0 && !state().rec.has(view_tick);
}

void LabIkTunePanel::on_toggle() {
	if (playing) {
		playing = false;
		steps_left = 0;
		set_paused(true);
	} else if (stale()) {
		state().after_seek = "play";
		go_to(view_tick);
	} else {
		playing = true;
		accum = state().slow / 60.0; // (the first tick at once)
		if (state().slow <= 1.0 && view_tick < 0) {
			set_paused(false);
		}
	}
}

void LabIkTunePanel::on_forward() {
	if (stale()) {
		state().after_seek = "step";
		go_to(view_tick);
	} else if (view_tick >= 0) {
		navigate(view_tick + 1);
	} else {
		steps_left = 1;
		set_paused(false);
	}
}

void LabIkTunePanel::on_back() {
	navigate(std::max<int64_t>(view() - 1, MIN_TICK));
}

void LabIkTunePanel::on_restart() {
	navigate(MIN_TICK);
}

void LabIkTunePanel::on_record() { // run the live scene on to the end of the walk, one tick per frame, recording every tick
	if (view_tick >= 0) {
		exit_replay();
	}
	show_root_cover("recording ...");
	playing = false;
	state().target_tick = state().total_ticks;
	record_run = true;
	fast_mode(true);
}

void LabIkTunePanel::fast_mode(bool p_on) { // while the lab runs to a tick the window is covered: nothing needs drawing
	get_viewport()->set_disable_3d(p_on);
	fast = p_on || fast;
}

// The last picture stays on screen (dimmed, a spinner on top, every click blocked) while the scene reloads and runs to the tick: no black screen. The cover
// lives under the root window, so it survives the reload.
void LabIkTunePanel::show_root_cover(const String &p_text) {
	State &shared = state();
	const Ref<ImageTexture> frame = ImageTexture::create_from_image(get_viewport()->get_texture()->get_image());
	if (object_of(shared.cover_id) == nullptr) {
		CanvasLayer *root_cover = memnew(CanvasLayer);
		root_cover->set_layer(200); // (above the panel and the HUD)
		root_cover->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		TextureRect *picture = memnew(TextureRect);
		picture->set_anchors_preset(Control::PRESET_FULL_RECT);
		picture->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		picture->set_stretch_mode(TextureRect::STRETCH_SCALE);
		picture->set_modulate(Color(0.55, 0.55, 0.6, 1.0));
		picture->set_mouse_filter(Control::MOUSE_FILTER_STOP); // (blocks every click and drag while it is up)
		root_cover->add_child(picture);
		Label *label = memnew(Label);
		label->add_theme_font_size_override("font_size", 26);
		label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
		label->add_theme_constant_override("outline_size", 8);
		label->set_anchors_preset(Control::PRESET_CENTER);
		label->set_position(Vector2(-120.0, 60.0));
		root_cover->add_child(label);
		Control *spinner = memnew(Control);
		spinner->set_anchors_preset(Control::PRESET_CENTER);
		spinner->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		spinner->connect("draw", callable_mp_static(&draw_spinner).bind(spinner));
		root_cover->add_child(spinner);
		Timer *timer = memnew(Timer); // (redraws the spinner)
		timer->set_wait_time(0.03);
		timer->set_autostart(true);
		timer->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		timer->connect("timeout", Callable(spinner, "queue_redraw"));
		root_cover->add_child(timer);
		get_tree()->get_root()->add_child(root_cover);
		shared.cover_id = root_cover->get_instance_id();
		shared.cover_label_id = label->get_instance_id();
		shared.cover_picture_id = picture->get_instance_id();
	}
	Object::cast_to<TextureRect>(object_of(shared.cover_picture_id))->set_texture(frame);
	Object::cast_to<CanvasLayer>(object_of(shared.cover_id))->set_visible(true);
	Object::cast_to<Label>(object_of(shared.cover_label_id))->set_text(p_text);
}

void LabIkTunePanel::hide_root_cover() {
	CanvasLayer *root_cover = Object::cast_to<CanvasLayer>(object_of(state().cover_id));
	if (root_cover != nullptr) {
		root_cover->set_visible(false);
	}
}

// Restart the scene and run it fast to `tick` (the knobs as set now), then pause there.
void LabIkTunePanel::go_to(int64_t p_tick) {
	State &shared = state();
	show_root_cover(vformat("going to tick %d ...", std::max<int64_t>(p_tick, MIN_TICK)));
	shared.goto_started_ms = Time::get_singleton()->get_ticks_msec();
	if (view_tick >= 0 && p_tick > tick) {
		exit_replay(); // (running on from the live frame)
	}
	if (p_tick <= tick) {
		shared.target_tick = std::max<int64_t>(p_tick, MIN_TICK); // (tick 0 is the first tick of the new scene: paused right there, not at the start-up pause of tick 60)
		shared.paused_at_end = true;
		set_paused(false);
		get_tree()->reload_current_scene();
	} else { // forward: run on, no restart needed
		shared.target_tick = p_tick;
		fast_mode(true);
		set_paused(false);
	}
}

void LabIkTunePanel::_physics_process(double p_delta) { // (runs last in the tick: the panel is the last node of the scene)
	State &shared = state();
	const String shot = arg_value("--ik-tune-shot="); // (save the picture at tick 40 and quit, to see what the lab shows)
	if (!shot.is_empty()) {
		if (tick == 0) {
			set_paused(false);
		}
		if (tick == 30 && arg("--ik-tune-drag")) {
			Ref<InputEventMouseMotion> drag; // (a left-button drag of 250 px to the right: the camera must orbit)
			drag.instantiate();
			drag->set_position(Vector2(900.0, 500.0));
			drag->set_relative(Vector2(250.0, 0.0));
			drag->set_button_mask(MouseButtonMask::MOUSE_BUTTON_MASK_LEFT);
			Input::get_singleton()->parse_input_event(drag);
		}
		if (tick == 40 && !shared.is_paused) {
			get_viewport()->get_texture()->get_image()->save_png(shot);
			get_tree()->quit();
		}
	}
	if (!is_inside_tree()) { // (the panel of a scene that was just replaced by a scrub)
		return;
	}
	if (arg("--ik-tune-selftest")) { // (headless check of the pause / scrub machinery)
		const bool zero = arg("--ik-tune-selftest-zero");
		const bool deep = arg("--ik-tune-selftest-deep");
		if (tick == 0 && shared.target_tick < 0 && !selftest_started) {
			selftest_started = true;
			set_paused(false);
		}
		if (tick == (deep ? 200 : 100) && !shared.selftest_back) {
			shared.selftest_back = true;
			set_knob("TOE_TIP_FWD", 0.08);
			UtilityFunctions::print("IK_TUNE_SELFTEST at 100, going back to 40");
			go_to(zero ? 0 : (deep ? 120 : 40));
		}
		if (tick == (zero ? 1 : (deep ? 120 : 40)) && shared.is_paused && !record_run && (double)shared.values.get("TOE_TIP_FWD", 0.0) == 0.08) {
			UtilityFunctions::print("IK_TUNE_SELFTEST arrived at tick ", tick, " z ", lab_player()->get_global_position().z, " paused, knob kept: ", shared.values["TOE_TIP_FWD"]);
			if (seekshot < 0) {
				get_tree()->quit();
			}
		}
	}
	if (!is_inside_tree()) {
		return;
	}
	if (!shared.is_paused) {
		++tick;
		if (tick % 30 == 0 && arg("--ik-tune-log")) {
			const Vector3 at = lab_player()->get_global_position();
			UtilityFunctions::print("IK_TUNE_LOG tick ", tick, " z ", Math::snapped((double)at.z, 0.01), " y ", Math::snapped((double)at.y, 0.01));
		}
	}
	if (pause_at >= 0 && tick >= pause_at) {
		pause_at = -1;
		if (!arg("--ik-tune-selftest")) {
			playing = false;
			set_paused(true);
		}
	}
	const bool finished = get_parent()->get("_finished") == Variant(true);
	if ((finished || lab_player()->get_global_position().z < TOP_EDGE_Z) && !shared.is_paused) { // (the lab's walk is over: pause at its end, that is the run's length)
		shared.total_ticks = tick;
		slider->set_max(tick);
		UtilityFunctions::print("IK_TUNE_END at tick ", tick);
		hide_root_cover();
		record_run = false;
		get_viewport()->set_disable_3d(false);
		if (arg("--ik-tune-run")) {
			get_tree()->quit();
		}
		playing = false;
		steps_left = 0;
		set_paused(true);
		fast = false;
		shared.target_tick = -1;
	} else if (tick > shared.total_ticks) {
		shared.total_ticks = tick;
		slider->set_max(tick);
	}
	if (fast) {
		apply_seek_speed();
	}
	if (fast && !record_run && tick >= shared.target_tick - REC_PAD) {
		record_run = true; // (the last ticks of the seek: one per frame, each one recorded, see _process)
		steps_left = 0;
		set_paused(true);
	}
	if (steps_left > 0 && !shared.is_paused) {
		--steps_left;
		if (steps_left == 0) {
			set_paused(true);
		}
	}
}

void LabIkTunePanel::arrive() { // the seek reached its tick (every tick since REC_PAD ticks before it is recorded)
	State &shared = state();
	fast = false;
	record_run = false;
	shared.target_tick = -1;
	playing = false;
	set_paused(true);
	get_viewport()->set_disable_3d(false);
	if (shared.goto_started_ms > 0) {
		UtilityFunctions::print("IK_TUNE_SEEK reached tick ", tick, " in ", (int64_t)Time::get_singleton()->get_ticks_msec() - shared.goto_started_ms, " ms");
		seekshot = 40 + SETTLE_FRAMES;
		settle = SETTLE_FRAMES;
		cloth_always(true);
		shared.goto_started_ms = 0;
	} else {
		hide_root_cover();
	}
	const String action = shared.after_seek;
	shared.after_seek = "";
	if (action == "play") {
		on_toggle();
	} else if (action == "step") {
		on_forward();
	}
}

void LabIkTunePanel::_process(double p_delta) {
	State &shared = state();
	replay_test();
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	if (settle > 0) {
		--settle;
		if (settle == 0 || !shared.is_paused) {
			settle = 0;
			cloth_always(false);
			hide_root_cover();
		}
	}
	const String seek_path = arg_value("--ik-tune-seekshot="); // (after a scrub arrived and some frames passed, save the picture and quit)
	if (!seek_path.is_empty() && seekshot > 0) {
		--seekshot;
		if (seekshot == 0) {
			get_viewport()->get_texture()->get_image()->save_png(seek_path);
			get_tree()->quit();
		}
	}
	if (arg("--ik-tune-steptest") && shared.is_paused && paused_frames_st >= 0) { // (presses Tick +1 five times, 30 frames apart, and logs the tick and the player's z after each)
		++paused_frames_st;
		if (paused_frames_st % 30 == 0 && step_presses < 5) {
			++step_presses;
			UtilityFunctions::print("IK_TUNE_STEP before press ", step_presses, " tick ", tick, " z ", lab_player()->get_global_position().z, " t ", (int64_t)Time::get_singleton()->get_ticks_msec());
			on_forward();
		} else if (step_presses == 5 && paused_frames_st % 30 == 15) {
			UtilityFunctions::print("IK_TUNE_STEP final tick ", tick, " z ", lab_player()->get_global_position().z);
			get_tree()->quit();
		}
	}
	if (playing && view_tick >= 0 && !fast) { // (playing through the recorded ticks, same speed)
		accum += p_delta;
		if (accum >= std::max(shared.slow, 1.0) / 60.0) {
			accum = 0.0;
			navigate(view_tick + 1);
			if (view_tick < 0 && shared.slow <= 1.0) { // (reached the live frame at full speed: carry on live)
				set_paused(false);
			}
		}
	}
	if (playing && shared.slow > 1.0 && shared.is_paused && !fast && view_tick < 0) { // (slow motion: one game tick every slow/60 s of real time)
		accum += p_delta;
		if (accum >= shared.slow / 60.0) {
			accum = 0.0;
			steps_left = 1;
			set_paused(false);
		}
	}
	const String play_dir = arg_value("--ik-tune-play="); // (a user's session in a test: press Play once paused, log every wall second, a picture every 4 s, quit after 70 s)
	if (!play_dir.is_empty()) {
		const double elapsed = play_start_ms > 0 ? (double)((int64_t)Time::get_singleton()->get_ticks_msec() - play_start_ms) / 1000.0 : 0.0;
		if (shared.is_paused && play_start_ms == 0) {
			play_start_ms = Time::get_singleton()->get_ticks_msec();
			on_toggle();
		} else if (play_start_ms > 0 && (int64_t)elapsed != play_last_s) {
			play_last_s = (int64_t)elapsed;
			const Vector3 at = lab_player()->get_global_position();
			Object *body = lab_player()->get("body");
			AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
			UtilityFunctions::print(vformat("IK_TUNE_PLAY wall %ds tick %d z %.2f y %.2f fps %d anim %.3f paused %s", play_last_s, tick, (double)at.z, (double)at.y,
					(int64_t)Engine::get_singleton()->get_frames_per_second(), anim->get_current_animation_position(), shared.is_paused));
			if (play_last_s % 4 == 0) {
				get_viewport()->get_texture()->get_image()->save_png(vformat("%s/play_%02d.png", play_dir, play_last_s));
			}
			if (play_last_s >= 70) {
				get_tree()->quit();
			}
		}
	}
	if (shared.is_paused && get_parent()->has_method("_update_side_cam")) {
		Node *lab = get_parent();
		if (view_tick < 0 && tick != last_rec && tick >= 1 && (!fast || record_run)) { // (a tick has just been played: record how it looks)
			last_rec = tick;
			lab->call("_update_toe_spheres"); // (the markers of this very tick: the lab's own _process is paused between the ticks)
			lab->call("_update_side_cam");
			shared.rec[tick] = snapshot();
		} else {
			lab->call("_update_side_cam"); // (the lab's own _process is paused: keep the feet camera and its numbers following the mouse)
		}
		if (view_tick >= 0 && shared.rec.has(view_tick)) {
			session_set_detail(((Dictionary)shared.rec[view_tick])["detail"]);
		}
		show_detail(session_detail());
	}
	if (record_run && shared.is_paused) {
		if (tick >= shared.target_tick) {
			arrive();
		} else {
			steps_left = 1;
			set_paused(false);
		}
	}
	const String pause_path = arg_value("--ik-tune-pshot="); // (save the picture a second after the lab paused at its start, and quit)
	if (!pause_path.is_empty() && shared.is_paused) {
		++paused_frames;
		if (paused_frames == 1 || paused_frames == 40) {
			Object *body = lab_player()->get("body");
			AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
			UtilityFunctions::print("IK_TUNE_PAUSE_PROBE paused frame ", paused_frames, " physics frames ", (int64_t)Engine::get_singleton()->get_physics_frames(), " anim pos ",
					anim->get_current_animation_position(), " hips z ", lab_player()->get_global_position().z);
		}
		if (paused_frames == 20 && arg("--ik-tune-drag")) {
			Ref<InputEventMouseMotion> drag;
			drag.instantiate();
			drag->set_position(Vector2(900.0, 500.0));
			drag->set_relative(Vector2(120.0, 0.0));
			drag->set_button_mask(MouseButtonMask::MOUSE_BUTTON_MASK_LEFT);
			Input::get_singleton()->parse_input_event(drag);
		}
		if (paused_frames == 40) {
			get_viewport()->get_texture()->get_image()->save_png(pause_path);
			get_tree()->quit();
		}
	}
	if (!dragging) {
		slider->set_value_no_signal(view());
	}
	cover->set_visible(false); // (the picture is hidden by the root cover now, see show_root_cover)
	cover_label->set_text(vformat("going to tick %d ...  (%d)", shared.target_tick, tick));
	readout->set_text(vformat("tick %d / %d   %s%s%s", view(), shared.total_ticks, playing ? vformat("playing 1/%d", (int64_t)shared.slow) : String("PAUSED"),
			fast ? vformat("   (running to tick %d)", shared.target_tick) : String(), view_tick >= 0 ? "   RECORDED (clothes hidden)" : ""));
}

// Drag with the left or right button outside the panel to orbit the feet, wheel to zoom (here, not in the lab: the lab is paused with the tree, the panel is not).
void LabIkTunePanel::_input(const Ref<InputEvent> &p_event) {
	State &shared = state();
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMouseButton> click = p_event;
	if (motion.is_valid() && (motion->get_button_mask() & (MouseButtonMask::MOUSE_BUTTON_MASK_LEFT | MouseButtonMask::MOUSE_BUTTON_MASK_RIGHT)) != 0 && !PANEL_RECT.has_point(motion->get_position())) {
		shared.orbit_yaw -= motion->get_relative().x * 0.003;
		shared.orbit_pitch = Math::clamp(shared.orbit_pitch + motion->get_relative().y * 0.003, -1.2, 1.2);
	} else if (click.is_valid() && click->is_pressed() && !PANEL_RECT.has_point(click->get_position())) {
		if (click->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_UP) {
			shared.orbit_zoom = Math::clamp(shared.orbit_zoom * 0.9, 0.3, 4.0);
		} else if (click->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_DOWN) {
			shared.orbit_zoom = Math::clamp(shared.orbit_zoom * 1.1, 0.3, 4.0);
		}
	}
}

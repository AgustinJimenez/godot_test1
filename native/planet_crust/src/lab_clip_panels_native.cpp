#include "lab_clip_panels_native.h"

#include "gvhmr_pack_native.h"
#include "lab_clip_layers_native.h"
#include "lab_script.h"
#include "procedural_walk_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/project_settings.hpp>

#include <algorithm>
#include <iterator>

using namespace godot;

namespace {
const Color TITLE = Color(0.611765, 0.894118, 0.858824);

VBoxContainer *panel_rows(PanelContainer *p_panel, const Ref<StyleBoxFlat> &p_style, int p_width) {
	p_panel->set_custom_minimum_size(Vector2(p_width, 0));
	p_panel->add_theme_stylebox_override("panel", p_style);
	VBoxContainer *rows = memnew(VBoxContainer);
	rows->add_theme_constant_override("separation", 6);
	p_panel->add_child(rows);
	return rows;
}

HBoxContainer *panel_header(Node *p_rows, const String &p_title, const Color &p_color) {
	HBoxContainer *header = memnew(HBoxContainer);
	p_rows->add_child(header);
	Label *title = memnew(Label);
	title->set_text(p_title);
	title->add_theme_color_override("font_color", p_color);
	title->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	header->add_child(title);
	return header;
}

Button *panel_button(Node *p_row, const String &p_text, const Callable &p_pressed) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->connect("pressed", p_pressed);
	p_row->add_child(button);
	return button;
}

Label *small_label(Node *p_rows, int p_size) {
	Label *label = memnew(Label);
	label->add_theme_font_size_override("font_size", p_size);
	p_rows->add_child(label);
	return label;
}
} // namespace

ClipSliderRow godot::clip_slider_row(Node *p_rows, const String &p_caption, double p_low, double p_high, double p_step, int p_caption_width, int p_value_width) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_rows->add_child(row);
	Label *caption = memnew(Label);
	caption->set_text(p_caption);
	caption->set_custom_minimum_size(Vector2(p_caption_width, 0));
	row->add_child(caption);
	ClipSliderRow made;
	made.slider = memnew(HSlider);
	made.slider->set_min(p_low);
	made.slider->set_max(p_high);
	made.slider->set_step(p_step);
	made.slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	made.slider->set_scrollable(false);
	row->add_child(made.slider);
	made.value = memnew(Label);
	made.value->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	made.value->set_custom_minimum_size(Vector2(p_value_width, 0));
	row->add_child(made.value);
	return made;
}

// ---- the variation of an idle or a walk

void ClipVariationPanel::build(const Ref<StyleBoxFlat> &p_style, bool p_walking) {
	controls = p_walking ? std::vector<Control>{
		{ "arm", "Arm swing", 0, 5, 0.1, 2.0, "%.1f°" },
		{ "spread", "Swing variation", 0, 40, 1, 20, "±%d%%" },
		{ "torso", "Torso turn", 0, 4, 0.1, 1.5, "%.1f°" },
		{ "head_sway", "Head sway", 0, 5, 0.1, 1.4, "%.1f°" },
		{ "turn", "Glance angle", 0, 25, 1, 10, "%.0f°" },
		{ "interval", "Glance interval", 4, 24, 1, 10, "%.0f s" },
	} : std::vector<Control>{
		{ "normal", "Breath length", 2.5, 6.0, 0.1, 4.1, "%.1f s" },
		{ "spread", "Timing variation", 0.0, 1.5, 0.1, 0.5, "±%.1f s" },
		{ "deep", "Deep breath", 3.5, 8.0, 0.1, 5.6, "%.1f s" },
		{ "depth", "Deep chest lift", 1.0, 3.5, 0.1, 2.2, "%.1f×" },
		{ "deep_gap", "Deep interval", 2, 12, 1, 4, "%d–%d" },
		{ "turn", "Head turn", 0, 20, 0.5, 5.0, "%.1f°" },
		{ "turn_gap", "Turn interval", 2, 12, 1, 4, "%d–%d" },
		{ "head_sway", "Head sway", 0, 5, 0.1, 2.0, "%.1f°" },
		{ "arm_swing", "Arm swing", 0, 2, 0.1, 1.0, "%.1f°" },
		{ "sway", "Body sway", 0, 2.5, 0.1, 1.1, "%.1f°" },
		{ "chance", "Sway chance", 0, 100, 5, 60, "%d%%" },
		{ "glance", "Gesture blend", 0, 100, 5, 80, "%d%%" },
	};
	set_position(Vector2(20, 144));
	VBoxContainer *column = panel_rows(this, p_style, 404);
	HBoxContainer *header = panel_header(column, p_walking ? "Walk tuning" : "Idle tuning", TITLE);
	glance_button = panel_button(header, p_walking ? "Glance now" : "Look over shoulder", lab_call(this, [this](const Variant &) { glance_requested(); }));
	panel_button(header, "Reset", callable_mp(this, &ClipVariationPanel::reset));
	for (const Control &one : controls) {
		const String key = one.key;
		rows[key] = clip_slider_row(column, one.caption, one.low, one.high, one.step, 142, 68);
		rows[key].slider->connect("value_changed", callable_mp(this, &ClipVariationPanel::change).bind(key, true));
	}
	small_label(column, 14)->set_text(p_walking ? "Angles add to the recorded walk." : "Intervals count breaths. Sway uses free cycles.");
	reset();
}

void ClipVariationPanel::change(double p_value, const String &p_key, bool p_notify) {
	values[p_key] = p_value;
	for (const Control &one : controls) {
		if (p_key == one.key) {
			const String format = String::utf8(one.format);
			rows[p_key].value->set_text(p_key.ends_with("_gap") ? vformat(format, p_value, p_value + (p_key == "deep_gap" ? 3 : 4)) : vformat(format, p_value));
		}
	}
	if (p_notify && edited) {
		edited(p_key);
	}
}

void ClipVariationPanel::reset() {
	for (const Control &one : controls) {
		rows[one.key].slider->set_value_no_signal(one.start);
		change(one.start, one.key, false);
	}
	if (edited) {
		edited("reset");
	}
}

// ---- the generated gaits

const char *const ClipGaitPanel::TRAITS[6] = { "hip_sway", "torso_twist", "arm_swing", "bounce", "knee_drive", "stride" };

const std::vector<ClipGait> &ClipGaitPanel::gaits() {
	static const std::vector<ClipGait> table = {
		{ "gait", "", "HY_Walk_Masculine_v2", "Procedural_Walk_Masculine_v2", "idle", "Procedural walk", 60, 150, 0.08, 0.40, 0, 0, 0, { 1, 1, 1, 1, 1, 1 }, 0, 1 },
		{ "crouch_idle", "tactical", "Crouch_Idle_Tactical_H3", "Procedural_Crouch_Idle", "relaxed", "Procedural crouch idle", 6, 24, 0.20, 0.70, 0, 0, 0, { 1, 1, 1, 1, 1, 1 }, 0, 1 },
		{ "crouch_idle", "low", "Crouch_Idle_Tactical_H3", "Procedural_Crouch_Low", "relaxed", "Procedural low squat", 6, 24, 0.20, 0.80, 0, 0, 0, { 1, 1, 1, 1, 1, 1 }, 0, 1 },
		{ "crouch_idle", "rest", "Crouch_Idle_Tactical_H3", "Procedural_Crouch_Rest", "idle", "Procedural crouch, forearms on knees", 6, 24, 0.30, 0.90, 0, 0, 0, { 1, 1, 1, 1, 1, 1 }, 0, 1 },
		{ "crouch_idle", "lunge", "Crouch_Idle_Tactical_H3", "Procedural_Crouch_Lunge", "relaxed", "Procedural low lunge, arms hanging", 6, 24, 0.20, 0.80, 0, 0, 0, { 1, 1, 1, 1, 1, 1 }, 0, 1 },
		{ "gait", "", "Run_Forward", "Procedural_Jog", "jog", "Procedural jog", 110, 200, -0.30, 0.30, 14, 16, 9, { 0.6, 1.4, 1.25, 1.25, 1.3, 1.1 }, 0.06, 1.05 }, // (quicker, and its feet pass closer)
	};
	return table;
}

void ClipGaitPanel::setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const Ref<AnimationLibrary> &p_library, const Ref<StyleBoxFlat> &p_style, const ClipGait &p_gait, const std::function<void(const String &)> &p_load_clip) {
	gait = &p_gait;
	skeleton = p_skeleton;
	roles = p_roles;
	player = p_player;
	library = p_library;
	load_clip = p_load_clip;
	arms = gait->arms;
	tuck = gait->tuck;
	lean = gait->lean;
	std::copy(std::begin(gait->traits), std::end(gait->traits), traits);
	if (String(gait->style) == "rest") {
		ClipHandIk *hands = memnew(ClipHandIk);
		hands->set_name("HandIk");
		add_child(hands);
		hands->setup(skeleton, roles, player, gait->name);
	}
	set_position(Vector2(20, 400));
	VBoxContainer *column = panel_rows(this, p_style, 404);
	panel_button(panel_header(column, gait->title, TITLE), "Reset", callable_mp(this, &ClipGaitPanel::reset));
	const auto box = [&](const String &p_text, bool ClipGaitPanel::*p_flag) {
		CheckBox *made = memnew(CheckBox);
		made->set_text(p_text);
		made->connect("toggled", lab_call(this, [this, p_flag](const Variant &p_on) {
			this->*p_flag = p_on;
			rebuilt();
		}));
		column->add_child(made);
		return made;
	};
	compare_box = box("Compare mode (walk variation off)", &ClipGaitPanel::comparing);
	switch_box = box("Show the procedural walk", &ClipGaitPanel::showing_made);
	const auto slider = [&](const String &p_caption, double p_low, double p_high, double p_step, const std::function<void(double)> &p_edit) {
		const ClipSliderRow row = clip_slider_row(column, p_caption, p_low, p_high, p_step, 100, 80);
		row.slider->connect("value_changed", lab_call(this, [p_edit](const Variant &p_value) { p_edit(p_value); }));
		return row;
	};
	cadence_row = slider("Cadence", gait->cadence_low, gait->cadence_high, 1, [this](double p_value) {
		if (showing_made) { // (these two act on the generated clip alone)
			cadence = p_value;
			edited();
		}
	});
	width_row = slider("Step width", gait->width_low, gait->width_high, 0.005, [this](double p_value) {
		if (showing_made) {
			step_width = p_value;
			own_width = true;
			edited();
		}
	});
	const auto angle = [&](const String &p_caption, double p_high, double &r_value) {
		const ClipSliderRow row = slider(p_caption, 0.0, p_high, 0.5, [this, &r_value](double p_value) {
			r_value = p_value;
			edited();
		});
		row.slider->set_value_no_signal(r_value);
		return row;
	};
	arms_row = angle("Arm clearance", 30.0, arms);
	tuck_row = angle("Forearm tuck", 40.0, tuck);
	lean_row = angle("Forward lean", 25.0, lean);
	for (int i = 0; i < 6; i++) {
		trait_rows[i] = slider(String(TRAITS[i]).capitalize(), 0.0, 2.0, 0.05, [this, i](double p_value) {
			traits[i] = p_value;
			trait_rows[i].value->set_text(vformat("x%.2f", p_value));
			edited();
		});
		trait_rows[i].slider->set_value_no_signal(traits[i]);
		trait_rows[i].value->set_text(vformat("x%.2f", traits[i]));
	}
	readout = small_label(column, 14);
}

void ClipGaitPanel::edited(bool p_always) {
	show_values();
	if (showing_made || p_always) {
		rebuilt();
	}
}

bool ClipGaitPanel::prepare() {
	if (!profile.is_empty() || !failure.is_empty()) {
		return failure.is_empty();
	}
	if (!library->has_animation(reference())) {
		load_clip(reference()); // (a clip the viewer has not retargeted yet)
	}
	if (!library->has_animation(reference())) {
		failure = reference() + " is not in the library";
		return false;
	}
	if (String(gait->kind) == "crouch_idle") {
		Dictionary params;
		params["style"] = gait->style;
		profile = ProceduralWalkNative::crouch_profile(skeleton, roles, params);
	} else {
		profile = ProceduralWalkNative::extract(library->get_animation(reference()), skeleton, roles, Dictionary());
	}
	cadence = 0.0;
	own_width = false;
	if (!bool(profile.get("ok", false))) {
		failure = String("profile failed: ") + String(Variant(profile.get("messages", Array())));
		profile = Dictionary();
		return false;
	}
	show_profile();
	show_values();
	return true;
}

double ClipGaitPanel::own_step_width() const {
	return own_width ? step_width : figure("step_width") + gait->width_shift;
}

Ref<Animation> ClipGaitPanel::generated(const Dictionary &p_params) {
	Dictionary all;
	all["skeleton_path"] = String(player->get_node_or_null(player->get_root_node())->get_path_to(skeleton));
	all["cadence"] = cadence > 0.0 ? cadence : figure("cadence") * gait->cadence_scale;
	all["arm_clearance"] = arms;
	all["forward_lean"] = lean;
	all["forearm_tuck"] = tuck;
	for (int i = 0; i < 6; i++) {
		all[TRAITS[i]] = traits[i];
	}
	if (own_width || gait->width_shift != 0.0) {
		all["step_width"] = own_step_width();
	}
	all.merge(p_params, true);
	const Ref<Animation> clip = ProceduralWalkNative::generate(profile, skeleton, roles, all);
	if (clip.is_valid()) {
		HandPresets::apply(clip, skeleton, roles, gait->hands);
		clip->set_loop_mode(Animation::LOOP_LINEAR);
	}
	return clip;
}

bool ClipGaitPanel::rebuild() {
	if (!prepare()) {
		return false;
	}
	const Ref<Animation> clip = generated();
	if (clip.is_null()) {
		failure = "generate returned no animation";
		return false;
	}
	player->stop(); // (a library changed under a playing player can crash the engine)
	if (library->has_animation(clip_name())) {
		library->remove_animation(clip_name());
	}
	library->add_animation(clip_name(), clip);
	return true;
}

double ClipGaitPanel::period() const {
	return cadence > 1.0 ? 120.0 / cadence : figure("period", 1.3) / gait->cadence_scale;
}

// Of the clip in the library now (an edit changes period() before the clip is made again).
double ClipGaitPanel::clip_length(bool p_made) const {
	const String shown = p_made ? clip_name() : reference();
	return library->has_animation(shown) ? library->get_animation(shown)->get_length() : period();
}

double ClipGaitPanel::phase_of(double p_time, bool p_made) const {
	return Math::fposmod(p_made ? p_time / clip_length(true) : (p_time - figure("reference_start")) / figure("period", 1.3), 1.0);
}

double ClipGaitPanel::time_of(double p_phase, bool p_made) const {
	return p_made ? p_phase * period() : Math::fposmod(figure("reference_start") + p_phase * figure("period", 1.3), clip_length(false));
}

void ClipGaitPanel::show_profile() {
	cadence_row.slider->set_value_no_signal(figure("cadence") * gait->cadence_scale);
	width_row.slider->set_value_no_signal(figure("step_width") + gait->width_shift);
}

void ClipGaitPanel::reset() {
	arms = gait->arms;
	tuck = gait->tuck;
	lean = gait->lean;
	arms_row.slider->set_value_no_signal(arms);
	tuck_row.slider->set_value_no_signal(tuck);
	lean_row.slider->set_value_no_signal(lean);
	for (int i = 0; i < 6; i++) {
		traits[i] = gait->traits[i];
		trait_rows[i].slider->set_value_no_signal(traits[i]);
		trait_rows[i].value->set_text(vformat("x%.2f", traits[i]));
	}
	cadence = 0.0;
	own_width = false;
	if (!profile.is_empty()) {
		show_profile();
	}
	edited(true);
}

void ClipGaitPanel::show_values() {
	cadence_row.value->set_text(vformat("%.0f /min", cadence_row.slider->get_value()));
	width_row.value->set_text(vformat("%.0f mm", width_row.slider->get_value() * 1000.0));
	for (const ClipSliderRow *row : { &arms_row, &tuck_row, &lean_row }) {
		row->value->set_text(vformat("%.1f deg", row->slider->get_value()));
	}
}

void ClipGaitPanel::sync_switches(bool p_made, bool p_comparing) {
	switch_box->set_pressed_no_signal(p_made);
	compare_box->set_pressed_no_signal(p_comparing);
}

void ClipGaitPanel::update_readout(double p_time, bool p_made) {
	if (profile.is_empty()) {
		readout->set_text(failure);
		return;
	}
	const Dictionary contacts = profile["contacts"];
	const double phase = phase_of(p_time, p_made);
	const auto planted = [&](const String &p_side) {
		const double strike = contacts[p_side + String("_heel_strike")], lift = contacts[p_side + String("_toe_off")];
		return Math::fposmod(phase - strike, 1.0) < Math::fposmod(lift - strike, 1.0) ? "planted" : "swing";
	};
	String text = String("Source: ") + (p_made ? vformat("procedural (fitted to %s)", reference()) : reference() + " (reference)");
	text += vformat("\nCadence %.1f /min   Step width %.0f mm", p_made ? 120.0 / period() : figure("cadence"), (p_made ? own_step_width() : figure("step_width")) * 1000.0);
	text += vformat("\nPhase %.2f   Left %s   Right %s", phase, planted("left"), planted("right"));
	text += vformat("\nL strike %.2f off %.2f   R strike %.2f off %.2f", contacts["left_heel_strike"], contacts["left_toe_off"], contacts["right_heel_strike"], contacts["right_toe_off"]);
	readout->set_text(text);
}

// ---- the joint tweaks

namespace {
const char *const STORE = "res://assets/animation/gvhmr_pack/tweaks.json";
const struct {
	const char *name;
	bool sided;
} JOINTS[] = { // (HandThumb1 and 2: the thumb's base and middle joint; the clip needs a hand preset's thumb track)
	{ "Hips", false }, { "Spine", false }, { "Spine1", false }, { "Spine2", false }, { "Neck", false }, { "Head", false }, { "Shoulder", true }, { "Arm", true }, { "ForeArm", true },
	{ "Hand", true }, { "HandThumb1", true }, { "HandThumb2", true }, { "UpLeg", true }, { "Leg", true }, { "Foot", true }
};

String track_bone(const Ref<Animation> &p_clip, int p_track) {
	return String(p_clip->track_get_path(p_track)).get_slice(":", 1);
}

Quaternion rotation_of(const Transform3D &p_pose) {
	return p_pose.basis.get_rotation_quaternion();
}
} // namespace

void ClipTweaksPanel::setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const Ref<AnimationLibrary> &p_library, const Ref<StyleBoxFlat> &p_style) {
	skeleton = p_skeleton;
	roles = p_roles;
	player = p_player;
	library = p_library;
	VBoxContainer *column = panel_rows(this, p_style, 380);
	HBoxContainer *header = panel_header(column, "Tweak joints", Color(0.894118, 0.811765, 0.611765));
	panel_button(header, "Reset joint", callable_mp(this, &ClipTweaksPanel::reset_joint));
	panel_button(header, "Reset clip", callable_mp(this, &ClipTweaksPanel::reset_clip));
	HBoxContainer *pick = memnew(HBoxContainer);
	column->add_child(pick);
	joint = memnew(OptionButton);
	joint->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	for (const auto &one : JOINTS) {
		joint->add_item(one.name);
		if (String(one.name) == "Arm") {
			joint->select(joint->get_item_count() - 1);
		}
	}
	pick->add_child(joint);
	side = memnew(OptionButton);
	for (const char *name : { "Both", "Left", "Right" }) {
		side->add_item(name);
	}
	pick->add_child(side);
	for (OptionButton *one : { joint, side }) {
		one->connect("item_selected", callable_mp(this, &ClipTweaksPanel::show_joint).unbind(1));
	}
	const char *const captions[3] = { "Lift", "Out", "Twist" };
	for (int i = 0; i < 3; i++) {
		const double limit = i == 2 ? 90.0 : 60.0;
		rows[i] = clip_slider_row(column, captions[i], -limit, limit, 0.5, 60, 64);
		rows[i].slider->connect("value_changed", callable_mp(this, &ClipTweaksPanel::edit).unbind(1));
	}
	HBoxContainer *variation = memnew(HBoxContainer);
	column->add_child(variation);
	CheckBox *on = memnew(CheckBox);
	on->set_text("Gait variation");
	on->set_pressed(true);
	variation->add_child(on);
	HSlider *amount = memnew(HSlider);
	amount->set_min(0.0);
	amount->set_max(3.0);
	amount->set_step(0.1);
	amount->set_value(1.0);
	amount->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	amount->set_scrollable(false);
	variation->add_child(amount);
	Label *shown = memnew(Label);
	shown->set_text("x1.0");
	shown->set_custom_minimum_size(Vector2(48, 0));
	variation->add_child(shown);
	on->connect("toggled", lab_call(this, [this, amount](const Variant &p_on) { variation_changed(p_on, amount->get_value()); }));
	amount->connect("value_changed", lab_call(this, [this, on, shown](const Variant &p_value) {
		shown->set_text(vformat("x%.1f", p_value));
		variation_changed(on->is_pressed(), p_value);
	}));
	summary = small_label(column, 13);
	summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	const Variant stored = JSON::parse_string(FileAccess::get_file_as_string(ProjectSettings::get_singleton()->globalize_path(STORE)));
	if (stored.get_type() == Variant::DICTIONARY) {
		tweaks = stored;
	}
	show_joint();
}

void ClipTweaksPanel::set_clip(const String &p_name) {
	clip = String(p_name);
	show_joint();
}

PackedStringArray ClipTweaksPanel::chosen_roles() const {
	const auto &chosen = JOINTS[joint->get_selected()];
	if (!chosen.sided) {
		return PackedStringArray({ chosen.name });
	}
	PackedStringArray found;
	if (side->get_selected() != 2) {
		found.push_back(String("Left") + chosen.name);
	}
	if (side->get_selected() != 1) {
		found.push_back(String("Right") + chosen.name);
	}
	return found;
}

void ClipTweaksPanel::show_joint() {
	side->set_disabled(!JOINTS[joint->get_selected()].sided);
	const Dictionary of_clip = tweaks.get(clip, Dictionary());
	const Array degrees = of_clip.get(chosen_roles()[0], Array::make(0.0, 0.0, 0.0));
	for (int i = 0; i < 3; i++) {
		rows[i].slider->set_value_no_signal(degrees[i]);
		rows[i].value->set_text(vformat("%.1f deg", degrees[i]));
	}
	PackedStringArray parts;
	const Array names = of_clip.keys();
	for (int i = 0; i < names.size(); i++) {
		const Array v = of_clip[names[i]];
		parts.push_back(vformat("%s %.0f/%.0f/%.0f", names[i], v[0], v[1], v[2]));
	}
	summary->set_text(String("Tweaked (lift/out/twist): ") + (parts.is_empty() ? String("none") : String(", ").join(parts)));
}

void ClipTweaksPanel::edit() {
	if (clip.is_empty()) {
		return;
	}
	const Vector3 degrees(rows[0].slider->get_value(), rows[1].slider->get_value(), rows[2].slider->get_value());
	Dictionary of_clip = tweaks.get(clip, Dictionary());
	const PackedStringArray chosen = chosen_roles();
	for (int i = 0; i < chosen.size(); i++) {
		if (degrees == Vector3()) {
			of_clip.erase(chosen[i]);
		} else {
			of_clip[chosen[i]] = Array::make(degrees.x, degrees.y, degrees.z);
		}
	}
	if (of_clip.is_empty()) {
		tweaks.erase(clip);
	} else {
		tweaks[clip] = of_clip;
	}
	save();
	show_joint();
	changed();
}

void ClipTweaksPanel::reset_joint() {
	for (const ClipSliderRow &row : rows) {
		row.slider->set_value_no_signal(0.0);
	}
	edit();
}

void ClipTweaksPanel::reset_clip() {
	tweaks.erase(clip);
	save();
	show_joint();
	changed();
}

void ClipTweaksPanel::save() const {
	const Ref<FileAccess> file = FileAccess::open(ProjectSettings::get_singleton()->globalize_path(STORE), FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(tweaks, " "));
	}
}

void ClipTweaksPanel::apply(const String &p_name) {
	if (!library->has_animation(p_name)) {
		return;
	}
	const Ref<Animation> shown = library->get_animation(p_name);
	Untouched &entry = untouched[p_name];
	if (entry.clip != shown) {
		entry.clip = shown;
		entry.copy = shown->duplicate(true);
	} else {
		for (int track = 0; track < shown->get_track_count(); track++) {
			for (int key = 0; key < shown->track_get_key_count(track); key++) {
				shown->track_set_key_value(track, key, entry.copy->track_get_key_value(track, key));
			}
		}
	}
	const Dictionary of_clip = tweaks.get(p_name, Dictionary());
	std::map<int, String> ordered; // parents first
	const Array names = of_clip.keys();
	for (int i = 0; i < names.size(); i++) {
		const int bone = clip_bone(skeleton, roles, names[i]);
		if (bone >= 0) {
			ordered[bone] = names[i];
		}
	}
	if (ordered.empty()) {
		return;
	}
	std::vector<Transform3D> kept;
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		kept.push_back(skeleton->get_bone_pose(bone));
	}
	const Axes axes = body_axes();
	for (const auto &one : ordered) {
		apply_role(shown, one.second, of_clip[one.second], axes);
	}
	for (size_t bone = 0; bone < kept.size(); bone++) {
		skeleton->set_bone_pose(bone, kept[bone]);
	}
}

ClipTweaksPanel::Axes ClipTweaksPanel::body_axes() const {
	const Vector3 hips = skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "LeftUpLeg")).origin - skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "RightUpLeg")).origin;
	Axes axes;
	axes.left = Vector3(hips.x, 0.0, hips.z).normalized();
	axes.up = Vector3(0, 1, 0);
	axes.forward = axes.left.cross(axes.up).normalized();
	return axes;
}

void ClipTweaksPanel::apply_role(const Ref<Animation> &p_clip, const String &p_role, const Array &p_degrees, const Axes &p_axes) {
	const int bone = clip_bone(skeleton, roles, p_role);
	int track = -1;
	for (int t = 0; t < p_clip->get_track_count() && track < 0; t++) {
		if (p_clip->track_get_type(t) == Animation::TYPE_ROTATION_3D && track_bone(p_clip, t) == String(skeleton->get_bone_name(bone))) {
			track = t;
		}
	}
	if (track < 0) {
		return;
	}
	const PackedInt32Array children = skeleton->get_bone_children(bone);
	Vector3 limb_local = children.is_empty() ? Vector3(0, 1, 0) : skeleton->get_bone_rest(children[0]).origin.normalized();
	if (p_role.ends_with("Hand")) { // (a hand's first child is the thumb: its own axis is the way to the middle finger)
		const int middle = clip_bone(skeleton, roles, p_role + String("Middle1"));
		if (middle >= 0 && skeleton->get_bone_parent(middle) == bone) {
			limb_local = skeleton->get_bone_rest(middle).origin.normalized();
		}
	}
	const Vector3 limb = skeleton->get_bone_global_rest(bone).basis.xform(limb_local);
	const auto toward = [&](const Vector3 &p_axis, const Vector3 &p_target) { // which way to turn about the axis for the limb's tip to go toward the target
		return Quaternion(p_axis, 0.2).xform(limb).dot(p_target) > limb.dot(p_target) ? 1.0 : -1.0;
	};
	const Vector3 outward = p_role.begins_with("Right") ? -p_axes.left : p_axes.left;
	const double lift = Math::deg_to_rad(double(p_degrees[0])) * toward(p_axes.left, Math::abs(limb.dot(p_axes.forward)) < 0.99 ? p_axes.forward : p_axes.up);
	const double out = Math::deg_to_rad(double(p_degrees[1])) * toward(p_axes.forward, outward);
	const double twist = Math::deg_to_rad(double(p_degrees[2]));
	const int parent = skeleton->get_bone_parent(bone);
	const int hips = clip_bone(skeleton, roles, "Hips");
	const Quaternion hips_rest = rotation_of(skeleton->get_bone_global_rest(hips));
	for (int key = 0; key < p_clip->track_get_key_count(track); key++) {
		pose_at(p_clip, p_clip->track_get_key_time(track, key));
		// the axes follow the way the pelvis faces in this frame (a clip may face another way than the rest pose)
		const Vector3 heading = (rotation_of(skeleton->get_bone_global_pose(hips)) * hips_rest.inverse()).xform(p_axes.forward);
		const Vector3 &forward = p_axes.forward;
		const Quaternion yaw(p_axes.up, Math::atan2(heading.x * forward.z - heading.z * forward.x, heading.x * forward.x + heading.z * forward.z));
		const Quaternion turn = Quaternion(yaw.xform(p_axes.left), lift) * Quaternion(yaw.xform(forward), out);
		const Quaternion above = parent >= 0 ? rotation_of(skeleton->get_bone_global_pose(parent)) : Quaternion();
		const Quaternion moved = above.inverse() * turn * above * Quaternion(p_clip->track_get_key_value(track, key)) * Quaternion(limb_local, twist);
		p_clip->track_set_key_value(track, key, moved.normalized());
	}
}

void ClipTweaksPanel::pose_at(const Ref<Animation> &p_clip, double p_time) {
	skeleton->reset_bone_poses();
	for (int t = 0; t < p_clip->get_track_count(); t++) {
		const int bone = skeleton->find_bone(track_bone(p_clip, t));
		if (bone < 0) {
			continue;
		}
		if (p_clip->track_get_type(t) == Animation::TYPE_ROTATION_3D) {
			skeleton->set_bone_pose_rotation(bone, p_clip->rotation_track_interpolate(t, p_time));
		} else if (p_clip->track_get_type(t) == Animation::TYPE_POSITION_3D) {
			skeleton->set_bone_pose_position(bone, p_clip->position_track_interpolate(t, p_time));
		}
	}
}

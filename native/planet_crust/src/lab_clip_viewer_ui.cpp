// The clip viewer's bar, timeline and pickers, and what happens when a clip is picked (see lab_clip_viewer_native.h).
#include "lab_clip_viewer_native.h"

#include "arm_clearance_native.h"
#include "foot_ik_modifier_native.h"
#include "gvhmr_pack_native.h"

#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>

#include <algorithm>

using namespace godot;

namespace {
// Clips listed beside the generated ones to compare with them: a jog and an idle of the pack go here by name.
const std::vector<const char *> COMPARE_CLIPS = {};

// The catalog's big "Climb" is split by what the clip is for, from its name: the first group whose word is in it.
const std::pair<const char *, const char *> CLIMB_GROUPS[] = {
	{ "Beam", "Beam" }, { "Monkey bars", "Bar" }, { "Rope", "Rope" }, { "Zipline", "Zip" }, { "Pole", "Pole" }, { "Ladder", "Ladder" }, { "Cover", "Cover" }, { "Vault", "Vault" },
	{ "Vault", "Mantle" }, { "Slide", "Slide" }, { "Wall run / jump", "WallRun" }, { "Wall run / jump", "WallJump" }, { "Wall run / jump", "WallKick" }, { "Wall run / jump", "TicTac" },
	{ "Wall climb", "Wall" }, { "Wall climb", "Sidle" }, { "Hang / shimmy", "Hang" }, { "Hang / shimmy", "Shimmy" }, { "Hang / shimmy", "Drop" }, { "Hang / shimmy", "Pull" },
	{ "Hang / shimmy", "Ledge" }, { "Hang / shimmy", "Corner" }, { "Hang / shimmy", "Grab" }, { "Leap / land", "Leap" }, { "Leap / land", "Jump" }, { "Leap / land", "Land" },
	{ "Leap / land", "Roll" }, { "Slip / fall", "Slip" }, { "Slip / fall", "Fall" }, { "Slip / fall", "Stumble" }, { "Crawl / sneak", "Crawl" }, { "Crawl / sneak", "Sneak" }
};

// The Kimodo source (text to motion) by the kind of locomotion, then by the direction of the move.
const PackedStringArray &kimodo_types() {
	static const PackedStringArray names = { "Idle", "Walk", "Crouch", "Jog", "Run", "Sprint", "Turn", "Jump / vault / land", "Other" };
	return names;
}
const char *const KIMODO_DIRECTIONS[] = { "Forward", "Backward", "Strafe left", "Strafe right", "Curves", "Start / stop", "Other" };

String kimodo_type(const String &p_clip) { // the first word that matches: "Accel_Walk_Sprint" is a sprint, "Run_Jump" a jump, "StrafeJog_Left" a jog
	const std::pair<const char *, const char *> words[] = { { "crouch", "Crouch" }, { "idle", "Idle" }, { "sprint", "Sprint" }, { "jump", "Jump / vault / land" }, { "vault", "Jump / vault / land" },
		{ "land", "Jump / vault / land" }, { "turn", "Turn" }, { "run", "Run" }, { "jog", "Jog" }, { "walk", "Walk" }, { "strafe", "Walk" } };
	const String name = p_clip.to_lower();
	for (const auto &word : words) {
		if (name.contains(word.first)) {
			return word.second;
		}
	}
	return "Other";
}

String kimodo_direction(const String &p_clip) { // "back" before anything else: Walk_Back_Stop is a backward clip
	const String name = p_clip.to_lower();
	if (name.contains("back")) {
		return "Backward";
	}
	if (name.contains("strafe")) {
		return name.contains("left") ? "Strafe left" : (name.contains("right") ? "Strafe right" : "Other");
	}
	if (name.contains("arc") || name.contains("cut")) {
		return "Curves";
	}
	if (name.contains("accel") || name.contains("decel") || name.contains("stop")) {
		return "Start / stop";
	}
	const int type = kimodo_types().find(kimodo_type(p_clip));
	return type >= 1 && type <= 5 ? "Forward" : "Other"; // (walk to sprint)
}

const char *const PROCEDURAL = "Procedural";

String source_of(const String &p_category) {
	return p_category == PROCEDURAL ? p_category : String(p_category.begins_with("Kimodo") ? "Kimodo" : "Imported");
}

bool is_generated(const String &p_clip) {
	for (const char *name : COMPARE_CLIPS) {
		if (p_clip == name) {
			return true;
		}
	}
	for (const ClipGait &gait : ClipGaitPanel::gaits()) {
		if (p_clip == gait.name) {
			return true;
		}
	}
	return false;
}

int place_of(const std::vector<String> &p_names, const String &p_name) {
	const auto found = std::find(p_names.begin(), p_names.end(), p_name);
	return found == p_names.end() ? -1 : int(found - p_names.begin());
}

void add_item(OptionButton *p_picker, const String &p_text, const String &p_value) {
	p_picker->add_item(p_text);
	p_picker->set_item_metadata(p_picker->get_item_count() - 1, p_value);
}
} // namespace

String ClipViewer::source_json(const Dictionary &p_entry) const {
	return p_entry.has("json_path") ? String(p_entry["json_path"]) : GvhmrPack::source_path(p_entry);
}

String ClipViewer::category_of(const String &p_clip) const {
	if (is_generated(p_clip)) {
		return PROCEDURAL;
	}
	const String category = entry_text(p_clip, "category", "Other");
	if (category.begins_with("Kimodo")) { // (by the kind of locomotion, whatever folder the clip is in)
		return String("Kimodo/") + kimodo_type(p_clip);
	}
	if (category == "Run") { // (the catalog's Run holds jogs and sprints)
		return p_clip.to_lower().contains("sprint") ? "Sprint" : "Run / jog";
	}
	if (category != "Climb") {
		return category;
	}
	const String stem = p_clip.trim_prefix("HY_");
	for (const auto &group : CLIMB_GROUPS) {
		if (stem.contains(group.second)) {
			return String("Climb: ") + group.first;
		}
	}
	return "Climb: other";
}

String ClipViewer::subgroup_of(const String &p_clip) const {
	if (entry_text(p_clip, "category").begins_with("Kimodo")) {
		return kimodo_direction(p_clip);
	}
	return p_clip.to_lower().split("_").has("v2") ? "V2" : "Other";
}

// ---- the controls

void ClipViewer::build_viewer(CanvasLayer *p_layer) {
	for (const String &name : clips) {
		categories[category_of(name)].push_back(name);
	}
	label->set_position(Vector2(20.0, 70.0));
	label->add_theme_font_size_override("font_size", 26);
	label->set_anchor(SIDE_RIGHT, 0.5);
	label->set_offset(SIDE_RIGHT, -90.0);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	build_timeline(p_layer);
	build_bar(p_layer);
	build_panels(p_layer);
}

void ClipViewer::build_timeline(CanvasLayer *p_layer) {
	HBoxContainer *timeline = memnew(HBoxContainer);
	timeline->set_anchors_preset(Control::PRESET_BOTTOM_WIDE);
	timeline->set_offset(SIDE_LEFT, 24.0);
	timeline->set_offset(SIDE_RIGHT, -420.0); // (the joint tweaks are at the bottom right)
	timeline->set_offset(SIDE_TOP, -52.0);
	timeline->set_offset(SIDE_BOTTOM, -20.0);
	const auto text = [&](double p_width, const String &p_text) {
		Label *made = memnew(Label);
		made->set_custom_minimum_size(Vector2(p_width, 0));
		made->add_theme_font_size_override("font_size", 20);
		made->add_theme_color_override("font_outline_color", Color(0, 0, 0));
		made->add_theme_constant_override("outline_size", 5);
		made->set_text(p_text);
		timeline->add_child(made);
		return made;
	};
	const auto slider = [&](double p_low, double p_high, double p_step, double p_value) {
		HSlider *made = memnew(HSlider);
		made->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
		made->set_min(p_low);
		made->set_max(p_high);
		made->set_step(p_step);
		made->set_value(p_value);
		timeline->add_child(made);
		return made;
	};
	scrub_label = text(170.0, "");
	scrub = slider(0.0, 1.0, 0.001, 0.0);
	scrub->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scrub->connect("drag_started", lab_call(this, [this](const Variant &) {
		scrubbing = true;
		hold(true);
	}));
	scrub->connect("drag_ended", lab_call(this, [this](const Variant &) {
		scrubbing = false;
		hold(pause->is_pressed());
	}));
	scrub->connect("value_changed", lab_call(this, [this](const Variant &p_value) {
		if (!scrub_updating && player->get_current_animation() != String()) {
			player->seek(p_value, true);
		}
	}));
	Label *speed_label = text(118.0, "   speed 1.00x");
	HSlider *speeds = slider(0.05, 2.0, 0.05, 1.0);
	speeds->set_custom_minimum_size(Vector2(170.0, 0));
	speeds->connect("value_changed", lab_call(this, [this, speed_label](const Variant &p_value) {
		speed = p_value;
		speed_label->set_text(vformat("   speed %.2fx", speed));
		if (!scrubbing && !pause->is_pressed()) {
			hold(false);
		}
	}));
	Button *reset = memnew(Button);
	reset->set_text("1x");
	reset->connect("pressed", lab_call(this, [speeds](const Variant &) { speeds->set_value(1.0); }));
	timeline->add_child(reset);
	p_layer->add_child(timeline);
}

void ClipViewer::build_bar(CanvasLayer *p_layer) {
	HBoxContainer *bar = memnew(HBoxContainer);
	bar->set_position(Vector2(20.0, 16.0));
	p_layer->add_child(bar);
	const auto arrow = [&](const String &p_text, int p_by) {
		Button *made = memnew(Button);
		made->set_text(p_text);
		made->connect("pressed", callable_mp(this, &ClipViewer::step).bind(p_by));
		bar->add_child(made);
	};
	const auto choice = [&](double p_width, const std::function<void(int)> &p_chosen) {
		OptionButton *made = memnew(OptionButton);
		made->set_custom_minimum_size(Vector2(p_width, 0.0));
		made->connect("item_selected", lab_call(this, [p_chosen](const Variant &p_index) { p_chosen(p_index); }));
		bar->add_child(made);
		return made;
	};
	const auto box = [&](const String &p_text, bool p_on, const std::function<void(bool)> &p_toggled) {
		CheckBox *made = memnew(CheckBox);
		made->set_text(p_text);
		made->set_pressed(p_on);
		made->connect("toggled", lab_call(this, [p_toggled](const Variant &p_pressed) { p_toggled(p_pressed); }));
		bar->add_child(made);
		return made;
	};
	arrow("<", -1);
	source_picker = choice(150.0, [this](int p_index) { fill_source(p_index); });
	for (const char *source : { PROCEDURAL, "Imported", "Kimodo" }) {
		int count = 0;
		for (const auto &category : categories) {
			count += source_of(category.first) == source ? (int)category.second.size() : 0;
		}
		if (count > 0) {
			add_item(source_picker, vformat("%s (%d)", source, count), source);
		}
	}
	category_picker = choice(230.0, [this](int p_index) { fill_category(p_index); });
	subgroup_picker = choice(120.0, [this](int p_index) { fill_subgroup(p_index); });
	picker = choice(320.0, [this](int p_index) { pick(place_of(clips, shown[p_index])); });
	picker->set_fit_to_longest_item(false);
	arrow(">", 1);
	pause = box("pause", false, [this](bool p_on) { hold(p_on); });
	box("Body", true, [this](bool p_on) { show_body(p_on); });
	box("Shirt", true, [this](bool p_on) { show_shirt(p_on); });
	box("Raw skeleton", raw->is_visible(), [this](bool p_on) { raw_toggled(p_on); });
	variation = box("Idle variation", true, [this](bool) { variation_toggled(); });
	box("Arm clearance", true, [this](bool p_on) { // (the character's own: off to see the clip as it is)
		if (ArmClearance *arms = Object::cast_to<ArmClearance>(skeleton->get_node_or_null("ArmClearance"))) {
			arms->set_active(p_on);
		}
	});
	if (ik != nullptr) {
		box("Foot IK", ik->get_enabled(), [this](bool p_on) { toggle_ik(p_on); }); // (the game's, on a flat floor)
	}
}

void ClipViewer::build_panels(CanvasLayer *p_layer) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(Color(0.06, 0.07, 0.09, 0.85));
	style->set_corner_radius_all(6);
	style->set_content_margin_all(12.0);
	// at the right, so a long prompt stays clear of the title and the character
	PanelContainer *panel = memnew(PanelContainer);
	p_layer->add_child(panel);
	panel->set_anchors_preset(Control::PRESET_TOP_RIGHT);
	panel->set_offset(SIDE_LEFT, -400.0);
	panel->set_offset(SIDE_RIGHT, -20.0);
	panel->set_offset(SIDE_TOP, 62.0);
	panel->add_theme_stylebox_override("panel", style);
	VBoxContainer *details = memnew(VBoxContainer);
	details->add_theme_constant_override("separation", 12);
	panel->add_child(details);
	prompt = memnew(Label);
	prompt->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	details->add_child(prompt);
	variation_info = memnew(Label);
	variation_info->add_theme_color_override("font_color", Color::html("9ce4db"));
	details->add_child(variation_info);

	// (a skeleton's modifiers run in the order they are added: the ones below come after the character's own and the foot IK)
	idle_panel = memnew(ClipVariationPanel);
	p_layer->add_child(idle_panel);
	idle_panel->build(style, false);
	idle_panel->edited = [this](const String &p_key) { tune_idle(p_key); };
	idle_panel->glance_requested = [this]() { play_glance(); };
	head_sway = memnew(ClipHeadSway);
	skeleton->add_child(head_sway);
	head_sway->setup(roles);
	arm_swing = memnew(ClipArmSwing);
	skeleton->add_child(arm_swing);
	arm_swing->setup(roles);
	look = memnew(ClipShoulderLook);
	skeleton->add_child(look);
	look->setup(roles);
	walk_panel = memnew(ClipVariationPanel);
	p_layer->add_child(walk_panel);
	walk_panel->build(style, true);
	walk = memnew(ClipWalkLayer);
	skeleton->add_child(walk);
	walk->setup(roles, walk_panel->values);
	walk_panel->edited = [this](const String &p_key) { tune_walk(p_key); };
	walk_panel->glance_requested = [this]() {
		walk->glance();
		pause->set_pressed(false);
	};
	for (const ClipGait &one : ClipGaitPanel::gaits()) {
		ClipGaitPanel *made = memnew(ClipGaitPanel);
		p_layer->add_child(made);
		made->setup(skeleton, roles, player, library, style, one, [this](const String &p_name) { ensure_clip(p_name); });
		made->set_visible(false);
		made->rebuilt = [this]() { gait_changed(); };
		gaits.push_back(made);
	}
	gait = gaits[0];
	tweaks = memnew(ClipTweaksPanel);
	p_layer->add_child(tweaks);
	tweaks->setup(skeleton, roles, player, library, style);
	tweaks->set_anchors_preset(Control::PRESET_BOTTOM_RIGHT, false);
	tweaks->set_v_grow_direction(Control::GROW_DIRECTION_BEGIN);
	tweaks->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
	tweaks->set_offset(SIDE_LEFT, -400.0);
	for (Side side : { SIDE_RIGHT, SIDE_TOP, SIDE_BOTTOM }) {
		tweaks->set_offset(side, -20.0);
	}
	tweaks->changed = [this]() { tweaks_changed(); };
	drift = memnew(ClipGaitDrift);
	skeleton->add_child(drift);
	drift->setup(roles);
	tweaks->variation_changed = [this](bool p_on, double p_amount) {
		drift_on = p_on;
		drift->amount = p_amount;
		drift->set_active(drift_on && drift_wanted(clips[index]));
	};
}

// ---- the pickers: a source, one of its categories, a subgroup, a clip

void ClipViewer::select_clip(const String &p_name) {
	const String source = source_of(category_of(p_name));
	for (int i = 0; i < source_picker->get_item_count(); i++) {
		if (String(source_picker->get_item_metadata(i)) == source) {
			fill_source(i, p_name);
			return;
		}
	}
}

void ClipViewer::fill_source(int p_index, const String &p_initial) {
	source_picker->select(p_index);
	const String source = source_picker->get_item_metadata(p_index);
	category_picker->clear();
	std::vector<String> names;
	for (const auto &category : categories) {
		if (source_of(category.first) == source) {
			names.push_back(category.first);
		}
	}
	if (source == "Kimodo") {
		std::stable_sort(names.begin(), names.end(), [](const String &p_a, const String &p_b) {
			return kimodo_types().find(p_a.trim_prefix("Kimodo/")) < kimodo_types().find(p_b.trim_prefix("Kimodo/"));
		});
	}
	int selected = 0;
	const String wanted = p_initial.is_empty() ? String() : category_of(p_initial);
	for (size_t i = 0; i < names.size(); i++) {
		add_item(category_picker, vformat("%s (%d)", names[i].trim_prefix("Kimodo/"), (int)categories[names[i]].size()), names[i]);
		if (names[i] == wanted) {
			selected = i;
		}
	}
	fill_category(selected, p_initial);
}

void ClipViewer::fill_category(int p_index, const String &p_initial) {
	category_picker->select(p_index);
	const String category = category_picker->get_item_metadata(p_index);
	const std::vector<String> &names = categories[category];
	std::map<String, int> counts;
	for (const String &name : names) {
		counts[subgroup_of(name)] += 1;
	}
	std::vector<String> groups;
	if (category.begins_with("Kimodo/")) {
		for (const char *direction : KIMODO_DIRECTIONS) {
			if (counts.count(direction)) {
				groups.push_back(direction);
			}
		}
	} else if (category != PROCEDURAL && counts.count("V2")) {
		groups.push_back("V2");
		if (counts.count("Other")) {
			groups.push_back("Other");
		}
	}
	if (groups.size() != 1) {
		groups.push_back("All");
		counts["All"] = names.size();
	}
	subgroup_picker->clear();
	int selected = 0;
	for (size_t i = 0; i < groups.size(); i++) {
		add_item(subgroup_picker, vformat("%s (%d)", groups[i], counts[groups[i]]), groups[i]);
		if (!p_initial.is_empty() && subgroup_of(p_initial) == groups[i]) {
			selected = i;
		}
	}
	subgroup_picker->set_disabled(groups.size() == 1);
	subgroup_picker->set_visible(category != PROCEDURAL);
	fill_subgroup(selected, p_initial);
}

void ClipViewer::fill_subgroup(int p_index, const String &p_initial) {
	subgroup_picker->select(p_index);
	const String group = subgroup_picker->get_item_metadata(p_index);
	picker->clear();
	shown.clear();
	for (const String &name : categories[category_picker->get_selected_metadata()]) {
		if (group == "All" || subgroup_of(name) == group) {
			shown.push_back(name);
			picker->add_item(vformat("%s   [%s]", name, entry_text(name, "rating", "?")));
		}
	}
	pick(place_of(clips, place_of(shown, p_initial) >= 0 ? p_initial : shown[0]));
}

void ClipViewer::step(int p_by) {
	if (shown.size() >= 2) {
		pick(place_of(clips, shown[Math::posmod(place_of(shown, clips[index]) + p_by, (int)shown.size())]));
	}
}

// Plays a clip on a loop; it is retargeted the first time it is picked.
void ClipViewer::pick(int p_index) {
	index = p_index;
	const String name = clips[index];
	const int item = place_of(shown, name);
	if (item >= 0) {
		picker->select(item);
	}
	const String words = entry_text(name, "prompt").strip_edges();
	prompt->set_text(words.is_empty() ? String("No prompt saved") : String("Prompt\n") + words);
	idle.reset();
	variation_info->hide();
	const bool walking = ClipWalkLayer::covers(name);
	const bool on_raw = raw->is_visible();
	bool pair = false; // a generated gait, or the clip it was made from
	for (ClipGaitPanel *one : gaits) {
		one->set_visible(false);
		if (name == one->clip_name() || name == one->reference()) {
			gait = one;
			pair = true;
		}
	}
	gait->set_visible(pair && !on_raw);
	gait->showing_made = name == gait->clip_name();
	gait->sync_switches(gait->showing_made, gait->comparing);
	variation->set_text(walking ? "Walk variation" : "Idle variation");
	variation->set_visible((walking || ClipIdlePreview::covers(name)) && !on_raw);
	const bool varied = variation->is_visible() && variation->is_pressed() && !(pair && gait->comparing);
	const bool idling = varied && !walking;
	idle_panel->set_visible(idling);
	walk_panel->set_visible(varied && walking);
	walk->set_active(varied && walking);
	walk->reset();
	head_sway->set_active(varied);
	if (varied) {
		head_sway->sample(0.0, (walking ? walk_panel : idle_panel)->value("head_sway"));
	}
	arm_swing->set_active(idling);
	look->set_active(idling);
	look->stop();
	idle_panel->glance_button->set_disabled(false);
	player->stop();
	if (on_raw) {
		raw->load_source(source_json(entry(gait->showing_made ? gait->reference() : name)));
		label->set_text(vformat("%s   %.1f s   Raw skeleton", name, raw->player->get_current_animation_length()));
		return;
	}
	if (!gait->showing_made) {
		ensure_clip(name);
	} else if (!gait->rebuild()) {
		label->set_text(gait->failure);
		return;
	}
	if (idling) {
		idle = std::make_unique<ClipIdlePreview>();
		idle->settings = idle_panel->values;
		idle->prepare(library, name, skeleton, roles);
	}
	tweaks->set_clip(name);
	tweaks->apply(name);
	drift->set_active(drift_on && drift_wanted(name));
	const double length = player->get_animation(name)->get_length();
	const double lasts = idling ? idle_panel->value("normal") : length;
	player->play(name, 0.0, length / lasts);
	player->advance(0.0);
	hold(pause->is_pressed());
	show_duration(lasts);
	refresh_variation_info();
}

void ClipViewer::show_duration(double p_seconds) {
	label->set_text(vformat("%s   %.1f s   %s", clips[index], p_seconds, entry_text(clips[index], "rating", "?")));
}

void ClipViewer::refresh_variation_info() {
	if (!viewer || (!idle && !walk->is_active())) {
		return;
	}
	variation_info->show();
	const String state = pause->is_pressed() ? "Paused" : "Live";
	if (walk->is_active()) {
		variation_info->set_text(vformat(String::utf8("Walk variation   ·   %s\n%s\n%s"), state, walk->readout(), head_sway->readout()));
	} else {
		variation_info->set_text(vformat(String::utf8("Idle variation   ·   %s\n%s\n%s\n%s\n%s"), state, idle->readout(player), head_sway->readout(), arm_swing->readout(), look->readout()));
	}
}

// ---- edits while a clip plays

// A switch or a slider of a gait's panel: made again, at the same phase of the stride.
void ClipViewer::gait_changed() {
	const bool made = clips[index] == gait->clip_name();
	const double phase = gait->phase_of(player->get_current_animation_position(), made);
	const String target = gait->showing_made ? gait->clip_name() : gait->reference();
	pick(place_of(clips, target));
	if (library->has_animation(target)) {
		player->seek(gait->time_of(phase, target == gait->clip_name()), true);
	}
}

void ClipViewer::tweaks_changed() {
	const double at = player->get_current_animation_position();
	pick(index);
	if (player->get_current_animation() != String()) {
		player->seek(at, true);
	}
}

void ClipViewer::variation_toggled() {
	const double at = player->get_current_animation_position();
	pick(index);
	player->seek(at, true);
}

void ClipViewer::raw_toggled(bool p_on) {
	const double at = (p_on ? player : raw->player)->get_current_animation_position();
	raw->set_visible(p_on);
	character->set_visible(!p_on);
	pick(index);
	AnimationPlayer *now = p_on ? raw->player : player;
	now->seek(MIN(at, now->get_current_animation_length()), true);
	if (p_on) {
		raw->update_pose(0.0);
	}
}

void ClipViewer::tune_walk(const String &p_key) {
	walk->sample(0.0, p_key);
	head_sway->sample(0.0, walk_panel->value("head_sway"));
	if (pause->is_pressed()) {
		skeleton->advance(0.0);
	}
	refresh_variation_info();
}

void ClipViewer::tune_idle(const String &p_key) {
	if (!idle) {
		return;
	}
	if (p_key != "head_sway" && p_key != "arm_swing" && p_key != "glance") {
		show_duration(idle->tune(p_key, player, skeleton, roles));
	}
	head_sway->sample(0.0, idle_panel->value("head_sway"));
	arm_swing->sample(0.0, idle_panel->value("arm_swing"));
	look->sample(0.0, idle_panel->value("glance"));
	if (pause->is_pressed()) {
		skeleton->advance(0.0);
	}
	refresh_variation_info();
}

void ClipViewer::play_glance() {
	if (!idle || look->playing) {
		return;
	}
	look->start();
	idle_panel->glance_button->set_disabled(true);
	pause->set_pressed(false);
}

// ---- the character's pieces

// Everything that is not a garment (the garments' nodes have no name of their own), to look at the clothes without the body behind.
void ClipViewer::show_body(bool p_on) {
	for (MeshInstance3D *mesh : clip_meshes(skeleton->get_parent())) {
		const String name = mesh->get_name();
		if (!name.begins_with("@") && name != "male_underwear") {
			mesh->set_visible(p_on);
		}
	}
}

// The shirt is the garment with the most vertices on the arms (its sleeves).
void ClipViewer::show_shirt(bool p_on) {
	std::vector<int> arms;
	for (const char *role : { "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand" }) {
		arms.push_back(clip_bone(skeleton, roles, role));
	}
	MeshInstance3D *shirt = nullptr;
	int most = 200; // (fewer than this is no sleeve)
	const std::vector<MeshInstance3D *> meshes = clip_meshes(skeleton->get_parent());
	for (MeshInstance3D *mesh : meshes) {
		ClipSkin skin;
		if (String(mesh->get_name()).ends_with("body") || !skin.read(mesh, skeleton)) {
			continue;
		}
		int count = 0;
		for (int v = 0; v < skin.vertices.size(); v++) {
			count += skin.share(v, arms) >= 0.9 ? 1 : 0;
		}
		if (count > most) {
			most = count;
			shirt = mesh;
		}
	}
	if (shirt == nullptr) {
		return;
	}
	shirt->set_visible(p_on);
	// The garments under the shirt are drawn pulled in where it covers them (`covered_inset`): without the shirt that would show as holes and notches at the waistband.
	for (MeshInstance3D *mesh : meshes) {
		const Ref<ShaderMaterial> material = mesh->get_material_override();
		if (mesh == shirt || material.is_null() || material->get_shader().is_null()) {
			continue;
		}
		const Variant inset = material->get_shader_parameter("covered_inset");
		if (inset.get_type() == Variant::NIL) {
			continue;
		}
		if (!mesh->has_meta("covered_inset_kept")) {
			mesh->set_meta("covered_inset_kept", inset);
		}
		material->set_shader_parameter("covered_inset", p_on ? mesh->get_meta("covered_inset_kept") : Variant(0.0));
	}
}

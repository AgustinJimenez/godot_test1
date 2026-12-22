// HumanBodyLab: the control panel.
#include "human_body_lab_native.h"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_flow_container.hpp>
#include <godot_cpp/classes/h_separator.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/theme.hpp>
#include <godot_cpp/classes/theme_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cstdio>

using namespace godot;

namespace {

String two_decimals(double p_value) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.2f", p_value);
	return String(buffer);
}

Label *make_label(Node *p_parent, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	p_parent->add_child(label);
	return label;
}

Button *make_button(Node *p_parent, const String &p_text, const Callable &p_pressed, const String &p_tooltip = String()) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	if (!p_tooltip.is_empty()) {
		button->set_tooltip_text(p_tooltip);
	}
	button->connect("pressed", p_pressed);
	p_parent->add_child(button);
	return button;
}

CheckBox *make_check(Node *p_parent, const String &p_text, bool p_pressed, const Callable &p_toggled) {
	CheckBox *check = memnew(CheckBox);
	check->set_text(p_text);
	check->set_pressed(p_pressed);
	check->connect("toggled", p_toggled);
	p_parent->add_child(check);
	return check;
}

HBoxContainer *make_row(Node *p_parent) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_parent->add_child(row);
	return row;
}

OptionButton *make_option(Node *p_parent) {
	OptionButton *option = memnew(OptionButton);
	option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_parent->add_child(option);
	return option;
}

// A slider of the panel: the mouse wheel scrolls the panel over it instead of moving it.
HSlider *make_slider(double p_low, double p_high, double p_step, double p_value) {
	HSlider *slider = memnew(HSlider);
	slider->set("scrollable", false);
	slider->set_min(p_low);
	slider->set_max(p_high);
	slider->set_step(p_step);
	slider->set_value(p_value);
	return slider;
}

} // namespace

void HumanBodyLab::add_section_label(Control *p_parent, const String &p_text) {
	p_parent->add_child(memnew(HSeparator));
	Label *label = make_label(p_parent, p_text);
	label->add_theme_color_override("font_color", Color(0.75f, 0.85f, 1.0f));
}

// Margins round the panel and inside the tabs, gaps between rows and buttons, a little more room above each label.
Ref<Theme> HumanBodyLab::panel_theme() const {
	const Ref<Theme> base = ThemeDB::get_singleton()->get_default_theme();
	Ref<Theme> theme;
	theme.instantiate();
	const Ref<StyleBox> panel_box = base->get_stylebox("panel", "PanelContainer")->duplicate();
	panel_box->set_content_margin_all(14.0);
	theme->set_stylebox("panel", "PanelContainer", panel_box);
	const Ref<StyleBox> tab_box = base->get_stylebox("panel", "TabContainer")->duplicate();
	tab_box->set_content_margin_all(12.0);
	theme->set_stylebox("panel", "TabContainer", tab_box);
	theme->set_constant("separation", "VBoxContainer", 6);
	theme->set_constant("separation", "HBoxContainer", 8);
	theme->set_constant("h_separation", "HFlowContainer", 6);
	theme->set_constant("v_separation", "HFlowContainer", 6);
	theme->set_constant("h_separation", "GridContainer", 8);
	theme->set_constant("v_separation", "GridContainer", 6);
	Ref<StyleBoxEmpty> label_box;
	label_box.instantiate();
	label_box->set_content_margin(SIDE_TOP, 4.0);
	theme->set_stylebox("normal", "Label", label_box);
	return theme;
}

VBoxContainer *HumanBodyLab::add_tab(TabContainer *p_tabs, const String &p_name) {
	VBoxContainer *page = memnew(VBoxContainer);
	page->set_name(p_name);
	p_tabs->add_child(page);
	return page;
}

void HumanBodyLab::add_slider(Control *p_parent, const String &p_text, const Callable &p_callback, double p_start) {
	make_label(p_parent, p_text);
	HSlider *slider = make_slider(-1.0, 1.0, 0.01, p_start);
	slider->set_name(p_text);
	slider->connect("value_changed", p_callback);
	p_parent->add_child(slider);
}

Control *HumanBodyLab::add_color_row(Control *p_parent, const String &p_text, const Color &p_color, const Callable &p_callback) {
	VBoxContainer *row = memnew(VBoxContainer);
	p_parent->add_child(row);
	make_label(row, p_text);
	ColorPickerButton *picker = memnew(ColorPickerButton);
	picker->set_pick_color(p_color);
	picker->set_custom_minimum_size(Vector2(0.0f, 28.0f));
	picker->connect("color_changed", p_callback);
	row->add_child(picker);
	return row;
}

void HumanBodyLab::add_range_slider(Control *p_parent, const String &p_text, double p_low, double p_high, double p_value, const Callable &p_callback) {
	make_label(p_parent, p_text);
	HSlider *slider = make_slider(p_low, p_high, (p_high - p_low) / 100.0, p_value);
	slider->connect("value_changed", p_callback);
	p_parent->add_child(slider);
}

void HumanBodyLab::add_hair_slider(Control *p_parent, const String &p_text, const StringName &p_key, double p_low, double p_high) {
	Label *label = make_label(p_parent, p_text);
	HSlider *slider = make_slider(p_low, p_high, p_key == StringName("beard_length") ? 0.0005 : (p_high - p_low) / 100.0, (double)hair_style[p_key]);
	slider->connect("value_changed", Callable(this, "_on_hair_param").bind(p_key));
	p_parent->add_child(slider);
	hair_sliders[p_key] = slider;
	Array entry;
	entry.append(label);
	entry.append(p_text);
	hair_slider_labels[p_key] = entry;
	show_slider_value(p_key);
}

// A slider whose label shows its value.
HSlider *HumanBodyLab::add_value_slider(Control *p_parent, const String &p_text, double p_low, double p_high, double p_value, const Callable &p_callback) {
	Label *label = make_label(p_parent, p_text + String(": ") + two_decimals(p_value));
	HSlider *slider = make_slider(p_low, p_high, (p_high - p_low) / 100.0, p_value);
	slider->connect("value_changed", Callable(this, "_on_value_label").bind(label, p_text));
	slider->connect("value_changed", p_callback);
	p_parent->add_child(slider);
	return slider;
}

void HumanBodyLab::on_value_label(double p_value, Label *p_label, const String &p_text) {
	p_label->set_text(p_text + String(": ") + two_decimals(p_value));
}

// Sliders for blend-shape pairs, started at the current values; a one-element entry is a heading.
void HumanBodyLab::add_shape_sliders(Control *p_parent, const Array &p_entries) {
	for (int64_t i = 0; i < p_entries.size(); i++) {
		const Array entry = p_entries[i];
		if (entry.size() == 1) {
			add_section_label(p_parent, entry[0]);
			continue;
		}
		Label *label = make_label(p_parent, String(entry[0]) + String(": 0.00"));
		const double range = entry.size() > 3 ? (double)entry[3] : 1.5;
		// (step 0.05: 0.04 did not land on 0 for a +-1.5 range, so a "neutral" face had 0.02 of every key)
		HSlider *slider = make_slider(-range, range, 0.05, (double)face_values.get(StringName(entry[2]), 0.0) - (double)face_values.get(StringName(entry[1]), 0.0));
		label->set_text(String(entry[0]) + String(": ") + two_decimals(slider->get_value()));
		slider->connect("value_changed", Callable(this, "_on_face_slider").bind(entry, label));
		p_parent->add_child(slider);
		shape_sliders[StringName(entry[1])] = slider;
	}
}

void HumanBodyLab::add_skin_slider(Control *p_parent, const String &p_text, const StringName &p_key, double p_low, double p_high, double p_value) {
	Label *label = make_label(p_parent, p_text + String(": ") + two_decimals(p_value));
	HSlider *slider = make_slider(p_low, p_high, (p_high - p_low) / 100.0, p_value);
	slider->connect("value_changed", Callable(this, "_on_skin_value").bind(p_key, label, p_text));
	p_parent->add_child(slider);
	skin_sliders[p_key] = slider;
}

void HumanBodyLab::build_ui() {
	make_fps_label();
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	ui_layer = layer;
	layer->set_visible(!(spin || osc_period > 0.0 || hide_panel));
	PanelContainer *panel_node = memnew(PanelContainer);
	panel_node->set_position(Vector2(16.0f, 16.0f));
	panel_node->set_theme(panel_theme());
	layer->add_child(panel_node);
	panel = panel_node;
	// many controls: the panel scrolls
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_custom_minimum_size(Vector2(460.0f, 840.0f));
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	panel_node->add_child(scroll);
	MarginContainer *margin = memnew(MarginContainer); // (room between the controls and the scroll bar)
	margin->add_theme_constant_override("margin_right", 14);
	scroll->add_child(margin);
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_custom_minimum_size(Vector2(410.0f, 0.0f));
	margin->add_child(box);
	make_label(box, "Human body lab");
	HBoxContainer *gender_row = make_row(box);
	for (const char *name : { "Female", "Male" }) {
		Button *button = memnew(Button);
		button->set_text(name);
		button->set_toggle_mode(true);
		button->set_pressed(gender == name);
		button->connect("pressed", Callable(this, "_on_gender_button").bind(String(name)));
		button->set_name(name);
		button->add_to_group("gender_buttons");
		gender_row->add_child(button);
	}
	HBoxContainer *background_row = make_row(box);
	make_label(background_row, "Background");
	OptionButton *background_option = make_option(background_row);
	const Array backgrounds = table("BACKGROUNDS");
	for (int64_t i = 0; i < backgrounds.size(); i++) {
		background_option->add_item(backgrounds[i]);
	}
	background_option->select(backgrounds.find(background));
	background_option->connect("item_selected", Callable(this, "_on_background_selected"));
	make_label(background_row, "Clothes");
	OptionButton *clothes_option = make_option(background_row);
	clothes = clothes_name(clothes);
	for (int64_t i = 0; i < clothes_list.size(); i++) {
		clothes_option->add_item(String(clothes_list[i]).capitalize());
	}
	clothes_option->select(clothes_list.find(clothes));
	clothes_option->connect("item_selected", Callable(this, "_on_clothes_selected"));
	CheckBox *cloth_box = make_check(background_row, "Simulate", cloth_sim, Callable(this, "_on_cloth_toggled"));
	cloth_box->set_tooltip_text("Simulate the clothes as cloth: they hang, fold and swing when the body turns (about 1 ms a frame)");
	// whole characters: save everything the editor sets under a name, load one back (the lab restarts with it)
	HBoxContainer *character_row = make_row(box);
	OptionButton *characters = make_option(character_row);
	character_option = characters;
	characters->set_tooltip_text("Load a saved character");
	characters->connect("item_selected", Callable(this, "_on_character_selected"));
	LineEdit *name_edit = memnew(LineEdit);
	character_name_edit = name_edit;
	name_edit->set_placeholder("Character name");
	name_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	name_edit->set_text(character_name);
	character_row->add_child(name_edit);
	make_button(character_row, "Save", Callable(this, "_on_save_pressed"), "Save the whole character (body, face, skin, eyes, brows, hair, beard) under this name");
	make_button(character_row, "Delete", Callable(this, "_on_delete_character"), "Delete the saved character with this name");
	make_button(character_row, "Random", Callable(this, "_on_random_character"), "A random character: body, face, skin, eyes, hair and beard (the lab restarts with it)");
	fill_character_list();
	// the way on: save this character, then the planet (bottom-right corner, outside the scrolling panel)
	Button *play = memnew(Button);
	play->set_theme(panel_theme());
	play->set_text("Save and continue to the planet");
	play->set_tooltip_text("Save this character (under the name above, \"player\" when empty), then create the planet and walk it as this character");
	play->set_custom_minimum_size(Vector2(320.0f, 56.0f));
	play->set_anchors_and_offsets_preset(Control::PRESET_BOTTOM_RIGHT, Control::PRESET_MODE_MINSIZE, 24);
	play->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
	play->set_v_grow_direction(Control::GROW_DIRECTION_BEGIN);
	play->connect("pressed", Callable(this, "_on_save_and_continue"));
	layer->add_child(play);
	// one tab per part of the character, so the list stays short
	TabContainer *tabs = memnew(TabContainer);
	tabs->set_custom_minimum_size(Vector2(410.0f, 0.0f));
	box->add_child(tabs);
	const bool start_face = face_mode; // (adding the first tab fires tab_changed, which would turn the close-up off)
	tabs->connect("tab_changed", Callable(this, "_on_tab_changed").bind(tabs));

	VBoxContainer *body_tab = add_tab(tabs, "Body");
	add_slider(body_tab, "Height", Callable(this, "_on_height_changed"), height);
	add_slider(body_tab, "Weight", Callable(this, "_on_weight_changed"), weight);
	add_slider(body_tab, "Muscle", Callable(this, "_on_muscle_changed"), muscle);
	// one Age for the whole character: the face's age shape, the skin's wrinkles and the grey of the hair and beard
	add_value_slider(body_tab, "Age (whole character: young .. old)", -1.0, 1.0, 0.0, Callable(this, "_on_whole_age"));
	add_shape_sliders(body_tab, table("BODY_SHAPE_SLIDERS"));
	add_section_label(body_tab, "Clothes");
	add_value_slider(body_tab, "Imperfections (stains, holes)", 0.0, 1.0, cloth_flaws["imperfection"], Callable(this, "_on_cloth_flaw_changed").bind(String("imperfection")));
	add_value_slider(body_tab, "Wear (faded, dirty hems)", 0.0, 1.0, cloth_flaws["wear"], Callable(this, "_on_cloth_flaw_changed").bind(String("wear")));
	CheckBox *bumps = make_check(body_tab, "Debug: bumps heatmap (red out, blue in, 1 mm full)", bump_debug, Callable(this, "_on_bump_debug_toggled"));
	bumps->set_tooltip_text("Every garment coloured by how far it sits above or below a smoothed copy of itself: irregular bumps and dents stand out");
	bump_checks.append((int64_t)(uint64_t)bumps->get_instance_id());
	make_button(body_tab, "New flaws", Callable(this, "_on_new_flaws"), "Other stains and holes in the same amount");

	VBoxContainer *eyes_tab = add_tab(tabs, "Eyes");
	Control *eye_row = add_color_row(eyes_tab, "Eye colour", eye_color, Callable(this, "_on_eye_color_changed"));
	eye_picker = Object::cast_to<ColorPickerButton>(eye_row->get_child(1));
	HFlowContainer *swatches = memnew(HFlowContainer); // natural iris colours in one click (the picker still sets any colour)
	eyes_tab->add_child(swatches);
	const Array eye_colours = table("EYE_COLOURS");
	for (int64_t i = 0; i < eye_colours.size(); i++) {
		const Array swatch = eye_colours[i];
		make_button(swatches, swatch[0], Callable(this, "_on_eye_swatch").bind(swatch[1]));
	}
	make_check(eyes_tab, "Different colour per eye", different_eyes, Callable(this, "_on_different_eyes_toggled"));
	Control *second = add_color_row(eyes_tab, "Second eye colour", eye_color_other, Callable(this, "_on_eye_color_other_changed"));
	second_eye_row = second;
	second->set_visible(different_eyes);
	add_range_slider(eyes_tab, "Iris size", 18.0, 34.0, iris_deg, Callable(this, "_on_iris_changed"));
	add_range_slider(eyes_tab, "Pupil size", 0.15, 0.7, pupil, Callable(this, "_on_pupil_changed"));
	add_range_slider(eyes_tab, "Sclera tint (yellowing)", 0.0, 1.0, sclera_tint, Callable(this, "_on_sclera_changed"));
	add_range_slider(eyes_tab, "Visible veins", 0.0, 1.0, veins, Callable(this, "_on_veins_changed"));

	VBoxContainer *brows_tab = add_tab(tabs, "Brows");
	HBoxContainer *brow_row = make_row(brows_tab);
	make_label(brow_row, "Brow style");
	OptionButton *brow_style = make_option(brow_row);
	const Array brow_styles = table("BROW_STYLES");
	for (int64_t i = 0; i < brow_styles.size(); i++) {
		const Array entry = brow_styles[i];
		brow_style->add_item(entry[0]);
		if (String(entry[1]) == face_hair_suffix) {
			brow_style->select(brow_style->get_item_count() - 1);
		}
	}
	brow_style->connect("item_selected", Callable(this, "_on_brow_style"));
	add_color_row(brows_tab, "Brow and lash colour", hair_color, Callable(this, "_on_hair_color_changed"));
	add_range_slider(brows_tab, "Brow density", 0.2, 1.0, brow_density, Callable(this, "_on_brow_density_changed"));
	add_range_slider(brows_tab, "Brow height (mm over the layout)", -4.0, 10.0, brow_height_mm, Callable(this, "_on_brow_height_changed"));
	add_range_slider(brows_tab, "Brow and lash hair thickness", 0.5, 1.5, brow_thickness, Callable(this, "_on_brow_thickness_changed"));
	add_range_slider(brows_tab, "Lash length", 0.5, 1.5, lash_length, Callable(this, "_on_lash_length_changed"));
	add_range_slider(brows_tab, "Lash curl", 0.0, 1.0, lash_curl, Callable(this, "_on_lash_curl_changed"));

	// head hair: the style and look in one tab, the amount of hair (and its cost) below
	VBoxContainer *hair_tab = add_tab(tabs, "Hair");
	HBoxContainer *presets = make_row(hair_tab);
	make_label(presets, "Hairstyle");
	OptionButton *preset_option = make_option(presets);
	hair_preset_option = preset_option;
	preset_option->connect("item_selected", Callable(this, "_on_preset_index"));
	fill_hairstyle_dropdown();
	make_button(presets, "Reset", Callable(this, "_on_hair_reset"), "Reset the hair settings to the body's default style");
	HBoxContainer *save_row = make_row(hair_tab);
	LineEdit *style_edit = memnew(LineEdit);
	style_name_edit = style_edit;
	style_edit->set_placeholder("Name for your hairstyle");
	style_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	save_row->add_child(style_edit);
	make_button(save_row, "Save as...", Callable(this, "_on_save_style_pressed"), "Save the hair settings and zones as your own hairstyle (not the colour)");
	style_delete_button = make_button(save_row, "Delete", Callable(this, "_on_delete_style"), "Delete the saved hairstyle shown above");
	// hair zones: the sliders below edit the whole head or one zone
	HBoxContainer *zone_row = make_row(hair_tab);
	make_label(zone_row, "Editing");
	OptionButton *zones_option = make_option(zone_row);
	zone_option = zones_option;
	zones_option->add_item("Whole head");
	const Array zones = table("ZONES");
	for (int64_t i = 0; i < zones.size(); i++) {
		zones_option->add_item(((Array)zones[i])[1]);
	}
	zones_option->connect("item_selected", Callable(this, "_on_zone_selected"));
	zone_reset_button = make_button(zone_row, "Reset zone", Callable(this, "_on_zone_reset"), "This zone follows the whole head again");
	zone_show_check = make_check(hair_tab, "Show the zone (tint its hair)", true, Callable(this, "_on_zone_show"));
	add_hair_slider(hair_tab, "Hair amount (in this zone; 0 = no hair)", "amount", 0.0, 1.0);
	HBoxContainer *colour_row = make_row(hair_tab); // natural colours only (no free colour picker)
	make_label(colour_row, "Hair colour");
	OptionButton *colour_option = make_option(colour_row);
	hair_colour_option = colour_option;
	const Array hair_colours = table("HAIR_COLOURS");
	for (int64_t i = 0; i < hair_colours.size(); i++) {
		const Array swatch = hair_colours[i];
		const Ref<Image> image = Image::create(16, 16, false, Image::FORMAT_RGB8);
		image->fill(swatch[1]);
		colour_option->add_icon_item(ImageTexture::create_from_image(image), swatch[0]);
	}
	colour_option->add_item("Custom"); // (a saved character or --hair-colour= with a colour not in the list)
	colour_option->set_item_disabled(hair_colours.size(), true);
	colour_option->connect("item_selected", Callable(this, "_on_colour_selected"));
	sync_hair_colour_option();
	hair_grey_slider = add_value_slider(hair_tab, "Grey hair (salt and pepper)", 0.0, 1.0, hair_grey, Callable(this, "_on_hair_grey_changed"));
	wet_slider = add_value_slider(hair_tab, "Wet look (dark, thin sharp highlights)", 0.0, 1.0, wet, Callable(this, "_on_wet_changed"));
	struct HairRow {
		const char *text;
		const char *key;
		double low, high;
	};
	const HairRow shape_rows[] = { { "Length", "length", 0.0, 0.35 }, { "Volume", "volume", 0.0, 2.2 }, { "Curl", "curl", 0.0, 1.0 }, { "Fringe (front falls forward)", "fringe", 0.0, 1.0 },
		{ "Combed back (0 = away from the crown)", "sweep", 0.0, 1.0 }, { "Hugs the head (follows the skull)", "hug", 0.0, 1.0 }, { "Quiff (front lifts and rolls back)", "quiff", 0.0, 1.0 },
		{ "Swept to one side (away from the parting)", "swept", 0.0, 1.0 }, { "Spikes (stands off the skin)", "spike", 0.0, 1.0 }, { "Parting", "parting", -1.0, 1.0 }, { "Fall (gravity)", "gravity", 0.0, 2.0 },
		{ "Messy (locks differ and cross)", "messy", 0.0, 1.0 }, { "Wave (a slow wave in every hair)", "wave", 0.0, 1.0 }, { "Clumping (lived-in: hairs gather into locks)", "clumping", 0.0, 1.0 },
		{ "Gaps (patches without locks, tighter clumps)", "gaps", 0.0, 1.0 }, { "Wisps (long loose wavy hairs)", "wisps", 0.0, 1.0 }, { "Tousle (locks on top lift and arch)", "tousle", 0.0, 1.0 },
		{ "Longer behind (layers)", "back_length", 0.0, 1.0 }, { "Fringe strips (separate strips with gaps)", "strips", 0.0, 1.0 }, { "Sides and back shorter", "side_trim", 0.0, 1.0 } };
	for (const HairRow &row : shape_rows) {
		add_hair_slider(hair_tab, row.text, row.key, row.low, row.high);
	}
	add_range_slider(hair_tab, "Hair shine", 0.0, 1.0, 0.0, Callable(this, "_on_hair_shine_changed"));
	make_button(hair_tab, "New hair (other dice)", Callable(this, "_on_new_hair_seed"));
	add_section_label(hair_tab, "Amount of hair");

	VBoxContainer *skin_tab = add_tab(tabs, "Skin");
	make_label(skin_tab, "Skin (CC0 MakeHuman textures)");
	HFlowContainer *skin_buttons = memnew(HFlowContainer);
	skin_tab->add_child(skin_buttons);
	make_button(skin_buttons, "Flat colour", Callable(this, "_on_skin_chosen").bind(String()));
	const Array skin_files = table("SKIN_FILES");
	for (int64_t i = 0; i < skin_files.size(); i++) {
		const Array entry = skin_files[i];
		make_button(skin_buttons, entry[0], Callable(this, "_on_skin_chosen").bind(String(entry[1])));
	}
	add_section_label(skin_tab, "Skin detail (on any skin)");
	const Array details = table("SKIN_DETAIL");
	for (int64_t i = 0; i < details.size(); i++) {
		const Array entry = details[i];
		const StringName key = entry[1];
		double start = skin_values.get(key, entry[4]);
		if (key == StringName("shave_shadow") && !skin_shave_set) {
			start = gender == "Male" ? 0.75 : 0.0;
		}
		add_skin_slider(skin_tab, entry[0], key, entry[2], entry[3], start);
	}
	add_section_label(skin_tab, "Makeup");
	const Array makeup = table("MAKEUP");
	for (int64_t i = 0; i < makeup.size(); i++) {
		const Array entry = makeup[i];
		const StringName amount = entry[1];
		add_skin_slider(skin_tab, entry[0], amount, 0.0, 1.0, skin_values.get(amount, 0.0));
		const StringName colour = entry[2];
		if (colour != StringName()) {
			add_color_row(skin_tab, String(entry[0]) + String(" colour"), skin_values.get(colour, entry[3]), Callable(this, "_on_skin_colour").bind(colour));
		}
	}
	make_check(skin_tab, "Show the skin zones (debug colours)", (int64_t)skin_values.get(StringName("skin_debug"), 0) != 0, Callable(this, "_on_skin_debug"));

	VBoxContainer *face_tab = add_tab(tabs, "Face");
	HBoxContainer *face_buttons = make_row(face_tab);
	make_button(face_buttons, "Random face", Callable(this, "_on_random_face"), "A new random face (every face slider, mostly small changes)");
	make_button(face_buttons, "Reset face", Callable(this, "_on_reset_face"));
	add_shape_sliders(face_tab, table("FACE_SLIDERS"));

	VBoxContainer *feet_tab = add_tab(tabs, "Feet");
	add_shape_sliders(feet_tab, table("FEET_SHAPE_SLIDERS"));
	feet_label = make_label(feet_tab, "");
	VBoxContainer *feet_debug = memnew(VBoxContainer); // (debug fields, hidden unless the lab is started with --bumps)
	feet_debug->set_visible(bump_debug);
	feet_tab->add_child(feet_debug);
	CheckBox *feet_bumps = make_check(feet_debug, "Debug: bumps heatmap (red out, blue in, 1 mm full)", bump_debug, Callable(this, "_on_bump_debug_toggled"));
	feet_bumps->set_tooltip_text("Every garment coloured by how far it sits above or below a smoothed copy of itself (--bump-range=m sets the full colour)");
	bump_checks.append((int64_t)(uint64_t)feet_bumps->get_instance_id());
	add_value_slider(feet_debug, "Heatmap range (mm for full colour)", 0.1, 3.0, CLAMP(bump_range * 1000.0, 0.1, 3.0), Callable(this, "_on_bump_range_changed"));
	add_value_slider(feet_debug, "Heatmap detail (smoothing passes: fewer = finer, about 1 cm at 12)", 2.0, 60.0, (double)bump_passes, Callable(this, "_on_bump_passes_changed"));
	update_feet_readout();

	VBoxContainer *beard = add_tab(tabs, "Beard"); // (the colour of the beard is the hair colour)
	beard_tab = beard;
	add_hair_slider(beard, "Beard length", "beard_length", 0.0, 0.1); // (0 is shaved)
	HFlowContainer *beard_styles = memnew(HFlowContainer);
	beard->add_child(beard_styles);
	const Array styles = table("BEARD_STYLES");
	for (int64_t i = 0; i < styles.size(); i++) {
		const Array entry = styles[i];
		make_button(beard_styles, entry[0], Callable(this, "_on_beard_style").bind(entry));
	}
	beard_grey_slider = add_value_slider(beard, "Greying (grey locks)", 0.0, 1.0, beard_grey, Callable(this, "_on_beard_grey_changed"));
	add_value_slider(beard, "Ginger locks", 0.0, 1.0, beard_ginger, Callable(this, "_on_beard_ginger_changed"));
	add_hair_slider(beard, "Beard curl (0 straight .. 1 tight curls)", "beard_curl", 0.0, 1.0);
	add_hair_slider(beard, "Neck beard (under the jaw)", "neck_beard", 0.0, 1.0);
	make_check(beard, "Debug: show beard follicles (hair roots), hide hair", beard_follicles_shown, Callable(this, "_on_beard_follicles_toggled"));
	make_check(beard, "Debug: mark the beard area (regions)", beard_area_shown, Callable(this, "_on_beard_area_toggled"));
	add_section_label(beard, "Body hair");
	const char *body_rows[][2] = { { "Body hair amount (0 = none)", "amount" }, { "Chest", "chest" }, { "Belly line", "belly" }, { "Back", "back" }, { "Arms", "arms" }, { "Legs", "legs" }, { "Armpits", "armpits" }, { "Body hair curl", "curl" } };
	for (const auto &row : body_rows) {
		add_value_slider(beard, row[0], 0.0, 1.0, body_hair[row[1]], Callable(this, "_on_body_hair_changed").bind(String(row[1])));
	}
	add_value_slider(beard, "Body hair length (mm)", 3.0, 40.0, (double)body_hair["length"] * 1000.0, Callable(this, "_on_body_hair_length_changed"));

	// (the amount of hair and its motion are at the end of the Hair tab)
	add_hair_slider(hair_tab, "Guide locks (how many places hair grows from)", "locks", 200.0, 6000.0);
	add_hair_slider(hair_tab, "Individual hairs per lock (0 = ribbons)", "strands", 0.0, 96.0);
	add_hair_slider(hair_tab, "Points per hair (0 = auto; fewer = cheaper)", "points", 0.0, 16.0);
	add_hair_slider(hair_tab, "Hair spread (clump)", "clump", 0.0, 0.02);
	add_hair_slider(hair_tab, "Hair thickness (metres; real hair is 0.00007)", "strand_width", 0.00005, 0.003);
	add_range_slider(hair_tab, "Hair density", 0.3, 1.0, head_hair_density, Callable(this, "_on_head_hair_density_changed"));
	add_section_label(hair_tab, "Motion");
	add_range_slider(hair_tab, "Wind", 0.0, 0.08, wind, Callable(this, "_on_wind_changed"));
	add_range_slider(hair_tab, "Hair weight (1 = normal)", 0.5, 2.0, hair_weight, Callable(this, "_on_hair_weight_changed"));
	add_range_slider(hair_tab, "Friction on small movements", 0.0, 0.5, hair_friction, Callable(this, "_on_hair_friction_changed"));
	add_range_slider(hair_tab, "Bending stiffness (keeps its shape)", 0.0, 1.0, hair_bend, Callable(this, "_on_hair_bend_changed"));
	add_range_slider(hair_tab, "Local shape (curve holds along the strand)", 0.0, 1.0, hair_local, Callable(this, "_on_hair_local_changed"));
	make_check(hair_tab, "Extra locks at hairline, part, crown (fills gaps, uneven)", (double)hair_style["extras"] > 0.5, Callable(this, "_on_extras_toggled"));
	make_check(hair_tab, "Show follicles (hair roots), hide hair", show_follicles, Callable(this, "_on_follicles_toggled"));
	make_check(hair_tab, "Debug: scalp regions and growth direction (arrows)", scalp_debug_shown, Callable(this, "_on_scalp_debug_toggled"));
	add_range_slider(hair_tab, "Crown patch under the hair (0 = none)", 0.0, 1.0, scalp_layer, Callable(this, "_on_scalp_layer_changed"));
	add_range_slider(hair_tab, "Max swing (share of the length)", 0.05, 1.5, hair_max_swing, Callable(this, "_on_hair_max_swing_changed"));
	add_range_slider(hair_tab, "Tip stiffness (springiness)", 0.0, 0.5, hair_tip, Callable(this, "_on_hair_tip_changed"));
	add_range_slider(hair_tab, "Air drag (swing slows down)", 0.0, 0.6, hair_air, Callable(this, "_on_hair_air_changed"));
	add_range_slider(hair_tab, "Strand damping (stops wobble)", 0.0, 1.0, hair_strand_damp, Callable(this, "_on_hair_strand_damp_changed"));
	add_range_slider(hair_tab, "Root stiffness (less swing near the head)", 0.1, 0.9, hair_root_stiffness, Callable(this, "_on_hair_root_stiffness_changed"));
	make_button(hair_tab, "Shake head (swing the hair)", Callable(this, "_on_shake_pressed"));
	for (int i = 0; i < tabs->get_child_count(); i++) {
		if (String(tabs->get_child(i)->get_name()) == start_tab) {
			tabs->set_current_tab(i);
		}
	}
	if (start_face && start_tab.is_empty()) {
		tabs->set_current_tab(1); // --face: start on the Eyes tab (the close-up follows the tab)
	}
	readout = make_label(box, "");
}

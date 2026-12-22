// HumanBodyLab: saved characters, the face sliders and the random character and face.
#include "human_body_lab_native.h"

#include "character_store_native.h"
#include "human_lab_random_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cstdio>

using namespace godot;

// Everything the editor sets, as one Dictionary (CharacterStore saves it; HumanAvatar builds the player from it).
Dictionary HumanBodyLab::character_state() const {
	const Variant shine = head_hair_material.is_valid() ? head_hair_material->get_shader_parameter("shine") : Variant();
	Dictionary state;
	state["gender"] = gender;
	state["height"] = height;
	state["weight"] = weight;
	state["muscle"] = muscle;
	state["face_values"] = face_values.duplicate();
	state["skin_file"] = skin_file;
	state["skin_values"] = skin_values.duplicate();
	state["skin_shave_set"] = skin_shave_set;
	state["eye_color"] = eye_color;
	state["eye_color_other"] = eye_color_other;
	state["different_eyes"] = different_eyes;
	state["iris_deg"] = iris_deg;
	state["pupil"] = pupil;
	state["sclera_tint"] = sclera_tint;
	state["veins"] = veins;
	state["brow_style"] = face_hair_suffix;
	state["brow_density"] = brow_density;
	state["brow_height"] = brow_height_mm;
	state["brow_thickness"] = brow_thickness;
	state["lash_length"] = lash_length;
	state["lash_curl"] = lash_curl;
	state["brow_color"] = hair_color;
	state["brow_given"] = brow_given;
	state["hair_color"] = head_hair_color;
	state["tip_color"] = tip_color;
	state["tip_mix"] = tip_mix;
	state["hair_preset"] = hair_preset_name;
	state["hair_style"] = hair_style.duplicate();
	state["hair_zones"] = hair_zones.duplicate(true);
	state["wet"] = wet;
	state["scalp_layer"] = scalp_layer;
	state["target_hairs"] = target_hairs;
	state["beard_grey"] = beard_grey;
	state["beard_ginger"] = beard_ginger;
	state["body_hair"] = body_hair.duplicate();
	state["clothes"] = clothes;
	state["cloth_flaws"] = cloth_flaws.duplicate();
	state["hair_density"] = head_hair_density;
	state["hair_grey"] = hair_grey;
	state["brow_grey"] = brow_grey;
	state["shine"] = shine.get_type() != Variant::NIL ? (double)shine : 0.25;
	return state;
}

// Sets the lab's variables from a saved state (before the panel and materials are built). Missing entries keep the defaults.
void HumanBodyLab::apply_character_state(const Dictionary &s) {
	auto number = [&s](const char *key, double &value) { value = s.get(key, value); };
	auto text = [&s](const char *key, String &value) { value = String(s.get(key, value)); };
	auto flag = [&s](const char *key, bool &value) { value = s.get(key, value); };
	auto colour = [&s](const char *key, Color &value) {
		const Variant found = s.get(key, Variant());
		if (found.get_type() == Variant::COLOR) {
			value = found;
		}
	};
	auto dictionary = [&s](const char *key) {
		const Variant found = s.get(key, Variant());
		return found.get_type() == Variant::DICTIONARY ? (Dictionary)found : Dictionary();
	};
	auto is_dictionary = [&s](const char *key) { return s.get(key, Variant()).get_type() == Variant::DICTIONARY; };
	const String saved_gender = String(s.get("gender", gender));
	if (saved_gender == "Female" || saved_gender == "Male") {
		gender = String(s["gender"]);
	}
	number("height", height);
	number("weight", weight);
	number("muscle", muscle);
	if (is_dictionary("face_values")) {
		face_values = dictionary("face_values").duplicate();
	}
	text("skin_file", skin_file);
	if (is_dictionary("skin_values")) {
		skin_values = dictionary("skin_values").duplicate();
	}
	flag("skin_shave_set", skin_shave_set);
	colour("eye_color", eye_color);
	colour("eye_color_other", eye_color_other);
	colour("brow_color", hair_color);
	colour("hair_color", head_hair_color);
	colour("tip_color", tip_color);
	flag("different_eyes", different_eyes);
	number("iris_deg", iris_deg);
	number("pupil", pupil);
	number("sclera_tint", sclera_tint);
	number("veins", veins);
	text("brow_style", face_hair_suffix);
	number("brow_density", brow_density);
	number("brow_height", brow_height_mm);
	number("brow_thickness", brow_thickness);
	number("lash_length", lash_length);
	number("lash_curl", lash_curl);
	flag("brow_given", brow_given);
	number("tip_mix", tip_mix);
	text("hair_preset", hair_preset_name);
	if (is_dictionary("hair_style")) {
		const Dictionary style = dictionary("hair_style");
		const Array keys = style.keys();
		for (int64_t i = 0; i < keys.size(); i++) {
			hair_style[keys[i]] = style[keys[i]];
		}
	}
	number("wet", wet);
	hair_style[StringName("wet")] = wet;
	number("scalp_layer", scalp_layer);
	target_hairs = s.get("target_hairs", target_hairs);
	number("shine", shine_override);
	number("beard_grey", beard_grey);
	auto merge = [&](const char *key, Dictionary &into) {
		const Dictionary from = dictionary(key);
		const Array keys = from.keys();
		for (int64_t i = 0; i < keys.size(); i++) {
			if (into.has(keys[i])) {
				into[keys[i]] = (double)from[keys[i]];
			}
		}
	};
	merge("cloth_flaws", cloth_flaws);
	if (s.get("clothes", Variant()).get_type() == Variant::STRING) {
		clothes = clothes_name(s["clothes"]); // (older saves say "Villager")
	}
	merge("body_hair", body_hair);
	number("beard_ginger", beard_ginger);
	number("hair_density", head_hair_density);
	number("hair_grey", hair_grey);
	number("brow_grey", brow_grey);
	if (is_dictionary("hair_zones")) {
		character_zones_pending = dictionary("hair_zones").duplicate(true);
	}
}

// A random character (same gender): made here and loaded the way a saved one is (the lab restarts with it).
void HumanBodyLab::on_random_character() {
	Dictionary tables_for_it;
	Array shapes = ((Array)table("FACE_SLIDERS")).duplicate();
	shapes.append_array(table("BODY_SHAPE_SLIDERS"));
	tables_for_it["shapes"] = shapes;
	tables_for_it["hair_colours"] = table("HAIR_COLOURS");
	tables_for_it["eye_colours"] = table("EYE_COLOURS");
	tables_for_it["brow_styles"] = table("BROW_STYLES");
	tables_for_it["beard_styles"] = table("BEARD_STYLES");
	const Dictionary made = HumanLabRandom::character(character_state(), gender, body_hair, tables_for_it);
	Engine::get_singleton()->set_meta("lab_pending_random", made["pending"]);
	Engine::get_singleton()->set_meta("lab_pending_character", made["state"]);
	Engine::get_singleton()->set_meta("lab_pending_name", String());
	get_tree()->reload_current_scene();
}

void HumanBodyLab::fill_character_list() {
	if (character_option == nullptr) {
		return;
	}
	character_option->clear();
	character_option->add_item("Load a character...");
	const PackedStringArray names = CharacterStore::list_characters(characters_dir);
	for (int i = 0; i < names.size(); i++) {
		character_option->add_item(names[i]);
		if (names[i] == character_name) {
			character_option->select(character_option->get_item_count() - 1);
		}
	}
}

void HumanBodyLab::save_character(const String &p_name) {
	const String clean = HairStyleStore::clean_name(p_name);
	if (clean.is_empty()) {
		return;
	}
	if (CharacterStore::save_character(characters_dir, clean, character_state()) == OK) {
		character_name = clean;
		fill_character_list();
		UtilityFunctions::print("HUMAN_LAB saved character ", clean, " in ", characters_dir);
	}
}

void HumanBodyLab::on_save_pressed() {
	save_character(character_name_edit->get_text());
}

// The game's way on from the editor: save the character, make it the player's and open the planet lab's start menu.
void HumanBodyLab::on_save_and_continue() {
	String clean = HairStyleStore::clean_name(character_name_edit->get_text());
	if (clean.is_empty()) {
		clean = "player";
	}
	save_character(clean);
	if (CharacterStore::load_character(characters_dir, clean).is_empty()) {
		UtilityFunctions::push_error("The character could not be saved; staying in the editor");
		return;
	}
	if (Node *profile = get_node_or_null(NodePath("/root/PlayerProfile"))) {
		profile->call("set_human_character", clean);
	}
	get_tree()->change_scene_to_file("res://tests/manual/planet/planet_lab.tscn");
}

void HumanBodyLab::on_character_selected(int64_t p_index) {
	if (p_index <= 0) {
		return;
	}
	reload_with_saved(character_option->get_item_text((int32_t)p_index));
}

void HumanBodyLab::on_delete_character() {
	const String clean = HairStyleStore::clean_name(character_name_edit->get_text());
	if (clean.is_empty()) {
		return;
	}
	CharacterStore::delete_character(characters_dir, clean);
	if (clean == character_name) {
		character_name = String();
	}
	fill_character_list();
}

void HumanBodyLab::on_whole_age(double p_value) {
	auto set_slider = [](const Dictionary &sliders, const char *key, double value) {
		if (sliders.has(StringName(key))) {
			Object::cast_to<HSlider>((Object *)sliders[StringName(key)])->set_value(value);
		}
	};
	set_slider(shape_sliders, "age_young", p_value);
	const double old = std::max(p_value, 0.0);
	set_slider(skin_sliders, "age", p_value >= 0.0 ? Math::lerp(0.1, 1.0, old) : Math::lerp(0.1, 0.0, -p_value));
	const double grey = Math::smoothstep(0.35, 1.0, old) * 0.75; // (greying starts in middle age; at the oldest a little dark hair remains)
	if (hair_grey_slider != nullptr) {
		hair_grey_slider->set_value(grey);
	}
	if (beard_grey_slider != nullptr) {
		beard_grey_slider->set_value(std::min(grey * 1.15, 1.0)); // (a beard greys a little sooner than the head)
	}
	brow_grey = grey * 0.6; // (the brows grey last)
	brow_material->set_shader_parameter("grey", brow_grey);
	lash_material->set_shader_parameter("grey", brow_grey);
}

// Every face slider moved a little (most faces near the middle, now and then a strong feature).
void HumanBodyLab::on_random_face() {
	const Array sliders = table("FACE_SLIDERS");
	for (int64_t i = 0; i < sliders.size(); i++) {
		const Array entry = sliders[i];
		if (entry.size() == 1 || !shape_sliders.has(StringName(entry[1]))) {
			continue;
		}
		const double range = entry.size() > 3 ? (double)entry[3] : 1.5;
		double value = CLAMP((double)UtilityFunctions::randfn(0.0, 0.3), -1.0, 1.0) * std::min(range, 1.0);
		if (String(entry[1]) == "age_young") {
			value = UtilityFunctions::randf_range(-0.6, 0.6);
		}
		Object::cast_to<HSlider>((Object *)shape_sliders[StringName(entry[1])])->set_value(Math::snapped(value, 0.05));
	}
}

void HumanBodyLab::on_reset_face() {
	const Array sliders = table("FACE_SLIDERS");
	for (int64_t i = 0; i < sliders.size(); i++) {
		const Array entry = sliders[i];
		if (entry.size() > 1 && shape_sliders.has(StringName(entry[1]))) {
			Object::cast_to<HSlider>((Object *)shape_sliders[StringName(entry[1])])->set_value(0.0);
		}
	}
}

void HumanBodyLab::on_face_slider(double p_value, const Array &p_entry, Label *p_label) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.2f", p_value);
	p_label->set_text(String(p_entry[0]) + String(": ") + String(buffer));
	face_values[StringName(p_entry[1])] = p_value < 0.0 ? -p_value : 0.0;
	face_values[StringName(p_entry[2])] = p_value > 0.0 ? p_value : 0.0;
	apply_face_shapes();
	apply();
	hair_retry = 0;
	hair_last_change_ms = (int64_t)Time::get_singleton()->get_ticks_msec();
	hair_dirty = true; // (the hair is rebuilt on the new head; while a slider moves a light preview, then the full hair)
}

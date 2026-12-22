#include "human_lab_random_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cstdint>

using namespace godot;

namespace {

const char *MALE_STYLES[] = { "Buzz", "Short", "Dapper", "Pompadour", "Side part", "Undercut", "Crew cut", "Messy crop", "Quiff", "Fade", "Bedhead", "French crop", "Slick undercut", "Ivy league", "Spiky", "Surfer",
	"Cropped waves", "Afro", "Slick back", "Curly", "Wavy medium", "Curtains", "Shaggy" };
const char *FEMALE_STYLES[] = { "Long waves", "Bob", "Long", "Pixie", "Curtains", "Wavy medium", "Feathered", "Afro", "Curly", "Shaggy", "Side fringe", "Mop top" };

double uniform() {
	return UtilityFunctions::randf();
}

double uniform(double p_from, double p_to) {
	return UtilityFunctions::randf_range(p_from, p_to);
}

int64_t whole(int64_t p_from, int64_t p_to) {
	return UtilityFunctions::randi_range(p_from, p_to);
}

int64_t index_of(int64_t p_size) {
	return (int64_t)(UtilityFunctions::randi() % p_size);
}

double spread(double p_width) {
	return CLAMP(UtilityFunctions::randfn(0.0, p_width), -1.0, 1.0);
}

} // namespace

void HumanLabRandom::_bind_methods() {
	ClassDB::bind_static_method("HumanLabRandom", D_METHOD("character", "state", "gender", "body_hair", "tables"), &HumanLabRandom::character);
}

// The order of the draws is the order of the original: a seeded run gives the same character.
Dictionary HumanLabRandom::character(const Dictionary &p_state, const String &p_gender, const Dictionary &p_body_hair, const Dictionary &p_tables) {
	Dictionary state = p_state;
	state["height"] = spread(0.35);
	state["weight"] = spread(0.35);
	state["muscle"] = spread(0.35);
	Dictionary face;
	const Array shapes = p_tables["shapes"];
	for (int64_t i = 0; i < shapes.size(); i++) {
		const Array entry = shapes[i];
		if (entry.size() == 1) {
			continue;
		}
		const double range = std::min(entry.size() > 3 ? (double)entry[3] : 1.5, 1.0);
		double value = spread(0.3) * range;
		const String low = entry[1];
		if (low == "age_young") {
			value = uniform(-0.6, 0.7);
		}
		if (low == "bust_small" && p_gender != "Female") {
			value = 0.0;
		}
		face[StringName(low)] = (-value > 0.0 ? -value : 0.0);
		face[StringName(String(entry[2]))] = (value > 0.0 ? value : 0.0);
	}
	state["face_values"] = face;
	// skin: any tone, an undertone, freckles now and then on light skin; the flat colour (the tone shows)
	const double tone = uniform();
	Dictionary skin = ((Dictionary)state["skin_values"]).duplicate();
	skin[StringName("skin_tone")] = tone;
	skin[StringName("undertone")] = uniform(-0.35, 0.6); // (a strong pink undertone with the default redness made a red nose)
	double freckles = 0.0;
	if (tone < 0.35 && uniform() < 0.3) {
		freckles = uniform(0.2, 0.7);
	}
	skin[StringName("freckles")] = freckles;
	skin[StringName("age")] = CLAMP(0.15 + 0.6 * (double)face[StringName("age_old")], 0.0, 1.0);
	state["skin_values"] = skin;
	state["skin_file"] = "";
	// hair and eyes: darker skin mostly has dark hair and brown eyes; no grey or white here (greying comes with age)
	const bool dark = tone > 0.55 && uniform() < 0.9;
	const Array hair_colours = p_tables["hair_colours"];
	const int64_t hair = dark ? whole(0, 1) : whole(0, hair_colours.size() - 3);
	state["hair_color"] = ((Array)hair_colours[hair])[1];
	state["brow_given"] = false;
	state.erase("brow_color");
	const Array eye_colours = p_tables["eye_colours"];
	const int64_t eye = (dark || uniform() < 0.45) ? whole(0, 1) : index_of(eye_colours.size());
	state["eye_color"] = ((Array)eye_colours[eye])[1];
	const Array brows = p_tables["brow_styles"];
	state["brow_style"] = String(((Array)brows[index_of(brows.size())])[1]);
	state["hair_zones"] = Dictionary();
	const double old = UtilityFunctions::smoothstep(0.35, 1.0, (double)face[StringName("age_old")]);
	state["hair_grey"] = old * 0.75;
	const bool male = p_gender == "Male";
	const Array beards = p_tables["beard_styles"];
	// a beard for half the men; otherwise "None" (index 0), so the last character's beard and its grey / ginger do not carry over
	int64_t beard = 0;
	if (male && uniform() < 0.5) {
		beard = whole(1, beards.size() - 1);
	}
	const bool female = p_gender == "Female";
	const char *const *styles = female ? FEMALE_STYLES : MALE_STYLES;
	const int64_t style_count = female ? (int64_t)std::size(FEMALE_STYLES) : (int64_t)std::size(MALE_STYLES);
	Dictionary pending;
	pending["preset"] = String(styles[index_of(style_count)]);
	pending["beard"] = beard;
	state["beard_grey"] = beard > 0 ? std::min((double)state["hair_grey"] * 1.15, 1.0) : 0.0;
	state["beard_ginger"] = 0.0;
	Dictionary flaws;
	flaws["seed"] = (double)index_of(10000);
	flaws["imperfection"] = uniform(0.1, 0.9);
	flaws["wear"] = uniform(0.2, 0.9); // (a villager's clothes: some new, some old)
	state["cloth_flaws"] = flaws;
	if (male) {
		// body hair: from none to hairy (most men in between), the length and curl of their own
		Dictionary body_hair = p_body_hair.duplicate();
		const double first = uniform(0.0, 1.0);
		body_hair["amount"] = CLAMP(first * uniform(0.3, 1.0), 0.0, 1.0);
		double back = 0.0;
		if (uniform() < 0.4) {
			back = uniform(0.0, 0.6);
		}
		body_hair["back"] = back;
		body_hair["length"] = uniform(0.008, 0.02);
		body_hair["curl"] = uniform(0.1, 0.8);
		state["body_hair"] = body_hair;
	}
	Dictionary out;
	out["state"] = state;
	out["pending"] = pending;
	return out;
}

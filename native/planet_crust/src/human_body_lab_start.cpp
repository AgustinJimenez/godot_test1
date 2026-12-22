// HumanBodyLab: the bindings, the start and the command line.
#include "human_body_lab_native.h"

#include "character_store_native.h"
#include "human_hair_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

#include "human_body_lab_tables.inc"

namespace {

// What survives the scene reload that loads a character (the script's static variables).
Variant kept(const char *p_name, const Variant &p_default) {
	Engine *engine = Engine::get_singleton();
	return engine->has_meta(p_name) ? engine->get_meta(p_name) : p_default;
}

double number(const String &p_arg, const char *p_prefix) {
	return p_arg.trim_prefix(p_prefix).to_float();
}

} // namespace

HumanBodyLab::HumanBodyLab() {}

void HumanBodyLab::load_tables() {
	String text;
	for (const char *chunk : LAB_TABLES) {
		text += String::utf8(chunk);
	}
	tables = UtilityFunctions::str_to_var(text);
}

bool HumanBodyLab::preset_exists(const String &p_name) const {
	return ((Dictionary)table("HAIR_PRESETS")).has(p_name);
}

void HumanBodyLab::_notification(int p_what) {
	// (the hair is built on a worker thread that writes into this node: wait for it before going away)
	if (p_what == NOTIFICATION_PREDELETE && hair_task_id >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(hair_task_id);
		hair_task_id = -1;
	}
}

void HumanBodyLab::_ready() {
	load_tables();
	body_hair = Dictionary();
	const char *keys[] = { "amount", "chest", "belly", "back", "arms", "legs", "armpits", "length", "curl" };
	const double values[] = { 0.3, 1.0, 1.0, 0.3, 1.0, 1.0, 1.0, 0.012, 0.4 };
	for (int i = 0; i < 9; i++) {
		body_hair[keys[i]] = values[i];
	}
	cloth_flaws["seed"] = 1.0;
	cloth_flaws["imperfection"] = 0.5;
	cloth_flaws["wear"] = 0.5;
	osc_rng.instantiate();
	flash_log_on = OS::get_singleton()->get_cmdline_user_args().has("--flash-log");
	get_viewport()->set_msaa_3d(Viewport::MSAA_4X); // hair-thin strands alias into dots without it (the Forest background uses FXAA instead)
	hair_style = HumanHair::default_params();
	hair_style["beard_length"] = 0.0; // (shaved until a beard style or the length slider says otherwise)
	hair_style["extras"] = 0.0; // only the evenly spaced follicles
	hair_style["locks"] = 4200; // follicles: with 40 hairs each, about 150,000 hairs
	const Dictionary dapper = ((Dictionary)table("HAIR_PRESETS"))["Dapper"];
	const Array dapper_keys = dapper.keys();
	for (int64_t i = 0; i < dapper_keys.size(); i++) {
		hair_style[dapper_keys[i]] = dapper[dapper_keys[i]];
	}
	hair_style["amount"] = 1.0; // (only zones change it; the whole head has all its hair)
	hair_defaults = hair_style.duplicate();
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		parse_argument(args[i]);
	}
	Dictionary pending = kept("lab_pending_character", Dictionary());
	if (!load_character_arg.is_empty()) {
		pending = CharacterStore::load_character(characters_dir, load_character_arg);
		if (!pending.is_empty()) {
			character_name = load_character_arg;
		}
	}
	if (!pending.is_empty()) {
		apply_character_state(pending);
		Engine::get_singleton()->set_meta("lab_pending_character", Dictionary());
		const String pending_name = kept("lab_pending_name", String());
		if (!pending_name.is_empty()) {
			character_name = pending_name;
			Engine::get_singleton()->set_meta("lab_pending_name", String());
		}
	}
	build_environment();
	build_material();
	build_ui();
	if (!pending_saved_style.is_empty()) {
		on_hair_preset(pending_saved_style);
	}
	int64_t random_beard = -1;
	const Dictionary pending_random = kept("lab_pending_random", Dictionary());
	if (!pending_random.is_empty()) {
		on_hair_preset(pending_random["preset"]);
		random_beard = pending_random.get("beard", -1);
		Engine::get_singleton()->set_meta("lab_pending_random", Dictionary());
	}
	// (after a saved style, before the body is set: that starts the first hair build)
	const PackedStringArray zones = hair_zone_arg.split(",", false);
	for (int i = 0; i < zones.size(); i++) {
		const PackedStringArray parts = zones[i].split(":");
		if (parts.size() == 3) {
			Dictionary zone = hair_zones.get(parts[0], Dictionary());
			zone[StringName(parts[1])] = parts[2].to_float();
			hair_zones[parts[0]] = zone;
		}
	}
	const Array lods = table("HAIR_LODS");
	if (lod_forced < 0) {
		// (the first hair is built for the starting distance: no full hair first and then a cheaper one)
		lod = std::min(std::max(lod_for_distance(distance), (int64_t)0), (int64_t)lods.size() - 1);
		strand_scale = CLAMP(strand_scale * (double)((Array)lods[lod])[0], 0.08, 3.0);
	}
	const PackedStringArray face = face_arg.split(",", false);
	for (int i = 0; i < face.size(); i++) {
		const PackedStringArray parts = face[i].split(":");
		if (parts.size() == 2) {
			face_values[StringName(parts[0])] = parts[1].to_float();
		}
	}
	set_gender(gender);
	update_beard_enabled();
	if (random_beard >= 0) {
		on_beard_style(((Array)table("BEARD_STYLES"))[random_beard]);
	}
	hair_zone_edit = zone_edit_arg; // (last: choosing a style resets it)
	if (character_zones_pending.get_type() != Variant::NIL) {
		hair_zones = character_zones_pending; // (a loaded character's zones: after the style, which clears them)
		character_zones_pending = Variant();
		hair_dirty = true;
	}
	if (test_brow_style >= 0) {
		call_deferred("_on_brow_style", test_brow_style);
	}
	if (whole_age_arg > -2.0) {
		on_whole_age(whole_age_arg);
	}
	if (random_character_seed >= 0 && !(bool)kept("lab_random_done", false)) {
		Engine::get_singleton()->set_meta("lab_random_done", true);
		UtilityFunctions::seed(random_character_seed);
		call_deferred("_on_random_character");
	}
	if (random_face_seed >= 0) {
		UtilityFunctions::seed(random_face_seed);
		on_random_face();
	}
	if (!save_character_arg.is_empty()) {
		call_deferred("_save_character", save_character_arg);
	}
	refresh_zone_ui();
	if (!save_style_arg.is_empty()) {
		save_current_style(save_style_arg);
	}
}

// --test-reload-character=<name>: load it through the panel's path (a scene reload), once.
void HumanBodyLab::reload_with_saved(const String &p_name) {
	const Dictionary state = CharacterStore::load_character(characters_dir, p_name);
	if (!state.is_empty()) {
		Engine::get_singleton()->set_meta("lab_pending_character", state);
		Engine::get_singleton()->set_meta("lab_pending_name", p_name);
		get_tree()->reload_current_scene();
	}
}

void HumanBodyLab::parse_argument(const String &a) {
	auto on = [&a](const char *prefix) { return a.begins_with(prefix); };
	auto rest = [&a](const char *prefix) { return a.trim_prefix(prefix); };
	auto pairs = [&](const char *prefix, auto apply_pair) {
		const PackedStringArray list = rest(prefix).split(",");
		for (int i = 0; i < list.size(); i++) {
			const PackedStringArray kv = list[i].split(":");
			if (kv.size() == 2) {
				apply_pair(kv[0], kv[1]);
			}
		}
	};
	const Array lods = table("HAIR_LODS");
	if (on("--capture=")) {
		capture_path = rest("--capture=");
	} else if (a == "--close") {
		distance = 1.3;
		look_y = 0.85;
	} else if (on("--height=")) {
		height = number(a, "--height=");
	} else if (a == "--tressfx") {
		tressfx = true;
	} else if (a == "--tfxlib") {
		tressfx = true;
		tfx_library = true;
	} else if (on("--tfx=")) {
		const Ref<Script> bridge = ResourceLoader::get_singleton()->load("res://tests/manual/humans/tressfx_bridge.gd");
		Dictionary options = bridge->get("options");
		pairs("--tfx=", [&options](const String &k, const String &v) { options[k] = v.to_float(); });
	} else if (on("--weight=")) {
		weight = number(a, "--weight=");
	} else if (on("--muscle=")) {
		muscle = number(a, "--muscle=");
	} else if (a == "--face") {
		distance = 0.8;
		look_y = 1.58;
		cam_y = 1.58;
		face_mode = true;
	} else if (on("--eye=")) {
		eye_color = Color::html(rest("--eye="));
	} else if (on("--distance=")) {
		distance = number(a, "--distance=");
	} else if (on("--brow=")) {
		hair_color = Color::html(rest("--brow="));
		brow_given = true;
	} else if (on("--brow-height=")) {
		brow_height_mm = number(a, "--brow-height=");
	} else if (on("--density=")) {
		brow_density = number(a, "--density=");
	} else if (a == "--solo" || a == "--solo-root") {
		solo = true;
		if (a == "--solo-root") {
			solo_root = true;
			yaw = 0.0;
		}
		hair_style[StringName("locks")] = 1;
		hair_style[StringName("strands")] = 1;
	} else if (a == "--nopanel") {
		hide_panel = true;
	} else if (on("--wiggle=")) {
		const PackedStringArray parts = rest("--wiggle=").split(",");
		wiggle = Vector2((real_t)parts[0].to_float(), parts.size() > 1 ? (real_t)parts[1].to_float() : 0.3f);
	} else if (on("--osc=")) {
		osc_period = number(a, "--osc=");
	} else if (on("--friction=")) {
		hair_friction = number(a, "--friction=");
	} else if (on("--settle=")) {
		settle_override = rest("--settle=").to_int();
	} else if (a == "--bumps") {
		bump_debug = true;
	} else if (on("--bump-passes=")) {
		bump_passes = std::max((int64_t)rest("--bump-passes=").to_int(), (int64_t)1);
	} else if (on("--bump-range=")) {
		bump_range = number(a, "--bump-range=");
	} else if (on("--tab=")) {
		start_tab = rest("--tab=");
	} else if (on("--shadow-dist=")) {
		shadow_dist = number(a, "--shadow-dist=");
	} else if (on("--shadow-bias=")) {
		shadow_bias = number(a, "--shadow-bias=");
	} else if (on("--shadow-nbias=")) {
		shadow_normal_bias = number(a, "--shadow-nbias=");
	} else if (on("--wrap=")) {
		wrap_arg = number(a, "--wrap=");
	} else if (on("--sun-gain=")) {
		sun_gain_arg = number(a, "--sun-gain=");
	} else if (a == "--env=real") {
		background = "Sky";
	} else if (on("--background=")) {
		background = rest("--background=").capitalize();
		if (!((Array)table("BACKGROUNDS")).has(background)) {
			background = "Forest";
		}
	} else if (on("--scalp-layer=")) {
		scalp_arg = number(a, "--scalp-layer=");
		scalp_layer = scalp_arg;
	} else if (on("--shadows=")) {
		shadows_arg = rest("--shadows=");
	} else if (on("--crowd=")) {
		crowd = rest("--crowd=").to_int();
	} else if (on("--fade-hold=")) {
		fade_hold = number(a, "--fade-hold=");
	} else if (on("--lod-switch=")) {
		lod_switch_to = rest("--lod-switch=").to_int();
	} else if (on("--lod=")) {
		lod_forced = rest("--lod=").to_int();
		lod = std::min(std::max(lod_forced, (int64_t)0), (int64_t)lods.size() - 1);
	} else if (on("--bench=")) {
		bench_seconds = number(a, "--bench=");
	} else if (a == "--nosim") {
		sim_enabled = false;
	} else if (a == "--spin") {
		spin = true;
	} else if (a == "--nohair") {
		hair_enabled = false;
	} else if (on("--test-brow-style=")) {
		test_brow_style = rest("--test-brow-style=").to_int();
	} else if (on("--whole-age=")) {
		whole_age_arg = number(a, "--whole-age=");
	} else if (on("--random-character=")) {
		random_character_seed = rest("--random-character=").to_int();
	} else if (on("--random-face=")) {
		random_face_seed = rest("--random-face=").to_int();
	} else if (on("--characters-dir=")) {
		characters_dir = rest("--characters-dir=");
	} else if (on("--test-reload-character=") && !(bool)kept("lab_reload_test_done", false)) {
		Engine::get_singleton()->set_meta("lab_reload_test_done", true);
		call_deferred("_reload_with_saved", rest("--test-reload-character="));
	} else if (on("--load-character=")) {
		load_character_arg = rest("--load-character=");
	} else if (on("--save-character=")) {
		save_character_arg = rest("--save-character=");
	} else if (on("--styles-dir=")) {
		styles_dir = rest("--styles-dir=");
	} else if (on("--save-style=")) {
		save_style_arg = rest("--save-style=");
	} else if (on("--hair-preset=")) {
		const String name = rest("--hair-preset=");
		if (!preset_exists(name)) {
			pending_saved_style = name; // (a saved style: applied after the arguments, when --styles-dir is known)
			return;
		}
		const Dictionary preset = ((Dictionary)table("HAIR_PRESETS"))[name];
		hair_preset_name = name;
		// what the preset does not name is off (as the button does), not what the starting style left
		for (const char *key : { "quiff", "swept", "spike", "hug", "sweep", "strands", "points", "messy", "wave", "gaps", "wisps", "strips", "back_length", "tousle" }) {
			if (!preset.has(key)) {
				hair_style[StringName(key)] = 0.0;
			}
		}
		const Array keys = preset.keys();
		for (int64_t i = 0; i < keys.size(); i++) {
			hair_style[keys[i]] = preset[keys[i]];
		}
		wet = preset.get("wet", 0.0);
		scalp_layer = preset.get("scalp_layer", 1.0);
		if (preset.has("shine") && shine_override < 0.0) {
			shine_override = preset["shine"];
		}
		target_hairs = preset.get("target_hairs", 170000);
		strand_scale = (double)target_hairs / 170000.0 * 0.6; // (the first guess: the build then learns the real value)
	} else if (on("--tip=")) {
		tip_color = Color::html(rest("--tip="));
	} else if (on("--tip-amount=")) {
		tip_mix = number(a, "--tip-amount=");
	} else if (on("--style=")) {
		pairs("--style=", [this](const String &k, const String &v) { hair_style[StringName(k)] = v.to_float(); });
	} else if (a == "--follicles") {
		show_follicles = true;
	} else if (a == "--scalp-debug") {
		scalp_debug_shown = true;
	} else if (a == "--beard-area") {
		beard_area_shown = true;
	} else if (a == "--beard-follicles") {
		beard_follicles_shown = true;
	} else if (on("--cloth-flaws=")) {
		const PackedStringArray parts = rest("--cloth-flaws=").split(",");
		cloth_flaws["imperfection"] = CLAMP(parts[0].to_float(), 0.0, 1.0);
		if (parts.size() > 1) {
			cloth_flaws["seed"] = parts[1].to_float();
		}
	} else if (a == "--cloth=off") {
		cloth_sim = false;
	} else if (on("--clothes=")) {
		clothes = clothes_name(rest("--clothes="));
	} else if (on("--body-hair=")) {
		body_hair["amount"] = CLAMP(number(a, "--body-hair="), 0.0, 1.0);
	} else if (on("--switch-gender=")) {
		switch_gender_arg = rest("--switch-gender=");
	} else if (on("--switch=")) {
		switch_preset = rest("--switch=");
	} else if (on("--face-hair=")) {
		face_hair_suffix = rest("--face-hair="); // e.g. _mf03: another brow style (preview)
	} else if (on("--mh-hair=")) {
		mh_hair = rest("--mh-hair=");
		hair_enabled = false;
	} else if (on("--face=")) {
		face_arg = rest("--face="); // --face=nose_wide:1.5,age_old:0.5
	} else if (on("--look-y=")) {
		look_y = number(a, "--look-y=");
		cam_y = look_y;
	} else if (on("--look-dy=")) {
		beard_look_dy = number(a, "--look-dy=");
	} else if (on("--beard-colour=")) {
		beard_colour_arg = rest("--beard-colour="); // --beard-colour=grey:0.5,ginger:0.3
	} else if (on("--skin=")) {
		skin_file = rest("--skin=");
	} else if (on("--skin-set=")) {
		const PackedStringArray entries = rest("--skin-set=").split(",", false);
		for (int i = 0; i < entries.size(); i++) {
			const PackedStringArray parts = entries[i].split(":");
			if (parts.size() == 2) {
				skin_values[StringName(parts[0])] = parts[1].to_float();
				if (parts[0] == "shave_shadow") {
					skin_shave_set = true;
				}
			}
		}
	} else if (on("--skin-tex=")) {
		skin_tex_path = rest("--skin-tex=");
	} else if (a == "--classic-face-hair") {
		face_hair_suffix = ""; // our own first brows and lashes
	} else if (on("--sim=")) {
		pairs("--sim=", [this](const String &k, const String &v) { sim_overrides[k] = v.to_float(); });
	} else if (on("--captureat=")) {
		capture_at = rest("--captureat=").to_int();
	} else if (on("--pitch=")) {
		pitch = number(a, "--pitch=") * Math_PI / 180.0;
	} else if (on("--yaw=")) {
		yaw = number(a, "--yaw=") * Math_PI / 180.0;
	} else if (on("--shine=")) {
		shine_override = number(a, "--shine=");
	} else if (a == "--shake") {
		shake_on_capture = true;
	} else if (on("--wind=")) {
		wind = number(a, "--wind=");
	} else if (on("--hair-colour=")) {
		head_hair_color = Color::html(rest("--hair-colour="));
	} else if (on("--strands=")) {
		hair_style[StringName("strands")] = number(a, "--strands=");
	} else if (on("--hair-set=")) {
		const PackedStringArray pair = rest("--hair-set=").split(":"); // any HumanHair parameter, e.g. --hair-set=length:0.2
		hair_style[StringName(pair[0])] = pair[1].to_float();
	} else if (on("--eye2=")) {
		eye_color_other = Color::html(rest("--eye2="));
		different_eyes = true;
	} else if (on("--iris=")) {
		iris_deg = number(a, "--iris=");
	} else if (on("--pupil=")) {
		pupil = number(a, "--pupil=");
	} else if (on("--sclera=")) {
		sclera_tint = number(a, "--sclera=");
	} else if (on("--veins=")) {
		veins = number(a, "--veins=");
	} else if (on("--ssao=")) {
		ssao_arg = rest("--ssao=");
	} else if (on("--gender=")) {
		gender = rest("--gender=");
	} else if (on("--zone-edit=")) {
		zone_edit_arg = rest("--zone-edit=");
	} else if (on("--hair-zone=")) {
		hair_zone_arg = rest("--hair-zone="); // zone:setting:value,... (after --hair-preset, whatever the order)
	}
}

void HumanBodyLab::_bind_methods() {
#define LM(NAME, BOUND, ...) ClassDB::bind_method(D_METHOD(BOUND, ##__VA_ARGS__), &HumanBodyLab::NAME);
	LM(on_background_selected, "_on_background_selected", "index")
	LM(on_gender_button, "_on_gender_button", "gender")
	LM(on_lash_length_changed, "_on_lash_length_changed", "value")
	LM(on_lash_curl_changed, "_on_lash_curl_changed", "value")
	LM(on_brow_height_changed, "_on_brow_height_changed", "value")
	LM(on_brow_thickness_changed, "_on_brow_thickness_changed", "value")
	LM(on_brow_style, "_on_brow_style", "index")
	LM(on_brow_density_changed, "_on_brow_density_changed", "value")
	LM(on_hair_color_changed, "_on_hair_color_changed", "color")
	LM(on_height_changed, "_on_height_changed", "value")
	LM(on_weight_changed, "_on_weight_changed", "value")
	LM(on_muscle_changed, "_on_muscle_changed", "value")
	LM(apply, "_apply")
	LM(on_tab_changed, "_on_tab_changed", "index", "tabs")
	LM(on_face_toggled, "_on_face_toggled", "pressed")
	LM(on_hair_param, "_on_hair_param", "value", "key")
	LM(on_hair_reset, "_on_hair_reset")
	LM(on_hair_preset, "_on_hair_preset", "name")
	LM(on_preset_index, "_on_preset_index", "index")
	LM(on_save_style_pressed, "_on_save_style_pressed")
	LM(on_delete_style, "_on_delete_style")
	LM(on_zone_selected, "_on_zone_selected", "index")
	LM(on_zone_reset, "_on_zone_reset")
	LM(on_zone_show, "_on_zone_show", "on")
	LM(on_hair_shine_changed, "_on_hair_shine_changed", "value")
	LM(on_hair_max_swing_changed, "_on_hair_max_swing_changed", "value")
	LM(on_hair_tip_changed, "_on_hair_tip_changed", "value")
	LM(on_hair_air_changed, "_on_hair_air_changed", "value")
	LM(on_hair_strand_damp_changed, "_on_hair_strand_damp_changed", "value")
	LM(on_hair_local_changed, "_on_hair_local_changed", "value")
	LM(on_hair_bend_changed, "_on_hair_bend_changed", "value")
	LM(on_hair_root_stiffness_changed, "_on_hair_root_stiffness_changed", "value")
	LM(on_hair_friction_changed, "_on_hair_friction_changed", "value")
	LM(on_hair_weight_changed, "_on_hair_weight_changed", "value")
	LM(on_head_hair_density_changed, "_on_head_hair_density_changed", "value")
	LM(on_wind_changed, "_on_wind_changed", "value")
	LM(on_shake_pressed, "_on_shake_pressed")
	LM(on_new_hair_seed, "_on_new_hair_seed")
	LM(on_follicles_toggled, "_on_follicles_toggled", "pressed")
	LM(on_beard_follicles_toggled, "_on_beard_follicles_toggled", "pressed")
	LM(on_beard_area_toggled, "_on_beard_area_toggled", "pressed")
	LM(on_scalp_debug_toggled, "_on_scalp_debug_toggled", "pressed")
	LM(on_extras_toggled, "_on_extras_toggled", "pressed")
	LM(on_scalp_layer_changed, "_on_scalp_layer_changed", "value")
	LM(on_beard_style, "_on_beard_style", "entry")
	LM(on_head_hair_color_changed, "_on_head_hair_color_changed", "color")
	LM(on_colour_selected, "_on_colour_selected", "index")
	LM(on_hair_grey_changed, "_on_hair_grey_changed", "value")
	LM(on_beard_grey_changed, "_on_beard_grey_changed", "value")
	LM(on_beard_ginger_changed, "_on_beard_ginger_changed", "value")
	LM(on_wet_changed, "_on_wet_changed", "value")
	LM(on_body_hair_changed, "_on_body_hair_changed", "value", "key")
	LM(on_body_hair_length_changed, "_on_body_hair_length_changed", "value")
	LM(on_cloth_flaw_changed, "_on_cloth_flaw_changed", "value", "key")
	LM(on_new_flaws, "_on_new_flaws")
	LM(on_cloth_toggled, "_on_cloth_toggled", "on")
	LM(on_bump_debug_toggled, "_on_bump_debug_toggled", "on")
	LM(on_bump_range_changed, "_on_bump_range_changed", "value")
	LM(on_bump_passes_changed, "_on_bump_passes_changed", "value")
	LM(on_clothes_selected, "_on_clothes_selected", "index")
	LM(restart_cloth, "_restart_cloth")
	LM(load_clothes_again, "_load_clothes")
	LM(on_eye_color_changed, "_on_eye_color_changed", "color")
	LM(on_eye_color_other_changed, "_on_eye_color_other_changed", "color")
	LM(on_eye_swatch, "_on_eye_swatch", "color")
	LM(on_different_eyes_toggled, "_on_different_eyes_toggled", "pressed")
	LM(on_iris_changed, "_on_iris_changed", "value")
	LM(on_pupil_changed, "_on_pupil_changed", "value")
	LM(on_sclera_changed, "_on_sclera_changed", "value")
	LM(on_veins_changed, "_on_veins_changed", "value")
	LM(on_skin_value, "_on_skin_value", "value", "key", "label", "text")
	LM(on_skin_colour, "_on_skin_colour", "color", "key")
	LM(on_skin_debug, "_on_skin_debug", "on")
	LM(on_skin_chosen, "_on_skin_chosen", "file")
	LM(on_value_label, "_on_value_label", "value", "label", "text")
	LM(on_face_slider, "_on_face_slider", "value", "entry", "label")
	LM(on_whole_age, "_on_whole_age", "value")
	LM(on_random_face, "_on_random_face")
	LM(on_reset_face, "_on_reset_face")
	LM(on_random_character, "_on_random_character")
	LM(save_character, "_save_character", "name")
	LM(on_save_pressed, "_on_save_pressed")
	LM(on_save_and_continue, "_on_save_and_continue")
	LM(on_character_selected, "_on_character_selected", "index")
	LM(on_delete_character, "_on_delete_character")
	LM(reload_with_saved, "_reload_with_saved", "name")
	LM(hair_task_run, "_hair_task_run", "body_data", "params")
	LM(get_cloth_rig, "get_cloth_rig")
	LM(get_underwear_mesh, "get_underwear_mesh")
#undef LM
#define LP(NAME, VT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &HumanBodyLab::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &HumanBodyLab::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VT, "_" #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_" #NAME, "get_" #NAME);
	LP(background, Variant::STRING)
	LP(cloth_sim, Variant::BOOL)
	LP(garment_meshes, Variant::ARRAY)
	LP(clothes_list, Variant::ARRAY)
	LP(cloth_solvers, Variant::ARRAY)
	LP(cloth_pieces, Variant::ARRAY)
	LP(outfit, Variant::DICTIONARY)
	LP(clothes, Variant::STRING)
	LP(height, Variant::FLOAT)
	LP(weight, Variant::FLOAT)
	LP(muscle, Variant::FLOAT)
#undef LP
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_cloth_rig", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "", "get_cloth_rig");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_underwear_mesh", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "MeshInstance3D"), "", "get_underwear_mesh");
}

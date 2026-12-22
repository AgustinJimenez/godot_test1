// The tools that write game data: enemy definitions and weapon stats.
#include "tool_nodes_native.h"

#include "enemies_native.h"
#include "game_items_native.h"
#include "zombie_appearance_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <initializer_list>

using namespace godot;

void CommandTool::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_run_and_quit"), &CommandTool::run_and_quit);
}

void CommandTool::_ready() {
	if (!Engine::get_singleton()->is_editor_hint()) {
		call_deferred("_run_and_quit");
	}
}

void CommandTool::run_and_quit() {
	get_tree()->quit(run());
}

namespace {

String out_folder(const String &p_default) {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--out=")) {
			return args[i].trim_prefix("--out=");
		}
	}
	return p_default;
}

typedef std::pair<const char *, Variant> Value;

void set_all(const Ref<Resource> &p_resource, std::initializer_list<Value> p_values) {
	for (const Value &value : p_values) {
		p_resource->set(value.first, value.second);
	}
}

struct Blow {
	const char *name, *clip;
	double damage, reach, contact, recover, cooldown, knock, stagger;
	int kind = AttackDef::STRIKE;
	double lunge = 0.0;
	int type = DamageInfo::CLAW;
};

Ref<AttackDef> attack(const Blow &p_blow) {
	Ref<AttackDef> made;
	made.instantiate();
	set_all(made, { { "attack_name", StringName(p_blow.name) }, { "clip", StringName(p_blow.clip) }, { "damage", p_blow.damage }, { "reach", p_blow.reach }, { "contact_time", p_blow.contact },
						 { "recover_time", p_blow.recover }, { "cooldown", p_blow.cooldown }, { "knockback", p_blow.knock }, { "stagger", p_blow.stagger }, { "kind", p_blow.kind },
						 { "lunge_speed", p_blow.lunge }, { "damage_type", p_blow.type } });
	return made;
}

// (an untyped Array, as the script saved it)
Array attacks(std::initializer_list<Ref<AttackDef>> p_list) {
	Array out;
	for (const Ref<AttackDef> &one : p_list) {
		out.append(one);
	}
	return out;
}

// The sound table of a species (files from tools/audio/make_enemy_sounds.py): event -> paths, plus the generic blow and fall sounds.
Dictionary voices(const String &p_prefix, std::initializer_list<std::pair<const char *, int>> p_counts) {
	Dictionary table;
	for (const auto &count : p_counts) {
		Array list;
		for (int i = 0; i < count.second; i++) {
			list.append(vformat("res://assets/sfx/enemies/%s_%s_%d.wav", p_prefix, String(count.first), i + 1));
		}
		table[StringName(count.first)] = list;
	}
	Array impact;
	for (int i = 1; i <= 3; i++) {
		impact.append(vformat("res://assets/sfx/enemies/hit_flesh_%d.wav", i));
	}
	table[StringName("impact")] = impact;
	Array fall;
	fall.append("res://assets/sfx/enemies/body_fall_1.wav");
	fall.append("res://assets/sfx/enemies/body_fall_2.wav");
	table[StringName("fall")] = fall;
	return table;
}

Dictionary clips(std::initializer_list<std::pair<const char *, const char *>> p_pairs) {
	Dictionary out;
	for (const auto &pair : p_pairs) {
		out[StringName(pair.first)] = StringName(pair.second);
	}
	return out;
}

// The estimated ground speeds of an animal's gait clips (written by tools/blender/make_animals.py next to its glb).
void gait(const Ref<EnemyDef> &p_def, const String &p_species) {
	const String path = vformat("res://assets/models/animals/%s.gait.json", p_species);
	if (!FileAccess::file_exists(path)) {
		return;
	}
	const Dictionary data = JSON::parse_string(FileAccess::get_file_as_string(path));
	p_def->set("walk_clip_speed", (double)data.get("walk", 0.0));
	p_def->set("stalk_clip_speed", (double)data.get("stalk", 0.0));
	p_def->set("run_clip_speed", (double)data.get("run", 0.0));
}

Ref<EnemyDef> definition(const char *p_id, const char *p_name) {
	Ref<EnemyDef> made;
	made.instantiate();
	set_all(made, { { "id", StringName(p_id) }, { "display_name", p_name } });
	return made;
}

void save_definition(const Ref<EnemyDef> &p_def, const String &p_folder) {
	const String path = p_folder + String(StringName(p_def->get("id"))) + String(".tres");
	const Error error = ResourceSaver::get_singleton()->save(p_def, path);
	UtilityFunctions::print("ENEMY_DEFS ", path, " ", error == OK ? String("ok") : vformat("ERROR %d", (int)error));
}

Ref<EnemyDef> animal(const char *p_id, const char *p_name, int p_temperament, const Dictionary &p_clips) {
	Ref<EnemyDef> made = definition(p_id, p_name);
	set_all(made, { { "archetype", (int)EnemyDef::QUADRUPED }, { "temperament", p_temperament },
						 { "visual_scene", ResourceLoader::get_singleton()->load(vformat("res://assets/models/animals/%s.glb", String(p_id))) }, { "clips", p_clips } });
	return made;
}

Dictionary zombie_voices() {
	return voices("zombie", { { "idle", 3 }, { "alert", 2 }, { "attack", 3 }, { "hit", 3 }, { "death", 2 } });
}

} // namespace

int ToolMakeEnemyDefs::run() {
	const String folder = out_folder("res://systems/enemies/defs/");
	const Ref<Resource> bandage = ResourceLoader::get_singleton()->load("res://items/bandage.tres");

	Ref<EnemyDef> walker = definition("zombie_walker", "Walker");
	set_all(walker, { { "archetype", (int)EnemyDef::HUMANOID }, { "temperament", (int)EnemyDef::HUNTER }, { "max_health", 80.0 }, { "head_multiplier", 3.0 }, { "limb_multiplier", 0.6 },
							{ "walk_speed", 0.9 }, { "run_speed", 1.7 }, { "turn_speed", 3.5 }, { "vision_range", 13.0 }, { "vision_angle_deg", 100.0 }, { "notice_time", 1.4 },
							{ "hearing_scale", 1.3 }, { "lose_interest_time", 8.0 }, { "alert_radius", 7.0 }, { "flinch_damage", 14.0 } });
	walker->set("clips", clips({ { "idle", "zombie/idle" }, { "walk", "zombie/walk" }, { "run", "zombie/walk" }, { "hit", "zombie/hit" }, { "death", "zombie/death" },
								 { "attack_scratch", "zombie/attack_scratch" } }));
	walker->set("attacks", attacks({ attack({ "scratch", "attack_scratch", 12.0, 1.5, 0.55, 0.65, 1.0, 1.2, 0.2 }) }));
	Dictionary drop;
	drop["item"] = bandage;
	drop["chance"] = 0.12;
	drop["min"] = 1;
	drop["max"] = 1;
	walker->set("loot", Array::make(drop));
	set_all(walker, { { "corpse_seconds", 40.0 }, { "sounds", zombie_voices() } });
	save_definition(walker, folder);

	Ref<EnemyDef> spitter = definition("zombie_spitter", "Spitter");
	set_all(spitter, { { "temperament", (int)EnemyDef::HUNTER }, { "max_health", 55.0 }, { "head_multiplier", 3.0 }, { "walk_speed", 0.9 }, { "run_speed", 1.5 }, { "vision_range", 18.0 },
							 { "notice_time", 1.1 }, { "alert_radius", 7.0 }, { "flinch_damage", 14.0 }, { "blood_colour", Color(0.18f, 0.28f, 0.04f) } });
	spitter->set("clips", clips({ { "idle", "zombie/idle" }, { "walk", "zombie/walk" }, { "run", "zombie/walk" }, { "hit", "zombie/hit" }, { "death", "zombie/death" },
								  { "attack_throw", "zombie/attack_throw" }, { "attack_scratch", "zombie/attack_scratch" } }));
	Ref<AttackDef> spit = attack({ "spit", "attack_throw", 12.0, 16.0, 0.55, 0.7, 3.5, 3.0, 0.3, AttackDef::PROJECTILE });
	set_all(spit, { { "damage_type", (int)DamageInfo::ACID }, { "min_range", 5.0 }, { "projectile_speed", 15.0 }, { "noise_radius", 3.0 } });
	Ref<AttackDef> claw = attack({ "scratch", "attack_scratch", 9.0, 1.5, 0.55, 0.65, 1.0, 1.2, 0.2 });
	claw->set("weight", 0.5);
	spitter->set("attacks", attacks({ spit, claw }));
	set_all(spitter, { { "sounds", zombie_voices() }, { "voice_pitch", 1.08 }, { "corpse_seconds", 40.0 } });
	save_definition(spitter, folder);

	Ref<EnemyDef> runner = definition("zombie_runner", "Runner");
	set_all(runner, { { "temperament", (int)EnemyDef::HUNTER }, { "max_health", 45.0 }, { "head_multiplier", 3.0 }, { "walk_speed", 1.4 }, { "run_speed", 4.6 }, { "acceleration", 14.0 },
							{ "turn_speed", 6.0 }, { "vision_range", 16.0 }, { "vision_angle_deg", 120.0 }, { "notice_time", 0.8 }, { "hearing_scale", 1.5 }, { "lose_interest_time", 6.0 },
							{ "alert_radius", 10.0 }, { "flinch_damage", 20.0 } });
	runner->set("clips", clips({ { "idle", "zombie/idle" }, { "walk", "zombie/walk" }, { "run", "zombie/sprint" }, { "hit", "zombie/hit" }, { "death", "zombie/death" },
								 { "attack_swipe", "zombie/attack_punch" } }));
	runner->set("attacks", attacks({ attack({ "swipe", "attack_swipe", 8.0, 1.4, 0.3, 0.35, 0.6, 0.8, 0.1 }) }));
	set_all(runner, { { "corpse_seconds", 40.0 }, { "sounds", zombie_voices() }, { "voice_pitch", 1.18 } });
	save_definition(runner, folder);

	Ref<EnemyDef> brute = definition("zombie_brute", "Brute");
	set_all(brute, { { "temperament", (int)EnemyDef::HUNTER }, { "max_health", 260.0 }, { "armor", 4.0 }, { "head_multiplier", 2.0 }, { "limb_multiplier", 0.5 }, { "capsule_radius", 0.5 },
						   { "capsule_height", 2.05 }, { "head_height", 1.75 }, { "visual_scale", 1.14 }, { "walk_speed", 0.8 }, { "run_speed", 2.2 }, { "turn_speed", 2.6 },
						   { "vision_range", 12.0 }, { "notice_time", 1.6 }, { "lose_interest_time", 9.0 }, { "flinch_damage", 60.0 }, { "flinch_time", 0.25 } });
	brute->set("clips", clips({ { "idle", "zombie/idle" }, { "walk", "zombie/walk" }, { "run", "zombie/walk" }, { "hit", "zombie/hit" }, { "death", "zombie/death" },
								{ "attack_hook", "zombie/attack_hook" } }));
	Ref<AttackDef> hook = attack({ "hook", "attack_hook", 34.0, 1.8, 0.75, 0.9, 2.2, 6.0, 0.6, AttackDef::STRIKE, 0.0, DamageInfo::BLUNT });
	hook->set("cone_degrees", 70.0);
	brute->set("attacks", attacks({ hook }));
	set_all(brute, { { "corpse_seconds", 60.0 }, { "sounds", zombie_voices() }, { "voice_pitch", 0.72 } });
	save_definition(brute, folder);

	const Dictionary animal_clips = clips({ { "idle", "idle" }, { "walk", "walk" }, { "run", "run" }, { "stalk", "stalk" }, { "hit", "hit" }, { "death", "death" },
			{ "attack_bite", "attack_bite" }, { "attack_pounce", "attack_pounce" }, { "attack_gore", "attack_gore" }, { "attack_swipe", "attack_swipe" } });

	Ref<EnemyDef> wolf = animal("wolf", "Wolf", EnemyDef::PREDATOR, animal_clips);
	set_all(wolf, { { "capsule_radius", 0.28 }, { "capsule_height", 0.95 }, { "head_height", 0.82 }, { "limb_height", 0.35 }, { "max_health", 55.0 }, { "walk_speed", 0.95 },
						  { "run_speed", 7.0 }, { "acceleration", 14.0 }, { "turn_speed", 7.0 }, { "vision_range", 24.0 }, { "vision_angle_deg", 150.0 }, { "notice_time", 0.7 },
						  { "hearing_scale", 1.3 }, { "smell_range", 16.0 }, { "lose_interest_time", 10.0 }, { "territory_radius", 7.0 }, { "flee_health_fraction", 0.3 },
						  { "alert_radius", 28.0 }, { "flinch_damage", 18.0 }, { "wander_radius", 14.0 } });
	const Ref<AttackDef> wolf_bite = attack({ "bite", "attack_bite", 14.0, 1.25, 0.42, 0.5, 0.9, 1.5, 0.15, AttackDef::STRIKE, 0.0, DamageInfo::BITE });
	Ref<AttackDef> pounce = attack({ "pounce", "attack_pounce", 20.0, 2.5, 0.5, 0.7, 3.0, 4.5, 0.5, AttackDef::POUNCE, 6.5, DamageInfo::BITE });
	set_all(pounce, { { "min_range", 1.7 }, { "weight", 0.6 } });
	wolf->set("attacks", attacks({ wolf_bite, pounce }));
	set_all(wolf, { { "sounds", voices("wolf", { { "idle", 2 }, { "alert", 2 }, { "attack", 3 }, { "hit", 2 }, { "death", 2 } }) }, { "voice_range", 120.0 } });
	gait(wolf, "wolf");
	save_definition(wolf, folder);

	Ref<EnemyDef> boar = animal("boar", "Wild boar", EnemyDef::TERRITORIAL, animal_clips);
	set_all(boar, { { "capsule_radius", 0.36 }, { "capsule_height", 0.9 }, { "head_height", 0.78 }, { "limb_height", 0.3 }, { "max_health", 110.0 }, { "armor", 2.0 },
						  { "walk_speed", 0.75 }, { "run_speed", 6.2 }, { "acceleration", 12.0 }, { "turn_speed", 4.5 }, { "vision_range", 14.0 }, { "vision_angle_deg", 130.0 },
						  { "notice_time", 1.0 }, { "smell_range", 12.0 }, { "territory_radius", 7.0 }, { "lose_interest_time", 8.0 }, { "flinch_damage", 30.0 }, { "wander_radius", 8.0 } });
	const Ref<AttackDef> gore = attack({ "gore", "attack_gore", 22.0, 1.6, 0.5, 0.65, 1.6, 7.0, 0.5, AttackDef::STRIKE, 0.0, DamageInfo::PIERCE });
	Ref<AttackDef> boar_bite = attack({ "bite", "attack_bite", 12.0, 1.3, 0.42, 0.5, 1.0, 1.5, 0.15, AttackDef::STRIKE, 0.0, DamageInfo::BITE });
	boar_bite->set("weight", 0.4);
	boar->set("attacks", attacks({ gore, boar_bite }));
	set_all(boar, { { "sounds", voices("boar", { { "idle", 3 }, { "alert", 2 }, { "attack", 2 }, { "hit", 2 }, { "death", 2 } }) }, { "voice_range", 50.0 } });
	gait(boar, "boar");
	save_definition(boar, folder);

	Ref<EnemyDef> bear = animal("bear", "Brown bear", EnemyDef::TERRITORIAL, animal_clips);
	set_all(bear, { { "capsule_radius", 0.48 }, { "capsule_height", 1.25 }, { "head_height", 1.05 }, { "limb_height", 0.4 }, { "max_health", 320.0 }, { "armor", 3.0 },
						  { "walk_speed", 0.9 }, { "run_speed", 5.6 }, { "acceleration", 9.0 }, { "turn_speed", 4.0 }, { "vision_range", 18.0 }, { "vision_angle_deg", 120.0 },
						  { "notice_time", 1.0 }, { "smell_range", 22.0 }, { "territory_radius", 9.0 }, { "lose_interest_time", 12.0 }, { "flinch_damage", 60.0 }, { "wander_radius", 10.0 } });
	Ref<AttackDef> swipe = attack({ "swipe", "attack_swipe", 36.0, 2.0, 0.6, 0.9, 2.2, 6.0, 0.6, AttackDef::STRIKE, 0.0, DamageInfo::CLAW });
	swipe->set("cone_degrees", 80.0);
	Ref<AttackDef> bear_bite = attack({ "bite", "attack_bite", 28.0, 1.5, 0.45, 0.6, 1.8, 3.0, 0.4, AttackDef::STRIKE, 0.0, DamageInfo::BITE });
	bear_bite->set("weight", 0.5);
	bear->set("attacks", attacks({ swipe, bear_bite }));
	set_all(bear, { { "sounds", voices("bear", { { "idle", 2 }, { "alert", 2 }, { "attack", 3 }, { "hit", 2 }, { "death", 2 } }) }, { "voice_range", 80.0 } });
	gait(bear, "bear");
	save_definition(bear, folder);

	Ref<EnemyDef> deer = animal("deer", "Red deer", EnemyDef::SKITTISH, animal_clips);
	set_all(deer, { { "capsule_radius", 0.3 }, { "capsule_height", 1.25 }, { "head_height", 1.05 }, { "limb_height", 0.5 }, { "max_health", 70.0 }, { "walk_speed", 1.3 },
						  { "run_speed", 9.0 }, { "acceleration", 16.0 }, { "turn_speed", 8.0 }, { "vision_range", 30.0 }, { "vision_angle_deg", 230.0 }, { "notice_time", 0.5 },
						  { "hearing_scale", 1.6 }, { "smell_range", 20.0 }, { "territory_radius", 18.0 }, { "wander_radius", 16.0 }, { "flinch_damage", 25.0 } });
	set_all(deer, { { "sounds", voices("deer", { { "idle", 3 }, { "alert", 2 }, { "attack", 2 }, { "hit", 2 }, { "death", 2 } }) }, { "voice_range", 55.0 } });
	deer->set("attacks", attacks({ attack({ "gore", "attack_gore", 14.0, 1.5, 0.5, 0.6, 2.0, 4.0, 0.3, AttackDef::STRIKE, 0.0, DamageInfo::PIERCE }) }));
	gait(deer, "deer");
	save_definition(deer, folder);
	return 0;
}

int ToolMakeWeaponStats::run() {
	const String folder = out_folder("res://items/stats/");
	struct Weapon {
		const char *file, *display;
		double damage;
		int type;
		double reach, falloff_start, falloff_scale, rpm, spread, knock, stagger, noise;
		int magazine;
		double reload;
	};
	const Weapon weapons[] = {
		{ "pistol_9mm_stats", "9mm pistol", 25.0, DamageInfo::BULLET, 60.0, 25.0, 0.55, 60.0 / 0.35, 0.0, 2.0, 0.2, 45.0, 7, 1.4 },
		{ "machine_gun_stats", "Machine gun", 14.0, DamageInfo::BULLET, 70.0, 20.0, 0.45, 60.0 / 0.085, 1.1, 0.8, 0.0, 65.0, 30, 2.1 },
		{ "stick_stats", "Hardwood stick", 24.0, DamageInfo::BLUNT, 1.6, 1.6, 1.0, 70.0, 0.0, 4.5, 0.45, 8.0, 0, 1.4 },
		{ "knife_stats", "Rusty knife", 12.0, DamageInfo::SLASH, 1.2, 1.2, 1.0, 110.0, 0.0, 1.0, 0.15, 3.0, 0, 1.4 },
		{ "fists_stats", "Fists", 8.0, DamageInfo::BLUNT, 1.15, 1.15, 1.0, 90.0, 0.0, 2.0, 0.25, 4.0, 0, 1.4 },
	};
	for (const Weapon &w : weapons) {
		Ref<WeaponStats> stats;
		stats.instantiate();
		set_all(stats, { { "display_name", w.display }, { "damage", w.damage }, { "damage_type", w.type }, { "weapon_range", w.reach }, { "falloff_start", w.falloff_start },
							   { "falloff_scale", w.falloff_scale }, { "rounds_per_minute", w.rpm }, { "spread_degrees", w.spread }, { "knockback", w.knock }, { "stagger", w.stagger },
							   { "noise_radius", w.noise }, { "magazine_size", w.magazine }, { "reload_seconds", w.reload } });
		const String path = folder + String(w.file) + String(".tres");
		UtilityFunctions::print("WEAPON_STATS ", path, " ", ResourceSaver::get_singleton()->save(stats, path) == OK ? "ok" : "ERROR");
	}
	return 0;
}

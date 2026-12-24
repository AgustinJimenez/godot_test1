#include "check_enemies_native.h"

#include "enemy_spawners_native.h"
#include "pistol_weapon_native.h"
#include "player_native.h"
#include "zombie_appearance_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/audio_stream.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

bool near_to(double p_a, double p_b) {
	return Math::is_equal_approx(p_a, p_b);
}

Ref<DamageInfo> bullet(double p_damage, Object *p_from = nullptr) {
	return DamageInfo::make(p_damage, DamageInfo::BULLET, p_from);
}

Ref<EnemyDef> zombie_def() {
	Ref<AttackDef> bite;
	bite.instantiate();
	bite->attack_name = "swipe";
	bite->damage = 12.0;
	bite->reach = 1.5;
	bite->contact_time = 0.4;
	bite->recover_time = 0.4;
	bite->cooldown = 0.6;
	Ref<EnemyDef> def;
	def.instantiate();
	def->id = "zombie";
	def->temperament = EnemyDef::HUNTER;
	def->max_health = 60.0;
	def->walk_speed = 1.0;
	def->run_speed = 2.4;
	def->vision_range = 15.0;
	def->notice_time = 0.5;
	def->attacks = Array::make(bite);
	return def;
}

} // namespace

void EnemyNoiseListener::_bind_methods() {
	ClassDB::bind_method(D_METHOD("hear_noise", "position", "radius", "source"), &EnemyNoiseListener::hear_noise);
}

LabTask EnemyDamageCheck::play() {
	verdict = "DAMAGE_CHECK";
	Node3D *body = memnew(Node3D);
	Health *health = memnew(Health);
	health->set_name("Health");
	health->max_health = 100.0;
	body->add_child(health);
	add_child(body);
	co_await lab_process_frame(this);
	const Ref<DamageInfo> info = bullet(10.0);
	check(near_to(health->damage_for(info), 10.0), vformat("plain blow is 10, got %f", health->damage_for(info)));
	const Ref<DamageInfo> head = bullet(10.0)->at(Vector3(0, 1.7, 0));
	health->apply_hit(head);
	check(head->zone == DamageInfo::HEAD, "a hit at 1.7 m is a headshot");
	check(near_to(health->current, 80.0), vformat("headshot took 20, health %f", health->current));
	const Ref<DamageInfo> leg = bullet(10.0)->at(Vector3(0, 0.3, 0));
	health->apply_hit(leg);
	check(leg->zone == DamageInfo::LIMB && near_to(health->current, 72.5), vformat("limb 7.5, health %f", health->current));
	// resistance and immunity
	Dictionary resistances;
	resistances[DamageInfo::FIRE] = 0.0;
	resistances[DamageInfo::BLUNT] = 0.5;
	resistances[DamageInfo::SLASH] = 2.0;
	health->resistances = resistances;
	check(health->apply_hit(DamageInfo::make(30.0, DamageInfo::FIRE)) == 0.0, "immune to fire");
	check(near_to(health->damage_for(DamageInfo::make(10.0, DamageInfo::BLUNT)), 5.0), "half from blunt");
	check(near_to(health->damage_for(DamageInfo::make(10.0, DamageInfo::SLASH)), 20.0), "double from slash");
	// armour never takes a blow to nothing
	health->armor = 50.0;
	check(near_to(health->damage_for(bullet(5.0)), 1.0), "armour leaves 1");
	health->armor = 0.0;
	health->connect("hit", callable_mp(this, &EnemyDamageCheck::on_hit));
	health->apply_hit(bullet(10.0));
	check(hits == 1 && health->last_hit.is_valid(), "hit signal and last_hit");
	health->connect("died", callable_mp(this, &EnemyDamageCheck::on_died));
	health->apply_hit(bullet(500.0));
	check(died && health->is_dead(), "a big hit kills");
	// weapon stats: falloff
	Ref<WeaponStats> stats;
	stats.instantiate();
	stats->damage = 40.0;
	stats->falloff_start = 10.0;
	stats->weapon_range = 50.0;
	stats->falloff_scale = 0.5;
	check(near_to(stats->damage_at(5.0), 40.0), "full damage inside the fall-off start");
	check(near_to(stats->damage_at(30.0), 30.0), vformat("halfway through the fall-off is 30, got %f", stats->damage_at(30.0)));
	check(near_to(stats->damage_at(50.0), 20.0), "the range's end is 20");
	check(near_to(stats->fire_interval(), 60.0 / 170.0), "fire interval from rpm");
	const Ref<DamageInfo> made = stats->make_hit(30.0, Vector3(1, 1, 1), Vector3(0, 1, 0), Vector3(0, 0, -1));
	check(near_to(made->amount, 30.0) && made->type == DamageInfo::BULLET, "make_hit carries damage and type");
	// noise reaches only enemies in range
	EnemyNoiseListener *close = memnew(EnemyNoiseListener);
	EnemyNoiseListener *distant = memnew(EnemyNoiseListener);
	for (EnemyNoiseListener *listener : { close, distant }) {
		listener->add_to_group("enemies");
		add_child(listener);
	}
	distant->set_position(Vector3(100, 0, 0));
	check(EnemyNoise::emit(get_tree(), Vector3(), 10.0) == 1, "one enemy in earshot");
	check(close->heard == 1 && distant->heard == 0, "the near enemy heard it, the far one did not");
	finish();
}

void EnemyAICheck::player_at(const Vector3 &p_where) {
	if (player != nullptr) {
		player->queue_free();
	}
	player = lab_target(100.0);
	player->set_position(p_where);
	add_child(player);
}

double EnemyAICheck::player_health() const {
	return player->get_node<Health>("Health")->current;
}

Enemy *EnemyAICheck::spawn(const Ref<EnemyDef> &p_def, const Vector3 &p_where, double p_facing_degrees) {
	Enemy *enemy = EnemyFactory::create(p_def);
	enemy->set_position(p_where);
	enemy->set_rotation_degrees(Vector3(0.0, p_facing_degrees, 0.0));
	add_child(enemy);
	return enemy;
}

LabTask EnemyAICheck::play() {
	verdict = "ENEMY_AI_CHECK";
	const auto hunting = [](const Enemy *p_enemy) { return p_enemy->state == Enemy::CHASE || p_enemy->state == Enemy::ATTACK; };
	const auto gap = [this](const Enemy *p_enemy) { return (double)p_enemy->get_global_position().distance_to(player->get_global_position()); };
	add_floor(200.0);
	co_await lab_physics_frames(this, 2);
	// 1. a zombie facing the player notices, chases and hurts it
	player_at(Vector3(0, 0, -8));
	Enemy *zombie = spawn(zombie_def(), Vector3()); // faces -Z: toward the player
	co_await lab_physics_frames(this, 420);
	check(hunting(zombie), vformat("zombie in chase/attack, state %d", zombie->state));
	check(player_health() < 100.0, vformat("zombie hurt the player, hp %f", player_health()));
	check(gap(zombie) < 2.5, vformat("zombie closed in, %f", gap(zombie)));
	// 2. killing it
	zombie->health->apply_hit(bullet(500.0, player));
	check(zombie->state == Enemy::DEAD && !zombie->is_in_group("enemies"), "zombie dies and leaves the group");
	zombie->queue_free();
	co_await lab_physics_frames(this, 2);
	// 3. a zombie too far away to see anything hears a gunshot
	player_at(Vector3(0, 0, 80));
	Enemy *sleeper = spawn(zombie_def(), Vector3(), 180.0); // faces away, far
	co_await lab_physics_frames(this, 5);
	EnemyNoise::emit(get_tree(), Vector3(0, 0, 10), 40.0, player);
	co_await lab_physics_frames(this, 5);
	check(sleeper->state == Enemy::INVESTIGATE, vformat("the zombie investigates a noise, state %d", sleeper->state));
	sleeper->queue_free();
	// 4. a skittish animal runs from the player
	Ref<EnemyDef> deer_def;
	deer_def.instantiate();
	deer_def->id = "deer";
	deer_def->temperament = EnemyDef::SKITTISH;
	deer_def->max_health = 40.0;
	deer_def->territory_radius = 12.0;
	deer_def->run_speed = 7.0;
	deer_def->walk_speed = 1.5;
	deer_def->notice_time = 0.3;
	player_at(Vector3(0, 0, -6));
	Enemy *deer = spawn(deer_def, Vector3());
	const double before = gap(deer);
	co_await lab_physics_frames(this, 300);
	const double after = gap(deer);
	check(deer->state == Enemy::FLEE && after > before + 12.0, vformat("the deer fled: state %d, distance %f -> %f", deer->state, before, after));
	deer->queue_free();
	// 5. a territorial animal ignores a far player, attacks one inside its radius
	const Ref<EnemyDef> boar_def = zombie_def();
	boar_def->id = "boar";
	boar_def->temperament = EnemyDef::TERRITORIAL;
	boar_def->territory_radius = 6.0;
	boar_def->wander_radius = 0.0;
	player_at(Vector3(0, 0, -14));
	Enemy *boar = spawn(boar_def, Vector3());
	co_await lab_physics_frames(this, 120);
	check(boar->state == Enemy::IDLE, vformat("the boar leaves a far player alone, state %d", boar->state));
	player->set_position(Vector3(0, 0, -4));
	co_await lab_physics_frames(this, 120);
	check(hunting(boar), vformat("the boar charges an intruder, state %d", boar->state));
	boar->queue_free();
	// 6. hurting a territorial animal from afar provokes it
	player_at(Vector3(0, 0, -20));
	Enemy *shot_boar = spawn(boar_def, Vector3());
	co_await lab_physics_frames(this, 10);
	shot_boar->health->apply_hit(bullet(5.0, player));
	co_await lab_physics_frames(this, 30);
	check(shot_boar->provoked && (hunting(shot_boar) || shot_boar->state == Enemy::STAGGER), vformat("a shot provokes the boar, state %d", shot_boar->state));
	shot_boar->queue_free();
	// 7. a predator stalks before it attacks and runs when badly hurt
	const Ref<EnemyDef> wolf_def = zombie_def();
	wolf_def->id = "wolf";
	wolf_def->temperament = EnemyDef::PREDATOR;
	wolf_def->territory_radius = 7.0;
	wolf_def->flee_health_fraction = 0.3;
	wolf_def->max_health = 50.0;
	wolf_def->run_speed = 6.0;
	player_at(Vector3(0, 0, -12));
	Enemy *wolf = spawn(wolf_def, Vector3());
	bool saw_stalk = false;
	for (int i = 0; i < 200; i++) {
		co_await lab_physics_frame(this);
		saw_stalk = saw_stalk || wolf->state == Enemy::STALK;
	}
	check(saw_stalk, "the wolf stalked");
	wolf->health->apply_hit(bullet(40.0, player));
	co_await lab_physics_frames(this, 20);
	check(wolf->state == Enemy::FLEE, vformat("the wounded wolf flees, state %d", wolf->state));
	// 8. no navmesh: a wall between the zombie and the player, and it must find its way round
	player_at(Vector3(0, 0, -14));
	StaticBody3D *wall = add_box_body(Vector3(16.0, 3.0, 0.6), Vector3(0.0, 1.5, 0.0));
	wall->set_position(Vector3(0, 0, -6));
	const Ref<EnemyDef> walker = zombie_def();
	walker->run_speed = 3.0;
	walker->lose_interest_time = 30.0;
	Enemy *round_it = spawn(walker, Vector3(0, 0, 4));
	round_it->receive_alert(player, player->get_global_position());
	co_await lab_physics_frames(this, 900);
	check(round_it->get_global_position().z < -7.0, vformat("the zombie got round the wall (z %f)", round_it->get_global_position().z));
	wall->queue_free();
	round_it->queue_free();
	// 9. a ranged enemy hurts from a distance and does not walk up to melee
	player_at(Vector3(0, 0, -11));
	Ref<AttackDef> spit;
	spit.instantiate();
	spit->attack_name = "spit";
	spit->kind = AttackDef::PROJECTILE;
	spit->damage = 10.0;
	spit->damage_type = DamageInfo::ACID;
	spit->reach = 16.0;
	spit->min_range = 5.0;
	spit->contact_time = 0.4;
	spit->recover_time = 0.4;
	spit->cooldown = 1.0;
	spit->projectile_speed = 16.0;
	const Ref<EnemyDef> spitter_def = zombie_def();
	spitter_def->attacks = Array::make(spit);
	Enemy *spitter = spawn(spitter_def, Vector3());
	spitter->receive_alert(player, player->get_global_position());
	double closest = 99.0;
	for (int i = 0; i < 420; i++) {
		co_await lab_physics_frame(this);
		closest = MIN(closest, gap(spitter));
	}
	check(player_health() < 100.0, "the spitter hurt the player from range");
	check(closest > 4.0, vformat("the spitter stayed back (closest %f m)", closest));
	spitter->queue_free();
	finish();
}

LabTask EnemyArenaCheck::play() {
	verdict = "ENEMY_ARENA_RESULT";
	add_floor();
	add_child(memnew(DirectionalLight3D));
	Player *player = lab_scene<Player>("res://actors/player/player.tscn");
	add_child(player);
	player->set_global_position(Vector3(0.0, 0.05, 0.0));
	co_await lab_physics_frames(this, 30);
	const Ref<EnemyDef> walker = lab_load<EnemyDef>("res://systems/enemies/defs/zombie_walker.tres");
	// 1. the pistol hurts a zombie put on the camera's ray, with its stats' damage
	Enemy *zombie = EnemyFactory::spawn(walker, 1);
	add_child(zombie);
	zombie->set_physics_process(false); // (holds still: this part is about the shot)
	const Transform3D eye = player->camera->get_global_transform();
	zombie->set_global_position(eye.origin - eye.basis.get_column(2) * 4.0 - Vector3(0.0, 0.95, 0.0));
	Enemy *far_zombie = EnemyFactory::spawn(walker, 2);
	add_child(far_zombie);
	far_zombie->set_global_position(Vector3(0, 0, 30)); // behind the player, out of sight and 30 m off
	co_await lab_physics_frames(this, 5);
	const Ref<Item> pistol = lab_load<Item>("res://items/pistol_9mm.tres");
	Inventory *inventory = player->get_node<Inventory>("Inventory");
	inventory->add_item(pistol, 1);
	inventory->add_item(lab_load<Item>("res://items/ammo_9mm.tres"), 30);
	if (!player->is_item_equipped(pistol)) {
		player->toggle_equip_item(pistol);
	}
	check(player->is_item_equipped(pistol), "the pistol equips");
	player->weapon->set("magazine", player->weapon->get("magazine_size"));
	co_await lab_physics_frames(this, 10);
	const double hp_before = zombie->health->current;
	lab_press("fire");
	co_await lab_physics_frames(this, 3);
	lab_press("fire", false);
	co_await lab_physics_frames(this, 5);
	const double lost = hp_before - zombie->health->current;
	check(lost > 0.0, vformat("the pistol hurt the zombie (lost %f)", lost));
	check(near_to(lost, 25.0) || near_to(lost, 50.0), vformat("a shot or two of 25 damage (lost %f)", lost));
	// 2. the shot was heard 30 m away (the pistol's noise radius is 45 m)
	check(far_zombie->state == Enemy::INVESTIGATE || far_zombie->state == Enemy::CHASE, vformat("the far zombie heard the shot (state %d)", far_zombie->state));
	zombie->queue_free();
	far_zombie->queue_free();
	co_await lab_physics_frames(this, 3);
	// 3. a zombie hurts and staggers the player
	Enemy *biter = EnemyFactory::spawn(walker, 3);
	add_child(biter);
	biter->set_global_position(Vector3(0.0, 0.0, -2.2));
	biter->set_rotation_degrees(Vector3(0, 180, 0)); // faces the player (+Z)
	const Health *player_health = Object::cast_to<Health>(player->health);
	const double player_hp = player_health->current;
	player->connect("staggered", callable_mp(this, &EnemyArenaCheck::on_staggered));
	co_await lab_physics_frames(this, 240);
	check(player_health->current < player_hp, vformat("the zombie hurt the player (hp %f -> %f)", player_hp, player_health->current));
	check(staggered, "the blow staggered the player");
	biter->health->apply_hit(bullet(9999.0, player));
	co_await lab_physics_frames(this, 3);
	// 4. a spawner fills its population around itself, and a killed enemy's loot becomes pickups
	const Ref<EnemyDef> rich = walker->duplicate();
	Dictionary loot;
	loot["item"] = lab_load<Item>("res://items/bandage.tres");
	loot["chance"] = 1.0;
	loot["min"] = 2;
	loot["max"] = 2;
	rich->loot = Array::make(loot);
	EnemySpawner *spawner = memnew(EnemySpawner);
	spawner->defs = Array::make(rich);
	spawner->spawn_at_start = 3;
	spawner->max_alive = 3;
	spawner->spawn_radius = 20.0;
	spawner->min_player_distance = 8.0;
	spawner->set_position(Vector3(0, 0, 60));
	add_child(spawner);
	co_await lab_physics_frames(this, 10);
	check(spawner->alive.size() == 3, vformat("the spawner made 3 enemies (%d)", spawner->alive.size()));
	Enemy *victim = spawner->alive.is_empty() ? nullptr : Object::cast_to<Enemy>(spawner->alive[0]);
	if (victim != nullptr) {
		victim->health->apply_hit(bullet(9999.0, player));
	}
	co_await lab_physics_frames(this, 5);
	const int pickups = get_tree()->get_current_scene()->find_children("*", "ItemPickup", true, false).size();
	check(pickups >= 1, vformat("the dead enemy dropped a pickup (%d)", pickups));
	finish();
}

LabTask EnemyArenaSmoke::play() {
	verdict = "ARENA_SMOKE";
	add_child(lab_scene("res://levels/enemy_arena.tscn"));
	co_await lab_physics_frames(this, 600);
	const TypedArray<Node> enemies = get_tree()->get_nodes_in_group("enemies");
	Dictionary kinds;
	for (int i = 0; i < enemies.size(); i++) {
		const Enemy *enemy = Object::cast_to<Enemy>(enemies[i]);
		kinds[enemy->def->id] = (int)kinds.get(enemy->def->id, 0) + 1;
	}
	UtilityFunctions::print("ARENA_SMOKE enemies ", enemies.size(), " ", kinds);
	check(enemies.size() >= 20 && kinds.size() >= 6, "at least 20 enemies of 6 kinds");
	finish();
}

LabTask EnemyDefsCheck::play() {
	verdict = "ENEMY_DEFS_CHECK";
	add_floor();
	PackedStringArray ids;
	const PackedStringArray files = DirAccess::get_files_at("res://systems/enemies/defs/");
	for (const String &file : files) {
		if (file.ends_with(".tres")) {
			ids.push_back(file.get_basename());
		}
	}
	ids.sort();
	check(ids.size() >= 8, vformat("expected the 8 shipped enemy defs, found %d", ids.size()));
	for (int i = 0; i < ids.size(); i++) {
		co_await check_def(ids[i]);
	}
	finish();
}

LabTask EnemyDefsCheck::check_def(String p_id) {
	const Ref<EnemyDef> def = lab_load<EnemyDef>(vformat("res://systems/enemies/defs/%s.tres", p_id));
	check(def.is_valid(), p_id + " loads");
	if (def.is_null()) {
		co_return;
	}
	Enemy *enemy = EnemyFactory::spawn(def, 1);
	add_child(enemy);
	const Ref<EnemyVisual> visual = enemy->visual;
	check(visual.is_valid() && visual->get_player() != nullptr, p_id + " has a visual with an AnimationPlayer");
	if (visual.is_valid()) {
		for (const char *logical : { "idle", "walk", "run", "hit", "death" }) {
			check(visual->has_clip(logical), vformat("%s has the %s clip", p_id, logical));
		}
		for (int i = 0; i < def->attacks.size(); i++) {
			const Ref<AttackDef> attack = def->attacks[i];
			check(visual->has_clip(attack->clip), vformat("%s: the attack clip %s exists", p_id, attack->clip));
			check(visual->length_of(attack->clip) > 0.1, vformat("%s: the attack clip %s has a length", p_id, attack->clip));
		}
	}
	check(def->attacks.size() > 0, p_id + " has an attack");
	for (const char *event : { "idle", "alert", "attack", "hit", "death", "impact", "fall" }) {
		const Array files = def->sounds.get(StringName(event), Array());
		check(!files.is_empty(), vformat("%s has %s sounds", p_id, event));
		for (int i = 0; i < files.size(); i++) {
			check(lab_load<AudioStream>(files[i]).is_valid(), vformat("%s: %s loads as sound", p_id, files[i]));
		}
	}
	check(enemy->voice != nullptr && enemy->effects != nullptr, p_id + " has its voice and effects players");
	// a fight: the target stands 5 m in front; hunters and predators must hurt it, skittish animals must run
	CharacterBody3D *target = lab_target(500.0);
	target->set_position(Vector3(0, 0, -5));
	add_child(target);
	const Health *health = target->get_node<Health>("Health");
	bool heard = false;
	for (int i = 0; i < 600; i++) {
		co_await lab_physics_frame(this);
		heard = heard || (enemy->voice != nullptr && enemy->voice->get_stream().is_valid());
	}
	const bool hurt = health->current < 500.0;
	const double gap = enemy->get_global_position().distance_to(target->get_global_position());
	if (def->temperament == EnemyDef::HUNTER || def->temperament == EnemyDef::PREDATOR) {
		check(hurt, vformat("%s hurt the target (hp %f, state %d)", p_id, health->current, enemy->state));
	} else if (def->temperament == EnemyDef::SKITTISH) {
		check(!hurt && gap > 8.0, vformat("%s kept away (dist %f)", p_id, gap));
	}
	check(heard, p_id + " made a sound during the fight");
	// and it dies on a big hit, with a death clip playing
	enemy->health->apply_hit(bullet(5000.0, target));
	co_await lab_physics_frame(this);
	check(enemy->state == Enemy::DEAD, p_id + " dies");
	if (visual.is_valid() && visual->get_player() != nullptr) {
		const String playing = visual->get_player()->get_current_animation();
		check(playing == String(visual->resolve("death")), vformat("%s plays its death clip (%s)", p_id, playing));
	}
	check(!enemy->is_in_group("enemies") && get_tree()->get_root()->find_children("*", "BloodDecal", true, false).size() > 0, p_id + " left a pool of blood");
	enemy->queue_free();
	target->queue_free();
	co_await lab_physics_frame(this);
}

void EnemyProbe::on_state_changed(int p_from, int p_to) {
	UtilityFunctions::print("PROBE state ", p_from, "->", p_to, " at ", enemy->get_global_position(), " hp ", health->current);
}

LabTask EnemyProbe::play() {
	add_floor();
	enemy = EnemyFactory::spawn(lab_load<EnemyDef>(vformat("res://systems/enemies/defs/%s.tres", lab_argument("--enemy", "deer"))), 1);
	add_child(enemy);
	CharacterBody3D *target = lab_target(500.0, false);
	target->set_position(Vector3(0, 0, -5));
	add_child(target);
	health = target->get_node<Health>("Health");
	enemy->connect("state_changed", callable_mp(this, &EnemyProbe::on_state_changed));
	for (int i = 0; i < 400; i++) {
		co_await lab_physics_frame(this);
		if (i % 60 == 0) {
			UtilityFunctions::print("PROBE t=", i, " pos=", enemy->get_global_position(), " state=", enemy->state, " hp=", health->current, " stuck=", enemy->_stuck_time);
		}
	}
	get_tree()->quit();
}

LabTask EnemyZombieBuildCheck::play() {
	verdict = "ZOMBIE_BUILD";
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	Node3D *body = ZombieAppearance::build_variant(1000);
	UtilityFunctions::print("ZOMBIE_BUILD built in ms ", Time::get_singleton()->get_ticks_msec() - started, " null=", body == nullptr);
	check(body != nullptr, "a body was built");
	if (body == nullptr) {
		finish();
		co_return;
	}
	add_child(body);
	const AnimationPlayer *player = Object::cast_to<AnimationPlayer>(body->find_child("AnimationPlayer", true, false));
	UtilityFunctions::print("ZOMBIE_BUILD clips ", player != nullptr ? Variant(player->get_animation_list()) : Variant("no player"));
	const Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(body->find_child("Skeleton3D", true, false));
	UtilityFunctions::print("ZOMBIE_BUILD bones ", skeleton != nullptr ? skeleton->get_bone_count() : 0);
	check(player != nullptr && skeleton != nullptr, "it has an AnimationPlayer and a skeleton");
	const uint64_t copying = Time::get_singleton()->get_ticks_msec();
	Node3D *copy = ZombieAppearance::create(1);
	UtilityFunctions::print("ZOMBIE_BUILD copy ms ", Time::get_singleton()->get_ticks_msec() - copying);
	if (copy != nullptr) {
		copy->queue_free();
	}
	if (lab_flag("--skin")) {
		const TypedArray<Node> meshes = body->find_children("*", "MeshInstance3D", true, false);
		for (int i = 0; i < meshes.size(); i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(meshes[i]);
			const Ref<ShaderMaterial> skin = mesh->get_material_override();
			const Ref<Shader> shader = skin.is_valid() ? skin->get_shader() : Ref<Shader>();
			UtilityFunctions::print("PROBE ", mesh->get_name(), " override=", skin, " shader=", shader.is_valid() ? shader->get_path() : String("-"), " decay=",
					skin.is_valid() ? skin->get_shader_parameter("decay") : Variant("-"), " surf=", mesh->get_surface_override_material(0));
		}
	}
	finish();
}

#include "enemy_native.h"
#include "zombie_appearance_native.h"
#include "npc_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/audio_stream.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/navigation_server3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
Object *live(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}
double randf_range_(double p_a, double p_b) {
	return UtilityFunctions::randf_range(p_a, p_b);
}
double deg_(double p_rad) {
	return p_rad * 180.0 / Math_PI;
}
const double TARGET_MASS = 78.0; // kg: a blow's knockback (m/s) times this is the impulse the player's hit() wants
Vector3 move_toward_(const Vector3 &p_from, const Vector3 &p_to, double p_delta) {
	const Vector3 d = p_to - p_from;
	const double len = (double)d.length();
	return (len <= p_delta || len < 1e-9) ? p_to : p_from + d / (real_t)len * (real_t)p_delta;
}
} // namespace

void Enemy::_bind_methods() {
	BIND_ENUM_CONSTANT(IDLE);
	BIND_ENUM_CONSTANT(WANDER);
	BIND_ENUM_CONSTANT(INVESTIGATE);
	BIND_ENUM_CONSTANT(CHASE);
	BIND_ENUM_CONSTANT(STALK);
	BIND_ENUM_CONSTANT(ATTACK);
	BIND_ENUM_CONSTANT(STAGGER);
	BIND_ENUM_CONSTANT(FLEE);
	BIND_ENUM_CONSTANT(SEARCH);
	BIND_ENUM_CONSTANT(DEAD);
	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "previous"), PropertyInfo(Variant::INT, "current")));
	ADD_SIGNAL(MethodInfo("attack_landed", PropertyInfo(Variant::OBJECT, "attack"), PropertyInfo(Variant::OBJECT, "target")));
	ADD_SIGNAL(MethodInfo("enemy_died", PropertyInfo(Variant::OBJECT, "enemy")));
	ADD_SIGNAL(MethodInfo("loot_dropped", PropertyInfo(Variant::ARRAY, "drops"), PropertyInfo(Variant::VECTOR3, "position")));
#define PROP(NAME, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &Enemy::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &Enemy::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);
#define RT(VARIANT, NAME) PropertyInfo(VARIANT, #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE)
#define RTC(VARIANT, NAME, CLS) PropertyInfo(VARIANT, #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, CLS)
	PROP(def, RTC(Variant::OBJECT, def, "EnemyDef"))
	PROP(health, RTC(Variant::OBJECT, health, "Health"))
	PROP(nav, RTC(Variant::OBJECT, nav, "NavigationAgent3D"))
	PROP(voice, RTC(Variant::OBJECT, voice, "AudioStreamPlayer3D"))
	PROP(effects, RTC(Variant::OBJECT, effects, "AudioStreamPlayer3D"))
	PROP(visual, RTC(Variant::OBJECT, visual, "EnemyVisual"))
	PROP(state, RT(Variant::INT, state))
	PROP(target, RTC(Variant::OBJECT, target, "Node3D"))
	PROP(awareness, RT(Variant::FLOAT, awareness))
	PROP(alerted, RT(Variant::BOOL, alerted))
	PROP(provoked, RT(Variant::BOOL, provoked))
	PROP(last_known, RT(Variant::VECTOR3, last_known))
	PROP(has_last_known, RT(Variant::BOOL, has_last_known))
	PROP(home, RT(Variant::VECTOR3, home))
	PROP(up, RT(Variant::VECTOR3, up))
	PROP(stuck_time, RT(Variant::FLOAT, stuck_time))
#undef PROP
#undef RT
#undef RTC
	ClassDB::bind_method(D_METHOD("hear_noise", "position", "radius", "source"), &Enemy::hear_noise);
	ClassDB::bind_method(D_METHOD("receive_alert", "who", "position"), &Enemy::receive_alert);
	ClassDB::bind_method(D_METHOD("apply_knockback", "push"), &Enemy::apply_knockback);
	ClassDB::bind_method(D_METHOD("_on_hit", "info", "applied"), &Enemy::_on_hit);
	ClassDB::bind_method(D_METHOD("_on_died"), &Enemy::_on_died);
	ClassDB::bind_method(D_METHOD("_play_fall"), &Enemy::_play_fall);
}

Node3D *Enemy::get_target() const { return Object::cast_to<Node3D>(live(target_id)); }
void Enemy::set_target(Node3D *p_value) { target_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

void Enemy::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	home = get_global_position();
	_last_position = get_global_position();
	add_to_group("enemies");
	_idle_for = randf_range_(1.0, 4.0);
	if (health != nullptr) {
		health->connect("hit", Callable(this, "_on_hit"));
		health->connect("died", Callable(this, "_on_died"));
	}
}

void Enemy::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint() || def.is_null()) {
		return;
	}
	if (state == DEAD) {
		_settle(p_delta);
		return;
	}
	const Vector3 gravity = get_gravity();
	up = gravity.length() > 0.001f ? -gravity.normalized() : Vector3(0, 1, 0);
	set_up_direction(up);
	_state_time += p_delta;
	_noise_cooldown = std::fmax(_noise_cooldown - p_delta, 0.0);
	_voice_lock = std::fmax(_voice_lock - p_delta, 0.0);
	_idle_calls(p_delta);
	const Array keys = _cooldowns.keys();
	for (int i = 0; i < keys.size(); i++) {
		_cooldowns[keys[i]] = std::fmax((double)_cooldowns[keys[i]] - p_delta, 0.0);
	}
	_update_target();
	_sense(p_delta);
	_think(p_delta);
	_animate();
}

// --- the world the enemy lives in -------------------------------------------------------------

Vector3 Enemy::_flat(const Vector3 &p_v) const {
	return p_v - up * p_v.dot(up);
}

Vector3 Enemy::_forward() const {
	return _flat(-get_global_transform().basis.get_column(2)).normalized();
}

double Enemy::_distance_to(const Vector3 &p_point) const {
	return (double)_flat(p_point - get_global_position()).length();
}

void Enemy::_update_target() {
	if (get_target() == nullptr) {
		set_target(Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player")));
	}
	if (Node3D *tgt = get_target()) {
		Health *th = Object::cast_to<Health>(tgt->get_node_or_null("Health"));
		if (th != nullptr && th->is_dead()) {
			set_target(nullptr);
			alerted = false;
			awareness = 0.0;
		}
	}
}

// --- sound -------------------------------------------------------------------------------------

// Plays one of the def's sounds for `event` on `speaker` (the voice by default); a cry does not cut off the one before it.
void Enemy::_sound(const StringName &p_event, AudioStreamPlayer3D *p_speaker, double p_pitch_spread) {
	AudioStreamPlayer3D *player = p_speaker != nullptr ? p_speaker : voice;
	if (player == nullptr) {
		return;
	}
	const Array files = def->sounds.get(p_event, Array());
	if (files.is_empty()) {
		return;
	}
	if (player == voice && player->is_playing() && _voice_lock > 0.0) {
		return;
	}
	const String path = files[UtilityFunctions::randi() % files.size()];
	Ref<AudioStream> stream = ResourceLoader::get_singleton()->load(path);
	player->set_stream(stream);
	const double jitter = randf_range_(1.0 - p_pitch_spread, 1.0 + p_pitch_spread);
	player->set_pitch_scale((float)(player == voice ? def->voice_pitch * jitter : jitter));
	player->play();
	if (player == voice) {
		_voice_lock = 0.4;
	}
}

// A calm call now and then while it is near the player (a far enemy stays silent: nobody would hear it).
void Enemy::_idle_calls(double p_delta) {
	if (voice == nullptr || !(state == IDLE || state == WANDER || state == SEARCH || state == INVESTIGATE)) {
		return;
	}
	_idle_sound_in -= p_delta;
	if (_idle_sound_in > 0.0) {
		return;
	}
	_idle_sound_in = randf_range_(6.0, 14.0);
	Node3D *tgt = get_target();
	if (tgt != nullptr && (double)get_global_position().distance_to(tgt->get_global_position()) < def->voice_range) {
		_sound("idle");
	}
}

// --- senses ------------------------------------------------------------------------------------

bool Enemy::_can_see(Node3D *p_who) const {
	const Vector3 to = p_who->get_global_position() - get_global_position();
	const Vector3 flat = _flat(to);
	if ((double)flat.length() > def->vision_range) {
		return false;
	}
	if ((double)flat.length() > 0.5 && deg_((double)_forward().angle_to(flat.normalized())) > def->vision_angle_deg * 0.5) {
		return false;
	}
	const Vector3 eye = get_global_position() + up * (real_t)std::fmin(def->capsule_height * 0.9, 1.6);
	const Vector3 aim = p_who->get_global_position() + up * 1.0f;
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(eye, aim, 1);
	TypedArray<RID> excluded;
	excluded.push_back(get_rid());
	query->set_exclude(excluded);
	return const_cast<Enemy *>(this)->get_world_3d()->get_direct_space_state()->intersect_ray(query).is_empty();
}

void Enemy::_sense(double p_delta) {
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		awareness = std::fmax(awareness - p_delta * 0.5, 0.0);
		return;
	}
	const double distance = _distance_to(tgt->get_global_position());
	bool perceived = false;
	if (_can_see(tgt)) {
		const double closeness = CLAMP(distance / std::fmax(def->vision_range, 0.1), 0.2, 1.0);
		awareness += p_delta / std::fmax(def->notice_time * closeness, 0.05);
		perceived = true;
	} else if (def->smell_range > 0.0 && distance <= def->smell_range) {
		awareness += p_delta / std::fmax(def->notice_time * 2.0, 0.1);
		perceived = true;
	} else {
		awareness -= p_delta / std::fmax(def->notice_time * 3.0, 0.1);
	}
	awareness = CLAMP(awareness, 0.0, 1.0);
	if (perceived) {
		_since_perceived = 0.0;
		if (awareness >= 1.0) {
			last_known = tgt->get_global_position();
			has_last_known = true;
			if (!alerted) {
				_notice(tgt);
			}
		}
	} else {
		_since_perceived += p_delta;
	}
}

// A noise in the world (EnemyNoise): it turns to where it came from; a loud one close by is as good as seeing the target.
void Enemy::hear_noise(const Vector3 &p_position, double p_radius, Object *p_source) {
	if (state == DEAD || def.is_null() || def->hearing_scale <= 0.0) {
		return;
	}
	const double heard_radius = p_radius * def->hearing_scale;
	const double distance = (double)get_global_position().distance_to(p_position);
	if (distance > heard_radius) {
		return;
	}
	last_known = p_position;
	has_last_known = true;
	const double loudness = 1.0 - distance / std::fmax(heard_radius, 0.1);
	awareness = CLAMP(awareness + 0.4 + loudness * 0.6, 0.0, 1.0);
	Node3D *source = Object::cast_to<Node3D>(p_source);
	if (source != nullptr && awareness >= 1.0 && !alerted) {
		_notice(source);
	} else if (state == IDLE || state == WANDER) {
		_change(INVESTIGATE);
	}
}

// A pack-mate or horde-mate saw something: it comes too.
void Enemy::receive_alert(Node3D *p_who, const Vector3 &p_position) {
	if (state == DEAD || alerted) {
		return;
	}
	last_known = p_position;
	has_last_known = true;
	awareness = 1.0;
	_notice(p_who, false);
}

void Enemy::_notice(Node3D *p_who, bool p_call_others) {
	alerted = true;
	set_target(p_who);
	awareness = 1.0;
	if (p_call_others && def->alert_radius > 0.0) {
		const TypedArray<Node> enemies = get_tree()->get_nodes_in_group("enemies");
		for (int i = 0; i < enemies.size(); i++) {
			Enemy *other = Object::cast_to<Enemy>((Object *)enemies[i]);
			if (other != nullptr && other != this && other->def->id == def->id && (double)get_global_position().distance_to(other->get_global_position()) <= def->alert_radius) {
				other->receive_alert(p_who, p_who->get_global_position());
			}
		}
	}
	_react_to_target();
}

// What noticing the target means depends on the animal.
void Enemy::_react_to_target() {
	Node3D *tgt = get_target();
	switch (def->temperament) {
		case EnemyDef::HUNTER:
			_change(CHASE);
			break;
		case EnemyDef::PREDATOR:
			if (_hurt_badly()) {
				_change(FLEE);
			} else if (tgt != nullptr && _distance_to(tgt->get_global_position()) > def->territory_radius) {
				_stalk_for = randf_range_(2.0, 4.0);
				_stalk_side = UtilityFunctions::randf() < 0.5 ? 1.0 : -1.0;
				_change(STALK);
			} else {
				_change(CHASE);
			}
			break;
		case EnemyDef::TERRITORIAL:
			if (provoked || (tgt != nullptr && _distance_to(tgt->get_global_position()) <= def->territory_radius)) {
				_change(CHASE);
			} else {
				alerted = false; // watches, does not act: it keeps the awareness and the cue
			}
			break;
		case EnemyDef::SKITTISH:
			_change(FLEE);
			break;
	}
}

bool Enemy::_hurt_badly() const {
	return def->flee_health_fraction > 0.0 && health != nullptr && health->current / health->max_health < def->flee_health_fraction;
}

// --- decisions ---------------------------------------------------------------------------------

void Enemy::_change(int p_next) {
	if (p_next == state) {
		return;
	}
	const int previous = state;
	state = p_next;
	_state_time = 0.0;
	if ((p_next == CHASE || p_next == FLEE || p_next == STALK) && (previous == IDLE || previous == WANDER || previous == INVESTIGATE || previous == SEARCH)) {
		_sound("alert"); // it has found something: the cry (a howl, a roar, a snort, a groan)
	}
	_stuck_time = 0.0;
	emit_signal("state_changed", previous, p_next);
}

void Enemy::_think(double p_delta) {
	switch (state) {
		case IDLE: _do_idle(p_delta); break;
		case WANDER: _do_wander(p_delta); break;
		case INVESTIGATE: _do_investigate(p_delta); break;
		case CHASE: _do_chase(p_delta); break;
		case STALK: _do_stalk(p_delta); break;
		case ATTACK: _do_attack(p_delta); break;
		case STAGGER: _do_stagger(p_delta); break;
		case FLEE: _do_flee(p_delta); break;
		case SEARCH: _do_search(p_delta); break;
		default: break;
	}
	if (state != DEAD) {
		_watch_for_territory();
	}
}

void Enemy::_watch_for_territory() {
	// a territorial animal that has noticed the target but held back attacks the moment it crosses the line; a skittish one bolts
	Node3D *tgt = get_target();
	if (tgt == nullptr || state == ATTACK || state == STAGGER || state == FLEE) {
		return;
	}
	const double distance = _distance_to(tgt->get_global_position());
	if (def->temperament == EnemyDef::TERRITORIAL && awareness >= 1.0 && distance <= def->territory_radius && state != CHASE) {
		alerted = true;
		_change(CHASE);
	} else if (def->temperament == EnemyDef::SKITTISH && awareness >= 0.6 && distance <= def->territory_radius) {
		alerted = true;
		_change(FLEE);
	}
}

void Enemy::_do_idle(double p_delta) {
	_move_flat(Vector3(), p_delta);
	if (get_target() != nullptr && awareness > 0.2 && has_last_known) {
		_turn_toward(last_known, p_delta);
	}
	if (_state_time >= _idle_for && def->wander_radius > 0.0) {
		_pick_wander_point();
		_change(WANDER);
	}
}

void Enemy::_pick_wander_point() {
	const double angle = UtilityFunctions::randf() * Math_TAU;
	const Vector3 forward_axis(0, 0, -1);
	const Vector3 right_axis(1, 0, 0);
	const Vector3 basis_x = up.cross(std::abs((double)up.dot(forward_axis)) < 0.9 ? forward_axis : right_axis).normalized();
	const Vector3 basis_z = basis_x.cross(up);
	_wander_point = home + (basis_x * (real_t)std::cos(angle) + basis_z * (real_t)std::sin(angle)) * (real_t)randf_range_(2.0, def->wander_radius);
	_idle_for = randf_range_(2.0, 6.0);
}

void Enemy::_do_wander(double p_delta) {
	if (_go_to(_wander_point, def->walk_speed, p_delta, 0.8)) {
		_change(IDLE);
	} else if (_stuck_time > 1.5) {
		_change(IDLE);
	}
}

void Enemy::_do_investigate(double p_delta) {
	if (!has_last_known) {
		_change(IDLE);
		return;
	}
	if (_go_to(last_known, def->walk_speed * 1.3, p_delta, 1.2) || _stuck_time > 2.0) {
		_change(SEARCH);
	}
}

void Enemy::_do_search(double p_delta) {
	// stand and look about where the target was last known, then go back to its business
	_move_flat(Vector3(), p_delta);
	const double sweep = std::sin(_state_time * 1.2) * 1.4;
	_turn_toward(get_global_position() + _forward().rotated(up, (real_t)sweep) * 3.0f, p_delta);
	if (_state_time >= def->search_time) {
		alerted = false;
		awareness = 0.0;
		_change(def->wander_radius > 0.0 ? WANDER : IDLE);
		_pick_wander_point();
	}
}

void Enemy::_do_chase(double p_delta) {
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		_change(SEARCH);
		return;
	}
	if (_hurt_badly()) {
		_change(FLEE);
		return;
	}
	const bool see_goal = _since_perceived < 0.5 || (def->smell_range > 0.0 && _distance_to(tgt->get_global_position()) <= def->smell_range);
	const Vector3 goal = see_goal ? tgt->get_global_position() : last_known;
	const double distance = _distance_to(tgt->get_global_position());
	Ref<AttackDef> attack = def->pick_attack(distance, _cooldowns);
	if (attack.is_valid() && _since_perceived < 1.5) {
		_start_attack(attack);
		return;
	}
	_go_to(goal, def->run_speed, p_delta, def->close_in_distance(), _since_perceived < 0.5 ? tgt : nullptr);
	// it gives up when it has gone to where it last knew the target and found nothing (or, if it cannot get there, long after): not on a timer that runs out while it is still walking
	const bool arrived = !has_last_known || _distance_to(last_known) < std::fmax(def->close_in_distance(), 2.0);
	if ((arrived && _since_perceived > 1.0) || _since_perceived > def->lose_interest_time * 5.0) {
		_change(SEARCH);
	}
}

void Enemy::_do_stalk(double p_delta) {
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		_change(SEARCH);
		return;
	}
	if (_hurt_badly()) {
		_change(FLEE);
		return;
	}
	const Vector3 to = _flat(tgt->get_global_position() - get_global_position());
	const double distance = (double)to.length();
	// circle the target at the stalking distance, eyes on it
	const Vector3 tangent = to.normalized().cross(up) * (real_t)_stalk_side;
	const double radial = distance - def->territory_radius * 0.6;
	const Vector3 wanted = (tangent + to.normalized() * (real_t)CLAMP(radial, -1.0, 1.0) * 0.8f).normalized() * (real_t)(def->walk_speed * 0.55);
	_move_flat(wanted, p_delta);
	_turn_toward(tgt->get_global_position(), p_delta);
	if (_state_time >= _stalk_for || distance <= def->territory_radius * 0.5) {
		_change(CHASE);
	}
}

void Enemy::_do_flee(double p_delta) {
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		_change(IDLE);
		return;
	}
	Vector3 away = _flat(get_global_position() - tgt->get_global_position());
	const double distance = (double)away.length();
	away = distance > 0.01 ? away.normalized() : _forward();
	const Vector3 goal = get_global_position() + away * 12.0f;
	_go_to(goal, def->run_speed, p_delta, 1.0);
	// cornered: a fleeing animal with teeth fights when the target is on it and it cannot get away
	Ref<AttackDef> attack = def->pick_attack(distance, _cooldowns);
	if (attack.is_valid() && (_stuck_time > 0.6 || distance < def->max_reach() * 0.7)) {
		_start_attack(attack);
		return;
	}
	if (distance > std::fmax(def->territory_radius * 2.5, 15.0)) {
		_flee_calm += p_delta;
		if (_flee_calm > 2.0) {
			_flee_calm = 0.0;
			alerted = false;
			awareness = 0.0;
			_change(IDLE);
		}
	} else {
		_flee_calm = 0.0;
	}
}

void Enemy::_do_stagger(double p_delta) {
	_move_flat(Vector3(), p_delta);
	if (_state_time >= _stagger_length) {
		_change(alerted && get_target() != nullptr && !_hurt_badly() ? CHASE : (_hurt_badly() ? FLEE : SEARCH));
	}
}

// --- attacking ---------------------------------------------------------------------------------

void Enemy::_start_attack(const Ref<AttackDef> &p_attack) {
	_attack = p_attack;
	_attack_time = 0.0;
	_attack_landed = false;
	_cooldowns[p_attack->attack_name] = p_attack->cooldown + p_attack->total_time();
	_change(ATTACK);
	_sound("attack");
	const double length = visual.is_valid() ? visual->length_of(p_attack->clip) : 0.0;
	const double speed = length > 0.0 ? length / p_attack->total_time() : 1.0;
	if (visual.is_valid()) {
		visual->play(p_attack->clip, speed, 0.1);
	}
}

void Enemy::_do_attack(double p_delta) {
	_attack_time += p_delta;
	Ref<AttackDef> attack = _attack;
	if (attack.is_null()) {
		_change(CHASE);
		return;
	}
	Node3D *tgt = get_target();
	if (_attack_time < attack->contact_time && tgt != nullptr) {
		_turn_toward(tgt->get_global_position(), p_delta * 1.5);
	}
	Vector3 drive;
	if (attack->kind == AttackDef::POUNCE && _attack_time < attack->contact_time) {
		drive = _forward() * (real_t)attack->lunge_speed;
	}
	_move_flat(drive, p_delta, 30.0);
	if (!_attack_landed && _attack_time >= attack->contact_time) {
		_attack_landed = true;
		_resolve_attack(attack);
	}
	if (_attack_time >= attack->total_time()) {
		_attack.unref();
		if (alerted && get_target() != nullptr) {
			_change((_hurt_badly() || def->temperament == EnemyDef::SKITTISH) ? FLEE : CHASE);
		} else {
			_change(SEARCH);
		}
	}
}

void Enemy::_resolve_attack(const Ref<AttackDef> &p_attack) {
	if (p_attack->kind == AttackDef::PROJECTILE) {
		_launch_projectile(p_attack);
		return;
	}
	if (_noise_cooldown <= 0.0 && p_attack->noise_radius > 0.0) {
		_noise_cooldown = 0.5;
		EnemyNoise::emit(get_tree(), get_global_position(), p_attack->noise_radius, this);
	}
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		return;
	}
	const Vector3 to = _flat(tgt->get_global_position() - get_global_position());
	const double distance = (double)to.length();
	if (distance > p_attack->reach + 0.35) {
		return;
	}
	if (distance > 0.2 && deg_((double)_forward().angle_to(to.normalized())) > p_attack->cone_degrees) {
		return;
	}
	Health *target_health = Object::cast_to<Health>(tgt->get_node_or_null("Health"));
	if (target_health == nullptr) {
		return;
	}
	const Vector3 direction = distance > 0.01 ? to.normalized() : _forward();
	Ref<DamageInfo> info = DamageInfo::make(p_attack->damage, p_attack->damage_type, this);
	info->at(tgt->get_global_position() + up * 1.0f, -direction, direction);
	info->pushing(p_attack->knockback, p_attack->stagger);
	if (target_health->apply_hit(info) > 0.0) {
		emit_signal("attack_landed", p_attack, tgt);
		_sound("impact", effects);
		// the blow shoves the target: the player's own hit() (a stagger, a fall when it is hard); anything else gets a plain push
		if (tgt->has_method("hit")) {
			tgt->call("hit", direction * (real_t)(p_attack->knockback * TARGET_MASS));
		} else if (tgt->has_method("apply_knockback")) {
			tgt->call("apply_knockback", direction * (real_t)p_attack->knockback);
		}
	}
}

// --- being hurt and dying ----------------------------------------------------------------------

void Enemy::_on_hit(const Ref<DamageInfo> &p_info, double p_applied) {
	if (state == DEAD || p_applied <= 0.0 || p_info.is_null()) {
		return;
	}
	Node3D *source = Object::cast_to<Node3D>(p_info->get_source());
	if (source != nullptr && source != this) {
		provoked = true;
		if (!alerted) {
			last_known = source->get_global_position();
			has_last_known = true;
			_notice(source);
		}
	}
	_knock += _flat(p_info->direction) * (real_t)p_info->knockback;
	_bleed(p_applied);
	_sound("hit");
	_sound("impact", effects);
	double flinch = p_info->stagger;
	if (flinch <= 0.0 && p_applied >= def->flinch_damage) {
		flinch = def->flinch_time;
	}
	if (_hurt_badly() && state != FLEE) {
		_attack.unref();
		_change(FLEE);
		return;
	}
	if (flinch <= 0.0) {
		return;
	}
	// a blow staggers it unless it is already past the wind-up of its own attack (then the attack lands first)
	const bool winding_up = state == ATTACK && _attack.is_valid() && _attack_time < _attack->contact_time * 0.6;
	if (state != ATTACK || winding_up) {
		_stagger_length = flinch;
		_attack.unref();
		_change(STAGGER);
		if (visual.is_valid()) {
			visual->play("hit", 1.0, 0.05);
		}
	}
}

void Enemy::_on_died() {
	if (state == DEAD) {
		return;
	}
	_change(DEAD);
	remove_from_group("enemies");
	set_collision_layer(0);
	set_velocity(Vector3());
	if (visual.is_valid()) {
		visual->play("death", 1.0, 0.1);
	}
	_voice_lock = 0.0;
	_pool_of_blood();
	if (voice != nullptr) {
		voice->stop();
	}
	_sound("death");
	get_tree()->create_timer(0.6)->connect("timeout", Callable(this, "_play_fall"));
	_drop_loot();
	emit_signal("enemy_died", this);
	if (def->corpse_seconds > 0.0) {
		get_tree()->create_timer(def->corpse_seconds)->connect("timeout", Callable(this, "queue_free"));
	}
}

// Where world effects go: the current scene, or this enemy's own parent when there is none (a test run).
Node *Enemy::_world_root() const {
	return get_tree()->get_current_scene() != nullptr ? get_tree()->get_current_scene() : get_parent();
}

// A small splat on the ground near the wound (more for a bigger blow).
void Enemy::_bleed(double p_applied) {
	if (def->blood_amount <= 0.0 || !is_inside_tree() || UtilityFunctions::randf() > 0.7) {
		return;
	}
	const Vector3 spot = get_global_position() + _flat(Vector3((real_t)randf_range_(-0.5, 0.5), 0.0f, (real_t)randf_range_(-0.5, 0.5)));
	const double radius = CLAMP(0.12 + p_applied / 160.0, 0.12, 0.45) * def->blood_amount;
	BloodDecal::spawn(_world_root(), spot, up, radius, def->blood_colour, 0.4);
}

// The pool that spreads under the body while it settles.
void Enemy::_pool_of_blood() {
	if (def->blood_amount <= 0.0 || !is_inside_tree()) {
		return;
	}
	const double radius = def->capsule_radius * 2.4 * def->blood_amount;
	BloodDecal::spawn(_world_root(), get_global_position(), up, radius, def->blood_colour, 7.0, 150.0);
}

// A lobbed blob at where the target will be (it leads a walking target a little).
void Enemy::_launch_projectile(const Ref<AttackDef> &p_attack) {
	Node3D *tgt = get_target();
	if (tgt == nullptr) {
		return;
	}
	const Vector3 mouth = get_global_position() + up * (real_t)std::fmin(def->capsule_height * 0.85, 1.6) + _forward() * 0.3f;
	Vector3 lead;
	if (CharacterBody3D *body = Object::cast_to<CharacterBody3D>(tgt)) {
		lead = body->get_velocity() * (real_t)((double)mouth.distance_to(tgt->get_global_position()) / std::fmax(p_attack->projectile_speed, 1.0));
	}
	const Vector3 aim = tgt->get_global_position() + up * 1.1f + Vector3(lead.x, 0.0f, lead.z);
	Ref<DamageInfo> blow = DamageInfo::make(p_attack->damage, p_attack->damage_type, this);
	blow->pushing(p_attack->knockback, p_attack->stagger);
	EnemyProjectile::launch(_world_root(), mouth, aim, p_attack->projectile_speed, blow, this, p_attack->projectile_gravity);
	emit_signal("attack_landed", p_attack, tgt);
	_sound("impact", effects);
}

void Enemy::_play_fall() {
	if (is_inside_tree()) {
		_sound("fall", effects, 0.15);
	}
}

void Enemy::_drop_loot() {
	Array drops;
	for (int i = 0; i < def->loot.size(); i++) {
		const Dictionary entry = def->loot[i];
		if (UtilityFunctions::randf() > (double)entry.get("chance", 1.0) || !entry.has("item")) {
			continue;
		}
		const int count = (int)UtilityFunctions::randi_range((int)entry.get("min", 1), (int)entry.get("max", 1));
		if (count > 0) {
			Dictionary drop;
			drop["item"] = entry["item"];
			drop["count"] = count;
			drops.push_back(drop);
		}
	}
	if (!drops.is_empty()) {
		emit_signal("loot_dropped", drops, get_global_position());
	}
}

void Enemy::_settle(double p_delta) {
	set_velocity(_knock);
	_knock = move_toward_(_knock, Vector3(), 12.0 * p_delta);
	if (!is_on_floor()) {
		set_velocity(get_velocity() + get_gravity() * (real_t)p_delta);
	}
	move_and_slide();
}

// --- movement ----------------------------------------------------------------------------------

// Walk toward `point` (the navmesh when there is one, straight otherwise). Returns true when within `arrive` of it.
bool Enemy::_go_to(const Vector3 &p_point, double p_speed, double p_delta, double p_arrive, Node3D *p_look_at_target) {
	const double distance = _distance_to(p_point);
	if (distance <= p_arrive) {
		_move_flat(Vector3(), p_delta);
		return true;
	}
	Vector3 step_goal = p_point;
	const RID map = nav != nullptr ? nav->get_navigation_map() : RID();
	NavigationServer3D *server = NavigationServer3D::get_singleton();
	if (nav != nullptr && map.is_valid() && server->map_get_iteration_id(map) > 0 && !server->map_get_regions(map).is_empty()) {
		_nav_repath -= p_delta;
		if (_nav_repath <= 0.0 || (double)nav->get_target_position().distance_to(p_point) > 1.0) {
			nav->set_target_position(p_point);
			_nav_repath = 0.3;
		}
		if (!nav->is_navigation_finished()) {
			const Vector3 next_step = nav->get_next_path_position();
			// (a path with no real next point: walk straight)
			if ((double)_flat(next_step - get_global_position()).length() > 0.05) {
				step_goal = next_step;
			}
		}
	}
	Vector3 heading = _flat(step_goal - get_global_position());
	heading = heading.length() > 0.01f ? heading.normalized() : _forward();
	heading = _avoid_obstacles(heading, p_delta);
	heading = _separate(heading);
	_move_flat(heading * (real_t)p_speed, p_delta);
	if (p_look_at_target != nullptr) {
		_turn_toward(p_look_at_target->get_global_position(), p_delta);
	} else {
		_turn_to_direction(heading, p_delta);
	}
	// stuck: asked to move, went nowhere
	if ((double)_flat(get_global_position() - _last_position).length() < p_speed * p_delta * 0.15) {
		_stuck_time += p_delta;
	} else {
		_stuck_time = 0.0;
	}
	_last_position = get_global_position();
	return false;
}

// Steering round obstacles without a navmesh: if the way ahead is blocked it picks the side with more room, commits to it for a moment and keeps sidestepping until the line to the goal is clear again.
Vector3 Enemy::_avoid_obstacles(const Vector3 &p_heading, double p_delta) {
	const Vector3 from = get_global_position() + up * 0.5f;
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	_avoid_hold = std::fmax(_avoid_hold - p_delta, 0.0);
	if (_blocked_distance(space, from, p_heading, 2.6) < 0.0) { // (clear ahead)
		if (_avoid_hold <= 0.0) {
			_avoid_side = 0.0;
		}
		return _avoid_side == 0.0 ? p_heading : p_heading.rotated(up, (real_t)(_avoid_side * 0.5));
	}
	if (_avoid_side == 0.0) {
		const double left = _blocked_distance(space, from, p_heading.rotated(up, 0.8f), 5.0);
		const double right = _blocked_distance(space, from, p_heading.rotated(up, -0.8f), 5.0);
		const double left_room = left < 0.0 ? 5.0 : left;
		const double right_room = right < 0.0 ? 5.0 : right;
		_avoid_side = left_room >= right_room ? 1.0 : -1.0;
	}
	_avoid_hold = 1.4;
	return p_heading.rotated(up, (real_t)(_avoid_side * 1.25));
}

// How far (m) the ray from `from` along `direction` runs before it meets something, or -1 if it reaches `length` clear.
double Enemy::_blocked_distance(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_from, const Vector3 &p_direction, double p_length) {
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_from, p_from + p_direction * (real_t)p_length, 1);
	TypedArray<RID> excluded;
	excluded.push_back(get_rid());
	query->set_exclude(excluded);
	const Dictionary hit = p_space->intersect_ray(query);
	if (hit.is_empty()) {
		return -1.0;
	}
	return (double)p_from.distance_to((Vector3)hit["position"]);
}

Vector3 Enemy::_separate(const Vector3 &p_heading) {
	Vector3 push;
	const TypedArray<Node> enemies = get_tree()->get_nodes_in_group("enemies");
	for (int i = 0; i < enemies.size(); i++) {
		Node3D *other = Object::cast_to<Node3D>((Object *)enemies[i]);
		if (other == nullptr || other == this) {
			continue;
		}
		const Vector3 away = _flat(get_global_position() - other->get_global_position());
		const double gap = (double)away.length();
		if (gap < def->capsule_radius * 2.4 && gap > 0.001) {
			push += away.normalized() * (real_t)(1.0 - gap / (def->capsule_radius * 2.4));
		}
	}
	return push != Vector3() ? (p_heading + push * 0.8f).normalized() : p_heading;
}

// Accelerate the horizontal velocity to `wanted` (keeps the vertical part to gravity), add the knockback and move.
void Enemy::_move_flat(const Vector3 &p_wanted, double p_delta, double p_acceleration) {
	const double accel = p_acceleration < 0.0 ? def->acceleration : p_acceleration;
	_walk = move_toward_(_walk, p_wanted, accel * p_delta);
	_knock = move_toward_(_knock, Vector3(), 10.0 * p_delta);
	const Vector3 velocity = get_velocity();
	Vector3 vertical = up * velocity.dot(up);
	if (is_on_floor()) {
		vertical = Vector3();
	} else {
		vertical += get_gravity() * (real_t)p_delta;
	}
	set_velocity(_walk + _knock + vertical);
	move_and_slide();
}

void Enemy::_turn_toward(const Vector3 &p_point, double p_delta) {
	const Vector3 to = _flat(p_point - get_global_position());
	if (to.length() > 0.05f) {
		_turn_to_direction(to.normalized(), p_delta);
	}
}

void Enemy::_turn_to_direction(const Vector3 &p_direction, double p_delta) {
	const double angle = (double)_forward().signed_angle_to(p_direction, up);
	const double step = CLAMP(angle, -def->turn_speed * p_delta, def->turn_speed * p_delta);
	global_rotate(up, (real_t)step);
}

// --- animation ---------------------------------------------------------------------------------

void Enemy::_animate() {
	if (visual.is_null() || state == ATTACK || state == STAGGER || state == DEAD) {
		return;
	}
	const double speed = (double)_walk.length();
	if (speed < 0.12) {
		visual->play("idle", 1.0);
	} else if (speed < (def->walk_speed + def->run_speed) * 0.5 || state == WANDER || state == INVESTIGATE || state == STALK) {
		const bool stalking = state == STALK;
		const double clip_speed = stalking ? def->stalk_clip_speed : def->walk_clip_speed;
		visual->play(stalking ? StringName("stalk") : StringName("walk"), CLAMP(speed / std::fmax(clip_speed > 0.0 ? clip_speed : def->walk_speed, 0.1), 0.4, 2.4));
	} else {
		visual->play("run", CLAMP(speed / std::fmax(def->run_clip_speed > 0.0 ? def->run_clip_speed : def->run_speed, 0.1), 0.5, 2.0));
	}
}

// The player and other bodies may push this enemy.
void Enemy::apply_knockback(const Vector3 &p_push) {
	_knock += _flat(p_push);
}

// ---------------------------------------------------------------------------------------------------------
// EnemyFactory: builds a living Enemy from an EnemyDef (physics body and capsule, Health set from the def, a NavigationAgent3D and the visual with its animation map).

void EnemyFactory::_bind_methods() {
	ClassDB::bind_static_method("EnemyFactory", D_METHOD("spawn", "def", "seed_value"), &EnemyFactory::spawn, DEFVAL(0));
	ClassDB::bind_static_method("EnemyFactory", D_METHOD("create", "def", "model"), &EnemyFactory::create, DEFVAL(Variant()));
}

// An enemy with its body chosen from its archetype: humanoids get a generated zombie human, others the def's own model.
Enemy *EnemyFactory::spawn(const Ref<EnemyDef> &p_def, int p_seed_value) {
	Node3D *model = nullptr;
	if (p_def->archetype == EnemyDef::HUMANOID && p_def->visual_scene.is_null()) {
		model = ZombieAppearance::create(p_seed_value);
	}
	return create(p_def, model);
}

Enemy *EnemyFactory::create(const Ref<EnemyDef> &p_def, Node3D *p_model) {
	Enemy *enemy = memnew(Enemy);
	enemy->set_name(p_def->display_name);
	enemy->def = p_def;
	enemy->set_collision_layer(4);
	enemy->set_collision_mask(1);
	enemy->set_floor_max_angle((real_t)Math::deg_to_rad(50.0));
	enemy->set_floor_snap_length((real_t)p_def->step_height);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<CapsuleShape3D> capsule;
	capsule.instantiate();
	capsule->set_radius((real_t)p_def->capsule_radius);
	capsule->set_height((real_t)std::fmax(p_def->capsule_height, p_def->capsule_radius * 2.0 + 0.01));
	shape->set_shape(capsule);
	shape->set_position(Vector3(0.0f, capsule->get_height() * 0.5f, 0.0f));
	shape->set_name("CollisionShape3D");
	enemy->add_child(shape);
	Health *health = memnew(Health);
	health->set_name("Health");
	health->max_health = p_def->max_health;
	health->armor = p_def->armor;
	health->resistances = p_def->resistances.duplicate();
	health->head_multiplier = p_def->head_multiplier;
	health->limb_multiplier = p_def->limb_multiplier;
	health->head_height = p_def->head_height;
	health->limb_height = p_def->limb_height;
	enemy->add_child(health);
	enemy->health = health;
	NavigationAgent3D *nav = memnew(NavigationAgent3D);
	nav->set_name("NavigationAgent3D");
	nav->set_radius((real_t)p_def->capsule_radius);
	nav->set_path_desired_distance(0.6f);
	nav->set_target_desired_distance(0.8f);
	nav->set_max_speed((real_t)p_def->run_speed);
	enemy->add_child(nav);
	enemy->nav = nav;
	if (!p_def->sounds.is_empty()) {
		for (const char *player_name : { "Voice", "Effects" }) {
			AudioStreamPlayer3D *speaker = memnew(AudioStreamPlayer3D);
			speaker->set_name(player_name);
			speaker->set_max_distance((real_t)p_def->voice_range);
			speaker->set_unit_size(6.0f);
			speaker->set_position(Vector3(0.0f, (real_t)(p_def->capsule_height * 0.8), 0.0f));
			enemy->add_child(speaker);
			if (String(player_name) == "Voice") {
				enemy->voice = speaker;
			} else {
				enemy->effects = speaker;
			}
		}
	}
	if (p_def->show_health_bar) {
		WorldHealthBar *bar = memnew(WorldHealthBar);
		bar->set_name("WorldHealthBar");
		bar->set_position(Vector3(0.0f, (real_t)(p_def->capsule_height + 0.45), 0.0f));
		bar->set_scale(Vector3(1, 1, 1) * (real_t)p_def->health_bar_scale);
		enemy->add_child(bar);
	}
	Node3D *body = p_model;
	if (body == nullptr && p_def->visual_scene.is_valid()) {
		body = Object::cast_to<Node3D>(p_def->visual_scene->instantiate());
	}
	if (body != nullptr) {
		body->set_name("Visual");
		if (p_def->archetype == EnemyDef::QUADRUPED) {
			_apply_coat(body);
		}
		body->rotate_y((real_t)Math::deg_to_rad(p_def->visual_yaw_degrees));
		body->set_scale(body->get_scale() * (real_t)p_def->visual_scale);
		enemy->add_child(body);
		AnimationPlayer *anim_player = Object::cast_to<AnimationPlayer>(body->find_child("AnimationPlayer", true, false));
		Ref<EnemyVisual> visual;
		visual.instantiate();
		visual->setup(body, anim_player, p_def->clips);
		if (anim_player != nullptr) {
			for (const char *logical : { "idle", "walk", "run", "stalk" }) {
				const StringName clip_name = p_def->clips.get(StringName(logical), StringName());
				if (clip_name != StringName() && anim_player->has_animation(clip_name)) {
					anim_player->get_animation(clip_name)->set_loop_mode(Animation::LOOP_LINEAR);
				}
			}
		}
		enemy->visual = visual;
	}
	return enemy;
}

// The painted coat (vertex colours from tools/blender/make_animals.py) with the fur shader on an animal's meshes.
void EnemyFactory::_apply_coat(Node *p_body) {
	static Ref<ShaderMaterial> coat_material;
	if (coat_material.is_null()) {
		coat_material.instantiate();
		coat_material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/animal_fur.gdshader"));
	}
	const TypedArray<Node> meshes = p_body->find_children("*", "MeshInstance3D", true, false);
	for (int i = 0; i < meshes.size(); i++) {
		Object::cast_to<MeshInstance3D>((Object *)meshes[i])->set_material_override(coat_material);
	}
}

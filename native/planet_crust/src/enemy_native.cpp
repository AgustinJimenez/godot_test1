#include "enemy_native_internal.h"

namespace {
Object *live(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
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

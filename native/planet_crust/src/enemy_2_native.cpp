#include "enemy_native_internal.h"

namespace {
const double TARGET_MASS = 78.0; // kg: a blow's knockback (m/s) times this is the impulse the player's hit() wants
Vector3 move_toward_(const Vector3 &p_from, const Vector3 &p_to, double p_delta) {
	const Vector3 d = p_to - p_from;
	const double len = (double)d.length();
	return (len <= p_delta || len < 1e-9) ? p_to : p_from + d / (real_t)len * (real_t)p_delta;
}

} // namespace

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

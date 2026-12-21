#pragma once

// Native port of systems/enemies/enemy.gd: one living enemy driven by its EnemyDef (senses, temperament, attacks, flinching, fleeing, dying).

#include "enemies_native.h"
#include "game_items_native.h"

#include <godot_cpp/classes/audio_stream_player3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/navigation_agent3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>

namespace godot {

class Enemy : public CharacterBody3D {
	GDCLASS(Enemy, CharacterBody3D)

public:
	enum State { IDLE, WANDER, INVESTIGATE, CHASE, STALK, ATTACK, STAGGER, FLEE, SEARCH, DEAD };

	Ref<EnemyDef> def;
	Health *health = nullptr;
	NavigationAgent3D *nav = nullptr;
	AudioStreamPlayer3D *voice = nullptr;
	AudioStreamPlayer3D *effects = nullptr;
	Ref<EnemyVisual> visual;
	int state = IDLE;
	uint64_t target_id = 0;
	double awareness = 0.0;
	bool alerted = false;
	bool provoked = false;
	Vector3 last_known;
	bool has_last_known = false;
	Vector3 home;
	Vector3 up = Vector3(0, 1, 0);

	double _state_time = 0.0;
	double _since_perceived = 0.0;
	Vector3 _wander_point;
	double _idle_for = 2.0;
	Dictionary _cooldowns;
	Ref<AttackDef> _attack;
	double _attack_time = 0.0;
	bool _attack_landed = false;
	double _stalk_for = 3.0;
	double _stalk_side = 1.0;
	double _flee_calm = 0.0;
	double _nav_repath = 0.0;
	double _stuck_time = 0.0;
	double _avoid_side = 0.0;
	double _avoid_hold = 0.0;
	Vector3 _last_position;
	Vector3 _knock;
	Vector3 _walk;
	double _noise_cooldown = 0.0;
	double _idle_sound_in = 4.0;
	double _voice_lock = 0.0;
	double _stagger_length = 0.3;

protected:
	static void _bind_methods();

public:
	Node3D *get_target() const;
	void set_target(Node3D *p_value);
	Ref<EnemyDef> get_def() const { return def; }
	void set_def(const Ref<EnemyDef> &p_value) { def = p_value; }
	Health *get_health() const { return health; }
	void set_health(Health *p_value) { health = p_value; }
	NavigationAgent3D *get_nav() const { return nav; }
	void set_nav(NavigationAgent3D *p_value) { nav = p_value; }
	AudioStreamPlayer3D *get_voice() const { return voice; }
	void set_voice(AudioStreamPlayer3D *p_value) { voice = p_value; }
	AudioStreamPlayer3D *get_effects() const { return effects; }
	void set_effects(AudioStreamPlayer3D *p_value) { effects = p_value; }
	Ref<EnemyVisual> get_visual() const { return visual; }
	void set_visual(const Ref<EnemyVisual> &p_value) { visual = p_value; }
	int get_state() const { return state; }
	void set_state(int p_value) { state = p_value; }
	double get_awareness() const { return awareness; }
	void set_awareness(double p_value) { awareness = p_value; }
	bool get_alerted() const { return alerted; }
	void set_alerted(bool p_value) { alerted = p_value; }
	bool get_provoked() const { return provoked; }
	void set_provoked(bool p_value) { provoked = p_value; }
	Vector3 get_last_known() const { return last_known; }
	void set_last_known(const Vector3 &p_value) { last_known = p_value; }
	bool get_has_last_known() const { return has_last_known; }
	void set_has_last_known(bool p_value) { has_last_known = p_value; }
	Vector3 get_home() const { return home; }
	void set_home(const Vector3 &p_value) { home = p_value; }
	Vector3 get_up() const { return up; }
	void set_up(const Vector3 &p_value) { up = p_value; }
	double get_stuck_time() const { return _stuck_time; }
	void set_stuck_time(double p_value) { _stuck_time = p_value; }

	void _ready() override;
	void _physics_process(double p_delta) override;

	Vector3 _flat(const Vector3 &p_v) const;
	Vector3 _forward() const;
	double _distance_to(const Vector3 &p_point) const;
	void _update_target();
	void _sound(const StringName &p_event, AudioStreamPlayer3D *p_speaker = nullptr, double p_pitch_spread = 0.1);
	void _idle_calls(double p_delta);
	bool _can_see(Node3D *p_who) const;
	void _sense(double p_delta);
	void hear_noise(const Vector3 &p_position, double p_radius, Object *p_source);
	void receive_alert(Node3D *p_who, const Vector3 &p_position);
	void _notice(Node3D *p_who, bool p_call_others = true);
	void _react_to_target();
	bool _hurt_badly() const;
	void _change(int p_next);
	void _think(double p_delta);
	void _watch_for_territory();
	void _do_idle(double p_delta);
	void _pick_wander_point();
	void _do_wander(double p_delta);
	void _do_investigate(double p_delta);
	void _do_search(double p_delta);
	void _do_chase(double p_delta);
	void _do_stalk(double p_delta);
	void _do_flee(double p_delta);
	void _do_stagger(double p_delta);
	void _start_attack(const Ref<AttackDef> &p_attack);
	void _do_attack(double p_delta);
	void _resolve_attack(const Ref<AttackDef> &p_attack);
	void _on_hit(const Ref<DamageInfo> &p_info, double p_applied);
	void _on_died();
	Node *_world_root() const;
	void _bleed(double p_applied);
	void _pool_of_blood();
	void _launch_projectile(const Ref<AttackDef> &p_attack);
	void _play_fall();
	void _drop_loot();
	void _settle(double p_delta);
	bool _go_to(const Vector3 &p_point, double p_speed, double p_delta, double p_arrive, Node3D *p_look_at_target = nullptr);
	Vector3 _avoid_obstacles(const Vector3 &p_heading, double p_delta);
	double _blocked_distance(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_from, const Vector3 &p_direction, double p_length);
	Vector3 _separate(const Vector3 &p_heading);
	void _move_flat(const Vector3 &p_wanted, double p_delta, double p_acceleration = -1.0);
	void _turn_toward(const Vector3 &p_point, double p_delta);
	void _turn_to_direction(const Vector3 &p_direction, double p_delta);
	void _animate();
	void apply_knockback(const Vector3 &p_push);
};

class EnemyFactory : public RefCounted {
	GDCLASS(EnemyFactory, RefCounted)

protected:
	static void _bind_methods();

public:
	static Enemy *spawn(const Ref<EnemyDef> &p_def, int p_seed_value = 0);
	static Enemy *create(const Ref<EnemyDef> &p_def, Node3D *p_model = nullptr);
	static void _apply_coat(Node *p_body);
};

} // namespace godot

VARIANT_ENUM_CAST(godot::Enemy::State);

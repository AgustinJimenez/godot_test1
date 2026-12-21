#pragma once

// Native ports of the enemy data and helper classes (they were GDScript in systems/enemies): AttackDef, EnemyDef, EnemyNoise, BloodDecal, EnemyProjectile, EnemyVisual.

#include "game_items_native.h"

#include <vector>

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/decal.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class AttackDef : public Resource {
	GDCLASS(AttackDef, Resource)

public:
	enum Kind { STRIKE, POUNCE, PROJECTILE };

	StringName attack_name = "strike";
	int kind = STRIKE;
	StringName clip = "attack";
	double damage = 10.0;
	int damage_type = DamageInfo::CLAW;
	double reach = 1.4;
	double min_range = 0.0;
	double cone_degrees = 60.0;
	double contact_time = 0.5;
	double recover_time = 0.5;
	double cooldown = 1.5;
	double knockback = 2.0;
	double stagger = 0.3;
	double lunge_speed = 0.0;
	double projectile_speed = 14.0;
	double projectile_gravity = 12.0;
	double weight = 1.0;
	double noise_radius = 6.0;

protected:
	static void _bind_methods();

public:
#define AD(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	AD(attack_name, StringName)
	AD(kind, int)
	AD(clip, StringName)
	AD(damage, double)
	AD(damage_type, int)
	AD(reach, double)
	AD(min_range, double)
	AD(cone_degrees, double)
	AD(contact_time, double)
	AD(recover_time, double)
	AD(cooldown, double)
	AD(knockback, double)
	AD(stagger, double)
	AD(lunge_speed, double)
	AD(projectile_speed, double)
	AD(projectile_gravity, double)
	AD(weight, double)
	AD(noise_radius, double)
#undef AD
	double total_time() const { return contact_time + recover_time; }
};

class EnemyDef : public Resource {
	GDCLASS(EnemyDef, Resource)

public:
	enum Archetype { HUMANOID, QUADRUPED };
	enum Temperament { HUNTER, TERRITORIAL, PREDATOR, SKITTISH };

	StringName id = "zombie";
	String display_name = "Zombie";
	int archetype = HUMANOID;
	int temperament = HUNTER;
	Ref<PackedScene> visual_scene;
	Dictionary clips;
	double visual_scale = 1.0;
	double visual_yaw_degrees = 180.0;
	double capsule_radius = 0.4;
	double capsule_height = 1.8;
	double max_health = 100.0;
	double armor = 0.0;
	Dictionary resistances;
	double head_multiplier = 2.0;
	double limb_multiplier = 0.75;
	double head_height = 1.5;
	double limb_height = 0.55;
	double walk_speed = 1.0;
	double run_speed = 2.6;
	double turn_speed = 5.0;
	double acceleration = 8.0;
	double wander_radius = 8.0;
	double step_height = 0.4;
	double walk_clip_speed = 0.0;
	double stalk_clip_speed = 0.0;
	double run_clip_speed = 0.0;
	double vision_range = 14.0;
	double vision_angle_deg = 110.0;
	double notice_time = 1.2;
	double hearing_scale = 1.0;
	double smell_range = 0.0;
	double lose_interest_time = 6.0;
	double search_time = 6.0;
	Array attacks; // Array[AttackDef]
	double flinch_time = 0.35;
	double flinch_damage = 20.0;
	double flee_health_fraction = 0.0;
	double territory_radius = 8.0;
	double alert_radius = 0.0;
	Dictionary sounds;
	double voice_pitch = 1.0;
	double voice_range = 45.0;
	double blood_amount = 1.0;
	Color blood_colour = Color(0.3f, 0.015f, 0.015f);
	bool show_health_bar = true;
	double health_bar_scale = 1.0;
	double corpse_seconds = 20.0;
	Array loot; // Array[Dictionary]

protected:
	static void _bind_methods();

public:
#define ED(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	ED(id, StringName)
	ED(display_name, String)
	ED(archetype, int)
	ED(temperament, int)
	ED(visual_scene, Ref<PackedScene>)
	ED(clips, Dictionary)
	ED(visual_scale, double)
	ED(visual_yaw_degrees, double)
	ED(capsule_radius, double)
	ED(capsule_height, double)
	ED(max_health, double)
	ED(armor, double)
	ED(resistances, Dictionary)
	ED(head_multiplier, double)
	ED(limb_multiplier, double)
	ED(head_height, double)
	ED(limb_height, double)
	ED(walk_speed, double)
	ED(run_speed, double)
	ED(turn_speed, double)
	ED(acceleration, double)
	ED(wander_radius, double)
	ED(step_height, double)
	ED(walk_clip_speed, double)
	ED(stalk_clip_speed, double)
	ED(run_clip_speed, double)
	ED(vision_range, double)
	ED(vision_angle_deg, double)
	ED(notice_time, double)
	ED(hearing_scale, double)
	ED(smell_range, double)
	ED(lose_interest_time, double)
	ED(search_time, double)
	ED(attacks, Array)
	ED(flinch_time, double)
	ED(flinch_damage, double)
	ED(flee_health_fraction, double)
	ED(territory_radius, double)
	ED(alert_radius, double)
	ED(sounds, Dictionary)
	ED(voice_pitch, double)
	ED(voice_range, double)
	ED(blood_amount, double)
	ED(blood_colour, Color)
	ED(show_health_bar, bool)
	ED(health_bar_scale, double)
	ED(corpse_seconds, double)
	ED(loot, Array)
#undef ED
	Ref<AttackDef> pick_attack(double p_distance, const Dictionary &p_cooldowns) const;
	double max_reach() const;
	double close_in_distance() const;
};

class EnemyNoise : public RefCounted {
	GDCLASS(EnemyNoise, RefCounted)

protected:
	static void _bind_methods();

public:
	static int emit(SceneTree *p_tree, const Vector3 &p_position, double p_radius, Object *p_source = nullptr);
};

class BloodDecal : public Decal {
	GDCLASS(BloodDecal, Decal)

	static Ref<Texture2D> _texture;
	static std::vector<uint64_t> _alive;

protected:
	static void _bind_methods();

public:
	static BloodDecal *spawn(Node *p_parent, const Vector3 &p_point, const Vector3 &p_up, double p_radius, const Color &p_colour = Color(0.3f, 0.015f, 0.015f), double p_grow = 0.6, double p_life = 90.0);
	static Ref<Texture2D> _blotch();
	void _on_exiting();
};

class EnemyProjectile : public Node3D {
	GDCLASS(EnemyProjectile, Node3D)

public:
	Vector3 velocity;
	double gravity = 12.0;
	Ref<DamageInfo> info;
	uint64_t shooter_id = 0;
	double lifetime = 6.0;
	Color splash_colour = Color(0.35f, 0.65f, 0.1f);

protected:
	static void _bind_methods();

public:
	Vector3 get_velocity() const { return velocity; }
	void set_velocity(const Vector3 &p_value) { velocity = p_value; }
	double get_gravity() const { return gravity; }
	void set_gravity(double p_value) { gravity = p_value; }
	Ref<DamageInfo> get_info() const { return info; }
	void set_info(const Ref<DamageInfo> &p_value) { info = p_value; }
	double get_lifetime() const { return lifetime; }
	void set_lifetime(double p_value) { lifetime = p_value; }
	Color get_splash_colour() const { return splash_colour; }
	void set_splash_colour(const Color &p_value) { splash_colour = p_value; }
	Object *get_shooter() const;
	void set_shooter(Object *p_value);

	static EnemyProjectile *launch(Node *p_parent, const Vector3 &p_from, const Vector3 &p_aim_at, double p_speed, const Ref<DamageInfo> &p_damage_info, Object *p_from_node, double p_arc_gravity = 12.0);
	static Vector3 aim_velocity(const Vector3 &p_from, const Vector3 &p_aim_at, double p_speed, double p_g);
	void _physics_process(double p_delta) override;
};

class EnemyVisual : public RefCounted {
	GDCLASS(EnemyVisual, RefCounted)

	uint64_t _root_id = 0;
	uint64_t _player_id = 0;

protected:
	static void _bind_methods();

public:
	Dictionary clips;
	StringName current;

	Node3D *get_root() const;
	AnimationPlayer *get_player() const;
	Dictionary get_clips() const { return clips; }
	void set_clips(const Dictionary &p_value) { clips = p_value; }
	StringName get_current() const { return current; }
	void set_current(const StringName &p_value) { current = p_value; }
	void set_root(Node3D *p_value) { _root_id = p_value != nullptr ? p_value->get_instance_id() : 0; }
	void set_player(AnimationPlayer *p_value) { _player_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

	void setup(Node3D *p_model, AnimationPlayer *p_anim_player, const Dictionary &p_clip_map);
	StringName resolve(const StringName &p_logical) const;
	bool has_clip(const StringName &p_logical) const;
	double length_of(const StringName &p_logical) const;
	double play(const StringName &p_logical, double p_speed = 1.0, double p_blend = 0.2);
	void stop();
};

} // namespace godot

VARIANT_ENUM_CAST(godot::AttackDef::Kind);
VARIANT_ENUM_CAST(godot::EnemyDef::Archetype);
VARIANT_ENUM_CAST(godot::EnemyDef::Temperament);

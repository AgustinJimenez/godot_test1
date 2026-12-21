#pragma once

// Native port of actors/npcs/humanoid_actor/humanoid_actor.gd: biped-specific execution for an NPCController (patrol, investigate, chase, attack with a clip-timed contact).

#include "npc_native.h"

#include <vector>

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/navigation_agent3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

class HumanoidActor : public CharacterBody3D {
	GDCLASS(HumanoidActor, CharacterBody3D)

public:
	Array patrol_points; // Array[NodePath]
	Ref<PackedScene> character_scene;
	String character_bone_prefix = "mixamorig_";
	double character_yaw_offset_deg = 180.0;
	double walk_speed = 1.1;
	double chase_speed = 2.4;
	double attack_range = 1.3;
	double attack_damage = 15.0;
	double attack_cooldown = 1.2;
	double attack_contact_ratio = 0.48;
	double attack_animation_speed = 1.0;
	double attack_facing_angle_deg = 12.0;
	double lose_sight_time = 4.0;
	double search_time = 3.0;
	double turn_speed = 6.0;
	bool show_facing_debug = false;

	NavigationAgent3D *nav_agent = nullptr;
	Health *health = nullptr;
	Perception *perception = nullptr;
	NPCController *npc_controller = nullptr;
	Node3D *character = nullptr;
	AnimationPlayer *boss_ap = nullptr;

	std::vector<Vector3> _patrol_positions;
	int _patrol_idx = 0;
	double _time_since_seen = 0.0;
	double _search_timer = 0.0;
	double _attack_cooldown_left = 0.0;
	double _attack_animation_left = 0.0;
	bool _attack_contact_emitted = false;
	bool _attack_turn_locked = false;
	StringName _current_anim;
	Vector3 _nav_target;

protected:
	static void _bind_methods();

public:
#define HA(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }
	HA(patrol_points, Array)
	HA(character_scene, Ref<PackedScene>)
	HA(character_bone_prefix, String)
	HA(character_yaw_offset_deg, double)
	HA(walk_speed, double)
	HA(chase_speed, double)
	HA(attack_range, double)
	HA(attack_damage, double)
	HA(attack_cooldown, double)
	HA(attack_contact_ratio, double)
	HA(attack_animation_speed, double)
	HA(attack_facing_angle_deg, double)
	HA(lose_sight_time, double)
	HA(search_time, double)
	HA(turn_speed, double)
	HA(show_facing_debug, bool)
#undef HA
	Node3D *get_character() const { return character; }
	AnimationPlayer *get_boss_ap() const { return boss_ap; }
	Health *get_health() const { return health; }
	NavigationAgent3D *get_nav_agent() const { return nav_agent; }

	void _ready() override;
	void _physics_process(double p_delta) override;
	void _setup_character();
	void _setup_facing_debug();
	void _setup_animations();
	static void build_clip_library(AnimationPlayer *p_anim_player, Skeleton3D *p_target_skeleton, const String &p_target_bone_prefix = "mixamorig_");
	static Ref<Animation> _retarget_action_clip(const String &p_clip_path, Skeleton3D *p_target_skeleton, const Dictionary &p_target_humanoid_map);
	void _process_non_hostile(Node3D *p_player, double p_delta);
	void _update_perception(Node3D *p_player, double p_delta);
	void _process_patrol(double p_delta);
	void _process_investigate(double p_delta);
	void _process_chase(Node3D *p_player, double p_delta);
	void _process_attack(Node3D *p_player, double p_delta);
	void _try_attack_contact(Node3D *p_player, double p_distance);
	void _deal_attack_damage(Node3D *p_player);
	bool _begin_attack_animation();
	void _finish_attack_animation();
	void _cancel_attack_animation();
	void _process_search(double p_delta);
	void _stop_body(double p_delta);
	void _go_to_patrol_point();
	void _move_toward_target(double p_speed, double p_delta, Node3D *p_look_target = nullptr);
	void _apply_gravity(double p_delta);
	void _face_direction(const Vector3 &p_dir, double p_delta);
	void _face_point(const Vector3 &p_point, double p_delta);
	bool _is_facing_point(const Vector3 &p_point, double p_tolerance_deg) const;
	void _play(const StringName &p_anim_name);
	void _on_died();
	void _on_damaged(double p_amount);
	void _on_disposition_changed(int p_previous, int p_current);
};

} // namespace godot

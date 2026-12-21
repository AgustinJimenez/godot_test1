#include "humanoid_actor_native.h"
#include "rig_map_native.h"

#include "humanoid_retargeter_native.h"
#include "unreal_mixamo_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const char *const CLIP_NAMES[3] = { "idle", "walking", "running" };
const char *const CLIP_PATHS[3] = {
	"res://assets/models/action_adventure_pack/idle.fbx",
	"res://assets/models/action_adventure_pack/walking.fbx",
	"res://assets/models/action_adventure_pack/running.fbx",
};
// No dedicated death clip in the pack; "hard landing" is the closest collapse-like motion and reuses the same borrow-a-clip trick.
const char *const DEATH_CLIP = "res://assets/models/action_adventure_pack/hard landing.fbx";
const char *const ATTACK_SOURCE = "res://assets/models/universal_animation_library_2/UAL2_Standard.glb";
const char *const ATTACK_SOURCE_CLIP = "Zombie_Scratch";
} // namespace

#define BIND_PROP(NAME, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &HumanoidActor::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &HumanoidActor::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);

void HumanoidActor::_bind_methods() {
	BIND_PROP(patrol_points, PropertyInfo(Variant::ARRAY, "patrol_points", PROPERTY_HINT_TYPE_STRING, "22:"))
	BIND_PROP(character_scene, PropertyInfo(Variant::OBJECT, "character_scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"))
	BIND_PROP(character_bone_prefix, PropertyInfo(Variant::STRING, "character_bone_prefix"))
	BIND_PROP(character_yaw_offset_deg, PropertyInfo(Variant::FLOAT, "character_yaw_offset_deg"))
	BIND_PROP(walk_speed, PropertyInfo(Variant::FLOAT, "walk_speed"))
	BIND_PROP(chase_speed, PropertyInfo(Variant::FLOAT, "chase_speed"))
	BIND_PROP(attack_range, PropertyInfo(Variant::FLOAT, "attack_range"))
	BIND_PROP(attack_damage, PropertyInfo(Variant::FLOAT, "attack_damage"))
	BIND_PROP(attack_cooldown, PropertyInfo(Variant::FLOAT, "attack_cooldown"))
	BIND_PROP(attack_contact_ratio, PropertyInfo(Variant::FLOAT, "attack_contact_ratio", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"))
	BIND_PROP(attack_animation_speed, PropertyInfo(Variant::FLOAT, "attack_animation_speed", PROPERTY_HINT_RANGE, "0.1,3.0,0.05"))
	BIND_PROP(attack_facing_angle_deg, PropertyInfo(Variant::FLOAT, "attack_facing_angle_deg", PROPERTY_HINT_RANGE, "1.0,90.0,1.0"))
	BIND_PROP(lose_sight_time, PropertyInfo(Variant::FLOAT, "lose_sight_time"))
	BIND_PROP(search_time, PropertyInfo(Variant::FLOAT, "search_time"))
	BIND_PROP(turn_speed, PropertyInfo(Variant::FLOAT, "turn_speed"))
	BIND_PROP(show_facing_debug, PropertyInfo(Variant::BOOL, "show_facing_debug"))
	ClassDB::bind_method(D_METHOD("get_character"), &HumanoidActor::get_character);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "character", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "", "get_character");
	ClassDB::bind_method(D_METHOD("get_boss_ap"), &HumanoidActor::get_boss_ap);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "boss_ap", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "AnimationPlayer"), "", "get_boss_ap");
	ClassDB::bind_method(D_METHOD("get_health"), &HumanoidActor::get_health);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "health", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Health"), "", "get_health");
	ClassDB::bind_method(D_METHOD("get_nav_agent"), &HumanoidActor::get_nav_agent);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "nav_agent", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "NavigationAgent3D"), "", "get_nav_agent");
	ClassDB::bind_static_method("HumanoidActor", D_METHOD("build_clip_library", "anim_player", "target_skeleton", "target_bone_prefix"), &HumanoidActor::build_clip_library, DEFVAL("mixamorig_"));
	ClassDB::bind_method(D_METHOD("_on_died"), &HumanoidActor::_on_died);
	ClassDB::bind_method(D_METHOD("_on_damaged", "amount"), &HumanoidActor::_on_damaged);
	ClassDB::bind_method(D_METHOD("_on_disposition_changed", "previous", "current"), &HumanoidActor::_on_disposition_changed);
}

void HumanoidActor::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	nav_agent = Object::cast_to<NavigationAgent3D>(get_node_or_null("NavigationAgent3D"));
	health = Object::cast_to<Health>(get_node_or_null("Health"));
	perception = Object::cast_to<Perception>(get_node_or_null("Perception"));
	npc_controller = Object::cast_to<NPCController>(get_node_or_null("NPCController"));
	_setup_character();
	_setup_facing_debug();
	if (boss_ap == nullptr) {
		UtilityFunctions::push_error("HumanoidActor character scene needs an AnimationPlayer");
		set_physics_process(false);
		return;
	}
	_setup_animations();
	health->connect("died", Callable(this, "_on_died"));
	health->connect("damaged", Callable(this, "_on_damaged"));
	npc_controller->connect("disposition_changed", Callable(this, "_on_disposition_changed"));
	for (int i = 0; i < patrol_points.size(); i++) {
		Node3D *point = Object::cast_to<Node3D>(get_node_or_null((NodePath)patrol_points[i]));
		if (point != nullptr) {
			_patrol_positions.push_back(point->get_global_position());
		}
	}
	_go_to_patrol_point();
}

void HumanoidActor::_setup_character() {
	if (character_scene.is_null()) {
		return;
	}
	character = Object::cast_to<Node3D>(character_scene->instantiate());
	if (character == nullptr) {
		return;
	}
	character->set_name("Character");
	add_child(character);
	// These Mixamo FBXs are authored facing +Z, opposite Godot's -Z actor forward. Keep the correction on the visual child so AI/navigation retain the engine convention.
	character->rotate_y((real_t)Math::deg_to_rad(character_yaw_offset_deg));
	boss_ap = Object::cast_to<AnimationPlayer>(character->find_child("AnimationPlayer", true, false));
}

// Bright body-forward arrow used to distinguish AI yaw from an imported character visual whose authored forward axis may not match the actor.
void HumanoidActor::_setup_facing_debug() {
	if (!show_facing_debug) {
		return;
	}
	Node3D *arrow = memnew(Node3D);
	arrow->set_name("FacingDebugArrow");
	arrow->set_position(Vector3(0.0f, 2.25f, 0.0f));
	add_child(arrow);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(1.0f, 0.08f, 0.04f));
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(Color(1.0f, 0.08f, 0.04f));
	material->set_emission_energy_multiplier(2.5f);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	Ref<CylinderMesh> shaft_mesh;
	shaft_mesh.instantiate();
	shaft_mesh->set_top_radius(0.025f);
	shaft_mesh->set_bottom_radius(0.025f);
	shaft_mesh->set_height(0.8f);
	shaft_mesh->set_material(material);
	MeshInstance3D *shaft = memnew(MeshInstance3D);
	shaft->set_mesh(shaft_mesh);
	shaft->set_position(Vector3(0, 0, -0.4f));
	shaft->set_rotation_degrees(Vector3(-90.0f, 0, 0));
	arrow->add_child(shaft);
	Ref<CylinderMesh> head_mesh;
	head_mesh.instantiate();
	head_mesh->set_top_radius(0.0f);
	head_mesh->set_bottom_radius(0.12f);
	head_mesh->set_height(0.3f);
	head_mesh->set_material(material);
	MeshInstance3D *head = memnew(MeshInstance3D);
	head->set_mesh(head_mesh);
	head->set_position(Vector3(0, 0, -0.92f));
	head->set_rotation_degrees(Vector3(-90.0f, 0, 0));
	arrow->add_child(head);
}

void HumanoidActor::_setup_animations() {
	Skeleton3D *target_skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	if (target_skeleton == nullptr) {
		UtilityFunctions::push_error("HumanoidActor character scene needs a Skeleton3D");
		return;
	}
	build_clip_library(boss_ap, target_skeleton, character_bone_prefix);
	_play("idle");
}

// Borrows the clips and the death clip's standalone animations into anim_player's own "pack" library, retargeting each for real via HumanoidRetargeter.
void HumanoidActor::build_clip_library(AnimationPlayer *p_anim_player, Skeleton3D *p_target_skeleton, const String &p_target_bone_prefix) {
	const Dictionary target_humanoid_map = HumanoidRigMap::full_map_from_prefix(p_target_skeleton, p_target_bone_prefix);
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	for (int i = 0; i < 3; i++) {
		Ref<Animation> anim = _retarget_action_clip(CLIP_PATHS[i], p_target_skeleton, target_humanoid_map);
		if (anim.is_null()) {
			continue;
		}
		if (i == 1 || i == 2) { // walking, running
			HumanoidRetargeter::make_clip_in_place(anim);
		}
		anim->set_loop_mode(Animation::LOOP_LINEAR);
		lib->add_animation(CLIP_NAMES[i], anim);
	}
	Ref<Animation> death_anim = _retarget_action_clip(DEATH_CLIP, p_target_skeleton, target_humanoid_map);
	if (death_anim.is_valid()) {
		death_anim->set_loop_mode(Animation::LOOP_NONE);
		lib->add_animation("death", death_anim);
	}
	Ref<Animation> attack_anim = UnrealMixamoAnimation::retarget_clip(ATTACK_SOURCE, StringName(ATTACK_SOURCE_CLIP), p_target_skeleton, p_target_bone_prefix);
	if (attack_anim.is_valid()) {
		attack_anim->set_loop_mode(Animation::LOOP_NONE);
		lib->add_animation("attack", attack_anim);
	}
	p_anim_player->add_animation_library("pack", lib);
}

// clip_path's own FBX ships one clip on one Skeleton3D+AnimationPlayer: describes that skeleton via prefix_role_map() and retargets its "mixamo_com" animation onto target_skeleton.
Ref<Animation> HumanoidActor::_retarget_action_clip(const String &p_clip_path, Skeleton3D *p_target_skeleton, const Dictionary &p_target_humanoid_map) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_clip_path);
	if (scene.is_null()) {
		return Ref<Animation>();
	}
	Node *inst = scene->instantiate();
	Skeleton3D *src_skeleton = Object::cast_to<Skeleton3D>(inst->find_child("Skeleton3D", true, false));
	AnimationPlayer *src_ap = Object::cast_to<AnimationPlayer>(inst->get_node_or_null("AnimationPlayer"));
	Ref<Animation> anim;
	if (src_skeleton != nullptr && src_ap != nullptr) {
		const Ref<Animation> src_animation = src_ap->get_animation("mixamo_com");
		Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(HumanoidRetargeter::prefix_role_map(src_skeleton, "mixamorig_"), p_target_humanoid_map);
		anim = HumanoidRetargeter::retarget_clip(src_skeleton, src_animation, p_target_skeleton, config, false);
	}
	inst->queue_free();
	return anim;
}

void HumanoidActor::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint() || health == nullptr || npc_controller == nullptr) {
		return;
	}
	if (health->is_dead()) {
		return;
	}
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	if (!npc_controller->is_hostile()) {
		_process_non_hostile(player, p_delta);
		return;
	}
	if (player == nullptr) {
		_process_patrol(p_delta);
		return;
	}
	_update_perception(player, p_delta);
	switch (npc_controller->behavior) {
		case NPCController::IDLE:
			_stop_body(p_delta);
			_play("idle");
			break;
		case NPCController::PATROL:
			_process_patrol(p_delta);
			break;
		case NPCController::INVESTIGATE:
			_process_investigate(p_delta);
			break;
		case NPCController::CHASE:
			_process_chase(player, p_delta);
			break;
		case NPCController::ATTACK:
			_process_attack(player, p_delta);
			break;
		case NPCController::SEARCH:
			_process_search(p_delta);
			break;
		case NPCController::FLEE:
			_stop_body(p_delta);
			_play("idle");
			break;
	}
}

void HumanoidActor::_process_non_hostile(Node3D *p_player, double p_delta) {
	if (npc_controller->disposition == NPCController::SUSPICIOUS && p_player != nullptr && (perception->can_see(p_player) || perception->can_hear(p_player))) {
		_nav_target = p_player->get_global_position();
		npc_controller->set_behavior(NPCController::INVESTIGATE);
	}
	if (npc_controller->behavior == NPCController::INVESTIGATE) {
		_process_investigate(p_delta);
	} else if (npc_controller->behavior == NPCController::IDLE) {
		_stop_body(p_delta);
		_play("idle");
	} else {
		if (npc_controller->behavior != NPCController::PATROL) {
			npc_controller->set_behavior(NPCController::PATROL);
		}
		_process_patrol(p_delta);
	}
}

void HumanoidActor::_update_perception(Node3D *p_player, double p_delta) {
	if (perception->can_see(p_player)) {
		_time_since_seen = 0.0;
		const int behavior = npc_controller->behavior;
		if (behavior == NPCController::PATROL || behavior == NPCController::INVESTIGATE || behavior == NPCController::SEARCH) {
			npc_controller->set_behavior(NPCController::CHASE);
			return;
		}
	}
	_time_since_seen += p_delta;
	if (npc_controller->behavior == NPCController::CHASE && _time_since_seen > lose_sight_time) {
		npc_controller->set_behavior(NPCController::SEARCH);
		_search_timer = 0.0;
		_nav_target = p_player->get_global_position();
	} else if (npc_controller->behavior == NPCController::PATROL && perception->can_hear(p_player)) {
		npc_controller->set_behavior(NPCController::INVESTIGATE);
		_nav_target = p_player->get_global_position();
	}
}

void HumanoidActor::_process_patrol(double p_delta) {
	if (_patrol_positions.empty()) {
		_play("idle");
		return;
	}
	_play("walking");
	_move_toward_target(walk_speed, p_delta);
	if (nav_agent->is_navigation_finished()) {
		_patrol_idx = (_patrol_idx + 1) % (int)_patrol_positions.size();
		_go_to_patrol_point();
	}
}

void HumanoidActor::_process_investigate(double p_delta) {
	_play("walking");
	_move_toward_target(walk_speed, p_delta);
	if (nav_agent->is_navigation_finished()) {
		npc_controller->set_behavior(NPCController::PATROL);
		_go_to_patrol_point();
	}
}

void HumanoidActor::_process_chase(Node3D *p_player, double p_delta) {
	_play("running");
	_nav_target = p_player->get_global_position();
	_move_toward_target(chase_speed, p_delta, p_player);
	if ((double)get_global_position().distance_to(p_player->get_global_position()) <= attack_range) {
		npc_controller->set_behavior(NPCController::ATTACK);
		_attack_cooldown_left = 0.0;
	}
}

void HumanoidActor::_process_attack(Node3D *p_player, double p_delta) {
	Vector3 velocity = get_velocity();
	velocity.x = 0.0f;
	velocity.z = 0.0f;
	set_velocity(velocity);
	_apply_gravity(p_delta);
	move_and_slide();
	if (_attack_animation_left > 0.0) {
		_attack_animation_left = std::fmax(_attack_animation_left - p_delta, 0.0);
		if (_attack_animation_left == 0.0) {
			_finish_attack_animation();
		}
	}
	if (!_attack_turn_locked) {
		_face_point(p_player->get_global_position(), p_delta);
		_play("idle");
	}
	const double distance = (double)get_global_position().distance_to(p_player->get_global_position());
	if (distance > attack_range * 1.5 && !_attack_turn_locked) {
		npc_controller->set_behavior(NPCController::CHASE);
		return;
	}
	_attack_cooldown_left -= p_delta;
	if (_attack_turn_locked) {
		_try_attack_contact(p_player, distance);
		return;
	}
	if (_attack_cooldown_left <= 0.0 && _is_facing_point(p_player->get_global_position(), attack_facing_angle_deg)) {
		if (_begin_attack_animation()) {
			_attack_cooldown_left = attack_cooldown;
		}
	}
}

void HumanoidActor::_try_attack_contact(Node3D *p_player, double p_distance) {
	if (_attack_contact_emitted || boss_ap->get_current_animation() != String("pack/attack")) {
		return;
	}
	const Ref<Animation> attack_animation = boss_ap->get_animation("pack/attack");
	const double contact_time = (double)attack_animation->get_length() * attack_contact_ratio;
	if (boss_ap->get_current_animation_position() < contact_time) {
		return;
	}
	_attack_contact_emitted = true;
	if (p_distance <= attack_range * 1.3) {
		_deal_attack_damage(p_player);
	}
}

void HumanoidActor::_deal_attack_damage(Node3D *p_player) {
	Health *target_health = Object::cast_to<Health>(p_player->get_node_or_null("Health"));
	if (target_health != nullptr) {
		target_health->apply_damage(attack_damage);
	}
}

bool HumanoidActor::_begin_attack_animation() {
	if (!boss_ap->has_animation("pack/attack")) {
		return false;
	}
	_attack_turn_locked = true;
	_attack_contact_emitted = false;
	_current_anim = "attack";
	boss_ap->play("pack/attack", 0.1, (float)attack_animation_speed);
	const Ref<Animation> attack_animation = boss_ap->get_animation("pack/attack");
	_attack_animation_left = (double)attack_animation->get_length() / attack_animation_speed;
	return true;
}

void HumanoidActor::_finish_attack_animation() {
	_attack_turn_locked = false;
	_current_anim = StringName();
}

void HumanoidActor::_cancel_attack_animation() {
	_attack_animation_left = 0.0;
	_attack_contact_emitted = true;
	_attack_turn_locked = false;
	_current_anim = StringName();
}

void HumanoidActor::_process_search(double p_delta) {
	_play("walking");
	_move_toward_target(walk_speed, p_delta);
	if (nav_agent->is_navigation_finished()) {
		_search_timer += p_delta;
		if (_search_timer > search_time) {
			npc_controller->set_behavior(NPCController::PATROL);
			_go_to_patrol_point();
		}
	}
}

void HumanoidActor::_stop_body(double p_delta) {
	Vector3 velocity = get_velocity();
	velocity.x = 0.0f;
	velocity.z = 0.0f;
	set_velocity(velocity);
	_apply_gravity(p_delta);
	move_and_slide();
}

void HumanoidActor::_go_to_patrol_point() {
	if (_patrol_positions.empty()) {
		return;
	}
	_nav_target = _patrol_positions[_patrol_idx];
}

void HumanoidActor::_move_toward_target(double p_speed, double p_delta, Node3D *p_look_target) {
	// Reapplied every frame, not just on state entry: if this lands before the room's navmesh finishes its runtime bake, the agent finds no path and nothing else would prompt it to retry once the navmesh becomes ready.
	nav_agent->set_target_position(_nav_target);
	Vector3 dir;
	if (!nav_agent->is_navigation_finished()) {
		dir = nav_agent->get_next_path_position() - get_global_position();
		dir.y = 0.0f;
		if (dir.length() > 0.01f) {
			dir = dir.normalized();
			if (p_look_target != nullptr) {
				_face_point(p_look_target->get_global_position(), p_delta);
			} else {
				_face_direction(dir, p_delta);
			}
		}
	}
	Vector3 velocity = get_velocity();
	velocity.x = dir.x * (real_t)p_speed;
	velocity.z = dir.z * (real_t)p_speed;
	set_velocity(velocity);
	_apply_gravity(p_delta);
	move_and_slide();
}

void HumanoidActor::_apply_gravity(double p_delta) {
	Vector3 velocity = get_velocity();
	if (is_on_floor()) {
		velocity.y = 0.0f;
	} else {
		velocity += get_gravity() * (real_t)p_delta;
	}
	set_velocity(velocity);
}

void HumanoidActor::_face_direction(const Vector3 &p_dir, double p_delta) {
	if (_attack_turn_locked) {
		return;
	}
	// Godot's forward axis is -Z; positive Y rotation turns it toward -X. Negating X therefore maps a world-space direction to the matching yaw.
	const double target_yaw = std::atan2((double)-p_dir.x, (double)-p_dir.z);
	Vector3 rotation = get_rotation();
	rotation.y = (real_t)Math::lerp_angle((double)rotation.y, target_yaw, turn_speed * p_delta);
	set_rotation(rotation);
}

void HumanoidActor::_face_point(const Vector3 &p_point, double p_delta) {
	Vector3 dir = p_point - get_global_position();
	dir.y = 0.0f;
	if (dir.length() > 0.01f) {
		_face_direction(dir.normalized(), p_delta);
	}
}

bool HumanoidActor::_is_facing_point(const Vector3 &p_point, double p_tolerance_deg) const {
	Vector3 dir = p_point - get_global_position();
	dir.y = 0.0f;
	if (dir.length_squared() <= 0.0001f) {
		return true;
	}
	return (double)(-get_global_basis().get_column(2)).dot(dir.normalized()) >= std::cos(Math::deg_to_rad(p_tolerance_deg));
}

void HumanoidActor::_play(const StringName &p_anim_name) {
	if (_current_anim == p_anim_name) {
		return;
	}
	_current_anim = p_anim_name;
	boss_ap->play(String("pack/") + String(p_anim_name), 0.2);
}

void HumanoidActor::_on_died() {
	set_physics_process(false);
	set_collision_layer(0);
	_cancel_attack_animation();
	_current_anim = "death";
	boss_ap->play("pack/death", 0.15);
}

void HumanoidActor::_on_damaged(double) {
	if (health->is_dead()) {
		return;
	}
	npc_controller->become_hostile();
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	if (player != nullptr) {
		npc_controller->set_behavior(NPCController::CHASE);
		_time_since_seen = 0.0;
		_nav_target = player->get_global_position();
	}
}

void HumanoidActor::_on_disposition_changed(int, int p_current) {
	if (p_current == NPCController::HOSTILE) {
		return;
	}
	_cancel_attack_animation();
	_attack_cooldown_left = 0.0;
	const int behavior = npc_controller->behavior;
	if (behavior == NPCController::CHASE || behavior == NPCController::ATTACK || behavior == NPCController::SEARCH) {
		npc_controller->set_behavior(NPCController::PATROL);
		_go_to_patrol_point();
	}
}

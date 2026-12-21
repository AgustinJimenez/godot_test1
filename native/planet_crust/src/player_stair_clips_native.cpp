#include "player_stair_clips_native.h"
#include "player_pose_native.h"
#include "humanoid_retargeter_native.h"
#include "player_temp_walk_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

using namespace godot;

namespace {
// Ground distance the authored clip itself covers per second at 1x playback (0.467 m per 1.183 s cycle: 2 steps of ~0.23 m).
const double REF_SPEED = 0.395;
std::map<std::string, double> &speeds() {
	static std::map<std::string, double> s; // (plain C++ data: no Godot object lives in a static)
	return s;
}
Variant script_static(const char *p_path, const StringName &p_method, const Variant &p_a, const Variant &p_b) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	return script.is_valid() ? script->call(p_method, p_a, p_b) : Variant();
}
} // namespace

void PlayerStairClips::_bind_methods() {
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("on_staircase", "body"), &PlayerStairClips::on_staircase);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("select_walk", "body", "base", "descending"), &PlayerStairClips::select_walk);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("is_stair_target", "target"), &PlayerStairClips::is_stair_target);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("walk_rate", "target", "ground_speed", "fallback"), &PlayerStairClips::walk_rate);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("add_to", "library", "body"), &PlayerStairClips::add_to, DEFVAL(Variant()));
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("ref_speed", "target"), &PlayerStairClips::ref_speed);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("stair_contact_layer"), &PlayerStairClips::stair_contact_layer);
	ClassDB::bind_static_method("PlayerStairClips", D_METHOD("clamp_rate", "body", "target", "rate"), &PlayerStairClips::clamp_rate);
}

bool PlayerStairClips::on_staircase(Node3D *p_body) {
	if (p_body == nullptr || !p_body->is_inside_tree()) {
		return false;
	}
	Ref<World3D> world = p_body->get_world_3d();
	PhysicsDirectSpaceState3D *space = world.is_valid() ? world->get_direct_space_state() : nullptr;
	if (space == nullptr) {
		return false;
	}
	const Vector3 at = p_body->get_global_position();
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(at + Vector3(0, 1, 0) * (real_t)0.3, at - Vector3(0, 1, 0) * (real_t)1.2);
	query->set_collision_mask(STAIR_CONTACT_LAYER);
	CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(p_body);
	if (collider != nullptr) {
		TypedArray<RID> exclude;
		exclude.push_back(collider->get_rid());
		query->set_exclude(exclude);
	}
	return !space->intersect_ray(query).is_empty();
}

StringName PlayerStairClips::select_walk(Node3D *p_body, const StringName &p_base, bool p_descending) {
	if (p_base != StringName("unarmed_walk") || !on_staircase(p_body)) {
		return p_base;
	}
	return p_descending ? StringName("unarmed_stair_down") : StringName("unarmed_stair_up");
}

bool PlayerStairClips::is_stair_target(const StringName &p_target) {
	return p_target == StringName("unarmed_stair_up") || p_target == StringName("unarmed_stair_down");
}

double PlayerStairClips::walk_rate(const StringName &p_target, double p_ground_speed, double p_fallback) {
	return is_stair_target(p_target) ? p_ground_speed / REF_SPEED : p_fallback;
}

double PlayerStairClips::clamp_rate(Object *p_body, const StringName &p_target, double p_rate) {
	if (p_body == nullptr) {
		return p_rate;
	}
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>((Object *)p_body->get("anim_player"));
	const double scale = (double)p_body->get("locomotion_playback_scale");
	double factor = 1.0;
	const bool walk_clip = p_target == StringName("unarmed_walk") || p_target == StringName("unarmed_walk_left") || p_target == StringName("unarmed_walk_right");
	if (!Math::is_equal_approx(scale, 1.0) && walk_clip && player != nullptr) {
		const StringName clip = StringName(String("moves/") + String(p_target));
		const StringName forward = StringName("moves/unarmed_walk");
		if (player->has_animation(clip) && player->has_animation(forward)) {
			factor = (double)player->get_animation(clip)->get_length() / (double)player->get_animation(forward)->get_length();
			const double match = (double)p_body->get("stair_cadence_match");
			factor = 1.0 + (factor - 1.0) * match;
		}
	}
	const double low = 0.8 * scale * factor;
	const double high = 2.2 * scale * factor;
	const double sign = p_rate > 0.0 ? 1.0 : (p_rate < 0.0 ? -1.0 : 0.0);
	return sign * std::clamp(std::abs(p_rate), low, high);
}

double PlayerStairClips::ref_speed(const StringName &p_target) {
	auto it = speeds().find(String(p_target).utf8().get_data());
	return Math::max(it == speeds().end() ? REF_SPEED : it->second, 0.1);
}

// The stair FBX retargeted onto this character the way the temp Mixamo walk is (in place along the ground, the climb kept).
Ref<Animation> PlayerStairClips::retargeted(const Ref<AnimationLibrary> &p_library, Object *p_body, const StringName &p_name) {
	const bool up = p_name == StringName("unarmed_stair_up");
	const String path = String("res://assets/models/stair_clips/") + String(up ? "Walking Up The Stairs.fbx" : "Descending Stairs.fbx");
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)p_body->get("skeleton"));
	if (skeleton == nullptr || skeleton->find_bone("Hips") >= 0 || !p_library->has_animation("unarmed_walk")) {
		return Ref<Animation>(); // a Mixamo-named character plays the .res as it is
	}
	const Variant map = p_body->get("_target_humanoid_map");
	const Dictionary map_dict = map;
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config("mixamorig_", map_dict);
	PlayerDirectionalLocomotionLibrary::_retarget_action_clip(p_library, StringName("temp_stair_clip"), path, skeleton, skeleton, config,
			p_library->get_animation("unarmed_walk"), false, map_dict, true);
	if (!p_library->has_animation("temp_stair_clip")) {
		return Ref<Animation>();
	}
	Ref<Animation> clip = p_library->get_animation("temp_stair_clip");
	p_library->remove_animation("temp_stair_clip");
	speeds()[String(p_name).utf8().get_data()] = PlayerTempWalkNative::in_place(clip, skeleton);
	return clip;
}

void PlayerStairClips::add_to(const Ref<AnimationLibrary> &p_library, Object *p_body) {
	if (p_body != nullptr) {
		PlayerTempWalk::apply(p_library, p_body); // the Mixamo walk
	}
	const char *names[2] = { "unarmed_stair_up", "unarmed_stair_down" };
	const char *files[2] = { "stair_walk_up", "stair_walk_down" };
	for (int i = 0; i < 2; i++) {
		Ref<Animation> clip;
		if (p_body != nullptr) {
			clip = retargeted(p_library, p_body, names[i]);
		}
		if (clip.is_null()) { // the .res clips are named for a Mixamo-named skeleton and animate nothing on any other (the UAL one)
			clip = ResourceLoader::get_singleton()->load(String("res://assets/models/stair_clips/") + String(files[i]) + String(".res"));
		}
		if (clip.is_valid()) {
			p_library->add_animation(names[i], clip);
		}
	}
}

#include "player_pose_native.h"

#include "humanoid_retargeter_native.h"
#include "player_body_native.h"
#include "player_temp_walk_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double dmin(double a, double b) { return a < b ? a : b; }

double smoothstep01(double p_x) {
	const double t = dclamp(p_x, 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

const char *const TORSO_ROLES[3] = { "Spine", "Spine1", "Spine2" };
const double TORSO_BEND[3] = { 0.04, 0.05, 0.06 };
const double TORSO_YAW[3] = { 0.08, 0.10, 0.12 };
const double TORSO_LOCOMOTION_YAW[3] = { 0.60, 0.80, 1.00 };
const char *const HEAD_ROLES[2] = { "Neck", "Head" };
const double HEAD_BEND[2] = { 0.35, 0.65 };
const char *const CACHED_BONES[14] = {
	"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head",
	"LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
	"RightShoulder", "RightArm", "RightForeArm", "RightHand"
};

} // namespace

// ---------------------------------------------------------------------------------------------------------
// PlayerLookPoseModifier
// Temporary post-animation look pose. SkeletonModifier3D restores the animation pose after each skeleton update, so these rotations cannot feed back into the next frame and
// accumulate indefinitely.

void PlayerLookPoseModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_player_body", "body"), &PlayerLookPoseModifier::set_player_body);
	ClassDB::bind_method(D_METHOD("get_player_body"), &PlayerLookPoseModifier::get_player_body);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player_body", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_player_body", "get_player_body");
	ClassDB::bind_method(D_METHOD("get_adjusted_global_poses"), &PlayerLookPoseModifier::get_adjusted_global_poses);
	ClassDB::bind_method(D_METHOD("set_adjusted_global_poses", "value"), &PlayerLookPoseModifier::set_adjusted_global_poses);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "adjusted_global_poses", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_adjusted_global_poses", "get_adjusted_global_poses");
	ClassDB::bind_method(D_METHOD("get_adjusted_global_pose", "bone_idx"), &PlayerLookPoseModifier::get_adjusted_global_pose);
	ClassDB::bind_static_method("PlayerLookPoseModifier", D_METHOD("applied_look", "body"), &PlayerLookPoseModifier::applied_look);
}

PlayerBody *PlayerLookPoseModifier::_body() const {
	return _body_id == 0 ? nullptr : Object::cast_to<PlayerBody>(ObjectDB::get_instance(_body_id));
}

void PlayerLookPoseModifier::set_player_body(Object *p_body) {
	_body_id = p_body != nullptr ? p_body->get_instance_id() : 0;
}

Object *PlayerLookPoseModifier::get_player_body() const {
	return _body();
}

Vector2 PlayerLookPoseModifier::applied_look(PlayerBody *p_body) {
	const double pitch = p_body->clamp_head_pitch(p_body->head_pitch);
	double yaw = p_body->head_yaw;
	const Vector2 combined((real_t)yaw, (real_t)pitch);
	const double max_combined = Math::deg_to_rad(PlayerBody::max_bend_up_deg());
	if (combined.length() > max_combined) {
		yaw = (double)(combined.normalized() * (real_t)max_combined).x;
	}
	return Vector2((real_t)pitch, (real_t)yaw);
}

void PlayerLookPoseModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skel = get_skeleton();
	PlayerBody *body = _body();
	if (skel == nullptr || body == nullptr) {
		return;
	}
	const Vector2 applied = applied_look(body);
	const double pitch = applied.x;
	const double yaw = applied.y;
	const double loco_yaw = body->locomotion_torso_yaw;
	const auto zero = [](double v) { return std::abs(v) < 1e-5; };
	if (pitch < 0.0 || !zero(yaw) || !zero(loco_yaw)) {
		_bend_torso(skel, pitch, yaw, loco_yaw);
	}
	if (!zero(pitch) || !zero(yaw)) {
		_bend_head(skel, pitch, yaw);
	}
	_apply_stair_balance(skel);
	_cache_adjusted_poses(skel);
}

void PlayerLookPoseModifier::_apply_stair_balance(Skeleton3D *p_skeleton) {
	PlayerBody *body = _body();
	if (std::abs(body->stair_balance_offset) < 1e-5) {
		return;
	}
	const int spine_idx = p_skeleton->find_bone(String(body->resolve_bone_name("Spine")));
	if (spine_idx < 0) {
		return;
	}
	Transform3D pose = p_skeleton->get_bone_global_pose(spine_idx);
	pose.origin.y += (real_t)body->stair_balance_offset;
	p_skeleton->set_bone_global_pose(spine_idx, pose);
}

void PlayerLookPoseModifier::_bend_torso(Skeleton3D *p_skeleton, double p_pitch, double p_yaw, double p_loco_yaw) {
	PlayerBody *body = _body();
	// All weights are absolute offsets from the same animation pose. Taking this snapshot first prevents a child from adding its correction on top of an already-corrected parent pose.
	Transform3D animation_poses[3];
	int indices[3];
	for (int i = 0; i < 3; i++) {
		indices[i] = p_skeleton->find_bone(String(body->resolve_bone_name(TORSO_ROLES[i])));
		if (indices[i] >= 0) {
			animation_poses[i] = p_skeleton->get_bone_global_pose(indices[i]);
		}
	}
	for (int i = 0; i < 3; i++) {
		if (indices[i] < 0) {
			continue;
		}
		Transform3D pose = animation_poses[i];
		const double pitch_factor = p_pitch < 0.0 ? TORSO_BEND[i] : 0.0;
		const double total_yaw = p_yaw * TORSO_YAW[i] + p_loco_yaw * TORSO_LOCOMOTION_YAW[i];
		if (std::abs(total_yaw) < 1e-5 && std::abs(p_pitch * pitch_factor) < 1e-5) {
			continue;
		}
		const Basis bend_basis = Basis(Vector3(0, 1, 0), (real_t)total_yaw) * Basis(Vector3(1, 0, 0), (real_t)(-p_pitch * pitch_factor));
		pose.basis = bend_basis * pose.basis;
		p_skeleton->set_bone_global_pose(indices[i], pose);
	}
}

void PlayerLookPoseModifier::_bend_head(Skeleton3D *p_skeleton, double p_pitch, double p_yaw) {
	PlayerBody *body = _body();
	for (int i = 0; i < 2; i++) {
		const int idx = p_skeleton->find_bone(String(body->resolve_bone_name(HEAD_ROLES[i])));
		if (idx < 0) {
			continue;
		}
		const double portion = HEAD_BEND[i];
		if (std::abs(p_pitch * portion) < 1e-5 && std::abs(p_yaw * portion) < 1e-5) {
			continue;
		}
		Transform3D pose = p_skeleton->get_bone_global_pose(idx);
		const Basis bend_basis = Basis(Vector3(0, 1, 0), (real_t)(p_yaw * portion)) * Basis(Vector3(1, 0, 0), (real_t)(-p_pitch * portion));
		pose.basis = bend_basis * pose.basis;
		p_skeleton->set_bone_global_pose(idx, pose);
	}
}

void PlayerLookPoseModifier::_cache_adjusted_poses(Skeleton3D *p_skeleton) {
	PlayerBody *body = _body();
	adjusted_global_poses.clear();
	for (const char *role : CACHED_BONES) {
		const int idx = p_skeleton->find_bone(String(body->resolve_bone_name(role)));
		if (idx >= 0) {
			adjusted_global_poses[idx] = p_skeleton->get_bone_global_pose(idx);
		}
	}
}

Transform3D PlayerLookPoseModifier::get_adjusted_global_pose(int p_bone_idx) const {
	if (adjusted_global_poses.has(p_bone_idx)) {
		return adjusted_global_poses[p_bone_idx];
	}
	Skeleton3D *skel = get_skeleton();
	return skel != nullptr ? skel->get_bone_global_pose(p_bone_idx) : Transform3D();
}

// ---------------------------------------------------------------------------------------------------------
// PlayerGetUpModifier
// The get-up after a stun. With a get-up clip (`begin(locals, clip)`: the ALS GetUp_Back / GetUp_Front retargeted onto the body) the pose the ragdoll lay in blends into the clip's
// first frame (LEAD_IN), the clip plays (the body pushes itself up onto its knees), and the clip's last frame blends into the animation (LEAD_OUT). Without a clip: the pose goes
// through a crouch (the first frame of the crouch idle, `set_waypoint`) and then into the animation, bone by bone. Added last on the skeleton, after the foot IK; inactive until
// `begin` is called.

void PlayerGetUpModifier::_bind_methods() {
	ADD_SIGNAL(MethodInfo("finished")); // the body is standing again (the get-up is over)
	ClassDB::bind_method(D_METHOD("set_waypoint", "skeleton", "animation"), &PlayerGetUpModifier::set_waypoint);
	ClassDB::bind_method(D_METHOD("begin", "locals", "clip"), &PlayerGetUpModifier::begin, DEFVAL(Ref<Animation>()));
	ClassDB::bind_method(D_METHOD("cancel"), &PlayerGetUpModifier::cancel);
	ClassDB::bind_method(D_METHOD("restore"), &PlayerGetUpModifier::restore);
}

void PlayerGetUpModifier::set_waypoint(Skeleton3D *p_skeleton, const Ref<Animation> &p_animation) {
	_crouch.clear();
	if (p_animation.is_null() || p_skeleton == nullptr) {
		return;
	}
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) != Animation::TYPE_ROTATION_3D) {
			continue;
		}
		const int bone = p_skeleton->find_bone(String(p_animation->track_get_path(track).get_subname(0)));
		if (bone >= 0) {
			_crouch[bone] = p_animation->rotation_track_interpolate(track, 0.0);
		}
	}
}

void PlayerGetUpModifier::begin(const Dictionary &p_locals, const Ref<Animation> &p_clip) {
	_locals = p_locals;
	_shown.clear();
	_time = 0.0;
	_elapsed = 0.0;
	_clip = p_clip;
	_clip_rotation.clear();
	_clip_position.clear();
	if (_clip.is_valid()) {
		Skeleton3D *skeleton = get_skeleton();
		for (int track = 0; track < _clip->get_track_count(); track++) {
			const int bone = skeleton != nullptr ? skeleton->find_bone(String(_clip->track_get_path(track).get_subname(0))) : -1;
			if (bone < 0) {
				continue;
			}
			if (_clip->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
				_clip_rotation[bone] = track;
			} else if (_clip->track_get_type(track) == Animation::TYPE_POSITION_3D && bone <= 1) {
				_clip_position[bone] = track;
			}
		}
	}
	set_active(true);
}

void PlayerGetUpModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr) {
		_finish();
		return;
	}
	if (_clip.is_valid()) {
		_play_clip(skeleton, p_delta);
		return;
	}
	if (_time >= 1.0) {
		_finish();
		return;
	}
	_time = dmin(_time + p_delta / DURATION, 1.0);
	const double weight = smoothstep01(_time); // 0 = the lying pose, 1 = the animation
	const Array bones = _locals.keys();
	for (int i = 0; i < bones.size(); i++) {
		const int bone = bones[i];
		const Transform3D from = _locals[bone];
		const Transform3D current = skeleton->get_bone_pose(bone); // (the animation after the modifiers before this one)
		const Quaternion from_rotation = from.basis.get_rotation_quaternion();
		const Quaternion to_rotation = current.basis.get_rotation_quaternion();
		Quaternion rotation = from_rotation.slerp(to_rotation, (real_t)weight);
		if (_crouch.has(bone)) {
			const Quaternion crouch_rotation = _crouch[bone];
			rotation = _time < WAYPOINT_AT ? from_rotation.slerp(crouch_rotation, (real_t)smoothstep01(_time / WAYPOINT_AT))
										   : crouch_rotation.slerp(to_rotation, (real_t)smoothstep01((_time - WAYPOINT_AT) / (1.0 - WAYPOINT_AT)));
		}
		skeleton->set_bone_pose_rotation(bone, rotation);
		if (bone <= 1) { // the root and the hips: their position carries the body's height above the floor
			skeleton->set_bone_pose_position(bone, from.origin.lerp(current.origin, (real_t)weight));
		}
	}
	_clamp_to_floor(skeleton);
	_remember(skeleton);
	if (_time >= 1.0) {
		_finish();
	}
}

// The three phases of a get-up with a clip: lying -> clip start, the clip, clip end -> the animation.
void PlayerGetUpModifier::_play_clip(Skeleton3D *p_skeleton, double p_delta) {
	_elapsed += p_delta;
	const double length = _clip->get_length();
	if (_elapsed >= LEAD_IN + length + LEAD_OUT) {
		_finish();
		return;
	}
	const double clip_time = dclamp(_elapsed - LEAD_IN, 0.0, length);
	const double lead_in = smoothstep01(_elapsed / LEAD_IN); // 0 = still lying, 1 = at the clip
	const double lead_out = smoothstep01((_elapsed - LEAD_IN - length) / LEAD_OUT); // 0 = at the clip's end, 1 = the animation
	const double whole = smoothstep01(_elapsed / (LEAD_IN + length + LEAD_OUT));
	const Array bones = _locals.keys();
	for (int i = 0; i < bones.size(); i++) {
		const int bone = bones[i];
		const Transform3D from = _locals[bone];
		const Transform3D current = p_skeleton->get_bone_pose(bone);
		const Quaternion current_rotation = current.basis.get_rotation_quaternion();
		const Quaternion from_rotation = from.basis.get_rotation_quaternion();
		Quaternion rotation;
		if (_clip_rotation.has(bone)) {
			const Quaternion clip_rotation = _clip->rotation_track_interpolate((int)_clip_rotation[bone], clip_time);
			rotation = _elapsed < LEAD_IN ? from_rotation.slerp(clip_rotation, (real_t)lead_in) : clip_rotation.slerp(current_rotation, (real_t)lead_out);
		} else { // (a bone the clip does not move: the lying pose into the animation over the whole get-up)
			rotation = from_rotation.slerp(current_rotation, (real_t)whole);
		}
		p_skeleton->set_bone_pose_rotation(bone, rotation);
		if (bone <= 1) {
			Vector3 position;
			if (_clip_position.has(bone)) {
				const Vector3 clip_position = _clip->position_track_interpolate((int)_clip_position[bone], clip_time);
				position = _elapsed < LEAD_IN ? from.origin.lerp(clip_position, (real_t)lead_in) : clip_position.lerp(current.origin, (real_t)lead_out);
			} else {
				position = from.origin.lerp(current.origin, (real_t)whole);
			}
			p_skeleton->set_bone_pose_position(bone, position);
		}
	}
	_clamp_to_floor(p_skeleton);
	_remember(p_skeleton);
}

void PlayerGetUpModifier::_remember(Skeleton3D *p_skeleton) {
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		_shown[bone] = p_skeleton->get_bone_pose(bone);
	}
}

void PlayerGetUpModifier::cancel() {
	if (!is_active()) {
		return;
	}
	set_active(false);
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr) {
		return;
	}
	const Array bones = _shown.keys();
	for (int i = 0; i < bones.size(); i++) {
		const int bone = bones[i];
		const Transform3D pose = _shown[bone];
		_before[bone] = skeleton->get_bone_pose(bone);
		skeleton->set_bone_pose_position(bone, pose.origin);
		skeleton->set_bone_pose_rotation(bone, pose.basis.get_rotation_quaternion());
	}
}

void PlayerGetUpModifier::restore() {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton != nullptr) {
		const Array bones = _before.keys();
		for (int i = 0; i < bones.size(); i++) {
			const int bone = bones[i];
			const Transform3D pose = _before[bone];
			skeleton->set_bone_pose_position(bone, pose.origin);
			skeleton->set_bone_pose_rotation(bone, pose.basis.get_rotation_quaternion());
		}
	}
	_before.clear();
}

void PlayerGetUpModifier::_finish() {
	if (is_active()) {
		set_active(false);
		emit_signal("finished");
	}
}

// Nothing may be below the floor: blending the physics' lying pose into the clip's first pose turns the chest and the arms through poses that sink 0.2-0.65 m into it, so the hips are
// lifted by the deepest joint's depth (the root bone is a helper that lies under the body: skipped).
void PlayerGetUpModifier::_clamp_to_floor(Skeleton3D *p_skeleton) {
	const Transform3D to_world = p_skeleton->get_global_transform();
	double lowest = INFINITY;
	for (int bone = 1; bone < p_skeleton->get_bone_count(); bone++) {
		lowest = dmin(lowest, (double)to_world.xform(p_skeleton->get_bone_global_pose(bone).origin).y);
	}
	const double floor_y = to_world.origin.y; // the capsule stands on the floor: the skeleton's origin is at it
	const double deficit = floor_y + FLOOR_CLEARANCE - lowest;
	if (deficit <= 0.0) {
		return;
	}
	const int hips = 1;
	Transform3D pose = p_skeleton->get_bone_global_pose(hips);
	pose.origin += to_world.basis.inverse().xform(Vector3(0.0f, (real_t)deficit, 0.0f));
	p_skeleton->set_bone_global_pose(hips, pose);
}

// ---------------------------------------------------------------------------------------------------------
// PlayerTempWalk

namespace {
const char *const MIXAMO_PATH = "res://assets/models/action_adventure_pack/walking.fbx";
const char *const ALS_DIR = "res://assets/models/als_mannequin_standalone/full_set/";
constexpr double SIDE_YAW_DEG = 0.0; // ALS LF/RF already swing the feet sideways; 45 made a diagonal
// A / D alone: the ALS forward-left / forward-right walks, played as the sideways walks. [source clip, side of the hip turn]
struct SideClip {
	const char *name;
	const char *source;
	double side;
};
const SideClip SIDE_CLIPS[2] = { { "unarmed_walk_left", "ALS_N_Walk_LF", 1.0 }, { "unarmed_walk_right", "ALS_N_Walk_RF", -1.0 } };
} // namespace

bool PlayerTempWalk::use_in_headless = false;

void PlayerTempWalk::_bind_methods() {
	ClassDB::bind_static_method("PlayerTempWalk", D_METHOD("set_use_in_headless", "value"), &PlayerTempWalk::set_use_in_headless);
	ClassDB::bind_static_method("PlayerTempWalk", D_METHOD("get_use_in_headless"), &PlayerTempWalk::get_use_in_headless);
	ClassDB::bind_static_method("PlayerTempWalk", D_METHOD("apply", "library", "body"), &PlayerTempWalk::apply);
	ClassDB::bind_static_method("PlayerTempWalk", D_METHOD("apply_side", "library", "body"), &PlayerTempWalk::apply_side);
	ClassDB::bind_static_method("PlayerTempWalk", D_METHOD("_als", "body", "path"), &PlayerTempWalk::_als);
}

bool PlayerTempWalk::_skip_headless() {
	return DisplayServer::get_singleton()->get_name() == "headless" && !use_in_headless;
}

void PlayerTempWalk::apply(const Ref<AnimationLibrary> &p_library, Object *p_body_object) {
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body_object);
	if (_skip_headless() || body == nullptr || !p_library->has_animation("unarmed_walk")) {
		return;
	}
	const Ref<Animation> clip = _mixamo(p_library, body);
	if (clip.is_null()) {
		UtilityFunctions::push_warning(String("PlayerTempWalk: clip ") + String(MIXAMO_PATH) + String(" did not load"));
		return;
	}
	p_library->remove_animation("unarmed_walk");
	PlayerTempWalkNative::set_forward_length(clip->get_length());
	p_library->add_animation("unarmed_walk", clip);
}

Ref<Animation> PlayerTempWalk::_als(Object *p_body_object, const String &p_path) {
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body_object);
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	if (body == nullptr || scene.is_null()) {
		return Ref<Animation>();
	}
	Node *source = scene->instantiate();
	AnimationPlayer *source_player = Object::cast_to<AnimationPlayer>(source->find_child("AnimationPlayer", true, false));
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source->find_child("Skeleton3D", true, false));
	Ref<Animation> clip;
	if (source_player != nullptr) {
		const PackedStringArray libs = Array(source_player->get_animation_library_list());
		for (int i = 0; i < libs.size(); i++) {
			const Ref<AnimationLibrary> library = source_player->get_animation_library(libs[i]);
			const Array names = library->get_animation_list();
			for (int j = 0; j < names.size(); j++) {
				if (clip.is_null() && StringName(String(names[j])) != StringName("RESET")) {
					clip = library->get_animation(StringName(String(names[j])));
				}
			}
		}
	}
	Ref<Animation> result;
	if (clip.is_valid() && source_skeleton != nullptr) {
		const Ref<HumanoidBoneMapConfig> config = body->_retarget_config;
		const StringName old_head = config->get_head_source();
		if (source_skeleton->find_bone(String(old_head)) < 0 && source_skeleton->find_bone("head") >= 0) {
			config->set_head_source("head");
		}
		result = HumanoidRetargeter::retarget_clip(source_skeleton, clip, body->skeleton, config, true, true);
		config->set_head_source(old_head);
	}
	memdelete(source);
	return result;
}

// The Action Pack's Mixamo walk, retargeted the way the Action Pack strafe clips are (in place, no arm IK): the shared helper adds it to the library under a throwaway name, taken
// back out.
Ref<Animation> PlayerTempWalk::_mixamo(const Ref<AnimationLibrary> &p_library, PlayerBody *p_body) {
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config("mixamorig_", p_body->_target_humanoid_map);
	PlayerDirectionalLocomotionLibrary::_retarget_action_clip(p_library, "temp_mixamo_walk", MIXAMO_PATH, p_body->skeleton, p_body->skeleton, config,
			p_library->get_animation("unarmed_walk"), false, p_body->_target_humanoid_map, true);
	if (!p_library->has_animation("temp_mixamo_walk")) {
		return Ref<Animation>();
	}
	const Ref<Animation> clip = p_library->get_animation("temp_mixamo_walk");
	PlayerTempWalkNative::set_clip_speed(PlayerTempWalkNative::in_place(clip, p_body->skeleton));
	p_library->remove_animation("temp_mixamo_walk");
	return clip;
}

void PlayerTempWalk::apply_side(const Ref<AnimationLibrary> &p_library, Object *p_body_object) {
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body_object);
	if (_skip_headless() || body == nullptr) {
		return;
	}
	for (const SideClip &side : SIDE_CLIPS) {
		Ref<Animation> clip = _als(body, String(ALS_DIR) + String(side.source) + String(".fbx"));
		if (clip.is_valid()) {
			clip = PlayerTempWalkNative::yawed(clip, Math::deg_to_rad(SIDE_YAW_DEG) * side.side, body->skeleton, body->_retarget_config->get_hips_target());
		}
		if (clip.is_null()) {
			UtilityFunctions::push_warning(String("PlayerTempWalk: side clip ") + String(side.name) + String(" did not load"));
			continue;
		}
		if (p_library->has_animation(side.name)) {
			p_library->remove_animation(side.name);
		}
		p_library->add_animation(side.name, clip);
		PlayerTempWalkNative::set_clip_length(side.name, clip->get_length());
	}
}

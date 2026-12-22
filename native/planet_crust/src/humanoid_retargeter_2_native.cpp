#include "humanoid_retargeter_native_internal.h"

namespace {

NodePath position_track_path(const Ref<Animation> &p_animation) {
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) == Animation::TYPE_POSITION_3D) {
			return p_animation->track_get_path(track);
		}
	}
	return NodePath();
}

int rotation_track_for_path(const Ref<Animation> &p_animation, const NodePath &p_path) {
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) == Animation::TYPE_ROTATION_3D && p_animation->track_get_path(track) == p_path) {
			return track;
		}
	}
	return -1;
}

int best_horizontal_axis(const Basis &p_basis) {
	int result = 0;
	double best_length = 0.0;
	for (int axis = 0; axis < 3; axis++) {
		Vector3 candidate = p_basis.get_column(axis);
		candidate.y = 0.0;
		if (candidate.length_squared() > best_length) {
			best_length = candidate.length_squared();
			result = axis;
		}
	}
	return result;
}

const char *ACTION_PACK_SOURCE_PREFIX = "mixamorig_";
const char *ACTION_PACK_SOURCE_ANIM_NAME = "mixamo_com";
const char *ACTION_PACK_SOURCE_MODEL_PATH = "res://assets/models/action_adventure_pack/idle.fbx";
const char *ACTION_PACK_DEATH_CLIP = "res://assets/models/action_adventure_pack/hard landing.fbx";
const char *ACTION_PACK_LIBRARY = "pack";
const char *ACTION_PACK_GROUP = "Action Adventure Pack";
const char *HBM_SOURCE_MODEL_PATH = "res://assets/models/human_basic_motions/HumanM_Model.fbx";
const char *HBM_LIBRARY = "hbm";
const char *HBM_GROUP = "Human Basic Motions FREE";

struct NamedClip {
	const char *name;
	const char *path;
	const char *animation; // (only the Human Basic Motions clips name the animation inside the file)
};

const NamedClip ACTION_PACK_CLIPS[3] = {
	{ "pack_idle", "res://assets/models/action_adventure_pack/idle.fbx", nullptr },
	{ "pack_walking", "res://assets/models/action_adventure_pack/walking.fbx", nullptr },
	{ "pack_running", "res://assets/models/action_adventure_pack/running.fbx", nullptr },
};
const NamedClip HBM_CLIPS[3] = {
	{ "hbm_idle", "res://assets/models/human_basic_motions/HumanM@Idle01.fbx", "HumanM_Idle01" },
	{ "hbm_walk", "res://assets/models/human_basic_motions/HumanM@Walk01_Forward.fbx", "HumanM_Walk01_Forward" },
	{ "hbm_run", "res://assets/models/human_basic_motions/HumanM@Run01_Forward.fbx", "HumanM_Run01_Forward" },
};

const char *BONE_SUFFIXES[6] = { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head" };
const char *SIDED_SUFFIXES[28] = {
	"Shoulder", "Arm", "ForeArm", "Hand",
	"HandThumb1", "HandThumb2", "HandThumb3", "HandThumb4",
	"HandIndex1", "HandIndex2", "HandIndex3", "HandIndex4",
	"HandMiddle1", "HandMiddle2", "HandMiddle3", "HandMiddle4",
	"HandRing1", "HandRing2", "HandRing3", "HandRing4",
	"HandPinky1", "HandPinky2", "HandPinky3", "HandPinky4",
	"UpLeg", "Leg", "Foot", "ToeBase"
};

Dictionary target_map_from_prefix(const String &p_prefix) {
	Dictionary target_map;
	for (int i = 0; i < 6; i++) {
		target_map[String(BONE_SUFFIXES[i])] = p_prefix + String(BONE_SUFFIXES[i]);
	}
	const char *sides[2] = { "Left", "Right" };
	for (int s = 0; s < 2; s++) {
		for (int i = 0; i < 28; i++) {
			target_map[String(sides[s]) + String(SIDED_SUFFIXES[i])] = p_prefix + String(sides[s]) + String(SIDED_SUFFIXES[i]);
		}
	}
	return target_map;
}

Node *instantiate_scene(const String &p_path) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	return scene.is_valid() ? scene->instantiate() : nullptr;
}

Ref<Animation> retarget_action_pack_clip(const String &p_path, Skeleton3D *p_source_skeleton, Skeleton3D *p_target_skeleton,
		const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop) {
	Node *clip_root = instantiate_scene(p_path);
	if (clip_root == nullptr) {
		return Ref<Animation>();
	}
	AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
	if (clip_ap == nullptr || !clip_ap->has_animation(ACTION_PACK_SOURCE_ANIM_NAME)) {
		memdelete(clip_root);
		return Ref<Animation>();
	}
	const Ref<Animation> src_animation = clip_ap->get_animation(ACTION_PACK_SOURCE_ANIM_NAME);
	Ref<Animation> anim = HumanoidRetargeter::retarget_clip(p_source_skeleton, src_animation, p_target_skeleton, p_config, p_force_loop);
	memdelete(clip_root);
	return anim;
}

Ref<HumanoidBoneMapConfig> hbm_to_target_map_config(const Dictionary &p_target_map) {
	const Ref<HumanoidBoneMapConfig> config = HumanoidRigMap::mixamo_bone_map_config(String(""));
	Dictionary remapped;
	const Array keys = config->bone_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String canonical = str(config->bone_map[keys[i]]);
		if (p_target_map.has(canonical) && !str(p_target_map[canonical]).is_empty()) {
			remapped[keys[i]] = sn(p_target_map[canonical]);
		}
	}
	config->bone_map = remapped;
	config->hips_target = sn(p_target_map.get("Hips", ""));
	config->head_target = sn(p_target_map.get("Head", ""));
	config->shoulder_l_target = sn(p_target_map.get("LeftShoulder", ""));
	config->shoulder_r_target = sn(p_target_map.get("RightShoulder", ""));
	for (int i = 0; i < config->arm_chains.size(); i++) {
		Dictionary chain = config->arm_chains[i];
		const char *chain_keys[4] = { "target_shoulder", "target_arm", "target_forearm", "target_hand" };
		for (int k = 0; k < 4; k++) {
			const String canonical = str(chain[chain_keys[k]]);
			chain[chain_keys[k]] = p_target_map.get(canonical, "");
		}
	}
	return config;
}

const char *ACTION_PACK_REFERENCE_PATH = "res://assets/models/action_adventure_pack/idle.fbx";

const NamedClip CROUCH_CLIPS[2] = {
	{ "unarmed_crouch_left", "res://assets/models/action_adventure_pack/crouched sneaking left.fbx", nullptr },
	{ "unarmed_crouch_right", "res://assets/models/action_adventure_pack/crouched sneaking right.fbx", nullptr },
};
// The pack's turns in place (one shot, not looping): added for the turn-in-place work.
const NamedClip TURN_CLIPS[2] = {
	{ "unarmed_turn_left", "res://assets/models/action_adventure_pack/left turn.fbx", nullptr },
	{ "unarmed_turn_right", "res://assets/models/action_adventure_pack/right turn.fbx", nullptr },
};
// The pack's stop from a run (one shot): played when a sprint is released.
const NamedClip STOP_CLIPS[1] = {
	{ "unarmed_run_stop", "res://assets/models/action_adventure_pack/run to stop.fbx", nullptr },
};
const NamedClip STAND_CLIPS[2] = {
	{ "unarmed_walk_left", "res://assets/models/imported_animations/left_strafe_walking.fbx", nullptr },
	{ "unarmed_walk_right", "res://assets/models/imported_animations/right_strafe_walking.fbx", nullptr },
};

Quaternion sample_rotation_track(const Ref<Animation> &p_anim, int p_track, double p_time) {
	const int keys = p_anim->track_get_key_count(p_track);
	if (keys == 0) {
		return Quaternion();
	}
	if (keys == 1) {
		return p_anim->track_get_key_value(p_track, 0);
	}
	for (int i = 0; i < keys - 1; i++) {
		const double t0 = p_anim->track_get_key_time(p_track, i);
		const double t1 = p_anim->track_get_key_time(p_track, i + 1);
		if (p_time >= t0 && p_time <= t1) {
			const double factor = t1 > t0 ? (p_time - t0) / (t1 - t0) : 0.0;
			const Quaternion q0 = p_anim->track_get_key_value(p_track, i);
			const Quaternion q1 = p_anim->track_get_key_value(p_track, i + 1);
			return q0.slerp(q1, factor).normalized();
		}
	}
	return p_anim->track_get_key_value(p_track, keys - 1);
}

Vector3 sample_position_track(const Ref<Animation> &p_anim, int p_track, double p_time) {
	const int keys = p_anim->track_get_key_count(p_track);
	if (keys == 0) {
		return Vector3();
	}
	if (keys == 1) {
		return p_anim->track_get_key_value(p_track, 0);
	}
	for (int i = 0; i < keys - 1; i++) {
		const double t0 = p_anim->track_get_key_time(p_track, i);
		const double t1 = p_anim->track_get_key_time(p_track, i + 1);
		if (p_time >= t0 && p_time <= t1) {
			const double factor = t1 > t0 ? (p_time - t0) / (t1 - t0) : 0.0;
			const Vector3 p0 = p_anim->track_get_key_value(p_track, i);
			const Vector3 p1 = p_anim->track_get_key_value(p_track, i + 1);
			return p0.lerp(p1, factor);
		}
	}
	return p_anim->track_get_key_value(p_track, keys - 1);
}

Ref<Animation> blend_animations(const Ref<Animation> &p_a, const Ref<Animation> &p_b, double p_weight_b) {
	Ref<Animation> blended;
	blended.instantiate();
	const double duration = Math::lerp((double)p_a->get_length(), (double)p_b->get_length(), p_weight_b);
	blended->set_length(duration);
	blended->set_loop_mode(Animation::LOOP_LINEAR);
	const double fps = 30.0;
	const int frame_count = (int)Math::round(duration * fps);

	// (keyed by path, the later track of a path replacing the earlier one, as the script's dictionary did)
	Dictionary tracks_a;
	for (int t = 0; t < p_a->get_track_count(); t++) {
		tracks_a[p_a->track_get_path(t)] = t;
	}
	Dictionary tracks_b;
	for (int t = 0; t < p_b->get_track_count(); t++) {
		tracks_b[p_b->track_get_path(t)] = t;
	}
	const Array paths = tracks_a.keys();
	for (int p = 0; p < paths.size(); p++) {
		const NodePath path = paths[p];
		const int ta = tracks_a[path];
		const Animation::TrackType type = p_a->track_get_type(ta);
		const int tb = tracks_b.get(path, -1);
		const int new_track = blended->add_track(type);
		blended->track_set_path(new_track, path);
		for (int f = 0; f <= frame_count; f++) {
			const double norm_time = (double)f / (double)frame_count;
			const double time_a = norm_time * p_a->get_length();
			const double time_b = norm_time * p_b->get_length();
			const double t_out = norm_time * duration;
			if (type == Animation::TYPE_ROTATION_3D) {
				const Quaternion qa = sample_rotation_track(p_a, ta, time_a);
				const Quaternion qb = tb >= 0 ? sample_rotation_track(p_b, tb, time_b) : qa;
				blended->track_insert_key(new_track, t_out, qa.slerp(qb, p_weight_b).normalized());
			} else if (type == Animation::TYPE_POSITION_3D) {
				const Vector3 pa = sample_position_track(p_a, ta, time_a);
				const Vector3 pb = tb >= 0 ? sample_position_track(p_b, tb, time_b) : pa;
				blended->track_insert_key(new_track, t_out, pa.lerp(pb, p_weight_b));
			}
		}
	}
	return blended;
}

} // namespace

void HumanoidRetargeter::make_clip_in_place(const Ref<Animation> &p_animation) {
	for (int track_index = 0; track_index < p_animation->get_track_count(); track_index++) {
		if (p_animation->track_get_type(track_index) != Animation::TYPE_POSITION_3D) {
			continue;
		}
		const int key_count = p_animation->track_get_key_count(track_index);
		if (key_count < 2 || p_animation->get_length() <= 0.0) {
			return;
		}
		const Vector3 first = p_animation->track_get_key_value(track_index, 0);
		const Vector3 last = p_animation->track_get_key_value(track_index, key_count - 1);
		const Vector3 travel(last.x - first.x, 0.0, last.z - first.z);
		for (int key_index = 0; key_index < key_count; key_index++) {
			const double progress = p_animation->track_get_key_time(track_index, key_index) / p_animation->get_length();
			const Vector3 value = p_animation->track_get_key_value(track_index, key_index);
			p_animation->track_set_key_value(track_index, key_index, value - travel * progress);
		}
		return;
	}
}

void HumanoidRetargeter::align_clip_facing(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton) {
	const NodePath hips_path = position_track_path(p_animation);
	const int track = rotation_track_for_path(p_animation, hips_path);
	const int reference_track = rotation_track_for_path(p_reference, position_track_path(p_reference));
	if (track < 0 || reference_track < 0) {
		return;
	}
	const int hips_idx = p_target_skeleton->find_bone(String(hips_path.get_subname(0)));
	if (hips_idx < 0) {
		return;
	}
	Basis parent_basis;
	const int parent_idx = p_target_skeleton->get_bone_parent(hips_idx);
	if (parent_idx >= 0) {
		parent_basis = p_target_skeleton->get_bone_global_rest(parent_idx).basis;
	}
	const Quaternion first = p_animation->track_get_key_value(track, 0);
	const Quaternion reference_first = p_reference->track_get_key_value(reference_track, 0);
	const int facing_axis = best_horizontal_axis(parent_basis * Basis(reference_first));
	Vector3 from = (parent_basis * Basis(first)).get_column(facing_axis);
	Vector3 to = (parent_basis * Basis(reference_first)).get_column(facing_axis);
	from.y = 0.0;
	to.y = 0.0;
	if (from.length_squared() < 0.000001 || to.length_squared() < 0.000001) {
		return;
	}
	const Basis correction_world(V_UP, from.normalized().signed_angle_to(to.normalized(), V_UP));
	const Basis correction_local = parent_basis.inverse() * correction_world * parent_basis;
	for (int key = 0; key < p_animation->track_get_key_count(track); key++) {
		const Quaternion rotation = p_animation->track_get_key_value(track, key);
		p_animation->track_set_key_value(track, key, (correction_local * Basis(rotation)).get_rotation_quaternion());
	}
}

double HumanoidRetargeter::horizontal_facing_delta(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton) {
	const double inf = std::numeric_limits<double>::infinity();
	const NodePath hips_path = position_track_path(p_animation);
	const int track = rotation_track_for_path(p_animation, hips_path);
	const int reference_track = rotation_track_for_path(p_reference, position_track_path(p_reference));
	if (track < 0 || reference_track < 0) {
		return inf;
	}
	const int hips_idx = p_target_skeleton->find_bone(String(hips_path.get_subname(0)));
	if (hips_idx < 0) {
		return inf;
	}
	Basis parent_basis;
	const int parent_idx = p_target_skeleton->get_bone_parent(hips_idx);
	if (parent_idx >= 0) {
		parent_basis = p_target_skeleton->get_bone_global_rest(parent_idx).basis;
	}
	const Basis basis = parent_basis * Basis((Quaternion)p_animation->track_get_key_value(track, 0));
	const Basis reference_basis = parent_basis * Basis((Quaternion)p_reference->track_get_key_value(reference_track, 0));
	const int axis = best_horizontal_axis(reference_basis);
	Vector3 from = basis.get_column(axis);
	Vector3 to = reference_basis.get_column(axis);
	from.y = 0.0;
	to.y = 0.0;
	if (from.length_squared() < 0.000001 || to.length_squared() < 0.000001) {
		return inf;
	}
	return Math::abs(from.normalized().signed_angle_to(to.normalized(), V_UP));
}

Dictionary HumanoidRetargeter::_solve_two_bone_ik(const Vector3 &p_shoulder, double p_upper_len, double p_lower_len, const Vector3 &p_target, const Vector3 &p_pole) {
	const TwoBone solved = solve_two_bone_ik(p_shoulder, p_upper_len, p_lower_len, p_target, p_pole);
	Dictionary result;
	result["elbow"] = solved.elbow;
	result["wrist"] = solved.wrist;
	return result;
}

Basis HumanoidRetargeter::_swing_between(const Vector3 &p_from, const Vector3 &p_to) {
	return swing_between(p_from, p_to);
}

void UniversalAnimationPools::_bind_methods() {
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("groups"), &UniversalAnimationPools::groups);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("try_play", "anim_player", "anim_name", "blend_time"), &UniversalAnimationPools::try_play);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_action_pack_library", "target_skeleton", "target_anim_player", "target_bone_prefix"), &UniversalAnimationPools::build_action_pack_library);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_action_pack_library_mapped", "target_skeleton", "target_anim_player", "target_map"), &UniversalAnimationPools::build_action_pack_library_mapped);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("mixamo_family_bone_map_config", "source_bone_prefix", "target_bone_prefix"), &UniversalAnimationPools::mixamo_family_bone_map_config);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("mixamo_to_target_map_config", "source_bone_prefix", "target_map"), &UniversalAnimationPools::mixamo_to_target_map_config);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("find_primary_animation", "anim_player"), &UniversalAnimationPools::find_primary_animation);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_human_basic_motions_library", "target_skeleton", "target_anim_player", "target_bone_prefix"), &UniversalAnimationPools::build_human_basic_motions_library);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_human_basic_motions_library_mapped", "target_skeleton", "target_anim_player", "target_map"), &UniversalAnimationPools::build_human_basic_motions_library_mapped);
}

Dictionary UniversalAnimationPools::groups() {
	Array pack_clips = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (int i = 0; i < 3; i++) {
		pack_clips.append(StringName(ACTION_PACK_CLIPS[i].name));
	}
	pack_clips.append(StringName("pack_death"));
	Array hbm_clips = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (int i = 0; i < 3; i++) {
		hbm_clips.append(StringName(HBM_CLIPS[i].name));
	}
	Dictionary result;
	result[StringName(ACTION_PACK_GROUP)] = pack_clips;
	result[StringName(HBM_GROUP)] = hbm_clips;
	return result;
}

bool UniversalAnimationPools::try_play(AnimationPlayer *p_player, const StringName &p_name, double p_blend_time) {
	const char *libraries[2] = { ACTION_PACK_LIBRARY, HBM_LIBRARY };
	for (int i = 0; i < 2; i++) {
		const StringName path = StringName(String(libraries[i]) + "/" + String(p_name));
		if (p_player->has_animation(path)) {
			p_player->play(path, p_blend_time);
			return true;
		}
	}
	return false;
}

void UniversalAnimationPools::build_action_pack_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix) {
	build_action_pack_library_mapped(p_target_skeleton, p_player, target_map_from_prefix(p_prefix));
}

void UniversalAnimationPools::build_action_pack_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map) {
	Node *source_root = instantiate_scene(ACTION_PACK_SOURCE_MODEL_PATH);
	if (source_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source_root->get_node_or_null(NodePath("Skeleton3D")));
	if (source_skeleton == nullptr) {
		memdelete(source_root);
		return;
	}
	const Ref<HumanoidBoneMapConfig> config = mixamo_to_target_map_config(ACTION_PACK_SOURCE_PREFIX, p_target_map);
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	for (int i = 0; i < 3; i++) {
		const Ref<Animation> anim = retarget_action_pack_clip(ACTION_PACK_CLIPS[i].path, source_skeleton, p_target_skeleton, config, true);
		if (anim.is_valid()) {
			lib->add_animation(StringName(ACTION_PACK_CLIPS[i].name), anim);
		}
	}
	const Ref<Animation> death_anim = retarget_action_pack_clip(ACTION_PACK_DEATH_CLIP, source_skeleton, p_target_skeleton, config, false);
	if (death_anim.is_valid()) {
		lib->add_animation(StringName("pack_death"), death_anim);
	}
	memdelete(source_root);
	p_player->add_animation_library(StringName(ACTION_PACK_LIBRARY), lib);
}

Ref<HumanoidBoneMapConfig> UniversalAnimationPools::mixamo_family_bone_map_config(const String &p_source_prefix, const String &p_target_prefix) {
	return mixamo_to_target_map_config(p_source_prefix, target_map_from_prefix(p_target_prefix));
}

Ref<HumanoidBoneMapConfig> UniversalAnimationPools::mixamo_to_target_map_config(const String &p_source_prefix, const Dictionary &p_target_map) {
	Ref<HumanoidBoneMapConfig> config;
	config.instantiate();
	config->hips_source = StringName(p_source_prefix + String("Hips"));
	config->hips_target = sn(p_target_map.get("Hips", ""));
	config->head_source = StringName(p_source_prefix + String("Head"));
	config->head_target = sn(p_target_map.get("Head", ""));
	config->shoulder_l_source = StringName(p_source_prefix + String("LeftShoulder"));
	config->shoulder_l_target = sn(p_target_map.get("LeftShoulder", ""));
	config->shoulder_r_source = StringName(p_source_prefix + String("RightShoulder"));
	config->shoulder_r_target = sn(p_target_map.get("RightShoulder", ""));
	const char *sides[2] = { "Left", "Right" };
	Array chains;
	for (int s = 0; s < 2; s++) {
		const String side = sides[s];
		Dictionary chain;
		chain["source_hand"] = p_source_prefix + side + String("Hand");
		chain["target_shoulder"] = p_target_map.get(side + String("Shoulder"), "");
		chain["target_arm"] = p_target_map.get(side + String("Arm"), "");
		chain["target_forearm"] = p_target_map.get(side + String("ForeArm"), "");
		chain["target_hand"] = p_target_map.get(side + String("Hand"), "");
		chains.append(chain);
	}
	config->arm_chains = chains;
	Dictionary bone_map;
	for (int i = 0; i < 6; i++) {
		const String suffix = BONE_SUFFIXES[i];
		if (p_target_map.has(suffix) && !str(p_target_map[suffix]).is_empty()) {
			bone_map[StringName(p_source_prefix + suffix)] = sn(p_target_map[suffix]);
		}
	}
	for (int s = 0; s < 2; s++) {
		for (int i = 0; i < 28; i++) {
			const String role = String(sides[s]) + String(SIDED_SUFFIXES[i]);
			if (p_target_map.has(role) && !str(p_target_map[role]).is_empty()) {
				bone_map[StringName(p_source_prefix + role)] = sn(p_target_map[role]);
			}
		}
	}
	config->bone_map = bone_map;
	return config;
}

Ref<Animation> UniversalAnimationPools::find_primary_animation(AnimationPlayer *p_player) {
	if (p_player->has_animation(ACTION_PACK_SOURCE_ANIM_NAME)) {
		return p_player->get_animation(ACTION_PACK_SOURCE_ANIM_NAME);
	}
	const TypedArray<StringName> lib_names = p_player->get_animation_library_list();
	for (int i = 0; i < lib_names.size(); i++) {
		const Ref<AnimationLibrary> lib = p_player->get_animation_library(lib_names[i]);
		const TypedArray<StringName> clip_names = lib->get_animation_list();
		if (!clip_names.is_empty()) {
			return lib->get_animation(clip_names[0]);
		}
	}
	return Ref<Animation>();
}

void UniversalAnimationPools::build_human_basic_motions_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix) {
	build_human_basic_motions_library_mapped(p_target_skeleton, p_player, target_map_from_prefix(p_prefix));
}

void UniversalAnimationPools::build_human_basic_motions_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map) {
	Node *source_root = instantiate_scene(HBM_SOURCE_MODEL_PATH);
	if (source_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source_root->get_node_or_null(NodePath("Skeleton3D")));
	if (source_skeleton == nullptr) {
		memdelete(source_root);
		return;
	}
	const Ref<HumanoidBoneMapConfig> config = hbm_to_target_map_config(p_target_map);
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	for (int i = 0; i < 3; i++) {
		Node *clip_root = instantiate_scene(HBM_CLIPS[i].path);
		if (clip_root == nullptr) {
			continue;
		}
		AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
		Ref<Animation> src_animation;
		if (clip_ap != nullptr) {
			const TypedArray<StringName> lib_names = clip_ap->get_animation_library_list();
			for (int l = 0; l < lib_names.size(); l++) {
				const Ref<AnimationLibrary> candidate = clip_ap->get_animation_library(lib_names[l]);
				if (candidate->has_animation(StringName(HBM_CLIPS[i].animation))) {
					src_animation = candidate->get_animation(StringName(HBM_CLIPS[i].animation));
					break;
				}
			}
		}
		if (src_animation.is_valid()) {
			lib->add_animation(StringName(HBM_CLIPS[i].name),
					HumanoidRetargeter::retarget_clip(source_skeleton, src_animation, p_target_skeleton, config, true));
		}
		memdelete(clip_root);
	}
	memdelete(source_root);
	p_player->add_animation_library(StringName(HBM_LIBRARY), lib);
}

void PlayerDirectionalLocomotionLibrary::_bind_methods() {
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("walk_animation", "movement_input"), &PlayerDirectionalLocomotionLibrary::walk_animation);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("crouch_animation", "movement_input"), &PlayerDirectionalLocomotionLibrary::crouch_animation);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("add_directional_crouch_clips", "lib", "target_skeleton", "target_humanoid_map"), &PlayerDirectionalLocomotionLibrary::add_directional_crouch_clips);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary",
			D_METHOD("_retarget_action_clip", "lib", "gameplay_name", "source_path", "source_skeleton", "target_skeleton", "default_config", "forward_reference", "align_facing", "target_humanoid_map", "is_looping"),
			&PlayerDirectionalLocomotionLibrary::_retarget_action_clip, DEFVAL(true));
}

StringName PlayerDirectionalLocomotionLibrary::walk_animation(const Vector2 &p_input) {
	if (p_input.is_zero_approx()) {
		return StringName("unarmed_walk");
	}
	const Vector2 norm = p_input.normalized();
	if (norm.y < -0.2 || PlayerTempWalkNative::back_diagonal(norm)) {
		return StringName("unarmed_walk");
	}
	if (Math::abs(norm.x) > 0.2) {
		return norm.x < 0.0 ? StringName("unarmed_walk_left") : StringName("unarmed_walk_right");
	}
	return StringName("unarmed_walk");
}

StringName PlayerDirectionalLocomotionLibrary::crouch_animation(const Vector2 &p_input) {
	if (p_input.is_zero_approx()) {
		return StringName("unarmed_crouch_walk");
	}
	const Vector2 norm = p_input.normalized();
	if (Math::abs(norm.x) > Math::abs(norm.y) * 1.5) {
		return norm.x < 0.0 ? StringName("unarmed_crouch_left") : StringName("unarmed_crouch_right");
	}
	return StringName("unarmed_crouch_walk");
}

void PlayerDirectionalLocomotionLibrary::add_directional_crouch_clips(const Ref<AnimationLibrary> &p_lib, Skeleton3D *p_target_skeleton, const Dictionary &p_target_humanoid_map) {
	Node *reference_root = instantiate_scene(ACTION_PACK_REFERENCE_PATH);
	if (reference_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(reference_root->find_child("Skeleton3D", true, false));
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config("mixamorig_", p_target_humanoid_map);
	const Ref<Animation> forward_crouch = p_lib->get_animation(StringName("unarmed_crouch_walk"));
	const Ref<Animation> forward_walk = p_lib->get_animation(StringName("unarmed_walk"));

	for (const NamedClip &clip : CROUCH_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_crouch, true, p_target_humanoid_map, true);
	}
	for (const NamedClip &clip : STAND_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, true);
	}
	for (const NamedClip &clip : TURN_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, false);
	}
	for (const NamedClip &clip : STOP_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, false);
	}
	if (p_lib->has_animation(StringName("unarmed_walk")) && p_lib->has_animation(StringName("unarmed_walk_left"))) {
		const Ref<Animation> fwd = p_lib->get_animation(StringName("unarmed_walk"));
		const Ref<Animation> left = p_lib->get_animation(StringName("unarmed_walk_left"));
		const Ref<Animation> right = p_lib->get_animation(StringName("unarmed_walk_right"));
		p_lib->add_animation(StringName("unarmed_walk_fwd_left"), blend_animations(fwd, left, 0.38));
		p_lib->add_animation(StringName("unarmed_walk_fwd_right"), blend_animations(fwd, right, 0.38));
	}
	memdelete(reference_root);
}

void PlayerDirectionalLocomotionLibrary::_retarget_action_clip(const Ref<AnimationLibrary> &p_lib, const StringName &p_gameplay_name,
		const String &p_source_path, Skeleton3D *p_source_skeleton, Skeleton3D *p_target_skeleton,
		const Ref<HumanoidBoneMapConfig> &p_default_config, const Ref<Animation> &p_forward_reference,
		bool p_align_facing, const Dictionary &p_target_humanoid_map, bool p_is_looping) {
	Node *clip_root = instantiate_scene(p_source_path);
	if (clip_root == nullptr) {
		return;
	}
	AnimationPlayer *clip_player = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
	Skeleton3D *clip_skel = Object::cast_to<Skeleton3D>(clip_root->find_child("Skeleton3D", true, false));
	if (clip_skel == nullptr) {
		clip_skel = p_source_skeleton;
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(clip_skel);
	Ref<HumanoidBoneMapConfig> config = p_default_config;
	if (prefix.get_type() != Variant::NIL && str(prefix) != "mixamorig_") {
		config = UniversalAnimationPools::mixamo_to_target_map_config(str(prefix), p_target_humanoid_map);
	}
	if (clip_player != nullptr && !clip_player->get_animation_list().is_empty()) {
		const StringName anim_name = clip_player->has_animation(StringName("mixamo_com")) ? StringName("mixamo_com") : StringName(clip_player->get_animation_list()[0]);
		const Ref<Animation> source = clip_player->get_animation(anim_name);
		const Ref<Animation> animation = HumanoidRetargeter::retarget_clip(clip_skel, source, p_target_skeleton, config, p_is_looping, false);
		animation->set_loop_mode(p_is_looping ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		HumanoidRetargeter::make_clip_in_place(animation);
		if (p_align_facing) {
			HumanoidRetargeter::align_clip_facing(animation, p_forward_reference, p_target_skeleton);
		}
		p_lib->add_animation(p_gameplay_name, animation);
	}
	memdelete(clip_root);
}

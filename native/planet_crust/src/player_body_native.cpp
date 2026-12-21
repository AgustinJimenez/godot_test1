#include "player_body_native.h"
#include "rig_map_native.h"
#include "gvhmr_pack_native.h"
#include "human_avatar_native.h"
#include "character_catalog_native.h"
#include "player_idle_motion_native.h"
#include "player_modifiers_native.h"
#include "player_pose_native.h"
#include "player_slope_clips_native.h"
#include "player_cosmetics_native.h"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "foot_ik_v2_install_native.h"
#include "hand_hold_ik_native.h"
#include "player_locomotion_transition_native.h"
#include "player_stair_clips_native.h"
#include "player_temp_walk_native.h"

using namespace godot;

namespace {

const char *CLIP_DIR = "res://assets/models/pistol_starter/Animation/In-Place/";
const char *SKIN_TEXTURE = "res://assets/models/pistol_starter/MotusMan/sourceimages/MCG_diff.jpg";
const char *MOTUSMAN_MODEL_DIR = "res://assets/models/pistol_starter/";
const char *FLASHLIGHT_MODEL_PATH = "res://assets/models/flashlight/flashlight.glb";
const char *FLASHLIGHT_GRIP_POSE_PATH = "res://actors/player/flashlight_grip_pose.json";
const char *DEFAULT_CHARACTER_PATH = "res://assets/models/pistol_starter/Animation/In-Place/W1_Stand_Aim_Idle_IPC.fbx";
const double FLASHLIGHT_MODEL_SCALE = 0.12;
const char *UAL_PATH = "res://assets/models/universal_animation_library/UAL1_Standard.glb";
const char *UAL2_PATH = "res://assets/models/universal_animation_library_2/UAL2_Standard.glb";


struct ClipName {
	const char *gameplay;
	const char *source;
};

const ClipName CLIPS[6] = {
	{ "relaxed_idle", "W1_Stand_Relaxed_Idle_IPC" },
	{ "aim_idle", "W1_Stand_Aim_Idle_IPC" },
	{ "walk", "W1_Walk_Aim_F_Loop_IPC" },
	{ "jog", "W1_Jog_Aim_F_Loop_IPC" },
	{ "crouch_idle", "W1_Crouch_Aim_Idle_IPC" },
	{ "crouch_walk", "W1_CrouchWalk_Aim_F_Loop_IPC" },
};
const ClipName UAL_GAMEPLAY_CLIPS[14] = {
	{ "unarmed_idle", "Idle" },
	{ "unarmed_walk", "Walk" },
	{ "unarmed_sprint", "Sprint" },
	{ "unarmed_crouch_idle", "Crouch_Idle" },
	{ "unarmed_crouch_walk", "Crouch_Fwd" },
	{ "unarmed_jump_start", "Jump_Start" },
	{ "unarmed_jump", "Jump" },
	{ "unarmed_jump_land", "Jump_Land" },
	{ "unarmed_roll", "Roll" },
	{ "unarmed_punch_jab", "Punch_Jab" },
	{ "unarmed_punch_cross", "Punch_Cross" },
	{ "weapon_sword_attack", "Sword_Attack" },
	{ "unarmed_interact", "Interact" },
	{ "unarmed_pickup", "PickUp_Table" },
};
const ClipName UAL2_GAMEPLAY_CLIPS[1] = { { "unarmed_torch_idle", "Idle_Lantern" } };
const char *UAL_LOOPING_GAMEPLAY_CLIPS[7] = {
	"unarmed_idle", "unarmed_walk", "unarmed_sprint", "unarmed_crouch_idle", "unarmed_crouch_walk", "unarmed_jump", "unarmed_torch_idle"
};
// extra clips whose horizontal hips travel is taken out when they are loaded (see ensure_clip)
const char *IN_PLACE_EXTRA_CLIPS[2] = { "OverhandThrow", "Melee_Hook" };
const char *UAL_EXTRA_CLIPS[42] = {
	"A_TPose", "Idle", "Idle_Talking", "Idle_Torch", "Walk_Formal", "Jog_Fwd", "Sprint",
	"Crouch_Idle", "Crouch_Fwd", "Jump", "Jump_Start", "Jump_Land", "Roll",
	"Pistol_Idle", "Pistol_Aim_Down", "Pistol_Aim_Neutral", "Pistol_Aim_Up",
	"Pistol_Reload", "Pistol_Shoot", "Punch_Jab", "Punch_Cross", "Hit_Chest", "Hit_Head",
	"Sword_Idle", "Sword_Attack", "Spell_Simple_Idle", "Spell_Simple_Enter",
	"Spell_Simple_Exit", "Spell_Simple_Shoot", "Interact", "PickUp_Table", "Push",
	"Fixing_Kneeling", "Sitting_Enter", "Sitting_Idle", "Sitting_Talking", "Sitting_Exit",
	"Driving", "Swim_Idle", "Swim_Fwd", "Dance", "Death01"
};
const char *UAL2_EXTRA_CLIPS[42] = {
	"Chest_Open", "ClimbUp_1m", "Consume", "Farm_Harvest", "Farm_PlantSeed",
	"Farm_Watering", "Hit_Knockback", "Idle_FoldArms", "Idle_Lantern", "Idle_No",
	"Idle_Rail", "Idle_Rail_Call", "Idle_Shield", "Idle_Shield_Break",
	"Idle_TalkingPhone", "LayToIdle", "Melee_Hook", "Melee_Hook_Rec",
	"NinjaJump_Idle", "NinjaJump_Land", "NinjaJump_Start", "OverhandThrow",
	"Shield_Dash", "Shield_OneShot", "Slide", "Slide_Exit", "Slide_Start",
	"Sword_Block", "Sword_Dash", "Sword_Heavy_Combo", "Sword_Regular_A",
	"Sword_Regular_A_Rec", "Sword_Regular_B", "Sword_Regular_B_Rec",
	"Sword_Regular_C", "Sword_Regular_Combo", "TreeChopping", "Walk_Carry", "Yes",
	"Zombie_Idle", "Zombie_Scratch", "Zombie_Walk_Fwd"
};

template <size_t N>
bool in_list(const char *const (&p_list)[N], const String &p_name) {
	for (size_t i = 0; i < N; i++) {
		if (p_name == p_list[i]) {
			return true;
		}
	}
	return false;
}

// Unreal Mannequin bone names, not Mixamo's: an explicit table (source role -> canonical role).
const char *BONE_PAIRS[][2] = {
	{ "pelvis", "Hips" }, { "spine_01", "Spine" }, { "spine_02", "Spine1" }, { "spine_03", "Spine2" }, { "neck_01", "Neck" }, { "Head", "Head" },
	{ "clavicle_r", "RightShoulder" }, { "upperarm_r", "RightArm" }, { "lowerarm_r", "RightForeArm" }, { "hand_r", "RightHand" },
	{ "index_01_r", "RightHandIndex1" }, { "index_02_r", "RightHandIndex2" }, { "index_03_r", "RightHandIndex3" }, { "index_04_leaf_r", "RightHandIndex4" },
	{ "middle_01_r", "RightHandMiddle1" }, { "middle_02_r", "RightHandMiddle2" }, { "middle_03_r", "RightHandMiddle3" }, { "middle_04_leaf_r", "RightHandMiddle4" },
	{ "pinky_01_r", "RightHandPinky1" }, { "pinky_02_r", "RightHandPinky2" }, { "pinky_03_r", "RightHandPinky3" }, { "pinky_04_leaf_r", "RightHandPinky4" },
	{ "ring_01_r", "RightHandRing1" }, { "ring_02_r", "RightHandRing2" }, { "ring_03_r", "RightHandRing3" }, { "ring_04_leaf_r", "RightHandRing4" },
	{ "thumb_01_r", "RightHandThumb1" }, { "thumb_02_r", "RightHandThumb2" }, { "thumb_03_r", "RightHandThumb3" }, { "thumb_04_leaf_r", "RightHandThumb4" },
	{ "clavicle_l", "LeftShoulder" }, { "upperarm_l", "LeftArm" }, { "lowerarm_l", "LeftForeArm" }, { "hand_l", "LeftHand" },
	{ "index_01_l", "LeftHandIndex1" }, { "index_02_l", "LeftHandIndex2" }, { "index_03_l", "LeftHandIndex3" }, { "index_04_leaf_l", "LeftHandIndex4" },
	{ "middle_01_l", "LeftHandMiddle1" }, { "middle_02_l", "LeftHandMiddle2" }, { "middle_03_l", "LeftHandMiddle3" }, { "middle_04_leaf_l", "LeftHandMiddle4" },
	{ "pinky_01_l", "LeftHandPinky1" }, { "pinky_02_l", "LeftHandPinky2" }, { "pinky_03_l", "LeftHandPinky3" }, { "pinky_04_leaf_l", "LeftHandPinky4" },
	{ "ring_01_l", "LeftHandRing1" }, { "ring_02_l", "LeftHandRing2" }, { "ring_03_l", "LeftHandRing3" }, { "ring_04_leaf_l", "LeftHandRing4" },
	{ "thumb_01_l", "LeftHandThumb1" }, { "thumb_02_l", "LeftHandThumb2" }, { "thumb_03_l", "LeftHandThumb3" }, { "thumb_04_leaf_l", "LeftHandThumb4" },
	{ "thigh_r", "RightUpLeg" }, { "calf_r", "RightLeg" }, { "foot_r", "RightFoot" }, { "ball_r", "RightToeBase" },
	{ "thigh_l", "LeftUpLeg" }, { "calf_l", "LeftLeg" }, { "foot_l", "LeftFoot" }, { "ball_l", "LeftToeBase" },
};

bool &share_flag() {
	static bool value = false;
	return value;
}

// (heap, created on first use: a Godot object in a plain static would be destroyed after the engine is gone)
Dictionary &shared_libs() {
	static Dictionary *libs = new Dictionary();
	return *libs;
}

Variant script_new(const char *p_path) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	return script.is_valid() ? script->call("new") : Variant();
}

Ref<Resource> script_of(const char *p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}

Variant script_call(const char *p_path, const StringName &p_method, const Array &p_args = Array()) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	return script.is_valid() ? script->callv(p_method, p_args) : Variant();
}

Array args(const Variant &p_a = Variant(), const Variant &p_b = Variant(), const Variant &p_c = Variant(), const Variant &p_d = Variant(),
		const Variant &p_e = Variant(), const Variant &p_f = Variant(), const Variant &p_g = Variant(), const Variant &p_h = Variant(), int p_count = 8) {
	Array a;
	const Variant *all[8] = { &p_a, &p_b, &p_c, &p_d, &p_e, &p_f, &p_g, &p_h };
	for (int i = 0; i < p_count; i++) {
		a.append(*all[i]);
	}
	return a;
}

Object *as_object(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	// by id: converting a Variant that holds a freed object straight to a pointer crashes
	return ObjectDB::get_instance((uint64_t)p_value.operator ObjectID());
}

double to_rad(double p_deg) {
	return p_deg * 3.14159265358979323846 / 180.0;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// binding

void PlayerBody::_bind_methods() {
	ADD_SIGNAL(MethodInfo("action_finished", PropertyInfo(Variant::STRING_NAME, "animation_name")));
	ADD_SIGNAL(MethodInfo("action_contact", PropertyInfo(Variant::STRING_NAME, "animation_name")));
	ADD_SIGNAL(MethodInfo("character_changed"));

#define PB_BIND(N, T, V)                                                                                         \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &PlayerBody::set_##N);                                    \
	ClassDB::bind_method(D_METHOD("get_" #N), &PlayerBody::get_##N);                                             \
	ADD_PROPERTY(PropertyInfo(V, #N, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_" #N, "get_" #N);
	PB_PLAIN_PROPS(PB_BIND)
#undef PB_BIND
	// the exported ones
	ClassDB::bind_method(D_METHOD("set_character_scene", "value"), &PlayerBody::set_character_scene);
	ClassDB::bind_method(D_METHOD("get_character_scene"), &PlayerBody::get_character_scene);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "character_scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_character_scene", "get_character_scene");
	ClassDB::bind_method(D_METHOD("set_simulate_avatar_cloth", "value"), &PlayerBody::set_simulate_avatar_cloth);
	ClassDB::bind_method(D_METHOD("get_simulate_avatar_cloth"), &PlayerBody::get_simulate_avatar_cloth);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "simulate_avatar_cloth"), "set_simulate_avatar_cloth", "get_simulate_avatar_cloth");
	ClassDB::bind_method(D_METHOD("set_stair_cadence_match", "value"), &PlayerBody::set_stair_cadence_match);
	ClassDB::bind_method(D_METHOD("get_stair_cadence_match"), &PlayerBody::get_stair_cadence_match);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stair_cadence_match", PROPERTY_HINT_RANGE, "0,1,0.05"), "set_stair_cadence_match", "get_stair_cadence_match");

	ClassDB::bind_method(D_METHOD("set_generated_idle_enabled", "value"), &PlayerBody::set_generated_idle_enabled);
	ClassDB::bind_method(D_METHOD("get_generated_idle_enabled"), &PlayerBody::get_generated_idle_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "generated_idle_enabled"), "set_generated_idle_enabled", "get_generated_idle_enabled");
	ClassDB::bind_method(D_METHOD("set_climb_exit_blend_until_msec", "value"), &PlayerBody::set_climb_exit_blend_until_msec);
	ClassDB::bind_method(D_METHOD("get_climb_exit_blend_until_msec"), &PlayerBody::get_climb_exit_blend_until_msec);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "climb_exit_blend_until_msec"), "set_climb_exit_blend_until_msec", "get_climb_exit_blend_until_msec");

	ClassDB::bind_static_method("PlayerBody", D_METHOD("bone_map"), &PlayerBody::bone_map);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("ual_path"), &PlayerBody::ual_path);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("max_bend_up_deg"), &PlayerBody::max_bend_up_deg);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("max_bend_down_deg"), &PlayerBody::max_bend_down_deg);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("set_share_clips", "share"), &PlayerBody::set_share_clips);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("get_share_clips"), &PlayerBody::get_share_clips);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("_detect_target_humanoid_map", "target_skeleton", "model_path"), &PlayerBody::_detect_target_humanoid_map);
	ClassDB::bind_static_method("PlayerBody", D_METHOD("_arms_over", "base", "arms"), &PlayerBody::_arms_over);

	ClassDB::bind_method(D_METHOD("swap_character", "new_character_scene", "new_avatar"), &PlayerBody::swap_character, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("resolve_bone_name", "role"), &PlayerBody::resolve_bone_name);
	ClassDB::bind_method(D_METHOD("set_skeleton_visible", "enabled"), &PlayerBody::set_skeleton_visible);
	ClassDB::bind_method(D_METHOD("clamp_head_pitch", "p"), &PlayerBody::clamp_head_pitch);
	ClassDB::bind_method(D_METHOD("get_visual_bone_global_pose", "bone_idx"), &PlayerBody::get_visual_bone_global_pose);
	ClassDB::bind_method(D_METHOD("update_motion", "crouched", "armed", "ground_speed", "sprinting", "on_floor", "vertical_velocity", "delta", "torch_enabled", "movement_input", "preserve_ground_pose_in_fall"),
			&PlayerBody::update_motion, DEFVAL(Vector2()), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("slope_ends_sprint"), &PlayerBody::slope_ends_sprint);
	ClassDB::bind_method(D_METHOD("slope_strafe_cap"), &PlayerBody::slope_strafe_cap);
	ClassDB::bind_method(D_METHOD("slope_pace_cap"), &PlayerBody::slope_pace_cap);
	ClassDB::bind_method(D_METHOD("set_held_flashlight_visible", "enabled"), &PlayerBody::set_held_flashlight_visible);
	ClassDB::bind_method(D_METHOD("set_equipped_item", "item"), &PlayerBody::set_equipped_item);
	ClassDB::bind_method(D_METHOD("held_model_in_hand", "item"), &PlayerBody::held_model_in_hand);
	ClassDB::bind_method(D_METHOD("play_action_animation", "animation_name", "speed", "blend_time", "contact_ratio"), &PlayerBody::play_action_animation, DEFVAL(1.0), DEFVAL(0.12), DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("is_action_active"), &PlayerBody::is_action_active);
	ClassDB::bind_method(D_METHOD("get_animation_groups"), &PlayerBody::get_animation_groups);
	ClassDB::bind_method(D_METHOD("get_animation_source_clip", "anim_name"), &PlayerBody::get_animation_source_clip);
	ClassDB::bind_method(D_METHOD("get_animation_source_pack", "anim_name"), &PlayerBody::get_animation_source_pack);
	ClassDB::bind_method(D_METHOD("ensure_clip", "anim_name"), &PlayerBody::ensure_clip);
	ClassDB::bind_method(D_METHOD("play_debug_anim", "anim_name", "blend_time"), &PlayerBody::play_debug_anim, DEFVAL(0.2));
	ClassDB::bind_method(D_METHOD("stop_turn_action"), &PlayerBody::stop_turn_action);
	ClassDB::bind_method(D_METHOD("stop_action", "animation_name"), &PlayerBody::stop_action);

	ClassDB::bind_method(D_METHOD("_cloth_pose_taps_last"), &PlayerBody::_cloth_pose_taps_last);
	ClassDB::bind_method(D_METHOD("_is_arm_track", "path"), &PlayerBody::_is_arm_track);
	ClassDB::bind_method(D_METHOD("_on_animation_finished", "animation_name"), &PlayerBody::_on_animation_finished);
	ClassDB::bind_method(D_METHOD("_retarget_clip", "fbx_path", "anim_name", "held_pose", "force_loop"), &PlayerBody::_retarget_clip, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("_setup_generated_idle"), &PlayerBody::_setup_generated_idle);
	ClassDB::bind_method(D_METHOD("_play_motion", "target", "blend_time", "speed"), &PlayerBody::_play_motion, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("_motion_matching_release"), &PlayerBody::_motion_matching_release);

}

PlayerBody::PlayerBody() {
}

// ---------------------------------------------------------------------------------------------------------
// statics

Dictionary PlayerBody::bone_map() {
	Dictionary result;
	for (const auto &pair : BONE_PAIRS) {
		result[StringName(pair[0])] = StringName(pair[1]);
	}
	return result;
}

String PlayerBody::ual_path() {
	return UAL_PATH;
}

void PlayerBody::set_share_clips(bool p_share) {
	share_flag() = p_share;
}

bool PlayerBody::get_share_clips() {
	return share_flag();
}

bool PlayerBody::_is_arm_track(const NodePath &p_path) const {
	const String bone = String(p_path.get_subname(0));
	return bone.contains("Shoulder") || bone.contains("Arm") || bone.contains("Hand");
}

Ref<Animation> PlayerBody::_arms_over(const Ref<Animation> &p_base, const Ref<Animation> &p_arms) {
	Ref<Animation> result = p_base->duplicate();
	const auto is_arm = [](const NodePath &p_path) {
		const String bone = String(p_path.get_subname(0));
		return bone.contains("Shoulder") || bone.contains("Arm") || bone.contains("Hand");
	};
	for (int track = result->get_track_count() - 1; track >= 0; track--) {
		if (is_arm(result->track_get_path(track))) {
			result->remove_track(track);
		}
	}
	for (int track = 0; track < p_arms->get_track_count(); track++) {
		if (is_arm(p_arms->track_get_path(track))) {
			p_arms->copy_track(track, result);
		}
	}
	return result;
}

// Detects target_skeleton's own bone-naming convention and returns its role -> real bone name table. A catalog
// manifest's curated humanoid_map wins; otherwise it is detected from the skeleton.
Dictionary PlayerBody::_detect_target_humanoid_map(Skeleton3D *p_target_skeleton, const String &p_model_path) {
	const Dictionary catalog = CharacterCatalog::list_all();
	const Array values = catalog.values();
	for (int i = 0; i < values.size(); i++) {
		const Dictionary info = values[i];
		if (String(info.get("model_path", "")) == p_model_path) {
			const Dictionary humanoid_map = info.get("humanoid_map", Dictionary());
			if (!humanoid_map.is_empty()) {
				return humanoid_map;
			}
		}
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(p_target_skeleton);
	if (prefix.get_type() == Variant::NIL || String(prefix) == "B-") {
		return HumanoidRigMap::auto_map(p_target_skeleton);
	}
	return HumanoidRigMap::full_map_from_prefix(p_target_skeleton, prefix);
}

StringName PlayerBody::resolve_bone_name(const StringName &p_role) const {
	return StringName(String(_target_humanoid_map.get(p_role, p_role)));
}

void PlayerBody::set_generated_idle_enabled(bool p_value) {
	generated_idle_enabled = p_value;
	if (p_value) {
		_setup_generated_idle();
	}
}

void PlayerBody::set_climb_exit_blend_until_msec(int64_t p_value) {
	climb_exit_blend_until_msec = p_value;
	climb_exit_blend_time = CLIMB_EXIT_BLEND;
}

double PlayerBody::clamp_head_pitch(double p_pitch) const {
	return Math::clamp(p_pitch, -to_rad(MAX_BEND_DOWN_DEG), to_rad(MAX_BEND_UP_DEG));
}

Transform3D PlayerBody::get_visual_bone_global_pose(int p_bone_idx) const {
	if (_look_pose_modifier != nullptr) {
		return _look_pose_modifier->call("get_adjusted_global_pose", p_bone_idx);
	}
	return skeleton->get_bone_global_pose(p_bone_idx);
}

// ---------------------------------------------------------------------------------------------------------
// character scene

void PlayerBody::_ready() {
	if (character_scene.is_null()) {
		character_scene = ResourceLoader::get_singleton()->load(DEFAULT_CHARACTER_PATH);
	}
	_apply_stored_profile_character();
	_setup_character_scene();
	_build_character_visuals();
	Node *parent = get_parent();
	if (PlayerMotionMatching::wanted() && parent != nullptr && parent->has_method("look_basis")) { // (the player's body only, not the dummies')
		Ref<PlayerMotionMatching> matching;
		matching.instantiate();
		_motion_matching = matching;
		if (Object *mm = as_object(_motion_matching)) {
			mm->call("setup", this, _target_humanoid_map);
		}
	}
	call_deferred("_cloth_pose_taps_last");
}

void PlayerBody::_motion_matching_release() {
	if (Object *mm = as_object(_motion_matching)) {
		mm->call("_release");
	}
}

// The cloth solvers of the saved human read the skeleton's final pose through a tap that has to be the LAST modifier.
void PlayerBody::_cloth_pose_taps_last() {
	if (character == nullptr || !character->has_meta("human_cloth_solvers")) {
		return;
	}
	const Array solvers = character->get_meta("human_cloth_solvers");
	for (int i = 0; i < solvers.size(); i++) {
		Object *solver = as_object(solvers[i]);
		if (solver == nullptr) {
			continue;
		}
		Object *tap = as_object(solver->call("get_pose_tap"));
		if (tap != nullptr) {
			tap->call("move_last");
		}
	}
}

Dictionary PlayerBody::_stored_profile_info() const {
	Node *profile = get_tree()->get_root()->get_node_or_null("PlayerProfile");
	if (profile == nullptr) {
		return Dictionary();
	}
	const Dictionary all = CharacterCatalog::list_all();
	return all.get(profile->get("character_kind"), Dictionary());
}

void PlayerBody::_apply_stored_profile_character() {
	if (!OS::get_singleton()->get_environment("PLAYER_STOCK_CHARACTER").is_empty()) {
		return; // (the checks' own character: the results must not depend on the character saved on this machine)
	}
	Node *profile = get_tree()->get_root()->get_node_or_null("PlayerProfile");
	if (profile == nullptr) {
		return;
	}
	const String human_character = profile->get("human_character");
	if (!human_character.is_empty()) {
		// the character saved by the parametric human editor (task 106)
		_avatar = HumanAvatar::build_saved(human_character, "user://characters", simulate_avatar_cloth, true);
		if (_avatar != nullptr) {
			return;
		}
		UtilityFunctions::push_warning(String("PlayerBody: the saved character '") + human_character + String("' could not be loaded; the default character instead"));
	}
	if (!(bool)profile->get("has_profile")) {
		return;
	}
	const String model_path = _stored_profile_info().get("model_path", "");
	if (model_path.is_empty()) {
		return;
	}
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(model_path);
	if (scene.is_valid()) {
		character_scene = scene;
	}
}

void PlayerBody::_apply_stored_profile_cosmetics() {
	if (_character_is_avatar) {
		return;
	}
	const Dictionary info = _stored_profile_info();
	if (String(info.get("model_path", "")) != character_scene->get_path()) {
		return;
	}
	Node *profile = get_tree()->get_root()->get_node_or_null("PlayerProfile");
	if (profile == nullptr) {
		return;
	}
	PlayerBodyCosmetics::apply_skin_tone(character, (String)profile->get("character_kind"), (String)profile->get("skin_tone"));
	PlayerBodyCosmetics::apply_eye_color(character, (String)profile->get("character_kind"), (String)profile->get("eye_color_id"));
	_cosmetic_attachments = PlayerBodyCosmetics::apply_head_attachments(skeleton, resolve_bone_name("Head"), (String)profile->get("character_kind"), (String)profile->get("hairstyle_id"),
			(String)profile->get("facial_hair_id"), (String)profile->get("eyebrows_id"), (String)profile->get("hair_color_id"), _cosmetic_attachments);
}

// Instantiates character_scene and finds its Skeleton3D / AnimationPlayer / mesh generically.
void PlayerBody::_setup_character_scene() {
	// a character built in code (the editor's saved human, HumanAvatar, task 106) instead of a scene file
	_character_is_avatar = _avatar != nullptr;
	character = _avatar != nullptr ? _avatar : Object::cast_to<Node3D>(character_scene->instantiate());
	_avatar = nullptr;
	character->set_name("Character");
	add_child(character);
	skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	anim_player = Object::cast_to<AnimationPlayer>(character->find_child("AnimationPlayer", true, false));
	if (anim_player == nullptr) {
		anim_player = memnew(AnimationPlayer);
		anim_player->set_name("AnimationPlayer");
		character->add_child(anim_player);
	}
	// "Skeleton3D:bone" tracks resolve via root_node; Blender's Armature wrapper nests it deeper.
	anim_player->set_root_node(anim_player->get_path_to(skeleton->get_parent()));
	const TypedArray<Node> meshes = character->find_children("*", "MeshInstance3D", true, false);
	mesh = meshes.is_empty() ? nullptr : Object::cast_to<MeshInstance3D>((Object *)meshes[0]);
	_target_humanoid_map = _detect_target_humanoid_map(skeleton, _character_is_avatar ? String("") : character_scene->get_path());
	_retarget_config = HumanoidRetargeter::build_bone_map_config(bone_map(), _target_humanoid_map);
}

// Rebuilds everything _ready() built around the skeleton: material, the look / hand-grip / foot-IK / balance
// modifiers, the held flashlight attachment, and the full retargeted "moves" library.
void PlayerBody::_build_character_visuals() {
	// Lets the debug menu's animation preview keep looping while the pause menu has the rest of the game frozen.
	anim_player->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	anim_player->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_PHYSICS);
	_apply_skin_texture_fallback();
	_look_pose_modifier = memnew(PlayerLookPoseModifier);
	if (_look_pose_modifier != nullptr) {
		Object::cast_to<Node>(_look_pose_modifier)->set_name("LookPoseModifier");
		_look_pose_modifier->set("player_body", this);
		skeleton->add_child(Object::cast_to<Node>(_look_pose_modifier));
	}
	skeleton->set_modifier_callback_mode_process(Skeleton3D::MODIFIER_CALLBACK_MODE_PROCESS_PHYSICS);
	_foot_ik = FootIKV2InstallNative::install(this, skeleton); // the foot IK: last, so it corrects the pose every other modifier made
	_foot_ik_pelvis_drop = _foot_ik->moving_pelvis_drop;
	_foot_ik_ground_filter = _foot_ik->ground_filter;
	_foot_ik_pelvis_rate = _foot_ik->moving_pelvis_rate;
	_foot_ik->foot_lock = true; // a resting foot stays planted while the body turns, and steps once the twist is too far
	_setup_held_flashlight();

	// The clips of a character are the same for every body of it: a lab that builds many dummies (`share_clips`) builds them once and shares the library (read only).
	Ref<AnimationLibrary> lib;
	String lib_key;
	if (share_flag()) {
		Node *profile = get_tree()->get_root()->get_node_or_null("PlayerProfile");
		const String human = profile != nullptr ? String(profile->get("human_character")) : String("");
		lib_key = human + String("|") + String::num_int64(skeleton->get_bone_count()) + String("|") + String(Variant(skeleton->get_bone_global_rest(skeleton->get_bone_count() / 2)));
		lib = shared_libs().get(lib_key, Variant());
	}
	const bool fresh = lib.is_null();
	if (fresh) {
		lib.instantiate();
		for (const ClipName &clip : CLIPS) {
			Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(String(CLIP_DIR) + String(clip.source) + String(".fbx"));
			Node *clip_root = scene->instantiate();
			AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
			Ref<Animation> anim = clip_ap->get_animation(clip.source)->duplicate();
			anim->set_loop_mode(Animation::LOOP_LINEAR);
			lib->add_animation(clip.gameplay, anim);
			memdelete(clip_root);
		}
		_held_pose = lib->get_animation("relaxed_idle");
		for (const ClipName &clip : UAL_GAMEPLAY_CLIPS) {
			Ref<Animation> retargeted = _retarget_clip(UAL_PATH, clip.source, _held_pose, in_list(UAL_LOOPING_GAMEPLAY_CLIPS, clip.gameplay));
			if (String(clip.gameplay) == "unarmed_idle") {
				HumanoidRetargeter::smooth_idle_leg_loop(retargeted, _target_humanoid_map);
			}
			lib->add_animation(clip.gameplay, retargeted);
		}
		for (const ClipName &clip : UAL2_GAMEPLAY_CLIPS) {
			lib->add_animation(clip.gameplay, _retarget_clip(UAL2_PATH, clip.source, _held_pose, in_list(UAL_LOOPING_GAMEPLAY_CLIPS, clip.gameplay)));
		}
	} else {
		_held_pose = lib->get_animation("relaxed_idle");
	}
	if (lib->has_animation("unarmed_torch_idle")) {
		// while the body plays another clip (walking, running, crouching, falling) the torch arm is held in the torch idle's pose
		_torch_arm_modifier = PlayerTorchArmModifier::from_clips(skeleton, lib->get_animation("unarmed_idle"), lib->get_animation("unarmed_torch_idle"), Callable(this, "_is_arm_track"));
		if (_torch_arm_modifier != nullptr) {
			skeleton->add_child(Object::cast_to<Node>(_torch_arm_modifier));
			skeleton->move_child(Object::cast_to<Node>(_torch_arm_modifier), 0); // (first: right after the animation, before the look and the foot IK)
		}
	}
	if (fresh) {
		PlayerStairClips::add_to(lib, this);
		if (OS::get_singleton()->has_environment("PLAYER_GVHMR_PACK")) { // (off by default) the clips made from generated video, as "gvhmr_<Name>"
			GvhmrPack::add_to(lib, skeleton, _target_humanoid_map);
		}
		PlayerDirectionalLocomotionLibrary::add_directional_crouch_clips(lib, skeleton, _target_humanoid_map);
		PlayerTempWalk::apply_side(lib, this); // after the strafe clips, which would overwrite it
		PlayerSlopeClips::add_to(lib, this);
	}
	if (share_flag() && fresh) {
		shared_libs()[lib_key] = lib;
	}
	_lib = lib;
	anim_player->add_animation_library("moves", lib);
	if (generated_idle_enabled) {
		_setup_generated_idle();
	}
	anim_player->connect("animation_finished", Callable(this, "_on_animation_finished"));
	if (autoplay_default_animation) {
		anim_player->play("moves/unarmed_idle");
		// Publish idle before a zero-delta refresh can cache the imported pose as IK history (025).
		anim_player->advance(0.0);
	}
	_apply_stored_profile_cosmetics();
}

// Swaps the live player's visible skin at runtime: rebuilds the character subtree, restores equipped / held attachments.
void PlayerBody::swap_character(const Ref<PackedScene> &p_scene, Node3D *p_avatar) {
	const bool previous_torch_visible = _flashlight_model != nullptr && _flashlight_model->is_visible();
	const Variant previous_item = _equipped_item;
	if (character != nullptr) {
		memdelete(character);
		character = nullptr;
	}
	// (the modifiers, attachments and models were children of the old skeleton, freed with it)
	_look_pose_modifier = nullptr;
	_hand_grip_modifier = nullptr;
	_torch_arm_modifier = nullptr;
	_skeleton_visualizer = nullptr;
	_flashlight_attachment = nullptr;
	_flashlight_model = nullptr;
	_equipped_attachment = nullptr;
	_equipped_model = nullptr;
	_foot_ik = nullptr;
	_cosmetic_attachments = Dictionary();
	character_scene = p_scene;
	_avatar = p_avatar;
	_setup_character_scene();
	_build_character_visuals();
	set_equipped_item(previous_item);
	set_held_flashlight_visible(previous_torch_visible);
	emit_signal("character_changed");
}

void PlayerBody::set_skeleton_visible(bool p_enabled) {
	if (_skeleton_visualizer == nullptr) {
		if (!p_enabled) {
			return;
		}
		_skeleton_visualizer = memnew(PlayerSkeletonDebugVisualizer);
		skeleton->add_child(Object::cast_to<Node>(_skeleton_visualizer));
	}
	if (Node3D *node = Object::cast_to<PlayerSkeletonDebugVisualizer>(_skeleton_visualizer)->get_mesh_instance()) {
		node->set_visible(p_enabled);
	}
}

// Copies a differently-rigged clip's tracks onto this skeleton through the humanoid retargeter.
Ref<Animation> PlayerBody::_retarget_clip(const String &p_path, const StringName &p_anim_name, const Ref<Animation> &p_held_pose, bool p_force_loop) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	Node *clip_root = scene->instantiate();
	AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
	Skeleton3D *src_skeleton = Object::cast_to<Skeleton3D>(clip_root->find_child("Skeleton3D", true, false));
	Ref<Animation> src;
	const TypedArray<StringName> lib_names = clip_ap->get_animation_library_list();
	for (int i = 0; i < lib_names.size(); i++) {
		Ref<AnimationLibrary> candidate = clip_ap->get_animation_library(lib_names[i]);
		if (candidate->has_animation(p_anim_name)) {
			src = candidate->get_animation(p_anim_name);
			break;
		}
	}
	Ref<Animation> anim = HumanoidRetargeter::retarget_clip(src_skeleton, src, skeleton, _retarget_config, p_force_loop);
	memdelete(clip_root);
	return anim;
}

void PlayerBody::_process(double p_delta) {
	_update_action_contact();
}

void PlayerBody::_update_action_contact() {
	if (_action_animation == StringName() || _action_contact_emitted || _action_contact_ratio < 0.0 ||
			StringName(anim_player->get_current_animation()) != _action_animation) {
		return;
	}
	Ref<Animation> animation = anim_player->get_animation(_action_animation);
	if (animation.is_null() || animation->get_length() <= 0.0) {
		return;
	}
	if (anim_player->get_current_animation_position() >= animation->get_length() * _action_contact_ratio) {
		_action_contact_emitted = true;
		emit_signal("action_contact", _action_animation);
	}
}

void PlayerBody::_setup_generated_idle() {
	if (_lib.is_null()) {
		return;
	}
	Object *existing = as_object(_idle_variation);
	if (existing != nullptr && (bool)existing->get("ready")) {
		return;
	}
	const StringName was_playing = StringName(anim_player->get_current_animation());
	anim_player->stop();
	Ref<PlayerIdleVariation> made_variation;
	made_variation.instantiate();
	_idle_variation = made_variation;
	Object *variation = as_object(_idle_variation);
	if (variation == nullptr || !(bool)variation->call("setup", _lib, skeleton, _target_humanoid_map)) {
		UtilityFunctions::push_warning("PlayerBody: the generated idle needs IdleVariationNative and the HY_Idle_Default_v2 clips");
		_idle_variation = Variant();
	}
	if (was_playing != StringName()) {
		anim_player->play(was_playing);
	}
}

void PlayerBody::_apply_skin_texture_fallback() {
	if (mesh == nullptr || _character_is_avatar) {
		return; // (a built character keeps its own skin)
	}
	Ref<BaseMaterial3D> existing = mesh->get_active_material(0);
	if (existing.is_valid() && existing->get_texture(BaseMaterial3D::TEXTURE_ALBEDO).is_valid()) {
		return;
	}
	if (!character_scene->get_path().begins_with(MOTUSMAN_MODEL_DIR)) {
		return;
	}
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, ResourceLoader::get_singleton()->load(SKIN_TEXTURE));
	material->set_roughness(0.85);
	mesh->set_material_override(material);
}

#pragma once

// Native port of tools/character_editor/humanoid_retargeter.gd (HumanoidRetargeter and its inner
// class BoneMapConfig, now HumanoidBoneMapConfig), tools/character_editor/universal_animation_pools.gd
// (UniversalAnimationPools) and actors/player/player_directional_locomotion_library.gd
// (PlayerDirectionalLocomotionLibrary). Same math, same names; the inner class became its own class
// because a GDExtension class cannot nest one.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanoidBoneMapConfig : public RefCounted {
	GDCLASS(HumanoidBoneMapConfig, RefCounted)

protected:
	static void _bind_methods();

public:
	Dictionary bone_map;
	StringName hips_source;
	StringName hips_target;
	StringName head_source;
	StringName head_target;
	StringName shoulder_l_source;
	StringName shoulder_l_target;
	StringName shoulder_r_source;
	StringName shoulder_r_target;
	Array arm_chains;

	void set_bone_map(const Dictionary &p_value) { bone_map = p_value; }
	Dictionary get_bone_map() const { return bone_map; }
	void set_hips_source(const StringName &p_value) { hips_source = p_value; }
	StringName get_hips_source() const { return hips_source; }
	void set_hips_target(const StringName &p_value) { hips_target = p_value; }
	StringName get_hips_target() const { return hips_target; }
	void set_head_source(const StringName &p_value) { head_source = p_value; }
	StringName get_head_source() const { return head_source; }
	void set_head_target(const StringName &p_value) { head_target = p_value; }
	StringName get_head_target() const { return head_target; }
	void set_shoulder_l_source(const StringName &p_value) { shoulder_l_source = p_value; }
	StringName get_shoulder_l_source() const { return shoulder_l_source; }
	void set_shoulder_l_target(const StringName &p_value) { shoulder_l_target = p_value; }
	StringName get_shoulder_l_target() const { return shoulder_l_target; }
	void set_shoulder_r_source(const StringName &p_value) { shoulder_r_source = p_value; }
	StringName get_shoulder_r_source() const { return shoulder_r_source; }
	void set_shoulder_r_target(const StringName &p_value) { shoulder_r_target = p_value; }
	StringName get_shoulder_r_target() const { return shoulder_r_target; }
	void set_arm_chains(const Array &p_value) { arm_chains = p_value; }
	Array get_arm_chains() const { return arm_chains; }
};

class HumanoidRetargeter : public RefCounted {
	GDCLASS(HumanoidRetargeter, RefCounted)

protected:
	static void _bind_methods();

public:
	static Variant detect_bone_prefix(Skeleton3D *p_skeleton);
	static Dictionary prefix_role_map(Skeleton3D *p_skeleton, const String &p_prefix);
	static Ref<HumanoidBoneMapConfig> build_bone_map_config(const Dictionary &p_source_role_map, const Dictionary &p_humanoid_map);
	static Ref<Animation> retarget_clip(Skeleton3D *p_src_skeleton, const Ref<Animation> &p_src_animation,
			Skeleton3D *p_target_skeleton, const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop = false,
			bool p_match_arm_positions = true, const Array &p_direction_chains = Array(),
			const Array &p_hip_axis = Array(), const Dictionary &p_foot_lock = Dictionary());
	static Ref<Animation> retarget_additive_clip(Skeleton3D *p_src_skeleton, const Ref<Animation> &p_src_animation,
			Skeleton3D *p_target_skeleton, const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop = false);
	static void smooth_idle_leg_loop(const Ref<Animation> &p_animation, const Dictionary &p_target_humanoid_map, double p_blend_time = 0.35);
	static void make_clip_in_place(const Ref<Animation> &p_animation);
	static void align_clip_facing(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton);
	static double horizontal_facing_delta(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton);
	static Dictionary _solve_two_bone_ik(const Vector3 &p_shoulder, double p_upper_len, double p_lower_len, const Vector3 &p_target, const Vector3 &p_pole);
	static Basis _swing_between(const Vector3 &p_from, const Vector3 &p_to);
};

class UniversalAnimationPools : public RefCounted {
	GDCLASS(UniversalAnimationPools, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary groups();
	static bool try_play(AnimationPlayer *p_player, const StringName &p_name, double p_blend_time);
	static void build_action_pack_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix);
	static void build_action_pack_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map);
	static Ref<HumanoidBoneMapConfig> mixamo_family_bone_map_config(const String &p_source_prefix, const String &p_target_prefix);
	static Ref<HumanoidBoneMapConfig> mixamo_to_target_map_config(const String &p_source_prefix, const Dictionary &p_target_map);
	static Ref<Animation> find_primary_animation(AnimationPlayer *p_player);
	static void build_human_basic_motions_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix);
	static void build_human_basic_motions_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map);
};

class PlayerDirectionalLocomotionLibrary : public RefCounted {
	GDCLASS(PlayerDirectionalLocomotionLibrary, RefCounted)

protected:
	static void _bind_methods();

public:
	static StringName walk_animation(const Vector2 &p_input);
	static StringName crouch_animation(const Vector2 &p_input);
	static void add_directional_crouch_clips(const Ref<AnimationLibrary> &p_lib, Skeleton3D *p_target_skeleton, const Dictionary &p_target_humanoid_map);
	static void _retarget_action_clip(const Ref<AnimationLibrary> &p_lib, const StringName &p_gameplay_name,
			const String &p_source_path, Skeleton3D *p_source_skeleton, Skeleton3D *p_target_skeleton,
			const Ref<HumanoidBoneMapConfig> &p_default_config, const Ref<Animation> &p_forward_reference,
			bool p_align_facing, const Dictionary &p_target_humanoid_map, bool p_is_looping = true);
};

} // namespace godot

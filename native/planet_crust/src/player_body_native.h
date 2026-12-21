#pragma once

// Native port of actors/player/player_body.gd (class PlayerBody): the first-person body, the character
// scene under the player with its retargeted "moves" clip library, the motion state machine
// (update_motion), the held items and the foot IK / look / torch / grip modifiers.
// The legacy hand / leg retarget comparison modes of the script (dead code behind
// use_humanoid_retarget) were not ported: the clips go through HumanoidRetargeter only.
// Satellite classes that are still GDScript (PlayerLookPoseModifier, PlayerHandGripModifier,
// PlayerTorchArmModifier, PlayerSkeletonDebugVisualizer, PlayerIdleVariation, PlayerSlopeClips,
// PlayerTempWalk, the motion matching) are reached through their scripts.

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include "foot_ik_modifier_native.h"
#include "humanoid_retargeter_native.h"

namespace godot {

class PlayerBody : public Node3D {
	GDCLASS(PlayerBody, Node3D)

protected:
	static void _bind_methods();

public:
	// -- constants ---------------------------------------------------------------------------------
	static constexpr double WALK_REF_SPEED = 1.6;
	static constexpr double STRAFE_REF_SPEED = 2.05;
	static constexpr double SPRINT_REF_SPEED = 5.8;
	static constexpr double CROUCH_REF_SPEED = 1.7;
	static constexpr double LOCOMOTION_BLEND_TIME = 0.18;
	static constexpr double MOVING_LANDING_BLEND_TIME = 0.22;
	static constexpr double JUMP_START_BLEND_TIME = 0.18;
	static constexpr double JUMP_PHASE_SPEED = 2.5;
	static constexpr double JUMP_LAND_BLEND_TIME = 0.25;
	static constexpr double LANDING_CUT_MIN_TIME = 0.25;
	static constexpr double SLOPE_ENTER_DEG = 10.0;
	static constexpr double SLOPE_EXIT_DEG = 7.0;
	static constexpr double STRAFE_SLOPE_PACE = 1.0;
	static constexpr double STRAFE_CAP_HOLD = 0.1;
	static constexpr double SLOPE_SMOOTHING = 4.0;
	static constexpr double SLOPE_FLAT_DEG = 4.0;
	static constexpr double SLOPE_IK_PELVIS_DROP = 0.3;
	static constexpr double SLOPE_IK_PELVIS_RATE = 1.0;
	static constexpr double SLOPE_BLEND_TIME = 0.4;
	static constexpr double SLOPE_HOLD_TIME = 0.6;
	static constexpr double FALL_LINE_SINK_DEG = 20.0;
	static constexpr double SLOPE_CLIP_ENTRY_RATE = 1.5;
	static constexpr double SLOPE_RECENT_TIME = 1.5;
	static constexpr double ROLL_IK_FADE_OUT = 0.12;
	static constexpr double ROLL_IK_FADE_IN = 0.45;
	static constexpr double MAX_BEND_DOWN_DEG = 40.0;
	static constexpr double MAX_BEND_UP_DEG = 60.0;
	static constexpr double CLIMB_EXIT_BLEND = 0.3;

	// -- state (every script member, public or not, is a property so the other scripts keep working) --
	double head_pitch = 0.0;
	double head_yaw = 0.0;
	double locomotion_torso_yaw = 0.0;
	double stair_balance_offset = 0.0;
	Ref<AnimationLibrary> _lib;
	bool generated_idle_enabled = false;
	Variant _idle_variation; // PlayerIdleVariation (GDScript RefCounted)
	Ref<Animation> _held_pose;
	Object *_look_pose_modifier = nullptr; // PlayerLookPoseModifier
	Object *_hand_grip_modifier = nullptr; // PlayerHandGripModifier
	Object *_torch_arm_modifier = nullptr; // PlayerTorchArmModifier
	Object *_skeleton_visualizer = nullptr; // PlayerSkeletonDebugVisualizer
	BoneAttachment3D *_flashlight_attachment = nullptr;
	Node3D *_flashlight_model = nullptr;
	BoneAttachment3D *_equipped_attachment = nullptr;
	bool _held_fit_pending = false;
	Node3D *_equipped_model = nullptr;
	Variant _equipped_item; // Item (a GDScript resource: held through the Variant)
	bool _airborne = false;
	bool _preserved_ground_pose_fall = false;
	double _landing_time_left = 0.0;
	double _landing_total = 0.0;
	StringName _action_animation;
	double _action_contact_ratio = -1.0;
	bool _action_contact_emitted = false;
	bool _debug_preview_active = false;
	bool _locomotion_active = false;
	double _locomotion_stop_timer = 0.0;
	Vector2 _last_movement_input;
	Vector2 _anim_input_smoothed;
	Ref<PackedScene> character_scene;
	Node3D *character = nullptr;
	AnimationPlayer *anim_player = nullptr;
	Skeleton3D *skeleton = nullptr;
	MeshInstance3D *mesh = nullptr;
	Ref<HumanoidBoneMapConfig> _retarget_config;
	Dictionary _target_humanoid_map;
	bool autoplay_default_animation = true;
	double locomotion_playback_scale = 1.0;
	double floor_slope_deg = 0.0;
	double ahead_slope_deg = 0.0;
	double floor_tilt_deg = 0.0;
	double _tilt_time = 0.0;
	double _fall_line_time = 0.0;
	double _strafe_tilt_time = 0.0;
	double _slope_tilted_time = 0.0;
	double _slope_smoothed = 0.0;
	StringName _slope_clip;
	double _slope_recent = 0.0;
	FootIKV2Modifier *_foot_ik = nullptr;
	double _foot_ik_pelvis_drop = 0.06;
	bool _foot_ik_ground_filter = true;
	double _foot_ik_fade = 1.0;
	double _foot_ik_pelvis_rate = 0.25;
	double stair_cadence_match = 0.5;
	bool simulate_avatar_cloth = true;
	Node3D *_avatar = nullptr;
	bool _character_is_avatar = false;
	Variant _motion_matching; // the pose search (GDScript RefCounted), when wanted
	Dictionary _cosmetic_attachments;
	bool _sprint_slope = false;
	int64_t climb_exit_blend_until_msec = 0;
	double climb_exit_blend_time = CLIMB_EXIT_BLEND;

	// -- property accessors: every member a script may read or write, bound by name in _bind_methods --
#define PB_PLAIN_PROPS(X) \
	X(head_pitch, double, Variant::FLOAT) \
	X(head_yaw, double, Variant::FLOAT) \
	X(locomotion_torso_yaw, double, Variant::FLOAT) \
	X(stair_balance_offset, double, Variant::FLOAT) \
	X(_lib, Ref<AnimationLibrary>, Variant::OBJECT) \
	X(_idle_variation, Variant, Variant::NIL) \
	X(_held_pose, Ref<Animation>, Variant::OBJECT) \
	X(_look_pose_modifier, Object *, Variant::OBJECT) \
	X(_hand_grip_modifier, Object *, Variant::OBJECT) \
	X(_torch_arm_modifier, Object *, Variant::OBJECT) \
	X(_skeleton_visualizer, Object *, Variant::OBJECT) \
	X(_flashlight_attachment, BoneAttachment3D *, Variant::OBJECT) \
	X(_flashlight_model, Node3D *, Variant::OBJECT) \
	X(_equipped_attachment, BoneAttachment3D *, Variant::OBJECT) \
	X(_held_fit_pending, bool, Variant::BOOL) \
	X(_equipped_model, Node3D *, Variant::OBJECT) \
	X(_equipped_item, Variant, Variant::NIL) \
	X(_airborne, bool, Variant::BOOL) \
	X(_preserved_ground_pose_fall, bool, Variant::BOOL) \
	X(_landing_time_left, double, Variant::FLOAT) \
	X(_landing_total, double, Variant::FLOAT) \
	X(_action_animation, StringName, Variant::STRING_NAME) \
	X(_action_contact_ratio, double, Variant::FLOAT) \
	X(_action_contact_emitted, bool, Variant::BOOL) \
	X(_debug_preview_active, bool, Variant::BOOL) \
	X(_locomotion_active, bool, Variant::BOOL) \
	X(_locomotion_stop_timer, double, Variant::FLOAT) \
	X(_last_movement_input, Vector2, Variant::VECTOR2) \
	X(_anim_input_smoothed, Vector2, Variant::VECTOR2) \
	X(character, Node3D *, Variant::OBJECT) \
	X(anim_player, AnimationPlayer *, Variant::OBJECT) \
	X(skeleton, Skeleton3D *, Variant::OBJECT) \
	X(mesh, MeshInstance3D *, Variant::OBJECT) \
	X(_retarget_config, Ref<HumanoidBoneMapConfig>, Variant::OBJECT) \
	X(_target_humanoid_map, Dictionary, Variant::DICTIONARY) \
	X(autoplay_default_animation, bool, Variant::BOOL) \
	X(locomotion_playback_scale, double, Variant::FLOAT) \
	X(floor_slope_deg, double, Variant::FLOAT) \
	X(ahead_slope_deg, double, Variant::FLOAT) \
	X(floor_tilt_deg, double, Variant::FLOAT) \
	X(_tilt_time, double, Variant::FLOAT) \
	X(_fall_line_time, double, Variant::FLOAT) \
	X(_strafe_tilt_time, double, Variant::FLOAT) \
	X(_slope_tilted_time, double, Variant::FLOAT) \
	X(_slope_smoothed, double, Variant::FLOAT) \
	X(_slope_clip, StringName, Variant::STRING_NAME) \
	X(_slope_recent, double, Variant::FLOAT) \
	X(_foot_ik, FootIKV2Modifier *, Variant::OBJECT) \
	X(_foot_ik_pelvis_drop, double, Variant::FLOAT) \
	X(_foot_ik_ground_filter, bool, Variant::BOOL) \
	X(_foot_ik_fade, double, Variant::FLOAT) \
	X(_foot_ik_pelvis_rate, double, Variant::FLOAT) \
	X(_avatar, Node3D *, Variant::OBJECT) \
	X(_character_is_avatar, bool, Variant::BOOL) \
	X(_motion_matching, Variant, Variant::NIL) \
	X(_cosmetic_attachments, Dictionary, Variant::DICTIONARY) \
	X(_sprint_slope, bool, Variant::BOOL) \
	X(climb_exit_blend_time, double, Variant::FLOAT)
#define PB_ACCESSOR(N, T, V) \
	void set_##N(T p_v) { N = p_v; } \
	T get_##N() const { return N; }
	PB_PLAIN_PROPS(PB_ACCESSOR)
	// (the exported ones)
	void set_character_scene(Ref<PackedScene> p_v) { character_scene = p_v; }
	Ref<PackedScene> get_character_scene() const { return character_scene; }
	void set_simulate_avatar_cloth(bool p_v) { simulate_avatar_cloth = p_v; }
	bool get_simulate_avatar_cloth() const { return simulate_avatar_cloth; }
	void set_stair_cadence_match(double p_v) { stair_cadence_match = p_v; }
	double get_stair_cadence_match() const { return stair_cadence_match; }

	// -- property accessors (generated in the .cpp) ------------------------------------------------
	void set_generated_idle_enabled(bool p_value);
	bool get_generated_idle_enabled() const { return generated_idle_enabled; }
	void set_climb_exit_blend_until_msec(int64_t p_value);
	int64_t get_climb_exit_blend_until_msec() const { return climb_exit_blend_until_msec; }

	// -- node life ---------------------------------------------------------------------------------
	void _ready() override;
	void _process(double p_delta) override;

	// -- statics used from other scripts -----------------------------------------------------------
	static Dictionary bone_map();
	static String ual_path();
	static double max_bend_up_deg() { return MAX_BEND_UP_DEG; }
	static double max_bend_down_deg() { return MAX_BEND_DOWN_DEG; }
	static void set_share_clips(bool p_share);
	static bool get_share_clips();
	static Dictionary _detect_target_humanoid_map(Skeleton3D *p_target_skeleton, const String &p_model_path);
	static Ref<Animation> _arms_over(const Ref<Animation> &p_base, const Ref<Animation> &p_arms);

	// -- API ---------------------------------------------------------------------------------------
	void swap_character(const Ref<PackedScene> &p_scene, Node3D *p_avatar = nullptr);
	StringName resolve_bone_name(const StringName &p_role) const;
	void set_skeleton_visible(bool p_enabled);
	double clamp_head_pitch(double p_pitch) const;
	Transform3D get_visual_bone_global_pose(int p_bone_idx) const;
	void update_motion(bool p_crouched, bool p_armed, double p_ground_speed, bool p_sprinting, bool p_on_floor,
			double p_vertical_velocity, double p_delta, bool p_torch_enabled, const Vector2 &p_movement_input = Vector2(),
			bool p_preserve_ground_pose_in_fall = false);
	bool slope_ends_sprint();
	double slope_strafe_cap();
	double slope_pace_cap();
	void set_held_flashlight_visible(bool p_enabled);
	void set_equipped_item(const Variant &p_item);
	Transform3D held_model_in_hand(const Variant &p_item);
	bool play_action_animation(const StringName &p_name, double p_speed = 1.0, double p_blend_time = 0.12, double p_contact_ratio = -1.0);
	bool is_action_active() const;
	Dictionary get_animation_groups() const;
	StringName get_animation_source_clip(const StringName &p_name) const;
	StringName get_animation_source_pack(const StringName &p_name) const;
	bool ensure_clip(const StringName &p_name);
	void play_debug_anim(const StringName &p_name, double p_blend_time = 0.2);
	void stop_turn_action();
	void stop_action(const StringName &p_name);

	// -- internals (bound as well: scripts call a few of them) -------------------------------------
	void _setup_character_scene();
	void _cloth_pose_taps_last();
	void _apply_stored_profile_character();
	Dictionary _stored_profile_info() const;
	void _apply_stored_profile_cosmetics();
	void _build_character_visuals();
	bool _is_arm_track(const NodePath &p_path) const;
	Ref<Animation> _retarget_clip(const String &p_path, const StringName &p_anim_name, const Ref<Animation> &p_held_pose, bool p_force_loop = false);
	void _update_action_contact();
	StringName _slope_walk(const StringName &p_target, double p_delta);
	void _setup_generated_idle();
	void _play_motion(const StringName &p_target, double p_blend_time, double p_speed = 1.0);
	double _stride_phase(const String &p_from, const String &p_to) const;
	int _clip_strides(const String &p_clip) const;
	void _apply_skin_texture_fallback();
	void _setup_held_flashlight();
	Dictionary _load_flashlight_grip_pose() const;
	void _fit_palm_held_model(Object *p_item);
	void _fit_held_model(Object *p_item);
	void _on_animation_finished(const StringName &p_name);
	void _flatten_hips_travel(const Ref<Animation> &p_anim);
	void _foot_ik_follow_roll(double p_delta);
	void _motion_matching_release();

	PlayerBody();
};

} // namespace godot

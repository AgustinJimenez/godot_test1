#pragma once

// actors/player/player.gd in native code (Player): the first-person / third-person controller: mouse look, walk / sprint / crouch, stamina, jump, roll,
// the flashlight and the interaction ray, stun / stagger / ragdoll, the ledge safety, the stair step-up and the eye that rides the head bone.
// The scene's nodes it resolves are Godot's own; the game's GDScript nodes (hud, inventory, weapons, health, the ragdoll and its modifiers) are driven
// through their script API. Every member a script reads or writes by name is a bound property.

#include <godot_cpp/classes/animation_mixer.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ray_cast3d.hpp>
#include <godot_cpp/classes/shape_cast3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/spot_light3d.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>

#include <limits>

#include "player_body_native.h"
#include "player_climb_native.h"
#include "player_stair_controller_native.h"
#include "player_walk_pace_native.h"

namespace godot {

class Player : public CharacterBody3D {
	GDCLASS(Player, CharacterBody3D)

public:
	static constexpr double STAND_CAPSULE_HEIGHT = 1.8;
	static constexpr double CROUCH_CAPSULE_HEIGHT = 1.2;
	static constexpr double FOV_GIZMO_DISTANCE = 2.5;
	static constexpr double STAIR_CLIP_MAX_RATE = 1.7;
	static constexpr double STAIR_PACE_HOLD = 0.35; // (a 0.3 m tread at the stair pace takes 0.25 s, a diagonal one 0.35 s)
	static constexpr double THIRD_PERSON_ZOOM_MIN = 1.5;
	static constexpr double THIRD_PERSON_ZOOM_MAX = 8.0;
	static constexpr double THIRD_PERSON_ZOOM_STEP = 0.4;
	static constexpr double BODY_MASS = 78.0;
	static constexpr double STAGGER_MAX_SPEED = 2.6;
	static constexpr double STAGGER_FALL_SPEED = 3.8;
	static constexpr double STAGGER_TRY_SECONDS = 0.3;
	static constexpr double STUN_LIE_SECONDS = 1.0;
	static constexpr double AIRBORNE_ANIMATION_GRACE = 0.15;
	static constexpr double JUMP_VELOCITY_THRESHOLD = 0.5;
	static constexpr double NO_CROUCH_TILT_DEG = 25.0;
	static constexpr double SLIDE_ANIM_MIN_SPEED = 1.5;
	static constexpr double SLIDE_ANIM_MAX_COS = 0.0;
	static constexpr double LEDGE_FOOT_SUPPORT_MARGIN = 0.25;
	static constexpr double BODY_CATCHUP_DEG_PER_SEC = 220.0;
	static constexpr bool TURN_CLIPS_ENABLED = false;
	static constexpr double STAND_TURN_LIMIT_DEG = 100.0;
	static constexpr double STAND_TURN_TRIGGER_DEG = 55.0;
	static constexpr double STAND_TURN_DONE_DEG = 3.0;
	static constexpr double TURN_CLIP_DEG_PER_SEC = 90.0;
	static constexpr double RUN_STOP_MIN_SPEED = 4.2;
	static constexpr double RUN_STOP_DECEL = 7.0;
	static constexpr double RUN_STOP_KEY_RELEASE = 0.25;
	static constexpr double MELEE_ORIGIN_HEIGHT = 1.35;

	// the plain members: (name, C++ type, Variant type). Each gets set_X / get_X and a property of that name.
#define PLAYER_PLAIN_PROPS(X)                                       \
	X(stamina, double, Variant::FLOAT)                              \
	X(_sprint_locked, bool, Variant::BOOL)                          \
	X(_crouched, bool, Variant::BOOL)                               \
	X(item_hands, Object *, Variant::OBJECT)                        \
	X(_dead, bool, Variant::BOOL)                                   \
	X(_ragdoll, Variant, Variant::NIL)                              \
	X(_stun_left, double, Variant::FLOAT)                           \
	X(_mixers_off, bool, Variant::BOOL)                             \
	X(_ragdoll_taps_fixed, bool, Variant::BOOL)                     \
	X(_get_up, Variant, Variant::NIL)                               \
	X(_stagger_left, double, Variant::FLOAT)                        \
	X(_stagger_total, double, Variant::FLOAT)                       \
	X(_stagger_velocity, Vector3, Variant::VECTOR3)                 \
	X(_stagger_fall_seconds, double, Variant::FLOAT)                \
	X(_stagger_modifier, Variant, Variant::NIL)                     \
	X(_inertia_lean, Variant, Variant::NIL)                         \
	X(inertia_lean_enabled, bool, Variant::BOOL)                    \
	X(ragdoll_death_seconds, double, Variant::FLOAT)                \
	X(_debug_cam_active, bool, Variant::BOOL)                       \
	X(_roll_time_left, double, Variant::FLOAT)                      \
	X(_roll_cooldown_left, double, Variant::FLOAT)                  \
	X(_airborne_time, double, Variant::FLOAT)                       \
	X(_roll_direction, Vector3, Variant::VECTOR3)                   \
	X(_next_punch_is_jab, bool, Variant::BOOL)                      \
	X(_punch_cooldown_left, double, Variant::FLOAT)                 \
	X(_pending_melee_animation, StringName, Variant::STRING_NAME)   \
	X(_pending_melee_damage, double, Variant::FLOAT)                \
	X(_pending_melee_stats, Variant, Variant::NIL)                  \
	X(_pending_melee_range, double, Variant::FLOAT)                 \
	X(show_fov_gizmo, bool, Variant::BOOL)                          \
	X(free_mode_enabled, bool, Variant::BOOL)                       \
	X(flight_floor, Callable, Variant::CALLABLE)                    \
	X(free_mode_ray_distance, double, Variant::FLOAT)               \
	X(_free_mode_default_collision_layer, int64_t, Variant::INT)    \
	X(_free_mode_default_collision_mask, int64_t, Variant::INT)     \
	X(movement_input_override, Variant, Variant::NIL)               \
	X(debug_movement_input, Vector2, Variant::VECTOR2)              \
	X(_smoothed_input_dir, Vector2, Variant::VECTOR2)               \
	X(_ledge_direction_blocked, bool, Variant::BOOL)                \
	X(gameplay_action_input_enabled, bool, Variant::BOOL)           \
	X(detached_cam_active, bool, Variant::BOOL)                     \
	X(_detached_yaw, double, Variant::FLOAT)                        \
	X(_detached_pitch, double, Variant::FLOAT)                      \
	X(_head_bone_idx, int64_t, Variant::INT)                        \
	X(_eye_socket, Transform3D, Variant::TRANSFORM3D)               \
	X(_eye_marker, MeshInstance3D *, Variant::OBJECT)               \
	X(_fov_gizmo, MeshInstance3D *, Variant::OBJECT)                \
	X(_look_pitch, double, Variant::FLOAT)                          \
	X(_look_yaw, double, Variant::FLOAT)                            \
	X(equipped_item, Variant, Variant::NIL)                         \
	X(head, Node3D *, Variant::OBJECT)                              \
	X(camera, Camera3D *, Variant::OBJECT)                          \
	X(flashlight, SpotLight3D *, Variant::OBJECT)                   \
	X(interact_ray, RayCast3D *, Variant::OBJECT)                   \
	X(collision, CollisionShape3D *, Variant::OBJECT)               \
	X(uncrouch_check, ShapeCast3D *, Variant::OBJECT)               \
	X(hud, Object *, Variant::OBJECT)                               \
	X(inventory, Object *, Variant::OBJECT)                         \
	X(melee_weapon, Object *, Variant::OBJECT)                      \
	X(health, Object *, Variant::OBJECT)                            \
	X(weapon, Object *, Variant::OBJECT)                            \
	X(machine_gun, Object *, Variant::OBJECT)                       \
	X(firearms, Array, Variant::ARRAY)                              \
	X(body, PlayerBody *, Variant::OBJECT)                          \
	X(skeleton, Skeleton3D *, Variant::OBJECT)                      \
	X(third_person_arm, SpringArm3D *, Variant::OBJECT)             \
	X(debug_cam, Camera3D *, Variant::OBJECT)                       \
	X(detached_cam, Camera3D *, Variant::OBJECT)                    \
	X(_turning_in_place, bool, Variant::BOOL)                       \
	X(run_stop_enabled, bool, Variant::BOOL)                        \
	X(_run_stop_left, double, Variant::FLOAT)                       \
	X(_sprint_recent, double, Variant::FLOAT)                       \
	X(_air_fall_speed, double, Variant::FLOAT)                      \
	X(landing_rolls, int64_t, Variant::INT)                         \
	X(hard_landings, int64_t, Variant::INT)                         \
	X(_get_up_clips, Dictionary, Variant::DICTIONARY)               \
	X(_stair_controller, Ref<PlayerStairControllerNative>, Variant::OBJECT) \
	X(_walk_pace, Ref<PlayerWalkPaceNative>, Variant::OBJECT)       \
	X(_action_rng, Ref<RandomNumberGenerator>, Variant::OBJECT)     \
	X(capsule, Ref<CapsuleShape3D>, Variant::OBJECT)

	// the exported ones: (name, type, Variant type, hint, hint string)
#define PLAYER_EXPORTS(X)                                                                                        \
	X(mouse_sensitivity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                         \
	X(pitch_limit_deg, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                           \
	X(head_yaw_limit_deg, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                        \
	X(walk_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                                \
	X(sprint_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                              \
	X(crouch_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                              \
	X(acceleration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                              \
	X(jump_velocity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                             \
	X(roll_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                                \
	X(roll_duration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                             \
	X(roll_cooldown, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                             \
	X(step_height, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                               \
	X(step_rise_rate, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.5,3.0,0.1")                                \
	X(stair_hover_speed, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "1.0,30.0,0.5")                            \
	X(stair_balance_limit, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,0.05,0.005")                        \
	X(stair_balance_strength, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,0.75,0.05")                      \
	X(stair_walk_speed_scale, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.25,1.0,0.05")                      \
	X(punch_delay_min, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,3.0,0.05")                              \
	X(punch_delay_max, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,3.0,0.05")                              \
	X(ledge_safety_enabled, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")                                         \
	X(ledge_short_fall_height, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,2.0,0.05")                      \
	X(sprint_duration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                           \
	X(stamina_refill_time, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                       \
	X(sprint_recover_fraction, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                   \
	X(landing_roll_enabled, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")                                         \
	X(landing_roll_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                        \
	X(free_mode_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                           \
	X(free_mode_sprint_multiplier, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                               \
	X(free_mode_min_height, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                      \
	X(free_mode_clearance, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                       \
	X(detached_cam_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                        \
	X(detached_cam_sprint_multiplier, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                            \
	X(detached_cam_sensitivity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")                                  \
	X(third_person_start, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")

	// -- members -----------------------------------------------------------------------------------------------
	Vector3 eye_offset = Vector3(0, 0.12, -0.24);

	double mouse_sensitivity = 0.002;
	double pitch_limit_deg = 85.0;
	double head_yaw_limit_deg = 60.0;
	double walk_speed = 3.2;
	double sprint_speed = 5.8;
	double crouch_speed = 1.7;
	double acceleration = 12.0;
	double jump_velocity = 5.0;
	double roll_speed = 7.0;
	double roll_duration = 0.75;
	double roll_cooldown = 0.4;
	double step_height = 0.4;
	double step_rise_rate = 2.8;
	double stair_hover_speed = 12.0;
	double stair_balance_limit = 0.03;
	double stair_balance_strength = 0.75;
	double stair_walk_speed_scale = 0.375;
	double punch_delay_min = 0.25;
	double punch_delay_max = 0.75;
	bool ledge_safety_enabled = true;
	double ledge_short_fall_height = 1.0;
	double sprint_duration = 18.0;
	double stamina_refill_time = 9.0;
	double sprint_recover_fraction = 0.3;
	bool landing_roll_enabled = true;
	double landing_roll_speed = 7.5;
	double free_mode_speed = 111.1;
	double free_mode_sprint_multiplier = 3.0;
	double free_mode_min_height = 3.0;
	double free_mode_clearance = 50.0;
	double detached_cam_speed = 6.0;
	double detached_cam_sprint_multiplier = 3.0;
	double detached_cam_sensitivity = 0.0015;
	bool third_person_start = true;

	double stamina = 0.0;
	bool _sprint_locked = false;
	bool _crouched = false;
	Object *item_hands = nullptr;
	bool _dead = false;
	Variant _ragdoll;
	double _stun_left = 0.0;
	bool _mixers_off = false;
	bool _ragdoll_taps_fixed = false;
	Variant _get_up;
	double _stagger_left = 0.0;
	double _stagger_total = 1.0;
	Vector3 _stagger_velocity;
	double _stagger_fall_seconds = 0.0;
	Variant _stagger_modifier;
	Variant _inertia_lean;
	bool inertia_lean_enabled = true;
	double ragdoll_death_seconds = 3.0;
	Ref<PlayerClimb> climb; // (counted: the player is its only holder, and a raw pointer left it freed while in use)
	bool _debug_cam_active = false;
	double _roll_time_left = 0.0;
	double _roll_cooldown_left = 0.0;
	double _airborne_time = 0.0;
	Vector3 _roll_direction;
	bool _next_punch_is_jab = true;
	double _punch_cooldown_left = 0.0;
	Ref<RandomNumberGenerator> _action_rng;
	StringName _pending_melee_animation;
	double _pending_melee_damage = 0.0;
	Variant _pending_melee_stats;
	double _pending_melee_range = 0.0;
	bool show_fov_gizmo = false;
	bool free_mode_enabled = false;
	Callable flight_floor;
	double free_mode_ray_distance = std::numeric_limits<double>::infinity();
	int64_t _free_mode_default_collision_layer = 0;
	int64_t _free_mode_default_collision_mask = 0;
	Variant movement_input_override;
	Vector2 debug_movement_input;
	Vector2 _smoothed_input_dir;
	bool _ledge_direction_blocked = false;
	// the ledge commit (it was PlayerLedgeCommit): holding into a blocked drop commits to the fall
	bool _lc_walking_off = false;
	double _lc_held = 0.0;
	double _lc_span = 0.0;
	bool _lc_left_floor = false;
	bool gameplay_action_input_enabled = true;
	Ref<PlayerStairControllerNative> _stair_controller;
	Ref<PlayerWalkPaceNative> _walk_pace;
	bool detached_cam_active = false;
	double _detached_yaw = 0.0;
	double _detached_pitch = 0.0;
	int64_t _head_bone_idx = -1;
	Transform3D _eye_socket;
	MeshInstance3D *_eye_marker = nullptr;
	MeshInstance3D *_fov_gizmo = nullptr;
	Ref<ImmediateMesh> _fov_mesh;
	double _look_pitch = 0.0;
	double _look_yaw = 0.0;
	Variant equipped_item;
	Node3D *head = nullptr;
	Camera3D *camera = nullptr;
	SpotLight3D *flashlight = nullptr;
	RayCast3D *interact_ray = nullptr;
	CollisionShape3D *collision = nullptr;
	Ref<CapsuleShape3D> capsule;
	ShapeCast3D *uncrouch_check = nullptr;
	Object *hud = nullptr;
	Object *inventory = nullptr;
	Object *melee_weapon = nullptr;
	Object *health = nullptr;
	Object *weapon = nullptr;
	Object *machine_gun = nullptr;
	Array firearms;
	PlayerBody *body = nullptr;
	Skeleton3D *skeleton = nullptr;
	SpringArm3D *third_person_arm = nullptr;
	Camera3D *debug_cam = nullptr;
	Camera3D *detached_cam = nullptr;
	bool _turning_in_place = false;
	bool run_stop_enabled = true;
	double _run_stop_left = 0.0;
	double _sprint_recent = 0.0;
	double _stair_pace_hold = 0.0; // seconds the stair pace outlasts the last stair transition
	double _air_fall_speed = 0.0;
	int64_t landing_rolls = 0;
	int64_t hard_landings = 0;
	Dictionary _get_up_clips;
	Variant _fists_stats;
	uint64_t _body_id = 0;

protected:
	static void _bind_methods();

public:
	Player() {}

	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;

#define PLAYER_ACCESSOR(N, T, V) \
	void set_##N(T p_v) { N = p_v; } \
	T get_##N() const { return N; }
	PLAYER_PLAIN_PROPS(PLAYER_ACCESSOR)
#undef PLAYER_ACCESSOR
#define PLAYER_ACCESSOR(N, T, V, H, S) \
	void set_##N(T p_v) { N = p_v; } \
	T get_##N() const { return N; }
	PLAYER_EXPORTS(PLAYER_ACCESSOR)
#undef PLAYER_ACCESSOR

	Object *get_climb() const { return climb.ptr(); }
	void set_climb(Object *p_climb) { climb = Ref<PlayerClimb>(Object::cast_to<PlayerClimb>(p_climb)); }
	void set_eye_offset(const Vector3 &p_v);
	Vector3 get_eye_offset() const { return eye_offset; }
	Variant get__stair_hover_offset_y() const;
	void set__stair_hover_offset_y(double p_v);
	double get__body_rest_y() const;

	void toggle_fov_gizmo();
	void set_free_mode(bool p_enabled);
	void set_detached_camera_active(bool p_enabled);
	Dictionary get_stair_debug();
	void turn_body(double p_angle);
	Basis look_basis() const;
	void _apply_yaw(double p_delta_yaw);
	static double body_mass() { return BODY_MASS; }
	static double _grade_along(const Vector3 &p_normal, const Vector2 &p_flat_velocity);
	Dictionary get_stair_debug_state() const;
	void carry_item(const Variant &p_item);
	bool toggle_equip_item(const Variant &p_item);
	bool is_item_equipped(const Variant &p_item) const;
	bool is_firearm_item(const Variant &p_item) const;
	Variant firearm_out() const;
	double noise_radius() const;
	bool stun(const Vector3 &p_impulse, double p_seconds = 3.0);
	bool hit(const Vector3 &p_impulse, double p_stun_seconds = 3.0);
	bool is_staggering() const;
	bool is_stunned() const;
	Variant _current_interactable() const;

	// internals other scripts call or connect to
	void _resolve_body_bone_indices();
	void _place_head();
	void _update_weapon_equip();
	void _on_weapon_fired(const Variant &p_firearm);
	void _on_body_action_finished(const StringName &p_name);
	void _on_body_action_contact(const StringName &p_name);
	void _on_died();
	void _show_death();
	void _start_third_person();
	bool _start_ragdoll(const Vector3 &p_impulse = Vector3(), bool p_limp = false);
	void _activate_mixers();
	void _fix_cloth_taps();
	void _recover_from_stun();
	bool _no_crouch_here() const;
	void _set_third_person_zoom(double p_length);
	void _update_stair_hover(double p_delta);
	void _reset_stair_hover();
	void _on_got_up();

private:
	void _ledge_commit_reset();
	bool _ledge_commit_update(double p_delta);
	void _block_uphill();
	void _catch_up_body_yaw(const Vector2 &p_input_dir, bool p_sprinting, double p_delta);
	bool _begin_roll(const Vector3 &p_direction);
	void _update_landing_roll();
	void _update_run_stop(bool p_sprinting, double p_delta);
	bool _can_turn_in_place() const;
	void _update_turn_in_place(double p_delta);
	double _ahead_slope_deg(const Vector2 &p_walk_dir);
	void _process_free_mode(double p_delta);
	void _hold_clearance(double p_delta);
	void _rebuild_eye_socket();
	void _spawn_eye_marker();
	void _spawn_fov_gizmo();
	void _update_fov_gizmo();
	bool _update_stamina(double p_delta, const Vector2 &p_input_dir);
	void _update_capsule(double p_delta);
	void _apply_equipped_item();
	void _clear_pending_melee();
	void _update_inertia_lean(double p_delta);
	void _update_stagger_look(const Vector3 &p_direction, double p_amount, double p_delta);
	Variant _prepare_get_up_clip(const Dictionary &p_lying_world);
	Vector3 _clamp_direction_to_ledge(const Vector3 &p_dir);
	void _nudge_to_ledge_safe_zone(double p_delta);
	double _ledge_support_probe_down(double p_origin_up) const;
	double _ledge_allowed_drop() const;
};

} // namespace godot

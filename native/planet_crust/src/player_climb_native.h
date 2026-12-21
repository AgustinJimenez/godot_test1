#pragma once

// actors/player/climb/player_climb.gd in native code (PlayerClimb): ledge climbing for the player (task 109). FREE -> a jump toward a ledge in reach catches it -> HANG (hands IK'd to the
// edge, A / D shimmy along it, W pulls up, jump leaps, crouch drops) -> MANTLE (up and over onto the top) -> FREE. `update()` returns true on the frames it owns the body.
// The hang's, hop's and pull-up's state and maths are `ClimbHangNative` (`core`); the vault, zipline, pole, wall run, slide, cover, bars and swing keep their state in `ClimbStatesNative`
// (`_states`); this is the orchestration over them: the input, the states and their transitions, the player's body and its animation, the hands' IK.
// The player, its body and the hand IK are GDScript objects: read and written by name.

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class PlayerClimb : public RefCounted {
	GDCLASS(PlayerClimb, RefCounted)

public:
	enum State { FREE, HANG, MANTLE, WALL, HOP, VAULT, WALLRUN, SLIDE, POLE, ZIP, COVER, BAR, SWING };
	enum GrabMode { AUTO, KEY };

	static constexpr double GRAB_SPEED_Y = 3.5;
	static constexpr double PREDICT_STEP = 0.05;
	static constexpr double PREDICT_HORIZON = 0.9;
	static constexpr int PREDICT_EVERY = 3;
	static constexpr double ANTICIPATE_TIME = 0.5;
	static constexpr double ANTICIPATE_MAX = 0.85;
	static constexpr double ANTICIPATE_RATE = 5.0;
	static constexpr double HANG_VARIANT_AFTER_X = 6.0;
	static constexpr double HANG_VARIANT_AFTER_Y = 12.0;
	static constexpr double HANG_VARIANT_BLEND = 0.9;
	static constexpr double HANG_VARIANT_MAX = 3.0;
	static constexpr double SLIP_TIME = 0.7;
	static constexpr double HOP_GRIP_COST = 0.03;
	static constexpr double LEAP_GRIP_COST = 0.08;
	static constexpr double GRIP_FALL_COOLDOWN = 1.5;
	static constexpr double FALL_CATCH_SPEED = 5.5;
	static constexpr double COVER_SPEED = 1.7;
	static constexpr double LEDGE_WALK_MIN_DISTANCE = 0.28;
	static constexpr double COVER_DISTANCE = 0.42;
	static constexpr double ZIP_HANDS_HEIGHT = 1.75;
	static constexpr double ZIP_GRAB_RADIUS = 1.1;
	static constexpr double ZIP_ACCEL = 5.0;
	static constexpr double ZIP_MAX_SPEED = 8.0;
	static constexpr double SWING_GRAB_RADIUS = 1.3;
	static constexpr double BAR_SPEED = 1.3;
	static constexpr double POLE_UP_SPEED = 1.5;
	static constexpr double POLE_DOWN_SPEED = 2.4;
	static constexpr double POLE_TURN_SPEED = 1.0;
	static constexpr double POLE_OFFSET = 0.3;
	static constexpr double POLE_BODY_TOP = 1.8;
	static constexpr double POLE_JUMP_OUT = 3.0;
	static constexpr double POLE_JUMP_UP = 4.0;
	static constexpr double SLIDE_MIN_SPEED = 4.3;
	static constexpr double SLIDE_BLEND_IN = 0.35;
	static constexpr double SLIDE_BLEND_OUT = 0.7;
	static constexpr double SLIDE_TIME = 0.9;
	static constexpr double WALLRUN_MIN_SPEED = 4.2;
	static constexpr double WALLRUN_TIME = 1.3;
	static constexpr double WALLRUN_RISE = 2.2;
	static constexpr double WALLRUN_SINK = 4.5;
	static constexpr double WALLRUN_DISTANCE = 0.4;
	static constexpr double WALLRUN_KICK_OUT = 3.5;
	static constexpr double WALLRUN_KICK_UP = 4.5;
	static constexpr double VAULT_MIN_SPEED = 2.2;
	static constexpr double VAULT_START_DISTANCE = 0.95;
	static constexpr double VAULT_BASE_TIME = 0.62;
	static constexpr double VAULT_CLEARANCE = 0.28;
	static constexpr double LEAP_CATCH_DISTANCE = 0.35;
	static constexpr double LEAP_REACH_SCALE = 1.75;
	static constexpr double LEAP_MAX_SPEED = 4.2;
	static constexpr double LEAP_MIN_TIME = 0.42;
	static constexpr double LEAP_ARRIVE_SPEED = 1.2;
	static constexpr double LEAP_MAX_UP = 8.0;
	static constexpr double HOP_REPEAT_AFTER = 0.3;
	static constexpr double HOP_BLEND = 0.06;
	static constexpr double HOP_ADAPT = 0.5;
	static constexpr double GRAB_BLEND = 0.2;
	static constexpr double MANTLE_TIME = 1.0;
	static constexpr double MANTLE_RISE = 0.6;
	static constexpr double COOLDOWN = 0.5;
	static constexpr double HAND_BACK = 0.07;
	static constexpr double SHOULDER_BACK = 0.3;
	static constexpr double SHOULDER_BEHIND = 0.08;
	static constexpr double REACH_FRACTION = 0.9;
	static constexpr double TURN_SPEED = 8.0;
	static constexpr double LEAP_UP = 6.5;
	static constexpr double LEAP_OUT = 3.0;
	static constexpr double WRIST_HANG = 1.78;
	static constexpr double WRIST_UP = 2.0;
	static constexpr double STANCE_RATE = 2.0;
	static constexpr double KNEE_SIDE = 0.9;
	static constexpr double KNEE_INTO = 0.25;
	static constexpr double HANG_BACK = 0.24;
	static constexpr double GRAB_CLIP_SPEED = 3.0;
	static constexpr double GRAB_CLIP_TIME = 0.5;
	static constexpr double STAND_GRAB_MIN = 1.7;
	static constexpr double STAND_GRAB_MAX = 2.6;
	static constexpr double STAND_GRAB_SPEED = 1.0;
	static constexpr double STAND_GRAB_MAX_SPEED = 2.0;
	static constexpr double STAND_HANG_BLEND = 0.45;
	static constexpr double HOOK_RELEASE_FROM = 0.12;
	static constexpr double HOOK_RELEASE_TO = 0.4;
	static constexpr double PUSH_RELEASE_FROM = 0.82;
	static constexpr double PUSH_RELEASE_TO = 0.97;
	static constexpr double IK_FADE = 0.18;
	static constexpr double UP_SPEED = 2.0;

	// ---- the state the labs and the player read (names as the script had them)
	int state = FREE;
	bool enabled = true;
	bool motion_enabled = true;
	int grab_mode = AUTO;
	StringName grab_key_action = "jump";
	bool anticipate_enabled = true;
	bool anticipating = false;
	double predicted_eta = -1.0;
	int anticipated_frames = 0;
	double weight_at_catch = 0.0;
	Dictionary _pred_ledge;
	int _pred_frame = 0;
	Variant feet; // ClimbFootSteps (script): the feet of the hang
	Dictionary _hold_targets;
	double _last_delta = 0.016;
	Dictionary _ledge;
	double _time = 0.0;
	Vector3 _from;
	double _cooldown = 0.0;
	double _hang_drop = 1.8;
	Variant _wall; // ClimbWall (script)
	Variant balance; // PlayerBalance (native)
	Variant shuffle; // ClimbHandShuffle (script)
	double _down_time = 0.0;
	bool clips_ok = false;
	double _hang_back = SHOULDER_BACK;
	double _wrist_up = WRIST_UP;
	Array _foot_ik_drops;
	double _foot_ik_weight = -1.0;
	StringName _clip;
	bool _grab_pending = false;
	bool _reverse = false;
	Vector3 _origin;
	bool _stand_grab = false;
	bool free_climb_enabled = true;
	int hops_made = 0;
	bool continuous_hop = true;
	bool grip_enabled = false;
	Variant grip; // ClimbGripNative
	Variant _states; // ClimbStatesNative
	Variant core; // ClimbHangNative
	int slips_made = 0;
	bool slip_clip_enabled = true;
	int grip_falls = 0;
	bool corners_enabled = true;
	int corners_made = 0;
	bool leap_enabled = true;
	int leaps_made = 0;
	String leap_reject;
	Dictionary _leap_target;
	double _leap_total = 0.0;
	double _leap_time = 0.0;
	double _jump_held = 0.0;
	bool hint_enabled = true;
	double _hang_blend = GRAB_BLEND;
	bool _hands_ready = false;
	double _foot_head = 0.0;
	double _hang_mix = 0.0;
	double _ik_blend = 0.0;
	bool _fade_out = false;
	double _hand_weight = 0.0;
	double _foot_weight = 0.0;
	bool hang_variants_enabled = true;
	int hang_variants_played = 0;
	StringName _variant_clip;
	double _variant_until = 0.0;
	double _variant_next = -1.0;
	bool vault_enabled = true;
	int vaults_made = 0;
	Dictionary _vault;
	Vector3 _vault_from;
	double _vault_t = 0.0;
	double _vault_len = 0.8;
	double _vault_speed = 0.0;
	StringName _vault_clip;
	bool cover_enabled = true;
	int covers_taken = 0;
	Dictionary _cover;
	double _cover_blend = 0.0;
	bool _cover_ledge = false;
	int ledge_walks = 0;
	int cover_peeks = 0;
	bool _cover_peeking = false;
	bool zipline_enabled = true;
	int ziplines_ridden = 0;
	Vector3 _zip_from;
	Vector3 _zip_to;
	double _zip_t = 0.0;
	double _zip_speed = 0.0;
	Variant _overhead; // ClimbOverheadNative
	bool swing_enabled = true;
	int swings_made = 0;
	double swing_peak = 0.0;
	double swing_theta = 0.0;
	double swing_length = 0.0;
	bool swing_climbing = false;
	int _swing_pin = 0;
	double _swing_phase = 0.0;
	double _swing_amplitude = 0.0;
	bool _swing_pose = false;
	double _swing_climb_amount = 0.0;
	double _swing_length_before = 0.0;
	Vector3 _swing_axis = Vector3(1, 0, 0);
	bool bars_enabled = true;
	int bars_grabbed = 0;
	StringName _bar_clip;
	bool pole_enabled = true;
	int poles_made = 0;
	Dictionary _pole;
	double _pole_angle = 0.0;
	double _pole_y = 0.0;
	double _pole_moving = 0.0;
	double _pole_probe = 0.0;
	int _pole_misses = 0;
	double _pole_phase = 0.0;
	Vector3 _pole_out = Vector3(0, 0, 1);
	StringName _pole_clip;
	bool slide_enabled = true;
	int slides_made = 0;
	Vector3 _slide_dir;
	double _slide_speed = 0.0;
	double _slide_t = 0.0;
	bool wall_run_enabled = true;
	int wall_runs_made = 0;
	Vector3 _wr_dir;
	double _wr_speed = 0.0;
	double _wr_vy = 0.0;
	double _wr_t = 0.0;
	Vector3 _wr_normal;
	int _wr_side = 1;
	double _wr_cool = 0.0;
	StringName _wr_clip;
	bool generated_clips_enabled = true;
	bool wall_clips_enabled = true;
	bool _generated_ok = false;
	StringName _leap_clip;
	StringName _catch_clip;
	int fall_catches = 0;
	bool beam_clips_enabled = true;
	bool _beam_clip_on = false;

	// accessors of the fields the labs read and write
#define PC_FIELD_LIST(X) \
	X(int, state) \
	X(bool, enabled) \
	X(bool, motion_enabled) \
	X(int, grab_mode) \
	X(StringName, grab_key_action) \
	X(bool, anticipate_enabled) \
	X(bool, anticipating) \
	X(double, predicted_eta) \
	X(int, anticipated_frames) \
	X(double, weight_at_catch) \
	X(Dictionary, _pred_ledge) \
	X(int, _pred_frame) \
	X(Variant, feet) \
	X(Dictionary, _hold_targets) \
	X(double, _last_delta) \
	X(Dictionary, _ledge) \
	X(double, _time) \
	X(Vector3, _from) \
	X(double, _cooldown) \
	X(double, _hang_drop) \
	X(Variant, _wall) \
	X(Variant, balance) \
	X(Variant, shuffle) \
	X(double, _down_time) \
	X(bool, clips_ok) \
	X(double, _hang_back) \
	X(double, _wrist_up) \
	X(double, _foot_ik_weight) \
	X(StringName, _clip) \
	X(bool, _grab_pending) \
	X(bool, _reverse) \
	X(Vector3, _origin) \
	X(bool, _stand_grab) \
	X(bool, free_climb_enabled) \
	X(int, hops_made) \
	X(bool, continuous_hop) \
	X(bool, grip_enabled) \
	X(Variant, grip) \
	X(Variant, _states) \
	X(Variant, core) \
	X(int, slips_made) \
	X(bool, slip_clip_enabled) \
	X(int, grip_falls) \
	X(bool, corners_enabled) \
	X(int, corners_made) \
	X(bool, leap_enabled) \
	X(int, leaps_made) \
	X(String, leap_reject) \
	X(Dictionary, _leap_target) \
	X(double, _leap_total) \
	X(double, _leap_time) \
	X(double, _jump_held) \
	X(bool, hint_enabled) \
	X(double, _hang_blend) \
	X(bool, _hands_ready) \
	X(double, _foot_head) \
	X(double, _hang_mix) \
	X(double, _ik_blend) \
	X(bool, _fade_out) \
	X(double, _hand_weight) \
	X(double, _foot_weight) \
	X(bool, hang_variants_enabled) \
	X(int, hang_variants_played) \
	X(StringName, _variant_clip) \
	X(double, _variant_until) \
	X(double, _variant_next) \
	X(bool, vault_enabled) \
	X(int, vaults_made) \
	X(Dictionary, _vault) \
	X(Vector3, _vault_from) \
	X(double, _vault_len) \
	X(StringName, _vault_clip) \
	X(bool, cover_enabled) \
	X(int, covers_taken) \
	X(Dictionary, _cover) \
	X(bool, _cover_ledge) \
	X(int, ledge_walks) \
	X(int, cover_peeks) \
	X(bool, _cover_peeking) \
	X(bool, zipline_enabled) \
	X(int, ziplines_ridden) \
	X(Variant, _overhead) \
	X(bool, swing_enabled) \
	X(int, swings_made) \
	X(double, swing_peak) \
	X(double, swing_theta) \
	X(double, swing_length) \
	X(bool, swing_climbing) \
	X(int, _swing_pin) \
	X(bool, bars_enabled) \
	X(int, bars_grabbed) \
	X(StringName, _bar_clip) \
	X(bool, pole_enabled) \
	X(int, poles_made) \
	X(Dictionary, _pole) \
	X(StringName, _pole_clip) \
	X(bool, slide_enabled) \
	X(int, slides_made) \
	X(Vector3, _slide_dir) \
	X(bool, wall_run_enabled) \
	X(int, wall_runs_made) \
	X(bool, generated_clips_enabled) \
	X(bool, wall_clips_enabled) \
	X(bool, _generated_ok) \
	X(StringName, _leap_clip) \
	X(StringName, _catch_clip) \
	X(int, fall_catches) \
	X(bool, beam_clips_enabled)
#define PC_ACC(T, N) \
	T get_##N() const { return N; } \
	void set_##N(const T &p_value) { N = p_value; }
	PC_FIELD_LIST(PC_ACC)
#undef PC_ACC

	PlayerClimb();

	PlayerClimb *setup(Object *p_player, Object *p_hands);
	bool update(double p_delta);
	bool ready_for_input();
	void face(const Vector3 &p_direction, double p_delta);
	void animate(double p_delta);
	Variant movement_override();
	double hang_drop() const { return _hang_drop; }
	void release();
	bool is_active() const { return state != FREE; }
	bool wants_crouch();
	void balance_animate();
	void use_clips(double p_wrist_hang = WRIST_HANG, double p_wrist_up = WRIST_UP, double p_hang_back = HANG_BACK, Variant p_hand_home = Variant());
	Vector3 _hang_position();
	double _hand_lift(const StringName &p_side);
	Dictionary _drop_ledge(bool p_anywhere = false);
	void _catch(const Dictionary &p_ledge);
	void _begin_adapt(double p_impact, double p_scale = 1.0);
	StringName _leap_clip_for(const Vector2 &p_direction);

	// objects the script kept as plain vars
	Object *get_player() const;
	void set_player(Object *p_player);
	Object *get_hands() const;
	void set_hands(Object *p_hands);
	Object *get_ledge_hands() const;
	void set_ledge_hands(Object *p_hands);
	Object *get_swing_rope_obj() const;
	void set_swing_rope(Object *p_rope);

	// the values the script computed from `core`
	Dictionary get__motion() const;
	double get__shimmy_lift() const;
	void set__shimmy_lift(double p_value);
	double get__slide_asked() const;
	double get__drop_asked() const;
	double get__lean_asked() const;
	double get__mantle_pull() const;
	double get__slip_age() const;
	double get__hint_amount() const;
	StringName get__hint_side() const;
	double get__look_mult() const;
	Dictionary get__hop_to() const;
	double get__hop_t() const;
	Vector2 get__hop_dir() const;
	double get__adapt_len() const;
	Dictionary get__regrip() const;

	static double hand_back() { return HAND_BACK; }
	static double shoulder_back() { return SHOULDER_BACK; }
	static double knee_side() { return KNEE_SIDE; }
	static double knee_into() { return KNEE_INTO; }
	static double hang_back_const() { return HANG_BACK; }
	static double slip_time() { return SLIP_TIME; }

protected:
	static void _bind_methods();

private:
	ObjectID player_id_;
	ObjectID hands_id_;
	ObjectID ledge_hands_id_;
	ObjectID swing_rope_id_;

	// helpers
	CharacterBody3D *pl() const;
	Object *player_obj() const;
	Object *body_obj() const;
	Object *anim_obj() const;
	bool has_move_clip(const String &p_name) const;
	void play_move(const String &p_name, double p_blend, double p_speed);
	void exit_blend(int p_msec, bool p_time_too = false, double p_time = 0.0);
	TypedArray<RID> exclude() const;
	Vector2 input_vector();
	Variant probe_call(const StringName &p_method, const Array &p_args);
	Dictionary probe_find(const Vector3 &p_feet, const Vector3 &p_forward);
	Dictionary probe_find_next(const Dictionary &p_ledge, const Vector2 &p_direction, double p_scale = 1.0);
	Object *probe();
	Variant hands_get(const StringName &p_name) const;
	void hands_set(const StringName &p_name, const Variant &p_value);
	double clips_length(const StringName &p_clip);
	Vector3 clips_path(const StringName &p_clip, double p_time);
	Variant new_script_object(const String &p_path);
	double script_const_double(const Variant &p_object, const StringName &p_name, double p_default) const;
	Vector3 right_of(const Vector3 &p_normal) const;

	void foot_ik_hold(bool p_hold);
	void fade_in_step(double p_delta);
	void fade_out_step(double p_delta);
	bool try_stand_grab();
	bool grab_allowed();
	Vector3 grab_forward(const Vector3 &p_velocity);
	Dictionary predict_grab();
	void anticipate(double p_delta);
	bool leap_flight(double p_delta);
	Vector3 hang_place_of(const Dictionary &p_ledge);
	bool try_grab();
	void update_hang_variant();
	bool grip_step(double p_delta);
	void hang(double p_delta);
	void hang_motion(double p_delta, double p_want, const Vector3 &p_right, bool p_active);
	void update_hint(const Vector2 &p_input, bool p_ready, double p_delta);
	Dictionary hint_hand_ledges();
	bool try_hop(const Vector2 &p_input, bool p_allow_leap = false);
	bool try_gap_leap(const Vector2 &p_direction);
	void start_slip();
	bool try_vault();
	void vault_step(double p_delta);
	void end_vault(const Vector3 &p_velocity);
	bool try_cover();
	void cover_step(double p_delta);
	void end_cover(const Vector3 &p_push);
	Array lines_in(const StringName &p_group);
	void fit_overhead(const Vector3 &p_line_point);
	void begin_overhead();
	void grip_overhead(const Vector3 &p_upper, const Vector3 &p_lower);
	bool try_zipline();
	void zip_step(double p_delta);
	void end_zip(const Vector3 &p_velocity);
	bool try_swing();
	void swing_step(double p_delta);
	bool try_bar();
	void bar_step(double p_delta);
	void end_bar(const Vector3 &p_velocity);
	bool try_pole();
	void fit_pole(const Vector3 &p_axis, double p_radius);
	void grip_pole(const Vector3 &p_axis, double p_radius);
	void pole_step(double p_delta);
	void end_pole(const Vector3 &p_velocity);
	bool try_slide();
	void slide_step(double p_delta);
	bool try_wall_run(double p_delta);
	void wall_run_step(double p_delta);
	void end_wall_run(const Vector3 &p_velocity);
	void add_generated_clips();
	void begin_hop(const Dictionary &p_to, const Vector2 &p_direction);
	void hop_step(double p_delta);
	void end_hop();
	bool start_mantle();
	void mantle(double p_delta);
	void leap(const Vector3 &p_normal, const Vector2 &p_input);
	void release_swing();
	bool try_drop_to_hang();
	void finish(const Vector3 &p_velocity);
	Vector3 top_position();
	void place_hands(double p_weight, double p_hook = 1.0, double p_drop = 0.0, double p_slide = 0.0, const Dictionary &p_hand_ledges = Dictionary());
	void on_wall(double p_delta);
	void wall_animate(double p_delta, const Vector2 &p_input);
	void animate_hang(double p_delta);
	void play(const StringName &p_clip, double p_blend, double p_speed, bool p_reverse = false);
	void clear_lean();
	void begin_clip(bool p_reverse);
	void stand_grab_clip(double p_delta);
	void update_pull(const Vector3 &p_normal);
	void mantle_clip(double p_delta);
};

} // namespace godot

VARIANT_ENUM_CAST(PlayerClimb::State);
VARIANT_ENUM_CAST(PlayerClimb::GrabMode);

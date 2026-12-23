// PlayerBody, part 2: the motion state machine (update_motion and the slope / stair handling), the held
// flashlight and items, the one-shot actions and the debug clip helpers. See player_body_native.h.

#include "player_body_native.h"
#include "player_modifiers_native.h"
#include "player_slope_clips_native.h"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <limits>

#include "hand_hold_ik_native.h"
#include "player_locomotion_transition_native.h"
#include "player_stair_clips_native.h"
#include "player_temp_walk_native.h"

using namespace godot;

namespace {

const char *FLASHLIGHT_MODEL_PATH = "res://assets/models/flashlight/flashlight.glb";
const char *FLASHLIGHT_GRIP_POSE_PATH = "res://actors/player/flashlight_grip_pose.json";
const char *FLASHLIGHT_HAND = "RightHand";
const double FLASHLIGHT_MODEL_SCALE = 0.12;
const char *UAL_PATH = "res://assets/models/universal_animation_library/UAL1_Standard.glb";
const char *UAL2_PATH = "res://assets/models/universal_animation_library_2/UAL2_Standard.glb";

const char *UAL_GAMEPLAY_NAMES[14][2] = {
	{ "unarmed_idle", "Idle" }, { "unarmed_walk", "Walk" }, { "unarmed_sprint", "Sprint" }, { "unarmed_crouch_idle", "Crouch_Idle" },
	{ "unarmed_crouch_walk", "Crouch_Fwd" }, { "unarmed_jump_start", "Jump_Start" }, { "unarmed_jump", "Jump" },
	{ "unarmed_jump_land", "Jump_Land" }, { "unarmed_roll", "Roll" }, { "unarmed_punch_jab", "Punch_Jab" },
	{ "unarmed_punch_cross", "Punch_Cross" }, { "weapon_sword_attack", "Sword_Attack" }, { "unarmed_interact", "Interact" },
	{ "unarmed_pickup", "PickUp_Table" },
};
const char *UAL2_GAMEPLAY_NAMES[1][2] = { { "unarmed_torch_idle", "Idle_Lantern" } };
const char *CLIP_KEYS[6] = { "relaxed_idle", "aim_idle", "walk", "jog", "crouch_idle", "crouch_walk" };
const char *UAL_EXTRA[42] = {
	"A_TPose", "Idle", "Idle_Talking", "Idle_Torch", "Walk_Formal", "Jog_Fwd", "Sprint",
	"Crouch_Idle", "Crouch_Fwd", "Jump", "Jump_Start", "Jump_Land", "Roll",
	"Pistol_Idle", "Pistol_Aim_Down", "Pistol_Aim_Neutral", "Pistol_Aim_Up",
	"Pistol_Reload", "Pistol_Shoot", "Punch_Jab", "Punch_Cross", "Hit_Chest", "Hit_Head",
	"Sword_Idle", "Sword_Attack", "Spell_Simple_Idle", "Spell_Simple_Enter",
	"Spell_Simple_Exit", "Spell_Simple_Shoot", "Interact", "PickUp_Table", "Push",
	"Fixing_Kneeling", "Sitting_Enter", "Sitting_Idle", "Sitting_Talking", "Sitting_Exit",
	"Driving", "Swim_Idle", "Swim_Fwd", "Dance", "Death01"
};
const char *UAL2_EXTRA[42] = {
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
bool in_list(const char *(&p_list)[N], const String &p_name) {
	for (size_t i = 0; i < N; i++) {
		if (p_name == p_list[i]) {
			return true;
		}
	}
	return false;
}

const double INF_D = std::numeric_limits<double>::infinity();

Object *as_object(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	// by id: converting a Variant that holds a freed object straight to a pointer crashes
	return ObjectDB::get_instance((uint64_t)p_value.operator ObjectID());
}

Variant script_call(const char *p_path, const StringName &p_method, const Variant &p_a = Variant(), const Variant &p_b = Variant(), int p_count = 0) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	if (script.is_null()) {
		return Variant();
	}
	Array a;
	if (p_count > 0) {
		a.append(p_a);
	}
	if (p_count > 1) {
		a.append(p_b);
	}
	return script->callv(p_method, a);
}

bool slope_is_clip(const StringName &p_clip) {
	return PlayerSlopeClips::is_slope_clip(p_clip);
}

StringName slope_clip_for(double p_grade, const StringName &p_current) {
	return PlayerSlopeClips::clip_for(p_grade, p_current);
}

double slope_ref_speed(const StringName &p_clip) {
	return PlayerSlopeClips::ref_speed(p_clip);
}

double slope_max_rate(const StringName &p_clip) {
	return PlayerSlopeClips::max_rate(p_clip);
}

Vector3 float_vector(const Array &p_values) {
	return Vector3((double)p_values[0], (double)p_values[1], (double)p_values[2]);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// the motion state machine

void PlayerBody::update_motion(bool p_crouched, bool p_armed, double p_ground_speed, bool p_sprinting, bool p_on_floor,
		double p_vertical_velocity, double p_delta, bool p_torch_enabled, const Vector2 &p_movement_input) {
	_foot_ik_follow_roll(p_delta);
	Object *held_item = as_object(_equipped_item);
	if (_held_fit_pending && p_ground_speed < 0.1 && p_on_floor && !p_crouched && _equipped_model != nullptr && held_item != nullptr) { // (the fit reads the arm as it hangs when the character stands: refit once then)
		_held_fit_pending = false;
		_fit_held_model(held_item);
	}
	set_held_flashlight_visible(p_torch_enabled);
	if (_hand_grip_modifier != nullptr) {
		_hand_grip_modifier->set("active", false);
	}
	if (_debug_preview_active) {
		if (p_ground_speed <= 0.6 && !p_crouched && !p_armed && p_on_floor) {
			return;
		}
		_debug_preview_active = false;
	}
	if (!p_on_floor) {
		_motion_matching_release();
		_action_animation = StringName();
		_action_contact_ratio = -1.0;
		_action_contact_emitted = false;
		_landing_time_left = 0.0;
		if (!_airborne) {
			_airborne = true;
			if (p_vertical_velocity > 0.0) {
				_play_motion("unarmed_jump_start", JUMP_START_BLEND_TIME, JUMP_PHASE_SPEED);
			} else {
				_play_motion("unarmed_jump", 0.1);
			}
		} else if (p_vertical_velocity <= 0.0) {
			_play_motion("unarmed_jump", 0.2);
		}
		return;
	}
	bool moving_landing = _airborne && p_ground_speed > 0.6;
	if (_airborne) {
		_airborne = false;
		if (p_ground_speed <= 0.6) {
			_motion_matching_release();
			_landing_time_left = _lib->get_animation("unarmed_jump_land")->get_length() / JUMP_PHASE_SPEED;
			_landing_total = _landing_time_left;
			_play_motion("unarmed_jump_land", JUMP_LAND_BLEND_TIME, JUMP_PHASE_SPEED);
			return;
		}
	}
	if (_landing_time_left > 0.0) {
		_landing_time_left = Math::max(_landing_time_left - p_delta, 0.0);
		if (_landing_time_left > 0.0 && p_ground_speed > 0.6 && _landing_total - _landing_time_left >= LANDING_CUT_MIN_TIME) {
			// the body walks off before the landing clip ends: the walk takes over (not before the landing's own blend is done)
			_landing_time_left = 0.0;
			moving_landing = true;
		}
		if (_landing_time_left > 0.0) {
			_motion_matching_release();
			return;
		}
	}
	if (_action_animation != StringName()) {
		_motion_matching_release();
		return;
	}
	if (Object *mm = as_object(_motion_matching)) {
		mm->call("drive", p_crouched, p_sprinting, p_movement_input, p_armed, p_delta); // (opt-in pose search, PLAYER_MOTION_MATCHING=1)
	}
	StringName target;
	double rate = 1.0;
	// the slope clips walk below the usual 0.6 m/s (they run at 0.4x), which must not read as standing still
	const bool moving_input = p_ground_speed > (_slope_clip != StringName() ? 0.2 : 0.6) || (p_crouched && p_movement_input.length() > 0.1);
	if (moving_input) {
		_locomotion_active = true;
		_locomotion_stop_timer = 0.08; // ~80ms debounce
		if (p_movement_input.length_squared() > 0.01) {
			_last_movement_input = p_movement_input;
		}
	} else if (_locomotion_stop_timer > 0.0) {
		_locomotion_stop_timer = Math::max(_locomotion_stop_timer - p_delta, 0.0);
		if (_locomotion_stop_timer <= 0.0 && p_ground_speed <= 0.25) {
			_locomotion_active = false;
		}
	} else {
		_locomotion_active = false;
	}
	locomotion_torso_yaw = 0.0;
	if (_locomotion_active) {
		const Vector2 dir_input = p_movement_input.length_squared() > 0.01 ? p_movement_input : _last_movement_input;
		// flicker when A and D are tapped rapidly (which shows up as shaking).
		_anim_input_smoothed = _anim_input_smoothed.lerp(dir_input, Math::min(p_delta * 8.0, 1.0));
		if (p_crouched) {
			target = PlayerDirectionalLocomotionLibrary::crouch_animation(dir_input);
			rate = Math::min(p_ground_speed / CROUCH_REF_SPEED, 1.0);
		} else if (p_sprinting) {
			target = "unarmed_sprint";
			rate = p_ground_speed / PlayerTempWalkNative::sprint_ref(SPRINT_REF_SPEED);
		} else {
			target = PlayerDirectionalLocomotionLibrary::walk_animation(_anim_input_smoothed);
			target = PlayerStairClips::select_walk(this, target, false);
			target = _slope_walk(target, p_delta);
			rate = PlayerStairClips::walk_rate(target, p_ground_speed, rate);
			const bool is_strafe = target != StringName("unarmed_walk");
			double ref = PlayerTempWalkNative::ref_speed(target, is_strafe ? STRAFE_REF_SPEED : WALK_REF_SPEED);
			if (PlayerStairClips::is_stair_target(target)) {
				ref = PlayerStairClips::ref_speed(target);
			} else if (slope_is_clip(target)) {
				ref = slope_ref_speed(target);
			}
			rate = p_ground_speed / ref;
			// Backward movement: play the forward walk in reverse so feet step backward naturally.
			const Vector2 smooth_norm = _anim_input_smoothed.normalized();
			if (!is_strafe && smooth_norm.y > 0.2) {
				rate = -rate;
			}
		}
	} else if (p_crouched) {
		target = "unarmed_crouch_idle";
	} else {
		target = p_torch_enabled ? StringName("unarmed_torch_idle") : StringName("unarmed_idle");
		Object *variation = as_object(_idle_variation);
		if (target == StringName("unarmed_idle") && variation != nullptr && (bool)variation->get("ready")) {
			const String current = anim_player->get_current_animation();
			const Dictionary breath = variation->call("step", StringName(current.trim_prefix("moves/")), anim_player->get_current_animation_position());
			target = breath["clip"];
			rate = breath["rate"];
		}
	}
	if (_hand_grip_modifier != nullptr) {
		_hand_grip_modifier->set("active", p_torch_enabled);
	}
	if (_torch_arm_modifier != nullptr) {
		_torch_arm_modifier->call("update", p_torch_enabled && target != StringName("unarmed_torch_idle"), p_delta); // (the torch idle's own clip has the arm)
	}
	// slope clips follow the ground speed exactly (the clamp's 0.8x floor would keep a slow walk's feet racing)
	const bool on_slope = _slope_clip != StringName() && target == _slope_clip;
	// a ramp crossed sideways plays the flat walk, but its low foot still stands 0.2 m below the high one: the pelvis has to sink as on a climb
	const bool on_tilt = floor_tilt_deg >= SLOPE_ENTER_DEG && !PlayerStairClips::on_staircase(this);
	_tilt_time = (on_tilt && Math::abs(floor_slope_deg) < SLOPE_ENTER_DEG) ? _tilt_time + p_delta : 0.0;
	_fall_line_time = on_tilt ? _fall_line_time + p_delta : 0.0;
	_strafe_tilt_time = on_tilt ? _strafe_tilt_time + p_delta : Math::max(_strafe_tilt_time - 2.0 * p_delta, 0.0);
	const bool tilted = on_slope || _tilt_time >= SLOPE_HOLD_TIME;
	const bool along_fall = _fall_line_time >= SLOPE_HOLD_TIME; // (walking along the fall line with the flat walk: the ground filter would hold the foot above it)
	const bool sinks = tilted || (along_fall && floor_tilt_deg >= FALL_LINE_SINK_DEG);
	if (_foot_ik != nullptr) {
		_foot_ik->input_held = p_movement_input.length_squared() > 0.01; // (a held key starts the walk before the speed does: no resting foot)
		_foot_ik->turning = _action_animation == StringName("moves/unarmed_turn_left") || _action_animation == StringName("moves/unarmed_turn_right");
		_foot_ik->moving_pelvis_drop = sinks ? Math::max(_foot_ik_pelvis_drop, SLOPE_IK_PELVIS_DROP) : _foot_ik_pelvis_drop;
		_foot_ik->ground_filter = _foot_ik_ground_filter && !on_slope && !along_fall;
		_foot_ik->moving_pelvis_rate = sinks ? Math::max(_foot_ik_pelvis_rate, SLOPE_IK_PELVIS_RATE) : _foot_ik_pelvis_rate;
		_foot_ik->stretch_when_moving = on_slope; // (not `tilted`: a sideways walk on a ramp keeps its swing foot's lift)
		_foot_ik->sink_on_stretch = sinks;
		_slope_recent = on_slope ? SLOPE_RECENT_TIME : Math::max(_slope_recent - p_delta, 0.0);
		_foot_ik->ramp_recent = _slope_recent > 0.0;
	}
	// (on a slope the rate is capped too: walking onto a ramp the ground speed takes ~0.2 s to fall to the climb pace)
	const double play_rate = on_slope ? Math::min(rate, SLOPE_CLIP_ENTRY_RATE) : PlayerStairClips::clamp_rate(this, target, rate);
	_play_motion(target, moving_landing ? MOVING_LANDING_BLEND_TIME : LOCOMOTION_BLEND_TIME, play_rate);
}

// A sprint ends on a slope (uphill or downhill, seen ahead or underfoot): it is walked there, with the slope pace cap and the slope clips.
bool PlayerBody::slope_ends_sprint() {
	if (PlayerStairClips::on_staircase(this)) {
		_sprint_slope = false;
		return false;
	}
	const double grade = Math::max(Math::abs(floor_slope_deg), Math::abs(ahead_slope_deg));
	_sprint_slope = grade >= (_sprint_slope ? SLOPE_EXIT_DEG : SLOPE_ENTER_DEG);
	return _sprint_slope;
}

// The pace a sideways / backward walk along a steep slope may keep; INF off a slope or when a slope clip already plays.
double PlayerBody::slope_strafe_cap() {
	if (_slope_clip != StringName() || _anim_input_smoothed.y < -0.5 || Math::abs(floor_slope_deg) < SLOPE_ENTER_DEG ||
			_strafe_tilt_time < STRAFE_CAP_HOLD || PlayerStairClips::on_staircase(this)) { // (a forward walk has its slope clips)
		return INF_D;
	}
	// The capsule resting on a step's edge reports a steep floor too (the pace dropped to half at every step walking sideways or backward on stairs):
	// a slope is also tilted right under the body's centre.
	CollisionObject3D *actor = Object::cast_to<CollisionObject3D>(get_parent());
	if (actor != nullptr && actor->is_inside_tree() && actor->get_world_3d().is_valid()) {
		const Vector3 at = actor->get_global_position();
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(at + Vector3(0, (real_t)0.4, 0), at - Vector3(0, (real_t)0.6, 0), actor->get_collision_mask());
		TypedArray<RID> exclude;
		exclude.push_back(actor->get_rid());
		query->set_exclude(exclude);
		const Dictionary hit = actor->get_world_3d()->get_direct_space_state()->intersect_ray(query);
		if (!hit.is_empty() && ((Vector3)hit["normal"]).y > Math::cos(Math::deg_to_rad(SLOPE_ENTER_DEG))) {
			return INF_D;
		}
	}
	const StringName clip = slope_clip_for(floor_slope_deg, StringName());
	return clip != StringName() ? STRAFE_SLOPE_PACE * slope_ref_speed(clip) * slope_max_rate(clip) : INF_D;
}

// Fastest ground speed the active slope clip may be walked at (INF when none plays).
double PlayerBody::slope_pace_cap() {
	return _slope_clip != StringName() ? slope_ref_speed(_slope_clip) * slope_max_rate(_slope_clip) : INF_D;
}

// The uphill / downhill cycle on a slope steeper than SLOPE_ENTER_DEG (until it flattens below SLOPE_EXIT_DEG); the flat walk otherwise.
StringName PlayerBody::_slope_walk(const StringName &p_target, double p_delta) {
	// smoothed: a stair's rounded edges report a tilted floor for a frame or two, a ramp holds its angle
	_slope_smoothed = Math::lerp(_slope_smoothed, floor_slope_deg, Math::min(p_delta * SLOPE_SMOOTHING, 1.0));
	const StringName uphill30 = PlayerSlopeClips::clip_name("uphill", 30);
	if (p_target != StringName("unarmed_walk") || !_lib->has_animation(uphill30) || PlayerStairClips::on_staircase(this)) {
		_slope_clip = StringName();
		return p_target;
	}
	// stairs report flat treads between their tilted edges, a ramp never does: a slope is a floor that stayed tilted a while
	_slope_tilted_time = Math::abs(floor_slope_deg) < SLOPE_FLAT_DEG ? 0.0 : _slope_tilted_time + p_delta;
	const double steep = (_slope_tilted_time >= SLOPE_HOLD_TIME || _slope_clip != StringName()) ? Math::abs(_slope_smoothed) : 0.0;
	if (Math::abs(ahead_slope_deg) >= SLOPE_ENTER_DEG) { // a ramp seen ahead starts its clip before the feet are on it, and keeps it while it is still ahead
		_slope_clip = slope_clip_for(ahead_slope_deg, _slope_clip);
		return _slope_clip;
	}
	if ((_slope_clip == StringName() && steep >= SLOPE_ENTER_DEG) || (_slope_clip != StringName() && steep >= SLOPE_EXIT_DEG)) {
		_slope_clip = slope_clip_for(_slope_smoothed, _slope_clip);
		return _slope_clip;
	}
	_slope_clip = StringName();
	return p_target;
}

void PlayerBody::_play_motion(const StringName &p_target, double p_blend_time, double p_speed) {
	if ((int64_t)Time::get_singleton()->get_ticks_msec() < climb_exit_blend_until_msec) {
		p_blend_time = Math::max(p_blend_time, climb_exit_blend_time);
	} else {
		climb_exit_blend_time = CLIMB_EXIT_BLEND;
	}
	const String from_name = anim_player->get_current_animation();
	const String to_name = String("moves/") + String(p_target);
	double sync_phase = -1.0;
	if (from_name != to_name && (slope_is_clip(StringName(from_name.trim_prefix("moves/"))) || slope_is_clip(p_target))) {
		// the flat walk and the slope clips all start on the left foot forward; a slope clip holds two strides to the walk's one
		p_blend_time = Math::max(p_blend_time, SLOPE_BLEND_TIME);
		sync_phase = _stride_phase(from_name, to_name);
	}
	PlayerLocomotionTransitionNative::play(anim_player, p_target, p_blend_time); // native: phase-matched crossfade between clips of one gait
	if (sync_phase >= 0.0 && anim_player->get_current_animation() == to_name) {
		anim_player->seek(sync_phase * anim_player->get_current_animation_length(), true);
	}
	anim_player->set_speed_scale(p_speed);
}

// Where in `to_name` the same step of the gait is, given where `from_name` is now; -1 when either clip is not one of the walk / slope cycles.
double PlayerBody::_stride_phase(const String &p_from, const String &p_to) const {
	const int from_strides = _clip_strides(p_from);
	const int to_strides = _clip_strides(p_to);
	const double from_length = anim_player->get_current_animation_length();
	if (from_strides == 0 || to_strides == 0 || from_length <= 0.0) {
		return -1.0;
	}
	return Math::fposmod(anim_player->get_current_animation_position() / from_length * from_strides / to_strides, 1.0);
}

int PlayerBody::_clip_strides(const String &p_clip) const {
	if (slope_is_clip(StringName(p_clip.trim_prefix("moves/")))) {
		return 2;
	}
	return p_clip == "moves/unarmed_walk" ? 1 : 0;
}

// The foot IK is switched off while the roll plays: it plants feet on the ground under a body that is upside down.
void PlayerBody::_foot_ik_follow_roll(double p_delta) {
	if (_foot_ik == nullptr) {
		return;
	}
	const bool rolling = _action_animation == StringName("moves/unarmed_roll");
	_foot_ik_fade = Math::move_toward(_foot_ik_fade, rolling ? 0.0 : 1.0, p_delta / (rolling ? ROLL_IK_FADE_OUT : ROLL_IK_FADE_IN));
	// the skeleton blends the modifier's result with its input pose by `influence`: the foot IK fades out and in with no cliff
	_foot_ik->set_influence(_foot_ik_fade);
	_foot_ik->set_active(_foot_ik_fade > 0.0);
}

// ---------------------------------------------------------------------------------------------------------
// actions

bool PlayerBody::play_action_animation(const StringName &p_name, double p_speed, double p_blend_time, double p_contact_ratio) {
	if (_action_animation != StringName() || !_lib->has_animation(p_name)) {
		return false;
	}
	Ref<Animation> animation = _lib->get_animation(p_name);
	if (animation->get_loop_mode() != Animation::LOOP_NONE) {
		return false;
	}
	_debug_preview_active = false;
	_action_animation = StringName(String("moves/") + String(p_name));
	_action_contact_ratio = p_contact_ratio >= 0.0 ? Math::clamp(p_contact_ratio, 0.0, 1.0) : -1.0;
	_action_contact_emitted = false;
	_play_motion(p_name, p_blend_time, p_speed);
	return true;
}

void PlayerBody::_on_animation_finished(const StringName &p_name) {
	if (p_name == _action_animation) {
		_action_animation = StringName();
		_action_contact_ratio = -1.0;
		_action_contact_emitted = false;
		emit_signal("action_finished", p_name);
	}
}

bool PlayerBody::is_action_active() const {
	return _action_animation != StringName();
}

void PlayerBody::stop_turn_action() {
	if (_action_animation == StringName("moves/unarmed_turn_left") || _action_animation == StringName("moves/unarmed_turn_right")) {
		_action_animation = StringName();
	}
}

void PlayerBody::stop_action(const StringName &p_name) {
	if (_action_animation == StringName(String("moves/") + String(p_name))) {
		_action_animation = StringName();
	}
}

// ---------------------------------------------------------------------------------------------------------
// clip lists

Dictionary PlayerBody::get_animation_groups() const {
	Array gameplay = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (const auto &pair : UAL_GAMEPLAY_NAMES) {
		gameplay.append(StringName(pair[0]));
	}
	for (const auto &pair : UAL2_GAMEPLAY_NAMES) {
		gameplay.append(StringName(pair[0]));
	}
	Array native_group = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (const char *key : CLIP_KEYS) {
		native_group.append(StringName(key));
	}
	Array ual_group = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (const char *name : UAL_EXTRA) {
		ual_group.append(StringName(name));
	}
	Array ual2_group = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (const char *name : UAL2_EXTRA) {
		ual2_group.append(StringName(name));
	}
	Dictionary result;
	result[StringName("Gameplay - Unarmed")] = gameplay;
	result[StringName("MotusMan References")] = native_group;
	result[StringName("Universal Animation Library")] = ual_group;
	result[StringName("Universal Animation Library 2")] = ual2_group;
	return result;
}

StringName PlayerBody::get_animation_source_clip(const StringName &p_name) const {
	const String name = p_name;
	for (const auto &pair : UAL_GAMEPLAY_NAMES) {
		if (name == pair[0]) {
			return StringName(pair[1]);
		}
	}
	for (const auto &pair : UAL2_GAMEPLAY_NAMES) {
		if (name == pair[0]) {
			return StringName(pair[1]);
		}
	}
	if (in_list(UAL_EXTRA, name) || in_list(UAL2_EXTRA, name)) {
		return p_name;
	}
	return StringName();
}

StringName PlayerBody::get_animation_source_pack(const StringName &p_name) const {
	const String name = p_name;
	for (const auto &pair : UAL_GAMEPLAY_NAMES) {
		if (name == pair[0]) {
			return StringName("ual1");
		}
	}
	if (in_list(UAL_EXTRA, name)) {
		return StringName("ual1");
	}
	for (const auto &pair : UAL2_GAMEPLAY_NAMES) {
		if (name == pair[0]) {
			return StringName("ual2");
		}
	}
	if (in_list(UAL2_EXTRA, name)) {
		return StringName("ual2");
	}
	return StringName();
}

// Makes sure an extra clip of the animation packs is in the motion library, retargeted on first use.
bool PlayerBody::ensure_clip(const StringName &p_name) {
	if (_lib->has_animation(p_name)) {
		return true;
	}
	const String name = p_name;
	const bool in_ual2 = in_list(UAL2_EXTRA, name);
	if (!in_ual2 && !in_list(UAL_EXTRA, name)) {
		return false;
	}
	Ref<Animation> retargeted = _retarget_clip(in_ual2 ? UAL2_PATH : UAL_PATH, p_name, _held_pose);
	if (retargeted.is_null()) {
		return false;
	}
	if (name == "OverhandThrow" || name == "Melee_Hook") {
		_flatten_hips_travel(retargeted);
	}
	_lib->add_animation(p_name, retargeted);
	return true;
}

// Some extra clips carry the body forward in the hips track: the horizontal hips travel is taken out (the height stays).
void PlayerBody::_flatten_hips_travel(const Ref<Animation> &p_anim) {
	const String hips_name = String(resolve_bone_name("Hips"));
	for (int track = 0; track < p_anim->get_track_count(); track++) {
		if (p_anim->track_get_type(track) != Animation::TYPE_POSITION_3D) {
			continue;
		}
		const String track_path = String(p_anim->track_get_path(track));
		if (!(track_path.ends_with(String(":") + hips_name) || track_path.ends_with(":root") || track_path.ends_with(":Root"))) { // (the travel is in the hips or in the root bone, depending on the pack)
			continue;
		}
		if (p_anim->track_get_key_count(track) == 0) {
			continue;
		}
		const Vector3 start = p_anim->track_get_key_value(track, 0);
		for (int key = 0; key < p_anim->track_get_key_count(track); key++) {
			const Vector3 value = p_anim->track_get_key_value(track, key);
			p_anim->track_set_key_value(track, key, Vector3(start.x, value.y, start.z));
		}
	}
}

// Debug menu only: play a clip once directly, bypassing update_motion.
void PlayerBody::play_debug_anim(const StringName &p_name, double p_blend_time) {
	const String name = p_name;
	if (!_lib->has_animation(p_name) && (in_list(UAL_EXTRA, name) || in_list(UAL2_EXTRA, name))) {
		anim_player->stop();
		const String source_path = in_list(UAL2_EXTRA, name) ? UAL2_PATH : UAL_PATH;
		_lib->add_animation(p_name, _retarget_clip(source_path, p_name, _held_pose));
	}
	anim_player->play(String("moves/") + name, p_blend_time);
	anim_player->set_speed_scale(1.0);
	_debug_preview_active = true;
}

// ---------------------------------------------------------------------------------------------------------
// the held flashlight and the held item

Dictionary PlayerBody::_load_flashlight_grip_pose() const {
	Ref<FileAccess> file = FileAccess::open(FLASHLIGHT_GRIP_POSE_PATH, FileAccess::READ);
	if (file.is_null()) {
		UtilityFunctions::push_warning("Could not load flashlight grip pose");
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	UtilityFunctions::push_warning("Flashlight grip pose is not valid JSON");
	return Dictionary();
}

void PlayerBody::_setup_held_flashlight() {
	const Dictionary pose_data = _load_flashlight_grip_pose();
	_hand_grip_modifier = memnew(PlayerHandGripModifier);
	Object::cast_to<Node>(_hand_grip_modifier)->set_name("FlashlightGripModifier");
	// bone_rotations_degrees / attachment_bone are authored against canonical role names: resolve_bone_name() translates
	// them to whatever the current skeleton calls the bone, so the grip pose lands on the right joint after a skin swap.
	const Dictionary bone_rotations = pose_data.get("bone_rotations_degrees", Dictionary());
	const Array bone_names = bone_rotations.keys();
	for (int i = 0; i < bone_names.size(); i++) {
		const Array values = bone_rotations[bone_names[i]];
		if (values.size() >= 3) {
			_hand_grip_modifier->call("set_bone_rotation", resolve_bone_name(StringName(String(bone_names[i]))), float_vector(values));
		}
	}
	_hand_grip_modifier->set("active", false);
	skeleton->add_child(Object::cast_to<Node>(_hand_grip_modifier));
	_flashlight_attachment = memnew(BoneAttachment3D);
	_flashlight_attachment->set_name("FlashlightAttachment");
	_flashlight_attachment->set_bone_name(String(resolve_bone_name(StringName(String(pose_data.get("attachment_bone", pose_data.get("hand", String(FLASHLIGHT_HAND))))))));
	skeleton->add_child(_flashlight_attachment);
	Ref<PackedScene> model_scene = ResourceLoader::get_singleton()->load(FLASHLIGHT_MODEL_PATH);
	_flashlight_model = Object::cast_to<Node3D>(model_scene->instantiate());
	_flashlight_model->set_name("FlashlightModel");
	const double object_scale = (double)pose_data.get("object_scale", FLASHLIGHT_MODEL_SCALE);
	_flashlight_model->set_scale(Vector3(1, 1, 1) * object_scale);
	Array position_values = pose_data.get("object_position", pose_data.get("flashlight_position", Array::make(0.02, 0.0, 0.0)));
	Array rotation_values = pose_data.get("object_rotation_degrees", pose_data.get("flashlight_rotation_degrees", Array::make(0.0, 0.0, 0.0)));
	if (position_values.size() < 3) {
		position_values = Array::make(0.02, 0.0, 0.0);
	}
	if (rotation_values.size() < 3) {
		rotation_values = Array::make(0.0, 0.0, 0.0);
	}
	_flashlight_model->set_position(float_vector(position_values));
	_flashlight_model->set_rotation_degrees(float_vector(rotation_values));
	_flashlight_model->set_visible(false);
	_flashlight_attachment->add_child(_flashlight_model);
}

void PlayerBody::set_held_flashlight_visible(bool p_enabled) {
	if (_flashlight_model != nullptr) {
		_flashlight_model->set_visible(p_enabled && _equipped_model == nullptr);
	}
}

void PlayerBody::set_equipped_item(const Variant &p_item) {
	_equipped_item = p_item;
	if (_equipped_attachment != nullptr) {
		memdelete(_equipped_attachment);
		_equipped_attachment = nullptr;
		_equipped_model = nullptr;
	}
	Object *item = as_object(p_item);
	if (item == nullptr) {
		return;
	}
	Ref<PackedScene> world_scene = item->get("world_scene");
	if (world_scene.is_null()) {
		return;
	}
	_equipped_attachment = memnew(BoneAttachment3D);
	_equipped_attachment->set_name("EquippedItemAttachment");
	// item.held_bone is authored as a canonical role name too
	_equipped_attachment->set_bone_name(String(resolve_bone_name(item->get("held_bone"))));
	skeleton->add_child(_equipped_attachment);
	_equipped_model = Object::cast_to<Node3D>(world_scene->instantiate());
	if (_equipped_model == nullptr) {
		memdelete(_equipped_attachment);
		_equipped_attachment = nullptr;
		return;
	}
	_equipped_model->set_name("EquippedItemModel");
	const double held_scale = item->get("held_scale");
	_equipped_model->set_scale(Vector3(1, 1, 1) * held_scale);
	_equipped_model->set_position(item->get("held_position"));
	_equipped_model->set_rotation_degrees(item->get("held_rotation_degrees"));
	_equipped_attachment->add_child(_equipped_model);
	const int held_fit = item->get("held_fit");
	if (held_fit == 3) {
		_fit_palm_held_model(item); // (from the hand's own geometry, not the pose: nothing to refit)
	} else if (held_fit != 0) {
		_held_fit_pending = true; // (and refitted when the character next stands idle)
		_fit_held_model(item);
	}
}

namespace {

// Where a held model sits in the hand bone's frame, from the palm frame at rest and the item's grip data (held_fit 3).
bool palm_fit(Skeleton3D *p_skeleton, Node3D *p_body, Object *p_item, Transform3D &r_out) {
	const Dictionary frame = PlayerHandHoldIKModifier::palm_frame_rest(p_skeleton, p_body);
	const Vector3 model_axis = p_item->call("grip_axis_dir");
	if (frame.is_empty() || model_axis == Vector3()) {
		return false;
	}
	const Vector3 normal = frame["normal"];
	Vector3 fingers = frame["fingers"];
	Vector3 bend = frame["bend"];
	const double tilt_degrees = p_item->get("grip_tilt_degrees");
	if (tilt_degrees != 0.0) { // (the item turned about the palm's normal: the shaft lies diagonally across the palm)
		const Basis tilt(normal, tilt_degrees * 3.14159265358979323846 / 180.0);
		bend = tilt.xform(bend);
		fingers = tilt.xform(fingers);
	}
	const Vector3 model_down = p_item->call("grip_down_dir");
	const Basis model_basis(model_axis, model_down, model_axis.cross(model_down));
	const Basis local_basis = Basis(bend, fingers, bend.cross(fingers)) * model_basis.inverse();
	const double thickness = p_item->call("grip_thickness");
	const double palm_room = p_item->call("grip_palm_room");
	const Vector3 center = (Vector3)frame["surface"] + normal * (thickness + PlayerHandHoldIKModifier::palm_gap() + palm_room) + fingers * PlayerHandHoldIKModifier::palm_shift();
	const double held_scale = p_item->get("held_scale");
	const Vector3 hand_point = p_item->call("grip_hand_point");
	r_out = Transform3D(local_basis * held_scale, center - local_basis.xform(hand_point * held_scale));
	return true;
}

} // namespace

// Item.held_fit 3 (palm): a handle or shaft the fingers close round.
void PlayerBody::_fit_palm_held_model(Object *p_item) {
	Transform3D fitted;
	if (!palm_fit(skeleton, this, p_item, fitted)) {
		return;
	}
	_equipped_model->set_basis(fitted.basis);
	_equipped_model->set_position(fitted.origin);
}

// Where the held model of `item` sits in the hand bone's frame, worked out from the item's data alone.
Transform3D PlayerBody::held_model_in_hand(const Variant &p_item) {
	Object *item = as_object(p_item);
	if (item == nullptr) {
		return Transform3D();
	}
	const int held_fit = item->get("held_fit");
	if (held_fit == 0) {
		const Vector3 rotation_degrees = item->get("held_rotation_degrees");
		const double held_scale = item->get("held_scale");
		return Transform3D(Basis::from_euler(rotation_degrees * (3.14159265358979323846 / 180.0)).scaled(Vector3(1, 1, 1) * held_scale), item->get("held_position"));
	}
	Transform3D fitted;
	if (held_fit != 3 || !palm_fit(skeleton, this, item, fitted)) {
		return Transform3D();
	}
	return fitted;
}

// Item.held_fit 1 (firearm) / 2 (staff): the model's grip point goes to the centre of the knuckles, its axes follow the character's.
void PlayerBody::_fit_held_model(Object *p_item) {
	const int hand = skeleton->find_bone(_equipped_attachment->get_bone_name());
	if (hand < 0) {
		return;
	}
	Transform3D rest_hand = skeleton->get_bone_global_pose(hand);
	rest_hand.basis = rest_hand.basis.orthonormalized();
	Vector3 knuckle_sum;
	int knuckle_count = 0;
	const PackedInt32Array children = skeleton->get_bone_children(hand);
	for (int i = 0; i < children.size(); i++) {
		const String child_name = skeleton->get_bone_name(children[i]).to_lower();
		const char *fingers_list[4] = { "index", "middle", "ring", "pinky" };
		for (const char *finger : fingers_list) {
			if (child_name.contains(finger)) {
				knuckle_sum += skeleton->get_bone_global_pose(children[i]).origin;
				knuckle_count++;
				break;
			}
		}
	}
	Vector3 knuckles = rest_hand.origin + rest_hand.basis.get_column(1) * 0.09; // (no finger bones: a hand length down the bone)
	if (knuckle_count > 0) {
		knuckles = knuckle_sum / (double)knuckle_count;
		knuckles += (knuckles - rest_hand.origin).normalized() * 0.03; // (a little towards the fingers: the handle goes through the curled fingers)
	}
	const Basis to_skeleton = skeleton->get_global_transform().basis.orthonormalized().inverse();
	const Vector3 forward = to_skeleton.xform(get_global_transform().basis.get_column(2)).normalized(); // (the body node faces its +Z: the character's forward)
	const Vector3 up = to_skeleton.xform(Vector3(0, 1, 0)).normalized();
	Basis wanted;
	const int held_fit = p_item->get("held_fit");
	if (held_fit == 2) { // staff: the model's Z axis up, tilted 12 degrees forward
		const double deg12 = 12.0 * 3.14159265358979323846 / 180.0;
		const Vector3 axis = (-up * Math::cos(deg12) + forward * Math::sin(deg12)).normalized(); // (the leather end of the model, +Z, points down: the stick stands in the fist with its long end up)
		const Vector3 side = axis.cross(forward).normalized();
		wanted = Basis(side, axis.cross(side).normalized(), axis);
	} else { // firearm: model -Z forward, +Y up
		const Vector3 y_axis = up;
		const Vector3 z_axis = -forward;
		const Vector3 x_axis = y_axis.cross(z_axis).normalized();
		wanted = Basis(x_axis, z_axis.cross(x_axis).normalized(), z_axis);
	}
	const Basis local_basis = rest_hand.basis.inverse() * wanted;
	const double held_scale = p_item->get("held_scale");
	const Vector3 grip_point = p_item->call("grip_point");
	_equipped_model->set_basis(local_basis * held_scale);
	_equipped_model->set_position(rest_hand.affine_inverse().xform(knuckles) - local_basis.xform(grip_point * held_scale));
}

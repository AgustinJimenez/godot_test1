#include "player_climb_native.h"
#include "gvhmr_pack_native.h"
#include "climb_clips_native.h"
#include "climb_faces_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <vector>
#include <cmath>

using namespace godot;

namespace {
inline double smooth(double a, double b, double x) {
	if (a == b) {
		return x < a ? 0.0 : 1.0;
	}
	const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}
inline double toward(double from, double to, double delta) {
	return std::abs(to - from) <= delta ? to : from + (to > from ? delta : -delta);
}
inline double angle_diff(double from, double to) {
	const double d = std::fmod(to - from, Math_TAU);
	return std::fmod(2.0 * d, Math_TAU) - d;
}
inline double clampd(double v, double a, double b) {
	return std::clamp(v, a, b);
}
Input *inp() {
	return Input::get_singleton();
}
inline bool is_null_variant(const Variant &v) {
	return v.get_type() == Variant::NIL || (v.get_type() == Variant::OBJECT && Object::cast_to<Object>(v) == nullptr);
}
StringName S_jump() {
	return StringName("jump");
}
StringName S_crouch() {
	return StringName("crouch");
}
StringName S_sprint() {
	return StringName("sprint");
}
} // namespace

#define SN(x) StringName(x)
// clip names of ClimbClips (the script's constants)
#define CLIP_IDLE StringName("climb_hang_idle")
#define CLIP_GRAB StringName("climb_hang_grab")
#define CLIP_UP StringName("climb_up")
#define CLIP_DOWN StringName("climb_down")
#define CLIP_BRACED StringName("climb_stand_grab")

static const char *GENERATED_CLIPS[] = { "HY_LeapUp_s0", "HY_LeapForward_s0", "HY_LeapSideRight_s0", "HY_LeapSideLeft_s0", "HY_VaultLow_s0", "HY_VaultWaist_s0", "HY_WallRun_s0", "HY_SlideFeet_s0", "HY_PoleUp_s0", "HY_FallCatch_s0", "HY_HardLand_s0", "HY_HangIdleA_s0", "HY_SlideLow_s2", "HY_RopeC_s0", "HY_SlipOneHand_s0", "HY_HangSwing_s0", "HY_HangTired_s0", "HY_ZipHang_s3", "HY_RopeSwing_s2", "HY_WallUpA_s0", "HY_WallDownR_s1", "HY_BeamWalk_s2", "HY_BeamIdle_s3" };

PlayerClimb::PlayerClimb() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	grab_mode = String(ps->get_setting("gameplay/climb/air_grab_mode", "auto")).to_lower() == "key" ? KEY : AUTO;
	grab_key_action = StringName(String(ps->get_setting("gameplay/climb/air_grab_action", "jump")));
	grip_enabled = ps->get_setting("gameplay/climb/grip_loss", false);
	_foot_ik_drops.resize(2);
	_foot_ik_drops[0] = 0.0;
	_foot_ik_drops[1] = 0.0;
}

// ---------------------------------------------------------------- bindings

void PlayerClimb::_bind_methods() {
	BIND_ENUM_CONSTANT(FREE);
	BIND_ENUM_CONSTANT(HANG);
	BIND_ENUM_CONSTANT(MANTLE);
	BIND_ENUM_CONSTANT(WALL);
	BIND_ENUM_CONSTANT(HOP);
	BIND_ENUM_CONSTANT(VAULT);
	BIND_ENUM_CONSTANT(WALLRUN);
	BIND_ENUM_CONSTANT(SLIDE);
	BIND_ENUM_CONSTANT(POLE);
	BIND_ENUM_CONSTANT(ZIP);
	BIND_ENUM_CONSTANT(COVER);
	BIND_ENUM_CONSTANT(BAR);
	BIND_ENUM_CONSTANT(SWING);
	BIND_ENUM_CONSTANT(AUTO);
	BIND_ENUM_CONSTANT(KEY);

	ClassDB::bind_method(D_METHOD("setup", "player", "hand_modifier"), &PlayerClimb::setup);
	ClassDB::bind_method(D_METHOD("update", "delta"), &PlayerClimb::update);
	ClassDB::bind_method(D_METHOD("ready_for_input"), &PlayerClimb::ready_for_input);
	ClassDB::bind_method(D_METHOD("face", "direction", "delta"), &PlayerClimb::face);
	ClassDB::bind_method(D_METHOD("animate", "delta"), &PlayerClimb::animate);
	ClassDB::bind_method(D_METHOD("movement_override"), &PlayerClimb::movement_override);
	ClassDB::bind_method(D_METHOD("hang_drop"), &PlayerClimb::hang_drop);
	ClassDB::bind_method(D_METHOD("release"), &PlayerClimb::release);
	ClassDB::bind_method(D_METHOD("is_active"), &PlayerClimb::is_active);
	ClassDB::bind_method(D_METHOD("wants_crouch"), &PlayerClimb::wants_crouch);
	ClassDB::bind_method(D_METHOD("balance_animate"), &PlayerClimb::balance_animate);
	ClassDB::bind_method(D_METHOD("use_clips", "wrist_hang", "wrist_up", "hang_back", "hand_home"), &PlayerClimb::use_clips, DEFVAL(WRIST_HANG), DEFVAL(WRIST_UP), DEFVAL(HANG_BACK), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("_hang_position"), &PlayerClimb::_hang_position);
	ClassDB::bind_method(D_METHOD("_hand_lift", "side"), &PlayerClimb::_hand_lift);
	ClassDB::bind_method(D_METHOD("_drop_ledge", "anywhere"), &PlayerClimb::_drop_ledge, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("_catch", "ledge"), &PlayerClimb::_catch);
	ClassDB::bind_method(D_METHOD("_begin_adapt", "impact", "scale"), &PlayerClimb::_begin_adapt, DEFVAL(1.0));
	ClassDB::bind_method(D_METHOD("_leap_clip_for", "direction"), &PlayerClimb::_leap_clip_for);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("hand_back"), &PlayerClimb::hand_back);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("shoulder_back"), &PlayerClimb::shoulder_back);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("knee_side"), &PlayerClimb::knee_side);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("knee_into"), &PlayerClimb::knee_into);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("hang_back_const"), &PlayerClimb::hang_back_const);
	ClassDB::bind_static_method("PlayerClimb", D_METHOD("slip_time"), &PlayerClimb::slip_time);

	// objects
	ClassDB::bind_method(D_METHOD("get_hands"), &PlayerClimb::get_hands);
	ClassDB::bind_method(D_METHOD("set_hands", "hands"), &PlayerClimb::set_hands);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hands"), "set_hands", "get_hands");
	ClassDB::bind_method(D_METHOD("get_ledge_hands"), &PlayerClimb::get_ledge_hands);
	ClassDB::bind_method(D_METHOD("set_ledge_hands", "hands"), &PlayerClimb::set_ledge_hands);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "ledge_hands"), "set_ledge_hands", "get_ledge_hands");
	ClassDB::bind_method(D_METHOD("get_player"), &PlayerClimb::get_player);
	ClassDB::bind_method(D_METHOD("set_player", "player"), &PlayerClimb::set_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_player"), "set_player", "get_player");
	ClassDB::bind_method(D_METHOD("get__swing_rope"), &PlayerClimb::get_swing_rope_obj);
	ClassDB::bind_method(D_METHOD("set__swing_rope", "rope"), &PlayerClimb::set_swing_rope);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_swing_rope"), "set__swing_rope", "get__swing_rope");

	// computed from the core
	ClassDB::bind_method(D_METHOD("get__motion"), &PlayerClimb::get__motion);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_motion"), "", "get__motion");
	ClassDB::bind_method(D_METHOD("get__shimmy_lift"), &PlayerClimb::get__shimmy_lift);
	ClassDB::bind_method(D_METHOD("set__shimmy_lift", "v"), &PlayerClimb::set__shimmy_lift);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_shimmy_lift"), "set__shimmy_lift", "get__shimmy_lift");
	ClassDB::bind_method(D_METHOD("get__slide_asked"), &PlayerClimb::get__slide_asked);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_slide_asked"), "", "get__slide_asked");
	ClassDB::bind_method(D_METHOD("get__drop_asked"), &PlayerClimb::get__drop_asked);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_drop_asked"), "", "get__drop_asked");
	ClassDB::bind_method(D_METHOD("get__lean_asked"), &PlayerClimb::get__lean_asked);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_lean_asked"), "", "get__lean_asked");
	ClassDB::bind_method(D_METHOD("get__mantle_pull"), &PlayerClimb::get__mantle_pull);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_mantle_pull"), "", "get__mantle_pull");
	ClassDB::bind_method(D_METHOD("get__slip_age"), &PlayerClimb::get__slip_age);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_slip_age"), "", "get__slip_age");
	ClassDB::bind_method(D_METHOD("get__hint_amount"), &PlayerClimb::get__hint_amount);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_hint_amount"), "", "get__hint_amount");
	ClassDB::bind_method(D_METHOD("get__hint_side"), &PlayerClimb::get__hint_side);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "_hint_side"), "", "get__hint_side");
	ClassDB::bind_method(D_METHOD("get__look_mult"), &PlayerClimb::get__look_mult);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_look_mult"), "", "get__look_mult");
	ClassDB::bind_method(D_METHOD("get__hop_to"), &PlayerClimb::get__hop_to);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_hop_to"), "", "get__hop_to");
	ClassDB::bind_method(D_METHOD("get__hop_t"), &PlayerClimb::get__hop_t);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_hop_t"), "", "get__hop_t");
	ClassDB::bind_method(D_METHOD("get__hop_dir"), &PlayerClimb::get__hop_dir);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "_hop_dir"), "", "get__hop_dir");
	ClassDB::bind_method(D_METHOD("get__adapt_len"), &PlayerClimb::get__adapt_len);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_adapt_len"), "", "get__adapt_len");
	ClassDB::bind_method(D_METHOD("get__regrip"), &PlayerClimb::get__regrip);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_regrip"), "", "get__regrip");

#define PC_PROP(VT, N) \
	ClassDB::bind_method(D_METHOD("get_" #N), &PlayerClimb::get_##N); \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &PlayerClimb::set_##N); \
	ADD_PROPERTY(PropertyInfo(VT, #N), "set_" #N, "get_" #N);
	PC_PROP(Variant::INT, state)
	PC_PROP(Variant::BOOL, enabled)
	PC_PROP(Variant::BOOL, motion_enabled)
	PC_PROP(Variant::INT, grab_mode)
	PC_PROP(Variant::STRING_NAME, grab_key_action)
	PC_PROP(Variant::BOOL, anticipate_enabled)
	PC_PROP(Variant::BOOL, anticipating)
	PC_PROP(Variant::FLOAT, predicted_eta)
	PC_PROP(Variant::INT, anticipated_frames)
	PC_PROP(Variant::FLOAT, weight_at_catch)
	PC_PROP(Variant::DICTIONARY, _pred_ledge)
	PC_PROP(Variant::INT, _pred_frame)
	PC_PROP(Variant::NIL, feet)
	PC_PROP(Variant::DICTIONARY, _hold_targets)
	PC_PROP(Variant::FLOAT, _last_delta)
	PC_PROP(Variant::DICTIONARY, _ledge)
	PC_PROP(Variant::FLOAT, _time)
	PC_PROP(Variant::VECTOR3, _from)
	PC_PROP(Variant::FLOAT, _cooldown)
	PC_PROP(Variant::FLOAT, _hang_drop)
	PC_PROP(Variant::NIL, _wall)
	PC_PROP(Variant::NIL, balance)
	PC_PROP(Variant::NIL, shuffle)
	PC_PROP(Variant::FLOAT, _down_time)
	PC_PROP(Variant::BOOL, clips_ok)
	PC_PROP(Variant::FLOAT, _hang_back)
	PC_PROP(Variant::FLOAT, _wrist_up)
	PC_PROP(Variant::FLOAT, _foot_ik_weight)
	PC_PROP(Variant::STRING_NAME, _clip)
	PC_PROP(Variant::BOOL, _grab_pending)
	PC_PROP(Variant::BOOL, _reverse)
	PC_PROP(Variant::VECTOR3, _origin)
	PC_PROP(Variant::BOOL, _stand_grab)
	PC_PROP(Variant::BOOL, free_climb_enabled)
	PC_PROP(Variant::INT, hops_made)
	PC_PROP(Variant::BOOL, continuous_hop)
	PC_PROP(Variant::BOOL, grip_enabled)
	PC_PROP(Variant::NIL, grip)
	PC_PROP(Variant::NIL, _states)
	PC_PROP(Variant::NIL, core)
	PC_PROP(Variant::INT, slips_made)
	PC_PROP(Variant::BOOL, slip_clip_enabled)
	PC_PROP(Variant::INT, grip_falls)
	PC_PROP(Variant::BOOL, corners_enabled)
	PC_PROP(Variant::INT, corners_made)
	PC_PROP(Variant::BOOL, leap_enabled)
	PC_PROP(Variant::INT, leaps_made)
	PC_PROP(Variant::STRING, leap_reject)
	PC_PROP(Variant::DICTIONARY, _leap_target)
	PC_PROP(Variant::FLOAT, _leap_total)
	PC_PROP(Variant::FLOAT, _leap_time)
	PC_PROP(Variant::FLOAT, _jump_held)
	PC_PROP(Variant::BOOL, hint_enabled)
	PC_PROP(Variant::FLOAT, _hang_blend)
	PC_PROP(Variant::BOOL, _hands_ready)
	PC_PROP(Variant::FLOAT, _foot_head)
	PC_PROP(Variant::FLOAT, _hang_mix)
	PC_PROP(Variant::FLOAT, _ik_blend)
	PC_PROP(Variant::BOOL, _fade_out)
	PC_PROP(Variant::FLOAT, _hand_weight)
	PC_PROP(Variant::FLOAT, _foot_weight)
	PC_PROP(Variant::BOOL, hang_variants_enabled)
	PC_PROP(Variant::INT, hang_variants_played)
	PC_PROP(Variant::STRING_NAME, _variant_clip)
	PC_PROP(Variant::FLOAT, _variant_until)
	PC_PROP(Variant::FLOAT, _variant_next)
	PC_PROP(Variant::BOOL, vault_enabled)
	PC_PROP(Variant::INT, vaults_made)
	PC_PROP(Variant::DICTIONARY, _vault)
	PC_PROP(Variant::VECTOR3, _vault_from)
	PC_PROP(Variant::FLOAT, _vault_len)
	PC_PROP(Variant::STRING_NAME, _vault_clip)
	PC_PROP(Variant::BOOL, cover_enabled)
	PC_PROP(Variant::INT, covers_taken)
	PC_PROP(Variant::DICTIONARY, _cover)
	PC_PROP(Variant::BOOL, _cover_ledge)
	PC_PROP(Variant::INT, ledge_walks)
	PC_PROP(Variant::INT, cover_peeks)
	PC_PROP(Variant::BOOL, _cover_peeking)
	PC_PROP(Variant::BOOL, zipline_enabled)
	PC_PROP(Variant::INT, ziplines_ridden)
	PC_PROP(Variant::NIL, _overhead)
	PC_PROP(Variant::BOOL, swing_enabled)
	PC_PROP(Variant::INT, swings_made)
	PC_PROP(Variant::FLOAT, swing_peak)
	PC_PROP(Variant::FLOAT, swing_theta)
	PC_PROP(Variant::FLOAT, swing_length)
	PC_PROP(Variant::BOOL, swing_climbing)
	PC_PROP(Variant::INT, _swing_pin)
	PC_PROP(Variant::BOOL, bars_enabled)
	PC_PROP(Variant::INT, bars_grabbed)
	PC_PROP(Variant::STRING_NAME, _bar_clip)
	PC_PROP(Variant::BOOL, pole_enabled)
	PC_PROP(Variant::INT, poles_made)
	PC_PROP(Variant::DICTIONARY, _pole)
	PC_PROP(Variant::STRING_NAME, _pole_clip)
	PC_PROP(Variant::BOOL, slide_enabled)
	PC_PROP(Variant::INT, slides_made)
	PC_PROP(Variant::VECTOR3, _slide_dir)
	PC_PROP(Variant::BOOL, wall_run_enabled)
	PC_PROP(Variant::INT, wall_runs_made)
	PC_PROP(Variant::BOOL, generated_clips_enabled)
	PC_PROP(Variant::BOOL, wall_clips_enabled)
	PC_PROP(Variant::BOOL, _generated_ok)
	PC_PROP(Variant::STRING_NAME, _leap_clip)
	PC_PROP(Variant::STRING_NAME, _catch_clip)
	PC_PROP(Variant::INT, fall_catches)
	PC_PROP(Variant::BOOL, beam_clips_enabled)
#undef PC_PROP
}

// ---------------------------------------------------------------- helpers

Object *PlayerClimb::get_player() const { return ObjectDB::get_instance(player_id_); }
void PlayerClimb::set_player(Object *p_player) { player_id_ = p_player ? p_player->get_instance_id() : ObjectID(); }
Object *PlayerClimb::get_hands() const { return ObjectDB::get_instance(hands_id_); }
void PlayerClimb::set_hands(Object *p_hands) { hands_id_ = p_hands ? p_hands->get_instance_id() : ObjectID(); }
Object *PlayerClimb::get_ledge_hands() const { return ObjectDB::get_instance(ledge_hands_id_); }
void PlayerClimb::set_ledge_hands(Object *p_hands) { ledge_hands_id_ = p_hands ? p_hands->get_instance_id() : ObjectID(); }
Object *PlayerClimb::get_swing_rope_obj() const { return ObjectDB::get_instance(swing_rope_id_); }
void PlayerClimb::set_swing_rope(Object *p_rope) { swing_rope_id_ = p_rope ? p_rope->get_instance_id() : ObjectID(); }

Object *PlayerClimb::player_obj() const { return get_player(); }
CharacterBody3D *PlayerClimb::pl() const { return Object::cast_to<CharacterBody3D>(get_player()); }
Object *PlayerClimb::body_obj() const {
	Object *p = player_obj();
	return p ? Object::cast_to<Object>((Object *)p->get("body")) : nullptr;
}
Object *PlayerClimb::anim_obj() const {
	Object *b = body_obj();
	return b ? (Object *)b->get("anim_player") : nullptr;
}
bool PlayerClimb::has_move_clip(const String &p_name) const {
	Object *a = anim_obj();
	return a && bool(a->call("has_animation", String("moves/") + p_name));
}
void PlayerClimb::play_move(const String &p_name, double p_blend, double p_speed) {
	Object *a = anim_obj();
	if (a) {
		a->call("play", String("moves/") + p_name, p_blend, p_speed);
	}
}
void PlayerClimb::exit_blend(int p_msec, bool p_time_too, double p_time) {
	Object *b = body_obj();
	if (!b) {
		return;
	}
	b->set("climb_exit_blend_until_msec", (int64_t)Time::get_singleton()->get_ticks_msec() + p_msec);
	if (p_time_too) {
		b->set("climb_exit_blend_time", p_time);
	}
	b->set("_airborne", false);
}
TypedArray<RID> PlayerClimb::exclude() const {
	TypedArray<RID> a;
	a.push_back(pl()->get_rid());
	return a;
}
Vector2 PlayerClimb::input_vector() {
	Vector2 v = inp()->get_vector("move_left", "move_right", "move_forward", "move_back");
	Variant o = movement_override();
	if (o.get_type() == Variant::VECTOR2) {
		v = o;
	}
	return v;
}
Variant PlayerClimb::hands_get(const StringName &p_name) const {
	Object *h = get_hands();
	return h ? h->get(p_name) : Variant();
}
void PlayerClimb::hands_set(const StringName &p_name, const Variant &p_value) {
	Object *h = get_hands();
	if (h) {
		h->set(p_name, p_value);
	}
}
Vector3 PlayerClimb::right_of(const Vector3 &p_normal) const {
	return (-p_normal).cross(Vector3(0, 1, 0)).normalized();
}
Variant PlayerClimb::new_script_object(const String &p_path) {
	Ref<Resource> r = ResourceLoader::get_singleton()->load(p_path);
	if (r.is_null()) {
		return Variant();
	}
	return r->call("new");
}
double PlayerClimb::script_const_double(const Variant &p_object, const StringName &p_name, double p_default) const {
	Object *o = p_object;
	if (!o) {
		return p_default;
	}
	Variant s = o->get_script();
	Ref<Script> script = s;
	if (script.is_null()) {
		return p_default;
	}
	Dictionary m = script->get_script_constant_map();
	return m.has(p_name) ? double(m[p_name]) : p_default;
}
double PlayerClimb::clips_length(const StringName &p_clip) {
	const double len = ClimbClips::length(p_clip);
	return len > 0.0 ? len : 1.0;
}
Vector3 PlayerClimb::clips_path(const StringName &p_clip, double p_time) {
	return ClimbClips::path(p_clip, p_time);
}

static Ref<RefCounted> *s_probe = nullptr; // (leaked on purpose: a static Ref would release after the engine is gone)
Object *PlayerClimb::probe() {
	if (s_probe == nullptr) {
		s_probe = memnew(Ref<RefCounted>);
	}
	if (s_probe->is_null() && ClassDB::class_exists("ClimbProbeNative")) {
		*s_probe = ClassDB::instantiate("ClimbProbeNative");
	}
	return s_probe->ptr();
}
Variant PlayerClimb::probe_call(const StringName &p_method, const Array &p_args) {
	Object *n = probe();
	return n ? n->callv(p_method, p_args) : Variant();
}
Dictionary PlayerClimb::probe_find(const Vector3 &p_feet, const Vector3 &p_forward) {
	Array a;
	a.push_back(pl()->get_world_3d());
	a.push_back(p_feet);
	a.push_back(p_forward);
	a.push_back((int64_t)pl()->get_collision_mask());
	a.push_back(exclude());
	Variant r = probe_call("find", a);
	return r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
}
Dictionary PlayerClimb::probe_find_next(const Dictionary &p_ledge, const Vector2 &p_direction, double p_scale) {
	if (p_direction.length_squared() < 0.01) {
		return Dictionary();
	}
	Array a;
	a.push_back(pl()->get_world_3d());
	a.push_back(p_ledge);
	a.push_back(p_direction);
	a.push_back((int64_t)pl()->get_collision_mask());
	a.push_back(exclude());
	a.push_back(p_scale);
	Variant r = probe_call("find_next", a);
	return r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
}

// ---------------------------------------------------------------- setup and update

PlayerClimb *PlayerClimb::setup(Object *p_player, Object *p_hands) {
	set_player(p_player);
	set_hands(p_hands);
	feet = ClassDB::instantiate("ClimbFootSteps");
	shuffle = ClassDB::instantiate("ClimbHandShuffle");
	if (ClassDB::class_exists("ClimbOverheadNative")) {
		_overhead = ClassDB::instantiate("ClimbOverheadNative");
	}
	{
		Object *f = feet;
		Object *s = shuffle;
		if (f && s) {
			f->set("rng", s->get("rng")); // (one source of chance: a seed repeats the shimmy and the legs)
		}
	}
	_wall = ClassDB::instantiate("ClimbWall");
	if (Object *w = _wall) {
		w->call("setup", this, p_player);
	}
	add_generated_clips();
	if (ClassDB::class_exists("ClimbStatesNative")) {
		_states = ClassDB::instantiate("ClimbStatesNative"); // (the vault, zipline, pole and wall run keep their state here, in C++: without the library those four are off)
	}
	if (ClassDB::class_exists("ClimbGripNative")) {
		grip = ClassDB::instantiate("ClimbGripNative");
		Object *g = grip;
		g->call("set_seed", 7);
	}
	if (ClassDB::class_exists("ClimbHangNative") && _overhead.get_type() != Variant::NIL && ClassDB::class_exists("ClimbBalanceNative")) {
		core = ClassDB::instantiate("ClimbHangNative");
		Object *c = core;
		Object *s = shuffle;
		Object *f = feet;
		c->call("setup", s->get("native"), f->get("native"));
	} else {
		enabled = false; // (no native library: no climbing at all)
		UtilityFunctions::push_warning("PlayerClimb: the planet_crust library is not loaded, climbing is off");
	}
	{
		Variant b = ClassDB::instantiate("PlayerBalance");
		balance = b;
		Object *bo = balance;
		if (bo) {
			bo->call("setup", p_player, p_hands);
		}
	}
	Object *h = p_hands;
	const double reach = double(h->call("arm_reach")) * REACH_FRACTION;
	const double across = SHOULDER_BACK + HAND_BACK + SHOULDER_BEHIND; // shoulder to hand, horizontally
	_hang_drop = double(h->call("shoulder_height")) + std::sqrt(std::max(reach * reach - across * across, 0.01));
	return this;
}

// True while climbing owns the player this physics frame.
bool PlayerClimb::update(double p_delta) {
	Object *bal = balance;
	auto balance_busy = [&](bool p_with_arms) {
		if (!bal) {
			return false;
		}
		const bool a = bool(bal->get("balancing")) || bool(bal->get("turning")) || double(bal->get("wobble")) > 0.0;
		return p_with_arms ? (a || double(bal->get("arm_weight")) > 0.0) : a;
	};
	if (!enabled || get_player() == nullptr) {
		if (bal && get_player() != nullptr && balance_busy(false)) {
			bal->call("reset"); // (the climb is off: the walk speed it slowed on a beam comes back)
		}
		return false;
	}
	if (state != FREE && bal && balance_busy(true)) {
		bal->call("reset"); // (another state has the body: the beam's slow walk, pivot and flailing arms end with it)
	}
	_cooldown = std::max(_cooldown - p_delta, 0.0);
	foot_ik_hold(state != FREE || _fade_out || anticipating);
	Object *h = get_hands();
	switch (state) {
		case FREE: {
			if (bal) {
				bal->call("update", p_delta);
			}
			if (grip.get_type() != Variant::NIL && grip_enabled && pl()->is_on_floor()) {
				Object *g = grip;
				g->call("update", p_delta, false);
			}
			if (!_leap_target.is_empty() && leap_flight(p_delta)) {
				weight_at_catch = h ? double(h->get("weight")) : 0.0;
				anticipating = false;
				return true;
			}
			anticipate(p_delta);
			if (try_cover() || try_zipline() || try_bar() || try_swing() || try_pole() || try_slide() || try_wall_run(p_delta) || try_vault() || try_drop_to_hang() || try_stand_grab() || try_grab()) {
				weight_at_catch = h ? double(h->get("weight")) : 0.0;
				anticipating = false;
				return true;
			}
			fade_out_step(p_delta);
			return false;
		}
		case HANG:
			hang(p_delta);
			break;
		case MANTLE:
			mantle(p_delta);
			break;
		case WALL:
			on_wall(p_delta);
			break;
		case HOP:
			hop_step(p_delta);
			break;
		case VAULT:
			vault_step(p_delta);
			break;
		case WALLRUN:
			wall_run_step(p_delta);
			break;
		case SLIDE:
			slide_step(p_delta);
			break;
		case POLE:
			pole_step(p_delta);
			break;
		case ZIP:
			zip_step(p_delta);
			break;
		case COVER:
			cover_step(p_delta);
			break;
		case BAR:
			bar_step(p_delta);
			break;
		case SWING:
			swing_step(p_delta);
			break;
		default:
			break;
	}
	if (state != FREE) { // (a handler may have let go in this very frame: its fade-out is next frame's)
		fade_in_step(p_delta);
	}
	return true;
}

// The foot IK plants feet on whatever is under them (the ledge top, the floor): it gives way to the climb's own IK as that fades in and comes back as it fades out. Its pelvis drop is held at zero meanwhile.
void PlayerClimb::foot_ik_hold(bool p_hold) {
	Object *p = player_obj();
	Object *skel = p ? (Object *)p->get("skeleton") : nullptr;
	Node *skeleton = Object::cast_to<Node>(skel);
	if (!skeleton) {
		return;
	}
	Node *v2 = skeleton->get_node_or_null("FootIKV2");
	if (!v2) {
		return;
	}
	if (p_hold && _foot_ik_weight < 0.0) {
		_foot_ik_weight = v2->get("weight");
		_foot_ik_drops[0] = v2->get("max_pelvis_drop");
		_foot_ik_drops[1] = v2->get("moving_pelvis_drop");
	}
	if (_foot_ik_weight < 0.0) {
		return;
	}
	v2->set("weight", _foot_ik_weight * (1.0 - _ik_blend));
	if (p_hold) {
		v2->set("max_pelvis_drop", 0.0);
		v2->set("moving_pelvis_drop", 0.0);
	}
	if (!p_hold && _ik_blend <= 0.0) {
		v2->set("weight", _foot_ik_weight);
		v2->set("max_pelvis_drop", _foot_ik_drops[0]);
		v2->set("moving_pelvis_drop", _foot_ik_drops[1]);
		_foot_ik_weight = -1.0;
	}
}

// The climb's own frame is done: what it asked of the IK is scaled by how far the fade has come.
void PlayerClimb::fade_in_step(double p_delta) {
	_fade_out = false;
	_ik_blend = toward(_ik_blend, 1.0, p_delta / IK_FADE);
	Object *h = get_hands();
	if (!h) {
		return;
	}
	_hand_weight = h->get("weight");
	_foot_weight = h->get("foot_weight");
	h->set("weight", _hand_weight * _ik_blend);
	h->set("foot_weight", _foot_weight * _ik_blend);
}

// After the climb: the hands and feet let go over IK_FADE instead of in one frame.
void PlayerClimb::fade_out_step(double p_delta) {
	Object *h = get_hands();
	if (!_fade_out || !h) {
		return;
	}
	_ik_blend = toward(_ik_blend, 0.0, p_delta / IK_FADE);
	h->set("weight", _hand_weight * _ik_blend);
	h->set("foot_weight", _foot_weight * _ik_blend);
	if (_ik_blend <= 0.0) {
		_fade_out = false;
		h->set("weight", 0.0);
		Dictionary t = h->get("targets");
		t.clear();
		h->set("foot_weight", 0.0);
		Dictionary ft = h->get("foot_targets");
		ft.clear();
	}
}

// Jump at a wall while standing, the ledge in reach of the arms: the body crouches, springs and catches it (the reach clip), then rises into the hang.
bool PlayerClimb::try_stand_grab() {
	CharacterBody3D *p = pl();
	if (!clips_ok || _cooldown > 0.0 || !p->is_on_floor() || !inp()->is_action_just_pressed(S_jump())) {
		return false;
	}
	const Vector3 v = p->get_velocity();
	if (Vector3(v.x, 0.0, v.z).length() > STAND_GRAB_MAX_SPEED) {
		return false;
	}
	Dictionary ledge = probe_find(p->get_global_position(), -p->get_global_transform().basis.get_column(2));
	if (ledge.is_empty()) {
		return false;
	}
	const double rise = double(ledge["top"]) - p->get_global_position().y;
	if (rise < STAND_GRAB_MIN || rise > STAND_GRAB_MAX) {
		return false;
	}
	_ledge = ledge;
	_from = p->get_global_position();
	_time = 0.0;
	_foot_head = 0.0;
	_hands_ready = false;
	_hang_blend = STAND_HANG_BLEND;
	_stand_grab = true;
	_hang_mix = 0.0;
	const double u = Vector3(_ledge["point"]).dot(right_of(_ledge["normal"]));
	Object *s = shuffle;
	Object *f = feet;
	s->call("reset", u);
	f->call("reset", u);
	f->set("stance", 1.0); // (the standing grab sets the toes on the wall as it springs)
	_reverse = false;
	_grab_pending = false;
	_clip = StringName();
	state = MANTLE;
	p->set_velocity(Vector3());
	return true;
}

bool PlayerClimb::grab_allowed() {
	return grab_mode == AUTO || inp()->is_action_pressed(grab_key_action);
}

// The way a mid-air catch looks for the ledge: the way the body flies, not the way it looks (unless it hardly moves sideways).
Vector3 PlayerClimb::grab_forward(const Vector3 &p_velocity) {
	const Vector3 flat(p_velocity.x, 0.0, p_velocity.z);
	return flat.length() > 0.5 ? flat.normalized() : -pl()->get_global_transform().basis.get_column(2);
}

Dictionary PlayerClimb::predict_grab() {
	CharacterBody3D *p = pl();
	Object *c = core;
	Variant r = c->call("predict_grab", p->get_world_3d(), p->get_global_position(), p->get_velocity(), grab_forward(p->get_velocity()), p->get_gravity(), PREDICT_STEP, PREDICT_HORIZON, GRAB_SPEED_Y,
			(int64_t)p->get_collision_mask(), exclude());
	return r;
}

// In the air: when the jump is going to catch a ledge the arms rise toward it first, more as the catch comes.
void PlayerClimb::anticipate(double p_delta) {
	Object *h = get_hands();
	const bool want = anticipate_enabled && !pl()->is_on_floor() && _cooldown <= 0.0 && grab_allowed() && h != nullptr;
	if (want) {
		_pred_frame += 1;
		if (_pred_frame % PREDICT_EVERY == 0) {
			Dictionary found = predict_grab();
			_pred_ledge = found.get("ledge", Dictionary());
			predicted_eta = double(found.get("eta", -1.0));
		} else if (predicted_eta >= 0.0) {
			predicted_eta = std::max(predicted_eta - p_delta, 0.0);
		}
	} else {
		_pred_ledge = Dictionary();
		predicted_eta = -1.0;
	}
	const bool reaching = !_pred_ledge.is_empty() && predicted_eta <= ANTICIPATE_TIME;
	if (reaching) {
		if (!anticipating) {
			anticipating = true;
			anticipated_frames = 0;
			_hands_ready = false;
		}
		anticipated_frames += 1;
		_ledge = _pred_ledge;
		_foot_head = 0.0;
		const Vector3 right = right_of(_ledge["normal"]);
		Object *s = shuffle;
		s->call("reset", Vector3(_ledge["point"]).dot(right));
		_hand_weight = 1.0;
		_ik_blend = toward(_ik_blend, ANTICIPATE_MAX * smooth(ANTICIPATE_TIME, ANTICIPATE_TIME * 0.25, predicted_eta), ANTICIPATE_RATE * p_delta);
		place_hands(1.0);
		h->set("weight", _hand_weight * _ik_blend);
		h->set("foot_weight", 0.0);
		Dictionary ft = h->get("foot_targets");
		ft.clear();
	} else if (anticipating) {
		anticipating = false;
		_fade_out = _ik_blend > 0.0; // (the jump ends in no catch after all: the hands let go as after a climb)
		_hand_weight = 1.0;
	}
}

// A gap leap in the air: the body faces the wall it goes to, the arms rise toward the edge as it comes, and the catch is the edge aimed for.
bool PlayerClimb::leap_flight(double p_delta) {
	CharacterBody3D *p = pl();
	_leap_time += p_delta;
	if (_leap_clip != StringName() && _leap_time <= p_delta * 1.5) { // (the first frame of the flight: the generated leap clip, run quicker than it was made)
		Object *a = anim_obj();
		a->call("play", String("moves/") + String(_leap_clip), 0.12, 1.8);
	}
	Dictionary target = _leap_target;
	const Vector3 normal = target["normal"];
	face(-normal, p_delta);
	const double remaining = _leap_total - _leap_time;
	const Vector3 target_body = hang_place_of(target);
	const double near = p->get_global_position().distance_to(target_body);
	if (p->is_on_floor() && _leap_time > 0.1) { // (landed short on the ground: no catch)
		_leap_target = Dictionary();
		anticipating = false;
		return false;
	}
	if (remaining <= 0.0 || near < LEAP_CATCH_DISTANCE) {
		_leap_target = Dictionary();
		_catch(target);
		return true;
	}
	if (_leap_time > _leap_total + 0.45) {
		_leap_target = Dictionary();
		return false;
	}
	Object *h = get_hands();
	if (h) { // (the arms reach for the edge, more as it comes: the same fade the jump catch uses)
		_pred_ledge = target;
		predicted_eta = remaining;
		if (remaining <= ANTICIPATE_TIME) {
			if (!anticipating) {
				anticipating = true;
				anticipated_frames = 0;
				_hands_ready = false;
			}
			anticipated_frames += 1;
			_ledge = target;
			_foot_head = 0.0;
			const Vector3 right = right_of(normal);
			Object *s = shuffle;
			s->call("reset", Vector3(target["point"]).dot(right));
			_hand_weight = 1.0;
			_ik_blend = toward(_ik_blend, ANTICIPATE_MAX * smooth(ANTICIPATE_TIME, ANTICIPATE_TIME * 0.25, remaining), ANTICIPATE_RATE * p_delta);
			place_hands(1.0);
			h->set("weight", _hand_weight * _ik_blend);
			h->set("foot_weight", 0.0);
			Dictionary ft = h->get("foot_targets");
			ft.clear();
		}
	}
	return false;
}

Vector3 PlayerClimb::hang_place_of(const Dictionary &p_ledge) {
	Dictionary saved = _ledge;
	_ledge = p_ledge;
	const Vector3 place = _hang_position();
	_ledge = saved;
	return place;
}

bool PlayerClimb::try_grab() {
	CharacterBody3D *p = pl();
	if (_cooldown > 0.0 || p->is_on_floor() || p->get_velocity().y > GRAB_SPEED_Y || !grab_allowed()) {
		return false;
	}
	const Vector3 forward = grab_forward(p->get_velocity());
	Dictionary ledge = probe_find(p->get_global_position(), forward);
	if (ledge.is_empty()) {
		Object *w = _wall;
		if (w && bool(w->call("begin"))) {
			state = WALL;
			p->set_velocity(Vector3());
			_down_time = 0.0;
			return true;
		}
		return false;
	}
	_catch(ledge);
	return true;
}

// The body takes hold of `ledge` from the air (a jump's catch, a gap leap's end).
void PlayerClimb::_catch(const Dictionary &p_ledge) {
	CharacterBody3D *p = pl();
	_ledge = p_ledge;
	_from = p->get_global_position();
	_time = 0.0;
	_foot_head = 0.0;
	_hands_ready = false;
	_hang_blend = clampd(_from.distance_to(_hang_position()) / 1.5, GRAB_BLEND, STAND_HANG_BLEND); // (a catch far from the hang place takes longer to settle: 2 m/s at most)
	_stand_grab = false;
	_grab_pending = true;
	_catch_clip = StringName();
	if (-p->get_velocity().y > FALL_CATCH_SPEED && _generated_ok && has_move_clip("gvhmr_HY_FallCatch_s0")) { // (a hard catch from a fall: the generated slam-and-swing clip)
		_catch_clip = "gvhmr_HY_FallCatch_s0";
		fall_catches += 1;
	}
	state = HANG;
	_begin_adapt(std::max(double(-p->get_velocity().y), 0.0) + Vector3(p->get_velocity().x, 0.0, p->get_velocity().z).length() * 0.3);
	p->set_velocity(Vector3());
}

void PlayerClimb::_begin_adapt(double p_impact, double p_scale) {
	Object *c = core;
	c->call("begin_adapt", p_impact, p_scale, _hang_blend);
}

void PlayerClimb::update_hang_variant() {
	if (!hang_variants_enabled || !_generated_ok || state != HANG || !ready_for_input()) {
		return;
	}
	Object *s = shuffle;
	Ref<RandomNumberGenerator> rng = s->get("rng");
	if (_variant_next < 0.0) {
		_variant_next = _time + rng->randf_range(HANG_VARIANT_AFTER_X, HANG_VARIANT_AFTER_Y);
	}
	if (_time < _variant_next || (_variant_clip != StringName() && _time < _variant_until) || int(s->call("phase")) != 0) { // (ClimbHandShuffle.READY is 0)
		return;
	}
	std::vector<StringName> options;
	for (const char *name : { "gvhmr_HY_HangSwing_s0", "gvhmr_HY_HangTired_s0" }) {
		if (has_move_clip(name)) {
			options.push_back(StringName(name));
		}
	}
	if (options.empty()) {
		return;
	}
	_variant_clip = options[rng->randi() % options.size()];
	Object *a = anim_obj();
	Ref<Animation> anim = a->call("get_animation", String("moves/") + String(_variant_clip));
	_variant_until = _time + std::min(double(anim->get_length()), HANG_VARIANT_MAX);
	_variant_next = _variant_until + rng->randf_range(HANG_VARIANT_AFTER_X, HANG_VARIANT_AFTER_Y);
	hang_variants_played += 1;
}

// The grip tires: a hand slips, then both let go (the body falls). True when it let go.
bool PlayerClimb::grip_step(double p_delta) {
	Object *c = core;
	c->call("age_slip", p_delta);
	if (grip.get_type() == Variant::NIL || !grip_enabled) {
		return false;
	}
	Object *g = grip;
	const int event = g->call("update", p_delta, true);
	if (event == 1) {
		start_slip();
	} else if (event == 2) {
		grip_falls += 1;
		finish(Vector3());
		_cooldown = GRIP_FALL_COOLDOWN; // (a body with no grip left does not catch the ledge it just fell from)
		return true;
	}
	return false;
}

// The body is ready to hold and move: the adaptation time after a catch has passed (and always, outside a hang).
bool PlayerClimb::ready_for_input() {
	Object *c = core;
	return c && bool(c->call("ready_for_input", _time, _hang_blend, state == HANG));
}

void PlayerClimb::hang(double p_delta) {
	CharacterBody3D *p = pl();
	Object *c = core;
	Object *s = shuffle;
	Object *f = feet;
	update_hang_variant();
	if (grip_step(p_delta)) {
		return;
	}
	_time += p_delta;
	const Vector3 normal = _ledge["normal"];
	const Vector3 right = right_of(normal); // to the player's right, facing the wall
	const Vector2 input = input_vector();
	if (_time <= p_delta * 1.5 && !_hands_ready) { // just grabbed: the hands start either side of the body
		const double u = Vector3(_ledge["point"]).dot(right);
		s->call("reset", u);
		f->call("reset", u);
	}
	const bool ready = ready_for_input();
	update_hint(input, ready, p_delta);
	Dictionary step = c->call("shimmy", p->get_world_3d(), _ledge, input, ready, p_delta, (int64_t)p->get_collision_mask(), exclude()); // (the hand first, then the body; the feet step)
	_ledge = step["ledge"];
	const double want = step["want"];
	if (ready && input.y < -0.5 && start_mantle()) {
		return;
	}
	_jump_held = inp()->is_action_pressed(S_jump()) ? _jump_held + p_delta : 0.0;
	const bool repeating = continuous_hop && free_climb_enabled && inp()->is_action_pressed(S_jump()) && _jump_held > HOP_REPEAT_AFTER; // (the action key held: the next hop begins by itself at each ready moment)
	const bool tapped = inp()->is_action_just_pressed(S_jump());
	if (ready && (tapped || repeating) && free_climb_enabled && try_hop(input, tapped)) {
		return;
	}
	if (ready && inp()->is_action_just_pressed(S_jump())) {
		if (input.length() < 0.3 && start_mantle()) { // (the action key alone on a platform's edge pulls up onto it, it does not hop in place)
			return;
		}
		leap(_ledge["normal"], input);
		return;
	}
	if (_time >= _hang_blend && inp()->is_action_just_pressed(S_crouch())) {
		finish(Vector3());
		return;
	}
	hang_motion(p_delta, want, right, true);
	const double landing = c->call("landing", _time); // (the catch jolts the hips down, and they come back with a small overshoot)
	c->call("advance_settling", _time);
	Dictionary motion = get__motion();
	const Vector3 settle = c->call("settle_offset", _time, _hang_blend, state == HANG);
	const Vector3 held = _hang_position() + settle + Vector3(0, 1, 0) * (get__shimmy_lift() + double(motion["bob"]) + landing - double(c->call("slip_dip"))) + normal * double(motion["depth"]) + right * double(motion["lateral"]);
	p->set_global_position(_from.lerp(held, smooth(0.0, _hang_blend, _time)));
	face((-normal).rotated(Vector3(0, 1, 0), double(motion["yaw"])), p_delta);
	place_hands(1.0, 1.0, 0.0, 0.0, hint_hand_ledges());
	animate_hang(p_delta);
}

// The body of a person shimmying, not a rail.
void PlayerClimb::hang_motion(double p_delta, double p_want, const Vector3 &p_right, bool p_active) {
	Object *c = core;
	Object *h = get_hands();
	Dictionary motion = c->call("hang_motion", p_delta, p_want, p_right, _ledge["point"], p_active && motion_enabled, _time, _hang_blend, state == HANG);
	h->set("torso_turn", double(motion["twist"]));
	Object *pc = player_obj() ? (Object *)player_obj()->get("camera") : nullptr;
	Camera3D *cam = Object::cast_to<Camera3D>(pc);
	const bool third_person = cam != nullptr && !cam->is_current(); // (the head only turns for the hand in third person)
	Object *lh = get_ledge_hands();
	if (lh) {
		lh->set("head_yaw", third_person ? double(motion["head"]) : 0.0);
		lh->set("head_pitch", third_person ? double(motion["nod"]) : 0.0);
	}
	if (state == HANG) {
		h->set("hinge", false);
		h->set("lean", std::abs(double(motion["roll"])));
		Object *s = shuffle;
		const double dir = s->call("direction");
		h->set("lean_direction", p_right * (dir != 0.0 ? dir : 1.0));
	}
}

void PlayerClimb::update_hint(const Vector2 &p_input, bool p_ready, double p_delta) {
	CharacterBody3D *p = pl();
	Object *c = core;
	c->call("update_hint", p->get_world_3d(), _ledge, p_input, p_ready, hint_enabled && free_climb_enabled, inp()->is_action_pressed(S_jump()), p->get_global_position(),
			(int64_t)p->get_collision_mask(), exclude(), p_delta);
}

Dictionary PlayerClimb::hint_hand_ledges() {
	Object *c = core;
	return c->call("hint_hand_ledges", _ledge);
}

bool PlayerClimb::try_hop(const Vector2 &p_input, bool p_allow_leap) {
	CharacterBody3D *p = pl();
	Vector2 direction(p_input.x, -p_input.y); // (forward is up the wall)
	if (direction.length() < 0.3) {
		direction = Vector2(0, -1); // (the action key alone goes up if there is something above)
	}
	Dictionary found = probe_find_next(_ledge, direction);
	if (found.is_empty() && corners_enabled && std::abs(direction.x) > 0.5 && std::abs(direction.y) < 0.6) { // (along the wall and nothing there: the ledge may go round a corner)
		Array a;
		a.push_back(p->get_world_3d());
		a.push_back(_ledge);
		a.push_back(direction.x > 0.0 ? 1 : -1);
		a.push_back((int64_t)p->get_collision_mask());
		a.push_back(exclude());
		Variant r = probe_call("find_corner", a);
		found = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
		if (!found.is_empty()) {
			corners_made += 1;
		}
	}
	if (found.is_empty()) {
		return p_allow_leap && leap_enabled && try_gap_leap(direction);
	}
	begin_hop(found, direction);
	return true;
}

// No edge within a hop's reach: one further off, if there is one, is jumped for.
bool PlayerClimb::try_gap_leap(const Vector2 &p_direction) {
	CharacterBody3D *p = pl();
	Dictionary found = probe_find_next(_ledge, p_direction, LEAP_REACH_SCALE);
	if (found.is_empty()) {
		return false;
	}
	Dictionary saved = _ledge;
	_ledge = found;
	const Vector3 target_body = _hang_position();
	_ledge = saved;
	static Ref<RefCounted> *motion = memnew(Ref<RefCounted>);
	if (motion->is_null()) {
		*motion = ClassDB::instantiate("ClimbMotionNative");
	}
	Dictionary launch = (*motion)->call("leap_launch", p->get_global_position(), target_body, p->get_gravity().length(), LEAP_ARRIVE_SPEED, LEAP_MAX_SPEED, LEAP_MIN_TIME, LEAP_MAX_UP, GRAB_SPEED_Y);
	if (!bool(launch["ok"])) {
		leap_reject = launch["reject"];
		return false; // (an arc that does not end in a catch, or a jump that high the body cannot make)
	}
	const double t = launch["time"];
	const Vector3 velocity = launch["velocity"];
	_leap_target = found;
	_leap_clip = _leap_clip_for(p_direction);
	_leap_total = t;
	_leap_time = 0.0;
	leaps_made += 1;
	if (grip.get_type() != Variant::NIL && grip_enabled) {
		Object *g = grip;
		g->call("spend", LEAP_GRIP_COST);
	}
	finish(velocity);
	_cooldown = 0.0;
	return true;
}

void PlayerClimb::start_slip() {
	Object *c = core;
	c->call("start_slip", _time);
	slips_made += 1;
}

// ---------------------------------------------------------------- hops, mantle, leave

StringName PlayerClimb::_leap_clip_for(const Vector2 &p_direction) {
	if (!_generated_ok) {
		return StringName();
	}
	String name = "HY_LeapUp_s0";
	if (std::abs(p_direction.x) > 0.6 && std::abs(p_direction.y) < 0.6) {
		name = p_direction.x > 0.0 ? "HY_LeapSideRight_s0" : "HY_LeapSideLeft_s0";
	} else if (p_direction.y < 0.3) {
		name = "HY_LeapForward_s0";
	}
	const String clip = String("gvhmr_") + name;
	return has_move_clip(clip) ? StringName(clip) : StringName();
}

void PlayerClimb::begin_hop(const Dictionary &p_to, const Vector2 &p_direction) {
	Object *c = core;
	c->call("hop_begin", _ledge, p_to, p_direction, pl()->get_global_position()); // (draws the hop's length and the leading hand; the legs go with the body to the new hold)
	if (grip.get_type() != Variant::NIL && grip_enabled) {
		Object *g = grip;
		g->call("spend", HOP_GRIP_COST);
	}
	state = HOP;
	hops_made += 1;
}

void PlayerClimb::hop_step(double p_delta) {
	Object *c = core;
	_time += p_delta;
	Dictionary step = c->call("hop_step", p_delta, _hang_drop, _hang_back, STANCE_RATE); // (the ledge between the two, the body's arc, the legs and the head)
	_ledge = step["ledge"];
	pl()->set_global_position(step["position"]);
	const Vector3 normal = _ledge["normal"];
	const Vector3 right = right_of(normal);
	face(-normal, p_delta);
	hang_motion(p_delta, 0.0, right, false);
	place_hands(1.0, 1.0, 0.0, 0.0, c->call("hop_hand_ledges"));
	animate_hang(p_delta);
	if (bool(step["done"])) {
		end_hop();
	}
}

void PlayerClimb::end_hop() {
	_ledge = get__hop_to();
	const Vector3 right = right_of(_ledge["normal"]);
	state = HANG;
	_from = pl()->get_global_position();
	_time = 0.0;
	_hang_blend = HOP_BLEND;
	_hands_ready = false;
	_grab_pending = false;
	set__shimmy_lift(0.0);
	const double u = Vector3(_ledge["point"]).dot(right);
	Object *s = shuffle;
	Object *f = feet;
	s->call("reset", u);
	f->call("reset", u, false);
	_begin_adapt(0.0, HOP_ADAPT);
}

bool PlayerClimb::start_mantle() {
	CharacterBody3D *p = pl();
	const Vector3 normal = _ledge["normal"];
	const Vector3 top = top_position();
	const bool space_ok = !p->test_move(Transform3D(p->get_global_transform().basis, top + Vector3(0, 1, 0) * 0.05), Vector3());
	if (!space_ok) {
		return false;
	}
	if (clips_ok) {
		begin_clip(false);
		return true;
	}
	_from = p->get_global_position();
	_time = 0.0;
	_hang_mix = 0.0;
	state = MANTLE;
	return normal != Vector3();
}

void PlayerClimb::mantle(double p_delta) {
	if (_stand_grab) {
		stand_grab_clip(p_delta);
		return;
	}
	if (clips_ok) {
		mantle_clip(p_delta);
		return;
	}
	CharacterBody3D *p = pl();
	_time += p_delta;
	const double progress = clampd(_time / MANTLE_TIME, 0.0, 1.0);
	const Vector3 top = top_position();
	Vector3 over = _from;
	over.y = top.y + 0.02;
	if (progress < MANTLE_RISE) {
		p->set_global_position(_from.lerp(over, smooth(0.0, 1.0, progress / MANTLE_RISE)));
	} else {
		p->set_global_position(over.lerp(top, smooth(0.0, 1.0, (progress - MANTLE_RISE) / (1.0 - MANTLE_RISE))));
	}
	place_hands(1.0 - smooth(MANTLE_RISE, 1.0, progress));
	animate(p_delta);
	if (progress >= 1.0) {
		finish(Vector3());
	}
}

// Jump off a hold: up, toward the wall with W, away from it with S, sideways with A / D.
void PlayerClimb::leap(const Vector3 &p_normal, const Vector2 &p_input) {
	const Vector3 right = right_of(p_normal);
	finish(Vector3(0, 1, 0) * LEAP_UP - p_normal * (LEAP_OUT * -p_input.y) + right * (LEAP_OUT * p_input.x));
}

// The rope the body swung on lets go of the hands (whatever way the swing ended).
void PlayerClimb::release_swing() {
	Object *r = get_swing_rope_obj();
	if (r) {
		r->call("unpin");
		swing_rope_id_ = ObjectID();
	}
}

void PlayerClimb::release() {
	if (state != FREE) {
		finish(Vector3());
	}
}

bool PlayerClimb::wants_crouch() {
	return state != FREE || !_drop_ledge().is_empty();
}

// Standing at the top of a wall: the ledge to lower down to. `anywhere` looks all around, else only straight ahead.
Dictionary PlayerClimb::_drop_ledge(bool p_anywhere) {
	CharacterBody3D *p = pl();
	if (!p->is_on_floor() || _cooldown > 0.0) {
		return Dictionary();
	}
	Vector3 facing = -p->get_global_transform().basis.get_column(2);
	facing.y = 0.0;
	Dictionary ledge;
	static const int turns_all[] = { 0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7, 8 };
	const int count = p_anywhere ? 16 : 1;
	for (int i = 0; i < count; i++) {
		Array a;
		a.push_back(p->get_world_3d());
		a.push_back(p->get_global_position());
		a.push_back(facing.normalized().rotated(Vector3(0, 1, 0), turns_all[i] * Math_PI / 8.0));
		a.push_back((int64_t)p->get_collision_mask());
		a.push_back(exclude());
		Variant r = probe_call("find_below", a);
		ledge = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
		if (!ledge.is_empty()) {
			break;
		}
	}
	if (ledge.is_empty()) {
		return Dictionary();
	}
	const Vector3 feet_at = Vector3(ledge["point"]) - Vector3(0, 1, 0) * (_hang_drop + 0.3);
	Array g;
	g.push_back(p->get_world_3d());
	g.push_back(feet_at + Vector3(ledge["normal"]) * 0.3);
	g.push_back(0.3);
	g.push_back((int64_t)p->get_collision_mask());
	g.push_back(exclude());
	if (bool(probe_call("ground_within", g))) {
		return Dictionary(); // too low to hang from: just step down
	}
	return ledge;
}

// Crouch at an edge you face, or E at any edge (the body turns round to the wall as it hangs).
bool PlayerClimb::try_drop_to_hang() {
	CharacterBody3D *p = pl();
	Object *po = player_obj();
	const bool by_key = inp()->is_action_just_pressed("interact") && is_null_variant(po->call("_current_interactable"));
	if (!by_key && !inp()->is_action_just_pressed(S_crouch())) {
		return false;
	}
	Dictionary ledge = _drop_ledge(by_key);
	if (ledge.is_empty()) {
		return false;
	}
	_ledge = ledge;
	_from = p->get_global_position();
	_time = 0.0;
	_grab_pending = false;
	if (clips_ok) {
		begin_clip(true);
		return true;
	}
	_foot_head = 0.0;
	_hands_ready = false;
	state = HANG;
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::finish(const Vector3 &p_velocity) {
	Object *po = player_obj();
	if (state == COVER || state == SLIDE) {
		po->set("_crouched", false); // (let go of while crouched in cover or in a slide: it stands)
	}
	release_swing();
	state = FREE;
	clear_lean();
	if (core.get_type() != Variant::NIL) {
		Object *c = core;
		c->call("clear_motion"); // (the body's movement and the look start from nothing next time)
	}
	Object *lh = get_ledge_hands();
	if (lh) {
		lh->set("head_yaw", 0.0);
		lh->set("head_pitch", 0.0);
	}
	Object *h = get_hands();
	if (h) {
		h->set("torso_turn", 0.0);
	}
	_stand_grab = false;
	_cooldown = COOLDOWN;
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(600);
	}
	if (h) {
		_fade_out = _ik_blend > 0.0; // (the IK fades out in the next frames, FREE's update)
		if (!_fade_out) {
			h->set("weight", 0.0);
			Dictionary t = h->get("targets");
			t.clear();
			h->set("foot_weight", 0.0);
			Dictionary ft = h->get("foot_targets");
			ft.clear();
		}
	}
}

Vector3 PlayerClimb::_hang_position() {
	Object *c = core;
	return c->call("hang_position", _ledge, _hang_drop, _hang_back);
}

Vector3 PlayerClimb::top_position() {
	Object *c = core;
	return c->call("top_position", _ledge);
}

double PlayerClimb::_hand_lift(const StringName &p_side) {
	Object *c = core;
	return c->call("hand_lift", p_side, state == HOP, state == HANG, _time);
}

void PlayerClimb::place_hands(double p_weight, double p_hook, double p_drop, double p_slide, const Dictionary &p_hand_ledges) {
	Object *h = get_hands();
	if (!h) {
		return;
	}
	Object *c = core;
	const Vector3 normal = _ledge["normal"];
	Dictionary params;
	params["hanging"] = state == HANG;
	params["hopping"] = state == HOP;
	params["mantling"] = state == MANTLE && !_stand_grab;
	params["stand_grab"] = state == MANTLE && _stand_grab;
	params["time"] = _time;
	params["body"] = pl()->get_global_position();
	params["hang_mix"] = _hang_mix;
	params["foot_head"] = _foot_head;
	params["palm_length"] = h->call("palm_length");
	params["arm_reach"] = h->call("arm_reach");
	params["palm_skin"] = script_const_double(h, "PALM_SKIN", 0.018);
	Dictionary placed = c->call("place", params, _ledge, p_hand_ledges, h->get("shoulders"), p_hook, p_drop, p_slide);
	h->set("targets", placed["targets"]);
	_hold_targets.merge(placed["hold_targets"], true); // (where the ledge holds the hand: the reach and the lean are worked out against this, not the dropped target)
	Object *lh = get_ledge_hands();
	if (lh) {
		lh->set("plane_y", Vector3(_ledge["point"]).y);
		lh->set("normal", normal);
		lh->set("lip", _ledge["point"]);
		lh->set("hook", p_hook);
		Object *f = feet;
		lh->set("dangle", 1.0 - double(f->get("stance")));
		Dictionary py = lh->get("plane_y_side");
		Dictionary ls = lh->get("lip_side");
		py.clear();
		ls.clear();
		Array keys = p_hand_ledges.keys();
		for (int i = 0; i < keys.size(); i++) {
			Dictionary hl = p_hand_ledges[keys[i]];
			py[keys[i]] = Vector3(hl["point"]).y;
			ls[keys[i]] = hl["point"];
		}
		lh->set("active_until_frame", (int64_t)Engine::get_singleton()->get_physics_frames() + 15);
	}
	h->set("turn_step", 0.5); // (an arm bone turns 29 degrees a frame at most)
	h->set("elbow_step", 0.05); // (an elbow moves 5 cm a frame at most)
	h->set("weight", p_weight);
	Dictionary ft = h->get("foot_targets");
	ft.clear();
	h->set("foot_weight", 0.0);
	if (bool(placed["feet"])) { // (a hang puts the toes on the wall face, knees bent out; the pull-up keeps the feet on the face until they come up to the top)
		ft.merge(placed["foot_targets"], true);
		h->set("knee_way", placed["knee_way"]);
		Dictionary kw = h->get("knee_ways");
		kw.merge(placed["knee_ways"], true);
		h->set("foot_weight", placed["foot_weight"]);
	}
}

void PlayerClimb::face(const Vector3 &p_direction, double p_delta) {
	CharacterBody3D *p = pl();
	Object *po = player_obj();
	const double yaw = std::atan2(-p_direction.x, -p_direction.z);
	const double step = angle_diff(p->get_rotation().y, yaw) * std::min(TURN_SPEED * p_delta, 1.0);
	// the view stays where the mouse put it while the body turns (as the player's own catch-up does)
	const double look = double(po->get("_look_yaw")) - step;
	po->set("_look_yaw", look);
	Node3D *arm = Object::cast_to<Node3D>((Object *)po->get("third_person_arm"));
	if (arm) {
		Vector3 r = arm->get_rotation();
		r.y = look;
		arm->set_rotation(r);
	}
	p->rotate_y(step);
}

void PlayerClimb::animate(double p_delta) {
	Object *b = body_obj();
	b->call("update_motion", false, false, 0.0, false, false, -1.0, p_delta, false);
}

Variant PlayerClimb::movement_override() {
	Object *po = player_obj();
	return po ? po->get("movement_input_override") : Variant();
}

void PlayerClimb::on_wall(double p_delta) {
	CharacterBody3D *p = pl();
	Object *w = _wall;
	const Vector2 input = input_vector();
	const Vector3 wall_normal = w->get("normal");
	if (inp()->is_action_just_pressed(S_jump())) {
		leap(wall_normal, input);
		return;
	}
	if (inp()->is_action_just_pressed(S_crouch())) {
		finish(Vector3());
		return;
	}
	if (bool(w->call("at_top", input))) {
		Dictionary ledge = probe_find(p->get_global_position(), -wall_normal);
		if (!ledge.is_empty()) {
			_ledge = ledge;
			_from = p->get_global_position();
			_time = 0.0;
			_foot_head = 0.0;
			_hands_ready = false;
			state = HANG;
			return;
		}
	}
	if (!bool(w->call("update", p_delta, input))) { // (the holds the hands were on are gone)
		finish(Vector3(w->get("normal")));
		return;
	}
	_down_time = (input.y > 0.5 && bool(w->call("pick_blocked", input))) ? _down_time + p_delta : 0.0;
	if (_down_time > 0.6) { // nothing lower to hold: let go
		finish(Vector3(w->get("normal")));
		return;
	}
	wall_animate(p_delta, input);
}

// The body on a wall of holds: the generated climb up / down clips play while the stick asks for up / down.
void PlayerClimb::wall_animate(double p_delta, const Vector2 &p_input) {
	animate(p_delta);
	if (!_generated_ok || !wall_clips_enabled) {
		return;
	}
	StringName clip;
	if (p_input.y < -0.3) {
		clip = "gvhmr_HY_WallUpA_s0";
	} else if (p_input.y > 0.3) {
		clip = "gvhmr_HY_WallDownR_s1";
	}
	if (clip == StringName() || !has_move_clip(String(clip))) {
		_clip = StringName();
		return;
	}
	play(clip, 0.25, 1.0);
}

// On a beam: the generated beam walk while it moves and the beam idle while it stands, played over the locomotion's clip after the player's `update_motion`.
void PlayerClimb::balance_animate() {
	Object *bal = balance;
	if (!bal || get_player() == nullptr || body_obj() == nullptr || !_generated_ok || !beam_clips_enabled) {
		return;
	}
	CharacterBody3D *p = pl();
	Object *anim = anim_obj();
	const bool on_beam = bool(bal->get("balancing")) && state == FREE && p->is_on_floor() && double(bal->get("wobble")) < 0.2;
	if (on_beam) {
		const Vector3 v = p->get_velocity();
		const bool moving = Vector2(v.x, v.z).length() > 0.3 && !bool(bal->get("turning"));
		const String clip = moving ? "moves/gvhmr_HY_BeamWalk_s2" : "moves/gvhmr_HY_BeamIdle_s3";
		if (bool(anim->call("has_animation", clip)) && String(anim->get("current_animation")) != clip) {
			anim->call("play", clip, 0.25, 1.0);
		}
		_beam_clip_on = true;
	} else if (_beam_clip_on) {
		_beam_clip_on = false;
		Object *b = body_obj();
		b->set("climb_exit_blend_until_msec", (int64_t)Time::get_singleton()->get_ticks_msec() + 300);
		if (p->is_on_floor()) { // (in the air the locomotion's own jump / fall clip is already the one playing)
			b->set("_airborne", false);
			anim->call("play", "moves/unarmed_idle", 0.25, 1.0);
		}
	}
}

void PlayerClimb::use_clips(double p_wrist_hang, double p_wrist_up, double p_hang_back, Variant p_hand_home) {
	clips_ok = true;
	_hang_drop = p_wrist_hang;
	_wrist_up = p_wrist_up;
	_hang_back = p_hang_back;
	Object *s = shuffle;
	if (s) {
		s->set("home", p_hand_home.get_type() == Variant::NIL ? ClimbHandShuffle::home_const() : double(p_hand_home));
	}
}

void PlayerClimb::animate_hang(double p_delta) {
	if (!clips_ok) {
		animate(p_delta);
		return;
	}
	if (_time > GRAB_CLIP_TIME) {
		_grab_pending = false;
	}
	const double slip_age = get__slip_age();
	if (_variant_clip != StringName() && _time < _variant_until && slip_age >= SLIP_TIME) { // (a long idle hang: now and then the body swings or tires, from the generated clips)
		play(_variant_clip, HANG_VARIANT_BLEND, 1.0);
	} else if (slip_age < SLIP_TIME && slip_clip_enabled && _generated_ok && has_move_clip("gvhmr_HY_SlipOneHand_s0")) { // (a slip: the body's own motion from the generated clip)
		play("gvhmr_HY_SlipOneHand_s0", 0.08, 1.0);
	} else if (_grab_pending && _catch_clip != StringName()) {
		play(_catch_clip, 0.1, 1.2);
	} else if (_grab_pending) {
		play(CLIP_GRAB, 0.1, GRAB_CLIP_SPEED);
	} else {
		play(CLIP_IDLE, (_variant_until > 0.0 && _time < _variant_until + 1.5) ? HANG_VARIANT_BLEND : 0.2, 1.0); // (back from a variant: as slowly as it went in)
	}
}

void PlayerClimb::play(const StringName &p_clip, double p_blend, double p_speed, bool p_reverse) {
	Object *b = body_obj();
	const StringName key = StringName(String(p_clip) + (p_reverse ? "<" : ">"));
	if (_clip == key) {
		return;
	}
	_clip = key;
	Object *a = (Object *)b->get("anim_player");
	a->call("play", String("moves/") + String(p_clip), p_blend, p_reverse ? -p_speed : p_speed, p_reverse);
	a->set("speed_scale", 1.0);
}

void PlayerClimb::clear_lean() {
	Object *c = core;
	if (c) {
		c->call("clear_pull");
	}
	Object *h = get_hands();
	if (h) {
		h->set("lean", 0.0);
		h->set("hips_drop", 0.0);
		h->set("hinge", false);
	}
}

// Starts the pull-up clip (or, `reverse`, its lowering into a hang).
void PlayerClimb::begin_clip(bool p_reverse) {
	Object *c = core;
	c->call("pull_begin", p_reverse); // (keeps the lift each hand had: the pull-up eases it out)
	_reverse = p_reverse;
	clear_lean();
	_stand_grab = false;
	if (p_reverse) {
		const double u = Vector3(_ledge["point"]).dot(right_of(_ledge["normal"]));
		Object *s = shuffle;
		Object *f = feet;
		s->call("reset", u);
		f->call("reset", u);
	}
	_hands_ready = p_reverse;
	_from = pl()->get_global_position();
	_time = 0.0;
	_origin = _hang_position();
	_origin.y = Vector3(_ledge["point"]).y - _wrist_up;
	state = MANTLE;
	pl()->set_velocity(Vector3());
	_clip = StringName();
}

// The reach clip: the body stays where it stood, slides in to the wall, the hands come onto the ledge for the last part, and the hang takes over.
void PlayerClimb::stand_grab_clip(double p_delta) {
	CharacterBody3D *p = pl();
	_time += p_delta;
	const double length = clips_length(CLIP_BRACED);
	const double clip_time = _time * STAND_GRAB_SPEED;
	const double progress = clampd(clip_time / length, 0.0, 1.0);
	const Vector3 normal = _ledge["normal"];
	const Vector3 held = _hang_position();
	const Vector3 in_to(held.x, _from.y, held.z);
	p->set_global_position(_from.lerp(in_to, smooth(0.15, 0.85, progress)));
	face(-normal, p_delta);
	_hang_mix = smooth(0.55, 0.95, progress);
	place_hands(smooth(0.3, 0.75, progress));
	play(CLIP_BRACED, 0.15, STAND_GRAB_SPEED);
	if (clip_time >= length) {
		_from = p->get_global_position();
		_time = 0.0;
		_foot_head = 0.3;
		_hands_ready = false;
		_stand_grab = false;
		state = HANG;
		_begin_adapt(0.0);
	}
}

void PlayerClimb::update_pull(const Vector3 &p_normal) {
	Object *h = get_hands();
	if (!h) {
		return;
	}
	Object *c = core;
	c->call("pull_update", _last_delta, h->get("weight"), h->get("shoulders"), h->get("targets"), _hold_targets, h->call("arm_reach"),
			Vector3(_ledge["point"]).y + script_const_double(h, "PALM_SKIN", 0.018), p_normal);
}

void PlayerClimb::mantle_clip(double p_delta) {
	Object *c = core;
	Object *h = get_hands();
	Object *f = feet;
	_time += p_delta;
	_last_delta = p_delta;
	f->set("stance", toward(double(f->get("stance")), 1.0, STANCE_RATE * p_delta)); // (the pull-up and the lowering have the feet on the wall)
	const double up_length = clips_length(CLIP_UP);
	const double along = clampd(_time * UP_SPEED / up_length, 0.0, 1.0);
	c->call("pull_look", _reverse, along, p_delta); // (the head goes where the body goes)
	hang_motion(p_delta, 0.0, right_of(_ledge["normal"]), false); // (the hang's sway eases out as the pull-up starts)
	c->call("settle_shimmy_lift", p_delta); // (the feet stay where they were as the body comes down from the shimmy's height)
	const double length = up_length;
	const double clip_time = _time * UP_SPEED;
	const double at = clampd(_reverse ? length - clip_time : clip_time, 0.0, length);
	const Vector3 normal = _ledge["normal"];
	const Vector3 off = clips_path(CLIP_UP, at);
	if (!_reverse) {
		update_pull(normal);
	}
	pl()->set_global_position(c->call("pull_position", _from, _origin, off, normal, top_position(), _time, at, length));
	face(-normal, p_delta);
	const double progress = clip_time / length;
	_hang_mix = _reverse ? smooth(0.55, 0.95, progress) : 1.0 - smooth(0.0, 0.3, _time);
	h->set("hinge", true);
	h->set("lean_direction", -normal);
	h->set("lean", c->call("pull_lean", _reverse, at, length, pl()->get_global_position().y, Vector3(_ledge["point"]).y, h->call("shoulder_height"))); // (the chest goes down over the ledge only as far as its top allows)
	place_hands(1.0 - smooth(PUSH_RELEASE_FROM, PUSH_RELEASE_TO, at / length), 1.0 - smooth(HOOK_RELEASE_FROM, HOOK_RELEASE_TO, at / length), get__drop_asked(), get__slide_asked());
	play(_reverse ? CLIP_DOWN : CLIP_UP, 0.1, UP_SPEED);
	if (clip_time >= length - 0.05) {
		if (_reverse) {
			_from = pl()->get_global_position();
			_time = 0.0;
			_grab_pending = false;
			_foot_head = 0.3;
			state = HANG;
			_begin_adapt(0.0);
		} else {
			finish(Vector3());
		}
	}
}

// ---------------------------------------------------------------- the values the core keeps

#define CORE_CALL(R, N) \
	Object *c = core; \
	if (!c) { \
		return R; \
	}
Dictionary PlayerClimb::get__motion() const {
	Object *c = core;
	return c ? Dictionary(c->call("get_motion")) : Dictionary();
}
double PlayerClimb::get__shimmy_lift() const {
	Object *c = core;
	return c ? double(c->call("get_shimmy_lift")) : 0.0;
}
void PlayerClimb::set__shimmy_lift(double p_value) {
	Object *c = core;
	if (c) {
		c->call("set_shimmy_lift", p_value);
	}
}
double PlayerClimb::get__slide_asked() const {
	Object *c = core;
	return c ? double(c->call("get_slide_asked")) : 0.0;
}
double PlayerClimb::get__drop_asked() const {
	Object *c = core;
	return c ? double(c->call("get_drop_asked")) : 0.0;
}
double PlayerClimb::get__lean_asked() const {
	Object *c = core;
	return c ? double(c->call("get_lean_asked")) : 0.0;
}
double PlayerClimb::get__mantle_pull() const {
	Object *c = core;
	return c ? double(c->call("get_mantle_pull")) : 0.0;
}
double PlayerClimb::get__slip_age() const {
	Object *c = core;
	return c ? double(c->call("get_slip_age")) : 0.0;
}
double PlayerClimb::get__hint_amount() const {
	Object *c = core;
	return c ? double(c->call("get_hint_amount")) : 0.0;
}
StringName PlayerClimb::get__hint_side() const {
	Object *c = core;
	return c ? StringName(c->call("get_hint_side")) : StringName();
}
double PlayerClimb::get__look_mult() const {
	Object *c = core;
	return c ? double(c->call("get_look_mult")) : 0.0;
}
Dictionary PlayerClimb::get__hop_to() const {
	Object *c = core;
	return c ? Dictionary(c->call("get_hop_to")) : Dictionary();
}
double PlayerClimb::get__hop_t() const {
	Object *c = core;
	return c ? double(c->call("get_hop_t")) : 0.0;
}
Vector2 PlayerClimb::get__hop_dir() const {
	Object *c = core;
	return c ? Vector2(c->call("get_hop_dir")) : Vector2();
}
double PlayerClimb::get__adapt_len() const {
	Object *c = core;
	return c ? double(c->call("get_adapt_len")) : 0.0;
}
Dictionary PlayerClimb::get__regrip() const {
	Object *c = core;
	return c ? Dictionary(c->call("get_regrip")) : Dictionary();
}

// ---------------------------------------------------------------- generated clips

void PlayerClimb::add_generated_clips() {
	Object *po = player_obj();
	Object *b = po ? (Object *)po->get("body") : nullptr;
	if (!generated_clips_enabled || !po || !b) {
		return;
	}
	Variant map = b->get("_target_humanoid_map");
	Object *anim = (Object *)b->get("anim_player");
	Variant lib = anim ? anim->call("get_animation_library", "moves") : Variant();
	if (lib.get_type() == Variant::NIL || map.get_type() != Variant::DICTIONARY || Dictionary(map).is_empty()) {
		return;
	}
	Array names;
	for (const char *n : GENERATED_CLIPS) {
		names.push_back(String(n));
	}
	GvhmrPack::add_named(lib, Object::cast_to<Skeleton3D>((Object *)b->get("skeleton")), map, names);
	_generated_ok = true;
}

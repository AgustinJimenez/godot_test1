#include "player_climb_native_internal.h"

namespace {
StringName S_sprint() {
	return StringName("sprint");
}

static Ref<RefCounted> *s_probe = nullptr; // (leaked on purpose: a static Ref would release after the engine is gone)

} // namespace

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

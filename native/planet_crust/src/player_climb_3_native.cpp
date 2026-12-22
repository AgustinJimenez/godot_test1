#include "player_climb_native_internal.h"

namespace {
inline double angle_diff(double from, double to) {
	const double d = std::fmod(to - from, Math_TAU);
	return std::fmod(2.0 * d, Math_TAU) - d;
}
inline bool is_null_variant(const Variant &v) {
	return v.get_type() == Variant::NIL || (v.get_type() == Variant::OBJECT && Object::cast_to<Object>(v) == nullptr);
}

static const char *GENERATED_CLIPS[] = { "HY_LeapUp_s0", "HY_LeapForward_s0", "HY_LeapSideRight_s0", "HY_LeapSideLeft_s0", "HY_VaultLow_s0", "HY_VaultWaist_s0", "HY_WallRun_s0", "HY_SlideFeet_s0", "HY_PoleUp_s0", "HY_FallCatch_s0", "HY_HardLand_s0", "HY_HangIdleA_s0", "HY_SlideLow_s2", "HY_RopeC_s0", "HY_SlipOneHand_s0", "HY_HangSwing_s0", "HY_HangTired_s0", "HY_ZipHang_s3", "HY_RopeSwing_s2", "HY_WallUpA_s0", "HY_WallDownR_s1", "HY_BeamWalk_s2", "HY_BeamIdle_s3" };

} // namespace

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

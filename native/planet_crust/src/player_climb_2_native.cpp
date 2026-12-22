#include "player_climb_native_internal.h"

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

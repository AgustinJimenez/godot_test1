#include "player_native_internal.h"

void Player::_update_turn_in_place(double p_delta) {
	if (!_can_turn_in_place()) {
		if (_turning_in_place) {
			_turning_in_place = false;
			body->stop_turn_action();
		}
		return;
	}
	if (!_turning_in_place && Math::abs(_look_yaw) >= Math::deg_to_rad(STAND_TURN_TRIGGER_DEG)) {
		_turning_in_place = true;
	}
	if (!_turning_in_place) {
		return;
	}
	if (!body->is_action_active() && Math::abs(_look_yaw) >= Math::deg_to_rad(STAND_TURN_TRIGGER_DEG * 0.4)) {
		body->play_action_animation(_look_yaw > 0.0 ? StringName("unarmed_turn_left") : StringName("unarmed_turn_right"), 1.0, 0.15);
	}
	const double step = dclamp(_look_yaw, -Math::deg_to_rad(TURN_CLIP_DEG_PER_SEC) * p_delta, Math::deg_to_rad(TURN_CLIP_DEG_PER_SEC) * p_delta);
	_look_yaw -= step;
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	rotate_y(step);
	if (Math::abs(_look_yaw) <= Math::deg_to_rad(STAND_TURN_DONE_DEG)) {
		_turning_in_place = false;
	}
}

// ---------------------------------------------------------------------------------------------------------
// the physics frame

void Player::_ledge_commit_reset() {
	_lc_walking_off = false;
	_lc_held = 0.0;
	_lc_span = 0.0;
	_lc_left_floor = false;
}

// The ledge safety refuses to walk off a big drop: holding the stick into the drop for 0.5 s commits to the fall (the safety lets go until the body has
// left the floor, or 1.5 s passed without it leaving). Call once a physics frame before the safety runs; true while the fall is committed.
bool Player::_ledge_commit_update(double p_delta) {
	const double HOLD_SECONDS = 0.5;
	const double SPAN_SECONDS = 1.5;
	if (_lc_walking_off) {
		_lc_span += p_delta;
		_lc_left_floor = _lc_left_floor || !is_on_floor();
		if ((_lc_left_floor && is_on_floor()) || _lc_span > SPAN_SECONDS) {
			_lc_walking_off = false;
			_lc_held = 0.0;
		}
		return _lc_walking_off;
	}
	const bool pushing = _ledge_direction_blocked && _smoothed_input_dir.length() > 0.5;
	_lc_held = pushing ? _lc_held + p_delta : 0.0;
	if (_lc_held >= HOLD_SECONDS) {
		_lc_walking_off = true;
		_lc_span = 0.0;
		_lc_left_floor = false;
	}
	return _lc_walking_off;
}

// A slope steeper than floor_max_angle is not ground: the body is "falling" on it, and move_and_slide() would then slide whatever horizontal velocity is
// left ALONG the slope, carrying the body uphill while the falling animation plays. The into-the-slope part of the horizontal velocity is taken away.
void Player::_block_uphill() {
	const double PROBE = 0.15;
	const double MIN_NORMAL_Y = 0.15;
	const double TREAD_NORMAL_Y = 0.7;
	Vector3 vel = get_velocity();
	const Vector3 horizontal(vel.x, 0.0, vel.z);
	if (horizontal.length_squared() < 0.0001) {
		return;
	}
	Ref<KinematicCollision3D> contact;
	contact.instantiate();
	if (!test_move(get_global_transform(), horizontal.normalized() * PROBE, contact)) {
		return;
	}
	const Vector3 normal = contact->get_normal();
	if (normal.y < MIN_NORMAL_Y || normal.angle_to(Vector3(0, 1, 0)) <= get_floor_max_angle() + 0.01) {
		return;
	}
	{ // _is_step_edge: the capsule's rounded bottom touching a step's top edge reads a steep normal; a step edge has a flat tread just beyond the contact
		const Vector3 direction = horizontal.normalized();
		const Vector3 beyond = contact->get_position() + direction * PROBE * 0.4;
		const double feet = get_global_position().y;
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(
				Vector3(beyond.x, feet + step_height + 0.05, beyond.z), Vector3(beyond.x, feet, beyond.z), get_collision_mask());
		query->set_exclude(one_exception(this));
		const Dictionary tread = get_world_3d()->get_direct_space_state()->intersect_ray(query);
		if (!tread.is_empty()) {
			const double rise = ((Vector3)tread["position"]).y - feet;
			if (((Vector3)tread["normal"]).y >= TREAD_NORMAL_Y && rise > 0.01 && rise <= step_height + 0.05) {
				return;
			}
		}
	}
	const Vector3 away = Vector3(normal.x, 0.0, normal.z).normalized();
	const double into = horizontal.dot(away);
	if (into < 0.0) {
		vel.x -= away.x * into;
		vel.z -= away.z * into;
		set_velocity(vel);
	}
}

void Player::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint() || body == nullptr) {
		return;
	}
	const double delta = p_delta;
	Input *input = Input::get_singleton();
	if (_dead) {
		if (Object *ragdoll = as_object(_ragdoll)) {
			ragdoll->call("step", delta); // (it drives the two start delays and the curl)
		}
		_fix_cloth_taps();
		return;
	}
	if (_stun_left > 0.0) { // knocked down: the ragdoll plays, the controls do nothing until it is over
		Object *ragdoll = as_object(_ragdoll);
		if (ragdoll != nullptr) {
			ragdoll->call("step", delta);
		}
		if (ragdoll != nullptr && (bool)ragdoll->call("is_active")) { // the capsule goes where the body goes, so the (third-person) camera follows it
			const Dictionary bodies = ragdoll->get("bodies");
			PhysicalBone3D *lying_pelvis = Object::cast_to<PhysicalBone3D>((Object *)bodies.get("pelvis", Variant()));
			if (lying_pelvis != nullptr) {
				const Vector3 pelvis = lying_pelvis->get_global_position();
				set_global_position(Vector3(pelvis.x, get_global_position().y, pelvis.z));
			}
		}
		_fix_cloth_taps();
		if (ragdoll != nullptr && (double)ragdoll->call("lying_seconds") > STUN_LIE_SECONDS) { // (it has lain long enough: it gets up, it does not wait out the rest of the stun)
			_stun_left = 0.0;
		}
		_stun_left -= delta;
		if (_stun_left <= 0.0) {
			_recover_from_stun();
		}
		return;
	}
	if (_mixers_off && !_dead) { // (not stunned, no ragdoll: the animation must be on; a ragdoll that ended any other way left it off)
		_activate_mixers();
	}
	if (climb.is_valid() && climb->update(delta)) {
		return;
	}
	if (free_mode_enabled) {
		_process_free_mode(delta);
		return;
	}
	Vector2 input_dir;
	if (movement_input_override.get_type() == Variant::VECTOR2) {
		input_dir = movement_input_override;
		_smoothed_input_dir = input_dir;
	} else if (!detached_cam_active) {
		input_dir = input->get_vector("move_left", "move_right", "move_forward", "move_back");
		_smoothed_input_dir = _smoothed_input_dir.move_toward(input_dir, delta * 8.0);
	} else {
		_smoothed_input_dir = Vector2();
	}
	debug_movement_input = _smoothed_input_dir;
	if (_crouched && _no_crouch_here()) {
		_crouched = false; // stepped onto a steep ramp crouched: stands up
	}
	bool sprinting = _update_stamina(delta, _smoothed_input_dir);
	_catch_up_body_yaw(_smoothed_input_dir, sprinting, delta);
	_update_turn_in_place(delta);
	_update_run_stop(sprinting, delta);
	_update_capsule(delta);
	_roll_cooldown_left = dmax(_roll_cooldown_left - delta, 0.0);
	_update_landing_roll();
	_punch_cooldown_left = dmax(_punch_cooldown_left - delta, 0.0);
	const Basis look = Basis(Vector3(0, 1, 0), get_rotation().y + _look_yaw);
	if (gameplay_action_input_enabled && input->is_action_just_pressed("roll") && is_on_floor() && _roll_time_left <= 0.0 && _roll_cooldown_left <= 0.0 &&
			!body->is_action_active()) {
		const Vector3 roll_input(input_dir.x, 0.0, input_dir.y);
		const Vector3 requested = look.xform(!roll_input.is_zero_approx() ? roll_input.normalized() : Vector3(0, 0, -1)).normalized();
		_begin_roll(requested);
	} else if (gameplay_action_input_enabled && input->is_action_just_pressed("melee") && item_hands != nullptr && (bool)item_hands->call("can_swing")) {
		item_hands->call("swing_carried"); // (a hand-held item, a stone: the hand swings it, see PlayerItemHands)
	} else if (gameplay_action_input_enabled && input->is_action_just_pressed("melee") && is_on_floor() && _roll_time_left <= 0.0 && _punch_cooldown_left <= 0.0 &&
			!body->is_action_active()) {
		Object *item = as_object(equipped_item);
		const bool held_melee = item != nullptr && !is_firearm_item(equipped_item) && (double)item->get("melee_damage") > 0.0;
		const StringName attack_animation = held_melee ? StringName("weapon_sword_attack") : (_next_punch_is_jab ? StringName("unarmed_punch_jab") : StringName("unarmed_punch_cross"));
		const double contact_ratio = held_melee ? 0.48 : 0.42;
		if (body->play_action_animation(attack_animation, 1.3, 0.08, contact_ratio)) {
			_pending_melee_animation = StringName(String("moves/") + String(attack_animation));
			_pending_melee_damage = held_melee ? (double)item->get("melee_damage") : 8.0;
			_pending_melee_range = held_melee ? (double)item->get("melee_range") : 1.15;
			_pending_melee_stats = held_melee ? item->get("weapon_stats") : _fists_stats;
			if (!held_melee) {
				_next_punch_is_jab = !_next_punch_is_jab;
			}
		}
	}
	if (gameplay_action_input_enabled && input->is_action_just_pressed("jump") && is_on_floor() && _roll_time_left <= 0.0 && !detached_cam_active) {
		_crouched = false;
		Vector3 vel = get_velocity();
		vel.y = jump_velocity;
		set_velocity(vel);
		// (a step-up climb in progress would carry the body up the riser on its own and swallow the jump: it ends here; found by video review, AGENT_TASKS/113)
		_stair_controller->cancel_climb();
	}
	double speed = _crouched ? crouch_speed : (sprinting ? sprint_speed : walk_speed);
	// The walk slows progressively with the uphill gradient under the feet (eased, and the clip follows the ground speed). The stair slowdown stays
	// an on/off switch: easing it made the stairs' IK jerk twice as large (AGENT_TASKS/098).
	const bool walking_pace = !_crouched && !sprinting;
	// Only when a stair is close AND the character is moving there; a surface on the stair collision layer plays the stair clip, so it takes the stair pace too.
	Vector3 vel = get_velocity();
	const bool moving_here = Vector2(vel.x, vel.z).length() > 0.2;
	// A transition lasts only as long as its step's visual offset (8 ticks of the 15 a 0.3 m tread takes): without the hold the pace left the stair pace
	// between two steps and came back, 1.2 -> 2.0 -> 1.2 m/s with the walk clip surging along (the user's "out of rhythm" log). Standing keeps the hold.
	// (The hold does not ask to be near stairs: stepping down records no tread contact, so "near" is true only during the step itself.)
	if (_stair_controller->has_recent_transition() && _stair_controller->is_near_stairs()) {
		_stair_pace_hold = STAIR_PACE_HOLD;
	} else if (moving_here) {
		_stair_pace_hold = dmax(_stair_pace_hold - delta, 0.0);
	}
	const bool on_stairs = moving_here && (_stair_pace_hold > 0.0 || PlayerStairClips::on_staircase(this));
	const Vector3 wish = _smoothed_input_dir.length_squared() > 0.01 ? look.xform(Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y)) : Vector3();
	// The stair clip's steps cover little ground (PlayerStairClips.ref_speed); past STAIR_CLIP_MAX_RATE times that the legs step far faster than on the flat.
	double stair_scale = stair_walk_speed_scale;
	if (on_stairs && PlayerStairClips::on_staircase(this)) { // only while the stair clip itself plays (the flat walk on other stairs keeps its pace)
		stair_scale = dmin(stair_scale, STAIR_CLIP_MAX_RATE * PlayerStairClips::ref_speed("unarmed_stair_up") / dmax(speed, 0.1));
	}
	const PackedFloat64Array pace = _walk_pace->pace(speed, walking_pace, on_stairs, is_on_floor(), get_floor_normal(), wish, delta, stair_scale);
	speed = pace[0];
	// The uphill / downhill clips step slowly: past SLOPE_CLIP_MAX_RATE times that the legs race, so the climb takes their pace.
	if (walking_pace) {
		speed = dmin(speed, dmin(body->slope_pace_cap(), body->slope_strafe_cap()));
	}
	// (the stair pace is the stair CLIP's. On stairs that play the flat walk it also scaled the walk's rate and the legs swept faster than the body moved;
	// at the walk's own rate the foot slides less. Found by the live log once the lab walked the real (temp) walk, AGENT_TASKS/113)
	const bool stair_clip_plays = on_stairs && PlayerStairClips::on_staircase(this);
	body->locomotion_playback_scale = (on_stairs && walking_pace && !stair_clip_plays) ? 1.0 : pace[1];
	// Movement follows where you look (body yaw + the head offset), not the body facing: otherwise glancing sideways while walking forward would strafe.
	Vector3 direction = look.xform(Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y)).normalized();
	const bool walk_off = _ledge_commit_update(delta);
	_ledge_direction_blocked = false;
	if (ledge_safety_enabled && !walk_off) {
		direction = _clamp_direction_to_ledge(direction);
	}
	vel = get_velocity(); // (the ledge clamp may have zeroed the horizontal velocity)
	const bool staggering = _stagger_left > 0.0;
	if (staggering) {
		const double elapsed = _stagger_total - _stagger_left;
		_stagger_left -= delta;
		const double fade = dclamp(_stagger_left / _stagger_total, 0.0, 1.0);
		const Vector3 stagger_now = _stagger_velocity * fade; // (a step or two: the speed fades out)
		vel.x = stagger_now.x;
		vel.z = stagger_now.z;
		set_velocity(vel);
		if (_stagger_fall_seconds > 0.0 && elapsed >= STAGGER_TRY_SECONDS) { // (too much: it tried, and the balance is gone; the speed it has is kept by the ragdoll)
			const double fall_seconds = _stagger_fall_seconds;
			_stagger_left = 0.0;
			_stagger_fall_seconds = 0.0;
			_update_stagger_look(Vector3(), 0.0, delta);
			stun(Vector3(), fall_seconds);
			return;
		}
	}
	_update_stagger_look(_stagger_velocity,
			staggering ? dclamp(0.5 + 0.5 * _stagger_velocity.length() / STAGGER_MAX_SPEED, 0.0, 1.0) *
							dclamp(Math::sin(dclamp((_stagger_total - _stagger_left) / 0.18, 0.0, 1.0) * PI_D * 0.5) * (_stagger_left / _stagger_total), 0.0, 1.0)
					   : 0.0,
			delta);
	vel = get_velocity();
	if (staggering) {
		// (nothing: the stagger owns the horizontal velocity)
	} else if (_roll_time_left > 0.0) {
		_roll_time_left = dmax(_roll_time_left - delta, 0.0);
		if (_roll_time_left > 0.0) {
			vel.x = _roll_direction.x * roll_speed;
			vel.z = _roll_direction.z * roll_speed;
		} else {
			// The roll owns horizontal velocity, so it must also release it (else the idle slides).
			vel.x = direction.x * speed;
			vel.z = direction.z * speed;
		}
	} else if (is_on_floor() || (vel.y <= 0.0 && _airborne_time < AIRBORNE_ANIMATION_GRACE)) {
		const double accel = _run_stop_left > 0.0 ? RUN_STOP_DECEL : acceleration;
		vel.x = Math::move_toward(vel.x, direction.x * speed, accel * delta);
		vel.z = Math::move_toward(vel.z, direction.z * speed, accel * delta);
	}
	if (!is_on_floor()) {
		vel += get_gravity() * delta;
	}
	set_velocity(vel);
	_block_uphill(); // a slope past floor_max_angle stops the walk
	vel = get_velocity();
	const Vector3 horizontal_motion = Vector3(vel.x, 0.0, vel.z) * delta;
	const double frame_start_y = get_global_position().y;
	const Vector2 frame_start_xz(get_global_position().x, get_global_position().z);
	const Vector2 preserved_horizontal_velocity(vel.x, vel.z);
	_stair_controller->begin_frame();
	// (a jump at a riser is a jump: the step-up climb took the body over and zeroed the jump, so "jump onto the stairs" only ever walked up them; found by video review, AGENT_TASKS/113)
	const bool jumping_up = vel.y > JUMP_VELOCITY_THRESHOLD && !_stair_controller->is_climbing();
	const double stepped_up = jumping_up ? 0.0 : _stair_controller->apply_step_up(horizontal_motion, delta, step_height, step_rise_rate);
	const double stepped_down = stepped_up <= 0.0 ? _stair_controller->apply_step_down(horizontal_motion, delta, step_height, step_rise_rate, JUMP_VELOCITY_THRESHOLD) : 0.0;
	if (_stair_controller->get_consumed_horizontal_motion()) {
		vel = get_velocity();
		vel.x = 0.0;
		vel.z = 0.0;
		set_velocity(vel);
	}
	// Skip mid-climb: the stair controller already validated/applied its own motion this frame; depenetration here would add an extra push.
	if (!_stair_controller->is_climbing()) {
		move_and_slide();
		_update_inertia_lean(delta);
		if (_ledge_direction_blocked) {
			set_global_position(Vector3(frame_start_xz.x, get_global_position().y, frame_start_xz.y));
		}
		if (!PlayerLedgeNudgeNative::nudge(this, delta)) {
			_nudge_to_ledge_safe_zone(delta);
		}
	}
	if (_stair_controller->get_consumed_horizontal_motion()) {
		vel = get_velocity();
		vel.x = preserved_horizontal_velocity.x;
		vel.z = preserved_horizontal_velocity.y;
		set_velocity(vel);
	}
	if (stepped_up > 0.0) {
		_stair_controller->record_presentation_delta(-stepped_up, step_height, stair_balance_strength, stair_balance_limit);
		const double snap = stepped_up + frame_start_y - get_global_position().y; // floor snap after the climb
		if (snap > 0.0 && snap < 0.1) {
			_stair_controller->set_camera_snap_y(_stair_controller->get_camera_snap_y() + snap); // camera only: the body IK is sensitive
		}
	} else if (stepped_down > 0.0) {
		_stair_controller->record_presentation_delta(stepped_down, step_height, stair_balance_strength, stair_balance_limit);
	} else if (_stair_controller->is_short_step_down(frame_start_y, horizontal_motion, step_height, JUMP_VELOCITY_THRESHOLD)) {
		_stair_controller->record_presentation_delta(frame_start_y - get_global_position().y, step_height, stair_balance_strength, stair_balance_limit);
	}
	_update_stair_hover(delta);

	// update_motion() treats any not-on-floor frame as a launch into the jump/fall pose, but stairs make brief, real losses of floor contact in both
	// directions. Debounce it - a jump still reports instantly (clear upward velocity.y), but anything else has to stay airborne past the grace window.
	vel = get_velocity();
	_airborne_time = is_on_floor() ? 0.0 : _airborne_time + delta;
	const bool jumped = vel.y > JUMP_VELOCITY_THRESHOLD;
	const bool report_on_floor = is_on_floor() || (!jumped && _airborne_time < AIRBORNE_ANIMATION_GRACE);
	const Vector3 floor_normal = get_floor_normal();
	// the grade ALONG the walk (positive uphill): crossing a ramp sideways is a flat walk, not the climb clip
	// (along the INPUT direction while one is held: a slide on a steep ramp adds sideways velocity, and along the velocity that read as a grade of its own)
	const Vector3 grade_dir = _smoothed_input_dir.length_squared() > 0.01 ? look.xform(Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y)) : Vector3(vel.x, 0.0, vel.z);
	body->floor_slope_deg = is_on_floor() ? _grade_along(floor_normal, Vector2(grade_dir.x, grade_dir.z)) : 0.0;
	body->floor_tilt_deg = is_on_floor() ? Math::rad_to_deg(floor_normal.angle_to(Vector3(0, 1, 0))) : 0.0;
	body->ahead_slope_deg = _ahead_slope_deg(Vector2(grade_dir.x, grade_dir.z));
	// A jump turned in the air lands with the OLD heading: the clip follows where the body goes then, not the keys.
	Vector2 anim_input = PlayerLedgeNudgeNative::input(this, _smoothed_input_dir);
	bool slide_mismatch = false;
	const Vector3 slide_velocity(vel.x, 0.0, vel.z);
	if (is_on_floor() && anim_input.length_squared() > 0.01 && slide_velocity.length() > SLIDE_ANIM_MIN_SPEED) {
		const Vector3 wish_world = look.xform(Vector3(anim_input.x, 0.0, anim_input.y));
		if (slide_velocity.normalized().dot(wish_world.normalized()) < SLIDE_ANIM_MAX_COS) {
			const Vector3 slide_local = look.inverse().xform(slide_velocity);
			anim_input = Vector2(slide_local.x, slide_local.z).normalized();
			slide_mismatch = true;
		}
	}
	if (staggering) { // the feet step the way the body is sent (the walk clip of that direction: backwards when it is shoved back)
		const Vector3 stagger_flat(vel.x, 0.0, vel.z);
		if (stagger_flat.length() > 0.3) {
			const Vector3 stagger_local = look.inverse().xform(stagger_flat);
			anim_input = Vector2(stagger_local.x, stagger_local.z).normalized();
		}
		sprinting = false;
	}
	body->update_motion(_crouched, firearm_out().get_type() != Variant::NIL,
			PlayerLedgeNudgeNative::speed(this, Vector2(vel.x, vel.z).length()), sprinting && !slide_mismatch,
			report_on_floor, vel.y, delta, flashlight->is_visible(),
			anim_input);
	if (climb.is_valid()) {
		climb->balance_animate(); // (a body on a beam plays the generated beam clips over the locomotion's)
	}
	// Yaw: _look_yaw is already clamped to head_yaw_limit_deg in _apply_yaw. Pitch: the camera keeps orbiting past the neck's natural range, but the head
	// still follows it up to the same anatomical limit first person uses.
	body->head_pitch = _debug_cam_active ? body->clamp_head_pitch(_look_pitch) : _look_pitch;
	body->head_yaw = dclamp(_look_yaw, -Math::deg_to_rad(head_yaw_limit_deg), Math::deg_to_rad(head_yaw_limit_deg)); // (the camera may lead further while a turn in place follows)
	_place_head();
}

// Slope in degrees of a surface along a horizontal walk direction (+ uphill, - downhill). A walk across the tilt reads 0, straight up it reads the full angle.
double Player::_grade_along(const Vector3 &p_normal, const Vector2 &p_flat_velocity) {
	const double speed = p_flat_velocity.length();
	if (speed < 0.05 || p_normal.y <= 0.0001) {
		return 0.0;
	}
	// height gained per metre walked: the surface y(x,z) has gradient -n.xz / n.y
	const double rise = -(Vector2(p_normal.x, p_normal.z).dot(p_flat_velocity) / speed) / p_normal.y;
	return Math::rad_to_deg(Math::atan(rise));
}

// The slope of the ground just ahead (deg, + uphill, - downhill; 0 when it is not one smooth ramp): two floor probes ahead of the walk that agree on a tilt.
double Player::_ahead_slope_deg(const Vector2 &p_walk_dir) {
	const Vector3 vel = get_velocity();
	const double speed_flat = Vector2(vel.x, vel.z).length();
	if (!is_on_floor() || speed_flat < 0.5 || p_walk_dir.length() < 0.001) {
		return 0.0;
	}
	const Vector3 dir = Vector3(p_walk_dir.x, 0.0, p_walk_dir.y).normalized();
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	double angles[2];
	const double distances[2] = { 0.5, 0.9 };
	for (int i = 0; i < 2; i++) {
		const Vector3 from = get_global_position() + dir * distances[i] + Vector3(0, 1, 0);
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from, from + Vector3(0, -1.6, 0), get_collision_mask(), one_exception(this));
		const Dictionary hit = space->intersect_ray(query);
		if (hit.is_empty()) {
			return 0.0;
		}
		const Vector3 normal = hit["normal"];
		const double surface = Math::rad_to_deg(Math::acos(dclamp((double)normal.y, -1.0, 1.0)));
		if (surface < 10.0 || surface > 50.0) {
			return 0.0;
		}
		// the grade along the walk: a ramp crossed sideways steps flat, only the way the feet climb matters
		angles[i] = _grade_along(normal, p_walk_dir);
	}
	if (Math::abs(angles[0] - angles[1]) > 4.0) {
		return 0.0;
	}
	return (angles[0] + angles[1]) * 0.5;
}

void Player::_update_stair_hover(double p_delta) {
	_stair_controller->update_presentation(p_delta, stair_hover_speed);
	body->stair_balance_offset = _stair_controller->get_balance_offset_y();
}

void Player::_reset_stair_hover() {
	_stair_controller->reset();
	if (body != nullptr && ObjectDB::get_instance(_body_id) != nullptr) {
		body->stair_balance_offset = 0.0;
	}
}

// Movement follows the camera's exact look direction (forward/back tilt up and down with pitch); jump/crouch add pure world-space up/down. Moves via
// direct position change, not move_and_slide(), so it passes through every mesh regardless of collision_layer/mask.
void Player::_process_free_mode(double p_delta) {
	Input *input = Input::get_singleton();
	const Vector2 input_dir = input->get_vector("move_left", "move_right", "move_forward", "move_back");
	// the way the screen looks: the active camera's own axes (third person: the orbit camera, first person: the head's camera), without its roll
	Camera3D *view = get_viewport()->get_camera_3d();
	const Basis aim = (view != nullptr ? view : camera)->get_global_transform().basis;
	const Vector3 forward = -aim.get_column(2);
	const Basis look = Math::abs(forward.y) < 0.999 ? Basis::looking_at(forward, Vector3(0, 1, 0)) : aim;
	Vector3 move_direction = look.xform(Vector3(input_dir.x, 0.0, input_dir.y));
	if (input->is_action_pressed("jump")) {
		move_direction.y += 1.0;
	}
	if (input->is_action_pressed("crouch")) {
		move_direction.y -= 1.0;
	}
	if (!move_direction.is_zero_approx()) {
		move_direction = move_direction.normalized();
	}
	double current_speed = free_mode_speed;
	if (input->is_action_pressed("sprint")) {
		current_speed *= free_mode_sprint_multiplier;
	}
	Vector3 vel = move_direction * current_speed;
	set_velocity(vel);
	set_global_position(get_global_position() + vel * p_delta);
	if (flight_floor.is_valid()) {
		const double lowest = (double)flight_floor.call(get_global_position()) + free_mode_min_height;
		if (get_global_position().y < lowest) {
			Vector3 position = get_global_position();
			position.y = lowest;
			set_global_position(position);
			vel.y = dmax(vel.y, 0.0);
			set_velocity(vel);
		}
		_hold_clearance(p_delta);
	}
	_eye_marker->set_position(head->get_position());
	_eye_marker->set_visible(_debug_cam_active);
	_update_fov_gizmo();
	Object *target = as_object(_current_interactable());
	hud->call("set_prompt", target != nullptr ? String("[E] ") + String(target->get("prompt")) : String(""));
}

// A ray from the flyer straight down (to twice the clearance): when something is closer than `free_mode_clearance` the flyer is lifted to that height over it.
void Player::_hold_clearance(double p_delta) {
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(get_global_position(), get_global_position() + Vector3(0, -1, 0) * free_mode_clearance * 2.0);
	query->set_exclude(one_exception(this));
	query->set_collision_mask(1);
	const Dictionary hit = space->intersect_ray(query);
	if (hit.is_empty()) {
		free_mode_ray_distance = std::numeric_limits<double>::infinity();
		return;
	}
	free_mode_ray_distance = get_global_position().distance_to((Vector3)hit["position"]);
	const double missing = free_mode_clearance - free_mode_ray_distance;
	if (missing > 0.0) {
		Vector3 position = get_global_position();
		position.y += missing; // (at once: 40 m is a minimum, a slope can rise faster than an eased lift)
		set_global_position(position);
		Vector3 vel = get_velocity();
		vel.y = dmax(vel.y, 0.0);
		set_velocity(vel);
	}
}

// Puts the camera's pivot on the head bone as drawn this frame (called when the skeleton has been updated, and every physics tick).
void Player::_place_head() {
	if (_head_bone_idx < 0 || body == nullptr || ObjectDB::get_instance(_body_id) == nullptr) {
		return;
	}
	Transform3D placed = body->get_transform() * body->get_visual_bone_global_pose(_head_bone_idx) * _eye_socket;
	const bool climbing = climb.is_valid() && climb->state != PlayerClimb::FREE;
	if (climb.is_valid()) {
		if (Object *hands = climb->get_hands()) {
			hands->set("hide_head", climbing && camera->is_current());
		}
	}
	if (climbing) { // (the climb clips pitch the head far over and swing it over the ledge: the eye takes the head bone's position with the offset in the body's upright frame, and only the look gives the view direction)
		const double CLIMB_EYE_SHIFT_Y = -0.02, CLIMB_EYE_SHIFT_Z = 0.12;
		placed.origin = (body->get_transform() * body->get_visual_bone_global_pose(_head_bone_idx)).origin +
				body->get_transform().basis.xform(eye_offset + Vector3(0.0, CLIMB_EYE_SHIFT_Y, CLIMB_EYE_SHIFT_Z));
	}
	if (item_hands != nullptr) { // (a reach / squat moves the head after the cached pose this reads: the eye goes with it)
		Object *modifier = as_object(item_hands->get("modifier"));
		if (modifier != nullptr) {
			placed.origin += get_global_transform().basis.inverse().xform((Vector3)modifier->get("head_shift"));
		}
	}
	const Vector2 applied = PlayerLookPoseModifier::applied_look(body);
	const Basis drawn = Basis(Vector3(0, 1, 0), applied.y) * Basis(Vector3(1, 0, 0), applied.x);
	const Basis wanted = Basis(Vector3(0, 1, 0), _look_yaw) * Basis(Vector3(1, 0, 0), _look_pitch);
	placed.basis = climbing ? wanted.orthonormalized() : (wanted * drawn.inverse() * placed.basis).orthonormalized();
	head->set_transform(placed);
}

void Player::_spawn_eye_marker() {
	_eye_marker = memnew(MeshInstance3D);
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(0.03);
	sphere->set_height(0.06);
	_eye_marker->set_mesh(sphere);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(1, 0, 0));
	_eye_marker->set_material_override(material);
	// It's invisible from the FP camera itself (smaller than the near clip distance), but shadow casting ignores camera visibility entirely
	_eye_marker->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(_eye_marker);
}

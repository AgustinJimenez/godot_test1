#include "player_native_internal.h"

namespace {

const char *PATH_FISTS = "res://items/stats/fists_stats.tres";

Variant script_new(const char *p_path) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	return script.is_valid() ? script->call("new") : Variant();
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// binding

void Player::_bind_methods() {
	ADD_SIGNAL(MethodInfo("stunned", PropertyInfo(Variant::VECTOR3, "impulse")));
	ADD_SIGNAL(MethodInfo("recovered_from_stun"));
	ADD_SIGNAL(MethodInfo("got_up"));
	ADD_SIGNAL(MethodInfo("staggered", PropertyInfo(Variant::VECTOR3, "velocity")));

	ClassDB::bind_method(D_METHOD("set_eye_offset", "v"), &Player::set_eye_offset);
	ClassDB::bind_method(D_METHOD("get_eye_offset"), &Player::get_eye_offset);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "eye_offset", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_eye_offset", "get_eye_offset");

	ADD_GROUP("Look", "");
#define PLAYER_BIND_EXPORT(N, T, V, H, S)                                                                  \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &Player::set_##N);                                  \
	ClassDB::bind_method(D_METHOD("get_" #N), &Player::get_##N);                                           \
	ADD_PROPERTY(PropertyInfo(V, #N, H, S), "set_" #N, "get_" #N);
	// (the groups are cosmetic: they only order the inspector)
	PLAYER_BIND_EXPORT(mouse_sensitivity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(pitch_limit_deg, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(head_yaw_limit_deg, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	ADD_GROUP("Movement", "");
	PLAYER_BIND_EXPORT(walk_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(sprint_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(crouch_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(acceleration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(jump_velocity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(roll_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(roll_duration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(roll_cooldown, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(step_height, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(step_rise_rate, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.5,3.0,0.1")
	PLAYER_BIND_EXPORT(stair_hover_speed, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "1.0,30.0,0.5")
	PLAYER_BIND_EXPORT(stair_balance_limit, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,0.05,0.005")
	PLAYER_BIND_EXPORT(stair_balance_strength, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,0.75,0.05")
	PLAYER_BIND_EXPORT(stair_walk_speed_scale, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.25,1.0,0.05")
	PLAYER_BIND_EXPORT(punch_delay_min, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,3.0,0.05")
	PLAYER_BIND_EXPORT(punch_delay_max, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,3.0,0.05")
	PLAYER_BIND_EXPORT(ledge_safety_enabled, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(ledge_short_fall_height, double, Variant::FLOAT, PROPERTY_HINT_RANGE, "0.0,2.0,0.05")
	ADD_GROUP("Stamina", "");
	PLAYER_BIND_EXPORT(sprint_duration, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(stamina_refill_time, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(sprint_recover_fraction, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	ADD_GROUP("", "");
	PLAYER_BIND_EXPORT(landing_roll_enabled, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(landing_roll_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(free_mode_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(free_mode_sprint_multiplier, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(free_mode_min_height, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(free_mode_clearance, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(detached_cam_speed, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(detached_cam_sprint_multiplier, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(detached_cam_sensitivity, double, Variant::FLOAT, PROPERTY_HINT_NONE, "")
	PLAYER_BIND_EXPORT(third_person_start, bool, Variant::BOOL, PROPERTY_HINT_NONE, "")
#undef PLAYER_BIND_EXPORT

#define PLAYER_BIND_PLAIN(N, T, V)                                                                                                                    \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &Player::set_##N);                                                                           \
	ClassDB::bind_method(D_METHOD("get_" #N), &Player::get_##N);                                                                                    \
	ADD_PROPERTY(PropertyInfo(V, #N, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_" #N, "get_" #N);
	PLAYER_PLAIN_PROPS(PLAYER_BIND_PLAIN)
#undef PLAYER_BIND_PLAIN

	ClassDB::bind_method(D_METHOD("set_climb", "value"), &Player::set_climb);
	ClassDB::bind_method(D_METHOD("get_climb"), &Player::get_climb);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "climb", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_climb", "get_climb");
	ClassDB::bind_method(D_METHOD("set__stair_hover_offset_y", "value"), &Player::set__stair_hover_offset_y);
	ClassDB::bind_method(D_METHOD("get__stair_hover_offset_y"), &Player::get__stair_hover_offset_y);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_stair_hover_offset_y", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set__stair_hover_offset_y", "get__stair_hover_offset_y");
	ClassDB::bind_method(D_METHOD("get__body_rest_y"), &Player::get__body_rest_y);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_body_rest_y", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get__body_rest_y");

	ClassDB::bind_method(D_METHOD("toggle_fov_gizmo"), &Player::toggle_fov_gizmo);
	ClassDB::bind_method(D_METHOD("set_free_mode", "enabled"), &Player::set_free_mode);
	ClassDB::bind_method(D_METHOD("set_detached_camera_active", "enabled"), &Player::set_detached_camera_active);
	ClassDB::bind_method(D_METHOD("get_stair_debug"), &Player::get_stair_debug);
	ClassDB::bind_method(D_METHOD("get_stair_debug_state"), &Player::get_stair_debug_state);
	ClassDB::bind_method(D_METHOD("turn_body", "angle"), &Player::turn_body);
	ClassDB::bind_method(D_METHOD("look_basis"), &Player::look_basis);
	ClassDB::bind_method(D_METHOD("_apply_yaw", "delta_yaw"), &Player::_apply_yaw);
	ClassDB::bind_static_method("Player", D_METHOD("body_mass"), &Player::body_mass);
	ClassDB::bind_static_method("Player", D_METHOD("_grade_along", "normal", "flat_velocity"), &Player::_grade_along);
	ClassDB::bind_method(D_METHOD("carry_item", "item"), &Player::carry_item);
	ClassDB::bind_method(D_METHOD("toggle_equip_item", "item"), &Player::toggle_equip_item);
	ClassDB::bind_method(D_METHOD("is_item_equipped", "item"), &Player::is_item_equipped);
	ClassDB::bind_method(D_METHOD("is_firearm_item", "item"), &Player::is_firearm_item);
	ClassDB::bind_method(D_METHOD("firearm_out"), &Player::firearm_out);
	ClassDB::bind_method(D_METHOD("noise_radius"), &Player::noise_radius);
	ClassDB::bind_method(D_METHOD("stun", "impulse", "seconds"), &Player::stun, DEFVAL(3.0));
	ClassDB::bind_method(D_METHOD("hit", "impulse", "stun_seconds"), &Player::hit, DEFVAL(3.0));
	ClassDB::bind_method(D_METHOD("is_staggering"), &Player::is_staggering);
	ClassDB::bind_method(D_METHOD("is_stunned"), &Player::is_stunned);
	ClassDB::bind_method(D_METHOD("_current_interactable"), &Player::_current_interactable);
	ClassDB::bind_method(D_METHOD("_resolve_body_bone_indices"), &Player::_resolve_body_bone_indices);
	ClassDB::bind_method(D_METHOD("_place_head"), &Player::_place_head);
	ClassDB::bind_method(D_METHOD("_update_weapon_equip"), &Player::_update_weapon_equip);
	ClassDB::bind_method(D_METHOD("_on_weapon_fired", "firearm"), &Player::_on_weapon_fired);
	ClassDB::bind_method(D_METHOD("_on_body_action_finished", "animation_name"), &Player::_on_body_action_finished);
	ClassDB::bind_method(D_METHOD("_on_body_action_contact", "animation_name"), &Player::_on_body_action_contact);
	ClassDB::bind_method(D_METHOD("_on_died"), &Player::_on_died);
	ClassDB::bind_method(D_METHOD("_show_death"), &Player::_show_death);
	ClassDB::bind_method(D_METHOD("_on_got_up"), &Player::_on_got_up);
	ClassDB::bind_method(D_METHOD("_start_third_person"), &Player::_start_third_person);
	ClassDB::bind_method(D_METHOD("_start_ragdoll", "impulse", "limp"), &Player::_start_ragdoll, DEFVAL(Vector3()), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("_activate_mixers"), &Player::_activate_mixers);
	ClassDB::bind_method(D_METHOD("_fix_cloth_taps"), &Player::_fix_cloth_taps);
	ClassDB::bind_method(D_METHOD("_recover_from_stun"), &Player::_recover_from_stun);
	ClassDB::bind_method(D_METHOD("_no_crouch_here"), &Player::_no_crouch_here);
	ClassDB::bind_method(D_METHOD("_set_third_person_zoom", "length"), &Player::_set_third_person_zoom);
	ClassDB::bind_method(D_METHOD("_update_stair_hover", "delta"), &Player::_update_stair_hover);
	ClassDB::bind_method(D_METHOD("_reset_stair_hover"), &Player::_reset_stair_hover);
	ClassDB::bind_method(D_METHOD("_update_capsule", "delta"), &Player::_update_capsule);
}

// ---------------------------------------------------------------------------------------------------------
// small accessors

void Player::set_eye_offset(const Vector3 &p_v) {
	eye_offset = p_v;
	_rebuild_eye_socket();
}

Variant Player::get__stair_hover_offset_y() const {
	return _stair_controller.is_valid() ? _stair_controller->get_hover_offset_y() : 0.0;
}

void Player::set__stair_hover_offset_y(double p_v) {
	if (_stair_controller.is_valid()) {
		_stair_controller->set_hover_offset_y(p_v);
	}
}

double Player::get__body_rest_y() const {
	return _stair_controller.is_valid() ? _stair_controller->get_body_rest_y() : 0.0;
}

void Player::toggle_fov_gizmo() {
	show_fov_gizmo = !show_fov_gizmo;
}

void Player::set_free_mode(bool p_enabled) {
	if (free_mode_enabled == p_enabled) {
		return;
	}
	free_mode_enabled = p_enabled;
	if (p_enabled) {
		set_collision_layer(0);
		set_collision_mask(0);
	} else {
		set_collision_layer(_free_mode_default_collision_layer);
		set_collision_mask(_free_mode_default_collision_mask);
	}
	set_velocity(Vector3());
	_reset_stair_hover();
}

void Player::set_detached_camera_active(bool p_enabled) {
	if (detached_cam_active == p_enabled) {
		return;
	}
	detached_cam_active = p_enabled;
	if (p_enabled) {
		Camera3D *source = _debug_cam_active ? debug_cam : camera;
		detached_cam->set_global_transform(source->get_global_transform());
		_detached_yaw = detached_cam->get_rotation().y;
		_detached_pitch = detached_cam->get_rotation().x;
		detached_cam->make_current();
		hud->call("set_center_dot_visible", false);
	} else {
		(_debug_cam_active ? debug_cam : camera)->make_current();
		hud->call("set_center_dot_visible", !_debug_cam_active);
	}
}

// ---------------------------------------------------------------------------------------------------------
// ready

void Player::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (_stair_controller.is_null()) {
		_stair_controller.instantiate();
	}
	if (_walk_pace.is_null()) {
		_walk_pace.instantiate();
	}
	if (_action_rng.is_null()) {
		_action_rng.instantiate();
	}
	if (_fov_mesh.is_null()) {
		_fov_mesh.instantiate();
	}
	_ledge_commit_reset();
	_fists_stats = ResourceLoader::get_singleton()->load(PATH_FISTS);
	// the @onready ones
	head = Object::cast_to<Node3D>(get_node_or_null("HeadPivot"));
	camera = Object::cast_to<Camera3D>(get_node_or_null("HeadPivot/Camera3D"));
	flashlight = Object::cast_to<SpotLight3D>(get_node_or_null("HeadPivot/Camera3D/Flashlight"));
	interact_ray = Object::cast_to<RayCast3D>(get_node_or_null("HeadPivot/Camera3D/InteractRay"));
	collision = Object::cast_to<CollisionShape3D>(get_node_or_null("CollisionShape3D"));
	capsule = collision->get_shape();
	uncrouch_check = Object::cast_to<ShapeCast3D>(get_node_or_null("UncrouchCheck"));
	hud = get_node_or_null("HUD");
	inventory = get_node_or_null("Inventory");
	melee_weapon = get_node_or_null("MeleeWeapon");
	health = get_node_or_null("Health");
	weapon = get_node_or_null("HeadPivot/Camera3D/WeaponRig");
	machine_gun = get_node_or_null("HeadPivot/Camera3D/MachineGunRig");
	body = Object::cast_to<PlayerBody>(get_node_or_null("Body"));
	_body_id = body->get_instance_id();
	skeleton = body->skeleton; // (Body's _ready() runs before Player's own, as for every child before its parent)
	third_person_arm = Object::cast_to<SpringArm3D>(get_node_or_null("ThirdPersonArm"));
	debug_cam = Object::cast_to<Camera3D>(get_node_or_null("ThirdPersonArm/DebugCam"));
	detached_cam = Object::cast_to<Camera3D>(get_node_or_null("DetachedCam"));

	add_to_group("player");
	_resolve_body_bone_indices();
	_spawn_eye_marker();
	_spawn_fov_gizmo();
	stamina = sprint_duration;
	hud->call("bind_inventory", inventory);
	hud->call("bind_health", health);
	firearms = Array();
	firearms.append(weapon);
	firearms.append(machine_gun);
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		firearm->call("setup", inventory);
		hud->call("bind_weapon", firearm);
		firearm->connect("fired", Callable(this, "_on_weapon_fired").bind(firearm));
	}
	inventory->connect("changed", Callable(this, "_update_weapon_equip"));
	body->connect("action_finished", Callable(this, "_on_body_action_finished"));
	body->connect("action_contact", Callable(this, "_on_body_action_contact"));
	body->connect("character_changed", Callable(this, "_resolve_body_bone_indices"));
	health->connect("died", Callable(this, "_on_died"));
	_action_rng->randomize();
	PlayerItemHands *hands_node = memnew(PlayerItemHands);
	hands_node->setup(this);
	item_hands = hands_node;
	add_child(hands_node);
	if (!OS::get_singleton()->get_cmdline_user_args().has("--ik-tune")) { // (the tuning lab runs in the background: capturing the mouse would take the user's pointer)
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
	}
	_free_mode_default_collision_layer = get_collision_layer();
	_free_mode_default_collision_mask = get_collision_mask();
	_stair_controller->setup(this, body, third_person_arm);
	// Must reach at least as far as step_height, or apply_floor_snap() in the stair controller can fail to find the tread it just lifted onto
	set_floor_snap_length(step_height);
	if (third_person_start) {
		call_deferred("_start_third_person");
	}
}

void Player::_start_third_person() {
	debug_cam->make_current();
	_debug_cam_active = true;
	hud->call("set_center_dot_visible", false);
	_look_pitch = Math::deg_to_rad(OS::get_singleton()->get_environment("PLAYER_PITCH").to_float()); // (-50: from above)
	third_person_arm->set_rotation(Vector3(_look_pitch, third_person_arm->get_rotation().y, third_person_arm->get_rotation().z));
}

void Player::_resolve_body_bone_indices() {
	skeleton = body->skeleton;
	_head_bone_idx = skeleton->find_bone(body->resolve_bone_name("Head"));
	_rebuild_eye_socket();
	if (!skeleton->is_connected("skeleton_updated", Callable(this, "_place_head"))) {
		skeleton->connect("skeleton_updated", Callable(this, "_place_head"));
	}
}

void Player::_rebuild_eye_socket() {
	if (_head_bone_idx < 0 || skeleton == nullptr) {
		return;
	}
	const Transform3D rest = body->get_transform() * skeleton->get_bone_global_rest(_head_bone_idx);
	_eye_socket = rest.affine_inverse() * Transform3D(Basis(), rest.origin + eye_offset);
}

// ---------------------------------------------------------------------------------------------------------
// input

void Player::_process(double p_delta) {
	if (!detached_cam_active) {
		return;
	}
	Input *input = Input::get_singleton();
	const Vector2 input_dir = input->get_vector("move_left", "move_right", "move_forward", "move_back");
	Vector3 move_direction = detached_cam->get_global_transform().basis.xform(Vector3(input_dir.x, 0.0, input_dir.y));
	if (input->is_action_pressed("jump")) {
		move_direction.y += 1.0;
	}
	if (input->is_action_pressed("crouch")) {
		move_direction.y -= 1.0;
	}
	if (move_direction.is_zero_approx()) {
		return;
	}
	double speed = detached_cam_speed;
	if (input->is_action_pressed("sprint")) {
		speed *= detached_cam_sprint_multiplier;
	}
	detached_cam->set_global_position(detached_cam->get_global_position() + move_direction.normalized() * speed * p_delta);
}

void Player::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (_dead) {
		return;
	}
	Input *input = Input::get_singleton();
	const bool captured = input->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED;
	InputEventMouseMotion *motion = Object::cast_to<InputEventMouseMotion>(p_event.ptr());
	if (detached_cam_active && motion != nullptr && captured) {
		// bypasses _apply_yaw()/head.rotation: this camera's yaw/pitch are its own state
		_detached_yaw -= motion->get_relative().x * detached_cam_sensitivity;
		_detached_pitch = dclamp(_detached_pitch - motion->get_relative().y * detached_cam_sensitivity, -1.5, 1.5);
		detached_cam->set_rotation(Vector3(_detached_pitch, _detached_yaw, 0.0));
		return;
	}
	if (motion != nullptr && captured) {
		_apply_yaw(-motion->get_relative().x * mouse_sensitivity);
		_look_pitch = dclamp(_look_pitch - motion->get_relative().y * mouse_sensitivity, -Math::deg_to_rad(pitch_limit_deg), Math::deg_to_rad(pitch_limit_deg));
		if (_debug_cam_active) {
			// Third person: pitch orbits the camera itself using the raw, uncapped pitch (the head follows it up to a natural limit, see _physics_process)
			third_person_arm->set_rotation(Vector3(_look_pitch, third_person_arm->get_rotation().y, third_person_arm->get_rotation().z));
		}
	} else if (p_event->is_action_pressed("flashlight")) {
		flashlight->set_visible(!flashlight->is_visible());
	} else if (p_event->is_action_pressed("crouch") && !detached_cam_active) {
		// the detached camera also descends on "crouch" (see _process()): no body crouch then
		if (climb != nullptr && climb->wants_crouch()) {
			// crouch drops from a ledge instead
		} else if (_no_crouch_here()) {
			// a steep ramp (30 deg and up): no crouching on it
		} else if (_crouched && uncrouch_check->is_colliding()) {
			// no headroom to stand up
		} else {
			_crouched = !_crouched;
		}
	} else if (p_event->is_action_pressed("interact")) {
		Object *target = as_object(_current_interactable());
		if (target != nullptr) {
			const StringName animation = target->get("animation_name");
			if (animation != StringName()) {
				body->play_action_animation(animation, 1.35);
			}
			target->call("interact", this);
		}
	} else if (p_event->is_action_pressed("debug_camera")) {
		if (debug_cam->is_current()) {
			camera->make_current();
			_debug_cam_active = false;
			hud->call("set_center_dot_visible", true);
		} else {
			debug_cam->make_current();
			_debug_cam_active = true;
			hud->call("set_center_dot_visible", false);
			// the orbit pitch has no partner to catch up with (unlike yaw): start level, no snap
			_look_pitch = 0.0;
			third_person_arm->set_rotation(Vector3(0.0, third_person_arm->get_rotation().y, third_person_arm->get_rotation().z));
		}
	} else if (_debug_cam_active && Object::cast_to<InputEventMagnifyGesture>(p_event.ptr()) != nullptr) { // a pinch on a trackpad
		const double factor = Object::cast_to<InputEventMagnifyGesture>(p_event.ptr())->get_factor();
		_set_third_person_zoom(third_person_arm->get_length() - (factor - 1.0) * 6.0 * THIRD_PERSON_ZOOM_STEP);
	} else if (_debug_cam_active && Object::cast_to<InputEventPanGesture>(p_event.ptr()) != nullptr) { // two fingers moving on a trackpad
		const Vector2 delta = Object::cast_to<InputEventPanGesture>(p_event.ptr())->get_delta();
		_set_third_person_zoom(third_person_arm->get_length() + delta.y * THIRD_PERSON_ZOOM_STEP);
	} else if (_debug_cam_active && p_event->is_action_pressed("zoom_in")) {
		_set_third_person_zoom(third_person_arm->get_length() - THIRD_PERSON_ZOOM_STEP);
	} else if (_debug_cam_active && p_event->is_action_pressed("zoom_out")) {
		_set_third_person_zoom(third_person_arm->get_length() + THIRD_PERSON_ZOOM_STEP);
	} else if (p_event->is_action_pressed("inventory")) {
		hud->call("toggle_inventory");
	}
	// "pause" (Esc) is handled by hud.gd's own _unhandled_input (it knows which overlay is open)
}

void Player::_set_third_person_zoom(double p_length) {
	third_person_arm->set_length(dclamp(p_length, THIRD_PERSON_ZOOM_MIN, THIRD_PERSON_ZOOM_MAX));
}

// What the live log records about the stair slowdown (planet recorder): plain numbers and booleans (the log is JSON).
Dictionary Player::get_stair_debug() {
	const Dictionary state = _stair_controller->get_debug_state();
	Camera3D *cam = get_viewport()->get_camera_3d();
	const Vector3 ahead = cam != nullptr ? -cam->get_global_transform().basis.get_column(2) : Vector3(0, 0, -1);
	Dictionary result;
	result["look_yaw_deg"] = UtilityFunctions::snappedf(Math::rad_to_deg(Math::atan2(-ahead.x, -ahead.z)), 0.1);
	result["look_pitch_deg"] = UtilityFunctions::snappedf(Math::rad_to_deg(Math::asin(dclamp(ahead.y, -1.0, 1.0))), 0.1);
	result["slowed"] = _stair_controller->has_recent_transition();
	result["climbing"] = state["climbing"];
	result["step_down_pending"] = UtilityFunctions::is_finite((double)state["pending_step_down_y"]);
	result["hover_cm"] = UtilityFunctions::snappedf(_stair_controller->get_hover_offset_y() * 100.0, 0.1);
	result["floor_deg"] = is_on_floor() ? UtilityFunctions::snappedf(Math::rad_to_deg(get_floor_normal().angle_to(Vector3(0, 1, 0))), 0.1) : -1.0;
	result["playback"] = UtilityFunctions::snappedf(body->locomotion_playback_scale, 0.01);
	return result;
}

Dictionary Player::get_stair_debug_state() const {
	return _stair_controller->get_debug_state();
}

// Head and body rotate about the same (world Y) axis, so their yaws are additive: turn the head first, and once it hits the limit any further input
// carries over 1:1 into rotating the body instead.
void Player::_apply_yaw(double p_delta_yaw) {
	const double limit = Math::deg_to_rad(_can_turn_in_place() ? STAND_TURN_LIMIT_DEG : head_yaw_limit_deg);
	const double new_head_yaw = _look_yaw + p_delta_yaw;
	_look_yaw = dclamp(new_head_yaw, -limit, limit);
	// Third person has no HeadPivot in its parent chain, so it needs this offset applied explicitly
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	const double overflow = new_head_yaw - _look_yaw;
	if (overflow != 0.0) {
		rotate_y(overflow);
	}
}

// While actually walking, the body gradually turns to face wherever the head is looking: this transfers the offset from head to body (the camera's
// look direction is unchanged).
void Player::_catch_up_body_yaw(const Vector2 &p_input_dir, bool p_sprinting, double p_delta) {
	if (p_input_dir.length() < 0.1) {
		return;
	}
	if (climb != nullptr) {
		Object *balance = as_object(climb->balance);
		if (balance != nullptr && (bool)balance->get("balancing") && (bool)balance->get("turn_enabled")) {
			return; // (on a beam the balance turns the body itself: it faces the way it goes, pivoting on the spot)
		}
	}
	const double max_step = Math::deg_to_rad(BODY_CATCHUP_DEG_PER_SEC) * p_delta;
	const double travel_angle = Math::atan2(-p_input_dir.x, -p_input_dir.y);
	double target_offset = _look_yaw;
	if (p_sprinting) {
		target_offset = _look_yaw + travel_angle;
	} else if (!_crouched && PlayerTempWalkNative::turns_body(p_input_dir)) {
		target_offset = _look_yaw + PlayerTempWalkNative::body_turn(p_input_dir, travel_angle);
	}
	if (Math::is_zero_approx(target_offset)) {
		return;
	}
	const double step = dclamp(target_offset, -max_step, max_step);
	if (Math::is_zero_approx(step)) {
		return;
	}
	_look_yaw -= step;
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	rotate_y(step);
}

// The body turns by `angle` (rad, about the vertical) and the camera stays where it is: the balance beam's pivot.
void Player::turn_body(double p_angle) {
	if (Math::is_zero_approx(p_angle)) {
		return;
	}
	_look_yaw -= p_angle;
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	rotate_y(p_angle);
}

Basis Player::look_basis() const {
	return Basis(Vector3(0, 1, 0), get_rotation().y + _look_yaw);
}

// A hard landing while moving rolls out of it: landing after falling faster than `landing_roll_speed` with a direction held or a run on goes into the roll.
bool Player::_begin_roll(const Vector3 &p_direction) {
	if (body->play_action_animation("unarmed_roll", 1.8, 0.16)) {
		_crouched = false;
		_roll_direction = p_direction;
		_roll_time_left = roll_duration;
		_roll_cooldown_left = roll_duration + roll_cooldown;
		return true;
	}
	return false;
}

void Player::_update_landing_roll() {
	if (free_mode_enabled || (climb != nullptr && climb->is_active())) {
		_air_fall_speed = 0.0;
		return;
	}
	if (!is_on_floor()) {
		_air_fall_speed = dmax(_air_fall_speed, -get_velocity().y);
		return;
	}
	const double fell = _air_fall_speed;
	_air_fall_speed = 0.0;
	if (!landing_roll_enabled || fell < landing_roll_speed || _roll_time_left > 0.0 || _crouched) {
		return;
	}
	const Vector3 vel = get_velocity();
	const Vector3 flat(vel.x, 0.0, vel.z);
	const Vector3 way = flat.length() > 1.5 ? flat : (Basis(Vector3(0, 1, 0), get_rotation().y + _look_yaw).xform(Vector3(_smoothed_input_dir.x, 0.0, _smoothed_input_dir.y)));
	if (way.length() < 0.3) { // (a hard landing standing still: the body takes it in a crouch: the generated clip)
		if (body->play_action_animation("gvhmr_HY_HardLand_s0", 1.7, 0.08)) {
			hard_landings += 1;
		}
		return;
	}
	if (_begin_roll(way.normalized())) {
		landing_rolls += 1;
	}
}

// Stopping from a run: letting go of the keys at sprint pace plays the pack's run-to-stop clip while the body slides to a halt at RUN_STOP_DECEL.
void Player::_update_run_stop(bool p_sprinting, double p_delta) {
	_sprint_recent = p_sprinting ? 0.0 : _sprint_recent + p_delta;
	if (_run_stop_left > 0.0) {
		_run_stop_left -= p_delta;
		if (_smoothed_input_dir.length() > 0.5 || !is_on_floor() || _run_stop_left <= 0.0) {
			_run_stop_left = 0.0;
			if (_smoothed_input_dir.length() > 0.5 || !is_on_floor()) {
				body->stop_action("unarmed_run_stop");
			}
		}
		return;
	}
	const Vector3 vel = get_velocity();
	const double flat = Vector2(vel.x, vel.z).length();
	if (run_stop_enabled && _smoothed_input_dir.length() < RUN_STOP_KEY_RELEASE && flat >= RUN_STOP_MIN_SPEED && _sprint_recent < 0.4 &&
			is_on_floor() && !_crouched && !free_mode_enabled && !detached_cam_active && _roll_time_left <= 0.0 &&
			!body->is_action_active() && (climb == nullptr || !climb->is_active())) {
		if (body->play_action_animation("unarmed_run_stop", 1.0, 0.12)) {
			_run_stop_left = 0.8;
		}
	}
}

bool Player::_can_turn_in_place() const {
	const Vector3 vel = get_velocity();
	return TURN_CLIPS_ENABLED && is_on_floor() && !_crouched && !free_mode_enabled && !detached_cam_active && _smoothed_input_dir.length() < 0.1 &&
			Vector2(vel.x, vel.z).length() < 0.5 && _roll_time_left <= 0.0 && (climb == nullptr || !climb->is_active());
}

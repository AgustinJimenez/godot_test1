#include "player_native.h"
#include "player_modifiers_native.h"
#include "player_pose_native.h"
#include "player_ragdoll_native.h"
#include "player_item_hands_native.h"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/input_event_pan_gesture.hpp>
#include <godot_cpp/classes/kinematic_collision3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "player_ledge_nudge_native.h"
#include "player_stair_clips_native.h"
#include "player_temp_walk_native.h"

using namespace godot;

namespace {

const double PI_D = 3.14159265358979323846;
double dmax(double a, double b) { return a > b ? a : b; }
double dmin(double a, double b) { return a < b ? a : b; }
double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

const char *PATH_FISTS = "res://items/stats/fists_stats.tres";
const char *ALS_DIR = "res://assets/models/als_mannequin_standalone/full_set/";
const int ITEM_KIND_WEAPON = 3; // Item.Kind.WEAPON
const int DAMAGE_BLUNT = 0; // DamageInfo.Type.BLUNT

Object *as_object(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	// by id: converting a Variant that holds a freed object straight to a pointer crashes
	return ObjectDB::get_instance((uint64_t)p_value.operator ObjectID());
}

Variant script_new(const char *p_path) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	return script.is_valid() ? script->call("new") : Variant();
}

Array one_exception(Object *p_object) {
	Array a;
	if (CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(p_object)) {
		a.append(collider->get_rid());
	}
	return a;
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
	if (climb != nullptr && climb->update(delta)) {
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
	const bool on_stairs = moving_here && ((_stair_controller->has_recent_transition() && _stair_controller->is_near_stairs()) || PlayerStairClips::on_staircase(this));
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
			anim_input,
			_safe_zone_descent_active && !is_on_floor());
	if (climb != nullptr) {
		climb->balance_animate(); // (a body on a beam plays the generated beam clips over the locomotion's)
	}
	if (_safe_zone_descent_active && !is_on_floor()) {
		_safe_zone_descent_was_airborne = true;
	} else if (_safe_zone_descent_was_airborne && is_on_floor()) {
		_safe_zone_descent_active = false;
		_safe_zone_descent_was_airborne = false;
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
	const bool climbing = climb != nullptr && climb->state != PlayerClimb::FREE;
	if (climb != nullptr) {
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

void Player::_spawn_fov_gizmo() {
	_fov_gizmo = memnew(MeshInstance3D);
	_fov_gizmo->set_mesh(_fov_mesh);
	// The mesh's vertices are written in world space each frame, so this node must ignore the Player's own transform rather than compose with it.
	_fov_gizmo->set_as_top_level(true);
	_fov_gizmo->set_visible(false);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(1, 0.25, 0.25));
	_fov_gizmo->set_material_override(material);
	add_child(_fov_gizmo);
}

// Wireframe pyramid from the camera's actual global transform/fov, out to FOV_GIZMO_DISTANCE.
void Player::_update_fov_gizmo() {
	_fov_gizmo->set_visible(_debug_cam_active && show_fov_gizmo);
	if (!_fov_gizmo->is_visible()) {
		return;
	}
	const Transform3D cam_t = camera->get_global_transform();
	const double half_h = Math::tan(Math::deg_to_rad(camera->get_fov() * 0.5)) * FOV_GIZMO_DISTANCE;
	const Vector2 size = get_viewport()->get_visible_rect().size;
	const double half_w = half_h * (size.y != 0.0 ? size.x / size.y : 1.0);
	const Vector3 corners[4] = {
		cam_t.xform(Vector3(-half_w, half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(half_w, half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(half_w, -half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(-half_w, -half_h, -FOV_GIZMO_DISTANCE)),
	};
	_fov_mesh->clear_surfaces();
	_fov_mesh->surface_begin(Mesh::PRIMITIVE_LINES);
	for (const Vector3 &corner : corners) {
		_fov_mesh->surface_add_vertex(cam_t.origin);
		_fov_mesh->surface_add_vertex(corner);
	}
	for (int i = 0; i < 4; i++) {
		_fov_mesh->surface_add_vertex(corners[i]);
		_fov_mesh->surface_add_vertex(corners[(i + 1) % 4]);
	}
	_fov_mesh->surface_end();
}

bool Player::_update_stamina(double p_delta, const Vector2 &p_input_dir) {
	// Sprint only counts while actually moving forward, standing up, and not on a slope (it is walked there: the pace caps and the slope clips play).
	const bool wants_sprint = gameplay_action_input_enabled && Input::get_singleton()->is_action_pressed("sprint") && !_crouched && p_input_dir.y < -0.1 && !body->slope_ends_sprint();
	const bool sprinting = wants_sprint && !_sprint_locked && stamina > 0.0;
	if (sprinting) {
		stamina = dmax(stamina - p_delta, 0.0);
		if (stamina == 0.0) {
			_sprint_locked = true;
		}
	} else {
		stamina = dmin(stamina + p_delta * sprint_duration / stamina_refill_time, sprint_duration);
		if (_sprint_locked && stamina >= sprint_duration * sprint_recover_fraction) {
			_sprint_locked = false;
		}
	}
	hud->call("set_stamina", stamina, sprint_duration);
	return sprinting;
}

void Player::_update_capsule(double p_delta) {
	const double target_height = _crouched ? CROUCH_CAPSULE_HEIGHT : STAND_CAPSULE_HEIGHT;
	capsule->set_height(Math::lerp((double)capsule->get_height(), target_height, 8.0 * p_delta));
	Vector3 position = collision->get_position();
	position.y = capsule->get_height() * 0.5;
	collision->set_position(position);
}

// ---------------------------------------------------------------------------------------------------------
// items

void Player::_update_weapon_equip() {
	Object *item = as_object(equipped_item);
	if (item != nullptr && (int64_t)inventory->call("count_of", item) == 0) {
		equipped_item = Variant();
	}
	if (equipped_item.get_type() == Variant::NIL && (int64_t)inventory->call("count_of", weapon->get("weapon_item")) > 0) {
		equipped_item = weapon->get("weapon_item");
	}
	_apply_equipped_item();
}

// Puts `item` in the right hand as the carried / held item (an apple, a stone, a bar: any item with a held model), or empties the hand with null.
void Player::carry_item(const Variant &p_item) {
	equipped_item = p_item;
	_apply_equipped_item();
}

bool Player::toggle_equip_item(const Variant &p_item) {
	Object *item = as_object(p_item);
	if (item == nullptr || (int)item->get("kind") != ITEM_KIND_WEAPON || (int64_t)inventory->call("count_of", item) == 0) {
		return false;
	}
	equipped_item = (as_object(equipped_item) == item) ? Variant() : p_item;
	_apply_equipped_item();
	return as_object(equipped_item) == item;
}

bool Player::is_item_equipped(const Variant &p_item) const {
	return as_object(equipped_item) == as_object(p_item);
}

void Player::_apply_equipped_item() {
	Object *item = as_object(equipped_item);
	for (int i = 0; i < firearms.size(); i++) { // the rig of the equipped item (if it is a firearm) comes out, the others go away
		Object *firearm = firearms[i];
		firearm->set("equipped", item != nullptr && as_object(firearm->get("weapon_item")) == item);
	}
	body->set_equipped_item(equipped_item); // (the hand model in the third-person view: the stick, the pistol, the machine gun, the sword...)
	if (item != nullptr && firearm_out().get_type() == Variant::NIL) {
		flashlight->set_visible(false);
	}
}

bool Player::is_firearm_item(const Variant &p_item) const {
	Object *item = as_object(p_item);
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		if (item != nullptr && as_object(firearm->get("weapon_item")) == item) {
			return true;
		}
	}
	return false;
}

Variant Player::firearm_out() const {
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		if ((bool)firearm->get("equipped")) {
			return firearm;
		}
	}
	return Variant();
}

void Player::_on_weapon_fired(const Variant &p_firearm) {
	// Recoil stays player-side: the weapon signals up, the player owns the head.
	Object *firearm = as_object(p_firearm);
	_look_pitch = dmin(_look_pitch + (double)firearm->get("recoil_pitch"), Math::deg_to_rad(pitch_limit_deg));
}

void Player::_on_body_action_finished(const StringName &p_name) {
	if (p_name == _pending_melee_animation) {
		_clear_pending_melee();
	}
	if (p_name != StringName("moves/unarmed_punch_jab") && p_name != StringName("moves/unarmed_punch_cross") && p_name != StringName("moves/weapon_sword_attack")) {
		return;
	}
	const double low = dmin(punch_delay_min, punch_delay_max);
	const double high = dmax(punch_delay_min, punch_delay_max);
	_punch_cooldown_left = _action_rng->randf_range(low, high);
}

void Player::_on_body_action_contact(const StringName &p_name) {
	if (p_name != _pending_melee_animation) {
		return;
	}
	const Basis aim = get_global_transform().basis * Basis(Vector3(0, 1, 0), _look_yaw) * Basis(Vector3(1, 0, 0), _look_pitch);
	melee_weapon->call("attack_from", get_world_3d(), get_global_position() + Vector3(0, 1, 0) * MELEE_ORIGIN_HEIGHT, -aim.get_column(2),
			_pending_melee_damage, _pending_melee_range, DAMAGE_BLUNT, this, _pending_melee_stats);
	_clear_pending_melee();
}

void Player::_clear_pending_melee() {
	_pending_melee_animation = StringName();
	_pending_melee_damage = 0.0;
	_pending_melee_stats = Variant();
	_pending_melee_range = 0.0;
}

// Radius (meters) at which the player's current movement noise can be heard by AI: crouching stays quiet, sprinting carries the farthest.
double Player::noise_radius() const {
	if (_crouched) {
		return 2.5;
	}
	const Vector3 vel = get_velocity();
	const double speed = Vector2(vel.x, vel.z).length();
	if (speed < 0.1) {
		return 0.0;
	}
	return Math::lerp(4.0, 9.0, dclamp(speed / sprint_speed, 0.0, 1.0));
}

// ---------------------------------------------------------------------------------------------------------
// death, stun and stagger

void Player::_on_died() {
	_dead = true;
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		firearm->set("equipped", false);
	}
	hud->call("set_prompt", "");
	if (!_start_ragdoll(Vector3(), true)) {
		hud->call("show_death");
		return;
	}
	get_tree()->create_timer(ragdoll_death_seconds)->connect("timeout", Callable(this, "_show_death")); // (the death screen pauses the game: it comes up after the body lay there a while)
}

void Player::_show_death() {
	hud->call("show_death");
}

bool Player::_start_ragdoll(const Vector3 &p_impulse, bool p_limp) {
	if (body == nullptr || body->skeleton == nullptr) {
		return false;
	}
	if (!OS::get_singleton()->get_environment("PLAYER_NO_RAGDOLL").is_empty()) { // (a perf switch: no ragdoll is ever built, the blow does nothing)
		return false;
	}
	const TypedArray<Node> mixers = body->find_children("*", "AnimationMixer", true, false);
	for (int i = 0; i < mixers.size(); i++) {
		Object::cast_to<AnimationMixer>((Object *)mixers[i])->set_active(false);
	}
	_mixers_off = true;
	Ref<PlayerRagdoll> made_ragdoll;
	made_ragdoll.instantiate();
	_ragdoll = made_ragdoll;
	Object *ragdoll = as_object(_ragdoll);
	Array exceptions = Array(Array(), Variant::OBJECT, StringName("CollisionObject3D"), Variant());
	exceptions.append(this);
	if (ragdoll == nullptr || !(bool)ragdoll->call("build", body->skeleton, exceptions)) {
		if (ragdoll != nullptr) {
			ragdoll->call("dispose");
		}
		_ragdoll = Variant();
		_activate_mixers(); // (the animation must not stay switched off with no ragdoll to replace it: a frozen mid-stride pose while the capsule moves)
		return false;
	}
	body->_cloth_pose_taps_last(); // (the ragdoll's simulator was just added to the skeleton: the cloth solvers' pose tap must be after it)
	_ragdoll_taps_fixed = false;
	ragdoll->set("limp", p_limp);
	ragdoll->call("start", get_velocity(), p_impulse);
	return true;
}

// The ragdoll's simulator is added to the skeleton (and rebuilt when the simulation starts): the clothes' pose taps must run after it.
void Player::_fix_cloth_taps() {
	Object *ragdoll = as_object(_ragdoll);
	if (ragdoll != nullptr && (bool)ragdoll->call("is_active") && !_ragdoll_taps_fixed) {
		_ragdoll_taps_fixed = true;
		body->_cloth_pose_taps_last();
	}
}

void Player::_activate_mixers() {
	_mixers_off = false;
	if (body == nullptr) {
		return;
	}
	const TypedArray<Node> mixers = body->find_children("*", "AnimationMixer", true, false);
	for (int i = 0; i < mixers.size(); i++) {
		Object::cast_to<AnimationMixer>((Object *)mixers[i])->set_active(true);
	}
}

// A hit that knocks the character down for a while: it goes ragdoll with `impulse` (N s) on the chest for `seconds`, then gets up where its body ended.
bool Player::stun(const Vector3 &p_impulse, double p_seconds) {
	if (_dead || _stun_left > 0.0 || !_start_ragdoll(p_impulse)) {
		return false;
	}
	_stun_left = p_seconds;
	emit_signal("stunned", p_impulse);
	return true;
}

// A blow on the body. A small one (about 2.6 m/s of speed) is only a stagger; a bigger one (up to 3.8 m/s) is the same stagger that ends in a fall, and a
// hard one, a blow from below or one in the air is a stun at once. True if it hit.
bool Player::hit(const Vector3 &p_impulse, double p_stun_seconds) {
	if (_dead || _stun_left > 0.0) {
		return false;
	}
	const Vector3 speed_given = p_impulse / BODY_MASS;
	const Vector3 flat(speed_given.x, 0.0, speed_given.z);
	if (!is_on_floor() || speed_given.y > 2.0 || flat.length() > STAGGER_FALL_SPEED || _roll_time_left > 0.0 || free_mode_enabled) {
		return stun(p_impulse, p_stun_seconds);
	}
	_stagger_velocity = _stagger_left > 0.0 ? (_stagger_velocity * (_stagger_left / _stagger_total) + flat) : flat; // (a second blow adds to what is left of the first)
	_stagger_total = 0.5 + 0.35 * dmin(_stagger_velocity.length(), 4.0);
	_stagger_left = _stagger_total;
	_stagger_fall_seconds = _stagger_velocity.length() > STAGGER_MAX_SPEED ? p_stun_seconds : 0.0;
	emit_signal("staggered", _stagger_velocity);
	return true;
}

bool Player::is_staggering() const {
	return _stagger_left > 0.0;
}

bool Player::is_stunned() const {
	return _stun_left > 0.0;
}

// The chest leans the way the body accelerates. Third person only: the first-person view follows the head, which the lean would sway.
void Player::_update_inertia_lean(double p_delta) {
	if (body == nullptr || body->skeleton == nullptr) {
		return;
	}
	if (as_object(_inertia_lean) == nullptr) {
		_inertia_lean = Variant(memnew(PlayerInertiaLeanModifier));
		Object *lean = as_object(_inertia_lean);
		if (lean == nullptr) {
			return;
		}
		Node *lean_node = Object::cast_to<Node>(lean);
		lean_node->set_name("InertiaLean");
		body->skeleton->add_child(lean_node);
		body->skeleton->move_child(lean_node, 0); // (right after the animation, before the foot IK)
		body->_cloth_pose_taps_last();
	}
	Object *lean = as_object(_inertia_lean);
	lean->set("enabled", inertia_lean_enabled && !camera->is_current() && _stun_left <= 0.0 && _roll_time_left <= 0.0 && (climb == nullptr || !climb->is_active()));
	lean->call("update", get_velocity(), is_on_floor(), p_delta);
}

// The upper body's reaction (lean, arms out) for the stagger's strength now; its modifier is made at the first use.
void Player::_update_stagger_look(const Vector3 &p_direction, double p_amount, double p_delta) {
	if (as_object(_stagger_modifier) == nullptr) {
		if (p_amount <= 0.0 || body == nullptr || body->skeleton == nullptr) {
			return;
		}
		_stagger_modifier = Variant(memnew(PlayerStaggerModifier));
		Object *modifier = as_object(_stagger_modifier);
		if (modifier == nullptr) {
			return;
		}
		Node *modifier_node = Object::cast_to<Node>(modifier);
		modifier_node->set_name("StaggerModifier");
		body->skeleton->add_child(modifier_node);
		body->skeleton->move_child(modifier_node, 0); // (right after the animation, before the foot IK)
		body->_cloth_pose_taps_last();
	}
	as_object(_stagger_modifier)->call("update", p_direction, p_amount, p_delta);
}

void Player::_on_got_up() {
	emit_signal("got_up");
}

// The stun is over: the capsule goes to where the ragdoll's pelvis lay, the ragdoll is taken down, the animation goes on, and the pose the ragdoll lay in
// blends into it (PlayerGetUpModifier) so the body rises instead of popping.
void Player::_recover_from_stun() {
	Dictionary lying_world; // bone index -> the pose it had in the world (the ragdoll's)
	Object *ragdoll = as_object(_ragdoll);
	if (ragdoll != nullptr) {
		const int bone_count = body->skeleton->get_bone_count();
		for (int bone = 0; bone < bone_count; bone++) {
			lying_world[bone] = body->skeleton->get_global_transform() * (Transform3D)ragdoll->call("pose_of", bone);
		}
		const Dictionary bodies = ragdoll->get("bodies");
		PhysicalBone3D *pelvis = Object::cast_to<PhysicalBone3D>((Object *)bodies.get("pelvis", Variant()));
		if (pelvis != nullptr) {
			// the capsule goes on the floor under the pelvis: placed above it, it fell to the floor after the lying pose had been taken in its frame
			Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(pelvis->get_global_position() + Vector3(0, 0.3, 0), pelvis->get_global_position() + Vector3(0, -2.0, 0));
			query->set_exclude(one_exception(this));
			query->set_collision_mask(1);
			const Dictionary ground = get_world_3d()->get_direct_space_state()->intersect_ray(query);
			const double floor_y = !ground.is_empty() ? ((Vector3)ground["position"]).y + 0.002 : pelvis->get_global_position().y + 0.1;
			set_global_position(Vector3(pelvis->get_global_position().x, floor_y, pelvis->get_global_position().z));
		}
		ragdoll->call("dispose");
		_ragdoll = Variant();
	}
	set_velocity(Vector3());
	_activate_mixers();
	const Variant get_up_clip = _prepare_get_up_clip(lying_world);
	if (!lying_world.is_empty()) {
		const Transform3D to_skeleton = body->skeleton->get_global_transform().affine_inverse(); // (the capsule has moved: the world poses are put in the skeleton's new frame)
		Dictionary globals;
		const Array bones = lying_world.keys();
		for (int i = 0; i < bones.size(); i++) {
			globals[bones[i]] = to_skeleton * (Transform3D)lying_world[bones[i]];
		}
		Dictionary locals;
		for (int i = 0; i < bones.size(); i++) {
			const int bone = bones[i];
			const int parent = body->skeleton->get_bone_parent(bone);
			locals[bone] = parent >= 0 ? ((Transform3D)globals[parent]).affine_inverse() * (Transform3D)globals[bone] : (Transform3D)globals[bone];
		}
		if (as_object(_get_up) == nullptr) {
			_get_up = Variant(memnew(PlayerGetUpModifier));
			Object *get_up = as_object(_get_up);
			if (get_up != nullptr) {
				Node *get_up_node = Object::cast_to<Node>(get_up);
				get_up_node->set_name("GetUpModifier");
				get_up->connect("finished", Callable(this, "_on_got_up"));
				body->skeleton->add_child(get_up_node); // (last: after the foot IK)
				body->_cloth_pose_taps_last(); // (and the cloth taps after it)
				if (body->_lib.is_valid() && body->_lib->has_animation("unarmed_crouch_idle")) {
					get_up->call("set_waypoint", body->skeleton, body->_lib->get_animation("unarmed_crouch_idle")); // (it rises through a crouch)
				}
			}
		}
		if (Object *get_up = as_object(_get_up)) {
			get_up->call("begin", locals, get_up_clip);
		}
	}
	emit_signal("recovered_from_stun");
}

// The get-up clip that fits the way the body lies (on its back: GetUp_Back; face down: GetUp_Front), and the body turned about its vertical axis so it lies
// the way the clip starts. Null when there is no fitting clip: the pose blend.
Variant Player::_prepare_get_up_clip(const Dictionary &p_lying_world) {
	const Dictionary map = body->_target_humanoid_map;
	const char *names[3] = { "Hips", "Head", "Spine2" };
	int bones[3];
	for (int i = 0; i < 3; i++) {
		bones[i] = body->skeleton->find_bone(String(map.get(names[i], "")));
	}
	if (p_lying_world.is_empty() || bones[0] == -1 || bones[1] == -1 || bones[2] == -1) {
		return Variant();
	}
	const Transform3D hips_world = p_lying_world[bones[0]];
	const Transform3D head_world = p_lying_world[bones[1]];
	const Transform3D chest_world = p_lying_world[bones[2]];
	const Basis skeleton_basis = body->skeleton->get_global_transform().basis.orthonormalized();
	const Basis chest_rest = skeleton_basis * body->skeleton->get_bone_global_rest(bones[2]).basis;
	const Vector3 chest_forward = (chest_world.basis * chest_rest.inverse()).xform(skeleton_basis.xform(Vector3(0, 0, 1))); // (the mixamo rig faces +z)
	const bool on_back = chest_forward.y > 0.0;
	Vector3 head_direction = head_world.origin - hips_world.origin;
	head_direction.y = 0.0;
	if (head_direction.length() < 0.15) {
		return Variant(); // (the head is not along the floor: it does not lie like a get-up clip starts)
	}
	const String key = on_back ? "back" : "front";
	if (!_get_up_clips.has(key)) {
		const String clip_name = on_back ? "ALS_CLF_GetUp_Back" : "ALS_CLF_GetUp_Front"; // (res://assets/models/als_mannequin_standalone/full_set/): the ALS get-ups, retargeted at first use
		_get_up_clips[key] = PlayerTempWalk::_als(body, String(ALS_DIR) + clip_name + String(".fbx"));
	}
	const Variant clip = _get_up_clips[key];
	if (clip.get_type() == Variant::NIL) {
		return Variant();
	}
	const Vector3 facing = (on_back ? -head_direction : head_direction).normalized();
	const Vector3 current = Vector3(skeleton_basis.get_column(2).x, 0.0, skeleton_basis.get_column(2).z).normalized();
	const double turn = current.signed_angle_to(facing, Vector3(0, 1, 0));
	rotate_y(turn);
	_look_yaw = UtilityFunctions::wrapf(_look_yaw - turn, -PI_D, PI_D);
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	return clip;
}

Variant Player::_current_interactable() const {
	Object *collider = interact_ray->get_collider();
	if (Node *node = Object::cast_to<Node>(collider)) {
		Node *found = node->get_node_or_null("Interactable");
		if (found != nullptr && (bool)found->get("enabled")) {
			return found;
		}
	}
	return Variant();
}

// ---------------------------------------------------------------------------------------------------------
// the ledge safety

// Prevents walking or sliding off elevated platforms/stairs into the void. Probes ahead of the capsule. If the requested direction leads over a drop larger
// than a step, reject that whole input.
Vector3 Player::_clamp_direction_to_ledge(const Vector3 &p_dir) {
	if (!ledge_safety_enabled || !is_on_floor() || p_dir.is_zero_approx() || _stair_controller->is_climbing() || get_velocity().y > JUMP_VELOCITY_THRESHOLD) {
		return p_dir;
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return p_dir;
	}
	const uint32_t mask = get_collision_mask() | (1u << 5) | 1u;
	const double probe_dist = 0.30;
	const Vector3 forward = p_dir.normalized() * probe_dist;
	const Vector3 center_p = get_global_position() + forward;
	const double probe_up = step_height + 0.1;
	const Vector3 from_p = center_p + Vector3(0, 1, 0) * probe_up;
	const Vector3 to_p = from_p + Vector3(0, -1, 0) * (probe_up + _ledge_allowed_drop());
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from_p, to_p, mask);
	query->set_exclude(one_exception(this));
	const Dictionary hit = space->intersect_ray(query);
	const bool center_is_void = hit.is_empty() || ((Vector3)hit["position"]).y < get_global_position().y - _ledge_allowed_drop();
	if (!center_is_void) {
		return p_dir;
	}
	_ledge_direction_blocked = true;
	Vector3 vel = get_velocity();
	vel.x = 0.0;
	vel.z = 0.0;
	set_velocity(vel);
	return Vector3();
}

void Player::_nudge_to_ledge_safe_zone(double p_delta) {
	if (get_velocity().y > JUMP_VELOCITY_THRESHOLD) {
		_safe_zone_descent_active = false;
		_safe_zone_descent_was_airborne = false;
		return;
	}
	if (!ledge_safety_enabled || !is_on_floor() || !_smoothed_input_dir.is_zero_approx() || _stair_controller->is_climbing()) {
		return;
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return;
	}
	const uint32_t mask = get_collision_mask() | (1u << 5) | 1u;
	const double probe_up = 0.2;
	const double probe_down = _ledge_support_probe_down(probe_up);
	if (is_on_floor() && !_safe_zone_descent_was_airborne) {
		_safe_zone_descent_active = false; // (v1's ground sampler used to push the body to a safe root here; v2 has its own ledge nudge)
	}
	const Vector3 center_from = get_global_position() + Vector3(0, 1, 0) * probe_up;
	Ref<PhysicsRayQueryParameters3D> center_q = PhysicsRayQueryParameters3D::create(center_from, center_from + Vector3(0, -1, 0) * probe_down, mask);
	center_q->set_exclude(one_exception(this));
	const Dictionary center_hit = space->intersect_ray(center_q);
	if (!center_hit.is_empty() && ((Vector3)center_hit["normal"]).dot(Vector3(0, 1, 0)) < 0.99) {
		return;
	}
	const Vector3 offsets[4] = { Vector3(0.35, 0.0, 0.0), Vector3(-0.35, 0.0, 0.0), Vector3(0.0, 0.0, 0.35), Vector3(0.0, 0.0, -0.35) };
	Vector3 nudge_dir;
	for (const Vector3 &offset : offsets) {
		const Vector3 from_p = get_global_position() + offset + Vector3(0, 1, 0) * probe_up;
		const Vector3 to_p = from_p + Vector3(0, -1, 0) * probe_down;
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from_p, to_p, mask);
		q->set_exclude(one_exception(this));
		if (space->intersect_ray(q).is_empty()) {
			nudge_dir -= offset;
		}
	}
	if (nudge_dir.length_squared() > 0.01) {
		const Vector3 dir = nudge_dir.normalized();
		const Vector3 safe_p = get_global_position() + dir * 0.25 + Vector3(0, 1, 0) * probe_up;
		Ref<PhysicsRayQueryParameters3D> safe_q = PhysicsRayQueryParameters3D::create(safe_p, safe_p + Vector3(0, -1, 0) * probe_down, mask);
		safe_q->set_exclude(one_exception(this));
		if (!space->intersect_ray(safe_q).is_empty()) {
			set_global_position(get_global_position() + dir * (2.0 * p_delta));
		}
	}
}

double Player::_ledge_support_probe_down(double p_origin_up) const {
	return p_origin_up + step_height + LEDGE_FOOT_SUPPORT_MARGIN;
}

double Player::_ledge_allowed_drop() const {
	return dmax(step_height + LEDGE_FOOT_SUPPORT_MARGIN, ledge_short_fall_height);
}

bool Player::_no_crouch_here() const {
	return is_on_floor() && get_floor_normal().angle_to(Vector3(0, 1, 0)) >= Math::deg_to_rad(NO_CROUCH_TILT_DEG);
}

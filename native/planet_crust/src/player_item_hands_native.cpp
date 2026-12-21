#include "player_item_hands_native.h"

#include "hand_hold_ik_native.h"
#include "player_body_native.h"
#include "player_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/spring_arm3d.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <cmath>

using namespace godot;

namespace {

constexpr double HAND_WARM_UP_DELAY = 2.0;
constexpr double REACH_TIME = 0.5;
constexpr double GRAB_PAUSE = 0.1;
constexpr double RETURN_TIME = 0.45;
constexpr double GRIP_HOLD = 0.3;
constexpr double WINDUP_TIME = 0.3;
constexpr double SWING_TIME = 0.14;
constexpr double FOLLOW_TIME = 0.3;
constexpr double EAT_TIME = 1.1;
constexpr double STRIKE_BACK = 0.22;
constexpr double STRIKE_HIT = 0.12;
constexpr double STRIKE_RECOVER = 0.32;
constexpr double ELBOW_SIDE = 0.15;
constexpr double TURN_COMFORT_DEG = 20.0;
constexpr double TURN_MAX_DEG = 50.0;
constexpr double TURN_RATE = 2.0;
constexpr double WRIST_BACK = 0.075;
constexpr double THROW_SPEED = 9.5;
constexpr double THROWN_DAMAGE_SHARE = 1.5;
constexpr double THROW_LIFT = 2.2;
constexpr double LEAN_MAX_FIRST_PERSON_DEG = 28.0;
constexpr double LOW_PICKUP_BELOW = 0.45;
constexpr double APPROACH_STOP_LEAD = 0.38;
constexpr double STAND_SHOULDER_SHIFT = 0.17;
constexpr double STAND_EXTRA_TIME = 2.0;
constexpr double STAND_TOLERANCE = 0.12;
constexpr double STAND_YAW_TOLERANCE_DEG = 20.0;
constexpr double APPROACH_STOP = 0.4;
constexpr double APPROACH_TIMEOUT = 2.5;
constexpr double LOW_PICKUP_SLOWDOWN = 1.8;
constexpr double SQUAT_DROP = 0.45;
constexpr double LEAN_MAX_SQUAT_DEG = 75.0;
constexpr bool PICKUP_CLIP_ENABLED = false;
constexpr bool EAT_CLIP_ENABLED = false;
constexpr double PICKUP_CLIP_SPEED = 0.8;
constexpr double EAT_CLIP_CONTACT = 0.5;
constexpr int PREWARM_FRAME = 20;
constexpr double CLIP_RETURN_SLOWDOWN = 1.0;
constexpr double CLIP_HANDOVER = 0.25;
constexpr double EAT_ELBOW_OUT = 0.4;
constexpr double BLEND_RATE = 3.5;
constexpr double REACH_HOVER = 0.2;
constexpr double LOW_HOVER_SHARE = 0.0;
constexpr double REACH_RESIDUAL = 0.010;
constexpr double ROUND_REACH_RESIDUAL = 0.022;
constexpr double REACH_HOVER_FROM = 0.75;
constexpr double LOW_PICKUP_CLEARANCE = 0.004;
constexpr double PICKUP_CLEARANCE = 0.025;
constexpr double PALM_ROLL = 0.9;
constexpr double PALM_TILT = 0.5;
constexpr double STOW_TIME = 0.5;

double smoothstep(double p_from, double p_to, double p_x) {
	if (p_from == p_to) {
		return p_x < p_from ? 0.0 : 1.0;
	}
	const double t = std::fmax(0.0, std::fmin(1.0, (p_x - p_from) / (p_to - p_from)));
	return t * t * (3.0 - 2.0 * t);
}
double move_toward_d(double p_from, double p_to, double p_delta) {
	return std::abs(p_to - p_from) <= p_delta ? p_to : p_from + (p_to > p_from ? p_delta : -p_delta);
}
double lerp_d(double a, double b, double t) { return a + (b - a) * t; }
double clamp_d(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double angle_difference_d(double p_from, double p_to) {
	const double tau = 6.28318530717958647692;
	double difference = std::fmod(p_to - p_from, tau);
	return std::fmod(2.0 * difference, tau) - difference;
}
Object *live(const Variant &p_value) {
	if (p_value.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	Object *object = p_value;
	return object != nullptr && ObjectDB::get_instance(object->get_instance_id()) != nullptr ? object : nullptr;
}
Object *live_id(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}

} // namespace

void PlayerItemHands::_bind_methods() {
	BIND_ENUM_CONSTANT(IDLE);
	BIND_ENUM_CONSTANT(REACH);
	BIND_ENUM_CONSTANT(RETURN);
	BIND_ENUM_CONSTANT(WINDUP);
	BIND_ENUM_CONSTANT(SWING);
	BIND_ENUM_CONSTANT(FOLLOW);
	BIND_ENUM_CONSTANT(EAT);
	BIND_ENUM_CONSTANT(STRIKE);
	BIND_ENUM_CONSTANT(STOW);
	BIND_ENUM_CONSTANT(CLIP_THROW);
	BIND_ENUM_CONSTANT(CLIP_SWING);
	BIND_ENUM_CONSTANT(CLIP_EAT);

	ADD_SIGNAL(MethodInfo("grabbed", PropertyInfo(Variant::OBJECT, "item")));
	ADD_SIGNAL(MethodInfo("thrown", PropertyInfo(Variant::OBJECT, "body")));
	ADD_SIGNAL(MethodInfo("used", PropertyInfo(Variant::OBJECT, "item")));
	ADD_SIGNAL(MethodInfo("struck", PropertyInfo(Variant::OBJECT, "item")));
	ADD_SIGNAL(MethodInfo("finished"));

	ClassDB::bind_method(D_METHOD("get_player"), &PlayerItemHands::get_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_player");
	ClassDB::bind_method(D_METHOD("get_mode"), &PlayerItemHands::get_mode);
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &PlayerItemHands::set_mode);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_mode", "get_mode");
	ClassDB::bind_method(D_METHOD("get_carried"), &PlayerItemHands::get_carried);
	ClassDB::bind_method(D_METHOD("set_carried", "value"), &PlayerItemHands::set_carried);
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "carried", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_carried", "get_carried");
	ClassDB::bind_method(D_METHOD("get_modifier"), &PlayerItemHands::get_modifier);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "modifier", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_modifier");
	ClassDB::bind_method(D_METHOD("get_wrist_error"), &PlayerItemHands::get_wrist_error);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wrist_error", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_wrist_error");
	ClassDB::bind_method(D_METHOD("get_reach_errors"), &PlayerItemHands::get_reach_errors);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "reach_errors", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_reach_errors");
	ClassDB::bind_method(D_METHOD("get_t"), &PlayerItemHands::get_t);
	ClassDB::bind_method(D_METHOD("set_t", "value"), &PlayerItemHands::set_t);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_t", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_t", "get_t");
	ClassDB::bind_method(D_METHOD("get_approaching"), &PlayerItemHands::get_approaching);
	ClassDB::bind_method(D_METHOD("set_approaching", "value"), &PlayerItemHands::set_approaching);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_approaching", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_approaching", "get_approaching");
	ClassDB::bind_method(D_METHOD("get_scrub_active"), &PlayerItemHands::get_scrub_active);
	ClassDB::bind_method(D_METHOD("set_scrub_active", "value"), &PlayerItemHands::set_scrub_active);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "scrub_active", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_scrub_active", "get_scrub_active");
	ClassDB::bind_method(D_METHOD("get_scrub_time"), &PlayerItemHands::get_scrub_time);
	ClassDB::bind_method(D_METHOD("set_scrub_time", "value"), &PlayerItemHands::set_scrub_time);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scrub_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_scrub_time", "get_scrub_time");
	ClassDB::bind_method(D_METHOD("get_pickup"), &PlayerItemHands::get_pickup);
	ClassDB::bind_method(D_METHOD("set_pickup", "value"), &PlayerItemHands::set_pickup);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_pickup", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_pickup", "get_pickup");
	ClassDB::bind_method(D_METHOD("get_stand_wanted"), &PlayerItemHands::get_stand_wanted);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_stand_wanted", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_stand_wanted");
	ClassDB::bind_method(D_METHOD("get_stand_point"), &PlayerItemHands::get_stand_point);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "_stand_point", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_stand_point");
	ClassDB::bind_method(D_METHOD("get_stand_yaw"), &PlayerItemHands::get_stand_yaw);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_stand_yaw", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_stand_yaw");

	ClassDB::bind_method(D_METHOD("setup", "player"), &PlayerItemHands::setup);
	ClassDB::bind_static_method("PlayerItemHands", D_METHOD("_ensure_actions"), &PlayerItemHands::_ensure_actions);
	ClassDB::bind_method(D_METHOD("pick_reach_duration"), &PlayerItemHands::pick_reach_duration);
	ClassDB::bind_method(D_METHOD("pick_total_duration"), &PlayerItemHands::pick_total_duration);
	ClassDB::bind_method(D_METHOD("pick_time"), &PlayerItemHands::pick_time);
	ClassDB::bind_method(D_METHOD("is_busy"), &PlayerItemHands::is_busy);
	ClassDB::bind_method(D_METHOD("pick_up", "pickup"), &PlayerItemHands::pick_up);
	ClassDB::bind_method(D_METHOD("throw_carried"), &PlayerItemHands::throw_carried);
	ClassDB::bind_method(D_METHOD("can_swing"), &PlayerItemHands::can_swing);
	ClassDB::bind_method(D_METHOD("swing_carried"), &PlayerItemHands::swing_carried);
	ClassDB::bind_method(D_METHOD("stow_carried"), &PlayerItemHands::stow_carried);
	ClassDB::bind_method(D_METHOD("use_carried"), &PlayerItemHands::use_carried);
	ClassDB::bind_method(D_METHOD("pickup_model", "pickup"), &PlayerItemHands::pickup_model);
	ClassDB::bind_method(D_METHOD("_on_clip_contact", "animation_name"), &PlayerItemHands::_on_clip_contact);
	ClassDB::bind_method(D_METHOD("_on_clip_finished", "animation_name"), &PlayerItemHands::_on_clip_finished);
	ClassDB::bind_method(D_METHOD("_on_thrown_hit", "hit", "body", "item"), &PlayerItemHands::_on_thrown_hit);
	ClassDB::bind_method(D_METHOD("_on_warm_up_timeout"), &PlayerItemHands::_on_warm_up_timeout);
	ClassDB::bind_method(D_METHOD("_shoulder"), &PlayerItemHands::_shoulder);
	ClassDB::bind_method(D_METHOD("_eye"), &PlayerItemHands::_eye);
	ClassDB::bind_method(D_METHOD("_stand_eye"), &PlayerItemHands::_stand_eye);
	ClassDB::bind_method(D_METHOD("_aim_basis"), &PlayerItemHands::_aim_basis);
	ClassDB::bind_method(D_METHOD("_carry_point"), &PlayerItemHands::_carry_point);
	ClassDB::bind_method(D_METHOD("_pickup_point"), &PlayerItemHands::_pickup_point);
	ClassDB::bind_method(D_METHOD("_slow"), &PlayerItemHands::_slow);
	ClassDB::bind_method(D_METHOD("_ready_skeleton"), &PlayerItemHands::_ready_skeleton);
	ClassDB::bind_method(D_METHOD("_end"), &PlayerItemHands::_end);
	ClassDB::bind_static_method("PlayerItemHands", D_METHOD("mode_name", "mode"), &PlayerItemHands::mode_name);
	ClassDB::bind_static_method("PlayerItemHands", D_METHOD("reach_time"), &PlayerItemHands::reach_time);
	ClassDB::bind_static_method("PlayerItemHands", D_METHOD("wrist_back"), &PlayerItemHands::wrist_back);
}

String PlayerItemHands::mode_name(int p_mode) {
	static const char *const names[12] = { "IDLE", "REACH", "RETURN", "WINDUP", "SWING", "FOLLOW", "EAT", "STRIKE", "STOW", "CLIP_THROW", "CLIP_SWING", "CLIP_EAT" };
	return p_mode >= 0 && p_mode < 12 ? String(names[p_mode]) : String();
}

double PlayerItemHands::reach_time() { return REACH_TIME; }
double PlayerItemHands::wrist_back() { return WRIST_BACK; }

// ---------------------------------------------------------------------------------------------------------
// access helpers

Player *PlayerItemHands::_player() const {
	return Object::cast_to<Player>(live_id(player_id));
}
PlayerBody *PlayerItemHands::_body() const {
	Player *player = _player();
	return player != nullptr ? player->body : nullptr;
}
Skeleton3D *PlayerItemHands::_skeleton() const {
	Player *player = _player();
	return player != nullptr ? player->skeleton : nullptr;
}
Object *PlayerItemHands::_modifier() const {
	return live_id(modifier_id);
}
Node3D *PlayerItemHands::_pickup() const {
	return Object::cast_to<Node3D>(live_id(_pickup_id));
}
Object *PlayerItemHands::_carried() const {
	return live(carried);
}
Variant PlayerItemHands::_cget(const char *p_name) const {
	Object *item = _carried();
	return item != nullptr ? item->get(p_name) : Variant();
}
Variant PlayerItemHands::_mget(const char *p_name) const {
	Object *modifier = _modifier();
	return modifier != nullptr ? modifier->get(p_name) : Variant();
}
void PlayerItemHands::_mset(const char *p_name, const Variant &p_value) const {
	if (Object *modifier = _modifier()) {
		modifier->set(p_name, p_value);
	}
}
bool PlayerItemHands::_has_finger_grip(Object *p_item) const {
	return p_item != nullptr && (bool)p_item->call("has_finger_grip");
}
Node *PlayerItemHands::_player_child(const char *p_name) const {
	Player *player = _player();
	return player != nullptr ? player->get_node_or_null(NodePath(p_name)) : nullptr;
}
Object *PlayerItemHands::get_player() const { return _player(); }
Object *PlayerItemHands::get_pickup() const { return _pickup(); }
void PlayerItemHands::set_pickup(Object *p_value) { _pickup_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

Object *PlayerItemHands::setup(Object *p_player) {
	player_id = p_player != nullptr ? p_player->get_instance_id() : 0;
	set_name("ItemHands");
	_ensure_actions();
	return this;
}

void PlayerItemHands::_ensure_actions() {
	struct Pair {
		const char *action;
		Key key;
	};
	const Pair pairs[3] = { { "throw_item", KEY_G }, { "use_item", KEY_V }, { "stow_item", KEY_H } };
	InputMap *map = InputMap::get_singleton();
	for (const Pair &pair : pairs) {
		if (!map->has_action(pair.action)) {
			map->add_action(pair.action);
			Ref<InputEventKey> key;
			key.instantiate();
			key->set_physical_keycode(pair.key);
			map->action_add_event(pair.action, key);
		}
	}
}

void PlayerItemHands::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_physics_process(true);
	Ref<SceneTreeTimer> timer = get_tree()->create_timer(HAND_WARM_UP_DELAY);
	timer->connect("timeout", Callable(this, "_on_warm_up_timeout"));
}

// The hand's IK is made a couple of seconds after the player spawns, not at the first grab: building it takes a third of a second, which is a stutter when it happens in play.
void PlayerItemHands::_on_warm_up_timeout() {
	if (is_inside_tree() && !is_busy()) {
		_ready_skeleton();
	}
}

// ---------------------------------------------------------------------------------------------------------
// the pickup sequence by hand (the labs' frame slider)

double PlayerItemHands::pick_reach_duration() const { return (REACH_TIME + GRAB_PAUSE) * _slow(); }
double PlayerItemHands::pick_total_duration() const { return pick_reach_duration() + (GRIP_HOLD + RETURN_TIME) * _slow(); }
double PlayerItemHands::pick_time() const {
	if (mode == REACH) {
		return _t;
	}
	if (mode == RETURN && _return_from_reach) {
		return pick_reach_duration() + _t;
	}
	return -1.0;
}

void PlayerItemHands::_scrub_step() {
	Player *player = _player();
	if (_approaching) { // (the frame slider shows the reach where the player stands: no walk to a stand point)
		_approaching = false;
		_stand_wanted = false;
		player->movement_input_override = Variant();
	}
	const double reach_total = pick_reach_duration();
	if (mode == REACH) {
		_t = std::fmin(scrub_time, reach_total);
		_reach(0.0); // (at the end of the reach this takes the item and starts the return)
	} else if (mode == RETURN) {
		_t = clamp_d(scrub_time - reach_total, 0.0, (GRIP_HOLD + RETURN_TIME) * _slow() - 0.0001);
		_return();
	}
}

bool PlayerItemHands::pick_up(Object *p_pickup) {
	Node3D *pickup = Object::cast_to<Node3D>(p_pickup);
	if (is_busy() || pickup == nullptr || live(pickup->get("item")) == nullptr || !_ready_skeleton()) {
		return false;
	}
	Player *player = _player();
	if (_carried() != nullptr) { // (one hand, one item: what is carried goes away - it stays in the inventory - before the hand goes for the next)
		carried = Variant();
		player->carry_item(Variant());
		_carry_weight = 0.0;
	}
	_pickup_id = pickup->get_instance_id();
	_low_pickup = (double)_pickup_point().y < (double)player->get_global_position().y + LOW_PICKUP_BELOW;
	_begin(REACH);
	_plan_stand();
	_approaching = _flat_distance_to_pickup() > APPROACH_STOP || _stand_wanted;
	_approach_time = 0.0;
	if (!_approaching) {
		_start_pickup_clip();
	}
	return true;
}

bool PlayerItemHands::throw_carried() {
	if (is_busy() || _carried() == nullptr || !_ready_skeleton()) {
		return false;
	}
	if (_play_clip("OverhandThrow", 1.25, 0.55, CLIP_THROW)) {
		return true;
	}
	_begin(WINDUP); // (no clip: the IK throw)
	return true;
}

bool PlayerItemHands::can_swing() {
	Object *item = _carried();
	if (is_busy() || item == nullptr) {
		return false;
	}
	const int held_fit = item->get("held_fit");
	return (held_fit == 0 || held_fit == 3 || _first_person()) && (double)item->get("melee_damage") > 0.0 && _ready_skeleton();
}

bool PlayerItemHands::swing_carried() {
	if (!can_swing()) {
		return false;
	}
	const int held_fit = _cget("held_fit");
	if ((held_fit == 0 || (held_fit == 3 && !_first_person())) && _play_clip("Melee_Hook", 1.3, 0.45, CLIP_SWING)) {
		return true;
	}
	_begin(STRIKE); // (no clip, or a staff-like item in first person: the IK swing)
	return true;
}

bool PlayerItemHands::_play_clip(const StringName &p_clip, double p_speed, double p_contact, int p_mode) {
	PlayerBody *body = _body();
	if (body == nullptr || !body->ensure_clip(p_clip)) {
		return false;
	}
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) { // (labs: `--clip-speed=0.15` plays the authored clips slowly)
		if (args[i].begins_with("--clip-speed=")) {
			p_speed = args[i].substr(13).to_float();
		}
	}
	if (!body->play_action_animation(p_clip, p_speed, 0.1, p_contact)) {
		return false;
	}
	_begin(p_mode);
	_clip_name = StringName(String("moves/") + String(p_clip));
	if (!body->is_connected("action_contact", Callable(this, "_on_clip_contact"))) {
		body->connect("action_contact", Callable(this, "_on_clip_contact"));
		body->connect("action_finished", Callable(this, "_on_clip_finished"));
	}
	return true;
}

void PlayerItemHands::_on_clip_contact(const StringName &p_animation) {
	if (p_animation != _clip_name || _released) {
		return;
	}
	_released = true;
	if (mode == CLIP_THROW) {
		_release_thrown(_stand_eye() + _aim_basis().xform(Vector3(0.18f, -0.12f, -0.45f))); // (the item leaves in front of the body along the aim)
	} else if (mode == CLIP_SWING) {
		_land_blow();
	} else if (mode == CLIP_EAT) {
		_consume_carried();
	}
}

void PlayerItemHands::_on_clip_finished(const StringName &p_animation) {
	if (p_animation == _clip_name && (mode == CLIP_THROW || mode == CLIP_SWING || mode == CLIP_EAT)) {
		_begin(RETURN);
		_return_scale = CLIP_RETURN_SLOWDOWN;
	}
}

bool PlayerItemHands::stow_carried() {
	if (is_busy() || _carried() == nullptr || !_ready_skeleton()) {
		return false;
	}
	_begin(STOW);
	return true;
}

bool PlayerItemHands::use_carried() {
	Object *item = _carried();
	if (is_busy() || item == nullptr || (int)item->get("heal_amount") <= 0 || !_ready_skeleton()) {
		return false;
	}
	if (EAT_CLIP_ENABLED && _play_clip("Consume", 1.0, EAT_CLIP_CONTACT, CLIP_EAT)) {
		return true;
	}
	_begin(EAT); // (the right hand brings it to the mouth: the authored clip is a left-handed eat)
	return true;
}

// The fingers close round what is carried from the moment it is taken until it leaves the hand.
void PlayerItemHands::_update_grip() {
	Object *modifier = _modifier();
	if (modifier == nullptr) {
		return;
	}
	Object *item = _carried();
	double target = 0.0;
	if (item != nullptr && _has_finger_grip(item) && mode != REACH) {
		Node3D *model = _body() != nullptr ? _body()->_equipped_model : nullptr;
		if (model != nullptr && ObjectDB::get_instance(model->get_instance_id()) != nullptr) {
			modifier->set("grip_radius", item->call("grip_thickness"));
			modifier->set("item_closure", item->get("grip_closure"));
			modifier->call("set_item_shape", item->get("id"), model, item->get("grip_hull_inside"));
			const Transform3D model_transform = model->get_transform();
			const Vector3 grip_point = item->call("grip_point");
			modifier->set("grip_local", model_transform.xform(grip_point));
			const Vector3 axis = item->call("grip_axis_dir");
			modifier->set("grip_axis_local", axis != Vector3() ? model_transform.basis.orthonormalized().xform(axis) : Vector3());
			modifier->set("grip_half_length", item->call("grip_half_len"));
			if (mode == RETURN) { // (the fingers close over the first part of the return: the grab is seen)
				target = _return_from_reach ? smoothstep(0.0, 1.0, _t / (GRIP_HOLD * _slow())) : smoothstep(0.0, 0.8, _t / (RETURN_TIME * _slow()));
			} else {
				target = 1.0;
			}
		}
	}
	modifier->set("grip_weight", target);
	modifier->set("relax_weight", item == nullptr || _has_finger_grip(item) ? 1.0 : 0.0);
}

Vector3 PlayerItemHands::_pickup_palm_facing() {
	const Vector3 wanted = _palm_facing();
	if (mode == REACH) {
		return Vector3(0, -1, 0);
	}
	if (mode == RETURN && _return_from_reach) {
		Vector3 axis = Vector3(0, -1, 0).cross(wanted);
		if (axis.length() < 0.001f) {
			axis = -_player()->get_global_basis().get_column(2);
		}
		return Vector3(0, -1, 0).rotated(axis.normalized(), (real_t)((double)Vector3(0, -1, 0).angle_to(wanted) * smoothstep(0.0, RETURN_TIME * _slow(), _lift_time())));
	}
	return wanted;
}

Vector3 PlayerItemHands::_palm_facing() {
	if (_carried() != nullptr && (int)_cget("carry_pose") != 0) {
		return -_player()->get_global_basis().get_column(0);
	}
	return Vector3(0, 1, 0);
}

void PlayerItemHands::_begin(int p_mode) {
	if (p_mode == REACH && _low_pickup) {
		_capture_feet();
	}
	mode = p_mode;
	_return_scale = 1.0;
	_t = 0.0;
	_grabbed = false;
	_released = false;
	_from = _palm_point_world();
	_from_wrist = _wrist_world();
	if (p_mode == REACH) {
		_grasp = Grasp();
		_grasp_end = 0.0;
	}
	_weight_at_begin = (double)_mget("weight"); // (kept: the IK weight is not dropped for a frame at a change of motion)
	if (p_mode == CLIP_THROW || p_mode == CLIP_SWING || p_mode == CLIP_EAT) { // (the clip is the whole motion: no leftover squat of the carry pose on top of it)
		_mset("hips_drop", 0.0);
		_mset("foot_weight", 0.0);
	}
}

void PlayerItemHands::_physics_process(double p_delta) {
	Player *player = _player();
	if (player == nullptr || player->body == nullptr) {
		return;
	}
	_frame_delta = p_delta;
	_age++;
	if (_age == PREWARM_FRAME) { // (the authored clips are retargeted a few frames after the player spawns: adding an animation resets the pose for one frame)
		player->body->ensure_clip("OverhandThrow");
		player->body->ensure_clip("Melee_Hook");
	}
	_update_grip();
	if (scrub_active && (mode == REACH || mode == RETURN)) {
		_scrub_step();
		return;
	}
	Input *input = Input::get_singleton();
	if (mode == IDLE) {
		if (input->is_action_just_pressed("throw_item")) {
			throw_carried();
		} else if (input->is_action_just_pressed("use_item")) {
			use_carried();
		} else if (input->is_action_just_pressed("stow_item")) {
			stow_carried();
		} else if (_modifier() != nullptr) {
			_carry_weight = move_toward_d(_carry_weight, _carry_goal_weight(), p_delta * 3.0);
			if (_carry_weight > 0.001) {
				_aim_hand(_carry_point(), _carry_weight);
			} else {
				_mset("weight", 0.0);
				_mset("lean", 0.0);
			}
		}
		return;
	}
	_t += p_delta;
	const bool in_clip = mode == CLIP_THROW || mode == CLIP_SWING || mode == CLIP_EAT;
	if (in_clip && _t > 3.0) {
		_end(); // (the clip never finished: do not keep the hands busy)
		return;
	}
	if (in_clip) { // (the IK arm goes from the carry pose to where the clip has the hand over CLIP_HANDOVER and then follows the clip's hand and elbow)
		const double handover = smoothstep(0.0, CLIP_HANDOVER, _t);
		_aim_hand(_from.lerp(_animation_palm_point(), (real_t)handover), 1.0);
		const Vector3 clip_elbow = _animation_elbow_direction();
		if (clip_elbow != Vector3()) {
			_mset("elbow_out", lerp_d((double)_mget("elbow_out"), 0.0, handover));
			const Vector3 pull = _mget("elbow_pull");
			_mset("elbow_pull", pull.lerp(clip_elbow * 6.0f, (real_t)handover));
		}
	}
	switch (mode) {
		case REACH:
			_reach(p_delta);
			break;
		case RETURN:
			_return();
			break;
		case WINDUP:
		case SWING:
		case FOLLOW:
			_throw();
			break;
		case EAT:
			_eat();
			break;
		case STRIKE:
			_strike();
			break;
		case STOW:
			_stow();
			break;
		default:
			break;
	}
}

// ---------------------------------------------------------------------------------------------------------
// the motions

void PlayerItemHands::_capture_feet() {
	_feet = Dictionary();
	Player *player = _player();
	Skeleton3D *skeleton = player->skeleton;
	for (const char *side : { "left", "right" }) {
		const int foot = skeleton->find_bone(player->body->resolve_bone_name(String(side) == "left" ? "LeftFoot" : "RightFoot"));
		if (foot >= 0) {
			_feet[StringName(side)] = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(foot).origin);
		}
	}
}

void PlayerItemHands::_start_pickup_clip() {
	if (!PICKUP_CLIP_ENABLED || _low_pickup || !_body()->ensure_clip("PickUp_Table")) {
		return;
	}
	_body()->play_action_animation("PickUp_Table", PICKUP_CLIP_SPEED, 0.12);
}

// Where to stand for a bar-like item (third person): the bar lies across the arm, so the forearm and the fingers are along one line and the wrist does not bend sideways to it.
void PlayerItemHands::_plan_stand() {
	_stand_wanted = false;
	Node3D *pickup = _pickup();
	Object *item = pickup != nullptr ? live(pickup->get("item")) : nullptr;
	Player *player = _player();
	if (_first_person() || item == nullptr || !_has_finger_grip(item) || (Vector3)item->call("grip_axis_dir") == Vector3()) {
		return;
	}
	const int held_fit = item->get("held_fit");
	if (!(held_fit == 0 || held_fit == 3)) {
		return;
	}
	Node3D *model = pickup_model(pickup);
	if (model == nullptr) {
		return;
	}
	Vector3 axis = model->get_global_basis().xform((Vector3)item->call("grip_axis_dir"));
	axis.y = 0.0f;
	if (axis.length() < 0.2f) { // (a bar standing up: no side to take it from)
		return;
	}
	const Vector3 along = axis.normalized();
	Vector3 across = along.cross(Vector3(0, 1, 0)).normalized(); // (horizontal, across the bar: the way the fingers point)
	const Vector3 at = model->get_global_transform().xform((Vector3)item->call("grip_point"));
	const Vector3 position = player->get_global_position();
	const Vector3 from_item(position.x - at.x, 0.0f, position.z - at.z);
	if (from_item.dot(across) > 0.0f) { // (the side the player is on: the fingers point from there to the bar)
		across = -across;
	}
	const Vector3 right = across.cross(Vector3(0, 1, 0));
	_stand_point = Vector3(at.x, position.y, at.z) - across * (real_t)APPROACH_STOP - right * (real_t)STAND_SHOULDER_SHIFT;
	_stand_yaw = std::atan2((double)-across.x, (double)-across.z);
	const Vector3 here(_stand_point.x - position.x, 0.0f, _stand_point.z - position.z);
	_stand_wanted = here.length() > STAND_TOLERANCE || std::abs(angle_difference_d(player->get_rotation().y, _stand_yaw)) > Math::deg_to_rad(STAND_YAW_TOLERANCE_DEG);
}

double PlayerItemHands::_flat_distance_to_pickup() {
	if (_pickup() == nullptr) {
		return 0.0;
	}
	const Vector3 at = _pickup_point();
	const Vector3 position = _player()->get_global_position();
	return Vector2(at.x - position.x, at.z - position.z).length();
}

// Walks the player up to the pickup (turned towards it, with the walk animation: the player's own movement input): the reach starts when it is within arm's length.
void PlayerItemHands::_approach(double p_delta) {
	Player *player = _player();
	_approach_time += p_delta;
	const double limit = APPROACH_TIMEOUT + (_stand_wanted ? STAND_EXTRA_TIME : 0.0);
	Vector3 at = _pickup_point();
	if (_stand_wanted) {
		at = _stand_point;
	}
	const Vector3 position = player->get_global_position();
	Vector3 direction(at.x - position.x, 0.0f, at.z - position.z);
	const Vector3 velocity = player->get_velocity();
	const double flat_speed = Vector2(velocity.x, velocity.z).length();
	const double yaw_now = player->get_rotation().y;
	const bool arrived = (double)direction.length() <= (_stand_wanted ? STAND_TOLERANCE : APPROACH_STOP + 0.15) && flat_speed < 0.25;
	if (arrived && _stand_wanted && std::abs(angle_difference_d(yaw_now, _stand_yaw)) > Math::deg_to_rad(5.0) && _approach_time < limit) { // (standing at the point: turn to face along the line to the bar before the hand goes)
		player->movement_input_override = Vector2();
		const double turn = angle_difference_d(yaw_now, _stand_yaw) * std::fmin(7.0 * p_delta, 1.0);
		player->_look_yaw -= turn;
		Vector3 arm_rotation = player->third_person_arm->get_rotation();
		arm_rotation.y = (real_t)player->_look_yaw;
		player->third_person_arm->set_rotation(arm_rotation);
		player->rotate_y((real_t)turn);
		_t = 0.0;
		return;
	}
	if (arrived || _approach_time > limit) {
		player->movement_input_override = Vector2();
		_t = 0.0;
		if (flat_speed > 0.25 && _approach_time < limit + 0.6) { // (let the body come to rest before the hand goes: it would carry the target away from the hand)
			return;
		}
		_approaching = false;
		player->movement_input_override = Variant();
		_start_pickup_clip();
		_from = _wrist_world();
		if (_low_pickup) {
			_capture_feet(); // (the planted feet are where the walk ended)
		}
		return;
	}
	const double direction_length = direction.length();
	direction = direction.normalized();
	const double yaw = std::atan2((double)-direction.x, (double)-direction.z);
	const double step = angle_difference_d(yaw_now, yaw) * std::fmin(7.0 * p_delta, 1.0);
	player->_look_yaw -= step; // (the view stays where it was: the body turns, as in the climb)
	Vector3 arm_rotation = player->third_person_arm->get_rotation();
	arm_rotation.y = (real_t)player->_look_yaw;
	player->third_person_arm->set_rotation(arm_rotation);
	player->rotate_y((real_t)step);
	// the player's input is a direction, not an amount: the walk is let go early, by the distance the body keeps going (its speed times STOP_LEAD) so it comes to rest at arm's length
	const bool braking = direction_length - flat_speed * APPROACH_STOP_LEAD <= (_stand_wanted ? STAND_TOLERANCE * 0.5 : APPROACH_STOP);
	Vector2 walk_input(0.0f, -1.0f);
	if (_stand_wanted) { // (the walk follows the view, not the body: the input is the direction to the stand point in the view's own frame)
		const Vector3 local = Basis(Vector3(0, 1, 0), (real_t)(player->get_rotation().y + player->_look_yaw)).inverse().xform(direction);
		walk_input = Vector2(local.x, local.z).normalized();
	}
	const bool walking = !braking && std::abs(angle_difference_d(player->get_rotation().y, yaw)) < 0.6;
	player->movement_input_override = walking ? walk_input : Vector2();
	_t = 0.0;
}

// A pickup from the floor is a squat and a long reach: its motions are this many times slower.
double PlayerItemHands::_slow() const {
	return (_low_pickup ? LOW_PICKUP_SLOWDOWN : 1.0) * _return_scale;
}

void PlayerItemHands::_reach(double p_delta) {
	Player *player = _player();
	Node3D *pickup = _pickup();
	if (pickup == nullptr) {
		player->movement_input_override = Variant();
		_end();
		return;
	}
	if (_approaching) {
		_approach(p_delta);
		return;
	}
	Object *item = live(pickup->get("item"));
	const Vector3 goal = _pickup_point();
	const double amount = smoothstep(0.0, REACH_TIME * _slow(), _t);
	_grasp = _grasp_pose();
	if (_grasp.valid && !_first_person()) { // (the torso twist is for the first-person view; in third person the player walks round to the item instead)
		_grasp.turn = 0.0;
	}
	Vector3 hover;
	if (item != nullptr && _has_finger_grip(item)) { // (the hand comes down onto the item from above: a straight line from the hip would cut through it, or through what it lies on)
		hover = Vector3(0, 1, 0) * (real_t)(REACH_HOVER * (_low_pickup ? LOW_HOVER_SHARE : 1.0) * smoothstep(0.0, REACH_HOVER_FROM - 0.2, amount) * (1.0 - smoothstep(REACH_HOVER_FROM, 1.0, amount)));
	}
	if (_grasp.valid) { // (the wrist goes where the held item will lie exactly as it lies now, the hand turns to that, and the hover comes down onto it)
		const double residual = (Vector3)item->call("grip_axis_dir") != Vector3() ? REACH_RESIDUAL : ROUND_REACH_RESIDUAL;
		const Vector3 wrist = _from_wrist.lerp(_grasp.wrist, (real_t)amount) + hover + Vector3(0, 1, 0) * (real_t)(residual * amount);
		Orient orient;
		orient.valid = true;
		orient.aim = _grasp.aim;
		orient.palm = _grasp.palm;
		orient.weight = smoothstep(0.1, 0.8, amount);
		orient.turn = _grasp.turn * smoothstep(0.0, 0.7, amount);
		_aim_hand(wrist + _grasp.aim * (real_t)WRIST_BACK, smoothstep(0.0, 0.25 * _slow(), _t), &wrist, &orient);
	} else {
		_aim_hand(_from.lerp(goal, (real_t)amount) + hover, smoothstep(0.0, 0.25 * _slow(), _t));
	}
	if (!_grabbed && _t >= (REACH_TIME + GRAB_PAUSE) * _slow()) {
		_grabbed = true;
		const Dictionary debug_wrist = _mget("debug_wrist");
		if (debug_wrist.has(StringName("right"))) {
			wrist_error = (double)((Vector3)debug_wrist[StringName("right")]).distance_to(_wrist_target(goal));
		} else {
			wrist_error = -1.0;
		}
		reach_errors.push_back(wrist_error);
		_take_pickup();
		_begin(RETURN);
		_return_from_reach = true; // (the return that follows a reach turns the palm over from facing down)
	}
}

// Seconds into the lift of the return: after a pickup the hand first stays still while the fingers close on the item (`GRIP_HOLD`).
double PlayerItemHands::_lift_time() const {
	return std::fmax(_t - (_return_from_reach ? GRIP_HOLD * _slow() : 0.0), 0.0);
}

void PlayerItemHands::_return() {
	const double goal_weight = _carry_goal_weight();
	const double blend = smoothstep(0.0, RETURN_TIME * _slow(), _lift_time());
	_carry_weight = lerp_d(1.0, goal_weight, blend);
	Orient orient;
	if (_return_from_reach && _grasp.valid) {
		orient.valid = true;
		orient.aim = _grasp.aim;
		orient.palm = _pickup_palm_facing();
		orient.weight = 1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time());
		orient.turn = _grasp.turn * (1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time()));
	}
	const Vector3 target = _carried() != nullptr ? _carry_point() : _animation_palm_point();
	_aim_hand(_from.lerp(target, (real_t)blend), _carry_weight, nullptr, orient.valid ? &orient : nullptr);
	if (_t >= ((_return_from_reach ? GRIP_HOLD : 0.0) + RETURN_TIME) * _slow()) {
		_end();
	}
}

void PlayerItemHands::_throw() {
	const Vector3 eye = _eye();
	const Basis basis = _aim_basis();
	const Vector3 back = eye + basis.xform(Vector3(0.28f, 0.12f, 0.12f)); // beside and a little behind the head
	const Vector3 front = eye + basis.xform(Vector3(0.12f, 0.0f, -0.62f));
	double weight = 1.0;
	Vector3 goal = back;
	if (_t < WINDUP_TIME) {
		goal = _from.lerp(back, (real_t)smoothstep(0.0, WINDUP_TIME, _t));
		weight = smoothstep(0.0, 0.15, _t);
		mode = WINDUP;
	} else if (_t < WINDUP_TIME + SWING_TIME) {
		goal = back.lerp(front, (real_t)smoothstep(WINDUP_TIME, WINDUP_TIME + SWING_TIME, _t));
		mode = SWING;
		if (!_released && _t >= WINDUP_TIME + SWING_TIME * 0.7) {
			_released = true;
			_release_thrown(goal);
		}
	} else {
		const double follow = (_t - WINDUP_TIME - SWING_TIME) / FOLLOW_TIME;
		goal = front.lerp(_carry_point(), (real_t)smoothstep(0.0, 1.0, follow));
		weight = lerp_d(1.0, _carry_goal_weight(), smoothstep(0.4, 1.0, follow));
		mode = FOLLOW;
		if (follow >= 1.0) {
			_end();
			return;
		}
	}
	_aim_hand(goal, weight);
}

void PlayerItemHands::_stow() {
	const double t = _t / STOW_TIME;
	const Vector3 hip = _eye() + _aim_basis().xform(Vector3(0.26f, -0.75f, -0.08f));
	const Vector3 goal = t < 0.7 ? _from.lerp(hip, (real_t)smoothstep(0.0, 0.7, t)) : hip;
	if (t >= 0.6 && !_released) {
		_released = true;
		carried = Variant();
		_player()->carry_item(Variant());
	}
	_aim_hand(goal, 1.0 - smoothstep(0.75, 1.0, t));
	if (t >= 1.0) {
		_end();
	}
}

void PlayerItemHands::_strike() {
	const Vector3 eye = _eye();
	const Basis basis = _aim_basis();
	const Vector3 back = eye + basis.xform(Vector3(0.3f, 0.08f, -0.12f));
	const Vector3 front = eye + basis.xform(Vector3(0.0f, -0.3f, -0.62f));
	Vector3 goal = back;
	double weight = 1.0;
	if (_t < STRIKE_BACK) {
		goal = _from.lerp(back, (real_t)smoothstep(0.0, STRIKE_BACK, _t));
		weight = smoothstep(0.0, 0.12, _t);
	} else if (_t < STRIKE_BACK + STRIKE_HIT) {
		goal = back.lerp(front, (real_t)smoothstep(STRIKE_BACK, STRIKE_BACK + STRIKE_HIT, _t));
	} else {
		const double recover = (_t - STRIKE_BACK - STRIKE_HIT) / STRIKE_RECOVER;
		if (!_released) {
			_released = true;
			_land_blow();
		}
		goal = front.lerp(_carry_point(), (real_t)smoothstep(0.0, 1.0, recover));
		weight = lerp_d(1.0, _carry_goal_weight(), smoothstep(0.3, 1.0, recover));
		if (recover >= 1.0) {
			_end();
			return;
		}
	}
	_aim_hand(goal, weight);
}

void PlayerItemHands::_land_blow() {
	Object *item = _carried();
	if (item == nullptr) {
		return;
	}
	Player *player = _player();
	const Vector3 aim = -_aim_basis().get_column(2);
	if (player->melee_weapon != nullptr) {
		player->melee_weapon->call("attack_from", player->get_world_3d(), _eye() + Vector3(0, -1, 0) * 0.1f, aim, item->get("melee_damage"), item->get("melee_range"),
				0 /* DamageInfo.Type.BLUNT */, player, item->get("weapon_stats"));
	}
	emit_signal("struck", carried);
}

void PlayerItemHands::_eat() {
	Player *player = _player();
	Vector3 mouth;
	if (_first_person()) { // (first person: the hand stays in view)
		mouth = _eye() + _aim_basis().xform(Vector3(0.04f, -0.2f, -0.26f));
	} else { // (third person: at the mouth, from the head, not from the camera's socket in front of it)
		mouth = _stand_eye() + (player->get_global_basis() * Basis(Vector3(0, 1, 0), (real_t)player->_look_yaw)).xform(Vector3(0.02f, -0.17f, -0.06f));
	}
	const double t = _t / EAT_TIME;
	const Vector3 rest_point = _carried() != nullptr ? _carry_point() : _animation_palm_point(); // (the item is gone after the bite: the arm settles to where the animation has it)
	const Vector3 goal = t < 0.55 ? _from.lerp(mouth, (real_t)smoothstep(0.0, 0.45, t)) : mouth.lerp(rest_point, (real_t)smoothstep(0.55, 1.0, t));
	_aim_hand(goal, lerp_d(smoothstep(0.0, 0.2, t), _carry_goal_weight(), smoothstep(0.6, 1.0, t)));
	if (!_released && t >= 0.55) {
		_released = true;
		_consume_carried();
	}
	if (t >= 1.0) {
		_end();
	}
}

// ---------------------------------------------------------------------------------------------------------
// items

void PlayerItemHands::_take_pickup() {
	Node3D *pickup = _pickup();
	Object *item = pickup != nullptr ? live(pickup->get("item")) : nullptr;
	Node *inventory = _player_child("Inventory");
	if (inventory == nullptr || item == nullptr) {
		return;
	}
	const int leftover = inventory->call("add_item", item, pickup->get("count"));
	if (leftover == 0) {
		pickup->queue_free();
		_pickup_id = 0;
	} else {
		pickup->set("count", leftover);
	}
	carried = Variant(item);
	_player()->carry_item(carried);
	Node *hud = get_tree()->get_first_node_in_group("hud");
	if (hud != nullptr) {
		hud->call("toast", String("Picked up ") + String(item->get("display_name")));
	}
	emit_signal("grabbed", carried);
}

void PlayerItemHands::_release_thrown(const Vector3 &p_from) {
	Object *item = _carried();
	Node *inventory = _player_child("Inventory");
	if (item == nullptr || inventory == nullptr) {
		return;
	}
	Player *player = _player();
	inventory->call("remove_item", item, 1);
	RigidBody3D *body = Object::cast_to<RigidBody3D>(_make_projectile(item));
	player->get_parent()->add_child(body);
	body->set_global_position(p_from + _aim_basis().xform(Vector3(0.0f, 0.0f, -0.08f)));
	const Vector3 aim = -_aim_basis().get_column(2);
	body->set_meta("launch_speed", THROW_SPEED);
	body->set_linear_velocity(aim * (real_t)THROW_SPEED + Vector3(0, 1, 0) * (real_t)THROW_LIFT + player->get_real_velocity() * 0.5f);
	body->set_angular_velocity(_aim_basis().get_column(0) * -12.0f);
	if ((int)inventory->call("count_of", item) == 0) {
		carried = Variant();
		player->carry_item(Variant());
	}
	emit_signal("thrown", body);
}

Node *PlayerItemHands::_make_projectile(Object *p_item) {
	RigidBody3D *body = memnew(RigidBody3D);
	body->set_name(String("Thrown_") + String(p_item->get("id")));
	body->set_mass(StringName(p_item->get("id")) != StringName("metal_bar") ? 0.4f : 2.0f);
	body->set_collision_layer(1);
	body->set_collision_mask(0b101); // the world and the damageable actors (the layer the dummies and NPCs are on)
	body->set_use_continuous_collision_detection(true);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<SphereShape3D> sphere;
	sphere.instantiate();
	sphere->set_radius(0.045f);
	shape->set_shape(sphere);
	body->add_child(shape);
	Ref<PackedScene> world_scene = p_item->get("world_scene");
	if (world_scene.is_valid()) {
		Node3D *model = Object::cast_to<Node3D>(world_scene->instantiate());
		body->add_child(model);
		model->set_scale(Vector3(1, 1, 1) * (real_t)(double)p_item->get("world_scale"));
	}
	body->add_to_group("thrown_items");
	body->set_contact_monitor(true);
	body->set_max_contacts_reported(2);
	body->connect("body_entered", Callable(this, "_on_thrown_hit").bind(body, p_item));
	return body;
}

void PlayerItemHands::_on_thrown_hit(Node *p_hit, Node *p_body, Object *p_item) {
	if (p_hit == _player() || (bool)p_body->get_meta("hit", false)) {
		return;
	}
	p_body->set_meta("hit", true);
	const double damage = (double)p_item->get("melee_damage") * clamp_d((double)p_body->get_meta("launch_speed", THROW_SPEED) / THROW_SPEED, 0.2, 1.3) * THROWN_DAMAGE_SHARE;
	if (damage > 0.0 && p_hit->has_node("Health")) {
		if (Node *health = p_hit->get_node_or_null("Health")) {
			if (health->has_method("apply_damage")) {
				health->call("apply_damage", damage);
			}
		}
	}
}

void PlayerItemHands::_consume_carried() {
	Object *item = _carried();
	if (item == nullptr) {
		return;
	}
	Node *inventory = _player_child("Inventory");
	if (inventory != nullptr) {
		inventory->call("remove_item", item, 1);
	}
	Node *health = _player_child("Health");
	if (health != nullptr && (int)item->get("heal_amount") > 0) {
		health->call("heal", item->get("heal_amount"));
	}
	emit_signal("used", carried);
	if (inventory == nullptr || (int)inventory->call("count_of", item) == 0) {
		carried = Variant();
		_player()->carry_item(Variant());
	}
}

void PlayerItemHands::_end() {
	Player *player = _player();
	if (_approaching) {
		_approaching = false;
		player->movement_input_override = Variant();
	}
	if (_crouched_by_hands) {
		_crouched_by_hands = false;
		player->_crouched = false;
	}
	mode = IDLE;
	_return_from_reach = false;
	_grasp = Grasp();
	_mset("hips_drop", 0.0);
	_mset("foot_weight", 0.0);
	_mset("foot_targets", Dictionary());
	_low_pickup = false;
	_carry_weight = (double)_mget("weight") > 0.0 ? _carry_goal_weight() : 0.0;
	_pickup_id = 0;
	emit_signal("finished");
}

// ---------------------------------------------------------------------------------------------------------
// the hand

bool PlayerItemHands::_ready_skeleton() {
	Player *player = _player();
	Skeleton3D *skeleton = player != nullptr ? player->skeleton : nullptr;
	if (skeleton == nullptr) {
		return false;
	}
	Object *modifier = _modifier();
	if (modifier == nullptr || Object::cast_to<Node>(modifier)->get_parent() != skeleton) {
		PlayerHandHoldIKModifier *made = memnew(PlayerHandHoldIKModifier);
		made->set_name("ItemHandIK");
		made->set("player_body", player->body);
		skeleton->add_child(made);
		modifier_id = made->get_instance_id();
		player->body->_cloth_pose_taps_last();
		_arm_idx = skeleton->find_bone(player->body->resolve_bone_name("RightArm"));
	}
	return true;
}

// Puts the right wrist at `hand_point` (where the middle of the palm should be) with the IK weight `weight`.
void PlayerItemHands::_aim_hand(const Vector3 &p_hand_point, double p_weight, const Vector3 *p_wrist_override, const Orient *p_orient) {
	Player *player = _player();
	Object *modifier = _modifier();
	if (modifier == nullptr) {
		return;
	}
	Object *item = _carried();
	Dictionary targets;
	targets[StringName("right")] = p_wrist_override != nullptr ? *p_wrist_override : _wrist_target(p_hand_point);
	if (item != nullptr && (bool)item->get("held_two_handed") && (mode == IDLE || mode == RETURN)) { // (the left hand takes the other end of a case)
		targets[StringName("left")] = p_hand_point + _aim_basis().xform(Vector3(-0.2f, -0.05f, 0.03f));
	}
	modifier->set("targets", targets);
	if (mode != IDLE) { // (the motion that follows another keeps the arm where it was: the weight it began with fades out, it does not drop)
		p_weight = std::fmax(p_weight, lerp_d(_weight_at_begin, 0.0, smoothstep(0.0, 0.3, _t)));
	}
	modifier->set("weight", p_weight);
	const int carry_pose = item != nullptr ? (int)item->get("carry_pose") : 0;
	const bool rolling = (item != nullptr && (mode == IDLE || mode == RETURN)) || mode == REACH; // (reaching: the palm comes down onto the item)
	_roll_blend = move_toward_d(_roll_blend, rolling ? 1.0 : 0.0, _frame_delta * BLEND_RATE);
	double roll_factor = PALM_ROLL;
	if (mode == REACH) {
		roll_factor = 1.0;
	} else if (mode == RETURN && _return_from_reach) {
		roll_factor = lerp_d(1.0, PALM_ROLL, smoothstep(0.0, RETURN_TIME * _slow(), _lift_time())); // (the hand keeps the way it took the item until the lift turns it to the carry)
	}
	modifier->set("palm_roll", roll_factor * p_weight * _roll_blend);
	modifier->set("palm_facing", _pickup_palm_facing());
	modifier->set("hand_aim_weight", 1.0);
	_reach_open = move_toward_d(_reach_open, mode == REACH ? 1.0 : 0.0, _frame_delta * BLEND_RATE * 1.5);
	modifier->set("reach_open", _reach_open); // (the fingers open flat while the hand comes down onto the item, and close again as the grip takes the hand)
	modifier->set("palm_tilt", item != nullptr && carry_pose == 0 ? PALM_TILT : 0.0); // (a ball on the palm: the fingers come up its side)
	const bool hanging = item != nullptr && carry_pose != 0 && (mode == IDLE || mode == RETURN);
	_elbow_blend = move_toward_d(_elbow_blend, hanging ? 1.0 : 0.0, _frame_delta * BLEND_RATE);
	_elbow_base = move_toward_d(_elbow_base, mode == EAT ? EAT_ELBOW_OUT : 0.9, _frame_delta * BLEND_RATE); // (eating: the elbow stays low, not out to the side like a reach)
	modifier->set("elbow_out", lerp_d(_elbow_base, 0.1, _elbow_blend)); // (an arm that carries at the side hangs: the elbow does not flare, it goes back)
	const Basis player_basis = player->get_global_basis();
	modifier->set("elbow_pull", player_basis.get_column(2) * (real_t)(1.2 * _elbow_blend));
	modifier->set("hand_aim", hanging && carry_pose == 1 ? (Vector3(0, -1, 0) + player_basis.get_column(0) * 0.3f).normalized() : Vector3());
	if (p_orient != nullptr && p_orient->valid) { // (a reach or the hold after it: the hand turned to the way it holds the item, the fingers along `aim`, the palm to `palm`; the lift lets go of that)
		modifier->set("hand_aim", p_orient->aim);
		modifier->set("palm_facing", p_orient->palm);
		modifier->set("hand_aim_weight", p_orient->weight);
		_torso_turn = p_orient->turn;
	} else {
		_torso_turn = move_toward_d(_torso_turn, 0.0, _frame_delta * TURN_RATE);
	}
	modifier->set("torso_turn", _torso_turn);
	modifier->set("arm_limits", true);
	modifier->set("body_forward", -player_basis.get_column(2));
	_squat();
	_lean_towards(p_hand_point, p_weight);
}

// The squat for a low pickup: the hips go down, the planted feet keep their place and the legs bend (the knees point the way the body faces).
void PlayerItemHands::_squat() {
	double amount = 0.0;
	if (_low_pickup && mode == REACH) {
		amount = smoothstep(0.0, 0.35 * _slow(), _t);
	} else if (_low_pickup && mode == RETURN) {
		amount = 1.0 - smoothstep(0.0, RETURN_TIME * _slow(), _lift_time());
	}
	_mset("hips_drop", SQUAT_DROP * amount);
	if (amount > 0.001 && !_feet.is_empty()) {
		_mset("foot_targets", _feet);
		_mset("foot_weight", amount);
		const Vector3 forward = -_player()->get_global_basis().get_column(2);
		_mset("knee_way", Vector3(forward.x, 0.0f, forward.z).normalized());
	} else {
		_mset("foot_weight", 0.0);
		_mset("foot_targets", Dictionary());
	}
}

// The body bends from the hips towards what the hand goes for, by the least the reach needs.
void PlayerItemHands::_lean_towards(const Vector3 &p_hand_point, double p_weight) {
	Player *player = _player();
	Skeleton3D *skeleton = player->skeleton;
	const int hips = skeleton->find_bone(player->body->resolve_bone_name("Hips"));
	Object *modifier = _modifier();
	if (hips < 0 || _arm_idx < 0 || modifier == nullptr) {
		return;
	}
	const Vector3 hip_world = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(hips).origin);
	const Vector3 flat(p_hand_point.x - hip_world.x, 0.0f, p_hand_point.z - hip_world.z);
	if (flat.length() < 0.01f) {
		modifier->set("lean", 0.0);
		return;
	}
	const Vector3 direction = flat.normalized();
	double torso = (double)skeleton->get_bone_global_rest(_arm_idx).origin.y - (double)skeleton->get_bone_global_rest(hips).origin.y;
	torso *= (double)skeleton->get_global_transform().basis.get_scale().y;
	const double reach = (double)modifier->call("arm_reach") * 0.97;
	const Vector3 goal = _wrist_target(p_hand_point);
	double needed = 0.0;
	for (int step = 0; step < 16; step++) {
		const double angle = Math::deg_to_rad((double)step * 5.0);
		const Vector3 shoulder = hip_world + direction * (real_t)(torso * std::sin(angle)) + Vector3(0, 1, 0) * (real_t)(torso * std::cos(angle));
		needed = angle;
		if ((double)shoulder.distance_to(goal) <= reach) {
			break;
		}
	}
	const double lean_cap = _low_pickup ? LEAN_MAX_SQUAT_DEG : LEAN_MAX_FIRST_PERSON_DEG; // (a table-high reach is a lean from the hips, in every view)
	modifier->set("hinge", true);
	modifier->set("lean", std::fmin(needed, Math::deg_to_rad(lean_cap)) * p_weight);
	modifier->set("lean_direction", direction);
}

// The palm's middle is WRIST_BACK past the wrist along the arm: the wrist stops short of the point the hand should take.
Vector3 PlayerItemHands::_wrist_target(const Vector3 &p_hand_point) {
	const Vector3 direction = p_hand_point - _shoulder();
	if (direction.length() < 0.001f) {
		return p_hand_point;
	}
	return p_hand_point - direction.normalized() * (real_t)WRIST_BACK;
}

Vector3 PlayerItemHands::_shoulder() {
	Skeleton3D *skeleton = _skeleton();
	if (_arm_idx < 0 || skeleton == nullptr) {
		return _eye() + Vector3(0, -1, 0) * 0.2f;
	}
	return skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(_arm_idx).origin);
}

// Where the wrist is: the IK's result of the last pass while the IK has the arm, the bone otherwise.
Vector3 PlayerItemHands::_wrist_world() {
	Object *modifier = _modifier();
	if (modifier != nullptr && (double)modifier->get("weight") > 0.001) {
		const Dictionary debug_wrist = modifier->get("debug_wrist");
		if (debug_wrist.has(StringName("right"))) {
			return debug_wrist[StringName("right")];
		}
	}
	Player *player = _player();
	Skeleton3D *skeleton = player->skeleton;
	const int hand = skeleton->find_bone(player->body->resolve_bone_name("RightHand"));
	if (hand < 0) {
		return _eye();
	}
	return skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(hand).origin);
}

Vector3 PlayerItemHands::_palm_point_world() {
	const Vector3 wrist = _wrist_world();
	const Vector3 direction = wrist - _shoulder();
	if (direction.length() < 0.001f) {
		return wrist;
	}
	return wrist + direction.normalized() * (real_t)WRIST_BACK;
}

Vector3 PlayerItemHands::_animation_elbow_direction() {
	Object *modifier = _modifier();
	if (modifier == nullptr || !(bool)modifier->get("anim_valid")) {
		return Vector3();
	}
	const Vector3 direction = (Vector3)modifier->get("anim_elbow") - (Vector3)modifier->get("anim_shoulder");
	return direction.length() > 0.001f ? direction.normalized() : Vector3();
}

Vector3 PlayerItemHands::_animation_palm_point() {
	Object *modifier = _modifier();
	if (modifier == nullptr || !(bool)modifier->get("anim_valid")) {
		return _from;
	}
	const Vector3 wrist = modifier->get("anim_wrist");
	const Vector3 direction = wrist - (Vector3)modifier->get("anim_shoulder");
	return direction.length() > 0.001f ? wrist + direction.normalized() * (real_t)WRIST_BACK : wrist;
}

Vector3 PlayerItemHands::_eye() const {
	return _player()->camera->get_global_position();
}

// Where the eye is standing upright (the rest pose's head, a little up and forward).
Vector3 PlayerItemHands::_stand_eye() {
	Player *player = _player();
	Skeleton3D *skeleton = player->skeleton;
	const int head = skeleton->find_bone(player->body->resolve_bone_name("Head"));
	if (head < 0) {
		return _eye();
	}
	Vector3 forward = -player->get_global_basis().get_column(2);
	forward.y = 0.0f;
	return skeleton->get_global_transform().xform(skeleton->get_bone_global_rest(head).origin) + Vector3(0, 1, 0) * 0.06f + forward.normalized() * 0.08f;
}

// The direction the player looks (yaw + pitch), as a basis (-Z forward).
Basis PlayerItemHands::_aim_basis() const {
	Player *player = _player();
	return player->get_global_basis() * Basis(Vector3(0, 1, 0), (real_t)player->_look_yaw) * Basis(Vector3(1, 0, 0), (real_t)player->_look_pitch);
}

// Where the hand rests carrying something: in front of the chest, a little to the right, the forearm raised.
Vector3 PlayerItemHands::_carry_point() {
	Player *player = _player();
	const Basis yaw_basis = player->get_global_basis() * Basis(Vector3(0, 1, 0), (real_t)player->_look_yaw);
	const int pose = _carried() != nullptr ? (int)_cget("carry_pose") : 0;
	if (pose == 1) { // a case by its handle: the arm hangs at the side
		return _stand_eye() + yaw_basis.xform(Vector3(0.45f, -0.95f, 0.0f));
	}
	if (pose == 2) { // a stick / bar: in front of the hip, palm to the body, thumb up
		return _stand_eye() + yaw_basis.xform(Vector3(0.24f, -0.58f, -0.3f));
	}
	const Basis basis = yaw_basis * Basis(Vector3(1, 0, 0), (real_t)clamp_d(player->_look_pitch * 0.3, -0.2, 0.2));
	const double drop = _first_person() ? 0.3 : 0.45; // (first person: high enough to be in the lower part of the view; third person: at the chest, not in front of the face)
	return _stand_eye() + basis.xform(Vector3(0.17f, (real_t)-drop, -0.38f));
}

// The hand the item is taken in: the wrist's place and the directions of the fingers and the palm, in the world, at which the item lying where it is sits exactly where the hand holds it.
PlayerItemHands::Grasp PlayerItemHands::_grasp_pose() {
	Grasp none;
	Node3D *pickup = _pickup();
	Object *item = pickup != nullptr ? live(pickup->get("item")) : nullptr;
	if (item == nullptr || !_has_finger_grip(item)) {
		return none;
	}
	const int held_fit = item->get("held_fit");
	if (!(held_fit == 0 || held_fit == 3)) {
		return none;
	}
	Node3D *model = pickup_model(pickup);
	if (model == nullptr) {
		return none;
	}
	Player *player = _player();
	const Dictionary frame = PlayerHandHoldIKModifier::palm_frame_rest(player->skeleton, player->body);
	if (frame.is_empty()) {
		return none;
	}
	const Transform3D held = player->body->held_model_in_hand(Variant(item));
	if (held == Transform3D()) {
		return none;
	}
	const Vector3 normal_hand = ((Vector3)frame["normal"]).normalized();
	const Vector3 fingers_raw = frame["fingers"];
	const Vector3 fingers_hand = (fingers_raw - normal_hand * fingers_raw.dot(normal_hand)).normalized();
	const Vector3 grip_point = item->call("grip_point");
	const Vector3 grip_axis = item->call("grip_axis_dir");
	const Vector3 center_world = model->get_global_transform().xform(grip_point);
	Vector3 away = center_world - (_shoulder() + player->get_global_basis().get_column(0) * (real_t)ELBOW_SIDE); // (the fingers go on from the forearm: the wrist does not bend sideways to it)
	away.y = 0.0f;
	away = away.length() > 0.01f ? away.normalized() : -player->get_global_basis().get_column(2);
	Basis world_basis;
	Basis hand_basis;
	if (grip_axis != Vector3()) {
		Vector3 axis_world = model->get_global_basis().xform(grip_axis).normalized();
		axis_world.y = 0.0f;
		axis_world = axis_world.normalized();
		Vector3 axis_hand = held.basis.xform(grip_axis).normalized();
		axis_hand = (axis_hand - normal_hand * axis_hand.dot(normal_hand)).normalized();
		hand_basis = Basis(axis_hand, normal_hand, axis_hand.cross(normal_hand));
		world_basis = Basis(axis_world, Vector3(0, -1, 0), axis_world.cross(Vector3(0, -1, 0)));
		const Basis rotation = world_basis * hand_basis.inverse();
		if (_grasp_end == 0.0) { // (the bar has two ends: the hand takes it the way the fingers point away from the forearm's line, decided once)
			_grasp_end = rotation.xform(fingers_hand).dot(away) >= 0.0f ? 1.0 : -1.0;
		}
		if (_grasp_end < 0.0) {
			world_basis = Basis(-axis_world, Vector3(0, -1, 0), (-axis_world).cross(Vector3(0, -1, 0)));
		}
	} else {
		hand_basis = Basis(fingers_hand, normal_hand, fingers_hand.cross(normal_hand));
		world_basis = Basis(away, Vector3(0, -1, 0), away.cross(Vector3(0, -1, 0)));
	}
	const Basis rotation_final = world_basis * hand_basis.inverse();
	Grasp grasp;
	grasp.valid = true;
	grasp.wrist = center_world - rotation_final.xform(held.xform(grip_point));
	grasp.aim = rotation_final.xform(fingers_hand).normalized();
	const Vector3 aim_flat = Vector3(grasp.aim.x, 0.0f, grasp.aim.z).normalized();
	const double deviation = aim_flat.length() > 0.5f ? (double)away.signed_angle_to(aim_flat, Vector3(0, 1, 0)) : 0.0; // (how far the fingers must point off the forearm's line: the body turns by what the wrist should not)
	const double comfort = Math::deg_to_rad(TURN_COMFORT_DEG);
	grasp.turn = clamp_d(deviation - clamp_d(deviation, -comfort, comfort), -Math::deg_to_rad(TURN_MAX_DEG), Math::deg_to_rad(TURN_MAX_DEG));
	grasp.palm = rotation_final.xform(normal_hand).normalized();
	return grasp;
}

// The middle of the pickup (its model's centre, a little above the floor).
Vector3 PlayerItemHands::_pickup_point() {
	Node3D *pickup = _pickup();
	if (pickup == nullptr) {
		return Vector3();
	}
	Node3D *anchor = Object::cast_to<Node3D>(pickup->get_node_or_null("VisualAnchor"));
	const Vector3 base = anchor != nullptr ? anchor->get_global_position() : pickup->get_global_position();
	Node3D *model = pickup_model(pickup);
	Object *item = live(pickup->get("item"));
	if (item != nullptr && _has_finger_grip(item) && model != nullptr) {
		// the middle of the palm goes above the item's grip, palm down: the item's radius + the palm's thickness + a few mm above it, so the hand lies on the item and never goes through it
		return model->get_global_transform().xform((Vector3)item->call("grip_point")) +
				Vector3(0, 1, 0) * (real_t)((double)item->call("grip_thickness") + PlayerHandHoldIKModifier::palm_skin() + (_low_pickup ? LOW_PICKUP_CLEARANCE : PICKUP_CLEARANCE));
	}
	return base + Vector3(0, 1, 0) * 0.04f;
}

// The drawn model of a pickup lying in the world (the fallback box is not it).
Node3D *PlayerItemHands::pickup_model(Object *p_pickup) const {
	Node *pickup = Object::cast_to<Node>(p_pickup);
	if (pickup == nullptr) {
		return nullptr;
	}
	Node *anchor = pickup->get_node_or_null("VisualAnchor");
	if (anchor == nullptr) {
		return nullptr;
	}
	for (int i = 0; i < anchor->get_child_count(); i++) {
		Node3D *child = Object::cast_to<Node3D>(anchor->get_child(i));
		if (child != nullptr && child->get_name() != StringName("FallbackMesh")) {
			return child;
		}
	}
	return nullptr;
}

// The carry pose is on while something that is held in the hand (not a staff-like weapon, which hangs from the hand) is carried.
double PlayerItemHands::_carry_goal_weight() {
	if (_carried() == nullptr) {
		return 0.0;
	}
	const int held_fit = _cget("held_fit");
	return held_fit == 0 || held_fit == 3 ? 0.85 : 0.0;
}

bool PlayerItemHands::_first_person() const {
	Player *player = _player();
	return player != nullptr && player->camera != nullptr && player->camera->is_current();
}

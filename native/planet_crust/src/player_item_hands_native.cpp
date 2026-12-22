#include "player_item_hands_native_internal.h"

namespace {

constexpr double HAND_WARM_UP_DELAY = 2.0;
constexpr double LOW_PICKUP_BELOW = 0.45;
constexpr double APPROACH_STOP_LEAD = 0.38;
constexpr double STAND_SHOULDER_SHIFT = 0.17;
constexpr double STAND_EXTRA_TIME = 2.0;
constexpr double STAND_TOLERANCE = 0.12;
constexpr double STAND_YAW_TOLERANCE_DEG = 20.0;
constexpr double APPROACH_STOP = 0.4;
constexpr double APPROACH_TIMEOUT = 2.5;
constexpr double LOW_PICKUP_SLOWDOWN = 1.8;
constexpr bool PICKUP_CLIP_ENABLED = false;
constexpr bool EAT_CLIP_ENABLED = false;
constexpr double PICKUP_CLIP_SPEED = 0.8;
constexpr double EAT_CLIP_CONTACT = 0.5;
constexpr int PREWARM_FRAME = 20;
constexpr double CLIP_RETURN_SLOWDOWN = 1.0;
constexpr double CLIP_HANDOVER = 0.25;
double angle_difference_d(double p_from, double p_to) {
	const double tau = 6.28318530717958647692;
	double difference = std::fmod(p_to - p_from, tau);
	return std::fmod(2.0 * difference, tau) - difference;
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

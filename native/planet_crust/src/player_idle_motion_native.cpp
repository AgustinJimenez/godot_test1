#include "player_idle_motion_native.h"
#include "gvhmr_pack_native.h"

#include "player_body_native.h"

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const char *const TAKES[2] = { "HY_Idle_Default_v2", "HY_Idle_Default_v2_2" };
struct RoleWeight {
	const char *role;
	double weight;
};
const RoleWeight SWAY_WEIGHTS[5] = { { "Spine", 0.65 }, { "Spine1", 0.35 }, { "Neck", -0.8 }, { "LeftArm", -0.43 }, { "RightArm", -0.43 } };
const char *const CHEST_ROLES[8] = { "Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm", "Neck" };
// A weight shift: the pelvis rolls one way and the spine against it (the sum is zero: the shoulders and head stay level), and the pelvis moves over the loaded leg.
const RoleWeight SHIFT_WEIGHTS[4] = { { "Hips", 1.0 }, { "Spine", -0.5 }, { "Spine1", -0.3 }, { "Spine2", -0.2 } };

Dictionary settings() {
	Dictionary s;
	s["normal"] = 4.1;
	s["spread"] = 0.5;
	s["deep"] = 5.6;
	s["depth"] = 2.2;
	s["deep_gap"] = 4;
	s["turn"] = 5.0;
	s["turn_gap"] = 4;
	s["chance"] = 60;
	s["sway"] = 1.1;
	s["shift_gap"] = 6;
	s["shift_offset"] = 0.05;
	s["shift_degrees"] = 4.0;
	return s;
}

Object *live(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// PlayerIdleVariation

void PlayerIdleVariation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_ready"), &PlayerIdleVariation::get_ready);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ready", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_ready");
	ClassDB::bind_method(D_METHOD("setup", "library", "skeleton", "roles", "seed_value"), &PlayerIdleVariation::setup, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("restart"), &PlayerIdleVariation::restart);
	ClassDB::bind_method(D_METHOD("step", "playing", "position"), &PlayerIdleVariation::step);
}

void PlayerIdleVariation::_add(const Ref<AnimationLibrary> &p_library, const StringName &p_base, const String &p_suffix, const Ref<Animation> &p_clip) {
	p_clip->set_loop_mode(Animation::LOOP_LINEAR);
	p_library->add_animation(StringName(String(p_base) + p_suffix), p_clip);
}

// Adds the takes and bakes their variants into `library`; false when the pack lacks the clips.
bool PlayerIdleVariation::setup(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_roles, int p_seed) {
	if (p_library.is_null() || p_skeleton == nullptr) {
		return false;
	}
	Array takes;
	for (const char *take : TAKES) {
		takes.push_back(String(take));
	}
	const int added = GvhmrPack::add_named(p_library, p_skeleton, p_roles, takes);
	if (added < 2 && !p_library->has_animation(StringName(String("gvhmr_") + String(TAKES[0])))) {
		return false;
	}
	PackedStringArray chest;
	for (const char *role : CHEST_ROLES) {
		if (p_roles.has(String(role))) {
			chest.push_back(p_roles[String(role)]);
		}
	}
	const String neck = p_roles.get("Neck", "");
	const String head = p_roles.get("Head", "");
	const int neck_bone = p_skeleton->find_bone(neck);
	const int head_bone = p_skeleton->find_bone(head);
	if (neck_bone < 0 || head_bone < 0 || !p_roles.has("LeftArm") || !p_roles.has("RightArm")) {
		return false;
	}
	const Vector3 up(0, 1, 0);
	const Vector3 up_neck = p_skeleton->get_bone_global_rest(neck_bone).basis.inverse().xform(up);
	const Vector3 up_head = p_skeleton->get_bone_global_rest(head_bone).basis.inverse().xform(up);
	const Vector3 across = p_skeleton->get_bone_global_rest(p_skeleton->find_bone(p_roles["LeftArm"])).origin - p_skeleton->get_bone_global_rest(p_skeleton->find_bone(p_roles["RightArm"])).origin;
	const Vector3 roll = up.cross(across).normalized();
	PackedStringArray sway_bones;
	PackedVector3Array sway_axes;
	PackedFloat32Array sway_weights;
	for (const RoleWeight &entry : SWAY_WEIGHTS) {
		const int bone = p_skeleton->find_bone(String(p_roles.get(String(entry.role), "")));
		if (bone >= 0) {
			sway_bones.push_back(p_roles[String(entry.role)]);
			sway_axes.push_back((p_skeleton->get_bone_global_rest(bone).basis.inverse().xform(roll)).normalized());
			sway_weights.push_back((float)entry.weight);
		}
	}
	PackedStringArray shift_bones;
	PackedVector3Array shift_axes;
	PackedFloat32Array shift_weights;
	for (const RoleWeight &entry : SHIFT_WEIGHTS) {
		const int bone = p_skeleton->find_bone(String(p_roles.get(String(entry.role), "")));
		if (bone >= 0) {
			shift_bones.push_back(p_roles[String(entry.role)]);
			shift_axes.push_back((p_skeleton->get_bone_global_rest(bone).basis.inverse().xform(roll)).normalized());
			shift_weights.push_back((float)entry.weight);
		}
	}
	const Dictionary s = settings();
	const Vector3 lateral = across.normalized() * (real_t)(double)s["shift_offset"]; // (toward the left: a positive side)
	for (const char *take : TAKES) {
		const StringName base = StringName(String("gvhmr_") + String(take));
		Ref<Animation> source = p_library->get_animation(base);
		source->set_loop_mode(Animation::LOOP_LINEAR);
		_add(p_library, base, "_deep", IdleVariationNative::bake_deep(source, chest, s["depth"]));
		for (int side : { -1, 1 }) {
			const String suffix = side > 0 ? "_left" : "_right";
			_add(p_library, base, suffix, IdleVariationNative::bake_turn(source, neck, head, up_neck, up_head, s["turn"], side));
			_add(p_library, base, String("_sway") + suffix, IdleVariationNative::bake_sway(source, sway_bones, sway_axes, sway_weights, s["sway"], side));
			_add(p_library, base, String("_shift") + suffix, IdleVariationNative::bake_shift(source, p_roles["Hips"], lateral, shift_bones, shift_axes, shift_weights, s["shift_degrees"], side));
		}
	}
	_library = p_library;
	_scheduler.instantiate();
	_scheduler->configure(s);
	_scheduler->set_seed(p_seed != 0 ? (int64_t)p_seed : (int64_t)Time::get_singleton()->get_ticks_usec());
	ready = true;
	return true;
}

// Standing starts again from a calm breath (the body stopped after moving).
void PlayerIdleVariation::restart() {
	_clip = StringName();
	_last_position = 0.0;
	if (_scheduler.is_valid()) {
		_scheduler->start();
	}
}

bool PlayerIdleVariation::_is_idle(const StringName &p_clip) {
	return String(p_clip).begins_with("gvhmr_HY_Idle_Default");
}

// The clip and play rate for this frame while standing. The breath playing goes on; when its clip wraps (a breath ended) the scheduler picks the next one and its length.
Dictionary PlayerIdleVariation::step(const StringName &p_playing, double p_position) {
	Dictionary out;
	if (_clip == StringName() || (String(p_playing) != String(_clip) && !_is_idle(p_playing))) {
		_clip = StringName(String("gvhmr_") + String(TAKES[_take])); // (coming from walking or any other clip: a calm breath first)
		_rate = 1.0;
		_last_position = 0.0;
	} else if (String(p_playing) == String(_clip) && p_position < _last_position - 0.05) {
		_take = 1 - _take;
		const Dictionary breath = _scheduler->next_breath();
		_clip = StringName(String("gvhmr_") + String(TAKES[_take]) + String(breath["suffix"]));
		_rate = (double)_library->get_animation(_clip)->get_length() / std::fmax((double)breath["seconds"], 0.5);
		_last_position = 0.0;
		out["clip"] = _clip;
		out["rate"] = _rate;
		return out;
	}
	_last_position = p_position;
	out["clip"] = _clip;
	out["rate"] = _rate;
	return out;
}

// ---------------------------------------------------------------------------------------------------------
// PlayerMMModifier

void PlayerMMModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_matcher"), &PlayerMMModifier::get_matcher);
	ClassDB::bind_method(D_METHOD("set_matcher", "value"), &PlayerMMModifier::set_matcher);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "matcher", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_matcher", "get_matcher");
	ClassDB::bind_method(D_METHOD("get_target"), &PlayerMMModifier::get_target);
	ClassDB::bind_method(D_METHOD("set_target", "value"), &PlayerMMModifier::set_target);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "target"), "set_target", "get_target");
	ClassDB::bind_method(D_METHOD("get_weight"), &PlayerMMModifier::get_weight);
	ClassDB::bind_method(D_METHOD("set_weight", "value"), &PlayerMMModifier::set_weight);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight"), "set_weight", "get_weight");
	ClassDB::bind_method(D_METHOD("get_ramp_time"), &PlayerMMModifier::get_ramp_time);
	ClassDB::bind_method(D_METHOD("set_ramp_time", "value"), &PlayerMMModifier::set_ramp_time);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ramp_time"), "set_ramp_time", "get_ramp_time");
	ClassDB::bind_method(D_METHOD("get_only_bones"), &PlayerMMModifier::get_only_bones);
	ClassDB::bind_method(D_METHOD("set_only_bones", "value"), &PlayerMMModifier::set_only_bones);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "only_bones"), "set_only_bones", "get_only_bones");
}

Object *PlayerMMModifier::get_matcher() const { return live(_matcher_id); }
void PlayerMMModifier::set_matcher(Object *p_value) { _matcher_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

void PlayerMMModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	Object *matcher = get_matcher();
	if (matcher == nullptr || skeleton == nullptr) {
		return;
	}
	const double step = p_delta / std::fmax(ramp_time, 0.01);
	weight = std::abs(target - weight) <= step ? target : weight + (target > weight ? step : -step);
	if (weight > 0.001) {
		matcher->call("apply_pose", skeleton, weight, only_bones);
	}
}

// ---------------------------------------------------------------------------------------------------------
// PlayerMotionMatching

void PlayerMotionMatching::_bind_methods() {
	ClassDB::bind_static_method("PlayerMotionMatching", D_METHOD("wanted"), &PlayerMotionMatching::wanted);
	ClassDB::bind_method(D_METHOD("get_enabled"), &PlayerMotionMatching::get_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_enabled");
	ClassDB::bind_method(D_METHOD("setup", "body", "humanoid_map"), &PlayerMotionMatching::setup);
	ClassDB::bind_method(D_METHOD("drive", "crouched", "sprinting", "movement_input", "armed", "delta"), &PlayerMotionMatching::drive);
	ClassDB::bind_method(D_METHOD("_release"), &PlayerMotionMatching::_release);
}

bool PlayerMotionMatching::wanted() {
	return OS::get_singleton()->get_environment("PLAYER_MOTION_MATCHING") == "1";
}

void PlayerMotionMatching::setup(Object *p_body, const Dictionary &p_humanoid_map) {
	_body_id = p_body != nullptr ? p_body->get_instance_id() : 0;
	_log = OS::get_singleton()->get_environment("PLAYER_MM_LOG") == "1";
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body);
	if (body == nullptr) {
		return;
	}
	Ref<MotionMatchingController> created;
	created.instantiate();
	_controller = created;
	Object *controller = live(_controller.get_type() == Variant::OBJECT ? ((Object *)_controller)->get_instance_id() : 0);
	if (controller == nullptr) {
		return;
	}
	enabled = controller->call("setup", body->skeleton, p_humanoid_map);
	if (enabled) {
		Object *database = Object::cast_to<Object>((Object *)controller->get("database"));
		const int clips = database != nullptr ? (int)database->call("get_clip_count") : 0;
		UtilityFunctions::print(String("PLAYER_MM database built: ") + String::num_int64(clips) + String(" clips"));
	} else {
		UtilityFunctions::print("PLAYER_MM NOT available");
		UtilityFunctions::push_warning("PlayerMotionMatching: the database could not be built, the player keeps its own clips");
	}
}

void PlayerMotionMatching::_ensure_modifier() {
	if (live(_modifier_id) != nullptr) {
		return;
	}
	PlayerBody *body = Object::cast_to<PlayerBody>(live(_body_id));
	Object *controller = _controller;
	PlayerMMModifier *modifier = memnew(PlayerMMModifier);
	modifier->set_name("MotionMatchingPose");
	modifier->set_matcher(Object::cast_to<Object>((Object *)controller->get("matcher")));
	body->skeleton->add_child(modifier);
	body->skeleton->move_child(modifier, 0); // (first: the foot IK and the other modifiers work on its result)
	_modifier_id = modifier->get_instance_id();
}

// Feeds the matcher while the body is on plain ground and sets the pose's weight; always returns false: the caller's own locomotion clips keep playing underneath.
bool PlayerMotionMatching::drive(bool p_crouched, bool p_sprinting, const Vector2 &p_movement_input, bool p_armed, double p_delta) {
	if (!enabled) {
		return false;
	}
	PlayerBody *body = Object::cast_to<PlayerBody>(live(_body_id));
	if (body == nullptr) {
		return false;
	}
	_ensure_modifier();
	CharacterBody3D *actor = Object::cast_to<CharacterBody3D>(body->get_parent());
	PlayerMMModifier *modifier = Object::cast_to<PlayerMMModifier>(live(_modifier_id));
	if (actor == nullptr || modifier == nullptr) {
		_release();
		return false;
	}
	modifier->set_only_bones(p_armed ? _lower_body() : PackedInt32Array()); // (armed: the legs and hips only, the weapon's arm pose stays the old system's)
	Object *controller = _controller;
	if (!_active) {
		_active = true;
		Object *matcher = Object::cast_to<Object>((Object *)controller->get("matcher"));
		matcher->call("start", "Idle_Athletic", 0.0); // (a clean start: the matcher was idle while the body did something else)
		modifier->set_target(1.0);
	}
	const Vector3 rig_forward = body->skeleton->get_global_basis().xform(Vector3(0, 0, 1)); // the way the rig's own forward axis points
	const double facing = std::atan2((double)rig_forward.x, (double)rig_forward.z);
	const Vector3 actor_velocity = actor->get_velocity();
	const Vector2 velocity(actor_velocity.x, actor_velocity.z);
	Vector2 wanted_velocity;
	if (p_movement_input.length_squared() > 0.01f) {
		const Basis look = actor->call("look_basis");
		const Vector3 wish = look.xform(Vector3(p_movement_input.x, 0.0f, p_movement_input.y));
		const double speed = p_crouched ? (double)actor->get("crouch_speed") : (p_sprinting ? (double)actor->get("sprint_speed") : (double)actor->get("walk_speed"));
		wanted_velocity = Vector2(wish.x, wish.z).normalized() * (real_t)speed;
	}
	const Dictionary result = controller->call("follow", p_delta, velocity, wanted_velocity, facing, p_crouched, false); // (the modifier writes the pose)
	if (_log && !result.is_empty() && (bool)result["switched"]) {
		UtilityFunctions::print(String("PLAYER_MM clip ") + String(result["clip"]) + String(" (speed ") + String::num((double)velocity.length(), 2) + String(" m/s, wanted ") + String::num((double)wanted_velocity.length(), 2) + String(")"));
	}
	return false;
}

PackedInt32Array PlayerMotionMatching::_lower_body() {
	if (_lower.is_empty()) {
		PlayerBody *body = Object::cast_to<PlayerBody>(live(_body_id));
		for (const char *role : { "Hips", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase" }) {
			const int index = body->skeleton->find_bone(body->resolve_bone_name(role));
			if (index >= 0) {
				_lower.push_back(index);
			}
		}
	}
	return _lower;
}

void PlayerMotionMatching::_release() {
	if (_active) {
		_active = false;
		if (PlayerMMModifier *modifier = Object::cast_to<PlayerMMModifier>(live(_modifier_id))) {
			modifier->set_target(0.0);
		}
	}
}

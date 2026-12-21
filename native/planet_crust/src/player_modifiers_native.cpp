#include "player_modifiers_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace godot;

namespace {

double dclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double dmax(double a, double b) { return a > b ? a : b; }

double move_toward_d(double p_from, double p_to, double p_delta) {
	return std::abs(p_to - p_from) <= p_delta ? p_to : p_from + (p_to > p_from ? p_delta : -p_delta);
}

// The bone called `p_first`, else one called `p_second`, else one whose name ends in either (a skin with a prefix).
int find_bone_named(Skeleton3D *p_skeleton, const char *p_first, const char *p_second) {
	const String names[2] = { String(p_first), String(p_second) };
	for (const String &bone_name : names) {
		const int index = p_skeleton->find_bone(bone_name);
		if (index >= 0) {
			return index;
		}
	}
	for (const String &bone_name : names) {
		for (int index = 0; index < p_skeleton->get_bone_count(); index++) {
			if (p_skeleton->get_bone_name(index).ends_with(bone_name)) {
				return index;
			}
		}
	}
	return -1;
}

// Turns the bone in the SKELETON's frame by `p_turn` (the bones after it follow because they are set after it).
void turn_bone(Skeleton3D *p_skeleton, int p_bone, const Basis &p_turn) {
	const int parent = p_skeleton->get_bone_parent(p_bone);
	const Basis parent_global = parent >= 0 ? p_skeleton->get_bone_global_pose(parent).basis.orthonormalized() : Basis();
	const Basis current = p_skeleton->get_bone_global_pose(p_bone).basis.orthonormalized();
	p_skeleton->set_bone_pose_rotation(p_bone, (parent_global.inverse() * (p_turn * current)).get_rotation_quaternion());
}

Basis axis_angle(const Vector3 &p_axis, double p_angle) {
	return Basis(p_axis, (real_t)p_angle);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// PlayerHandGripModifier

void PlayerHandGripModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_bone_rotations_degrees"), &PlayerHandGripModifier::get_bone_rotations_degrees);
	ClassDB::bind_method(D_METHOD("set_bone_rotations_degrees", "value"), &PlayerHandGripModifier::set_bone_rotations_degrees);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "bone_rotations_degrees"), "set_bone_rotations_degrees", "get_bone_rotations_degrees");
	ClassDB::bind_method(D_METHOD("set_bone_rotation", "bone_name", "rotation_degrees"), &PlayerHandGripModifier::set_bone_rotation);
	ClassDB::bind_method(D_METHOD("get_bone_rotation", "bone_name"), &PlayerHandGripModifier::get_bone_rotation);
	ClassDB::bind_method(D_METHOD("reset_bone", "bone_name"), &PlayerHandGripModifier::reset_bone);
	ClassDB::bind_method(D_METHOD("reset_all"), &PlayerHandGripModifier::reset_all);
	ClassDB::bind_method(D_METHOD("get_serializable_values"), &PlayerHandGripModifier::get_serializable_values);
}

void PlayerHandGripModifier::set_bone_rotation(const StringName &p_bone_name, const Vector3 &p_rotation_degrees) {
	bone_rotations_degrees[p_bone_name] = p_rotation_degrees;
}

Vector3 PlayerHandGripModifier::get_bone_rotation(const StringName &p_bone_name) const {
	return bone_rotations_degrees.get(p_bone_name, Vector3());
}

void PlayerHandGripModifier::reset_bone(const StringName &p_bone_name) {
	bone_rotations_degrees.erase(p_bone_name);
}

void PlayerHandGripModifier::reset_all() {
	bone_rotations_degrees.clear();
}

void PlayerHandGripModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr) {
		return;
	}
	const Array keys = bone_rotations_degrees.keys();
	for (int i = 0; i < keys.size(); i++) {
		const int bone_index = skel->find_bone(String(keys[i]));
		if (bone_index < 0) {
			continue;
		}
		const Vector3 rotation_degrees = bone_rotations_degrees[keys[i]];
		if (rotation_degrees.is_zero_approx()) {
			continue;
		}
		Transform3D pose = skel->get_bone_global_pose(bone_index);
		pose.basis = pose.basis * Basis::from_euler(Vector3((real_t)Math::deg_to_rad((double)rotation_degrees.x),
													 (real_t)Math::deg_to_rad((double)rotation_degrees.y),
													 (real_t)Math::deg_to_rad((double)rotation_degrees.z)));
		skel->set_bone_global_pose(bone_index, pose);
	}
}

Dictionary PlayerHandGripModifier::get_serializable_values() const {
	Dictionary values;
	const Array keys = bone_rotations_degrees.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Vector3 rotation = bone_rotations_degrees[keys[i]];
		if (!rotation.is_zero_approx()) {
			Array triple;
			triple.push_back(rotation.x);
			triple.push_back(rotation.y);
			triple.push_back(rotation.z);
			values[String(keys[i])] = triple;
		}
	}
	return values;
}

// ---------------------------------------------------------------------------------------------------------
// PlayerTorchArmModifier

void PlayerTorchArmModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_rotations"), &PlayerTorchArmModifier::get_rotations);
	ClassDB::bind_method(D_METHOD("set_rotations", "value"), &PlayerTorchArmModifier::set_rotations);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "rotations"), "set_rotations", "get_rotations");
	ClassDB::bind_method(D_METHOD("get_blend_rate"), &PlayerTorchArmModifier::get_blend_rate);
	ClassDB::bind_method(D_METHOD("set_blend_rate", "value"), &PlayerTorchArmModifier::set_blend_rate);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_rate"), "set_blend_rate", "get_blend_rate");
	ClassDB::bind_method(D_METHOD("get_upper_arm_bone"), &PlayerTorchArmModifier::get_upper_arm_bone);
	ClassDB::bind_method(D_METHOD("set_upper_arm_bone", "value"), &PlayerTorchArmModifier::set_upper_arm_bone);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "upper_arm_bone"), "set_upper_arm_bone", "get_upper_arm_bone");
	ClassDB::bind_method(D_METHOD("get_upper_arm_global"), &PlayerTorchArmModifier::get_upper_arm_global);
	ClassDB::bind_method(D_METHOD("set_upper_arm_global", "value"), &PlayerTorchArmModifier::set_upper_arm_global);
	ADD_PROPERTY(PropertyInfo(Variant::BASIS, "upper_arm_global"), "set_upper_arm_global", "get_upper_arm_global");
	ClassDB::bind_method(D_METHOD("update", "wanted", "delta"), &PlayerTorchArmModifier::update);
	ClassDB::bind_static_method("PlayerTorchArmModifier", D_METHOD("from_clips", "skeleton", "idle", "torch_idle", "is_arm_track"), &PlayerTorchArmModifier::from_clips);
}

// Blends the hold in or out; the player calls it every tick. It cannot be done inside _process_modification_with_delta: the skeleton does not call a modifier whose
// influence is 0, so a modifier that raised its own influence there would never switch on.
void PlayerTorchArmModifier::update(bool p_wanted, double p_delta) {
	const double influence_now = move_toward_d(get_influence(), p_wanted ? 1.0 : 0.0, p_delta * blend_rate);
	set_influence((real_t)influence_now);
	set_active(influence_now > 0.0);
}

void PlayerTorchArmModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr) {
		return;
	}
	std::vector<std::pair<int, StringName>> bones;
	const Array keys = rotations.keys();
	for (int i = 0; i < keys.size(); i++) {
		const int bone_index = skel->find_bone(String(keys[i]));
		if (bone_index >= 0) {
			bones.push_back({ bone_index, StringName(String(keys[i])) });
		}
	}
	std::sort(bones.begin(), bones.end(), [](const std::pair<int, StringName> &a, const std::pair<int, StringName> &b) { return a.first < b.first; }); // (parents before children)
	for (const std::pair<int, StringName> &entry : bones) {
		if (entry.second == upper_arm_bone && skel->get_bone_parent(entry.first) >= 0) {
			const Basis parent = skel->get_bone_global_pose(skel->get_bone_parent(entry.first)).basis.orthonormalized();
			skel->set_bone_pose_rotation(entry.first, (parent.inverse() * upper_arm_global).get_rotation_quaternion());
		} else {
			skel->set_bone_pose_rotation(entry.first, (Quaternion)rotations[entry.second]);
		}
	}
}

// The torch arm of `torch_idle` against `idle`: the side whose arm differs most between them holds the torch, and its bones' first-frame rotations are the held pose.
PlayerTorchArmModifier *PlayerTorchArmModifier::from_clips(Skeleton3D *p_skeleton, const Ref<Animation> &p_idle, const Ref<Animation> &p_torch_idle, const Callable &p_is_arm_track) {
	double gap_left = 0.0;
	double gap_right = 0.0;
	for (int track = 0; track < p_torch_idle->get_track_count(); track++) {
		const NodePath path = p_torch_idle->track_get_path(track);
		if (p_torch_idle->track_get_type(track) != Animation::TYPE_ROTATION_3D || !(bool)p_is_arm_track.call(path)) {
			continue;
		}
		const int other = p_idle->find_track(path, Animation::TYPE_ROTATION_3D);
		if (other < 0) {
			continue;
		}
		const String bone = String(path.get_subname(0));
		const Quaternion a = p_torch_idle->rotation_track_interpolate(track, 0.0);
		const Quaternion b = p_idle->rotation_track_interpolate(other, 0.0);
		const double gap = 2.0 * std::acos(dclamp(std::abs((double)a.dot(b)), 0.0, 1.0));
		if (bone.contains("Left")) {
			gap_left += gap;
		}
		if (bone.contains("Right")) {
			gap_right += gap;
		}
	}
	const String holding = gap_left >= gap_right ? "Left" : "Right";
	PlayerTorchArmModifier *modifier = memnew(PlayerTorchArmModifier);
	modifier->set_name("TorchArmModifier");
	modifier->set_influence(0.0);
	modifier->set_active(false);
	String skeleton_path; // (the clip's path to the skeleton node, read off an arm track: the first track of the clip may belong to something else)
	for (int track = 0; track < p_torch_idle->get_track_count(); track++) {
		const NodePath path = p_torch_idle->track_get_path(track);
		if (p_torch_idle->track_get_type(track) == Animation::TYPE_ROTATION_3D && (bool)p_is_arm_track.call(path) && String(path.get_subname(0)).contains(holding)) {
			modifier->rotations[StringName(String(path.get_subname(0)))] = p_torch_idle->rotation_track_interpolate(track, 0.0);
			skeleton_path = String(path.get_concatenated_names());
		}
	}
	// where the upper arm points in the torch idle: the rotations of the bones from the root to it (the clip's, else the rest's) multiplied down
	const Array names = modifier->rotations.keys();
	for (int i = 0; i < names.size(); i++) {
		const String text = String(names[i]);
		if (text.ends_with("Arm") && !text.contains("ForeArm")) {
			modifier->upper_arm_bone = StringName(text);
		}
	}
	if (modifier->upper_arm_bone != StringName() && p_skeleton != nullptr) {
		std::vector<int> chain;
		int bone = p_skeleton->find_bone(String(modifier->upper_arm_bone));
		while (bone >= 0) {
			chain.insert(chain.begin(), bone);
			bone = p_skeleton->get_bone_parent(bone);
		}
		Basis global;
		for (const int index : chain) {
			const int track = p_torch_idle->find_track(NodePath(skeleton_path + ":" + p_skeleton->get_bone_name(index)), Animation::TYPE_ROTATION_3D);
			const Quaternion local = track >= 0 ? Quaternion(p_torch_idle->rotation_track_interpolate(track, 0.0)) : p_skeleton->get_bone_rest(index).basis.get_rotation_quaternion();
			global = global * Basis(local);
		}
		modifier->upper_arm_global = global;
	}
	return modifier;
}

// ---------------------------------------------------------------------------------------------------------
// SpineBones

void SpineBones::find(Skeleton3D *p_skeleton) {
	spine = { find_bone_named(p_skeleton, "spine_01", "Spine"), find_bone_named(p_skeleton, "spine_02", "Spine1"), find_bone_named(p_skeleton, "spine_03", "Spine2") };
	neck = { find_bone_named(p_skeleton, "neck_01", "Neck"), find_bone_named(p_skeleton, "Head", "Head") };
	found = true;
}

// ---------------------------------------------------------------------------------------------------------
// PlayerStaggerModifier
// The upper body of a character that was shoved but keeps its feet: the chest and head lean the way the blow goes (and the head stays level against the lean), the arms fly
// out for balance and flail. It sits right after the animation (before the foot IK), so the feet that step to catch the body stay planted. The player calls update() every
// tick; it cannot be done inside the modifier (see PlayerTorchArmModifier.update).

namespace {
constexpr double STAGGER_MAX_LEAN_DEG = 34.0; // the chest at a full blow, shared over the three spine bones
constexpr double STAGGER_ARM_OUT_DEG = 78.0; // how far the arms fly out
constexpr double STAGGER_ARM_FLAIL_DEG = 20.0;
constexpr double STAGGER_FLAIL_RATE = 11.0; // rad/s
constexpr double STAGGER_RATE = 10.0; // how fast the amount follows (1/s)
} // namespace

void PlayerStaggerModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update", "direction", "amount", "delta"), &PlayerStaggerModifier::update);
}

void PlayerStaggerModifier::update(const Vector3 &p_direction, double p_amount, double p_delta) {
	if (p_direction.length() > 0.01f) {
		_direction = p_direction.normalized();
	}
	_wanted = p_amount;
	_amount = move_toward_d(_amount, _wanted, p_delta * STAGGER_RATE);
	_time += p_delta;
	set_active(_amount > 0.001);
}

void PlayerStaggerModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || _direction == Vector3()) {
		return;
	}
	if (!_spine.found) {
		_spine.find(skeleton);
		_arms = { find_bone_named(skeleton, "upperarm_l", "LeftArm"), find_bone_named(skeleton, "upperarm_r", "RightArm") };
	}
	const Basis to_skeleton = skeleton->get_global_transform().basis.orthonormalized().inverse();
	const Vector3 direction = (to_skeleton.xform(_direction)).normalized();
	Vector3 lean_axis = Vector3(0, 1, 0).cross(direction); // (turning "up" towards the direction)
	if (lean_axis.length() < 0.001f) {
		return;
	}
	lean_axis = lean_axis.normalized();
	const double lean = Math::deg_to_rad(STAGGER_MAX_LEAN_DEG) * _amount;
	for (const int bone : _spine.spine) {
		if (bone >= 0) {
			turn_bone(skeleton, bone, axis_angle(lean_axis, lean / 3.0));
		}
	}
	for (const int bone : _spine.neck) { // (the head stays level against the chest's lean, about 60 %)
		if (bone >= 0) {
			turn_bone(skeleton, bone, axis_angle(lean_axis, -lean * 0.3));
		}
	}
	const int chest = _spine.spine[2];
	if (chest < 0) {
		return;
	}
	const Vector3 chest_origin = skeleton->get_bone_global_pose(chest).origin;
	for (size_t i = 0; i < _arms.size(); i++) {
		const int bone = _arms[i];
		if (bone < 0) {
			continue;
		}
		Vector3 side = skeleton->get_bone_global_pose(bone).origin - chest_origin;
		side.y = 0.0f;
		if (side.length() < 0.001f) {
			continue;
		}
		side = side.normalized();
		const double swing_sign = i == 0 ? 1.0 : -1.0; // (the left arm first)
		const double flail = std::sin(_time * STAGGER_FLAIL_RATE + swing_sign * 1.7) * Math::deg_to_rad(STAGGER_ARM_FLAIL_DEG);
		const Vector3 out_axis = Vector3(0, -1, 0).cross(side).normalized(); // (turning the hanging arm out to the side)
		turn_bone(skeleton, bone, axis_angle(out_axis, Math::deg_to_rad(STAGGER_ARM_OUT_DEG) * _amount + flail * _amount));
	}
}

// ---------------------------------------------------------------------------------------------------------
// PlayerInertiaLeanModifier
// The body's inertia while the speed or the direction of the run changes: the chest leans the way the body accelerates (forward when it speeds up, back when it brakes, into the
// curve when it turns, the way a runner banks), the head stays level against it. It sits right after the animation (before the foot IK, like PlayerStaggerModifier). The player
// calls update() every physics tick with the capsule's velocity; the acceleration is taken from it here (smoothed: a stair or a bump is not a lean).

namespace {
constexpr double LEAN_SPINE_SHARE[3] = { 0.25, 0.4, 0.35 }; // how the lean is shared over the three spine bones
constexpr double LEAN_GAIN = 0.38; // lean (rad) per atan of the acceleration over gravity: 12 m/s2 (the player's) is about 15 deg
constexpr double LEAN_MAX_DEG = 18.0;
constexpr double LEAN_SMOOTHING = 9.0; // 1/s the acceleration is smoothed with
constexpr double LEAN_FOLLOW = 12.0; // 1/s the lean follows its wanted value
constexpr double LEAN_HEAD_LEVEL = 0.35; // the share of the chest's lean the head and neck take back
constexpr double LEAN_RUN_SPEED = 4.5; // m/s: the pace of a full lean
constexpr double LEAN_PACE_FLOOR = 0.3; // the share of the lean at a crawl
} // namespace

void PlayerInertiaLeanModifier::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_enabled"), &PlayerInertiaLeanModifier::get_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled", "value"), &PlayerInertiaLeanModifier::set_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "get_enabled");
	ClassDB::bind_method(D_METHOD("get_lean_deg"), &PlayerInertiaLeanModifier::get_lean_deg);
	ClassDB::bind_method(D_METHOD("set_lean_deg", "value"), &PlayerInertiaLeanModifier::set_lean_deg);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lean_deg"), "set_lean_deg", "get_lean_deg");
	ClassDB::bind_method(D_METHOD("get_lean_axis_world"), &PlayerInertiaLeanModifier::get_lean_axis_world);
	ClassDB::bind_method(D_METHOD("set_lean_axis_world", "value"), &PlayerInertiaLeanModifier::set_lean_axis_world);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "lean_axis_world"), "set_lean_axis_world", "get_lean_axis_world");
	ClassDB::bind_method(D_METHOD("get_acceleration_smoothed"), &PlayerInertiaLeanModifier::get_acceleration_smoothed);
	ClassDB::bind_method(D_METHOD("set_acceleration_smoothed", "value"), &PlayerInertiaLeanModifier::set_acceleration_smoothed);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "acceleration_smoothed"), "set_acceleration_smoothed", "get_acceleration_smoothed");
	ClassDB::bind_method(D_METHOD("update", "velocity", "grounded", "delta"), &PlayerInertiaLeanModifier::update);
}

void PlayerInertiaLeanModifier::update(const Vector3 &p_velocity, bool p_grounded, double p_delta) {
	const Vector3 flat(p_velocity.x, 0.0f, p_velocity.z);
	if (_have_last && p_delta > 0.0) {
		const Vector3 raw = (flat - _last_velocity) / (real_t)p_delta;
		acceleration_smoothed = acceleration_smoothed.lerp(raw, (real_t)dclamp(p_delta * LEAN_SMOOTHING, 0.0, 1.0));
	}
	const double flat_speed = flat.length();
	_peak_speed = flat_speed < _peak_speed ? Math::lerp(_peak_speed, flat_speed, dclamp(p_delta * 2.0, 0.0, 1.0)) : flat_speed; // (the speed it had a moment ago: a brake to a stop still leans like the run it ends)
	_last_velocity = flat;
	_have_last = true;
	double wanted = 0.0;
	if (enabled && p_grounded) {
		const double accel = acceleration_smoothed.length();
		const double pace = dclamp(dmax(flat_speed, _peak_speed) / LEAN_RUN_SPEED, LEAN_PACE_FLOOR, 1.0); // (a walk leans less than a run)
		wanted = dclamp(std::atan(accel / 9.8) * LEAN_GAIN * pace, 0.0, Math::deg_to_rad(LEAN_MAX_DEG));
		if (accel > 0.05) {
			_direction = acceleration_smoothed / (real_t)accel;
		}
	}
	_lean = Math::lerp(_lean, wanted, dclamp(p_delta * LEAN_FOLLOW, 0.0, 1.0));
	lean_deg = Math::rad_to_deg(_lean);
	set_active(_lean > Math::deg_to_rad(0.3) && _direction != Vector3());
}

void PlayerInertiaLeanModifier::_process_modification_with_delta(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || _direction == Vector3() || _lean <= 0.0) {
		return;
	}
	if (!_spine.found) {
		_spine.find(skeleton);
	}
	const Basis to_skeleton = skeleton->get_global_transform().basis.orthonormalized().inverse();
	const Vector3 direction = to_skeleton.xform(_direction).normalized();
	Vector3 axis = Vector3(0, 1, 0).cross(direction); // (turning "up" towards the direction: the chest goes the way the body accelerates)
	if (axis.length() < 0.001f) {
		return;
	}
	axis = axis.normalized();
	lean_axis_world = skeleton->get_global_transform().basis.xform(axis);
	for (size_t index = 0; index < _spine.spine.size(); index++) {
		if (_spine.spine[index] >= 0) {
			turn_bone(skeleton, _spine.spine[index], axis_angle(axis, _lean * LEAN_SPINE_SHARE[index]));
		}
	}
	for (const int bone : _spine.neck) {
		if (bone >= 0) {
			turn_bone(skeleton, bone, axis_angle(axis, -_lean * LEAN_HEAD_LEVEL * 0.5));
		}
	}
}

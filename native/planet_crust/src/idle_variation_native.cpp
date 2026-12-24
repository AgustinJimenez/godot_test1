#include "idle_variation_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/quaternion.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

double smoothstep(double p_from, double p_to, double p_x) {
	double x = std::min(std::max((p_x - p_from) / (p_to - p_from), 0.0), 1.0);
	return x * x * (3.0 - 2.0 * x);
}

// the bone a rotation track belongs to (its path's last name)
String bone_of(const Ref<Animation> &p_animation, int p_track) {
	return String(p_animation->track_get_path(p_track).get_concatenated_subnames());
}

} // namespace

IdleVariationNative::IdleVariationNative() {
	rng.instantiate();
}

void IdleVariationNative::_bind_methods() {
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("bake_deep", "source", "bones", "depth"), &IdleVariationNative::bake_deep);
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("bake_turn", "source", "neck", "head", "neck_axis", "head_axis", "degrees", "side"), &IdleVariationNative::bake_turn);
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("bake_sway", "source", "bones", "axes", "weights", "degrees", "side"), &IdleVariationNative::bake_sway);
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("bake_shift", "source", "hips", "offset", "bones", "axes", "weights", "degrees", "side"), &IdleVariationNative::bake_shift);
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("sway_amount", "t"), &IdleVariationNative::sway_amount);
	ClassDB::bind_static_method("IdleVariationNative", D_METHOD("turn_amount", "t"), &IdleVariationNative::turn_amount);
	ClassDB::bind_method(D_METHOD("configure", "settings"), &IdleVariationNative::configure);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &IdleVariationNative::set_seed);
	ClassDB::bind_method(D_METHOD("start"), &IdleVariationNative::start);
	ClassDB::bind_method(D_METHOD("next_breath"), &IdleVariationNative::next_breath);
	ClassDB::bind_method(D_METHOD("get_cycle"), &IdleVariationNative::get_cycle);
	ClassDB::bind_method(D_METHOD("get_until_deep"), &IdleVariationNative::get_until_deep);
	ClassDB::bind_method(D_METHOD("get_until_turn"), &IdleVariationNative::get_until_turn);
	ClassDB::bind_method(D_METHOD("get_until_shift"), &IdleVariationNative::get_until_shift);
	ClassDB::bind_method(D_METHOD("get_sway_side"), &IdleVariationNative::get_sway_side);
}

double IdleVariationNative::sway_amount(double p_t) {
	// the peak is offset from the inhale, and eases back to the shared loop pose
	return smoothstep(0.03, 0.62, p_t) * (1.0 - smoothstep(0.62, 1.0, p_t));
}

double IdleVariationNative::turn_amount(double p_t) {
	return smoothstep(0.1, 0.38, p_t) * (1.0 - smoothstep(0.54, 0.94, p_t));
}

Ref<Animation> IdleVariationNative::bake_deep(const Ref<Animation> &p_source, const PackedStringArray &p_bones, double p_depth) {
	ERR_FAIL_COND_V(p_source.is_null(), Ref<Animation>());
	Ref<Animation> deep = p_source->duplicate();
	for (int t = 0; t < p_source->get_track_count(); t++) {
		if (p_source->track_get_type(t) != Animation::TYPE_ROTATION_3D || !p_bones.has(bone_of(p_source, t))) {
			continue;
		}
		// amplify the existing motion around the first key's pose (the exhaled pose), the arm and neck counter-rotations included
		Quaternion rest = p_source->track_get_key_value(t, 0);
		for (int k = 0; k < p_source->track_get_key_count(t); k++) {
			Quaternion pose = p_source->track_get_key_value(t, k);
			deep->track_set_key_value(t, k, rest.slerp(pose, (real_t)p_depth).normalized());
		}
	}
	return deep;
}

Ref<Animation> IdleVariationNative::bake_turn(const Ref<Animation> &p_source, const String &p_neck, const String &p_head, const Vector3 &p_neck_axis, const Vector3 &p_head_axis, double p_degrees, int p_side) {
	ERR_FAIL_COND_V(p_source.is_null(), Ref<Animation>());
	Ref<Animation> glance = p_source->duplicate();
	double length = p_source->get_length();
	for (int t = 0; t < p_source->get_track_count(); t++) {
		if (p_source->track_get_type(t) != Animation::TYPE_ROTATION_3D) {
			continue;
		}
		String bone = bone_of(p_source, t);
		bool is_neck = bone == p_neck;
		if (!is_neck && bone != p_head) {
			continue;
		}
		Vector3 axis = (is_neck ? p_neck_axis : p_head_axis).normalized();
		double share = is_neck ? 0.4 : 0.6;
		double angle = Math::deg_to_rad(p_degrees) * share * p_side;
		for (int k = 0; k < p_source->track_get_key_count(t); k++) {
			double f = (double)p_source->track_get_key_time(t, k) / length;
			Quaternion pose = p_source->track_get_key_value(t, k);
			glance->track_set_key_value(t, k, pose * Quaternion(axis, (real_t)(angle * turn_amount(f))));
		}
	}
	return glance;
}

Ref<Animation> IdleVariationNative::bake_sway(const Ref<Animation> &p_source, const PackedStringArray &p_bones, const PackedVector3Array &p_axes, const PackedFloat32Array &p_weights, double p_degrees, int p_side) {
	ERR_FAIL_COND_V(p_source.is_null(), Ref<Animation>());
	Ref<Animation> sway = p_source->duplicate();
	double length = p_source->get_length();
	int count = std::min((int)p_bones.size(), std::min((int)p_axes.size(), (int)p_weights.size()));
	for (int b = 0; b < count; b++) {
		double angle = Math::deg_to_rad(p_degrees) * p_side * (double)p_weights[b];
		Vector3 axis = p_axes[b].normalized();
		for (int t = 0; t < p_source->get_track_count(); t++) {
			if (p_source->track_get_type(t) != Animation::TYPE_ROTATION_3D || bone_of(p_source, t) != p_bones[b]) {
				continue;
			}
			for (int k = 0; k < p_source->track_get_key_count(t); k++) {
				double f = (double)p_source->track_get_key_time(t, k) / length;
				Quaternion pose = p_source->track_get_key_value(t, k);
				sway->track_set_key_value(t, k, pose * Quaternion(axis, (real_t)(angle * sway_amount(f))));
			}
		}
	}
	return sway;
}

Ref<Animation> IdleVariationNative::bake_shift(const Ref<Animation> &p_source, const String &p_hips, const Vector3 &p_offset, const PackedStringArray &p_bones, const PackedVector3Array &p_axes, const PackedFloat32Array &p_weights, double p_degrees, int p_side) {
	Ref<Animation> shift = bake_sway(p_source, p_bones, p_axes, p_weights, p_degrees, p_side);
	ERR_FAIL_COND_V(shift.is_null(), Ref<Animation>());
	double length = p_source->get_length();
	String suffix = String(":") + p_hips;
	for (int t = 0; t < p_source->get_track_count(); t++) {
		if (p_source->track_get_type(t) != Animation::TYPE_POSITION_3D || !String(p_source->track_get_path(t)).ends_with(suffix)) {
			continue;
		}
		for (int k = 0; k < p_source->track_get_key_count(t); k++) {
			double f = (double)p_source->track_get_key_time(t, k) / length;
			Vector3 position = p_source->track_get_key_value(t, k);
			shift->track_set_key_value(t, k, position + p_offset * (real_t)(p_side * sway_amount(f)));
		}
		break;
	}
	return shift;
}

void IdleVariationNative::configure(const Dictionary &p_settings) {
	settings = p_settings;
}

void IdleVariationNative::set_seed(int64_t p_seed) {
	rng->set_seed(p_seed);
}

void IdleVariationNative::start() {
	// (each draw is its own statement: the order is the script's)
	int side = rng->randi_range(0, 1);
	sway_side = side ? "_sway_left" : "_sway_right";
	cycle = 1;
	reschedule_first();
}

void IdleVariationNative::reschedule_deep() {
	until_deep = (int)(double)settings.get("deep_gap", 4) + rng->randi_range(0, 3);
}

void IdleVariationNative::reschedule_turn() {
	until_turn = (int)(double)settings.get("turn_gap", 4) + rng->randi_range(0, 4);
}

void IdleVariationNative::reschedule_first() {
	int deep_gap = (int)(double)settings.get("deep_gap", 4);
	int turn_gap = (int)(double)settings.get("turn_gap", 4);
	// start partway through the first deep interval so a deep breath comes early
	int a = rng->randi_range(0, 1);
	until_deep = std::max(1, deep_gap - 2) + a;
	int b = rng->randi_range(0, 1);
	until_turn = turn_gap + b;
	int shift_gap = (int)(double)settings.get("shift_gap", 0);
	if (shift_gap > 0) {
		int c = rng->randi_range(0, 2);
		until_shift = shift_gap + c;
	} else {
		until_shift = 0;
	}
}

Dictionary IdleVariationNative::next_breath() {
	cycle += 1;
	until_deep -= 1;
	until_turn -= 1;
	until_shift -= 1;
	double normal = settings.get("normal", 4.1);
	double spread = settings.get("spread", 0.5);
	double deep = settings.get("deep", 5.6);
	int deep_gap = (int)(double)settings.get("deep_gap", 4);
	int turn_gap = (int)(double)settings.get("turn_gap", 4);
	double chance = settings.get("chance", 60.0);
	String suffix;
	double jitter = rng->randf_range((real_t)-spread, (real_t)spread);
	double seconds = normal + jitter;
	if (until_deep <= 0) {
		suffix = "_deep";
		double deep_jitter = rng->randf_range(-0.8f, 0.8f);
		seconds = deep + deep_jitter * spread;
		int extra = rng->randi_range(0, 3);
		until_deep = deep_gap + extra;
	} else if (until_turn <= 0) {
		int side = rng->randi_range(0, 1);
		suffix = side ? "_left" : "_right";
		int extra = rng->randi_range(0, 4);
		until_turn = turn_gap + extra;
	} else if ((int)(double)settings.get("shift_gap", 0) > 0 && until_shift <= 0) {
		int side = rng->randi_range(0, 1);
		suffix = side ? "_shift_left" : "_shift_right";
		int extra = rng->randi_range(0, 2);
		until_shift = (int)(double)settings.get("shift_gap", 0) + extra;
	} else {
		double roll = rng->randf();
		if (roll < chance / 100.0) {
			suffix = sway_side;
			sway_side = suffix == "_sway_left" ? "_sway_right" : "_sway_left";
		}
	}
	Dictionary r;
	r["suffix"] = suffix;
	r["seconds"] = seconds;
	r["cycle"] = cycle;
	return r;
}

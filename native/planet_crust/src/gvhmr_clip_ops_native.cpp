#include "gvhmr_clip_ops_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

// the position track of the pelvis (its path ends with ":<hips>"), -1 when there is none
int hips_position_track(const Ref<Animation> &p_animation, const String &p_hips) {
	String suffix = String(":") + p_hips;
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		if (p_animation->track_get_type(t) == Animation::TYPE_POSITION_3D && String(p_animation->track_get_path(t)).ends_with(suffix)) {
			return t;
		}
	}
	return -1;
}

} // namespace

void GvhmrClipOpsNative::_bind_methods() {
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("damp_rotations", "animation", "share"), &GvhmrClipOpsNative::damp_rotations);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("lock_hips", "animation", "hips"), &GvhmrClipOpsNative::lock_hips);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("lock_hips_horizontal", "animation", "hips", "rest"), &GvhmrClipOpsNative::lock_hips_horizontal);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("yaw_hips", "animation", "hips", "angle"), &GvhmrClipOpsNative::yaw_hips);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("reverse", "animation"), &GvhmrClipOpsNative::reverse);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("remove_vertical_trend", "animation", "hips"), &GvhmrClipOpsNative::remove_vertical_trend);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("hips_speed", "animation"), &GvhmrClipOpsNative::hips_speed);
	ClassDB::bind_static_method("GvhmrClipOpsNative", D_METHOD("scale_source_travel", "animation", "factor"), &GvhmrClipOpsNative::scale_source_travel);
}

// Every joint's rotation moved `share` of the way from its first key's rotation (1 = the clip as it is, 0 = the first pose held).
void GvhmrClipOpsNative::damp_rotations(const Ref<Animation> &p_animation, double p_share) {
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		if (p_animation->track_get_type(t) != Animation::TYPE_ROTATION_3D || p_animation->track_get_key_count(t) < 2) {
			continue;
		}
		Quaternion first = p_animation->track_get_key_value(t, 0);
		for (int k = 0; k < p_animation->track_get_key_count(t); k++) {
			Quaternion value = p_animation->track_get_key_value(t, k);
			p_animation->track_set_key_value(t, k, first.slerp(value, (real_t)p_share));
		}
	}
}

// The pelvis's position held at its first key for the whole clip.
void GvhmrClipOpsNative::lock_hips(const Ref<Animation> &p_animation, const String &p_hips) {
	int t = hips_position_track(p_animation, p_hips);
	if (t < 0) {
		return;
	}
	Vector3 first = p_animation->track_get_key_value(t, 0);
	for (int k = 0; k < p_animation->track_get_key_count(t); k++) {
		p_animation->track_set_key_value(t, k, first);
	}
}

// The pelvis keeps its height over the whole clip; its horizontal place is `p_rest` (over the capsule): the clip's own travel is removed.
void GvhmrClipOpsNative::lock_hips_horizontal(const Ref<Animation> &p_animation, const String &p_hips, const Vector3 &p_rest) {
	int t = hips_position_track(p_animation, p_hips);
	if (t < 0) {
		return;
	}
	for (int k = 0; k < p_animation->track_get_key_count(t); k++) {
		Vector3 value = p_animation->track_get_key_value(t, k);
		p_animation->track_set_key_value(t, k, Vector3(p_rest.x, value.y, p_rest.z));
	}
}

// The pelvis turned by `p_angle` about the vertical over the whole clip (the whole body turns with it).
void GvhmrClipOpsNative::yaw_hips(const Ref<Animation> &p_animation, const String &p_hips, double p_angle) {
	Quaternion turn(Vector3(0, 1, 0), (real_t)p_angle);
	String suffix = String(":") + p_hips;
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		if (p_animation->track_get_type(t) != Animation::TYPE_ROTATION_3D || !String(p_animation->track_get_path(t)).ends_with(suffix)) {
			continue;
		}
		for (int k = 0; k < p_animation->track_get_key_count(t); k++) {
			Quaternion value = p_animation->track_get_key_value(t, k);
			p_animation->track_set_key_value(t, k, turn * value);
		}
		return;
	}
}

// The clip played backwards: every key at length - its time.
void GvhmrClipOpsNative::reverse(const Ref<Animation> &p_animation) {
	double length = p_animation->get_length();
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		int count = p_animation->track_get_key_count(t);
		std::vector<double> times(count);
		std::vector<Variant> values(count);
		for (int k = 0; k < count; k++) {
			times[k] = p_animation->track_get_key_time(t, k);
			values[k] = p_animation->track_get_key_value(t, k);
		}
		for (int k = count - 1; k >= 0; k--) {
			p_animation->track_remove_key(t, k);
		}
		for (int k = count - 1; k >= 0; k--) {
			p_animation->track_insert_key(t, length - times[k], values[k]);
		}
	}
}

// Takes the straight-line rise from the first key to the last off the pelvis's height (the wobble stays).
void GvhmrClipOpsNative::remove_vertical_trend(const Ref<Animation> &p_animation, const String &p_hips) {
	int t = hips_position_track(p_animation, p_hips);
	if (t < 0) {
		return;
	}
	int keys = p_animation->track_get_key_count(t);
	if (keys < 2) {
		return;
	}
	Vector3 first = p_animation->track_get_key_value(t, 0);
	Vector3 last = p_animation->track_get_key_value(t, keys - 1);
	double length = std::max((double)p_animation->track_get_key_time(t, keys - 1), 0.001);
	for (int k = 0; k < keys; k++) {
		Vector3 value = p_animation->track_get_key_value(t, k);
		value.y -= (real_t)(((double)last.y - (double)first.y) * (double)p_animation->track_get_key_time(t, k) / length);
		p_animation->track_set_key_value(t, k, value);
	}
}

// The horizontal speed of the first position track with two keys or more (m/s over the clip's length).
double GvhmrClipOpsNative::hips_speed(const Ref<Animation> &p_animation) {
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		if (p_animation->track_get_type(t) == Animation::TYPE_POSITION_3D && p_animation->track_get_key_count(t) >= 2) {
			Vector3 first = p_animation->track_get_key_value(t, 0);
			Vector3 last = p_animation->track_get_key_value(t, p_animation->track_get_key_count(t) - 1);
			double dx = (double)last.x - (double)first.x;
			double dz = (double)last.z - (double)first.z;
			return std::sqrt(dx * dx + dz * dz) / std::max((double)p_animation->get_length(), 0.001);
		}
	}
	return 0.0;
}

// Scales the horizontal travel of the first position track (the pelvis) about its first key.
void GvhmrClipOpsNative::scale_source_travel(const Ref<Animation> &p_animation, double p_factor) {
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		if (p_animation->track_get_type(t) != Animation::TYPE_POSITION_3D) {
			continue;
		}
		Vector3 first = p_animation->track_get_key_value(t, 0);
		for (int k = 0; k < p_animation->track_get_key_count(t); k++) {
			Vector3 v = p_animation->track_get_key_value(t, k);
			p_animation->track_set_key_value(t, k, Vector3((real_t)((double)first.x + ((double)v.x - (double)first.x) * p_factor), v.y, (real_t)((double)first.z + ((double)v.z - (double)first.z) * p_factor)));
		}
		return;
	}
}

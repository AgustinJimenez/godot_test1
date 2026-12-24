// How the clip viewer retargets a clip, and what it corrects in one made from a video (see lab_clip_viewer_native.h).
#include "lab_clip_viewer_native.h"

#include "gvhmr_pack_native.h"

using namespace godot;

namespace {
int rotation_track(const Ref<Animation> &p_clip, const String &p_bone, Animation::TrackType p_type = Animation::TYPE_ROTATION_3D) {
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		if (p_clip->track_get_type(track) == p_type && String(p_clip->track_get_path(track)).get_slice(":", 1) == p_bone) {
			return track;
		}
	}
	return -1;
}

Quaternion rest_rotation(const Skeleton3D *p_skeleton, int p_bone) {
	return p_bone < 0 ? Quaternion() : p_skeleton->get_bone_global_rest(p_bone).basis.get_rotation_quaternion();
}

// The angle of a leg bone from straight down, seen from the front: positive when it points away from the middle of the body (p_sign: 1 the left leg, -1 the right).
double out_angle(const Vector3 &p_bone, const Vector3 &p_left, double p_sign) {
	return Math::atan2(p_sign * p_bone.dot(p_left), -p_bone.y);
}
} // namespace

void ClipViewer::ensure_clip(const String &p_name) {
	if (library->has_animation(p_name) || !entries.has(p_name)) {
		return;
	}
	const Dictionary one = entries[p_name];
	Dictionary how = GvhmrPack::options_of(one);
	if (options.has("collar_limit")) { // (a retarget option to try)
		how["collar_limit"] = options.number("collar_limit", 0.0);
	}
	const Ref<Animation> clip = GvhmrPack::retarget(source_json(one), skeleton, roles, how);
	clip->set_loop_mode(Animation::LOOP_LINEAR);
	if (one.has("json_path")) { // (a video's heading is whatever it was)
		face_front(clip);
	}
	if (bool(one.get("straighten_legs", false))) {
		trim_stance(clip, one.get("stance_trim", 3.0));
	}
	library->add_animation(p_name, clip);
}

// Turns a clip about the vertical so that the pelvis faces, on the average, where the avatar faces at rest. Every other bone is local to the hips.
void ClipViewer::face_front(const Ref<Animation> &p_clip) const {
	const int hips = clip_bone(skeleton, roles, "Hips");
	const int turned = rotation_track(p_clip, roles["Hips"]);
	const int moved = rotation_track(p_clip, roles["Hips"], Animation::TYPE_POSITION_3D);
	if (turned < 0) {
		return;
	}
	const Vector3 left = (skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "LeftUpLeg")).origin - skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "RightUpLeg")).origin).normalized();
	const Vector3 front = left.cross(Vector3(0, 1, 0)).normalized();
	const Quaternion above = rest_rotation(skeleton, skeleton->get_bone_parent(hips));
	const Vector3 hips_front = rest_rotation(skeleton, hips).inverse().xform(front);
	Vector3 sum;
	for (int key = 0; key < p_clip->track_get_key_count(turned); key++) {
		const Vector3 facing = (above * Quaternion(p_clip->track_get_key_value(turned, key))).xform(hips_front);
		sum += Vector3(facing.x, 0.0, facing.z);
	}
	if (sum.length() < 0.001) {
		return;
	}
	const Quaternion turn(Vector3(0, 1, 0), sum.normalized().signed_angle_to(Vector3(front.x, 0.0, front.z).normalized(), Vector3(0, 1, 0)));
	const Quaternion local = above.inverse() * turn * above;
	for (int key = 0; key < p_clip->track_get_key_count(turned); key++) {
		p_clip->track_set_key_value(turned, key, (local * Quaternion(p_clip->track_get_key_value(turned, key))).normalized());
	}
	for (int key = 0; moved >= 0 && key < p_clip->track_get_key_count(moved); key++) {
		p_clip->track_set_key_value(moved, key, local.xform(Vector3(p_clip->track_get_key_value(moved, key))));
	}
}

// The legs seen from the front: GVHMR's thighs go out and the shins come back in, an arch, while the person in the video has straight legs. In every frame both bones of a leg are turned about
// the forward axis to the angle of the line from the hip to the ankle, less `p_degrees` so the feet are no further apart than in the video. The feet keep their own directions, and the bend of
// the knee front to back is left alone.
void ClipViewer::trim_stance(const Ref<Animation> &p_clip, double p_degrees) const {
	const Vector3 left = (skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "LeftUpLeg")).origin - skeleton->get_bone_global_rest(clip_bone(skeleton, roles, "RightUpLeg")).origin).normalized();
	const Vector3 forward = left.cross(Vector3(0, 1, 0)).normalized();
	const Quaternion above = rest_rotation(skeleton, skeleton->get_bone_parent(clip_bone(skeleton, roles, "Hips")));
	const int hips = rotation_track(p_clip, roles["Hips"]);
	const double trim = Math::deg_to_rad(p_degrees);
	const char *const parts[3] = { "UpLeg", "Leg", "Foot" };
	int tracks[2][3];
	for (int side = 0; side < 2; side++) {
		for (int part = 0; part < 3; part++) {
			tracks[side][part] = rotation_track(p_clip, roles[String(side == 0 ? "Left" : "Right") + parts[part]]);
			if (tracks[side][part] < 0 || hips < 0) {
				UtilityFunctions::print("TRIM: a leg track is missing: not changed");
				return;
			}
		}
	}
	for (int side = 0; side < 2; side++) {
		const double sign = side == 0 ? 1.0 : -1.0;
		const String name = side == 0 ? "Left" : "Right";
		const Vector3 knee_rest = skeleton->get_bone_rest(clip_bone(skeleton, roles, name + String("Leg"))).origin; // (in the thigh's frame)
		const Vector3 ankle_rest = skeleton->get_bone_rest(clip_bone(skeleton, roles, name + String("Foot"))).origin;
		const int *of = tracks[side];
		for (int key = 0; key < p_clip->track_get_key_count(of[0]); key++) {
			const double at = p_clip->track_get_key_time(of[0], key);
			const int lower_key = p_clip->track_find_key(of[1], at, Animation::FIND_MODE_NEAREST);
			const int foot_key = p_clip->track_find_key(of[2], at, Animation::FIND_MODE_NEAREST);
			const Quaternion pelvis = above * p_clip->rotation_track_interpolate(hips, at);
			const Quaternion upper = pelvis * Quaternion(p_clip->track_get_key_value(of[0], key));
			const Quaternion lower = upper * Quaternion(p_clip->track_get_key_value(of[1], lower_key));
			const Quaternion foot = lower * Quaternion(p_clip->track_get_key_value(of[2], foot_key));
			const Vector3 thigh = upper.xform(knee_rest);
			const Vector3 shin = lower.xform(ankle_rest);
			const double target = MAX(0.0, out_angle(thigh + shin, left, sign) - trim);
			const Quaternion new_upper = Quaternion(forward, sign * (target - out_angle(thigh, left, sign))) * upper;
			const Quaternion new_lower = Quaternion(forward, sign * (target - out_angle(shin, left, sign))) * lower;
			p_clip->track_set_key_value(of[0], key, (pelvis.inverse() * new_upper).normalized());
			p_clip->track_set_key_value(of[1], lower_key, (new_upper.inverse() * new_lower).normalized());
			p_clip->track_set_key_value(of[2], foot_key, (new_lower.inverse() * foot).normalized());
		}
	}
}

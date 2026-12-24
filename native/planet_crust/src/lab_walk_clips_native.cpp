#include "lab_walk_clips_native.h"

#include "lab_walk_bank_native.h"

#include <array>
#include <vector>

namespace godot {

namespace {
constexpr double RATE = 60.0; // keys a second of what is written
const char *const LEG_BONES[4] = { "UpLeg", "Leg", "Foot", "ToeBase" };

double eased_between(double p_from, double p_to, double p_at) {
	return Math::smoothstep(p_from, p_to, p_at);
}

int rotation_track(const Ref<Animation> &p_clip, const String &p_bone) {
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		if (p_clip->track_get_type(track) == Animation::TYPE_ROTATION_3D && p_clip->track_get_path(track).get_concatenated_subnames() == StringName(p_bone)) {
			return track;
		}
	}
	return -1;
}

void write_track(const Ref<Animation> &p_clip, int p_track, const std::vector<Quaternion> &p_keys) {
	while (p_clip->track_get_key_count(p_track) > 0) {
		p_clip->track_remove_key(p_track, p_clip->track_get_key_count(p_track) - 1);
	}
	for (size_t key = 0; key < p_keys.size(); key++) {
		p_clip->rotation_track_insert_key(p_track, p_clip->get_length() * key / (p_keys.size() - 1), p_keys[key]);
	}
}

void pose_at(const Ref<Animation> &p_clip, Skeleton3D *p_skeleton, double p_time) {
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		const int bone = p_skeleton->find_bone(p_clip->track_get_path(track).get_concatenated_subnames());
		if (bone >= 0 && p_clip->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
			p_skeleton->set_bone_pose_rotation(bone, p_clip->rotation_track_interpolate(track, p_time));
		} else if (bone >= 0 && p_clip->track_get_type(track) == Animation::TYPE_POSITION_3D) {
			p_skeleton->set_bone_pose_position(bone, p_clip->position_track_interpolate(track, p_time));
		}
	}
}

// Over its last third the clip goes over to its own start.
Quaternion closed(const Quaternion &p_at, const Quaternion &p_first, const Quaternion &p_last, double p_progress) {
	Quaternion rest = (p_last.inverse() * p_first).normalized();
	rest = rest.w < 0.0 ? -rest : rest;
	return (p_at * Quaternion().slerp(rest, eased_between(0.65, 1.0, p_progress))).normalized();
}
} // namespace

void walk_aim(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_child, const Vector3 &p_target) {
	Transform3D pose = p_skeleton->get_bone_global_pose(p_bone);
	const Vector3 from = p_child - pose.origin, to = p_target - pose.origin;
	if (from.length_squared() >= 0.000001 && to.length_squared() >= 0.000001) {
		pose.basis = Basis(lab_turn_to(from, to)) * pose.basis;
		p_skeleton->set_bone_global_pose(p_bone, pose);
	}
}

void walk_smooth_legs(const Ref<Animation> &p_clip, const Skeleton3D *p_skeleton, double p_spread) {
	const double length = p_clip->get_length();
	const int keys = (int)Math::ceil(length * RATE), reach = (int)Math::ceil(p_spread * 3.0 * RATE * 2.0);
	for (const char *side : WALK_SIDES) {
		for (const char *part : LEG_BONES) {
			const int bone = walk_bone(p_skeleton, String(side) + part), track = bone >= 0 ? rotation_track(p_clip, p_skeleton->get_bone_name(bone)) : -1;
			if (track < 0) {
				continue;
			}
			std::vector<Quaternion> made;
			for (int key = 0; key <= keys; key++) {
				const double time = length * (key % keys) / keys; // (the last is the first again)
				const Quaternion middle = p_clip->rotation_track_interpolate(track, time);
				Quaternion sum(0, 0, 0, 0);
				for (int i = -reach; i <= reach; i++) {
					const double away = i / (RATE * 2.0);
					const Quaternion at = p_clip->rotation_track_interpolate(track, Math::fposmod(time + away, length));
					sum += (at.dot(middle) < 0.0 ? -at : at) * Math::exp(-0.5 * away * away / (p_spread * p_spread));
				}
				made.push_back(sum.normalized());
			}
			write_track(p_clip, track, made);
		}
	}
}

void walk_restore_descent(const Ref<Animation> &p_clip, Skeleton3D *p_skeleton) {
	// When each foot of that file is in the air, as parts of its length. The left one comes down on the first tread, the right one on the second, and the left goes up again as it ends.
	constexpr double LEFT_DOWN = 0.15, RIGHT_UP = 0.32, RIGHT_DOWN = 0.60, LEFT_UP = 0.80;
	const double length = p_clip->get_length();
	const int keys = (int)Math::ceil(length * RATE), hips = walk_bone(p_skeleton, "Hips");
	int legs[2][3];
	for (int side = 0; side < 2; side++) {
		for (int i = 0; i < 3; i++) {
			legs[side][i] = walk_bone(p_skeleton, String(WALK_SIDES[side]) + LEG_BONES[i]);
		}
	}
	for (int track = 0; track < p_clip->get_track_count(); track++) { // all but the legs, which are solved
		const String name = p_clip->track_get_path(track).get_concatenated_subnames();
		if (p_clip->track_get_type(track) != Animation::TYPE_ROTATION_3D || name.ends_with("UpLeg") || name.ends_with("Leg") || name.ends_with("Foot")) {
			continue;
		}
		const Quaternion first = p_clip->rotation_track_interpolate(track, 0.0), last = p_clip->rotation_track_interpolate(track, length);
		std::vector<Quaternion> made;
		for (int key = 0; key <= keys; key++) {
			made.push_back(closed(p_clip->rotation_track_interpolate(track, length * key / keys), first, last, (double)key / keys));
		}
		write_track(p_clip, track, made);
	}
	struct End {
		Vector3 hips, ankles[2];
		Quaternion feet[2];
	} ends[2];
	for (int end = 0; end < 2; end++) {
		pose_at(p_clip, p_skeleton, length * end);
		ends[end].hips = p_skeleton->get_bone_global_pose(hips).origin;
		for (int side = 0; side < 2; side++) {
			ends[end].ankles[side] = p_skeleton->get_bone_global_pose(legs[side][2]).origin;
			ends[end].feet[side] = p_skeleton->get_bone_global_pose(legs[side][2]).basis.get_rotation_quaternion();
		}
	}
	const Vector3 travel = ends[1].hips - ends[0].hips;
	std::vector<Quaternion> made[2][3];
	for (int key = 0; key <= keys; key++) {
		const double at = (double)key / keys;
		pose_at(p_clip, p_skeleton, length * at);
		for (int side = 0; side < 2; side++) {
			const int *leg = legs[side];
			const Vector3 hip = p_skeleton->get_bone_global_pose(leg[0]).origin, knee = p_skeleton->get_bone_global_pose(leg[1]).origin;
			const Transform3D foot = p_skeleton->get_bone_global_pose(leg[2]);
			Vector3 missing = ends[0].ankles[side] + travel - ends[1].ankles[side]; // for the end to be the start, two treads on
			missing.x = 0.0;
			const Vector3 one_tread(0.0, travel.y * 0.5, 0.0);
			const Vector3 ankle = foot.origin + (side == 0 ? one_tread * eased_between(0.0, LEFT_DOWN, at) + (missing - one_tread) * eased_between(LEFT_UP, 1.0, at) : missing * eased_between(RIGHT_UP, RIGHT_DOWN, at));
			const WalkTwoBones solved(hip, ankle, hip.distance_to(knee), knee.distance_to(foot.origin), 0.012, [](const Vector3 &p_way) { return Vector3(0, 0, 1) - p_way * p_way.z; });
			walk_aim(p_skeleton, leg[0], knee, solved.middle);
			walk_aim(p_skeleton, leg[1], p_skeleton->get_bone_global_pose(leg[2]).origin, solved.end);
			Transform3D pose = p_skeleton->get_bone_global_pose(leg[2]);
			pose.basis = Basis(closed(foot.basis.get_rotation_quaternion(), ends[0].feet[side], ends[1].feet[side], at));
			p_skeleton->set_bone_global_pose(leg[2], pose);
			for (int i = 0; i < 3; i++) {
				made[side][i].push_back(p_skeleton->get_bone_pose_rotation(leg[i]));
			}
		}
	}
	for (int side = 0; side < 2; side++) {
		for (int i = 0; i < 3; i++) {
			const int track = rotation_track(p_clip, p_skeleton->get_bone_name(legs[side][i]));
			ERR_CONTINUE(track < 0);
			const Quaternion first = made[side][i][0], last = made[side][i][keys]; // (the same knee, but turned about its own length)
			for (int key = 0; key <= keys; key++) {
				made[side][i][key] = closed(made[side][i][key], first, last, (double)key / keys);
			}
			write_track(p_clip, track, made[side][i]);
		}
	}
	p_skeleton->reset_bone_poses();
}

void walk_in_place(const Ref<Animation> &p_clip) {
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		const int keys = p_clip->track_get_key_count(track);
		if (p_clip->track_get_type(track) != Animation::TYPE_POSITION_3D || keys < 2) {
			continue;
		}
		const Vector3 first = p_clip->track_get_key_value(track, 0), travel = Vector3(p_clip->track_get_key_value(track, keys - 1)) - first;
		for (int key = 0; key < keys; key++) {
			p_clip->track_set_key_value(track, key, Vector3(p_clip->track_get_key_value(track, key)) - travel * (p_clip->track_get_key_time(track, key) / p_clip->get_length()));
		}
	}
}

} // namespace godot

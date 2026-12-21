#include "humanoid_retargeter_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>

#include <array>
#include <limits>
#include <map>
#include <vector>

#include "player_temp_walk_native.h"

using namespace godot;

namespace {

const double RETARGET_SAMPLE_HZ = 30.0;
const double ARM_REST_GAP = 0.35;
const double PI_D = 3.14159265358979323846;
const Vector3 V_UP(0, 1, 0);
const Vector3 V_RIGHT(1, 0, 0);
const Vector3 V_FORWARD(0, 0, -1);

typedef std::map<int, Transform3D> GlobalMap;
typedef std::map<String, int> TrackMap;

String str(const Variant &p_value) {
	return (String)p_value;
}

StringName sn(const Variant &p_value) {
	return StringName((String)p_value);
}

// Same manual-parent-walk as the script: Skeleton3D::get_bone_global_pose()'s cache only refreshes on the
// engine's own per-frame update, which never runs while baking offline.
Transform3D manual_global_pose(Skeleton3D *p_skel, int p_idx) {
	Transform3D t = p_skel->get_bone_pose(p_idx);
	int parent = p_skel->get_bone_parent(p_idx);
	while (parent >= 0) {
		t = p_skel->get_bone_pose(parent) * t;
		parent = p_skel->get_bone_parent(parent);
	}
	return t;
}

Basis swing_between(const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 axis = p_from.cross(p_to);
	const double len = axis.length();
	if (len < 0.0001) {
		if (p_from.dot(p_to) > 0.0) {
			return Basis();
		}
		Vector3 perp = p_from.cross(V_UP);
		if (perp.length() < 0.0001) {
			perp = p_from.cross(V_RIGHT);
		}
		return Basis(perp.normalized(), PI_D);
	}
	return Basis(axis / len, p_from.angle_to(p_to));
}

struct TwoBone {
	Vector3 elbow;
	Vector3 wrist;
};

TwoBone solve_two_bone_ik(const Vector3 &p_shoulder, double p_upper_len, double p_lower_len, const Vector3 &p_target, const Vector3 &p_pole) {
	const Vector3 to_target = p_target - p_shoulder;
	const double reach = to_target.length();
	const Vector3 target_dir = reach > 0.0001 ? to_target / reach : V_FORWARD;
	const double clamped_reach = Math::clamp(reach, Math::abs(p_upper_len - p_lower_len) + 0.0001, p_upper_len + p_lower_len - 0.0001);
	const double cos_shoulder = Math::clamp(
			(p_upper_len * p_upper_len + clamped_reach * clamped_reach - p_lower_len * p_lower_len) / (2.0 * p_upper_len * clamped_reach),
			-1.0, 1.0);
	const double shoulder_angle = Math::acos(cos_shoulder);
	Vector3 pole_offset = p_pole - p_shoulder;
	pole_offset -= target_dir * target_dir.dot(pole_offset);
	if (pole_offset.length_squared() < 0.000001) {
		pole_offset = target_dir.cross(V_UP);
		if (pole_offset.length_squared() < 0.000001) {
			pole_offset = target_dir.cross(V_RIGHT);
		}
	}
	Vector3 bend_axis = target_dir.cross(pole_offset.normalized());
	if (bend_axis.length_squared() < 0.000001) {
		bend_axis = V_UP;
	}
	const Vector3 elbow_dir = target_dir.rotated(bend_axis.normalized(), shoulder_angle);
	TwoBone result;
	result.elbow = p_shoulder + elbow_dir * p_upper_len;
	result.wrist = p_shoulder + target_dir * clamped_reach;
	return result;
}

void write_last_key(const Ref<Animation> &p_anim, const TrackMap &p_out, const String &p_bone_name, const Quaternion &p_rotation) {
	const TrackMap::const_iterator it = p_out.find(p_bone_name);
	if (it != p_out.end()) {
		p_anim->track_set_key_value(it->second, p_anim->track_get_key_count(it->second) - 1, p_rotation);
	}
}

void aim_bone_at_direction(const Ref<Animation> &p_anim, Skeleton3D *p_skel, GlobalMap &p_target_global,
		const TrackMap &p_out, int p_bone_idx, const Vector3 &p_desired_direction, int p_explicit_child = -1) {
	const PackedInt32Array children = p_skel->get_bone_children(p_bone_idx);
	if (children.is_empty()) {
		return;
	}
	const int child_idx = p_explicit_child >= 0 ? p_explicit_child : children[0];
	const int parent_idx = p_skel->get_bone_parent(p_bone_idx);
	const Transform3D parent_global = parent_idx >= 0 ? manual_global_pose(p_skel, parent_idx) : Transform3D();
	const Transform3D bone_global = manual_global_pose(p_skel, p_bone_idx);
	const Transform3D child_global = manual_global_pose(p_skel, child_idx);
	const Vector3 current_direction = (child_global.origin - bone_global.origin).normalized();
	const Basis desired_global_basis = swing_between(current_direction, p_desired_direction) * bone_global.basis;
	const Quaternion local_rotation = (parent_global.basis.inverse() * desired_global_basis).get_rotation_quaternion();
	p_skel->set_bone_pose_rotation(p_bone_idx, local_rotation);
	p_target_global[p_bone_idx] = manual_global_pose(p_skel, p_bone_idx);
	write_last_key(p_anim, p_out, p_skel->get_bone_name(p_bone_idx), local_rotation);
}

double skeleton_height(Skeleton3D *p_skel, const StringName &p_hips, const StringName &p_head) {
	const Vector3 hips = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_hips))).origin;
	const Vector3 head = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_head))).origin;
	return hips.distance_to(head);
}

Vector3 skeleton_rest_facing(Skeleton3D *p_skel, const StringName &p_hips, const StringName &p_head,
		const StringName &p_left, const StringName &p_right) {
	const Vector3 hips = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_hips))).origin;
	const Vector3 head = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_head))).origin;
	const Vector3 left = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_left))).origin;
	const Vector3 right = p_skel->get_bone_global_rest(p_skel->find_bone(String(p_right))).origin;
	const Vector3 across = (right - left).normalized();
	const Vector3 up = (head - hips).normalized();
	Vector3 facing = across.cross(up);
	facing.y = 0.0;
	return facing.normalized();
}

Transform3D humanoid_retarget_local_pose(Skeleton3D *p_src, int p_src_idx, Skeleton3D *p_target, int p_target_idx, double p_position_scale) {
	Transform3D src_parent_rest;
	const int src_parent = p_src->get_bone_parent(p_src_idx);
	if (src_parent >= 0) {
		src_parent_rest = p_src->get_bone_global_rest(src_parent);
	}
	Transform3D target_parent_rest;
	const int target_parent = p_target->get_bone_parent(p_target_idx);
	if (target_parent >= 0) {
		target_parent_rest = p_target->get_bone_global_rest(target_parent);
	}
	const Transform3D src_rest = p_src->get_bone_rest(p_src_idx);
	const Transform3D target_rest = p_target->get_bone_rest(p_target_idx);
	const Transform3D src_pose = p_src->get_bone_pose(p_src_idx);
	const Basis pre_basis = target_parent_rest.basis.inverse() * src_parent_rest.basis;
	const Basis post_basis = src_rest.basis.inverse() * src_parent_rest.basis.inverse() * target_parent_rest.basis * target_rest.basis;
	const Vector3 origin = pre_basis.xform((src_pose.origin - src_rest.origin) * p_position_scale) + target_rest.origin;
	return Transform3D(pre_basis * src_pose.basis * post_basis, origin);
}

Ref<HumanoidBoneMapConfig> with_source_forearms(Skeleton3D *p_src, const Ref<HumanoidBoneMapConfig> &p_config) {
	Ref<HumanoidBoneMapConfig> copy;
	copy.instantiate();
	copy->bone_map = p_config->bone_map;
	copy->hips_source = p_config->hips_source;
	copy->hips_target = p_config->hips_target;
	copy->head_source = p_config->head_source;
	copy->head_target = p_config->head_target;
	copy->shoulder_l_source = p_config->shoulder_l_source;
	copy->shoulder_l_target = p_config->shoulder_l_target;
	copy->shoulder_r_source = p_config->shoulder_r_source;
	copy->shoulder_r_target = p_config->shoulder_r_target;
	for (int i = 0; i < p_config->arm_chains.size(); i++) {
		Dictionary chain = p_config->arm_chains[i];
		Dictionary filled = chain.duplicate();
		if (!filled.has("source_forearm")) {
			const int hand = p_src->find_bone(str(chain["source_hand"]));
			const int parent = hand >= 0 ? p_src->get_bone_parent(hand) : -1;
			if (parent >= 0) {
				filled["source_forearm"] = p_src->get_bone_name(parent);
			}
		}
		copy->arm_chains.append(filled);
	}
	return copy;
}

bool arm_rest_differs(Skeleton3D *p_src, Skeleton3D *p_target, const Ref<HumanoidBoneMapConfig> &p_config) {
	for (int i = 0; i < p_config->arm_chains.size(); i++) {
		Dictionary chain = p_config->arm_chains[i];
		const bool side_left = str(chain["target_shoulder"]).contains("Left");
		const int src_shoulder = p_src->find_bone(String(side_left ? p_config->shoulder_l_source : p_config->shoulder_r_source));
		const int src_hand = p_src->find_bone(str(chain["source_hand"]));
		const int target_shoulder = p_target->find_bone(str(chain["target_shoulder"]));
		const int target_hand = p_target->find_bone(str(chain["target_hand"]));
		if (src_shoulder < 0 || src_hand < 0 || target_shoulder < 0 || target_hand < 0) {
			continue;
		}
		const Vector3 src_dir = (p_src->get_bone_global_rest(src_hand).origin - p_src->get_bone_global_rest(src_shoulder).origin).normalized();
		const Vector3 target_dir = (p_target->get_bone_global_rest(target_hand).origin - p_target->get_bone_global_rest(target_shoulder).origin).normalized();
		if (src_dir.angle_to(target_dir) > ARM_REST_GAP) {
			return true;
		}
	}
	return false;
}

void match_arm_skeleton_positions(const Ref<Animation> &p_anim, Skeleton3D *p_src, Skeleton3D *p_target,
		GlobalMap &p_target_global, const TrackMap &p_out, const Basis &p_direction_map, double p_position_scale,
		const Ref<HumanoidBoneMapConfig> &p_config) {
	const Vector3 source_hips = manual_global_pose(p_src, p_src->find_bone(String(p_config->hips_source))).origin;
	const Vector3 target_hips = manual_global_pose(p_target, p_target->find_bone(String(p_config->hips_target))).origin;
	for (int i = 0; i < p_config->arm_chains.size(); i++) {
		Dictionary chain = p_config->arm_chains[i];
		const int source_hand = p_src->find_bone(str(chain["source_hand"]));
		const int source_forearm = p_src->find_bone(str(chain.get("source_forearm", "")));
		const int arm_idx = p_target->find_bone(str(chain["target_arm"]));
		const int forearm_idx = p_target->find_bone(str(chain["target_forearm"]));
		const int hand_idx = p_target->find_bone(str(chain["target_hand"]));
		if (source_hand < 0 || source_forearm < 0 || arm_idx < 0 || forearm_idx < 0 || hand_idx < 0 ||
				p_target_global.find(arm_idx) == p_target_global.end() || p_target_global.find(forearm_idx) == p_target_global.end() ||
				p_target_global.find(hand_idx) == p_target_global.end()) {
			continue;
		}
		const Vector3 shoulder_pos = manual_global_pose(p_target, arm_idx).origin;
		const Vector3 elbow_pos = manual_global_pose(p_target, forearm_idx).origin;
		const Vector3 wrist_pos = manual_global_pose(p_target, hand_idx).origin;
		const double upper_len = shoulder_pos.distance_to(elbow_pos);
		const double lower_len = elbow_pos.distance_to(wrist_pos);
		const Vector3 desired_wrist = target_hips + p_direction_map.xform((manual_global_pose(p_src, source_hand).origin - source_hips) * p_position_scale);
		const Vector3 desired_elbow = target_hips + p_direction_map.xform((manual_global_pose(p_src, source_forearm).origin - source_hips) * p_position_scale);
		const TwoBone solved = solve_two_bone_ik(shoulder_pos, upper_len, lower_len, desired_wrist, desired_elbow);
		aim_bone_at_direction(p_anim, p_target, p_target_global, p_out, arm_idx, (solved.elbow - shoulder_pos).normalized());
		aim_bone_at_direction(p_anim, p_target, p_target_global, p_out, forearm_idx, (solved.wrist - solved.elbow).normalized());
	}
}

Basis hand_frame(Skeleton3D *p_skel, const String &p_hand, const String &p_finger_prefix) {
	const int wrist = p_skel->find_bone(p_hand);
	const int middle = p_skel->find_bone(p_finger_prefix + String("Middle1"));
	const int index = p_skel->find_bone(p_finger_prefix + String("Index1"));
	const int pinky = p_skel->find_bone(p_finger_prefix + String("Pinky1"));
	if (wrist < 0 || middle < 0 || index < 0 || pinky < 0) {
		return Basis();
	}
	const Vector3 along = (p_skel->get_bone_global_rest(middle).origin - p_skel->get_bone_global_rest(wrist).origin).normalized();
	Vector3 across = p_skel->get_bone_global_rest(pinky).origin - p_skel->get_bone_global_rest(index).origin;
	across = (across - along * along.dot(across)).normalized();
	return Basis(across, along, across.cross(along).normalized());
}

void retarget_fingers(const Ref<Animation> &p_anim, Skeleton3D *p_src, Skeleton3D *p_target,
		const Ref<HumanoidBoneMapConfig> &p_config, const TrackMap &p_out) {
	static const char *FINGER_NAMES[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };
	std::map<String, String> reverse;
	const Array keys = p_config->bone_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		reverse[str(p_config->bone_map[keys[i]])] = str(keys[i]);
	}
	for (int c = 0; c < p_config->arm_chains.size(); c++) {
		Dictionary chain = p_config->arm_chains[c];
		const String target_hand = str(chain["target_hand"]);
		const String source_hand = str(chain["source_hand"]);
		const String source_prefix = source_hand;
		const String target_prefix = target_hand;
		const int src_hand_idx = p_src->find_bone(source_hand);
		const int target_hand_idx = p_target->find_bone(target_hand);
		if (src_hand_idx < 0 || target_hand_idx < 0) {
			continue;
		}
		const Basis src_frame = hand_frame(p_src, source_hand, source_prefix);
		const Basis target_frame = hand_frame(p_target, target_hand, target_prefix);
		const Basis src_hand_rest = p_src->get_bone_global_rest(src_hand_idx).basis;
		const Basis target_hand_rest = p_target->get_bone_global_rest(target_hand_idx).basis;
		const Basis to_target = (target_hand_rest.inverse() * target_frame) * (src_hand_rest.inverse() * src_frame).inverse();
		const Basis src_hand_pose = manual_global_pose(p_src, src_hand_idx).basis;
		for (int f = 0; f < 5; f++) {
			Basis parent_in_hand;
			for (int joint = 1; joint < 4; joint++) {
				const String target_name = target_prefix + String(FINGER_NAMES[f]) + String::num_int64(joint);
				const std::map<String, String>::const_iterator rit = reverse.find(target_name);
				const TrackMap::const_iterator oit = p_out.find(target_name);
				if (rit == reverse.end() || oit == p_out.end()) {
					break;
				}
				const int src_idx = p_src->find_bone(rit->second);
				const int target_idx = p_target->find_bone(target_name);
				if (src_idx < 0 || target_idx < 0) {
					break;
				}
				const Basis src_in_hand = src_hand_pose.inverse() * manual_global_pose(p_src, src_idx).basis;
				const Basis src_rest_in_hand = src_hand_rest.inverse() * p_src->get_bone_global_rest(src_idx).basis;
				const Basis curl = src_in_hand * src_rest_in_hand.inverse();
				const Basis target_rest_in_hand = target_hand_rest.inverse() * p_target->get_bone_global_rest(target_idx).basis;
				const Basis target_in_hand = (to_target * curl * to_target.inverse()) * target_rest_in_hand;
				const Basis local = parent_in_hand.inverse() * target_in_hand;
				const int track = oit->second;
				p_anim->track_set_key_value(track, p_anim->track_get_key_count(track) - 1, Basis(local.get_rotation_quaternion()).get_rotation_quaternion());
				parent_in_hand = target_in_hand;
			}
		}
	}
}

Vector3 limit_from_rest(Skeleton3D *p_target, int p_bone_idx, int p_explicit_child, const Vector3 &p_direction, double p_max_angle) {
	const PackedInt32Array children = p_target->get_bone_children(p_bone_idx);
	const int child_idx = p_explicit_child >= 0 ? p_explicit_child : (!children.is_empty() ? (int)children[0] : -1);
	const int parent_idx = p_target->get_bone_parent(p_bone_idx);
	if (child_idx < 0 || parent_idx < 0) {
		return p_direction;
	}
	const Vector3 rest_local = p_target->get_bone_rest(p_bone_idx).basis.xform(p_target->get_bone_rest(child_idx).origin.normalized());
	const Vector3 rest_world = manual_global_pose(p_target, parent_idx).basis.xform(rest_local).normalized();
	const double angle = rest_world.angle_to(p_direction);
	if (angle <= p_max_angle || angle < 0.0001) {
		return p_direction;
	}
	return rest_world.slerp(p_direction, p_max_angle / angle).normalized();
}

void twist_bone_to_axis(const Ref<Animation> &p_anim, Skeleton3D *p_src, Skeleton3D *p_target, GlobalMap &p_target_global,
		const TrackMap &p_out, const Array &p_chain, const Basis &p_turn) {
	const int sa = p_src->find_bone(str(p_chain[1]));
	const int sb = p_src->find_bone(str(p_chain[2]));
	const int ta = p_target->find_bone(str(p_chain[3]));
	const int tb = p_target->find_bone(str(p_chain[4]));
	const int bone_idx = p_target->find_bone(str(p_chain[5]));
	const int child_idx = p_target->find_bone(str(p_chain[6]));
	if (sa < 0 || sb < 0 || ta < 0 || tb < 0 || bone_idx < 0 || child_idx < 0) {
		return;
	}
	const Transform3D bone_global = manual_global_pose(p_target, bone_idx);
	const Vector3 axis = (manual_global_pose(p_target, child_idx).origin - bone_global.origin).normalized();
	Vector3 wanted = p_turn.xform(manual_global_pose(p_src, sb).origin - manual_global_pose(p_src, sa).origin);
	Vector3 current = manual_global_pose(p_target, tb).origin - manual_global_pose(p_target, ta).origin;
	wanted -= axis * axis.dot(wanted);
	current -= axis * axis.dot(current);
	if (wanted.length() < 0.0001 || current.length() < 0.0001) {
		return;
	}
	const double angle = current.signed_angle_to(wanted, axis);
	const int parent_idx = p_target->get_bone_parent(bone_idx);
	const Transform3D parent_global = parent_idx >= 0 ? manual_global_pose(p_target, parent_idx) : Transform3D();
	const Quaternion local_rotation = (parent_global.basis.inverse() * (Basis(axis, angle) * bone_global.basis)).get_rotation_quaternion();
	p_target->set_bone_pose_rotation(bone_idx, local_rotation);
	p_target_global[bone_idx] = manual_global_pose(p_target, bone_idx);
	write_last_key(p_anim, p_out, p_target->get_bone_name(bone_idx), local_rotation);
}

void lock_planted_feet(const Ref<Animation> &p_anim, Skeleton3D *p_skel, GlobalMap &p_target_global, const TrackMap &p_out,
		const Dictionary &p_lock, double p_time, std::array<Vector3, 2> &p_pins, std::array<bool, 2> &p_pinned,
		const std::array<double, 2> &p_floor_y) {
	const Array planted = p_lock["planted"];
	const int frame = Math::clamp((int)Math::round(p_time * (double)p_lock["fps"]), 0, (int)planted.size() - 1);
	const double blend_frames = (double)p_lock.get("blend", 3);
	const Array legs = p_lock["legs"];
	for (int side = 0; side < 2; side++) {
		const Array names = legs[side];
		const int thigh = p_skel->find_bone(str(names[0]));
		const int shin = p_skel->find_bone(str(names[1]));
		const int foot = p_skel->find_bone(str(names[2]));
		if (thigh < 0 || shin < 0 || foot < 0) {
			continue;
		}
		const bool on = (int)((Array)planted[frame])[side] == 1;
		if (!on) {
			p_pinned[side] = false;
			continue;
		}
		const Vector3 hip_pos = manual_global_pose(p_skel, thigh).origin;
		const Vector3 knee_pos = manual_global_pose(p_skel, shin).origin;
		const Vector3 ankle_pos = manual_global_pose(p_skel, foot).origin;
		if (!p_pinned[side]) {
			p_pinned[side] = true;
			p_pins[side] = Vector3(ankle_pos.x, p_floor_y[side], ankle_pos.z);
		}
		int from_start = 0;
		while (frame - from_start - 1 >= 0 && (int)((Array)planted[frame - from_start - 1])[side] == 1 && from_start < blend_frames) {
			from_start++;
		}
		int to_end = 0;
		while (frame + to_end + 1 < (int)planted.size() && (int)((Array)planted[frame + to_end + 1])[side] == 1 && to_end < blend_frames) {
			to_end++;
		}
		const double weight = Math::clamp((double)(Math::min(from_start, to_end) + 1) / (blend_frames + 1.0), 0.0, 1.0);
		const Vector3 desired = ankle_pos.lerp(p_pins[side], weight);
		const Basis foot_basis_before = manual_global_pose(p_skel, foot).basis;
		const TwoBone solved = solve_two_bone_ik(hip_pos, hip_pos.distance_to(knee_pos), knee_pos.distance_to(ankle_pos), desired, knee_pos);
		aim_bone_at_direction(p_anim, p_skel, p_target_global, p_out, thigh, (solved.elbow - hip_pos).normalized(), shin);
		aim_bone_at_direction(p_anim, p_skel, p_target_global, p_out, shin, (solved.wrist - solved.elbow).normalized(), foot);
		const Transform3D parent_global = manual_global_pose(p_skel, shin);
		const Quaternion local_rotation = (parent_global.basis.inverse() * foot_basis_before).get_rotation_quaternion();
		p_skel->set_bone_pose_rotation(foot, local_rotation);
		p_target_global[foot] = manual_global_pose(p_skel, foot);
		write_last_key(p_anim, p_out, p_skel->get_bone_name(foot), local_rotation);
	}
}

NodePath position_track_path(const Ref<Animation> &p_animation) {
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) == Animation::TYPE_POSITION_3D) {
			return p_animation->track_get_path(track);
		}
	}
	return NodePath();
}

int rotation_track_for_path(const Ref<Animation> &p_animation, const NodePath &p_path) {
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) == Animation::TYPE_ROTATION_3D && p_animation->track_get_path(track) == p_path) {
			return track;
		}
	}
	return -1;
}

int best_horizontal_axis(const Basis &p_basis) {
	int result = 0;
	double best_length = 0.0;
	for (int axis = 0; axis < 3; axis++) {
		Vector3 candidate = p_basis.get_column(axis);
		candidate.y = 0.0;
		if (candidate.length_squared() > best_length) {
			best_length = candidate.length_squared();
			result = axis;
		}
	}
	return result;
}

void track_name_map(const Ref<Animation> &p_anim, std::map<String, std::pair<int, int>> &r_tracks) {
	for (int t = 0; t < p_anim->get_track_count(); t++) {
		const NodePath path = p_anim->track_get_path(t);
		if (path.get_subname_count() == 0) {
			continue;
		}
		const String bone_name = String(path.get_subname(0));
		std::pair<int, int> &entry = r_tracks.insert({ bone_name, { -1, -1 } }).first->second;
		const Animation::TrackType type = p_anim->track_get_type(t);
		if (type == Animation::TYPE_ROTATION_3D) {
			entry.first = t;
		} else if (type == Animation::TYPE_POSITION_3D) {
			entry.second = t;
		}
	}
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// HumanoidBoneMapConfig

void HumanoidBoneMapConfig::_bind_methods() {
#define HBMC_PROP(NAME, TYPE)                                                                                  \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &HumanoidBoneMapConfig::set_##NAME);                  \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &HumanoidBoneMapConfig::get_##NAME);                           \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	HBMC_PROP(bone_map, Variant::DICTIONARY)
	HBMC_PROP(hips_source, Variant::STRING_NAME)
	HBMC_PROP(hips_target, Variant::STRING_NAME)
	HBMC_PROP(head_source, Variant::STRING_NAME)
	HBMC_PROP(head_target, Variant::STRING_NAME)
	HBMC_PROP(shoulder_l_source, Variant::STRING_NAME)
	HBMC_PROP(shoulder_l_target, Variant::STRING_NAME)
	HBMC_PROP(shoulder_r_source, Variant::STRING_NAME)
	HBMC_PROP(shoulder_r_target, Variant::STRING_NAME)
	HBMC_PROP(arm_chains, Variant::ARRAY)
#undef HBMC_PROP
}

// ---------------------------------------------------------------------------------------------------------
// HumanoidRetargeter

void HumanoidRetargeter::_bind_methods() {
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("detect_bone_prefix", "skeleton"), &HumanoidRetargeter::detect_bone_prefix);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("prefix_role_map", "skeleton", "prefix"), &HumanoidRetargeter::prefix_role_map);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("build_bone_map_config", "source_role_map", "humanoid_map"), &HumanoidRetargeter::build_bone_map_config);
	ClassDB::bind_static_method("HumanoidRetargeter",
			D_METHOD("retarget_clip", "src_skeleton", "src_animation", "target_skeleton", "config", "force_loop", "match_arm_positions", "direction_chains", "hip_axis", "foot_lock"),
			&HumanoidRetargeter::retarget_clip, DEFVAL(false), DEFVAL(true), DEFVAL(Array()), DEFVAL(Array()), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("HumanoidRetargeter",
			D_METHOD("retarget_additive_clip", "src_skeleton", "src_animation", "target_skeleton", "config", "force_loop"),
			&HumanoidRetargeter::retarget_additive_clip, DEFVAL(false));
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("smooth_idle_leg_loop", "animation", "target_humanoid_map", "blend_time"), &HumanoidRetargeter::smooth_idle_leg_loop, DEFVAL(0.35));
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("make_clip_in_place", "animation"), &HumanoidRetargeter::make_clip_in_place);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("align_clip_facing", "animation", "reference", "target_skeleton"), &HumanoidRetargeter::align_clip_facing);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("horizontal_facing_delta", "animation", "reference", "target_skeleton"), &HumanoidRetargeter::horizontal_facing_delta);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("_solve_two_bone_ik", "shoulder", "upper_len", "lower_len", "target", "pole"), &HumanoidRetargeter::_solve_two_bone_ik);
	ClassDB::bind_static_method("HumanoidRetargeter", D_METHOD("_swing_between", "from", "to"), &HumanoidRetargeter::_swing_between);
}

Variant HumanoidRetargeter::detect_bone_prefix(Skeleton3D *p_skeleton) {
	for (int i = 0; i < p_skeleton->get_bone_count(); i++) {
		const String name = p_skeleton->get_bone_name(i);
		if (name == "B-hips") {
			return String("B-");
		}
		if (name.ends_with("Hips") && !name.begins_with("B-")) {
			return name.substr(0, name.length() - 4);
		}
	}
	return Variant();
}

Dictionary HumanoidRetargeter::prefix_role_map(Skeleton3D *p_skeleton, const String &p_prefix) {
	Dictionary result;
	for (int bone_index = 0; bone_index < p_skeleton->get_bone_count(); bone_index++) {
		const String bone_name = p_skeleton->get_bone_name(bone_index);
		if (bone_name.begins_with(p_prefix)) {
			result[StringName(bone_name)] = bone_name.trim_prefix(p_prefix);
		}
	}
	return result;
}

Ref<HumanoidBoneMapConfig> HumanoidRetargeter::build_bone_map_config(const Dictionary &p_source_role_map, const Dictionary &p_humanoid_map) {
	Ref<HumanoidBoneMapConfig> config;
	config.instantiate();
	const Array keys = p_source_role_map.keys();
	const auto role_source_name = [&](const String &p_role) -> StringName {
		for (int i = 0; i < keys.size(); i++) {
			if (str(p_source_role_map[keys[i]]) == p_role) {
				return sn(keys[i]);
			}
		}
		return StringName();
	};
	for (int i = 0; i < keys.size(); i++) {
		const String role = str(p_source_role_map[keys[i]]);
		if (p_humanoid_map.has(role)) {
			config->bone_map[sn(keys[i])] = sn(p_humanoid_map[role]);
		}
	}
	config->hips_source = role_source_name("Hips");
	config->hips_target = sn(p_humanoid_map.get("Hips", ""));
	config->head_source = role_source_name("Head");
	config->head_target = sn(p_humanoid_map.get("Head", ""));
	config->shoulder_l_source = role_source_name("LeftShoulder");
	config->shoulder_l_target = sn(p_humanoid_map.get("LeftShoulder", ""));
	config->shoulder_r_source = role_source_name("RightShoulder");
	config->shoulder_r_target = sn(p_humanoid_map.get("RightShoulder", ""));
	const char *sides[2] = { "Left", "Right" };
	for (int s = 0; s < 2; s++) {
		const String side = sides[s];
		const StringName hand_source = role_source_name(side + String("Hand"));
		const StringName forearm_source = role_source_name(side + String("ForeArm"));
		if (hand_source == StringName() || forearm_source == StringName() || !p_humanoid_map.has(side + String("Shoulder"))) {
			continue;
		}
		Dictionary chain;
		chain["source_hand"] = String(hand_source);
		chain["source_forearm"] = String(forearm_source);
		chain["target_shoulder"] = p_humanoid_map.get(side + String("Shoulder"), "");
		chain["target_arm"] = p_humanoid_map.get(side + String("Arm"), "");
		chain["target_forearm"] = p_humanoid_map.get(side + String("ForeArm"), "");
		chain["target_hand"] = p_humanoid_map.get(side + String("Hand"), "");
		config->arm_chains.append(chain);
	}
	return config;
}

Ref<Animation> HumanoidRetargeter::retarget_clip(Skeleton3D *p_src_skeleton, const Ref<Animation> &p_src_animation,
		Skeleton3D *p_target_skeleton, const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop,
		bool p_match_arm_positions, const Array &p_direction_chains, const Array &p_hip_axis, const Dictionary &p_foot_lock) {
	std::map<String, std::pair<int, int>> bone_tracks; // (rotation track, position track)
	track_name_map(p_src_animation, bone_tracks);

	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(p_src_animation->get_length());
	anim->set_loop_mode(p_force_loop ? Animation::LOOP_LINEAR : p_src_animation->get_loop_mode());

	const Ref<HumanoidBoneMapConfig> &config = p_config;
	const Array map_keys = config->bone_map.keys();
	std::vector<std::pair<String, String>> bone_pairs; // (source name, target name) in the map's order
	for (int i = 0; i < map_keys.size(); i++) {
		bone_pairs.push_back({ str(map_keys[i]), str(config->bone_map[map_keys[i]]) });
	}

	TrackMap out_rot_track;
	for (const std::pair<String, String> &pair : bone_pairs) {
		if (bone_tracks.find(pair.first) == bone_tracks.end() || p_target_skeleton->find_bone(pair.second) < 0 ||
				p_src_skeleton->find_bone(pair.first) < 0) {
			continue;
		}
		const int track = anim->add_track(Animation::TYPE_ROTATION_3D);
		anim->track_set_path(track, NodePath(String(p_target_skeleton->get_name()) + ":" + pair.second));
		out_rot_track[pair.second] = track;
	}
	int out_pos_track = -1;
	const String hips_source_name = String(config->hips_source);
	if (bone_tracks.find(hips_source_name) != bone_tracks.end()) {
		out_pos_track = anim->add_track(Animation::TYPE_POSITION_3D);
		anim->track_set_path(out_pos_track, NodePath(String(p_target_skeleton->get_name()) + ":" + String(config->hips_target)));
	}

	const int source_hips = p_src_skeleton->find_bone(hips_source_name);
	const int target_hips = p_target_skeleton->find_bone(String(config->hips_target));
	double position_scale = 1.0;
	if (source_hips >= 0 && target_hips >= 0) {
		const double source_height = p_src_skeleton->get_bone_global_rest(source_hips).origin.length();
		const double target_height = p_target_skeleton->get_bone_global_rest(target_hips).origin.length();
		if (source_height > 0.0001) {
			position_scale = target_height / source_height;
		}
	}
	const Vector3 source_facing = skeleton_rest_facing(p_src_skeleton, config->hips_source, config->head_source, config->shoulder_l_source, config->shoulder_r_source);
	const Vector3 target_facing = skeleton_rest_facing(p_target_skeleton, config->hips_target, config->head_target, config->shoulder_l_target, config->shoulder_r_target);
	const Basis source_to_target_facing(V_UP, source_facing.signed_angle_to(target_facing, V_UP));
	const double arm_position_scale = skeleton_height(p_target_skeleton, config->hips_target, config->head_target) /
			Math::max(skeleton_height(p_src_skeleton, config->hips_source, config->head_source), 0.0001);
	const bool arm_differs = arm_rest_differs(p_src_skeleton, p_target_skeleton, config);
	const Ref<HumanoidBoneMapConfig> arm_config = arm_differs ? with_source_forearms(p_src_skeleton, config) : config;
	const int sample_count = (int)Math::ceil(p_src_animation->get_length() * RETARGET_SAMPLE_HZ) + 1;
	std::array<Vector3, 2> foot_pins = { Vector3(), Vector3() };
	std::array<bool, 2> foot_pinned = { false, false };
	std::array<double, 2> foot_floor_y = { 0.0, 0.0 };
	const bool has_foot_lock = !p_foot_lock.is_empty();
	if (has_foot_lock) {
		const Array legs = p_foot_lock["legs"];
		for (int side = 0; side < 2; side++) {
			const Array leg = legs[side];
			const int foot_idx = p_target_skeleton->find_bone(str(leg[2]));
			if (foot_idx >= 0) {
				foot_floor_y[side] = p_target_skeleton->get_bone_global_rest(foot_idx).origin.y;
			}
		}
	}
	for (int i = 0; i < sample_count; i++) {
		const double time = Math::min(i / RETARGET_SAMPLE_HZ, (double)p_src_animation->get_length());

		for (const std::pair<String, String> &pair : bone_pairs) {
			const int src_idx = p_src_skeleton->find_bone(pair.first);
			const std::map<String, std::pair<int, int>>::const_iterator bt = bone_tracks.find(pair.first);
			if (src_idx < 0 || bt == bone_tracks.end()) {
				continue;
			}
			Quaternion local_rot = p_src_skeleton->get_bone_rest(src_idx).basis.get_rotation_quaternion();
			if (bt->second.first >= 0) {
				local_rot = p_src_animation->rotation_track_interpolate(bt->second.first, time);
			}
			p_src_skeleton->set_bone_pose_rotation(src_idx, local_rot);
			if (bt->second.second >= 0) {
				p_src_skeleton->set_bone_pose_position(src_idx, p_src_animation->position_track_interpolate(bt->second.second, time));
			}
		}

		GlobalMap target_global;
		for (const std::pair<String, String> &pair : bone_pairs) {
			const int target_idx = p_target_skeleton->find_bone(pair.second);
			const int src_idx = p_src_skeleton->find_bone(pair.first);
			if (target_idx < 0 || src_idx < 0 || bone_tracks.find(pair.first) == bone_tracks.end()) {
				continue;
			}
			Transform3D local = humanoid_retarget_local_pose(p_src_skeleton, src_idx, p_target_skeleton, target_idx, position_scale);
			local.basis = Basis(local.basis.get_rotation_quaternion());
			const int parent_idx = p_target_skeleton->get_bone_parent(target_idx);
			Transform3D parent_global;
			if (parent_idx >= 0) {
				const GlobalMap::const_iterator pg = target_global.find(parent_idx);
				parent_global = pg != target_global.end() ? pg->second : p_target_skeleton->get_bone_global_rest(parent_idx);
			}
			target_global[target_idx] = parent_global * local;
			p_target_skeleton->set_bone_pose_rotation(target_idx, local.basis.get_rotation_quaternion());
			p_target_skeleton->set_bone_pose_position(target_idx, local.origin);
			const TrackMap::const_iterator ot = out_rot_track.find(pair.second);
			if (ot != out_rot_track.end()) {
				anim->track_insert_key(ot->second, time, local.basis.get_rotation_quaternion());
			}
			if (pair.second == String(config->hips_target) && out_pos_track >= 0) {
				anim->track_insert_key(out_pos_track, time, local.origin);
			}
		}
		if (p_match_arm_positions || arm_differs) {
			match_arm_skeleton_positions(anim, p_src_skeleton, p_target_skeleton, target_global, out_rot_track,
					source_to_target_facing, arm_position_scale, arm_config);
		}
		if (arm_differs) {
			retarget_fingers(anim, p_src_skeleton, p_target_skeleton, arm_config, out_rot_track);
		}
		Basis frame_turn = source_to_target_facing;
		if (p_hip_axis.size() == 4) {
			const int sl = p_src_skeleton->find_bone(str(p_hip_axis[0]));
			const int sr = p_src_skeleton->find_bone(str(p_hip_axis[1]));
			const int tl = p_target_skeleton->find_bone(str(p_hip_axis[2]));
			const int tr = p_target_skeleton->find_bone(str(p_hip_axis[3]));
			if (sl >= 0 && sr >= 0 && tl >= 0 && tr >= 0) {
				const Vector3 src_axis = manual_global_pose(p_src_skeleton, sr).origin - manual_global_pose(p_src_skeleton, sl).origin;
				const Vector3 dst_axis = manual_global_pose(p_target_skeleton, tr).origin - manual_global_pose(p_target_skeleton, tl).origin;
				frame_turn = Basis(V_UP, Vector3(src_axis.x, 0.0, src_axis.z).signed_angle_to(Vector3(dst_axis.x, 0.0, dst_axis.z), V_UP));
				if (out_pos_track >= 0) {
					const int key = anim->track_get_key_count(out_pos_track) - 1;
					const Vector3 rest_origin = p_target_skeleton->get_bone_rest(target_hips).origin;
					const Vector3 moved = (Vector3)anim->track_get_key_value(out_pos_track, key) - rest_origin;
					const Vector3 turned = frame_turn.xform(Vector3(moved.x, 0.0, moved.z));
					anim->track_set_key_value(out_pos_track, key, rest_origin + Vector3(turned.x, moved.y, turned.z));
				}
			}
		}
		for (int c = 0; c < p_direction_chains.size(); c++) {
			const Array chain = p_direction_chains[c];
			const String first = str(chain[0]);
			if (first == "limit_swing") {
				const int joint = p_target_skeleton->find_bone(str(chain[1]));
				const int child = p_target_skeleton->find_bone(str(chain[2]));
				if (joint >= 0 && child >= 0) {
					const Vector3 axis = (manual_global_pose(p_target_skeleton, child).origin - manual_global_pose(p_target_skeleton, joint).origin).normalized();
					const Vector3 limited = limit_from_rest(p_target_skeleton, joint, child, axis, Math::deg_to_rad((double)chain[3]));
					if (!limited.is_equal_approx(axis)) {
						aim_bone_at_direction(anim, p_target_skeleton, target_global, out_rot_track, joint, limited, child);
					}
				}
				continue;
			}
			if (first == "twist") {
				twist_bone_to_axis(anim, p_src_skeleton, p_target_skeleton, target_global, out_rot_track, chain, frame_turn);
				continue;
			}
			const int from_idx = p_src_skeleton->find_bone(first);
			const int to_idx = p_src_skeleton->find_bone(str(chain[1]));
			const int bone_idx = p_target_skeleton->find_bone(str(chain[2]));
			if (from_idx < 0 || to_idx < 0 || bone_idx < 0) {
				continue;
			}
			const Vector3 direction = (manual_global_pose(p_src_skeleton, to_idx).origin - manual_global_pose(p_src_skeleton, from_idx).origin).normalized();
			int child_idx = -1;
			if (chain.size() > 3) {
				child_idx = p_target_skeleton->find_bone(str(chain[3]));
			}
			aim_bone_at_direction(anim, p_target_skeleton, target_global, out_rot_track, bone_idx, frame_turn.xform(direction), child_idx);
		}
		if (has_foot_lock) {
			lock_planted_feet(anim, p_target_skeleton, target_global, out_rot_track, p_foot_lock, time, foot_pins, foot_pinned, foot_floor_y);
		}
	}
	return anim;
}

Ref<Animation> HumanoidRetargeter::retarget_additive_clip(Skeleton3D *p_src_skeleton, const Ref<Animation> &p_src_animation,
		Skeleton3D *p_target_skeleton, const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop) {
	std::map<String, int> bone_tracks;
	for (int t = 0; t < p_src_animation->get_track_count(); t++) {
		if (p_src_animation->track_get_type(t) != Animation::TYPE_ROTATION_3D) {
			continue;
		}
		const NodePath path = p_src_animation->track_get_path(t);
		if (path.get_subname_count() == 0) {
			continue;
		}
		bone_tracks[String(path.get_subname(0))] = t;
	}
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(p_src_animation->get_length());
	anim->set_loop_mode(p_force_loop ? Animation::LOOP_LINEAR : p_src_animation->get_loop_mode());

	const double ROTATION_STATIC_THRESHOLD_DEG = 1.0;
	const Array map_keys = p_config->bone_map.keys();
	std::vector<std::pair<String, String>> bone_pairs;
	for (int i = 0; i < map_keys.size(); i++) {
		bone_pairs.push_back({ str(map_keys[i]), str(p_config->bone_map[map_keys[i]]) });
	}
	TrackMap out_rot_track;
	for (const std::pair<String, String> &pair : bone_pairs) {
		const std::map<String, int>::const_iterator bt = bone_tracks.find(pair.first);
		if (bt == bone_tracks.end() || p_target_skeleton->find_bone(pair.second) < 0 || p_src_skeleton->find_bone(pair.first) < 0) {
			continue;
		}
		const int src_idx = p_src_skeleton->find_bone(pair.first);
		const Quaternion src_rest_rot = p_src_skeleton->get_bone_rest(src_idx).basis.get_rotation_quaternion();
		bool has_real_motion = false;
		const int probe_count = (int)Math::ceil(p_src_animation->get_length() * RETARGET_SAMPLE_HZ) + 1;
		for (int p = 0; p < probe_count; p++) {
			const double probe_time = Math::min(p / RETARGET_SAMPLE_HZ, (double)p_src_animation->get_length());
			const Quaternion probe_rot = p_src_animation->rotation_track_interpolate(bt->second, probe_time);
			if (Math::rad_to_deg((double)(src_rest_rot.inverse() * probe_rot).get_angle()) > ROTATION_STATIC_THRESHOLD_DEG) {
				has_real_motion = true;
				break;
			}
		}
		if (!has_real_motion) {
			continue;
		}
		const int track = anim->add_track(Animation::TYPE_ROTATION_3D);
		anim->track_set_path(track, NodePath(String(p_target_skeleton->get_name()) + ":" + pair.second));
		out_rot_track[pair.second] = track;
	}

	const int sample_count = (int)Math::ceil(p_src_animation->get_length() * RETARGET_SAMPLE_HZ) + 1;
	for (int i = 0; i < sample_count; i++) {
		const double time = Math::min(i / RETARGET_SAMPLE_HZ, (double)p_src_animation->get_length());
		for (const std::pair<String, String> &pair : bone_pairs) {
			const TrackMap::const_iterator ot = out_rot_track.find(pair.second);
			if (ot == out_rot_track.end()) {
				continue;
			}
			const int src_idx = p_src_skeleton->find_bone(pair.first);
			const int target_idx = p_target_skeleton->find_bone(pair.second);
			const Quaternion src_rest_rot = p_src_skeleton->get_bone_rest(src_idx).basis.get_rotation_quaternion();
			const Quaternion src_pose_rot = p_src_animation->rotation_track_interpolate(bone_tracks[pair.first], time);
			const Basis delta_basis(src_rest_rot.inverse() * src_pose_rot);

			const int src_parent = p_src_skeleton->get_bone_parent(src_idx);
			const int target_parent = p_target_skeleton->get_bone_parent(target_idx);
			const Basis src_parent_rest_basis = src_parent < 0 ? Basis() : p_src_skeleton->get_bone_global_rest(src_parent).basis;
			const Basis target_parent_rest_basis = target_parent < 0 ? Basis() : p_target_skeleton->get_bone_global_rest(target_parent).basis;
			const Basis src_rest_basis = p_src_skeleton->get_bone_rest(src_idx).basis;
			const Basis target_rest_basis = p_target_skeleton->get_bone_rest(target_idx).basis;
			const Basis pre_basis = target_parent_rest_basis.inverse() * src_parent_rest_basis;
			const Basis post_basis = src_rest_basis.inverse() * src_parent_rest_basis.inverse() * target_parent_rest_basis * target_rest_basis;
			const Quaternion target_delta = (pre_basis * delta_basis * post_basis).get_rotation_quaternion();
			anim->track_insert_key(ot->second, time, target_delta);
		}
	}
	return anim;
}

void HumanoidRetargeter::smooth_idle_leg_loop(const Ref<Animation> &p_animation, const Dictionary &p_target_humanoid_map, double p_blend_time) {
	std::map<String, bool> selected;
	const char *roles[6] = { "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot" };
	for (int i = 0; i < 6; i++) {
		selected[str(p_target_humanoid_map.get(String(roles[i]), String(roles[i])))] = true;
	}
	for (int track = 0; track < p_animation->get_track_count(); track++) {
		if (p_animation->track_get_type(track) != Animation::TYPE_ROTATION_3D) {
			continue;
		}
		const NodePath path = p_animation->track_get_path(track);
		if (path.get_subname_count() == 0 || selected.find(String(path.get_subname(0))) == selected.end()) {
			continue;
		}
		const int key_count = p_animation->track_get_key_count(track);
		if (key_count < 2) {
			continue;
		}
		const Quaternion end_rotation = p_animation->track_get_key_value(track, key_count - 1);
		for (int key = 0; key < key_count; key++) {
			const double key_time = p_animation->track_get_key_time(track, key);
			if (key_time > p_blend_time) {
				break;
			}
			const Quaternion authored = p_animation->track_get_key_value(track, key);
			const double linear_weight = Math::clamp(key_time / p_blend_time, 0.0, 1.0);
			const double weight = Math::smoothstep(0.0, 1.0, linear_weight);
			p_animation->track_set_key_value(track, key, end_rotation.slerp(authored, weight));
		}
	}
}

void HumanoidRetargeter::make_clip_in_place(const Ref<Animation> &p_animation) {
	for (int track_index = 0; track_index < p_animation->get_track_count(); track_index++) {
		if (p_animation->track_get_type(track_index) != Animation::TYPE_POSITION_3D) {
			continue;
		}
		const int key_count = p_animation->track_get_key_count(track_index);
		if (key_count < 2 || p_animation->get_length() <= 0.0) {
			return;
		}
		const Vector3 first = p_animation->track_get_key_value(track_index, 0);
		const Vector3 last = p_animation->track_get_key_value(track_index, key_count - 1);
		const Vector3 travel(last.x - first.x, 0.0, last.z - first.z);
		for (int key_index = 0; key_index < key_count; key_index++) {
			const double progress = p_animation->track_get_key_time(track_index, key_index) / p_animation->get_length();
			const Vector3 value = p_animation->track_get_key_value(track_index, key_index);
			p_animation->track_set_key_value(track_index, key_index, value - travel * progress);
		}
		return;
	}
}

void HumanoidRetargeter::align_clip_facing(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton) {
	const NodePath hips_path = position_track_path(p_animation);
	const int track = rotation_track_for_path(p_animation, hips_path);
	const int reference_track = rotation_track_for_path(p_reference, position_track_path(p_reference));
	if (track < 0 || reference_track < 0) {
		return;
	}
	const int hips_idx = p_target_skeleton->find_bone(String(hips_path.get_subname(0)));
	if (hips_idx < 0) {
		return;
	}
	Basis parent_basis;
	const int parent_idx = p_target_skeleton->get_bone_parent(hips_idx);
	if (parent_idx >= 0) {
		parent_basis = p_target_skeleton->get_bone_global_rest(parent_idx).basis;
	}
	const Quaternion first = p_animation->track_get_key_value(track, 0);
	const Quaternion reference_first = p_reference->track_get_key_value(reference_track, 0);
	const int facing_axis = best_horizontal_axis(parent_basis * Basis(reference_first));
	Vector3 from = (parent_basis * Basis(first)).get_column(facing_axis);
	Vector3 to = (parent_basis * Basis(reference_first)).get_column(facing_axis);
	from.y = 0.0;
	to.y = 0.0;
	if (from.length_squared() < 0.000001 || to.length_squared() < 0.000001) {
		return;
	}
	const Basis correction_world(V_UP, from.normalized().signed_angle_to(to.normalized(), V_UP));
	const Basis correction_local = parent_basis.inverse() * correction_world * parent_basis;
	for (int key = 0; key < p_animation->track_get_key_count(track); key++) {
		const Quaternion rotation = p_animation->track_get_key_value(track, key);
		p_animation->track_set_key_value(track, key, (correction_local * Basis(rotation)).get_rotation_quaternion());
	}
}

double HumanoidRetargeter::horizontal_facing_delta(const Ref<Animation> &p_animation, const Ref<Animation> &p_reference, Skeleton3D *p_target_skeleton) {
	const double inf = std::numeric_limits<double>::infinity();
	const NodePath hips_path = position_track_path(p_animation);
	const int track = rotation_track_for_path(p_animation, hips_path);
	const int reference_track = rotation_track_for_path(p_reference, position_track_path(p_reference));
	if (track < 0 || reference_track < 0) {
		return inf;
	}
	const int hips_idx = p_target_skeleton->find_bone(String(hips_path.get_subname(0)));
	if (hips_idx < 0) {
		return inf;
	}
	Basis parent_basis;
	const int parent_idx = p_target_skeleton->get_bone_parent(hips_idx);
	if (parent_idx >= 0) {
		parent_basis = p_target_skeleton->get_bone_global_rest(parent_idx).basis;
	}
	const Basis basis = parent_basis * Basis((Quaternion)p_animation->track_get_key_value(track, 0));
	const Basis reference_basis = parent_basis * Basis((Quaternion)p_reference->track_get_key_value(reference_track, 0));
	const int axis = best_horizontal_axis(reference_basis);
	Vector3 from = basis.get_column(axis);
	Vector3 to = reference_basis.get_column(axis);
	from.y = 0.0;
	to.y = 0.0;
	if (from.length_squared() < 0.000001 || to.length_squared() < 0.000001) {
		return inf;
	}
	return Math::abs(from.normalized().signed_angle_to(to.normalized(), V_UP));
}

Dictionary HumanoidRetargeter::_solve_two_bone_ik(const Vector3 &p_shoulder, double p_upper_len, double p_lower_len, const Vector3 &p_target, const Vector3 &p_pole) {
	const TwoBone solved = solve_two_bone_ik(p_shoulder, p_upper_len, p_lower_len, p_target, p_pole);
	Dictionary result;
	result["elbow"] = solved.elbow;
	result["wrist"] = solved.wrist;
	return result;
}

Basis HumanoidRetargeter::_swing_between(const Vector3 &p_from, const Vector3 &p_to) {
	return swing_between(p_from, p_to);
}

// ---------------------------------------------------------------------------------------------------------
// UniversalAnimationPools

namespace {

const char *ACTION_PACK_SOURCE_PREFIX = "mixamorig_";
const char *ACTION_PACK_SOURCE_ANIM_NAME = "mixamo_com";
const char *ACTION_PACK_SOURCE_MODEL_PATH = "res://assets/models/action_adventure_pack/idle.fbx";
const char *ACTION_PACK_DEATH_CLIP = "res://assets/models/action_adventure_pack/hard landing.fbx";
const char *ACTION_PACK_LIBRARY = "pack";
const char *ACTION_PACK_GROUP = "Action Adventure Pack";
const char *HBM_SOURCE_MODEL_PATH = "res://assets/models/human_basic_motions/HumanM_Model.fbx";
const char *HBM_LIBRARY = "hbm";
const char *HBM_GROUP = "Human Basic Motions FREE";

struct NamedClip {
	const char *name;
	const char *path;
	const char *animation; // (only the Human Basic Motions clips name the animation inside the file)
};

const NamedClip ACTION_PACK_CLIPS[3] = {
	{ "pack_idle", "res://assets/models/action_adventure_pack/idle.fbx", nullptr },
	{ "pack_walking", "res://assets/models/action_adventure_pack/walking.fbx", nullptr },
	{ "pack_running", "res://assets/models/action_adventure_pack/running.fbx", nullptr },
};
const NamedClip HBM_CLIPS[3] = {
	{ "hbm_idle", "res://assets/models/human_basic_motions/HumanM@Idle01.fbx", "HumanM_Idle01" },
	{ "hbm_walk", "res://assets/models/human_basic_motions/HumanM@Walk01_Forward.fbx", "HumanM_Walk01_Forward" },
	{ "hbm_run", "res://assets/models/human_basic_motions/HumanM@Run01_Forward.fbx", "HumanM_Run01_Forward" },
};

const char *BONE_SUFFIXES[6] = { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head" };
const char *SIDED_SUFFIXES[28] = {
	"Shoulder", "Arm", "ForeArm", "Hand",
	"HandThumb1", "HandThumb2", "HandThumb3", "HandThumb4",
	"HandIndex1", "HandIndex2", "HandIndex3", "HandIndex4",
	"HandMiddle1", "HandMiddle2", "HandMiddle3", "HandMiddle4",
	"HandRing1", "HandRing2", "HandRing3", "HandRing4",
	"HandPinky1", "HandPinky2", "HandPinky3", "HandPinky4",
	"UpLeg", "Leg", "Foot", "ToeBase"
};

Dictionary target_map_from_prefix(const String &p_prefix) {
	Dictionary target_map;
	for (int i = 0; i < 6; i++) {
		target_map[String(BONE_SUFFIXES[i])] = p_prefix + String(BONE_SUFFIXES[i]);
	}
	const char *sides[2] = { "Left", "Right" };
	for (int s = 0; s < 2; s++) {
		for (int i = 0; i < 28; i++) {
			target_map[String(sides[s]) + String(SIDED_SUFFIXES[i])] = p_prefix + String(sides[s]) + String(SIDED_SUFFIXES[i]);
		}
	}
	return target_map;
}

Node *instantiate_scene(const String &p_path) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	return scene.is_valid() ? scene->instantiate() : nullptr;
}

Ref<Animation> retarget_action_pack_clip(const String &p_path, Skeleton3D *p_source_skeleton, Skeleton3D *p_target_skeleton,
		const Ref<HumanoidBoneMapConfig> &p_config, bool p_force_loop) {
	Node *clip_root = instantiate_scene(p_path);
	if (clip_root == nullptr) {
		return Ref<Animation>();
	}
	AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
	if (clip_ap == nullptr || !clip_ap->has_animation(ACTION_PACK_SOURCE_ANIM_NAME)) {
		memdelete(clip_root);
		return Ref<Animation>();
	}
	const Ref<Animation> src_animation = clip_ap->get_animation(ACTION_PACK_SOURCE_ANIM_NAME);
	Ref<Animation> anim = HumanoidRetargeter::retarget_clip(p_source_skeleton, src_animation, p_target_skeleton, p_config, p_force_loop);
	memdelete(clip_root);
	return anim;
}

Ref<HumanoidBoneMapConfig> hbm_to_target_map_config(const Dictionary &p_target_map) {
	const Ref<HumanoidBoneMapConfig> config = HumanoidRigMap::mixamo_bone_map_config(String(""));
	Dictionary remapped;
	const Array keys = config->bone_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String canonical = str(config->bone_map[keys[i]]);
		if (p_target_map.has(canonical) && !str(p_target_map[canonical]).is_empty()) {
			remapped[keys[i]] = sn(p_target_map[canonical]);
		}
	}
	config->bone_map = remapped;
	config->hips_target = sn(p_target_map.get("Hips", ""));
	config->head_target = sn(p_target_map.get("Head", ""));
	config->shoulder_l_target = sn(p_target_map.get("LeftShoulder", ""));
	config->shoulder_r_target = sn(p_target_map.get("RightShoulder", ""));
	for (int i = 0; i < config->arm_chains.size(); i++) {
		Dictionary chain = config->arm_chains[i];
		const char *chain_keys[4] = { "target_shoulder", "target_arm", "target_forearm", "target_hand" };
		for (int k = 0; k < 4; k++) {
			const String canonical = str(chain[chain_keys[k]]);
			chain[chain_keys[k]] = p_target_map.get(canonical, "");
		}
	}
	return config;
}

} // namespace

void UniversalAnimationPools::_bind_methods() {
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("groups"), &UniversalAnimationPools::groups);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("try_play", "anim_player", "anim_name", "blend_time"), &UniversalAnimationPools::try_play);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_action_pack_library", "target_skeleton", "target_anim_player", "target_bone_prefix"), &UniversalAnimationPools::build_action_pack_library);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_action_pack_library_mapped", "target_skeleton", "target_anim_player", "target_map"), &UniversalAnimationPools::build_action_pack_library_mapped);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("mixamo_family_bone_map_config", "source_bone_prefix", "target_bone_prefix"), &UniversalAnimationPools::mixamo_family_bone_map_config);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("mixamo_to_target_map_config", "source_bone_prefix", "target_map"), &UniversalAnimationPools::mixamo_to_target_map_config);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("find_primary_animation", "anim_player"), &UniversalAnimationPools::find_primary_animation);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_human_basic_motions_library", "target_skeleton", "target_anim_player", "target_bone_prefix"), &UniversalAnimationPools::build_human_basic_motions_library);
	ClassDB::bind_static_method("UniversalAnimationPools", D_METHOD("build_human_basic_motions_library_mapped", "target_skeleton", "target_anim_player", "target_map"), &UniversalAnimationPools::build_human_basic_motions_library_mapped);
}

Dictionary UniversalAnimationPools::groups() {
	Array pack_clips = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (int i = 0; i < 3; i++) {
		pack_clips.append(StringName(ACTION_PACK_CLIPS[i].name));
	}
	pack_clips.append(StringName("pack_death"));
	Array hbm_clips = Array(Array(), Variant::STRING_NAME, StringName(), Variant());
	for (int i = 0; i < 3; i++) {
		hbm_clips.append(StringName(HBM_CLIPS[i].name));
	}
	Dictionary result;
	result[StringName(ACTION_PACK_GROUP)] = pack_clips;
	result[StringName(HBM_GROUP)] = hbm_clips;
	return result;
}

bool UniversalAnimationPools::try_play(AnimationPlayer *p_player, const StringName &p_name, double p_blend_time) {
	const char *libraries[2] = { ACTION_PACK_LIBRARY, HBM_LIBRARY };
	for (int i = 0; i < 2; i++) {
		const StringName path = StringName(String(libraries[i]) + "/" + String(p_name));
		if (p_player->has_animation(path)) {
			p_player->play(path, p_blend_time);
			return true;
		}
	}
	return false;
}

void UniversalAnimationPools::build_action_pack_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix) {
	build_action_pack_library_mapped(p_target_skeleton, p_player, target_map_from_prefix(p_prefix));
}

void UniversalAnimationPools::build_action_pack_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map) {
	Node *source_root = instantiate_scene(ACTION_PACK_SOURCE_MODEL_PATH);
	if (source_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source_root->get_node_or_null(NodePath("Skeleton3D")));
	if (source_skeleton == nullptr) {
		memdelete(source_root);
		return;
	}
	const Ref<HumanoidBoneMapConfig> config = mixamo_to_target_map_config(ACTION_PACK_SOURCE_PREFIX, p_target_map);
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	for (int i = 0; i < 3; i++) {
		const Ref<Animation> anim = retarget_action_pack_clip(ACTION_PACK_CLIPS[i].path, source_skeleton, p_target_skeleton, config, true);
		if (anim.is_valid()) {
			lib->add_animation(StringName(ACTION_PACK_CLIPS[i].name), anim);
		}
	}
	const Ref<Animation> death_anim = retarget_action_pack_clip(ACTION_PACK_DEATH_CLIP, source_skeleton, p_target_skeleton, config, false);
	if (death_anim.is_valid()) {
		lib->add_animation(StringName("pack_death"), death_anim);
	}
	memdelete(source_root);
	p_player->add_animation_library(StringName(ACTION_PACK_LIBRARY), lib);
}

Ref<HumanoidBoneMapConfig> UniversalAnimationPools::mixamo_family_bone_map_config(const String &p_source_prefix, const String &p_target_prefix) {
	return mixamo_to_target_map_config(p_source_prefix, target_map_from_prefix(p_target_prefix));
}

Ref<HumanoidBoneMapConfig> UniversalAnimationPools::mixamo_to_target_map_config(const String &p_source_prefix, const Dictionary &p_target_map) {
	Ref<HumanoidBoneMapConfig> config;
	config.instantiate();
	config->hips_source = StringName(p_source_prefix + String("Hips"));
	config->hips_target = sn(p_target_map.get("Hips", ""));
	config->head_source = StringName(p_source_prefix + String("Head"));
	config->head_target = sn(p_target_map.get("Head", ""));
	config->shoulder_l_source = StringName(p_source_prefix + String("LeftShoulder"));
	config->shoulder_l_target = sn(p_target_map.get("LeftShoulder", ""));
	config->shoulder_r_source = StringName(p_source_prefix + String("RightShoulder"));
	config->shoulder_r_target = sn(p_target_map.get("RightShoulder", ""));
	const char *sides[2] = { "Left", "Right" };
	Array chains;
	for (int s = 0; s < 2; s++) {
		const String side = sides[s];
		Dictionary chain;
		chain["source_hand"] = p_source_prefix + side + String("Hand");
		chain["target_shoulder"] = p_target_map.get(side + String("Shoulder"), "");
		chain["target_arm"] = p_target_map.get(side + String("Arm"), "");
		chain["target_forearm"] = p_target_map.get(side + String("ForeArm"), "");
		chain["target_hand"] = p_target_map.get(side + String("Hand"), "");
		chains.append(chain);
	}
	config->arm_chains = chains;
	Dictionary bone_map;
	for (int i = 0; i < 6; i++) {
		const String suffix = BONE_SUFFIXES[i];
		if (p_target_map.has(suffix) && !str(p_target_map[suffix]).is_empty()) {
			bone_map[StringName(p_source_prefix + suffix)] = sn(p_target_map[suffix]);
		}
	}
	for (int s = 0; s < 2; s++) {
		for (int i = 0; i < 28; i++) {
			const String role = String(sides[s]) + String(SIDED_SUFFIXES[i]);
			if (p_target_map.has(role) && !str(p_target_map[role]).is_empty()) {
				bone_map[StringName(p_source_prefix + role)] = sn(p_target_map[role]);
			}
		}
	}
	config->bone_map = bone_map;
	return config;
}

Ref<Animation> UniversalAnimationPools::find_primary_animation(AnimationPlayer *p_player) {
	if (p_player->has_animation(ACTION_PACK_SOURCE_ANIM_NAME)) {
		return p_player->get_animation(ACTION_PACK_SOURCE_ANIM_NAME);
	}
	const TypedArray<StringName> lib_names = p_player->get_animation_library_list();
	for (int i = 0; i < lib_names.size(); i++) {
		const Ref<AnimationLibrary> lib = p_player->get_animation_library(lib_names[i]);
		const TypedArray<StringName> clip_names = lib->get_animation_list();
		if (!clip_names.is_empty()) {
			return lib->get_animation(clip_names[0]);
		}
	}
	return Ref<Animation>();
}

void UniversalAnimationPools::build_human_basic_motions_library(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const String &p_prefix) {
	build_human_basic_motions_library_mapped(p_target_skeleton, p_player, target_map_from_prefix(p_prefix));
}

void UniversalAnimationPools::build_human_basic_motions_library_mapped(Skeleton3D *p_target_skeleton, AnimationPlayer *p_player, const Dictionary &p_target_map) {
	Node *source_root = instantiate_scene(HBM_SOURCE_MODEL_PATH);
	if (source_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(source_root->get_node_or_null(NodePath("Skeleton3D")));
	if (source_skeleton == nullptr) {
		memdelete(source_root);
		return;
	}
	const Ref<HumanoidBoneMapConfig> config = hbm_to_target_map_config(p_target_map);
	Ref<AnimationLibrary> lib;
	lib.instantiate();
	for (int i = 0; i < 3; i++) {
		Node *clip_root = instantiate_scene(HBM_CLIPS[i].path);
		if (clip_root == nullptr) {
			continue;
		}
		AnimationPlayer *clip_ap = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
		Ref<Animation> src_animation;
		if (clip_ap != nullptr) {
			const TypedArray<StringName> lib_names = clip_ap->get_animation_library_list();
			for (int l = 0; l < lib_names.size(); l++) {
				const Ref<AnimationLibrary> candidate = clip_ap->get_animation_library(lib_names[l]);
				if (candidate->has_animation(StringName(HBM_CLIPS[i].animation))) {
					src_animation = candidate->get_animation(StringName(HBM_CLIPS[i].animation));
					break;
				}
			}
		}
		if (src_animation.is_valid()) {
			lib->add_animation(StringName(HBM_CLIPS[i].name),
					HumanoidRetargeter::retarget_clip(source_skeleton, src_animation, p_target_skeleton, config, true));
		}
		memdelete(clip_root);
	}
	memdelete(source_root);
	p_player->add_animation_library(StringName(HBM_LIBRARY), lib);
}

// ---------------------------------------------------------------------------------------------------------
// PlayerDirectionalLocomotionLibrary

namespace {

const char *ACTION_PACK_REFERENCE_PATH = "res://assets/models/action_adventure_pack/idle.fbx";

const NamedClip CROUCH_CLIPS[2] = {
	{ "unarmed_crouch_left", "res://assets/models/action_adventure_pack/crouched sneaking left.fbx", nullptr },
	{ "unarmed_crouch_right", "res://assets/models/action_adventure_pack/crouched sneaking right.fbx", nullptr },
};
// The pack's turns in place (one shot, not looping): added for the turn-in-place work.
const NamedClip TURN_CLIPS[2] = {
	{ "unarmed_turn_left", "res://assets/models/action_adventure_pack/left turn.fbx", nullptr },
	{ "unarmed_turn_right", "res://assets/models/action_adventure_pack/right turn.fbx", nullptr },
};
// The pack's stop from a run (one shot): played when a sprint is released.
const NamedClip STOP_CLIPS[1] = {
	{ "unarmed_run_stop", "res://assets/models/action_adventure_pack/run to stop.fbx", nullptr },
};
const NamedClip STAND_CLIPS[2] = {
	{ "unarmed_walk_left", "res://assets/models/imported_animations/left_strafe_walking.fbx", nullptr },
	{ "unarmed_walk_right", "res://assets/models/imported_animations/right_strafe_walking.fbx", nullptr },
};

Quaternion sample_rotation_track(const Ref<Animation> &p_anim, int p_track, double p_time) {
	const int keys = p_anim->track_get_key_count(p_track);
	if (keys == 0) {
		return Quaternion();
	}
	if (keys == 1) {
		return p_anim->track_get_key_value(p_track, 0);
	}
	for (int i = 0; i < keys - 1; i++) {
		const double t0 = p_anim->track_get_key_time(p_track, i);
		const double t1 = p_anim->track_get_key_time(p_track, i + 1);
		if (p_time >= t0 && p_time <= t1) {
			const double factor = t1 > t0 ? (p_time - t0) / (t1 - t0) : 0.0;
			const Quaternion q0 = p_anim->track_get_key_value(p_track, i);
			const Quaternion q1 = p_anim->track_get_key_value(p_track, i + 1);
			return q0.slerp(q1, factor).normalized();
		}
	}
	return p_anim->track_get_key_value(p_track, keys - 1);
}

Vector3 sample_position_track(const Ref<Animation> &p_anim, int p_track, double p_time) {
	const int keys = p_anim->track_get_key_count(p_track);
	if (keys == 0) {
		return Vector3();
	}
	if (keys == 1) {
		return p_anim->track_get_key_value(p_track, 0);
	}
	for (int i = 0; i < keys - 1; i++) {
		const double t0 = p_anim->track_get_key_time(p_track, i);
		const double t1 = p_anim->track_get_key_time(p_track, i + 1);
		if (p_time >= t0 && p_time <= t1) {
			const double factor = t1 > t0 ? (p_time - t0) / (t1 - t0) : 0.0;
			const Vector3 p0 = p_anim->track_get_key_value(p_track, i);
			const Vector3 p1 = p_anim->track_get_key_value(p_track, i + 1);
			return p0.lerp(p1, factor);
		}
	}
	return p_anim->track_get_key_value(p_track, keys - 1);
}

Ref<Animation> blend_animations(const Ref<Animation> &p_a, const Ref<Animation> &p_b, double p_weight_b) {
	Ref<Animation> blended;
	blended.instantiate();
	const double duration = Math::lerp((double)p_a->get_length(), (double)p_b->get_length(), p_weight_b);
	blended->set_length(duration);
	blended->set_loop_mode(Animation::LOOP_LINEAR);
	const double fps = 30.0;
	const int frame_count = (int)Math::round(duration * fps);

	// (keyed by path, the later track of a path replacing the earlier one, as the script's dictionary did)
	Dictionary tracks_a;
	for (int t = 0; t < p_a->get_track_count(); t++) {
		tracks_a[p_a->track_get_path(t)] = t;
	}
	Dictionary tracks_b;
	for (int t = 0; t < p_b->get_track_count(); t++) {
		tracks_b[p_b->track_get_path(t)] = t;
	}
	const Array paths = tracks_a.keys();
	for (int p = 0; p < paths.size(); p++) {
		const NodePath path = paths[p];
		const int ta = tracks_a[path];
		const Animation::TrackType type = p_a->track_get_type(ta);
		const int tb = tracks_b.get(path, -1);
		const int new_track = blended->add_track(type);
		blended->track_set_path(new_track, path);
		for (int f = 0; f <= frame_count; f++) {
			const double norm_time = (double)f / (double)frame_count;
			const double time_a = norm_time * p_a->get_length();
			const double time_b = norm_time * p_b->get_length();
			const double t_out = norm_time * duration;
			if (type == Animation::TYPE_ROTATION_3D) {
				const Quaternion qa = sample_rotation_track(p_a, ta, time_a);
				const Quaternion qb = tb >= 0 ? sample_rotation_track(p_b, tb, time_b) : qa;
				blended->track_insert_key(new_track, t_out, qa.slerp(qb, p_weight_b).normalized());
			} else if (type == Animation::TYPE_POSITION_3D) {
				const Vector3 pa = sample_position_track(p_a, ta, time_a);
				const Vector3 pb = tb >= 0 ? sample_position_track(p_b, tb, time_b) : pa;
				blended->track_insert_key(new_track, t_out, pa.lerp(pb, p_weight_b));
			}
		}
	}
	return blended;
}

} // namespace

void PlayerDirectionalLocomotionLibrary::_bind_methods() {
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("walk_animation", "movement_input"), &PlayerDirectionalLocomotionLibrary::walk_animation);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("crouch_animation", "movement_input"), &PlayerDirectionalLocomotionLibrary::crouch_animation);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary", D_METHOD("add_directional_crouch_clips", "lib", "target_skeleton", "target_humanoid_map"), &PlayerDirectionalLocomotionLibrary::add_directional_crouch_clips);
	ClassDB::bind_static_method("PlayerDirectionalLocomotionLibrary",
			D_METHOD("_retarget_action_clip", "lib", "gameplay_name", "source_path", "source_skeleton", "target_skeleton", "default_config", "forward_reference", "align_facing", "target_humanoid_map", "is_looping"),
			&PlayerDirectionalLocomotionLibrary::_retarget_action_clip, DEFVAL(true));
}

StringName PlayerDirectionalLocomotionLibrary::walk_animation(const Vector2 &p_input) {
	if (p_input.is_zero_approx()) {
		return StringName("unarmed_walk");
	}
	const Vector2 norm = p_input.normalized();
	if (norm.y < -0.2 || PlayerTempWalkNative::back_diagonal(norm)) {
		return StringName("unarmed_walk");
	}
	if (Math::abs(norm.x) > 0.2) {
		return norm.x < 0.0 ? StringName("unarmed_walk_left") : StringName("unarmed_walk_right");
	}
	return StringName("unarmed_walk");
}

StringName PlayerDirectionalLocomotionLibrary::crouch_animation(const Vector2 &p_input) {
	if (p_input.is_zero_approx()) {
		return StringName("unarmed_crouch_walk");
	}
	const Vector2 norm = p_input.normalized();
	if (Math::abs(norm.x) > Math::abs(norm.y) * 1.5) {
		return norm.x < 0.0 ? StringName("unarmed_crouch_left") : StringName("unarmed_crouch_right");
	}
	return StringName("unarmed_crouch_walk");
}

void PlayerDirectionalLocomotionLibrary::add_directional_crouch_clips(const Ref<AnimationLibrary> &p_lib, Skeleton3D *p_target_skeleton, const Dictionary &p_target_humanoid_map) {
	Node *reference_root = instantiate_scene(ACTION_PACK_REFERENCE_PATH);
	if (reference_root == nullptr) {
		return;
	}
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>(reference_root->find_child("Skeleton3D", true, false));
	const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config("mixamorig_", p_target_humanoid_map);
	const Ref<Animation> forward_crouch = p_lib->get_animation(StringName("unarmed_crouch_walk"));
	const Ref<Animation> forward_walk = p_lib->get_animation(StringName("unarmed_walk"));

	for (const NamedClip &clip : CROUCH_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_crouch, true, p_target_humanoid_map, true);
	}
	for (const NamedClip &clip : STAND_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, true);
	}
	for (const NamedClip &clip : TURN_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, false);
	}
	for (const NamedClip &clip : STOP_CLIPS) {
		_retarget_action_clip(p_lib, StringName(clip.name), clip.path, source_skeleton, p_target_skeleton, config, forward_walk, false, p_target_humanoid_map, false);
	}
	if (p_lib->has_animation(StringName("unarmed_walk")) && p_lib->has_animation(StringName("unarmed_walk_left"))) {
		const Ref<Animation> fwd = p_lib->get_animation(StringName("unarmed_walk"));
		const Ref<Animation> left = p_lib->get_animation(StringName("unarmed_walk_left"));
		const Ref<Animation> right = p_lib->get_animation(StringName("unarmed_walk_right"));
		p_lib->add_animation(StringName("unarmed_walk_fwd_left"), blend_animations(fwd, left, 0.38));
		p_lib->add_animation(StringName("unarmed_walk_fwd_right"), blend_animations(fwd, right, 0.38));
	}
	memdelete(reference_root);
}

void PlayerDirectionalLocomotionLibrary::_retarget_action_clip(const Ref<AnimationLibrary> &p_lib, const StringName &p_gameplay_name,
		const String &p_source_path, Skeleton3D *p_source_skeleton, Skeleton3D *p_target_skeleton,
		const Ref<HumanoidBoneMapConfig> &p_default_config, const Ref<Animation> &p_forward_reference,
		bool p_align_facing, const Dictionary &p_target_humanoid_map, bool p_is_looping) {
	Node *clip_root = instantiate_scene(p_source_path);
	if (clip_root == nullptr) {
		return;
	}
	AnimationPlayer *clip_player = Object::cast_to<AnimationPlayer>(clip_root->find_child("AnimationPlayer", true, false));
	Skeleton3D *clip_skel = Object::cast_to<Skeleton3D>(clip_root->find_child("Skeleton3D", true, false));
	if (clip_skel == nullptr) {
		clip_skel = p_source_skeleton;
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(clip_skel);
	Ref<HumanoidBoneMapConfig> config = p_default_config;
	if (prefix.get_type() != Variant::NIL && str(prefix) != "mixamorig_") {
		config = UniversalAnimationPools::mixamo_to_target_map_config(str(prefix), p_target_humanoid_map);
	}
	if (clip_player != nullptr && !clip_player->get_animation_list().is_empty()) {
		const StringName anim_name = clip_player->has_animation(StringName("mixamo_com")) ? StringName("mixamo_com") : StringName(clip_player->get_animation_list()[0]);
		const Ref<Animation> source = clip_player->get_animation(anim_name);
		const Ref<Animation> animation = HumanoidRetargeter::retarget_clip(clip_skel, source, p_target_skeleton, config, p_is_looping, false);
		animation->set_loop_mode(p_is_looping ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		HumanoidRetargeter::make_clip_in_place(animation);
		if (p_align_facing) {
			HumanoidRetargeter::align_clip_facing(animation, p_forward_reference, p_target_skeleton);
		}
		p_lib->add_animation(p_gameplay_name, animation);
	}
	memdelete(clip_root);
}

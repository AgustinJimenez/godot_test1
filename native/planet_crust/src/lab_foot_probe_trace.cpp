// LabFootProbe: the trace row of one frame (the modifier's correction target, the landed pose, the sole fit) and its JSONL file.

#include "lab_foot_probe_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const char *BODY_ROLES[] = { "Hips", "Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm" };
const char *ROLES[] = { "hip", "knee", "foot", "toe" };
const int COMPACT_INTERVAL = 300;

// JSON has no Vector3: [x, y, z] arrays.
Array v3(const Vector3 &p_value) {
	return Array::make((double)p_value.x, (double)p_value.y, (double)p_value.z);
}

Array q4(const Quaternion &p_value) {
	return Array::make((double)p_value.x, (double)p_value.y, (double)p_value.z, (double)p_value.w);
}

double snap3(double p_value) {
	return Math::snapped(p_value, 0.001);
}

double snap2(double p_value) {
	return Math::snapped(p_value, 0.01);
}

double degrees(double p_radians) {
	return p_radians * (180.0 / Math_PI);
}

Array degrees_of(const Vector3 &p_euler) {
	return Array::make(snap2(degrees(p_euler.x)), snap2(degrees(p_euler.y)), snap2(degrees(p_euler.z)));
}

// Angle of a direction from straight down, swung toward `axis` in the (axis, up) plane: + = toward the axis.
double swing(const Vector3 &p_dir, const Vector3 &p_axis) {
	return snap2(degrees(std::atan2((double)p_dir.dot(p_axis), -(double)p_dir.dot(Vector3(0, 1, 0)))));
}

double length_between(const Dictionary &p_world, const char *p_a, const char *p_b) {
	if (!(p_world.has(p_a) && p_world.has(p_b))) {
		return -1.0;
	}
	return snap3((((Transform3D)p_world[p_a]).origin - ((Transform3D)p_world[p_b]).origin).length());
}

// Knee / hip / ankle angles of one leg against the character's facing: flexion is + when the knee / ankle is FORWARD of the joint above, abduction +
// toward the right. Degrees and metres.
Dictionary leg_angles(const Dictionary &p_pose, const Vector3 &p_forward, const Vector3 &p_right) {
	Dictionary out;
	if (!(p_pose.has("hip") && p_pose.has("knee") && p_pose.has("foot"))) {
		return out;
	}
	const Vector3 hip = ((Transform3D)p_pose["hip"]).origin;
	const Vector3 knee = ((Transform3D)p_pose["knee"]).origin;
	const Vector3 foot = ((Transform3D)p_pose["foot"]).origin;
	const Vector3 thigh = knee - hip;
	const Vector3 shank = foot - knee;
	const double interior = degrees((-thigh).angle_to(shank)); // 180 = straight leg
	out["knee_interior_deg"] = snap2(interior);
	out["knee_flexion_deg"] = snap2(180.0 - interior);
	out["hip_flexion_deg"] = swing(thigh, p_forward);
	out["hip_abduction_deg"] = swing(thigh, p_right);
	out["shank_flexion_deg"] = swing(shank, p_forward);
	out["shank_abduction_deg"] = swing(shank, p_right);
	// how far the knee sits off the straight hip-foot line, and which way
	const Vector3 line = foot - hip;
	const Vector3 off = thigh - line.normalized() * thigh.dot(line.normalized());
	out["knee_offset_m"] = snap3(off.length());
	out["knee_offset_forward_m"] = snap3(off.dot(p_forward));
	out["knee_offset_right_m"] = snap3(off.dot(p_right));
	out["hip_to_foot_m"] = snap3(line.length());
	if (p_pose.has("toe")) {
		const Vector3 sole = ((Transform3D)p_pose["toe"]).origin - foot;
		out["ankle_interior_deg"] = snap2(degrees((-shank).angle_to(sole))); // 90 = foot square to shank
		out["foot_pitch_deg"] = snap2(degrees(std::asin(Math::clamp((double)sole.normalized().y, -1.0, 1.0)))); // + toes UP
		out["foot_yaw_vs_facing_deg"] = snap2(degrees(std::atan2((double)sole.dot(p_right), (double)sole.dot(p_forward))));
	}
	return out;
}
} // namespace

// Everything readable about one leg's pose: per-joint local rotation (and the delta from rest), the angles, segment lengths vs rest, and the same angles
// for the pre-IK ANIMATED pose so the correction can be read as a difference.
Dictionary LabFootProbe::describe_pose(const StringName &p_side, const Vector3 &p_forward) const {
	const Dictionary leg = leg_of(p_side);
	Skeleton3D *skel = skeleton();
	const Transform3D to_world = skel->get_global_transform();
	const Dictionary final_pose = v2->get("final_pose");
	Dictionary world;
	for (const char *role : ROLES) {
		const int bone = (int)leg[role];
		if (bone >= 0 && final_pose.has(bone)) {
			world[role] = final_pose[bone];
		}
	}
	Dictionary animated;
	const Dictionary base = dget("_base", p_side, Dictionary());
	for (int i = 0; i < 3; ++i) {
		if (base.has(ROLES[i])) {
			animated[ROLES[i]] = to_world * (Transform3D)base[ROLES[i]];
		}
	}
	const Vector3 right = p_forward.cross(Vector3(0, 1, 0)).normalized();

	// per joint: rotation relative to its parent (Euler) and how far that is from the rest pose
	Dictionary joints;
	const int parents[4] = { (int)(int64_t)v2->get("_hips_bone"), (int)leg["hip"], (int)leg["knee"], (int)leg["foot"] };
	for (int i = 0; i < 4; ++i) {
		const int bone = (int)leg[ROLES[i]];
		const int parent = parents[i];
		if (!world.has(ROLES[i]) || bone < 0 || parent < 0 || !final_pose.has(parent)) {
			continue;
		}
		const Basis local = ((Transform3D)final_pose[parent]).basis.orthonormalized().inverse() * ((Transform3D)world[ROLES[i]]).basis.orthonormalized();
		const Basis rest = skel->get_bone_rest(bone).basis.orthonormalized();
		const Basis from_rest = rest.inverse() * local;
		Dictionary joint;
		joint["local_euler_deg"] = degrees_of(local.get_euler());
		joint["from_rest_euler_deg"] = degrees_of(from_rest.get_euler());
		joint["from_rest_deg"] = snap2(degrees(from_rest.get_rotation_quaternion().get_angle()));
		joints[ROLES[i]] = joint;
	}

	Dictionary out;
	out["joints"] = joints;
	const Dictionary final_angles = leg_angles(world, p_forward, right);
	const Dictionary animated_angles = leg_angles(animated, p_forward, right);
	out["final"] = final_angles;
	out["animated"] = animated_angles;
	Dictionary segments;
	segments["upper"] = length_between(world, "hip", "knee");
	segments["upper_rest"] = snap3(leg["upper"]);
	segments["lower"] = length_between(world, "knee", "foot");
	segments["lower_rest"] = snap3(leg["lower"]);
	out["segments"] = segments;
	Dictionary delta; // the IK's correction (final - animated), the number to read first
	const Array keys = final_angles.keys();
	for (int i = 0; i < keys.size(); ++i) {
		if (animated_angles.has(keys[i])) {
			delta[keys[i]] = snap2((double)final_angles[keys[i]] - (double)animated_angles[keys[i]]);
		}
	}
	out["ik_delta"] = delta;
	return out;
}

// Animation and heading; travel direction RELATIVE to facing (move_angle_deg 0 fwd, +90 right).
Dictionary LabFootProbe::motion_fields() const {
	Object *body = player->get("body");
	AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
	const Basis basis = player->get_global_transform().basis;
	const Vector3 facing = -basis.get_column(2);
	const Vector3 local_velocity = basis.inverse().xform((Vector3)player->get("velocity"));
	const Vector2 horizontal(local_velocity.x, -local_velocity.z);
	Dictionary out;
	out["animation"] = anim != nullptr ? String(anim->get_current_animation()) : String();
	out["animation_time"] = anim != nullptr ? anim->get_current_animation_position() : 0.0;
	out["facing"] = v3(facing);
	out["facing_yaw_deg"] = degrees(std::atan2(-(double)facing.x, -(double)facing.z));
	out["local_velocity"] = v3(local_velocity);
	out["move_angle_deg"] = horizontal.length() > 0.1 ? Variant(degrees(std::atan2((double)horizontal.x, (double)horizontal.y))) : Variant();
	return out;
}

// Pelvis and spine as published: position, rotation, and the pelvis's height above the root.
Dictionary LabFootProbe::body_fields() const {
	Dictionary out;
	Object *body = player->get("body");
	Skeleton3D *skel = skeleton();
	for (const char *role : BODY_ROLES) {
		const int bone = skel->find_bone(body->call("resolve_bone_name", StringName(role)));
		if (bone < 0) {
			continue;
		}
		const Transform3D pose = pub(bone);
		Dictionary entry;
		entry["position"] = v3(pose.origin);
		entry["rotation_quaternion"] = q4(pose.basis.get_rotation_quaternion());
		out[String(role).to_lower()] = entry;
	}
	const int hips = skel->find_bone(body->call("resolve_bone_name", StringName("Hips")));
	if (hips >= 0) {
		out["hips_local_pose"] = v3(skel->get_bone_pose(hips).origin);
		out["hips_rest"] = v3(skel->get_bone_rest(hips).origin);
		out["hips_global_pose_now"] = v3(skel->get_bone_global_pose(hips).origin);
		const int parent = skel->get_bone_parent(hips);
		out["hips_parent"] = parent >= 0 ? String(skel->get_bone_name(parent)) : String(); // (the parametric human's hips are the root)
	}
	Dictionary modifiers;
	const int children = skel->get_child_count();
	for (int i = 0; i < children; ++i) {
		if (SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>(skel->get_child(i))) {
			modifiers[String(modifier->get_name())] = modifier->is_active();
		}
	}
	out["modifiers_active"] = modifiers;
	if (out.has("hips")) {
		const Array position = ((Dictionary)out["hips"])["position"];
		out["hips_above_root"] = (double)position[1] - (double)player->get_global_position().y;
	}
	return out;
}

Dictionary LabFootProbe::solve_fields(const StringName &p_side) const {
	Dictionary out;
	const Dictionary solve = dget("debug_solve", p_side, Dictionary());
	const Array keys = solve.keys();
	for (int i = 0; i < keys.size(); ++i) {
		const Variant value = solve[keys[i]];
		out[keys[i]] = value.get_type() == Variant::VECTOR3 ? Variant(v3(value)) : value;
	}
	return out;
}

// Interactive runs: one line per clip / float episode (when it starts), not one per frame.
void LabFootProbe::report_tip_event(const StringName &p_side, const Dictionary &p_tip) {
	if (mode != "live") {
		return;
	}
	const String event = p_tip["event"];
	if (!event.is_empty() && event != String(last_tip_event.get(p_side, ""))) {
		UtilityFunctions::print(vformat("%s frame=%d side=%s clearance=%+.3f surface=%s state=%s skip=%s", event,
				(int64_t)Engine::get_singleton()->get_physics_frames(), p_side, (double)p_tip["clearance"], String(dget("debug_surface", p_side, "")),
				String(dget("debug_state", p_side, "")), String(dget("debug_skip_reason", p_side, ""))));
	}
	last_tip_event[p_side] = event;
}

// The recent window of rows, without rewriting the whole file each frame.
void LabFootProbe::write_line(const String &p_line) {
	lines.push_back(p_line);
	if ((int)lines.size() > max_lines) {
		lines.pop_front();
	}
	++captured;
	const bool compact = (int)lines.size() == max_lines && captured % COMPACT_INTERVAL == 0;
	const bool rewrite = captured == 1 || compact;
	Ref<FileAccess> file = FileAccess::open(trace_path, rewrite ? FileAccess::WRITE : FileAccess::READ_WRITE);
	if (file.is_null()) {
		return;
	}
	if (rewrite) {
		for (const String &recent : lines) {
			file->store_line(recent);
		}
	} else {
		file->seek_end();
		file->store_line(p_line);
	}
}

void LabFootProbe::capture() {
	if (trace_path.is_empty() || v2 == nullptr || player == nullptr || ((Dictionary)v2->get("_legs")).is_empty()) {
		return;
	}
	Object *body = player->get("body");
	Skeleton3D *skel = skeleton();
	Dictionary frame;
	frame["frame"] = (int64_t)Engine::get_singleton()->get_physics_frames();
	frame["kind"] = "foot_ik_v2";
	frame["run_id"] = run_id;
	frame["mode"] = mode;
	frame["time"] = Time::get_singleton()->get_datetime_string_from_system(false, true);
	frame["run_seconds"] = Time::get_singleton()->get_ticks_msec() / 1000.0;
	frame["root"] = v3(player->get_global_position());
	frame["velocity"] = v3(player->get("velocity"));
	frame["v2_enabled"] = v2->get("enabled");
	frame["v2_last_frame"] = v2->get("debug_last_frame");
	frame["v2_passes"] = v2->get("debug_passes");
	frame["pose_frame"] = v2->get("final_frame");
	frame.merge(motion_fields());
	Dictionary body_row = body_fields();
	body_row["node_offset"] = v3(Object::cast_to<Node3D>(body)->get_position());
	body_row["pelvis_drop"] = v2->get("debug_pelvis_drop");
	body_row["body_lag"] = v2->get("debug_body_lag");
	body_row["skeleton_origin"] = v3(skel->get_global_transform().origin);
	body_row["skeleton_scale"] = v3(skel->get_global_transform().basis.get_scale());
	body_row["stair_hover_y"] = (double)player->get("_stair_hover_offset_y");
	Object *stairs = player->get("_stair_controller");
	body_row["camera_snap_y"] = stairs->get("camera_snap_y");
	frame["body"] = body_row;

	Dictionary feet;
	for (int s = 0; s < 2; ++s) {
		const StringName side = StringName(s == 0 ? "left" : "right");
		const Dictionary leg = leg_of(side);
		if (leg.is_empty()) {
			continue;
		}
		const Transform3D foot = pub((int)leg["foot"]);
		const Transform3D toe = pub((int)leg["toe"]);
		const double height = ankle_height();
		const Vector3 sole = foot.basis.xform((Vector3)leg["sole_local"]).normalized();
		const bool has_target = ((Dictionary)v2->get("debug_target")).has(side);
		const Vector3 target = dget("debug_target", side, foot.origin);
		const Vector3 normal = dget("debug_ground_normal", side, Vector3(0, 1, 0));
		// The target is the ANKLE (ground + normal * ankle_height); the sole point is that far down.
		const Vector3 sole_point = foot.origin + sole * (real_t)height;
		const double ground_y = (target - normal * (real_t)height).y;
		Dictionary joints;
		for (const char *role : ROLES) {
			const int bone = (int)leg[role];
			if (bone < 0) {
				continue;
			}
			const Transform3D pose = pub(bone);
			Dictionary joint;
			joint["position"] = v3(pose.origin);
			joint["rotation_quaternion"] = q4(pose.basis.get_rotation_quaternion());
			joints[role] = joint;
		}
		const Dictionary tip = tip_state(side);
		report_tip_event(side, tip);
		Dictionary row;
		row["foot_pos"] = v3(foot.origin);
		row["toe_pos"] = v3(toe.origin);
		row["tip"] = v3(tip["point"]);
		row["tip_surface_y"] = tip["surface"];
		row["tip_clearance"] = tip["clearance"];
		row["tip_event"] = tip["event"];
		row["heel"] = v3(heel_point(side));
		row["heel_clearance"] = heel_clearance(side);
		row["sole_line_min"] = sole_line_min(side);
		row["toe_wall"] = toe_wall_depth(side);
		row["toe_gap"] = toe_gap_ahead(side);
		row["sole_supported"] = sole_supported(side);
		row["sole_low_y"] = (double)sole_lowest_point(side).y;
		row["sole_low_live"] = sole_lowest_live(side);
		row["mid_ray"] = (double)mid_sole_ray(side, heel_point(side), tip_point(side))["distance"];
		row["look_lift"] = dget("debug_look_lift", side, 0.0);
		row["grounded"] = tip["grounded"];
		row["surface"] = dget("debug_surface", side, "");
		row["toe_tip_y"] = (double)toe.origin.y;
		row["smoothed_target"] = v3(target);
		row["target_corrected"] = has_target;
		row["skip_reason"] = dget("debug_skip_reason", side, "");
		row["gap"] = ((Dictionary)dget("debug_solve", side, Dictionary())).get("residual", -1.0);
		row["sole_clearance"] = (double)sole_point.y - ground_y;
		row["sole_tilt_deg"] = ((Dictionary)dget("debug_align", side, Dictionary())).get("after_deg", -1.0);
		row["ground_normal"] = v3(normal);
		row["animated_ankle"] = v3(dget("debug_animated_ankle", side, foot.origin));
		row["ground"] = v3(dget("debug_ground", side, target - normal * (real_t)height));
		row["reach"] = solve_fields(side);
		row["reach_check"] = dget("debug_reach_check", side, Dictionary());
		row["stance_shift"] = dget("debug_stance_shift", side, 0.0);
		row["plant_weight"] = dget("debug_plant_weight", side, 1.0);
		row["support_shift"] = dget("debug_support_shift", side, 0.0);
		row["toe_lift"] = dget("debug_toe_lift", side, 0.0);
		row["stance_plan"] = dget("debug_stance_plan", side, Array());
		row["state"] = dget("debug_state", side, "");
		row["align"] = dget("debug_align", side, Dictionary());
		row["joints"] = joints;
		row["pose"] = describe_pose(side, -player->get_global_transform().basis.get_column(2));
		feet[String(side)] = row;
	}
	frame["feet"] = feet;
	write_line(JSON::stringify(frame));
}

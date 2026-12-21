#include "hand_hold_ik_native.h"
#include "hand_hold_ik_util.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

#define NOW_US() (Time::get_singleton()->get_ticks_usec())
#define PHYSICS_FRAMES() (Engine::get_singleton()->get_physics_frames())

namespace {

double finger_radius(const String &p_finger) {
	return double(PlayerHandHoldIKModifier::FINGER_RADIUS()[p_finger]);
}

Array bool_array(const Array &p_in) {
	Array out;
	for (int i = 0; i < p_in.size(); i++) {
		out.push_back(bool(p_in[i]));
	}
	return out;
}
} // namespace

// ---------------------------------------------------------------- the item's surface

double PlayerHandHoldIKModifier::shape_distance(const Vector3 &p_point, const Vector3 &p_center, const Vector3 &p_half_axis) {
	if (p_half_axis == Vector3()) {
		return p_point.distance_to(p_center);
	}
	Vector3 closest = Geometry3D::get_singleton()->get_closest_point_to_segment(p_point, p_center - p_half_axis, p_center + p_half_axis);
	return p_point.distance_to(closest);
}

double PlayerHandHoldIKModifier::surface(const Vector3 &p_point, const Vector3 &p_center, const Vector3 &p_half_axis) {
	if (_surface_real) {
		Object *collider = item_collider;
		Vector3 world = get_skeleton()->get_global_transform().xform(p_point);
		double real = Math::abs(double(collider->call("distance", world)));
		bool inside = shape_distance(p_point, p_center, p_half_axis) - grip_radius < 0.0;
		if (inside && collider->get("hull_body").get_type() == Variant::OBJECT && hh_obj(collider->get("hull_body")) != nullptr) {
			inside = bool(collider->call("is_inside", world));
		}
		if (inside && real > MESH_INSIDE_CHECK) {
			inside = bool(collider->call("is_inside_mesh", world));
		}
		return inside ? -real : real;
	}
	return shape_distance(p_point, p_center, p_half_axis) - grip_radius;
}

Array PlayerHandHoldIKModifier::bone_gaps(Skeleton3D *p_skel, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis) {
	Array near = arr({ Variant(HH_INF), Variant(HH_INF), Variant(HH_INF) });
	Array skin = skinned_finger(p_skel, p_finger);
	PackedVector3Array positions = skin[0];
	PackedInt32Array bones = skin[1];
	Object *collider = item_collider.get_type() == Variant::OBJECT ? hh_obj(item_collider) : nullptr;
	if (_surface_real && collider != nullptr && collider->get("native").get_type() == Variant::OBJECT && hh_obj(collider->get("native")) != nullptr) {
		Object *native = collider->get("native");
		PackedFloat32Array gaps = native->call("bone_gaps", p_skel->get_global_transform(), positions, bones, p_center, p_half_axis, grip_radius, ITEM_COLLIDER_MARGIN, MESH_INSIDE_CHECK);
		for (int bone = 0; bone < 3; bone++) {
			near[bone] = gaps[bone];
		}
		debug_seg_skin[p_finger] = near;
		return near;
	}
	for (int i = 0; i < positions.size(); i++) {
		double gap = surface(positions[i], p_center, p_half_axis);
		int b = bones[i];
		if (gap < double(near[b])) {
			near[b] = gap;
		}
	}
	debug_seg_skin[p_finger] = near;
	return near;
}

Array PlayerHandHoldIKModifier::segment_gaps(Skeleton3D *p_skel, const HHChain &p_chain, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis) {
	Vector3 joints[4];
	int n = 0;
	for (int bone : p_chain) {
		if (n < 4) {
			joints[n++] = p_skel->get_bone_global_pose(bone).origin;
		}
	}
	if (p_chain.size() == 3) {
		joints[3] = thumb_tip(p_skel, p_chain);
	}
	double radius = finger_radius(p_finger);
	Array gaps;
	const double samples[4] = { 0.33, 0.5, 0.67, 1.0 };
	for (int k = 0; k < 3; k++) {
		double nearest = HH_INF;
		for (double sample : samples) {
			nearest = Math::min(nearest, surface(joints[k].lerp(joints[k + 1], sample), p_center, p_half_axis));
		}
		gaps.push_back(nearest - radius);
	}
	return gaps;
}

double PlayerHandHoldIKModifier::skin_penetration(Skeleton3D *p_skel, const HHChain &p_chain, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis) {
	std::vector<Vector3> joints;
	for (int bone : p_chain) {
		joints.push_back(p_skel->get_bone_global_pose(bone).origin);
	}
	if (p_chain.size() == 3) {
		joints.push_back(thumb_tip(p_skel, p_chain));
	}
	double radius = finger_radius(p_finger);
	double worst = 0.0;
	double nearest = HH_INF;
	const double samples[4] = { 0.0, 0.33, 0.67, 1.0 };
	for (size_t k = 0; k + 1 < joints.size(); k++) {
		for (double sample : samples) {
			Vector3 point = joints[k].lerp(joints[k + 1], sample);
			double distance = surface(point, p_center, p_half_axis) - radius;
			worst = Math::max(worst, -distance);
			nearest = Math::min(nearest, distance);
		}
	}
	debug_touch[p_finger] = nearest;
	return worst;
}

void PlayerHandHoldIKModifier::record_finger(Skeleton3D *p_skel, int p_hand, const HHChain &p_chain, const String &p_finger) {
	Transform3D world = p_skel->get_global_transform();
	PackedVector3Array line;
	line.push_back(world.xform(p_skel->get_bone_global_pose(p_hand).origin));
	for (int bone : p_chain) {
		line.push_back(world.xform(p_skel->get_bone_global_pose(bone).origin));
	}
	debug_hand_joints[p_finger] = line;
	if (_bones.has(HAND_RIGHT)) {
		PackedVector3Array arm;
		arm.push_back(world.xform(p_skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 0)).origin));
		arm.push_back(world.xform(p_skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 1)).origin));
		arm.push_back(world.xform(p_skel->get_bone_global_pose(p_hand).origin));
		debug_hand_joints["arm"] = arm;
	}
}

double PlayerHandHoldIKModifier::hinge_angle(const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_axis) {
	Vector3 flat_from = p_from - p_axis * p_from.dot(p_axis);
	Vector3 flat_to = p_to - p_axis * p_to.dot(p_axis);
	if (flat_from.length_squared() < 0.000001 || flat_to.length_squared() < 0.000001) {
		return 0.0;
	}
	return flat_from.signed_angle_to(flat_to, p_axis);
}

void PlayerHandHoldIKModifier::spread_finger(Skeleton3D *p_skel, int p_knuckle, int p_next_joint, const Vector3 &p_normal, const Vector3 &p_across, double p_angle) {
	if (Math::abs(p_angle) < 0.0001) {
		return;
	}
	Transform3D pose = p_skel->get_bone_global_pose(p_knuckle);
	Vector3 along = (p_skel->get_bone_global_pose(p_next_joint).origin - pose.origin).normalized();
	double toward_little = Math::sign(p_normal.cross(along).dot(p_across));
	double sign_away = p_skel->get_bone_name(p_knuckle).contains("Index") ? -1.0 : 1.0;
	pose.basis = Basis(p_normal, p_angle * toward_little * sign_away) * pose.basis;
	p_skel->set_bone_global_pose(p_knuckle, pose);
}

// ---------------------------------------------------------------- closing on the item

PackedFloat32Array PlayerHandHoldIKModifier::wrap_distances(const Vector3 *p_points, const Vector3 &p_axis, const double *p_angles, const Vector3 &p_center, const Vector3 &p_half_axis) {
	PackedFloat32Array result;
	Vector3 position = p_points[0];
	double cumulative = 0.0;
	for (int joint = 0; joint < 3; joint++) {
		cumulative += p_angles[joint];
		Vector3 segment = Basis(p_axis, cumulative).xform(p_points[joint + 1] - p_points[joint]);
		const double first[2] = { 0.67, 1.0 };
		const double rest[4] = { 0.33, 0.5, 0.67, 1.0 };
		if (joint == 0) {
			for (double sample : first) {
				result.push_back(float(surface(position + segment * sample, p_center, p_half_axis)));
			}
		} else {
			for (double sample : rest) {
				result.push_back(float(surface(position + segment * sample, p_center, p_half_axis)));
			}
		}
		position += segment;
	}
	return result;
}

void PlayerHandHoldIKModifier::close_until_contact(const Vector3 *p_points, const Vector3 &p_axis, const double *p_caps, const Array &p_fist, const Vector3 &p_center, const Vector3 &p_half_axis, double p_contact, double *r_angles) {
	const int steps = 28;
	double fist[3] = { double(p_fist[0]), double(p_fist[1]), double(p_fist[2]) };
	double most = 0.0;
	for (int joint = 0; joint < 3; joint++) {
		most = Math::max(most, Math::max(p_caps[joint], 0.0) / Math::max(fist[joint], 0.001));
	}
	auto angles_at = [&](double closure, double *r_out) {
		for (int joint = 0; joint < 3; joint++) {
			r_out[joint] = Math::min(fist[joint] * closure, Math::max(p_caps[joint], 0.0));
		}
	};
	double a0[3];
	angles_at(0.0, a0);
	PackedFloat32Array start = wrap_distances(p_points, p_axis, a0, p_center, p_half_axis);
	auto blocked = [&](double closure) -> bool {
		double a[3];
		angles_at(closure, a);
		PackedFloat32Array now = wrap_distances(p_points, p_axis, a, p_center, p_half_axis);
		for (int i = 0; i < now.size(); i++) {
			if (now[i] <= p_contact && now[i] < start[i] - 0.0005) {
				return true;
			}
		}
		return false;
	};
	double previous = 0.0;
	for (int i = 0; i < steps + 1; i++) {
		double closure = most * double(i) / double(steps);
		if (blocked(closure)) {
			double clear = previous;
			double touching = closure;
			for (int bisect = 0; bisect < 8; bisect++) {
				double mid = (clear + touching) * 0.5;
				if (blocked(mid)) {
					touching = mid;
				} else {
					clear = mid;
				}
			}
			angles_at(clear, r_angles);
			return;
		}
		previous = closure;
	}
	angles_at(most, r_angles);
}

// ---------------------------------------------------------------- the grip pass

void PlayerHandHoldIKModifier::grip_fingers(Skeleton3D *p_skel, const StringName &p_side) {
	if (grip_radius <= 0.0 || !has_body()) {
		return;
	}
	_deadline_us = NOW_US() + REFINE_BUDGET_US;
	int hand = arm_bone(p_side, 2);
	Vector3 normal = palm_normal(p_skel, p_side);
	if (normal == Vector3()) {
		return;
	}
	Transform3D hand_pose = p_skel->get_bone_global_pose(hand);
	Object *collider = hh_obj(item_collider);
	Node *collider_node = collider != nullptr ? Object::cast_to<Node>(collider) : nullptr;
	_surface_real = use_real_item_shape && collider_node != nullptr && collider_node->is_inside_tree() && PHYSICS_FRAMES() - _collider_born >= 3;
	if (_surface_real) {
		collider->call("place", p_skel->get_global_transform() * hand_pose * item_model_local);
	}
	Vector3 center = hand_pose.xform(grip_local);
	Vector3 half_axis = grip_axis_local != Vector3() ? hand_pose.basis.orthonormalized().xform(grip_axis_local) * grip_half_length : Vector3();
	_grip_center = center;
	_grip_half_axis = half_axis;
	String prefix = p_side == HAND_RIGHT ? "RightHand" : "LeftHand";
	std::vector<Vector3> bases;
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : four) {
		int base_bone = bone_of(p_skel, prefix + finger + "1");
		if (base_bone >= 0) {
			bases.push_back(knuckle_at(p_skel, base_bone, hand));
		}
	}
	if (bases.size() == 4) {
		Vector3 wrist = hand_pose.origin;
		Vector3 knuckles = (bases[0] + bases[1] + bases[2] + bases[3]) * 0.25;
		Vector3 palm_surface_point = (wrist + knuckles) * 0.5 + normal * PALM_SKIN;
		debug_palm_gap = (center - palm_surface_point).dot(normal) - grip_radius;
		Basis to_world = p_skel->get_global_transform().basis;
		Dictionary world;
		world["normal"] = to_world.xform(normal).normalized();
		world["fingers"] = to_world.xform(knuckles - wrist).normalized();
		world["forearm"] = to_world.xform(wrist - p_skel->get_bone_global_pose(arm_bone(p_side, 1)).origin).normalized();
		debug_palm_world = world;
		debug_ideal_local = hand_pose.affine_inverse().xform(palm_surface_point + normal * (grip_radius + 0.004) + (knuckles - wrist).normalized() * PALM_SHIFT);
	}
	Array fingers_all = FINGERS();
	Dictionary finger_spread = FINGER_SPREAD();
	Dictionary curl_limits = CURL_LIMITS();
	Dictionary fist_flexion = FIST_FLEXION();
	Array max_flexion = MAX_FLEXION();
	for (int f = 0; f < fingers_all.size(); f++) {
		String finger = fingers_all[f];
		if (only_digit != "" && finger != only_digit) {
			continue;
		}
		HHChain chain;
		for (int joint = 0; joint < 4; joint++) {
			int bone = bone_of(p_skel, prefix + finger + String::num_int64(joint + 1));
			if (bone >= 0) {
				chain.push_back(bone);
			}
		}
		if (chain.size() < 3) {
			continue;
		}
		if (finger_spread.has(finger) && bases.size() == 4) {
			spread_finger(p_skel, chain[0], chain[1], normal, (bases[3] - bases[0]).normalized(), double(finger_spread[finger]) * hh_clamp(grip_radius / 0.04, 0.6, 1.4) * _grip_amount);
		}
		Vector3 points[4];
		for (size_t i = 0; i < chain.size() && i < 4; i++) {
			points[i] = p_skel->get_bone_global_pose(chain[i]).origin;
		}
		if (chain.size() == 3) {
			points[3] = virtual_tip(p_skel, chain);
		}
		if (finger == "Thumb") {
			int64_t p_thumb_surface = NOW_US();
			thumb_to_surface(p_skel, chain, center, half_axis, p_skel->get_bone_global_pose(hand));
			phase_now["thumb_surface"] = int64_t(phase_now.get("thumb_surface", int64_t(0))) + NOW_US() - p_thumb_surface;
			for (size_t joint = 0; joint < 4; joint++) {
				if (joint < chain.size()) {
					points[joint] = p_skel->get_bone_global_pose(chain[joint]).origin;
				}
			}
			if (chain.size() == 3) {
				points[3] = virtual_tip(p_skel, chain);
			}
			debug_grip[finger] = shape_distance(thumb_tip(p_skel, chain), center, half_axis) - grip_radius;
			record_finger(p_skel, hand, chain, finger);
			debug_clip[finger] = skin_penetration(p_skel, chain, finger, center, half_axis);
			continue;
		}
		if (!_closures.is_empty()) {
			Vector3 tip_here = thumb_tip(p_skel, chain);
			debug_tip_up[finger] = (tip_here - center).dot(normal);
			debug_grip[finger] = surface(tip_here, center, half_axis);
			record_finger(p_skel, hand, chain, finger);
			debug_clip[finger] = skin_penetration(p_skel, chain, finger, center, half_axis);
			debug_segments[finger] = segment_gaps(p_skel, chain, finger, center, half_axis);
			continue;
		}
		Vector3 axis = (points[1] - points[0]).normalized().cross(normal).normalized();
		Array limits = curl_limits[finger];
		double contact = finger_radius(finger) + GRIP_SKIN;
		double caps[3];
		Array caps_array;
		Vector3 before[5] = { hand_pose.origin, points[0], points[1], points[2], points[3] };
		Array fist = fist_flexion[finger];
		for (int k = 0; k < 3; k++) {
			double now = hinge_angle(before[k + 1] - before[k], before[k + 2] - before[k + 1], axis);
			caps[k] = Math::min(double(max_flexion[k]), double(fist[k]) * (k == 0 ? CLOSE_LIMIT_KNUCKLE : CLOSE_LIMIT)) - now;
			caps_array.push_back(caps[k]);
		}
		Array wanted = arr({ Variant(0.0), Variant(0.0), Variant(0.0) });
		Array solve_key = arr({ Variant(_item_shape_id), Variant(item_model_local), Variant(grip_radius), Variant(_surface_real), Variant(hh_snapped(relax_scale, 0.01)),
				Variant(hh_snapped(reach_open, 0.05)), Variant(hh_snapped(_relax_amount, 0.05)), Variant(caps_array) });
		Dictionary cached = _solve_cache.get(finger, Dictionary());
		Array cached_key = cached.get("key", Array());
		if (cached_key == solve_key) {
			wanted = cached["angles"];
		} else {
			double angles_found[3];
			close_until_contact(points, axis, caps, fist, center, half_axis, finger_radius(finger) * CLOSE_CONTACT_SHARE + GRIP_SKIN, angles_found);
			wanted = arr({ Variant(angles_found[0]), Variant(angles_found[1]), Variant(angles_found[2]) });
		}
		Dictionary entry;
		entry["key"] = solve_key;
		entry["angles"] = wanted;
		_solve_cache[finger] = entry;
		double smooth = 1.0 - Math::exp(-GRIP_RATE * _grip_delta);
		Array held = _finger_angles.get(finger, arr({ Variant(0.0), Variant(0.0), Variant(0.0) }));
		Array angles;
		for (int joint = 0; joint < 3; joint++) {
			double angle = (_finger_angles.has(finger) && _grip_amount > 0.05) ? hh_lerp(double(held[joint]), double(wanted[joint]), smooth) : double(wanted[joint]) * _grip_amount;
			angles.push_back(angle);
		}
		_finger_angles[finger] = angles.duplicate();
		_finger_curl[finger] = double(angles[0]) / Math::max(double(limits[0]), 0.001);
		for (int joint = 0; joint < 3; joint++) {
			Transform3D pose = p_skel->get_bone_global_pose(chain[joint]);
			pose.basis = Basis(axis, double(angles[joint]) * _grip_amount) * pose.basis;
			p_skel->set_bone_global_pose(chain[joint], pose);
		}
		Vector3 tip = thumb_tip(p_skel, chain);
		debug_tip_up[finger] = (tip - center).dot(normal);
		debug_grip[finger] = surface(tip, center, half_axis);
		record_finger(p_skel, hand, chain, finger);
		debug_clip[finger] = skin_penetration(p_skel, chain, finger, center, half_axis);
		debug_segments[finger] = segment_gaps(p_skel, chain, finger, center, half_axis);
	}
	if (!_closures.is_empty()) {
		int64_t t = NOW_US();
		refine_closures(p_skel, center, half_axis);
		phase_now["refine_closures"] = int64_t(phase_now.get("refine_closures", int64_t(0))) + NOW_US() - t;
	}
	{
		int64_t t = NOW_US();
		thumb_step(p_skel, center, half_axis);
		phase_now["thumb_step"] = int64_t(phase_now.get("thumb_step", int64_t(0))) + NOW_US() - t;
	}
	{
		int64_t t = NOW_US();
		spread_apart(p_skel);
		phase_now["spread_apart"] = int64_t(phase_now.get("spread_apart", int64_t(0))) + NOW_US() - t;
	}
	if (palm_check_on && PHYSICS_FRAMES() % 6 == 0) {
		int64_t t = NOW_US();
		debug_palm_clip = palm_clipping(p_skel, default_digits());
		phase_now["palm_clipping"] = int64_t(phase_now.get("palm_clipping", int64_t(0))) + NOW_US() - t;
	}
	if (palm_check_on && PHYSICS_FRAMES() % 6 == 3) {
		int64_t t = NOW_US();
		debug_coverage = grip_coverage(p_skel, center, half_axis, 0.002);
		phase_now["grip_coverage"] = int64_t(phase_now.get("grip_coverage", int64_t(0))) + NOW_US() - t;
	}
	if (contact_view_touch > 0.0 && (PHYSICS_FRAMES() % 10 == 0 || _contact_view_late)) {
		if (_refine_budget_on && NOW_US() - _pass_start_us > CONTACT_VIEW_AFTER_US) {
			_contact_view_late = true;
		} else {
			_contact_view_late = false;
			int64_t t = NOW_US();
			debug_contacts = contact_report(p_skel, contact_view_touch);
			phase_now["contact_report"] = int64_t(phase_now.get("contact_report", int64_t(0))) + NOW_US() - t;
		}
	}
}

// ---------------------------------------------------------------- spreading, the item's closures

void PlayerHandHoldIKModifier::spread_apart(Skeleton3D *p_skel) {
	if (_grip_amount < 0.5 || _spread_checks >= SPREAD_CHECKS) {
		return;
	}
	if (_refine_budget_on && NOW_US() > _deadline_us) {
		return;
	}
	_spread_checks += 1;
	Array pairs = arr({ arr({ Variant("Index"), Variant("Middle") }), arr({ Variant("Middle"), Variant("Ring") }), arr({ Variant("Ring"), Variant("Pinky") }), arr({ Variant("Thumb"), Variant("Index") }) });
	Dictionary clip = skin_clipping(p_skel, 0.012, pairs);
	double thumb_depth = Math::max(double(clip.get("Thumb>Index", 0.0)), double(clip.get("Index>Thumb", 0.0))) * 0.001;
	if (logic_available()) {
		spread_apart_native(clip, thumb_depth);
	}
}

void PlayerHandHoldIKModifier::spread_apart_native(const Dictionary &p_clip, double p_thumb_depth) {
	const char *movers[3] = { "Index", "Ring", "Pinky" };
	const char *pairs[3][2] = { { "Index", "Middle" }, { "Middle", "Ring" }, { "Ring", "Pinky" } };
	PackedFloat64Array pair_depths;
	for (int i = 0; i < 3; i++) {
		String a = String(pairs[i][0]) + ">" + pairs[i][1];
		String b = String(pairs[i][1]) + ">" + pairs[i][0];
		pair_depths.push_back(Math::max(double(p_clip.get(a, 0.0)), double(p_clip.get(b, 0.0))) * 0.001);
	}
	PackedFloat64Array cups;
	PackedFloat64Array spreads;
	for (const char *mover : movers) {
		cups.push_back(double(_cup.get(mover, 0.0)));
		spreads.push_back(double(_spread_extra.get(mover, 0.0)));
	}
	Array index_extra = _joint_extra.get("Index", arr({ Variant(0.0), Variant(0.0), Variant(0.0) }));
	Array index_blocked = _joint_blocked.get("Index", arr({ Variant(false), Variant(false), Variant(false) }));
	PackedInt32Array blocked_flags;
	for (int k = 0; k < 3; k++) {
		blocked_flags.push_back(bool(index_blocked[k]) ? 1 : 0);
	}
	Dictionary input;
	input["consts"] = logic_constants();
	input["thumb_depth"] = p_thumb_depth;
	input["pair_depths"] = pair_depths;
	input["cup"] = cups;
	input["spread_extra"] = spreads;
	input["index_extra"] = hh_pf64(index_extra);
	input["index_blocked"] = blocked_flags;
	Object *logic = _logic_native;
	Dictionary answer = logic->call("spread_step", input);
	if (bool(answer["thumb_branch"])) {
		if (!_joint_extra.has("Index")) {
			_joint_extra["Index"] = arr({ Variant(0.0), Variant(0.0), Variant(0.0) });
		}
		Array extra = _joint_extra["Index"];
		PackedFloat64Array native_extra = answer["index_extra"];
		PackedInt32Array native_blocked = answer["index_blocked"];
		Array blocked_out = _joint_blocked.get("Index", arr({ Variant(false), Variant(false), Variant(false) }));
		for (int k = 0; k < 3; k++) {
			extra[k] = native_extra[k];
			blocked_out[k] = native_blocked[k] != 0;
		}
		_joint_blocked["Index"] = blocked_out;
		if (bool(answer["index_thumb_blocked"])) {
			_index_thumb_blocked = true;
		}
	}
	PackedFloat64Array spread_out = answer["spread_extra"];
	PackedFloat64Array cup_out = answer["cup"];
	PackedInt32Array cup_blocked = answer["cup_blocked"];
	for (int i = 0; i < 3; i++) {
		if (pair_depths[i] > SPREAD_PRESS) {
			_spread_extra[movers[i]] = spread_out[i];
			if (cups[i] > 0.0) {
				_cup[movers[i]] = cup_out[i];
				if (cup_blocked[i] != 0) {
					_cup_blocked[movers[i]] = true;
				}
			}
		}
	}
}

Dictionary PlayerHandHoldIKModifier::item_closures() {
	if (item_closure <= 0.0) {
		_closures = Dictionary();
		_closures_for = StringName();
		return _closures;
	}
	if (_closures.is_empty() || _closures_for != _item_shape_id) {
		_closures = Dictionary();
		_closures["Index"] = item_closure;
		_closures["Middle"] = item_closure;
		_closures["Ring"] = item_closure;
		_closures["Pinky"] = item_closure;
		_closures_for = _item_shape_id;
		_spread_extra = Dictionary();
		_spread_checks = 0;
		_joint_reopens = Dictionary();
		_refine_idle = 0;
		_finger_done = Dictionary();
		_joint_extra = Dictionary();
		_joint_stage = Dictionary();
		_joint_blocked = Dictionary();
		_joint_last_closed = Dictionary();
		_cup = Dictionary();
		_index_thumb_blocked = false;
		_cup_blocked = Dictionary();
		_cup_last = Dictionary();
		_thumb_flex = arr({ Variant(0.0), Variant(0.0) });
		_shaft_thin = SHAFT_THIN_START().duplicate();
		_shaft_ok = arr({ Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN) });
		_shaft_hi = arr({ Variant(0.013), Variant(0.013), Variant(0.013) });
		_shaft_settled = arr({ Variant(false), Variant(false), Variant(false) });
		_shaft_wait = 0;
		_thumb_blocked = arr({ Variant(false), Variant(false) });
		_thumb_spent = 0;
		_thumb_swing_share = 1.0;
		_thumb_way = 1.0;
		_thumb_wrap_angle = THUMB_WRAP_ANGLE;
		_thumb_found = Array();
	}
	double total = 0.0;
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : four) {
		total += double(_closures[finger]);
	}
	_closures["Thumb"] = total / 4.0 * 0.9;
	return _closures;
}

void PlayerHandHoldIKModifier::refine_closures(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	if (!_surface_real || _grip_amount < 0.97) {
		return;
	}
	Array fingers = FINGERS();
	if (_refine_idle >= 4) {
		if (PHYSICS_FRAMES() % HELD_CHECK_EVERY != 0) {
			return;
		}
		for (int n = 0; n < 4; n++) {
			String finger = fingers[(n + _refine_turn) % 4];
			if (n > 0 && _refine_budget_on && NOW_US() > _deadline_us) {
				_refine_turn = (n + _refine_turn) % 4;
				break;
			}
			if (bool(_finger_done.get(finger, false)) && (only_digit == "" || finger == only_digit)) {
				refine_joints(p_skel, finger, p_center, p_half_axis);
			}
		}
		return;
	}
	ensure_hand_skin(p_skel);
	if (_hand_skin.is_empty()) {
		_refine_idle = 0;
		return;
	}
	bool changed = false;
	bool out_of_time = false;
	for (int n = 0; n < 4; n++) {
		String finger = fingers[(n + _refine_turn) % 4];
		if (n > 0 && _refine_budget_on && NOW_US() > _deadline_us) {
			_refine_turn = (n + _refine_turn) % 4;
			out_of_time = true;
			break;
		}
		if (only_digit != "" && finger != only_digit) {
			continue;
		}
		if (bool(_finger_done.get(finger, false))) {
			if (refine_joints(p_skel, finger, p_center, p_half_axis)) {
				changed = true;
			}
			continue;
		}
		Array records = _hand_skin.get(finger, Array());
		if (records.is_empty()) {
			_finger_done[finger] = true;
			continue;
		}
		double nearest = HH_INF;
		Object *collider = item_collider.get_type() == Variant::OBJECT ? hh_obj(item_collider) : nullptr;
		bool native_surface = collider != nullptr && collider->get("native").get_type() == Variant::OBJECT && hh_obj(collider->get("native")) != nullptr;
		if (native_surface && _contact_native.get_type() == Variant::OBJECT && hh_obj(_contact_native) != nullptr) {
			Array gaps = bone_gaps(p_skel, finger, p_center, p_half_axis);
			for (int i = 0; i < gaps.size(); i++) {
				nearest = Math::min(nearest, double(gaps[i]));
			}
		} else {
			for (int r = 0; r < records.size(); r++) {
				Array record = records[r];
				Vector3 position;
				double weight_sum = 0.0;
				Array influences = record[1];
				for (int i = 0; i < influences.size(); i++) {
					Array influence = influences[i];
					Transform3D bind = influence[1];
					position += (p_skel->get_bone_global_pose(int(influence[0])) * bind).xform(Vector3(record[0])) * double(influence[2]);
					weight_sum += double(influence[2]);
				}
				if (weight_sum >= 0.5) {
					nearest = Math::min(nearest, surface(position / weight_sum, p_center, p_half_axis));
				}
			}
		}
		if (logic_available()) {
			Dictionary input;
			input["consts"] = logic_constants();
			input["nearest"] = nearest;
			input["closure"] = _closures[finger];
			Object *logic = _logic_native;
			Dictionary closing = logic->call("closure_step", input);
			_closures[finger] = closing["closure"];
			if (bool(closing["done"])) {
				_finger_done[finger] = true;
			}
		}
		changed = true;
	}
	if (_refine_budget_on && !out_of_time) {
		_refine_turn = (_refine_turn + 1) % 4;
	}
	_refine_idle = (changed || out_of_time) ? 0 : _refine_idle + 1;
}

bool PlayerHandHoldIKModifier::refine_joints(Skeleton3D *p_skel, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis) {
	Array near = bone_gaps(p_skel, p_finger, p_center, p_half_axis);
	if (p_finger == "Index" && _index_thumb_blocked) {
		Array pairs = arr({ arr({ Variant("Thumb"), Variant("Index") }) });
		Dictionary thumb_clip = skin_clipping(p_skel, 0.012, pairs);
		if (Math::max(double(thumb_clip.get("Thumb>Index", 0.0)), double(thumb_clip.get("Index>Thumb", 0.0))) <= 0.0) {
			_index_thumb_blocked = false;
			Array unblocked = _joint_blocked.get("Index", arr({ Variant(false), Variant(false), Variant(false) }));
			unblocked[1] = false;
			unblocked[2] = false;
			_joint_blocked["Index"] = unblocked;
			_joint_stage["Index"] = Math::min(int64_t(_joint_stage.get("Index", int64_t(0))), JOINT_REFINE_FRAMES - 60);
		}
	}
	Array digits = arr({ Variant(p_finger) });
	Dictionary palm = palm_clipping(p_skel, digits);
	Array in_palm = palm.get(p_finger + String("_bones"), arr({ Variant(0.0), Variant(0.0), Variant(0.0) }));
	Dictionary native_step = refine_joints_native(p_skel, p_finger, near, in_palm);
	if (native_step.is_empty()) {
		return false;
	}
	PackedFloat64Array palm_adjusted = native_step["near"];
	for (int k = 0; k < 3; k++) {
		near[k] = palm_adjusted[k];
	}
	return refine_joints_apply(p_skel, p_finger, native_step);
}

Dictionary PlayerHandHoldIKModifier::logic_constants() {
	if (_logic_consts.is_empty()) {
		Dictionary c;
		c["REFINE_PRESS_MAX"] = REFINE_PRESS_MAX;
		c["REFINE_PRESS_MIN"] = REFINE_PRESS_MIN;
		c["FIST_CLIP_END"] = FIST_CLIP_END;
		c["FIST_CLIP_THUMB"] = FIST_CLIP_THUMB;
		c["JOINT_EXTRA_STEP"] = JOINT_EXTRA_STEP;
		c["JOINT_REFINE_FRAMES"] = JOINT_REFINE_FRAMES;
		c["JOINT_EXTRA_MAX"] = JOINT_EXTRA_MAX;
		c["JOINT_EXTRA_MAX_END"] = JOINT_EXTRA_MAX_END;
		c["JOINT_COUPLING"] = JOINT_COUPLING;
		c["JOINT_COUPLING_MIDDLE_FINGER"] = JOINT_COUPLING_MIDDLE_FINGER;
		c["JOINT_COUPLING_END"] = JOINT_COUPLING_END;
		c["JOINT_UNBLOCK_GAP"] = JOINT_UNBLOCK_GAP;
		c["JOINT_REOPENS"] = JOINT_REOPENS;
		c["JOINT_LIMIT_ROOM"] = JOINT_LIMIT_ROOM;
		c["CUP_FROM_KNUCKLE"] = CUP_FROM_KNUCKLE;
		c["MAX_FLEXION"] = hh_pf64(MAX_FLEXION());
		c["SPREAD_PRESS"] = SPREAD_PRESS;
		c["SHAFT_BASE_STEP"] = SHAFT_BASE_STEP;
		c["SHAFT_THIN_MIN"] = SHAFT_THIN_MIN;
		c["SHAFT_THIN_MAX"] = SHAFT_THIN_MAX;
		c["SHAFT_THIN_STEP"] = SHAFT_THIN_STEP;
		c["SHAFT_THIN_RESOLUTION"] = SHAFT_THIN_RESOLUTION;
		c["SHAFT_TOUCH"] = SHAFT_TOUCH;
		c["THUMB_REFINE_FRAMES"] = THUMB_REFINE_FRAMES;
		c["REFINE_PRESS"] = REFINE_PRESS;
		c["REFINE_STEP"] = REFINE_STEP;
		c["REFINE_BACK_OFF"] = REFINE_BACK_OFF;
		c["REFINE_MAX"] = REFINE_MAX;
		c["SPREAD_STEP"] = SPREAD_STEP;
		c["SPREAD_MAX"] = SPREAD_MAX;
		c["THUMB_FLEX_STEP"] = THUMB_FLEX_STEP;
		c["THUMB_WRAP_ANGLE_MAX"] = THUMB_WRAP_ANGLE_MAX;
		c["THUMB_CLEAR_GAP"] = THUMB_CLEAR_GAP;
		c["THUMB_BEND_MAX_MCP"] = THUMB_BEND_MAX_MCP;
		c["THUMB_BEND_MAX_IP"] = THUMB_BEND_MAX_IP;
		_logic_consts = c;
	}
	return _logic_consts;
}

bool PlayerHandHoldIKModifier::logic_available() {
	bool have = _logic_native.get_type() == Variant::OBJECT && hh_obj(_logic_native) != nullptr;
	if (!have && ClassDBSingleton::get_singleton()->class_exists("GripLogicNative")) {
		_logic_native = ClassDBSingleton::get_singleton()->instantiate("GripLogicNative");
		have = _logic_native.get_type() == Variant::OBJECT && hh_obj(_logic_native) != nullptr;
	}
	return have;
}

Dictionary PlayerHandHoldIKModifier::refine_joints_native(Skeleton3D *p_skel, const String &p_finger, const Array &p_near, const Array &p_in_palm) {
	if (!logic_available()) {
		return Dictionary();
	}
	double cup_now = double(_cup.get(p_finger, 0.0));
	Array blocked = _joint_blocked.get(p_finger, arr({ Variant(false), Variant(false), Variant(false) }));
	PackedInt32Array blocked_flags;
	for (int k = 0; k < 3; k++) {
		blocked_flags.push_back(bool(blocked[k]) ? 1 : 0);
	}
	Dictionary palm_cup = PALM_CUP();
	Dictionary fist_flexion = FIST_FLEXION();
	Dictionary input;
	input["consts"] = logic_constants();
	input["near"] = hh_pf64(p_near);
	input["in_palm"] = hh_pf64({ double(p_in_palm[0]) * 0.001, double(p_in_palm[1]) * 0.001, double(p_in_palm[2]) * 0.001 });
	input["spent"] = _joint_stage.get(p_finger, int64_t(0));
	input["extra"] = hh_pf64(Array(_joint_extra.get(p_finger, arr({ Variant(0.0), Variant(0.0), Variant(0.0) }))));
	input["blocked"] = blocked_flags;
	input["last_closed"] = _joint_last_closed.get(p_finger, int64_t(-1));
	input["cup"] = cup_now;
	input["cup_max"] = palm_cup.has(p_finger) ? palm_cup[p_finger] : Variant(-1.0);
	input["no_cup"] = _no_cup;
	input["cup_blocked"] = _cup_blocked.get(p_finger, false);
	input["cup_last"] = _cup_last.get(p_finger, false);
	input["reopens"] = _joint_reopens.get(p_finger, int64_t(0));
	input["under_neighbour"] = cup_now > 0.0 && under_neighbour(p_skel, p_finger);
	input["bends"] = hh_pf64({ joint_bend(p_skel, p_finger, 0), joint_bend(p_skel, p_finger, 1), joint_bend(p_skel, p_finger, 2) });
	input["flexion"] = hh_pf64(Array(fist_flexion[p_finger]));
	input["is_middle"] = p_finger == "Middle";
	Object *logic = _logic_native;
	return logic->call("refine_joints", input);
}

bool PlayerHandHoldIKModifier::refine_joints_apply(Skeleton3D *p_skel, const String &p_finger, const Dictionary &p_step) {
	Array extra = hh_array(p_step["extra"]);
	Array blocked;
	PackedInt32Array flags = p_step["blocked"];
	for (int i = 0; i < flags.size(); i++) {
		blocked.push_back(flags[i] != 0);
	}
	int64_t spent = p_step["spent"];
	bool changed = p_step["changed"];
	if (bool(p_step["has_cup"])) {
		_cup[p_finger] = p_step["cup"];
	}
	if (bool(p_step["has_cup_blocked"])) {
		_cup_blocked[p_finger] = p_step["cup_blocked"];
	}
	if (bool(p_step["has_cup_last"])) {
		_cup_last[p_finger] = p_step["cup_last"];
	}
	if (bool(p_step["has_last_closed"])) {
		_joint_last_closed[p_finger] = p_step["last_closed"];
	}
	if (bool(p_step["has_reopens"])) {
		_joint_reopens[p_finger] = p_step["reopens"];
	}
	if (OS::get_singleton()->get_environment("JOINTTRACE") == p_finger && changed) {
		UtilityFunctions::print("JT ", PHYSICS_FRAMES(), " finger=", p_finger, " spent=", spent);
	}
	_joint_extra[p_finger] = extra;
	_joint_blocked[p_finger] = blocked;
	_joint_stage[p_finger] = spent;
	debug_bends[p_finger] = arr({ Variant(Math::rad_to_deg(joint_bend(p_skel, p_finger, 0))), Variant(Math::rad_to_deg(joint_bend(p_skel, p_finger, 1))), Variant(Math::rad_to_deg(joint_bend(p_skel, p_finger, 2))) });
	return changed;
}

double PlayerHandHoldIKModifier::joint_bend(Skeleton3D *p_skel, const String &p_finger, int p_k) {
	Vector3 points[5];
	points[0] = p_skel->get_bone_global_pose(arm_bone(HAND_RIGHT, 2)).origin;
	HHChain chain;
	for (int joint = 0; joint < 3; joint++) {
		int bone = bone_of(p_skel, String("RightHand") + p_finger + String::num_int64(joint + 1));
		if (bone < 0) {
			return 0.0;
		}
		chain.push_back(bone);
		points[joint + 1] = p_skel->get_bone_global_pose(bone).origin;
	}
	points[4] = virtual_tip(p_skel, chain);
	return (points[p_k + 1] - points[p_k]).angle_to(points[p_k + 2] - points[p_k + 1]);
}

// ---------------------------------------------------------------- the thumb

void PlayerHandHoldIKModifier::thumb_step(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	if (_refine_budget_on && NOW_US() > _deadline_us && PHYSICS_FRAMES() % 2 != 0) {
		return;
	}
	_thumb_refining = false;
	if (!_surface_real) {
		_thumb_item_for = StringName();
		return;
	}
	if (_grip_amount < (_thumb_on_shaft ? THUMB_SEARCH_FROM : 0.97) || (only_digit != "" && only_digit != "Thumb")) {
		return;
	}
	ensure_hand_skin(p_skel);
	if (_thumb_item_for != _item_shape_id) {
		_thumb_item_for = _item_shape_id;
		_thumb_flex = arr({ Variant(0.0), Variant(0.0) });
		_shaft_thin = SHAFT_THIN_START().duplicate();
		_shaft_ok = arr({ Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN), Variant(-SHAFT_THIN_MIN) });
		_shaft_hi = arr({ Variant(0.013), Variant(0.013), Variant(0.013) });
		_shaft_settled = arr({ Variant(false), Variant(false), Variant(false) });
		if (_shaft_found.has(_item_shape_id)) {
			_shaft_thin = Array(_shaft_found[_item_shape_id]).duplicate();
			_shaft_settled = arr({ Variant(true), Variant(true), Variant(true) });
		}
		_shaft_wait = 0;
		_thumb_blocked = arr({ Variant(false), Variant(false) });
		_thumb_spent = 0;
		_thumb_swing_share = 1.0;
		_thumb_way = 1.0;
		_thumb_wrap_angle = THUMB_WRAP_ANGLE;
		_thumb_found = Array();
		_finger_done.erase("Thumb");
	}
	if (bool(_finger_done.get("Thumb", false))) {
		if (PHYSICS_FRAMES() % HELD_CHECK_EVERY == 0) {
			guard_thumb(p_skel, p_center, p_half_axis);
		}
	} else {
		refine_thumb(p_skel, p_center, p_half_axis);
	}
}

bool PlayerHandHoldIKModifier::thumb_out_of_palm(Skeleton3D *p_skel, const Array &p_near) {
	Array digits = arr({ Variant("Thumb") });
	Dictionary clip = palm_clipping(p_skel, digits);
	if (clip.is_empty()) {
		return false;
	}
	Array thumb = clip.get("Thumb", arr({ Variant(0.0), Variant(0), Variant(0) }));
	double deepest = double(thumb[0]) * 0.001;
	if (deepest <= FIST_CLIP_THUMB) {
		return false;
	}
	if (!logic_available()) {
		return false;
	}
	Dictionary extra;
	extra["near"] = hh_pf64(p_near);
	extra["deepest"] = deepest;
	extra["on_shaft"] = _thumb_on_shaft;
	Object *logic = _logic_native;
	return apply_thumb_state(logic->call("thumb_out_of_palm", thumb_state_input(extra)));
}

Dictionary PlayerHandHoldIKModifier::thumb_state_input(const Dictionary &p_extra) {
	Dictionary input;
	input["consts"] = logic_constants();
	input["flex"] = hh_pf64(_thumb_flex);
	PackedInt32Array blocked;
	blocked.push_back(bool(_thumb_blocked[0]) ? 1 : 0);
	blocked.push_back(bool(_thumb_blocked[1]) ? 1 : 0);
	input["blocked"] = blocked;
	input["wrap_angle"] = _thumb_wrap_angle;
	input["swing_share"] = _thumb_swing_share;
	input["found"] = hh_pf64(_thumb_found);
	input.merge(p_extra);
	return input;
}

bool PlayerHandHoldIKModifier::apply_thumb_state(const Dictionary &p_answer) {
	PackedFloat64Array flex = p_answer["flex"];
	PackedInt32Array blocked = p_answer["blocked"];
	_thumb_flex[0] = flex[0];
	_thumb_flex[1] = flex[1];
	_thumb_blocked[0] = blocked[0] != 0;
	_thumb_blocked[1] = blocked[1] != 0;
	_thumb_wrap_angle = p_answer["wrap_angle"];
	_thumb_swing_share = p_answer["swing_share"];
	PackedFloat64Array found = p_answer["found"];
	for (int i = 0; i < found.size() && i < _thumb_found.size(); i++) {
		_thumb_found[i] = found[i];
	}
	return bool(p_answer["changed"]);
}

bool PlayerHandHoldIKModifier::thumb_open_sunk(const Array &p_near, double p_speed) {
	if (!logic_available()) {
		return false;
	}
	Dictionary extra;
	extra["near"] = hh_pf64(p_near);
	extra["speed"] = p_speed;
	Object *logic = _logic_native;
	return apply_thumb_state(logic->call("thumb_open_sunk", thumb_state_input(extra)));
}

bool PlayerHandHoldIKModifier::refine_thumb(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	Array near = bone_gaps(p_skel, "Thumb", p_center, p_half_axis);
	if (_thumb_on_shaft) {
		int64_t search_start = NOW_US();
		for (int64_t step_index = 0; step_index < SHAFT_STEPS_PER_FRAME; step_index++) {
			if (step_index > 0 && _refine_budget_on && NOW_US() - search_start > SHAFT_FRAME_BUDGET_US) {
				break;
			}
			int state = shaft_search_step(p_skel, p_center, p_half_axis);
			if (state == 0) {
				_thumb_refining = false;
				_finger_done["Thumb"] = true;
				_shaft_found[_item_shape_id] = _shaft_thin.duplicate();
				return false;
			}
			lay_thumb_on_shaft(p_skel, p_center, p_half_axis);
		}
		_thumb_refining = true;
		return true;
	}
	return refine_thumb_hinge(p_skel, near);
}

int PlayerHandHoldIKModifier::shaft_search_step(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	Array near = bone_gaps(p_skel, "Thumb", p_center, p_half_axis);
	double in_index[3] = { 0.0, 0.0, 0.0 };
	Array pairs = arr({ arr({ Variant("Thumb"), Variant("Index") }) });
	Dictionary index_clip = skin_clipping(p_skel, 0.012, pairs);
	Array thumb_digits = arr({ Variant("Thumb") });
	Array thumb_palm = palm_clipping(p_skel, thumb_digits).get("Thumb_bones", arr({ Variant(0.0), Variant(0.0), Variant(0.0) }));
	const char *keys[2] = { "Thumb>Index", "Index>Thumb" };
	for (const char *key : keys) {
		Array where = index_clip.get(String(key) + "@", Array());
		if (where.size() == 2) {
			int bone = String(key).begins_with("Thumb") ? int(where[0]) : int(where[1]);
			if (bone >= 0) {
				in_index[bone] = Math::max(in_index[bone], double(index_clip.get(key, 0.0)) * 0.001);
			}
		}
	}
	if (logic_available()) {
		Dictionary input;
		input["consts"] = logic_constants();
		input["near"] = hh_pf64(near);
		input["in_index"] = hh_pf64({ in_index[0], in_index[1], in_index[2] });
		input["thumb_palm"] = hh_pf64({ double(thumb_palm[0]), double(thumb_palm[1]), double(thumb_palm[2]) });
		input["thin"] = hh_pf64(_shaft_thin);
		input["ok"] = hh_pf64(_shaft_ok);
		input["hi"] = hh_pf64(_shaft_hi);
		PackedInt32Array settled;
		for (int k = 0; k < 3; k++) {
			settled.push_back(bool(_shaft_settled[k]) ? 1 : 0);
		}
		input["settled"] = settled;
		input["thumb_spent"] = _thumb_spent;
		Object *logic = _logic_native;
		Dictionary answer = logic->call("shaft_search_step", input);
		apply_shaft_answer(answer);
		return int(answer["state"]);
	}
	return 0;
}

void PlayerHandHoldIKModifier::apply_shaft_answer(const Dictionary &p_answer) {
	PackedFloat64Array thin = p_answer["thin"];
	PackedFloat64Array ok = p_answer["ok"];
	PackedFloat64Array hi = p_answer["hi"];
	PackedInt32Array settled = p_answer["settled"];
	for (int k = 0; k < 3; k++) {
		_shaft_thin[k] = thin[k];
		_shaft_ok[k] = ok[k];
		_shaft_hi[k] = hi[k];
		_shaft_settled[k] = settled[k] != 0;
	}
	_thumb_spent = int64_t(p_answer["thumb_spent"]);
}

void PlayerHandHoldIKModifier::lay_thumb_on_shaft(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	if (_shaft_inputs.size() < 4) {
		return;
	}
	if (_thumb_pose.get_type() == Variant::OBJECT && hh_obj(_thumb_pose) != nullptr) {
		Dictionary inputs = thumb_constants();
		Dictionary more;
		more["chain"] = PackedInt32Array(_shaft_inputs[0]);
		more["shaft_original"] = _shaft_inputs[1];
		more["shaft_lengths"] = hh_pf64(Array(_shaft_inputs[2]));
		more["palm"] = _shaft_inputs[3];
		more["center"] = p_center;
		more["half_axis"] = p_half_axis;
		more["grip_radius"] = grip_radius;
		more["shaft_thin"] = hh_pf64(_shaft_thin);
		more["hand"] = arm_bone(HAND_RIGHT, 2);
		more["thumb_local"] = _thumb_local;
		inputs.merge(more);
		Object *pose = _thumb_pose;
		Dictionary laid = pose->call("lay_on_shaft", p_skel, inputs);
		if (bool(laid["ok"])) {
			_thumb_local = laid["thumb_local"];
		}
	}
}

bool PlayerHandHoldIKModifier::refine_thumb_hinge(Skeleton3D *p_skel, const Array &p_near) {
	bool changed = false;
	if (thumb_open_sunk(p_near, 2.0) || thumb_out_of_palm(p_skel, p_near)) {
		changed = true;
	} else if (_thumb_spent < THUMB_REFINE_FRAMES && logic_available()) {
		Dictionary input;
		input["consts"] = logic_constants();
		input["near"] = hh_pf64(p_near);
		input["flex0"] = _thumb_flex[0];
		input["flex1"] = _thumb_flex[1];
		input["blocked0"] = _thumb_blocked[0];
		input["blocked1"] = _thumb_blocked[1];
		input["spent"] = _thumb_spent;
		Object *logic = _logic_native;
		Dictionary closed = logic->call("thumb_hinge_close", input);
		_thumb_flex[0] = closed["flex0"];
		_thumb_flex[1] = closed["flex1"];
		_thumb_spent = int64_t(closed["spent"]);
		changed = closed["changed"];
	}
	_thumb_refining = changed;
	if (!changed) {
		_finger_done["Thumb"] = true;
		_thumb_found = arr({ Variant(_thumb_wrap_angle), Variant(_thumb_swing_share), _thumb_flex[0], _thumb_flex[1] });
	}
	return changed;
}

void PlayerHandHoldIKModifier::guard_thumb(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis) {
	ensure_hand_skin(p_skel);
	Array near = bone_gaps(p_skel, "Thumb", p_center, p_half_axis);
	if (thumb_open_sunk(near, 1.0) || thumb_out_of_palm(p_skel, near)) {
		_thumb_refining = true;
	} else if (logic_available()) {
		Dictionary extra;
		extra["near"] = hh_pf64(near);
		Object *logic = _logic_native;
		if (apply_thumb_state(logic->call("thumb_guard_clear", thumb_state_input(extra)))) {
			_thumb_refining = true;
		}
	}
}

void PlayerHandHoldIKModifier::thumb_to_surface(Skeleton3D *p_skel, const HHChain &p_chain, const Vector3 &p_center, const Vector3 &p_half_axis, const Transform3D &p_hand_pose) {
	bool have = _thumb_pose.get_type() == Variant::OBJECT && hh_obj(_thumb_pose) != nullptr;
	if (!have && ClassDBSingleton::get_singleton()->class_exists("ThumbPoseNative")) {
		_thumb_pose = ClassDBSingleton::get_singleton()->instantiate("ThumbPoseNative");
		have = _thumb_pose.get_type() == Variant::OBJECT && hh_obj(_thumb_pose) != nullptr;
	}
	if (!have || !has_body()) {
		return;
	}
	Dictionary inputs = thumb_inputs(p_skel, p_chain, p_center, p_half_axis, p_hand_pose);
	Object *pose = _thumb_pose;
	thumb_apply(p_chain, pose->call("thumb_to_surface", p_skel, inputs));
}

Dictionary PlayerHandHoldIKModifier::thumb_constants() {
	Dictionary d;
	d["THUMB_SHAFT_THICKNESS"] = hh_pf64(THUMB_SHAFT_THICKNESS());
	d["THUMB_SHAFT_AXIAL"] = THUMB_SHAFT_AXIAL;
	d["THUMB_ROUND_CLEAR"] = THUMB_ROUND_CLEAR;
	d["THUMB_SWING_MAX"] = THUMB_SWING_MAX;
	d["THUMB_WRAP_MIN_HALF"] = THUMB_WRAP_MIN_HALF;
	d["THUMB_WRAP_PAST"] = THUMB_WRAP_PAST;
	d["GRIP_RATE"] = GRIP_RATE;
	return d;
}

Dictionary PlayerHandHoldIKModifier::thumb_inputs(Skeleton3D *p_skel, const HHChain &p_chain, const Vector3 &p_center, const Vector3 &p_half_axis, const Transform3D &p_hand_pose) {
	Dictionary inputs = thumb_constants();
	_palm_normal_cached = palm_normal(p_skel, HAND_RIGHT);
	Dictionary more;
	more["chain"] = hh_pi32(p_chain);
	more["center"] = p_center;
	more["half_axis"] = p_half_axis;
	more["hand_pose"] = p_hand_pose;
	more["palm"] = _palm_normal_cached;
	more["surface_real"] = _surface_real;
	more["thumb_swing_share"] = _thumb_swing_share;
	more["thumb_way"] = _thumb_way;
	more["grip_amount"] = _grip_amount;
	more["grip_delta"] = _grip_delta;
	more["thumb_refining"] = _thumb_refining;
	more["grip_radius"] = grip_radius;
	more["thumb_local"] = _thumb_local.duplicate();
	more["shaft_thin"] = hh_pf64(_shaft_thin);
	more["thumb_flex"] = hh_pf64(_thumb_flex);
	more["thumb_wrap_angle"] = _thumb_wrap_angle;
	more["index_mid"] = bone_of(p_skel, "RightHandIndex2");
	more["index_base"] = bone_of(p_skel, "RightHandIndex1");
	more["pinky_base"] = bone_of(p_skel, "RightHandPinky1");
	more["thumb_base"] = bone_of(p_skel, "RightHandThumb1");
	inputs.merge(more);
	return inputs;
}

void PlayerHandHoldIKModifier::thumb_apply(const HHChain &p_chain, const Dictionary &p_answer) {
	_thumb_way = p_answer["thumb_way"];
	_thumb_on_shaft = p_answer["thumb_on_shaft"];
	_thumb_local = p_answer["thumb_local"];
	if (_thumb_on_shaft) {
		Array chain;
		for (int bone : p_chain) {
			chain.push_back(bone);
		}
		_shaft_inputs = arr({ Variant(chain), p_answer["shaft_original"], Variant(hh_array(p_answer["shaft_lengths"])), Variant(_palm_normal_cached) });
	}
}

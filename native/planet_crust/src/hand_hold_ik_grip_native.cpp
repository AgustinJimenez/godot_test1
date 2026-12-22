#include "hand_hold_ik_grip_native_internal.h"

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

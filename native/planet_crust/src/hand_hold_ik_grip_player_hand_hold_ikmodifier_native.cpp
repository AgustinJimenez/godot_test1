#include "hand_hold_ik_grip_native_internal.h"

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

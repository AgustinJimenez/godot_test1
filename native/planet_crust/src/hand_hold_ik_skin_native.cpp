#include "hand_hold_ik_skin_native_internal.h"

namespace {

Array zeros3() {
	return arr({ Variant(0.0), Variant(0.0), Variant(0.0) });
}

} // namespace

Array PlayerHandHoldIKModifier::default_digits() {
	return arr({ Variant("Index"), Variant("Middle"), Variant("Ring"), Variant("Pinky"), Variant("Thumb") });
}

bool PlayerHandHoldIKModifier::has_native_contact() const {
	return _contact_native.get_type() == Variant::OBJECT && hh_obj(_contact_native) != nullptr;
}

// ---------------------------------------------------------------- the hand's skin, once

void PlayerHandHoldIKModifier::ensure_hand_skin(Skeleton3D *p_skel) {
	if (!_hand_skin.is_empty() || !has_body() || PHYSICS_FRAMES() < _hand_skin_retry_at) {
		return;
	}
	_hand_skin_retry_at = PHYSICS_FRAMES() + 120;
	Dictionary bone_of_finger;
	Array fingers = default_digits();
	for (int f = 0; f < fingers.size(); f++) {
		for (int joint = 0; joint < 4; joint++) {
			int bone = bone_of(p_skel, String("RightHand") + String(fingers[f]) + String::num_int64(joint + 1));
			if (bone >= 0) {
				bone_of_finger[bone] = arr({ fingers[f], Variant(joint >= 2), Variant(joint) });
			}
		}
	}
	int hand_bone = bone_of(p_skel, "RightHand");
	TypedArray<Node> children = p_skel->get_children();
	for (int c = 0; c < children.size(); c++) {
		MeshInstance3D *mesh_node = Object::cast_to<MeshInstance3D>(children[c]);
		if (mesh_node == nullptr || mesh_node->get_skin().is_null()) {
			continue;
		}
		Ref<ArrayMesh> mesh = mesh_node->get_mesh();
		if (mesh.is_null()) {
			continue;
		}
		Ref<Skin> skin = mesh_node->get_skin();
		std::vector<int> bind_bone;
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			int bone = skin->get_bind_bone(bind);
			if (bone < 0) {
				bone = p_skel->find_bone(skin->get_bind_name(bind));
			}
			bind_bone.push_back(bone);
		}
		for (int surface_index = 0; surface_index < mesh->get_surface_count(); surface_index++) {
			Array arrays = mesh->surface_get_arrays(surface_index);
			PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			Variant bones_v = arrays[Mesh::ARRAY_BONES];
			Variant weights_v = arrays[Mesh::ARRAY_WEIGHTS];
			if (vertices.is_empty() || bones_v.get_type() == Variant::NIL || weights_v.get_type() == Variant::NIL) {
				continue;
			}
			PackedInt32Array bones = bones_v;
			PackedFloat32Array weights = weights_v;
			Variant normals_v = arrays[Mesh::ARRAY_NORMAL];
			bool have_normals = normals_v.get_type() != Variant::NIL;
			PackedVector3Array normals;
			if (have_normals) {
				normals = normals_v;
			}
			int per_vertex = bones.size() / vertices.size();
			for (int v = 0; v < vertices.size(); v++) {
				Array influences;
				double strongest = 0.0;
				int strongest_bone = -1;
				for (int k = 0; k < per_vertex; k++) {
					double weight_v = weights[v * per_vertex + k];
					if (weight_v <= 0.0) {
						continue;
					}
					int bind = bones[v * per_vertex + k];
					if (bind < 0 || bind >= int(bind_bone.size()) || bind_bone[bind] < 0) {
						continue;
					}
					influences.push_back(arr({ Variant(bind_bone[bind]), Variant(skin->get_bind_pose(bind)), Variant(weight_v) }));
					if (weight_v > strongest) {
						strongest = weight_v;
						strongest_bone = bind_bone[bind];
					}
				}
				if (strongest_bone >= 0 && (strongest_bone == hand_bone || is_metacarpal(strongest_bone)) && have_normals) {
					_palm_skin.push_back(arr({ Variant(vertices[v]), Variant(normals[v]), Variant(influences) }));
				}
				if (strongest_bone < 0 || !bone_of_finger.has(strongest_bone)) {
					continue;
				}
				Array entry = bone_of_finger[strongest_bone];
				if (!_hand_skin.has(entry[0])) {
					_hand_skin[entry[0]] = Array();
				}
				Array list = _hand_skin[entry[0]];
				list.push_back(arr({ Variant(vertices[v]), Variant(influences), entry[1], entry[2], Variant(have_normals ? normals[v] : Vector3()) }));
			}
		}
	}
	build_native_contact();
}

Dictionary PlayerHandHoldIKModifier::contact_arrays() {
	PackedVector3Array vertices;
	PackedInt32Array finger_of;
	PackedInt32Array joint_of;
	PackedInt32Array start;
	start.push_back(0);
	PackedInt32Array bone;
	PackedFloat32Array bind;
	PackedFloat32Array weight;
	PackedVector3Array normals;
	Dictionary finger_index = FINGER_INDEX();
	Array names = finger_index.keys();
	for (int n = 0; n < names.size(); n++) {
		String finger = names[n];
		Array records = _hand_skin.get(finger, Array());
		for (int r = 0; r < records.size(); r++) {
			Array record = records[r];
			vertices.push_back(Vector3(record[0]));
			normals.push_back(record.size() > 4 ? Vector3(record[4]) : Vector3());
			finger_of.push_back(int(finger_index[finger]));
			joint_of.push_back(int(record[3]));
			Array influences = record[1];
			for (int i = 0; i < influences.size(); i++) {
				Array influence = influences[i];
				bone.push_back(int(influence[0]));
				Transform3D t = influence[1];
				bind.push_back(t.basis.rows[0].x);
				bind.push_back(t.basis.rows[1].x);
				bind.push_back(t.basis.rows[2].x);
				bind.push_back(t.basis.rows[0].y);
				bind.push_back(t.basis.rows[1].y);
				bind.push_back(t.basis.rows[2].y);
				bind.push_back(t.basis.rows[0].z);
				bind.push_back(t.basis.rows[1].z);
				bind.push_back(t.basis.rows[2].z);
				bind.push_back(t.origin.x);
				bind.push_back(t.origin.y);
				bind.push_back(t.origin.z);
				weight.push_back(float(double(influence[2])));
			}
			start.push_back(bone.size());
		}
	}
	Dictionary d;
	d["vertices"] = vertices;
	d["finger_of"] = finger_of;
	d["joint_of"] = joint_of;
	d["influence_start"] = start;
	d["influence_bone"] = bone;
	d["influence_bind"] = bind;
	d["influence_weight"] = weight;
	d["normals"] = normals;
	return d;
}

void PlayerHandHoldIKModifier::build_native_contact() {
	_contact_native = Variant();
	if (_hand_skin.is_empty() || !ClassDBSingleton::get_singleton()->class_exists("HandContactNative") || !OS::get_singleton()->get_environment("HAND_NO_NATIVE").is_empty()) {
		return;
	}
	Dictionary arrays = contact_arrays();
	Variant contact_v = ClassDBSingleton::get_singleton()->instantiate("HandContactNative");
	Object *contact = contact_v;
	if (contact == nullptr) {
		return;
	}
	if (contact->has_method("skinned_normals")) {
		contact->call("setup", arrays["vertices"], arrays["finger_of"], arrays["joint_of"], arrays["influence_start"], arrays["influence_bone"], arrays["influence_bind"], arrays["influence_weight"], arrays["normals"]);
	} else {
		contact->call("setup", arrays["vertices"], arrays["finger_of"], arrays["joint_of"], arrays["influence_start"], arrays["influence_bone"], arrays["influence_bind"], arrays["influence_weight"]);
	}
	Dictionary seen;
	PackedInt32Array influence_bone = arrays["influence_bone"];
	for (int i = 0; i < influence_bone.size(); i++) {
		seen[influence_bone[i]] = true;
	}
	PackedInt32Array keys;
	Array seen_keys = seen.keys();
	for (int i = 0; i < seen_keys.size(); i++) {
		keys.push_back(int(seen_keys[i]));
	}
	_contact_bones = keys;
	_contact_native = contact_v;
}

Array PlayerHandHoldIKModifier::contact_poses(Skeleton3D *p_skel) {
	if (has_native_contact() && hh_obj(_contact_native)->has_method("poses_from")) {
		Object *contact = _contact_native;
		return contact->call("poses_from", p_skel, _contact_bones);
	}
	Array poses;
	poses.resize(p_skel->get_bone_count());
	poses.fill(Transform3D());
	for (int i = 0; i < _contact_bones.size(); i++) {
		poses[_contact_bones[i]] = p_skel->get_bone_global_pose(_contact_bones[i]);
	}
	return poses;
}

Array PlayerHandHoldIKModifier::skinned_finger(Skeleton3D *p_skel, const String &p_finger, const Dictionary &) {
	if (!has_native_contact()) {
		return arr({ Variant(PackedVector3Array()), Variant(PackedInt32Array()) });
	}
	int index = int(FINGER_INDEX()[p_finger]);
	Object *contact = _contact_native;
	return arr({ contact->call("skinned", index, contact_poses(p_skel)), contact->call("bones", index) });
}

// ---------------------------------------------------------------- the fist against the palm

void PlayerHandHoldIKModifier::relieve_fist(Skeleton3D *p_skel) {
	if (!OS::get_singleton()->get_environment("NORELIEF").is_empty()) {
		return;
	}
	Dictionary clip = palm_clipping(p_skel, default_digits());
	if (clip.is_empty()) {
		return;
	}
	Array pairs = arr({ arr({ Variant("Thumb"), Variant("Index") }), arr({ Variant("Thumb"), Variant("Middle") }), arr({ Variant("Thumb"), Variant("Ring") }),
			arr({ Variant("Index"), Variant("Middle") }), arr({ Variant("Middle"), Variant("Ring") }), arr({ Variant("Ring"), Variant("Pinky") }) });
	Dictionary thumb_clip = skin_clipping(p_skel, 0.012, pairs);
	const char *movers[3][3] = { { "Index", "Middle", "Middle" }, { "Middle", "Ring", "Ring" }, { "Ring", "Pinky", "Pinky" } };
	for (int i = 0; i < 3; i++) {
		String a = String(movers[i][0]) + ">" + movers[i][1];
		String b = String(movers[i][1]) + ">" + movers[i][0];
		double depth = Math::max(double(thumb_clip.get(a, 0.0)), double(thumb_clip.get(b, 0.0))) * 0.001;
		String mover = movers[i][2];
		if (depth > SPREAD_PRESS) {
			_fist_spread[mover] = Math::min(double(_fist_spread.get(mover, 0.0)) + SPREAD_STEP * Math::min(depth / SPREAD_PRESS, 3.0), SPREAD_MAX);
		} else if (depth <= 0.0) {
			_fist_spread[mover] = Math::max(double(_fist_spread.get(mover, 0.0)) - SPREAD_STEP * 0.1, 0.0);
		}
	}
	double thumb_outer = 0.0;
	const char *three[3] = { "Index", "Middle", "Ring" };
	for (const char *finger : three) {
		String keys[2] = { String(finger) + ">Thumb", String("Thumb>") + finger };
		for (const String &key : keys) {
			Array where = thumb_clip.get(key + String("@"), Array());
			if (where.size() == 2 && int(key.begins_with(finger) ? where[1] : where[0]) >= 1 && !tip_under_thumb(key, where, finger)) {
				thumb_outer = Math::max(thumb_outer, double(thumb_clip.get(key, 0.0)) * 0.001);
			}
		}
	}
	if (thumb_outer > FIST_THUMB_PRESS) {
		_fist_thumb_off = Math::min(_fist_thumb_off + Math::min(thumb_outer, 0.004) * 0.5, FIST_THUMB_OFF_MAX);
	} else if (thumb_outer <= 0.0) {
		_fist_thumb_off = Math::max(_fist_thumb_off - 0.0002, 0.0);
	}
	Array relief_max = FIST_RELIEF_MAX();
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger_c : four) {
		String finger = finger_c;
		Array relief = _fist_relief.get(finger, zeros3());
		Array per_bone = clip.get(finger + "_bones", zeros3());
		double over = Math::max(double(per_bone[1]) * 0.001 / FIST_CLIP_MIDDLE, double(per_bone[2]) * 0.001 / FIST_CLIP_END);
		double in_ball = 0.0;
		double under_thumb = 0.0;
		String keys[2] = { finger + ">Thumb", "Thumb>" + finger };
		for (const String &key : keys) {
			Array where = thumb_clip.get(key + String("@"), Array());
			if (where.size() == 2 && int(key.begins_with(finger) ? where[1] : where[0]) == 0) {
				in_ball = Math::max(in_ball, double(thumb_clip.get(key, 0.0)) * 0.001);
			} else if (where.size() == 2 && tip_under_thumb(key, where, finger)) {
				under_thumb = Math::max(under_thumb, double(thumb_clip.get(key, 0.0)) * 0.001);
			}
		}
		over = Math::max(over, in_ball / FIST_THUMB_PRESS);
		double thumb_over = Math::max(in_ball, under_thumb) / FIST_THUMB_PRESS;
		bool tip_only = over <= 1.0;
		over = Math::max(over, under_thumb / FIST_THUMB_PRESS);
		if (over > 1.0) {
			double step = FIST_RELIEF_STEP * Math::min(over, 3.0);
			const int all_joints[3] = { 2, 1, 0 };
			int count = tip_only ? 1 : 3;
			for (int j = 0; j < count; j++) {
				int joint = all_joints[j];
				double room = double(relief_max[joint]) - double(relief[joint]);
				if (room > 0.0) {
					relief[joint] = double(relief[joint]) + Math::min(step, room);
					break;
				}
			}
		} else if (over < 0.75 && thumb_over < 0.5) {
			const int all_joints[3] = { 2, 1, 0 };
			for (int joint : all_joints) {
				if (double(relief[joint]) > 0.0) {
					relief[joint] = Math::max(double(relief[joint]) - FIST_RELIEF_STEP * 0.25, 0.0);
					break;
				}
			}
		}
		_fist_relief[finger] = relief;
	}
}

bool PlayerHandHoldIKModifier::tip_under_thumb(const String &p_key, const Array &p_where, const String &p_finger) {
	int finger_bone = p_key.begins_with(p_finger) ? int(p_where[0]) : int(p_where[1]);
	int thumb_bone = p_key.begins_with(p_finger) ? int(p_where[1]) : int(p_where[0]);
	return finger_bone == 2 && thumb_bone >= 1;
}

Dictionary PlayerHandHoldIKModifier::palm_clipping(Skeleton3D *p_skel, const Array &p_digits) {
	ensure_hand_skin(p_skel);
	if (_palm_skin.is_empty() || _hand_skin.is_empty()) {
		return Dictionary();
	}
	Vector3 palm_n = palm_normal(p_skel, HAND_RIGHT);
	if (palm_n == Vector3()) {
		return Dictionary();
	}
	Dictionary skinning_of;
	Array surface_pair = palm_surface(p_skel, palm_n, skinning_of);
	PackedVector3Array surface_points = surface_pair[0];
	PackedVector3Array surface_normals = surface_pair[1];
	Dictionary result;
	result["palm_vertices"] = surface_points.size();
	PackedVector3Array deep_points;
	bool has_depths = has_native_contact() && hh_obj(_contact_native)->has_method("palm_depths");
	for (int i = 0; i < p_digits.size(); i++) {
		if (!has_depths) {
			continue;
		}
		String finger = p_digits[i];
		Array skin = skinned_finger(p_skel, finger, skinning_of);
		Object *contact = _contact_native;
		Dictionary found = contact->call("palm_depths", skin[0], skin[1], surface_points, surface_normals);
		PackedFloat32Array found_bones = found["per_bone"];
		result[finger] = arr({ Variant(double(found["deepest"]) * 1000.0), found["over_one"], found["over_three"] });
		result[finger + "_bones"] = arr({ Variant(found_bones[0]), Variant(found_bones[1]), Variant(found_bones[2]) });
		deep_points.append_array(PackedVector3Array(found["points"]));
	}
	result["points"] = deep_points;
	bool has_thumb = false;
	for (int i = 0; i < p_digits.size(); i++) {
		if (String(p_digits[i]) == "Thumb") {
			has_thumb = true;
		}
	}
	if (has_thumb) {
		result["thumb_in_fingers"] = thumb_into_fingers(p_skel);
	}
	return result;
}

Transform3D PlayerHandHoldIKModifier::bone_skinning(Skeleton3D *p_skel, const Array &p_influence, Dictionary &p_cache) {
	int bone = p_influence[0];
	if (!p_cache.has(bone)) {
		Transform3D bind = p_influence[1];
		p_cache[bone] = p_skel->get_bone_global_pose(bone) * bind;
	}
	return p_cache[bone];
}

Array PlayerHandHoldIKModifier::palm_surface(Skeleton3D *p_skel, const Vector3 &p_palm_n, Dictionary &p_skinning_of) {
	if (_palm_skin_bones_for != _palm_skin.size() || _palm_skin_bones.is_empty()) {
		_palm_skin_bones_for = _palm_skin.size();
		_palm_skin_bones = Array();
		Dictionary seen;
		for (int r = 0; r < _palm_skin.size(); r++) {
			Array record = _palm_skin[r];
			Array influences = record[2];
			for (int i = 0; i < influences.size(); i++) {
				Array influence = influences[i];
				if (!seen.has(influence[0])) {
					seen[influence[0]] = influence;
					_palm_skin_bones.push_back(influence);
				}
			}
		}
		_palm_surface_key = Array();
	}
	Array key = arr({ Variant(p_palm_n) });
	for (int i = 0; i < _palm_skin_bones.size(); i++) {
		key.push_back(bone_skinning(p_skel, _palm_skin_bones[i], p_skinning_of));
	}
	if (key == _palm_surface_key && !_palm_surface_cache.is_empty()) {
		return _palm_surface_cache;
	}
	PackedVector3Array surface_points;
	PackedVector3Array surface_normals;
	for (int r = 0; r < _palm_skin.size(); r++) {
		Array record = _palm_skin[r];
		Vector3 position;
		double weight_sum = 0.0;
		Vector3 normal;
		Array influences = record[2];
		for (int i = 0; i < influences.size(); i++) {
			Array influence = influences[i];
			Transform3D skinning = bone_skinning(p_skel, influence, p_skinning_of);
			position += skinning.xform(Vector3(record[0])) * double(influence[2]);
			normal += skinning.basis.xform(Vector3(record[1])) * double(influence[2]);
			weight_sum += double(influence[2]);
		}
		if (weight_sum < 0.5) {
			continue;
		}
		normal = normal.normalized();
		if (normal.dot(p_palm_n) > 0.4) {
			surface_points.push_back(position / weight_sum);
			surface_normals.push_back(normal);
		}
	}
	_palm_surface_key = key;
	_palm_surface_cache = arr({ Variant(surface_points), Variant(surface_normals) });
	return _palm_surface_cache;
}

Dictionary PlayerHandHoldIKModifier::thumb_into_fingers(Skeleton3D *p_skel) {
	ensure_hand_skin(p_skel);
	if (_hand_skin.is_empty() || !has_body()) {
		return Dictionary();
	}
	struct Segment {
		Vector3 from, to;
		double radius;
		String finger;
	};
	std::vector<Segment> segments;
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : four) {
		std::vector<Vector3> joints;
		for (int joint = 0; joint < 4; joint++) {
			int bone = bone_of(p_skel, String("RightHand") + finger + String::num_int64(joint + 1));
			if (bone >= 0) {
				joints.push_back(p_skel->get_bone_global_pose(bone).origin);
			}
		}
		for (size_t k = 0; k + 1 < joints.size(); k++) {
			segments.push_back({ joints[k], joints[k + 1], finger_radius(finger), finger });
		}
	}
	Array skin = skinned_finger(p_skel, "Thumb");
	PackedVector3Array positions = skin[0];
	PackedInt32Array bones_of_thumb = skin[1];
	double deepest = 0.0;
	String which;
	int count = 0;
	double per_bone[3] = { 0.0, 0.0, 0.0 };
	PackedVector3Array points;
	Geometry3D *geometry = Geometry3D::get_singleton();
	for (int i = 0; i < positions.size(); i++) {
		for (const Segment &segment : segments) {
			Vector3 nearest = geometry->get_closest_point_to_segment(positions[i], segment.from, segment.to);
			double depth = segment.radius - positions[i].distance_to(nearest);
			if (depth > 0.0015) {
				count++;
				points.push_back(positions[i]);
			}
			if (depth > deepest) {
				deepest = depth;
				which = segment.finger;
			}
			per_bone[bones_of_thumb[i]] = Math::max(per_bone[bones_of_thumb[i]], depth * 1000.0);
		}
	}
	Dictionary result;
	result["deepest"] = deepest * 1000.0;
	result["count"] = count;
	result["finger"] = which;
	result["points"] = points;
	result["per_bone"] = arr({ Variant(per_bone[0]), Variant(per_bone[1]), Variant(per_bone[2]) });
	return result;
}

Dictionary PlayerHandHoldIKModifier::skin_clipping(Skeleton3D *p_skel, double p_reach, const Array &p_only_pairs) {
	return skin_clip_pairs(skin_parts(p_skel, p_only_pairs), p_reach, p_only_pairs);
}

Dictionary PlayerHandHoldIKModifier::skin_parts(Skeleton3D *p_skel, const Array &p_only_pairs) {
	ensure_hand_skin(p_skel);
	Dictionary needed;
	Array pairs = p_only_pairs.is_empty() ? Array(SKIN_CLIP_PAIRS()) : p_only_pairs;
	for (int i = 0; i < pairs.size(); i++) {
		Array pair = pairs[i];
		needed[pair[0]] = true;
		needed[pair[1]] = true;
	}
	Dictionary parts;
	Dictionary skinning_of;
	Array native_poses;
	bool has_normals = has_native_contact() && hh_obj(_contact_native)->has_method("skinned_normals");
	if (has_normals) {
		native_poses = contact_poses(p_skel);
	}
	const char *five[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };
	Dictionary finger_index = FINGER_INDEX();
	for (const char *finger_c : five) {
		String finger = finger_c;
		if (!needed.has(finger)) {
			continue;
		}
		if (native_poses.is_empty()) {
			continue;
		}
		int idx = int(finger_index[finger]);
		Object *contact = _contact_native;
		parts[finger] = arr({ contact->call("skinned", idx, native_poses), contact->call("skinned_normals", idx, native_poses), contact->call("bones", idx) });
	}
	PackedVector3Array palm_positions;
	PackedVector3Array palm_normals;
	PackedInt32Array palm_joints;
	if (needed.has("Palm")) {
		for (int r = 0; r < _palm_skin.size(); r++) {
			Array record = _palm_skin[r];
			Vector3 position;
			Vector3 normal;
			double weight_sum = 0.0;
			Array influences = record[2];
			for (int i = 0; i < influences.size(); i++) {
				Array influence = influences[i];
				Transform3D skinning = bone_skinning(p_skel, influence, skinning_of);
				position += skinning.xform(Vector3(record[0])) * double(influence[2]);
				normal += skinning.basis.xform(Vector3(record[1])) * double(influence[2]);
				weight_sum += double(influence[2]);
			}
			if (weight_sum < 0.5) {
				continue;
			}
			palm_positions.push_back(position / weight_sum);
			palm_normals.push_back(normal.normalized());
			palm_joints.push_back(-1);
		}
	}
	parts["Palm"] = arr({ Variant(palm_positions), Variant(palm_normals), Variant(palm_joints) });
	return parts;
}

Dictionary PlayerHandHoldIKModifier::skin_clip_pairs(const Dictionary &p_parts, double p_reach, const Array &p_only_pairs) {
	if (!has_native_contact() || !hh_obj(_contact_native)->has_method("clip_pairs")) {
		Dictionary none;
		none["worst"] = 0.0;
		none["worst_pair"] = "";
		return none;
	}
	Object *contact = _contact_native;
	Array pairs = p_only_pairs.is_empty() ? Array(SKIN_CLIP_PAIRS()) : p_only_pairs;
	return contact->call("clip_pairs", p_parts, pairs, p_reach, SKIN_CLIP_SIDEWAYS);
}

// ---------------------------------------------------------------- the labs' views

Dictionary PlayerHandHoldIKModifier::contact_report(Skeleton3D *p_skel, double p_touch) {
	if (!_surface_real || _grip_amount < 0.5) {
		return Dictionary();
	}
	ensure_hand_skin(p_skel);
	Array touching;
	Array nearest;
	Array fingers = default_digits();
	for (int f = 0; f < fingers.size(); f++) {
		String finger = fingers[f];
		if (only_digit != "" && finger != only_digit) {
			continue;
		}
		double best_gap[3] = { HH_INF, HH_INF, HH_INF };
		Vector3 best_at[3];
		int counts[3] = { 0, 0, 0 };
		Array skin = skinned_finger(p_skel, finger);
		PackedVector3Array positions = skin[0];
		PackedInt32Array bone_of_vertex = skin[1];
		for (int i = 0; i < positions.size(); i++) {
			double gap = surface(positions[i], _grip_center, _grip_half_axis);
			int segment = bone_of_vertex[i];
			if (Math::abs(gap) <= p_touch || gap < 0.0) {
				touching.push_back(positions[i]);
				counts[segment] += 1;
			}
			if (gap < best_gap[segment]) {
				best_gap[segment] = gap;
				best_at[segment] = positions[i];
			}
		}
		for (int segment = 0; segment < 3; segment++) {
			if (best_gap[segment] != HH_INF) {
				Dictionary entry;
				entry["finger"] = finger;
				entry["bone"] = segment;
				entry["at"] = best_at[segment];
				entry["gap"] = best_gap[segment];
				entry["contacts"] = counts[segment];
				nearest.push_back(entry);
			}
		}
	}
	Dictionary result;
	result["touching"] = touching;
	result["nearest"] = nearest;
	return result;
}

Dictionary PlayerHandHoldIKModifier::grip_coverage(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis, double p_touch) {
	if (!_surface_real || p_half_axis == Vector3()) {
		return Dictionary();
	}
	ensure_hand_skin(p_skel);
	Vector3 palm_n = palm_normal(p_skel, HAND_RIGHT);
	if (_palm_skin.is_empty() || palm_n == Vector3()) {
		return Dictionary();
	}
	Vector3 axis = p_half_axis.normalized();
	std::vector<Vector3> points;
	std::vector<String> owners;
	for (int r = 0; r < _palm_skin.size(); r++) {
		Array record = _palm_skin[r];
		Vector3 position;
		double weight_sum = 0.0;
		Vector3 normal;
		Array influences = record[2];
		for (int i = 0; i < influences.size(); i++) {
			Array influence = influences[i];
			Transform3D pose = p_skel->get_bone_global_pose(int(influence[0]));
			Transform3D bind = influence[1];
			position += (pose * bind).xform(Vector3(record[0])) * double(influence[2]);
			normal += (pose.basis * bind.basis).xform(Vector3(record[1])) * double(influence[2]);
			weight_sum += double(influence[2]);
		}
		if (weight_sum >= 0.5 && normal.normalized().dot(palm_n) > 0.4) {
			points.push_back(position / weight_sum);
			owners.push_back("Palm");
		}
	}
	Array fingers = default_digits();
	for (int f = 0; f < fingers.size(); f++) {
		String finger = fingers[f];
		Array skin = skinned_finger(p_skel, finger);
		PackedVector3Array positions = skin[0];
		for (int i = 0; i < positions.size(); i++) {
			points.push_back(positions[i]);
			owners.push_back(finger);
		}
	}
	double first = HH_INF;
	double last = -HH_INF;
	std::vector<double> gaps_at;
	double thumb_bones[3] = { HH_INF, HH_INF, HH_INF };
	Array thumb_skin = skinned_finger(p_skel, "Thumb");
	PackedVector3Array thumb_positions = thumb_skin[0];
	PackedInt32Array thumb_bone_of = thumb_skin[1];
	for (int i = 0; i < thumb_positions.size(); i++) {
		int b = thumb_bone_of[i];
		thumb_bones[b] = Math::min(thumb_bones[b], surface(thumb_positions[i], p_center, p_half_axis));
	}
	for (size_t i = 0; i < points.size(); i++) {
		double gap = surface(points[i], p_center, p_half_axis);
		gaps_at.push_back(gap);
		if (gap < 0.012) {
			double along = (points[i] - p_center).dot(axis);
			first = Math::min(first, along);
			last = Math::max(last, along);
		}
	}
	if (first == HH_INF) {
		return Dictionary();
	}
	int slices = Math::max(int(Math::ceil((last - first) / COVERAGE_SLICE)), 1);
	std::vector<double> best(slices, HH_INF);
	std::vector<String> who(slices, "");
	for (size_t i = 0; i < points.size(); i++) {
		double along = (points[i] - p_center).dot(axis);
		int k = CLAMP(int((along - first) / COVERAGE_SLICE), 0, slices - 1);
		if (gaps_at[i] < best[k]) {
			best[k] = gaps_at[i];
			who[k] = owners[i];
		}
	}
	std::vector<double> palm_best(slices, HH_INF);
	for (size_t i = 0; i < points.size(); i++) {
		if (owners[i] == "Palm") {
			int k = CLAMP(int(((points[i] - p_center).dot(axis) - first) / COVERAGE_SLICE), 0, slices - 1);
			palm_best[k] = Math::min(palm_best[k], gaps_at[i]);
		}
	}
	Vector3 side_a = axis.cross(Math::abs(axis.dot(Vector3(0, 1, 0))) < 0.9 ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized();
	Vector3 side_b = axis.cross(side_a);
	Array rows;
	for (int k = 0; k < slices; k++) {
		String row;
		double along = first + (k + 0.5) * COVERAGE_SLICE;
		for (int step = 0; step < 24; step++) {
			double angle = HH_TAU * step / 24.0;
			Vector3 on_surface = p_center + axis * along + (side_a * Math::cos(angle) + side_b * Math::sin(angle)) * grip_radius;
			double nearest = HH_INF;
			for (const Vector3 &point : points) {
				nearest = Math::min(nearest, double(on_surface.distance_squared_to(point)));
			}
			nearest = Math::sqrt(nearest);
			row += nearest <= 0.0025 ? "#" : (nearest <= 0.008 ? "+" : ".");
		}
		rows.push_back(row);
	}
	int bad = 0;
	Array best_array;
	Array who_array;
	Array palm_array;
	for (int k = 0; k < slices; k++) {
		if (best[k] > p_touch) {
			bad++;
		}
		best_array.push_back(best[k]);
		who_array.push_back(who[k]);
		palm_array.push_back(palm_best[k]);
	}
	Dictionary result;
	result["thumb_bones"] = arr({ Variant(thumb_bones[0]), Variant(thumb_bones[1]), Variant(thumb_bones[2]) });
	result["slices"] = best_array;
	result["map"] = rows;
	result["who"] = who_array;
	result["palm"] = palm_array;
	result["first"] = first;
	result["last"] = last;
	result["bad"] = bad;
	return result;
}

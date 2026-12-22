#include "hand_hold_ik_skin_native_internal.h"

namespace {

bool object_ok(const Variant &p_v) {
	return p_v.get_type() == Variant::OBJECT && hh_obj(p_v) != nullptr;
}

} // namespace

// ---------------------------------------------------------------- the relaxed hand, the metacarpals

void PlayerHandHoldIKModifier::relax_hand(Skeleton3D *p_skel, const StringName &p_side, double p_amount, const Dictionary &p_held_closures) {
	if (!object_ok(_pose_native) && ClassDBSingleton::get_singleton()->class_exists("HandPoseNative")) {
		_pose_native = ClassDBSingleton::get_singleton()->instantiate("HandPoseNative");
	}
	if (!object_ok(_pose_native)) {
		return;
	}
	Dictionary inputs = relax_inputs(p_skel, p_side, p_amount, p_held_closures);
	if (inputs.is_empty()) {
		return;
	}
	Object *pose = _pose_native;
	Dictionary answer = pose->call("relax_hand", p_skel, inputs);
	debug_meta.merge(Dictionary(answer["debug_meta"]), true);
}

Dictionary PlayerHandHoldIKModifier::relax_inputs(Skeleton3D *p_skel, const StringName &p_side, double p_amount, const Dictionary &p_held_closures) {
	if (!has_body()) {
		return Dictionary();
	}
	String prefix = p_side == HAND_RIGHT ? "RightHand" : "LeftHand";
	PackedInt32Array bases;
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : four) {
		int base_bone = bone_of(p_skel, prefix + finger + "1");
		if (base_bone < 0) {
			return Dictionary();
		}
		bases.push_back(base_bone);
	}
	Dictionary relax_flexion = RELAX_FLEXION();
	Dictionary chains;
	Array order = relax_flexion.keys();
	for (int i = 0; i < order.size(); i++) {
		String finger = order[i];
		PackedInt32Array chain;
		for (int joint = 0; joint < 4; joint++) {
			int bone = bone_of(p_skel, prefix + finger + String::num_int64(joint + 1));
			if (bone >= 0) {
				chain.push_back(bone);
			}
		}
		chains[finger] = chain;
	}
	Dictionary d;
	d["order"] = order;
	d["chains"] = chains;
	d["bases"] = bases;
	d["hand"] = arm_bone(p_side, 2);
	d["side_right"] = p_side == HAND_RIGHT;
	d["amount"] = p_amount;
	d["close_amount"] = close_amount;
	d["relax_scale"] = relax_scale;
	d["reach_open"] = reach_open;
	d["grip_amount"] = _grip_amount;
	d["only_digit"] = only_digit;
	d["held_closures"] = p_held_closures;
	d["relax_flexion"] = relax_flexion;
	d["empty_fist"] = EMPTY_FIST_FLEXION();
	d["fist_flexion"] = FIST_FLEXION();
	d["relax_spread"] = RELAX_SPREAD();
	d["palm_cup"] = PALM_CUP();
	d["fist_relief"] = _fist_relief;
	d["fist_spread"] = _fist_spread;
	d["spread_extra"] = _spread_extra;
	d["cup"] = _cup;
	d["joint_extra"] = _joint_extra;
	d["metacarpals"] = _metacarpals;
	d["thumb_reach_open"] = THUMB_REACH_OPEN;
	return d;
}

void PlayerHandHoldIKModifier::warm_up() {
	if (OS::get_singleton()->get_environment("NOMETA").is_empty()) {
		add_metacarpals();
	}
	ensure_hand_skin(get_skeleton());
}

bool PlayerHandHoldIKModifier::under_neighbour(Skeleton3D *p_skel, const String &p_finger) {
	String neighbour;
	if (p_finger == "Pinky") {
		neighbour = "Ring";
	} else if (p_finger == "Ring") {
		neighbour = "Middle";
	}
	if (neighbour == "") {
		return false;
	}
	Array pairs = arr({ arr({ Variant(p_finger), Variant(neighbour) }) });
	Dictionary clip = skin_clipping(p_skel, 0.012, pairs);
	return Math::max(double(clip.get(p_finger + String(">") + neighbour, 0.0)), double(clip.get(neighbour + String(">") + p_finger, 0.0))) * 0.001 > SPREAD_PRESS;
}

bool PlayerHandHoldIKModifier::is_metacarpal(int p_bone) {
	Array keys = _metacarpals.keys();
	for (int i = 0; i < keys.size(); i++) {
		Dictionary entry = _metacarpals[keys[i]];
		if (int(entry["bone"]) == p_bone) {
			return true;
		}
	}
	return false;
}

void PlayerHandHoldIKModifier::add_metacarpals() {
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr || !_bones.has(HAND_RIGHT)) {
		return;
	}
	int hand = arm_bone(HAND_RIGHT, 2);
	Transform3D hand_rest = skel->get_bone_global_rest(hand);
	Vector3 bases[4];
	int knuckles[4];
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (int i = 0; i < 4; i++) {
		int bone = bone_of(skel, String("RightHand") + four[i] + "1");
		if (bone < 0) {
			return;
		}
		knuckles[i] = bone;
		bases[i] = skel->get_bone_global_rest(bone).origin;
	}
	Vector3 rest_normal = (bases[0] - hand_rest.origin).cross(bases[3] - hand_rest.origin).normalized();
	if (rest_normal.dot(Vector3(0, -1, 0)) < 0.0) {
		rest_normal = -rest_normal;
	}
	Vector3 across = (bases[3] - bases[0]).normalized();
	double line_at[4];
	for (int i = 0; i < 4; i++) {
		line_at[i] = (bases[i] - hand_rest.origin).dot(across);
	}
	Dictionary lines;
	const int movers[2] = { 2, 3 };
	for (int index : movers) {
		String finger = four[index];
		int knuckle = knuckles[index];
		if (skel->get_bone_parent(knuckle) != hand) {
			continue;
		}
		Vector3 pivot = (hand_rest.origin + across * line_at[index]).lerp(bases[index], METACARPAL_BASE);
		Transform3D meta_local(Basis(), hand_rest.affine_inverse().xform(pivot));
		int meta = skel->get_bone_count();
		skel->add_bone(String("RightHand") + finger + "Metacarpal");
		skel->set_bone_parent(meta, hand);
		skel->set_bone_rest(meta, meta_local);
		skel->set_bone_pose_position(meta, meta_local.origin);
		skel->set_bone_pose_rotation(meta, Quaternion());
		skel->set_bone_pose_scale(meta, Vector3(1, 1, 1));
		Transform3D knuckle_local = meta_local.affine_inverse() * skel->get_bone_rest(knuckle);
		skel->set_bone_parent(knuckle, meta);
		skel->set_bone_rest(knuckle, knuckle_local);
		skel->set_bone_pose_position(knuckle, knuckle_local.origin);
		Vector3 hinge_axis = (bases[index] - pivot).normalized().cross(rest_normal).normalized();
		Dictionary entry;
		entry["bone"] = meta;
		entry["knuckle"] = knuckle;
		entry["hinge"] = hand_rest.basis.orthonormalized().inverse().xform(hinge_axis).normalized();
		_metacarpals[finger] = entry;
		lines[finger] = arr({ Variant(pivot), Variant(bases[index]), Variant(meta) });
	}
	if (_metacarpals.is_empty()) {
		return;
	}
	String hand_name = skel->get_bone_name(hand);
	TypedArray<Node> children = skel->get_children();
	for (int c = 0; c < children.size(); c++) {
		MeshInstance3D *mesh_node = Object::cast_to<MeshInstance3D>(children[c]);
		if (mesh_node == nullptr || mesh_node->get_skin().is_null()) {
			continue;
		}
		Ref<ArrayMesh> mesh = mesh_node->get_mesh();
		if (mesh.is_null()) {
			continue;
		}
		Ref<Skin> skin = mesh_node->get_skin()->duplicate();
		int hand_bind = -1;
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			if (skin->get_bind_bone(bind) == hand || skin->get_bind_name(bind) == StringName(hand_name)) {
				hand_bind = bind;
			}
		}
		if (hand_bind < 0) {
			continue;
		}
		Transform3D bind_hand = skin->get_bind_pose(hand_bind);
		Dictionary meta_bind;
		Array meta_keys = _metacarpals.keys();
		for (int i = 0; i < meta_keys.size(); i++) {
			Dictionary entry = _metacarpals[meta_keys[i]];
			int meta = entry["bone"];
			meta_bind[meta_keys[i]] = skin->get_bind_count();
			skin->add_named_bind(skel->get_bone_name(meta), skel->get_bone_global_rest(meta).affine_inverse() * hand_rest * bind_hand);
		}
		Ref<ArrayMesh> rebuilt;
		rebuilt.instantiate();
		for (int shape = 0; shape < mesh->get_blend_shape_count(); shape++) {
			rebuilt->add_blend_shape(mesh->get_blend_shape_name(shape));
		}
		rebuilt->set_blend_shape_mode(mesh->get_blend_shape_mode());
		bool moved_any = false;
		for (int surface_index = 0; surface_index < mesh->get_surface_count(); surface_index++) {
			Array arrays = mesh->surface_get_arrays(surface_index);
			PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			if (arrays[Mesh::ARRAY_BONES].get_type() != Variant::NIL && arrays[Mesh::ARRAY_WEIGHTS].get_type() != Variant::NIL && !vertices.is_empty()) {
				PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
				PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
				int per_vertex = bones.size() / vertices.size();
				for (int v = 0; v < vertices.size(); v++) {
					int slot = -1;
					for (int k = 0; k < per_vertex; k++) {
						if (bones[v * per_vertex + k] == hand_bind && weights[v * per_vertex + k] > 0.0) {
							slot = v * per_vertex + k;
						}
					}
					if (slot < 0) {
						continue;
					}
					Vector3 at = (hand_rest * bind_hand).xform(vertices[v]);
					Dictionary shares;
					double total = 0.0;
					Array line_keys = lines.keys();
					for (int li = 0; li < line_keys.size(); li++) {
						String finger = line_keys[li];
						Array line = lines[finger];
						Vector3 axis = Vector3(line[1]) - Vector3(line[0]);
						double along = (at - Vector3(line[0])).dot(axis) / axis.length_squared();
						double lengthwise = Math::smoothstep(0.0, 0.5, along) * (1.0 - Math::smoothstep(1.1, 1.3, along));
						double place = (at - hand_rest.origin).dot(across);
						double crosswise = 0.0;
						if (finger == "Pinky") {
							crosswise = Math::smoothstep(line_at[2], line_at[3], place);
						} else {
							crosswise = hh_clamp(1.0 - Math::abs(place - line_at[2]) / Math::max(line_at[2] - line_at[1], 0.001), 0.0, 1.0) * (1.0 - Math::smoothstep(line_at[2], line_at[3], place));
						}
						double share = lengthwise * crosswise * METACARPAL_SKIN;
						if (share > 0.001) {
							shares[finger] = share;
							total += share;
						}
					}
					if (shares.is_empty()) {
						continue;
					}
					std::vector<int> free_slots;
					for (int k = 0; k < per_vertex; k++) {
						if (weights[v * per_vertex + k] <= 0.0) {
							free_slots.push_back(v * per_vertex + k);
						}
					}
					if (int(free_slots.size()) < shares.size()) {
						continue;
					}
					double hand_weight = weights[slot];
					weights[slot] = float(hand_weight * (1.0 - Math::min(total, 1.0)));
					int n = 0;
					Array share_keys = shares.keys();
					for (int si = 0; si < share_keys.size(); si++) {
						bones[free_slots[n]] = int(meta_bind[share_keys[si]]);
						weights[free_slots[n]] = float(hand_weight * double(shares[share_keys[si]]) / Math::max(total, 1.0));
						n++;
					}
					moved_any = true;
				}
				arrays[Mesh::ARRAY_BONES] = bones;
				arrays[Mesh::ARRAY_WEIGHTS] = weights;
			}
			uint32_t flags = mesh->surface_get_format(surface_index) & (Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS | Mesh::ARRAY_FLAG_USE_DYNAMIC_UPDATE);
			rebuilt->add_surface_from_arrays(mesh->surface_get_primitive_type(surface_index), arrays, mesh->surface_get_blend_shape_arrays(surface_index), Dictionary(), flags);
			rebuilt->surface_set_material(surface_index, mesh->surface_get_material(surface_index));
			rebuilt->surface_set_name(surface_index, mesh->surface_get_name(surface_index));
		}
		if (!moved_any) {
			continue;
		}
		rebuilt->set_custom_aabb(mesh->get_custom_aabb());
		mesh_node->set_mesh(rebuilt);
		mesh_node->set_skin(skin);
	}
	_hand_skin = Dictionary();
	_palm_skin = Array();
	_palm_skin_bones_for = -1;
	_palm_surface_cache = Array();
	_hand_skin_retry_at = 0;
	hand_mesh_version += 1;
}

// ---------------------------------------------------------------- the closed fist's thumb

double PlayerHandHoldIKModifier::thumb_flesh(double p_along) {
	double at = hh_clamp(p_along - 1.0, 0.0, 2.0);
	int low = int(Math::floor(Math::min(at, 1.999)));
	Array flesh = THUMB_FIST_FLESH();
	return hh_lerp(double(flesh[low]), double(flesh[low + 1]), at - low);
}

void PlayerHandHoldIKModifier::push_thumb_off_fingers(Vector3 *p, const double *p_lengths, const std::vector<FingerLine> &p_finger_lines) {
	struct Sample {
		Vector3 at;
		std::vector<int> moves;
		double along;
	};
	std::vector<Sample> samples;
	samples.push_back({ p[2], { 2 }, 2.0 });
	samples.push_back({ (p[1] + p[2]) * 0.5, { 1, 2 }, 1.5 });
	samples.push_back({ (p[2] + p[3]) * 0.5, { 2, 3 }, 2.5 });
	samples.push_back({ p[3], { 3 }, 3.0 });
	samples.push_back({ p[1].lerp(p[2], 0.25), { 1, 2 }, 1.25 });
	samples.push_back({ p[1].lerp(p[2], 0.75), { 2 }, 1.75 });
	double thumb_radius = finger_radius("Thumb");
	Geometry3D *geometry = Geometry3D::get_singleton();
	for (Sample &sample : samples) {
		Vector3 at = sample.at;
		for (const FingerLine &line : p_finger_lines) {
			Vector3 nearest = geometry->get_closest_point_to_segment(at, line.from, line.to);
			double gap = at.distance_to(nearest);
			double room = line.room - thumb_radius * FIST_THUMB_ROOM + thumb_flesh(sample.along) * FIST_THUMB_ROOM;
			if (gap < room && gap > 0.0001) {
				Vector3 push = (at - nearest) / gap * (room - gap);
				for (int index : sample.moves) {
					p[index] += push;
				}
				at += push;
			}
		}
	}
	p[2] = p[1] + (p[2] - p[1]).normalized() * p_lengths[1];
	p[3] = p[2] + (p[3] - p[2]).normalized() * p_lengths[2];
}

void PlayerHandHoldIKModifier::close_thumb(Skeleton3D *p_skel, const StringName &p_side, double p_weight) {
	if (!OS::get_singleton()->get_environment("NOFISTTHUMB").is_empty()) {
		return;
	}
	if (p_weight <= 0.0 || !has_body()) {
		return;
	}
	String prefix = p_side == HAND_RIGHT ? "RightHand" : "LeftHand";
	Vector3 normal = palm_normal(p_skel, p_side);
	HHChain chain;
	for (int joint = 0; joint < 4; joint++) {
		int bone = bone_of(p_skel, prefix + "Thumb" + String::num_int64(joint + 1));
		if (bone >= 0) {
			chain.push_back(bone);
		}
	}
	Vector3 middle_points[2];
	const char *two[2] = { "Index", "Middle" };
	for (int i = 0; i < 2; i++) {
		int second = bone_of(p_skel, prefix + two[i] + "2");
		int third = bone_of(p_skel, prefix + two[i] + "3");
		if (second < 0 || third < 0) {
			return;
		}
		middle_points[i] = (p_skel->get_bone_global_pose(second).origin + p_skel->get_bone_global_pose(third).origin) * 0.5;
	}
	if (chain.size() < 3 || normal == Vector3()) {
		return;
	}
	Vector3 original[4];
	for (size_t i = 0; i < chain.size() && i < 4; i++) {
		original[i] = p_skel->get_bone_global_pose(chain[i]).origin;
	}
	if (chain.size() == 3) {
		original[3] = virtual_tip(p_skel, chain);
	}
	Vector3 palm_centre = p_skel->get_bone_global_pose(chain[0]).origin;
	std::vector<Vector3> base_points;
	const char *four[4] = { "Index", "Middle", "Ring", "Pinky" };
	for (const char *finger : four) {
		int base_bone = bone_of(p_skel, prefix + finger + "1");
		if (base_bone >= 0) {
			base_points.push_back(p_skel->get_bone_global_pose(base_bone).origin);
		}
	}
	if (base_points.size() == 4) {
		palm_centre = (base_points[0] + base_points[1] + base_points[2] + base_points[3]) * 0.25;
	}
	Vector3 over = middle_points[0].lerp(middle_points[1], FIST_THUMB_OVER);
	Vector3 outward = normal;
	Vector3 bone_dirs;
	for (int i = 0; i < 2; i++) {
		int second = bone_of(p_skel, prefix + two[i] + "2");
		int third = bone_of(p_skel, prefix + two[i] + "3");
		bone_dirs += (p_skel->get_bone_global_pose(third).origin - p_skel->get_bone_global_pose(second).origin).normalized();
	}
	Vector3 along_bones = bone_dirs.normalized();
	Vector3 out_of_fist = over - palm_centre;
	out_of_fist -= along_bones * out_of_fist.dot(along_bones);
	if (base_points.size() == 4) {
		Vector3 across_fist = (base_points[3] - base_points[0]).normalized();
		out_of_fist -= across_fist * out_of_fist.dot(across_fist);
	}
	if (out_of_fist.length() > 0.005) {
		outward = out_of_fist.normalized();
	}
	double thumb_radius = finger_radius("Thumb");
	Vector3 target_point = over + outward * (finger_radius("Index") + thumb_radius * FIST_THUMB_OUT + _fist_thumb_off);
	double lengths[3] = { original[0].distance_to(original[1]), original[1].distance_to(original[2]), original[2].distance_to(original[3]) };
	Vector3 p[4] = { original[0], original[1], original[2], original[3] };
	Vector3 first_was = (original[1] - original[0]).normalized();
	Vector3 toward = (target_point + normal * FIST_THUMB_LIFT - original[0]).normalized();
	double angle = first_was.angle_to(toward);
	Vector3 first = angle < 0.0001 ? first_was : first_was.slerp(toward, Math::min(Math::deg_to_rad(FIST_THUMB_SWING) / angle, 1.0)).normalized();
	Vector3 knuckle = original[0] + first * lengths[0];
	if (FIST_THUMB_IP_BEND > 0.0) {
		Vector3 to_goal = target_point - original[0];
		double c = to_goal.length();
		double l0 = lengths[0], l1 = lengths[1], l2 = lengths[2];
		double wanted_reach = Math::sqrt(l1 * l1 + l2 * l2 + 2.0 * l1 * l2 * Math::cos(Math::deg_to_rad(FIST_THUMB_IP_BEND)));
		wanted_reach = hh_clamp(wanted_reach, Math::abs(c - l0) + 0.002, c + l0 - FIST_THUMB_BOW);
		if (c > 0.001) {
			Vector3 u = to_goal / c;
			double x = (l0 * l0 + c * c - wanted_reach * wanted_reach) / (2.0 * c);
			double h = Math::sqrt(Math::max(l0 * l0 - x * x, 0.0));
			Vector3 bend_way = (first_was + normal * FIST_THUMB_BOW_OUT).normalized();
			Vector3 sideways = bend_way - u * bend_way.dot(u);
			if (sideways.length_squared() > 0.000001) {
				knuckle = original[0] + u * x + sideways.normalized() * h;
				first = (knuckle - original[0]).normalized();
			}
		}
	}
	if (base_points.size() == 4) {
		Vector3 along_hand = fingers_direction(p_skel, p_side);
		Vector3 thumb_side = -(base_points[3] - base_points[0]).normalized();
		Vector3 meta_aim = FIST_THUMB_META_AIM();
		Vector3 aim_dir = (along_hand * meta_aim.x + normal * meta_aim.y + thumb_side * meta_aim.z).normalized();
		knuckle = original[0] + (knuckle - original[0]).normalized().slerp(aim_dir, FIST_THUMB_META_SHARE).normalized() * lengths[0];
		first = (knuckle - original[0]).normalized();
	}
	if (_fist_thumb_off > 0.0 && p_side == HAND_RIGHT) {
		knuckle = original[0] + (knuckle + outward * _fist_thumb_off - original[0]).normalized() * lengths[0];
	}
	Vector3 to_target = target_point - knuckle;
	double reach_len = hh_clamp(to_target.length(), Math::abs(lengths[1] - lengths[2]) + 0.001, lengths[1] + lengths[2] - 0.001);
	Vector3 direction = to_target.normalized();
	double along = (lengths[1] * lengths[1] + reach_len * reach_len - lengths[2] * lengths[2]) / (2.0 * reach_len);
	double arch = Math::sqrt(Math::max(lengths[1] * lengths[1] - along * along, 0.0));
	Vector3 away = knuckle - palm_centre;
	Vector3 bulge = away - direction * away.dot(direction);
	bulge = bulge.length_squared() > 0.000001 ? bulge.normalized() : normal;
	p[1] = knuckle;
	p[2] = knuckle + direction * along + bulge * arch;
	p[3] = p[2] + (target_point - p[2]).normalized() * lengths[2];
	std::vector<FingerLine> finger_lines;
	for (const char *finger : four) {
		std::vector<Vector3> joints;
		HHChain finger_chain;
		for (int joint = 0; joint < 4; joint++) {
			int bone = bone_of(p_skel, prefix + finger + String::num_int64(joint + 1));
			if (bone >= 0) {
				joints.push_back(p_skel->get_bone_global_pose(bone).origin);
				finger_chain.push_back(bone);
			}
		}
		if (finger_chain.size() == 3) {
			joints.push_back(virtual_tip(p_skel, finger_chain));
		}
		for (size_t k = 0; k + 1 < joints.size(); k++) {
			finger_lines.push_back({ joints[k], joints[k + 1], finger_radius(finger) + thumb_radius * FIST_THUMB_ROOM });
		}
	}
	for (int pass_index = 0; pass_index < 4; pass_index++) {
		push_thumb_off_fingers(p, lengths, finger_lines);
	}
	for (int pass_index = 0; pass_index < FIST_THUMB_PULL_PASSES; pass_index++) {
		const int joints_to_pull[2] = { 2, 3 };
		for (int joint : joints_to_pull) {
			double best_gap = 1.0;
			Vector3 best_push;
			const int line_indices[4] = { 1, 2, 4, 5 };
			for (int line_index : line_indices) {
				if (line_index >= int(finger_lines.size())) {
					continue;
				}
				const FingerLine &line = finger_lines[line_index];
				Vector3 nearest = Geometry3D::get_singleton()->get_closest_point_to_segment(p[joint], line.from, line.to);
				double gap = p[joint].distance_to(nearest) - line.room + thumb_radius * FIST_THUMB_ROOM - thumb_flesh(joint) * FIST_THUMB_LAY - _fist_thumb_off;
				if (gap < best_gap) {
					best_gap = gap;
					best_push = (nearest - p[joint]).normalized() * gap;
				}
			}
			if (best_gap > 0.0 && best_gap < FIST_THUMB_PULL_MAX) {
				p[joint] += best_push;
			}
			p[2] = p[1] + (p[2] - p[1]).normalized() * lengths[1];
			p[3] = p[2] + (p[3] - p[2]).normalized() * lengths[2];
		}
	}
	if (base_points.size() == 4) {
		Vector3 along_fingers = fingers_direction(p_skel, p_side);
		Vector3 across_hand = normal.cross(along_fingers).normalized();
		across_hand *= Math::sign(across_hand.dot(base_points[3] - base_points[0]));
		auto in_hand = [&](const Vector3 &point) -> Vector3 {
			Vector3 d = point - palm_centre;
			return (Vector3(d.dot(along_fingers), d.dot(normal), d.dot(across_hand)) * 1000.0).snapped(Vector3(1, 1, 1));
		};
		Dictionary fist;
		fist["target"] = in_hand(target_point);
		fist["over"] = in_hand(over);
		fist["index_mid"] = in_hand(middle_points[0]);
		fist["middle_mid"] = in_hand(middle_points[1]);
		fist["base"] = in_hand(p[0]);
		fist["j1"] = in_hand(p[1]);
		fist["j2"] = in_hand(p[2]);
		fist["tip"] = in_hand(p[3]);
		fist["off"] = hh_snapped(_fist_thumb_off * 1000.0, 0.1);
		debug_fist_thumb = fist;
	}
	for (int pass_index = 0; pass_index < 2; pass_index++) {
		push_thumb_off_fingers(p, lengths, finger_lines);
	}
	for (int k = 1; k < 4; k++) {
		p[k] = original[k].lerp(p[k], hh_clamp(p_weight, 0.0, 1.0));
	}
	for (int k = 0; k < 3; k++) {
		Transform3D joint_pose = p_skel->get_bone_global_pose(chain[k]);
		Vector3 from = (k + 1 < int(chain.size())) ? (p_skel->get_bone_global_pose(chain[k + 1]).origin - joint_pose.origin) : (virtual_tip(p_skel, chain) - joint_pose.origin);
		Vector3 to = p[k + 1] - joint_pose.origin;
		Vector3 axis = from.cross(to);
		if (from.length_squared() > 0.0000001 && to.length_squared() > 0.0000001 && axis.length_squared() > 0.000000001) {
			joint_pose.basis = Basis(axis.normalized(), from.angle_to(to)) * joint_pose.basis;
			p_skel->set_bone_global_pose(chain[k], joint_pose);
		}
	}
	if (!OS::get_singleton()->get_environment("FISTGAP").is_empty() && p_side == HAND_RIGHT && p_weight > 0.99 && PHYSICS_FRAMES() % 30 == 0) {
		ensure_hand_skin(p_skel);
		Array thumb_skin = skinned_finger(p_skel, "Thumb");
		PackedVector3Array thumb_positions = thumb_skin[0];
		PackedInt32Array thumb_bones = thumb_skin[1];
		Dictionary gaps;
		const char *pair_fingers[2] = { "Index", "Middle" };
		for (const char *finger : pair_fingers) {
			Array other_skin = skinned_finger(p_skel, finger);
			PackedVector3Array other = other_skin[0];
			for (int bone = 1; bone <= 2; bone++) {
				double nearest = HH_INF;
				for (int i = 0; i < thumb_positions.size(); i++) {
					if (thumb_bones[i] != bone) {
						continue;
					}
					for (int o = 0; o < other.size(); o++) {
						nearest = Math::min(nearest, double(thumb_positions[i].distance_to(other[o])));
					}
				}
				gaps[String(finger) + "_t" + String::num_int64(bone)] = hh_snapped(nearest * 1000.0, 0.1);
			}
		}
		debug_fist_gap = gaps;
	}
}

// ---------------------------------------------------------------- the item's shape

void PlayerHandHoldIKModifier::set_item_shape(const StringName &p_item_id, Object *p_model, bool p_hull_inside) {
	Node3D *model = Object::cast_to<Node3D>(p_model);
	if (model == nullptr) {
		return;
	}
	if (!object_ok(item_collider) || _item_shape_id != p_item_id) {
		if (object_ok(item_collider)) {
			Object *old = item_collider;
			Node *old_node = Object::cast_to<Node>(old);
			if (old_node != nullptr) {
				old_node->queue_free();
			}
			item_collider = Variant();
		}
		Variant built = ItemCollider::build(model, StringName(String("held_") + String(p_item_id)), p_hull_inside);
		item_collider = built;
		Node *built_node = Object::cast_to<Node>(hh_obj(built));
		if (built_node != nullptr) {
			add_child(built_node);
		}
		_collider_born = PHYSICS_FRAMES();
		_item_shape_id = p_item_id;
	}
	Transform3D model_transform = model->get_transform();
	bool moved = model_transform.origin.distance_to(item_model_local.origin) > 0.001 || (model_transform.basis.orthonormalized().get_rotation_quaternion().angle_to(item_model_local.basis.orthonormalized().get_rotation_quaternion()) > 0.01);
	if (moved && _grip_amount < 0.5) {
		_closures = Dictionary();
		_thumb_item_for = StringName();
	}
	item_model_local = model_transform;
}

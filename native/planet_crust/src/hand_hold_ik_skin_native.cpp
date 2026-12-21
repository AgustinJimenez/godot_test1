#include "hand_hold_ik_native.h"
#include "hand_hold_ik_util.h"
#include "item_collider_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

#define PHYSICS_FRAMES() (Engine::get_singleton()->get_physics_frames())

namespace {

double finger_radius(const String &p_finger) {
	return double(PlayerHandHoldIKModifier::FINGER_RADIUS()[p_finger]);
}

Array zeros3() {
	return arr({ Variant(0.0), Variant(0.0), Variant(0.0) });
}

bool object_ok(const Variant &p_v) {
	return p_v.get_type() == Variant::OBJECT && hh_obj(p_v) != nullptr;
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

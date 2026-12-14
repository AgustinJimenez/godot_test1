#include "knee_corrective_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace godot {

namespace {

struct CorrectedMesh { // (the source is kept so its id stays unique)
	Ref<ArrayMesh> source;
	Ref<ArrayMesh> result;
};


int find_bone_named(const Skeleton3D *p_skeleton, const String &p_name) {
	int found = p_skeleton->find_bone(p_name);
	if (found < 0) {
		found = p_skeleton->find_bone(p_name.replace(":", "_"));
	}
	return found;
}

const char *SHAPE_NAMES[2] = { "knee_corrective_left", "knee_corrective_right" };
const char *SIDES[2] = { "Left", "Right" };

} // namespace

void KneeCorrective::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "skeleton", "meshes"), &KneeCorrective::setup);
	ClassDB::bind_method(D_METHOD("apply"), &KneeCorrective::apply);
	ClassDB::bind_method(D_METHOD("set_amounts", "back", "front"), &KneeCorrective::set_amounts);
	ClassDB::bind_method(D_METHOD("get_flexion", "side"), &KneeCorrective::get_flexion);
}

double KneeCorrective::get_flexion(int p_side) const {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (skeleton == nullptr || p_side < 0 || p_side > 1 || knee_bone[p_side] < 0) {
		return 0.0;
	}
	const int bone = knee_bone[p_side];
	const Basis delta = skeleton->get_bone_rest(bone).basis.inverse() * skeleton->get_bone_pose(bone).basis;
	double angle = Math::rad_to_deg(delta.get_rotation_quaternion().normalized().get_angle());
	if (angle > 180.0) {
		angle = 360.0 - angle;
	}
	return angle;
}

// Returns how many meshes got the shapes.
int KneeCorrective::setup(Skeleton3D *p_skeleton, const Array &p_meshes) {
	targets.clear();
	if (p_skeleton == nullptr) {
		return 0;
	}
	skeleton_id = p_skeleton->get_instance_id();
	int up[2], leg[2], foot[2], toe[2];
	for (int s = 0; s < 2; s++) {
		const String side = SIDES[s];
		up[s] = find_bone_named(p_skeleton, "mixamorig_" + side + "UpLeg");
		leg[s] = find_bone_named(p_skeleton, "mixamorig_" + side + "Leg");
		foot[s] = find_bone_named(p_skeleton, "mixamorig_" + side + "Foot");
		toe[s] = find_bone_named(p_skeleton, "mixamorig_" + side + "ToeBase");
		knee_bone[s] = leg[s];
		if (up[s] < 0 || leg[s] < 0) {
			return 0;
		}
	}
	Vector3 knee[2], forward[2];
	for (int s = 0; s < 2; s++) {
		knee[s] = p_skeleton->get_bone_global_rest(leg[s]).origin;
		forward[s] = Vector3();
		if (foot[s] >= 0 && toe[s] >= 0) {
			Vector3 f = p_skeleton->get_bone_global_rest(toe[s]).origin - p_skeleton->get_bone_global_rest(foot[s]).origin;
			f.y = 0.0; // (the rig stands up the y axis)
			if (f.length() > 0.001) {
				forward[s] = f.normalized();
			}
		}
	}
	int added = 0;
	for (int m = 0; m < p_meshes.size(); m++) {
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>(p_meshes[m]);
		if (piece == nullptr) {
			continue;
		}
		Ref<ArrayMesh> mesh = piece->get_mesh();
		Ref<Skin> skin = piece->get_skin();
		if (mesh.is_null() || skin.is_null() || mesh->get_surface_count() != 1 || piece->find_blend_shape_by_name(SHAPE_NAMES[0]) >= 0) {
			continue;
		}
		Array arrays = mesh->surface_get_arrays(0);
		PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
		PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
		const int count = vertices.size();
		if (count == 0 || normals.size() != count || bones.size() == 0 || bones.size() % count != 0 || weights.size() != bones.size()) {
			continue;
		}
		const int stride = bones.size() / count;
		// the skeleton bone behind each bind of the skin
		std::vector<int> bone_of_bind(skin->get_bind_count(), -1);
		for (int b = 0; b < skin->get_bind_count(); b++) {
			const String bind_name = skin->get_bind_name(b);
			bone_of_bind[b] = bind_name.is_empty() ? skin->get_bind_bone(b) : find_bone_named(p_skeleton, bind_name);
		}
		// the mesh's place in the skeleton's space
		Transform3D to_skeleton;
		if (piece->get_parent() == p_skeleton) {
			to_skeleton = piece->get_transform();
		} else if (piece->is_inside_tree() && p_skeleton->is_inside_tree()) {
			to_skeleton = p_skeleton->get_global_transform().affine_inverse() * piece->get_global_transform();
		}
		const Transform3D from_skeleton = to_skeleton.affine_inverse();
		// avatars wearing this mesh with the knees in the same place share the finished mesh (the shape values stay per avatar)
		static std::map<std::string, CorrectedMesh> corrected_cache;
		const std::string cache_key = String("{0}|{1}|{2}|{3}|{4}|{5}|{6}").format(Array::make((int64_t)mesh->get_instance_id(), knee[0], knee[1], from_skeleton.origin, radius, back_amount, front_amount)).utf8().get_data();
		PackedStringArray old_names;
		for (int i = 0; i < mesh->get_blend_shape_count(); i++) {
			old_names.append(mesh->get_blend_shape_name(i));
		}
		Ref<ArrayMesh> result;
		auto cached = corrected_cache.find(cache_key);
		if (cached != corrected_cache.end()) {
			result = cached->second.result;
		}
		if (result.is_null()) {
		PackedVector3Array offsets[2];
		bool any[2] = { false, false };
		for (int s = 0; s < 2; s++) {
			offsets[s].resize(count);
			const Vector3 centre = from_skeleton.xform(knee[s]);
			const Vector3 front = forward[s] == Vector3() ? Vector3() : from_skeleton.basis.xform(forward[s]).normalized();
			for (int v = 0; v < count; v++) {
				float follow = 0.0f;
				for (int k = 0; k < stride; k++) {
					const int bind = bones[v * stride + k];
					if (bind >= 0 && bind < (int)bone_of_bind.size() && (bone_of_bind[bind] == up[s] || bone_of_bind[bind] == leg[s])) {
						follow += weights[v * stride + k];
					}
				}
				Vector3 push;
				const double d = (vertices[v] - centre).length();
				if (follow > 0.3f && d < radius) {
					const double t = 1.0 - (d / radius) * (d / radius);
					const Vector3 n = normals[v];
					double amount = back_amount;
					if (front != Vector3()) {
						const double facing = std::max(0.0, (double)n.dot(front)); // 1 over the kneecap
						amount = back_amount + (front_amount - back_amount) * facing;
					}
					push = n * (float)(amount * t * t * std::min(1.0f, (follow - 0.3f) / 0.4f));
					any[s] = true;
				}
				offsets[s][v] = push;
			}
		}
		if (!any[0] && !any[1]) {
			continue;
		}
		// the mesh again with the two shapes added (what it had kept)
		const bool relative = mesh->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
		Array shapes = mesh->surface_get_blend_shape_arrays(0);
		Array template_shape = shapes.size() > 0 ? Array(shapes[0]) : Array();
		for (int s = 0; s < 2; s++) {
			Array shape;
			shape.resize(Mesh::ARRAY_MAX);
			PackedVector3Array moved;
			moved.resize(count);
			for (int v = 0; v < count; v++) {
				moved[v] = relative ? offsets[s][v] : vertices[v] + offsets[s][v];
			}
			shape[Mesh::ARRAY_VERTEX] = moved;
			if (template_shape.size() > Mesh::ARRAY_NORMAL && template_shape[Mesh::ARRAY_NORMAL].get_type() != Variant::NIL) {
				shape[Mesh::ARRAY_NORMAL] = relative ? Variant(PackedVector3Array()) : Variant(normals);
				if (relative) {
					PackedVector3Array zero;
					zero.resize(count);
					shape[Mesh::ARRAY_NORMAL] = zero;
				}
			}
			if (template_shape.size() > Mesh::ARRAY_TANGENT && template_shape[Mesh::ARRAY_TANGENT].get_type() != Variant::NIL) {
				PackedFloat32Array tangents = arrays[Mesh::ARRAY_TANGENT];
				if (relative || tangents.size() != count * 4) {
					tangents.resize(count * 4);
					tangents.fill(0.0f);
				}
				shape[Mesh::ARRAY_TANGENT] = tangents;
			}
			shapes.push_back(shape);
		}
		result.instantiate();
		for (int i = 0; i < old_names.size(); i++) {
			result->add_blend_shape(old_names[i]);
		}
		result->add_blend_shape(SHAPE_NAMES[0]);
		result->add_blend_shape(SHAPE_NAMES[1]);
		result->set_blend_shape_mode(mesh->get_blend_shape_mode());
		const uint64_t source_format = mesh->surface_get_format(0);
		uint64_t flags = source_format & Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
		const uint64_t shifts[4] = { Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM2_SHIFT, Mesh::ARRAY_FORMAT_CUSTOM3_SHIFT };
		for (int c = 0; c < 4; c++) {
			flags |= ((source_format >> shifts[c]) & uint64_t(Mesh::ARRAY_FORMAT_CUSTOM_MASK)) << shifts[c];
		}
		result->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, shapes, Dictionary(), flags);
		if (result->get_surface_count() < 1) {
			continue;
		}
		result->surface_set_material(0, mesh->surface_get_material(0));
		PackedStringArray metas = mesh->get_meta_list();
		for (int i = 0; i < metas.size(); i++) {
			result->set_meta(StringName(metas[i]), mesh->get_meta(StringName(metas[i])));
		}
		corrected_cache[cache_key] = CorrectedMesh{ mesh, result };
		}
		// swapping the mesh may reset the shape values: the old ones are put back
		std::vector<float> kept(old_names.size());
		for (int i = 0; i < old_names.size(); i++) {
			kept[i] = piece->get_blend_shape_value(i);
		}
		piece->set_mesh(result);
		for (int i = 0; i < old_names.size(); i++) {
			piece->set_blend_shape_value(piece->find_blend_shape_by_name(old_names[i]), kept[i]);
		}
		Target target;
		target.mesh = piece->get_instance_id();
		target.shape[0] = piece->find_blend_shape_by_name(SHAPE_NAMES[0]);
		target.shape[1] = piece->find_blend_shape_by_name(SHAPE_NAMES[1]);
		targets.push_back(target);
		added++;
	}
	set_process_priority(100); // (after the animation player)
	set_process(true);
	return added;
}

void KneeCorrective::apply() {
	for (int s = 0; s < 2; s++) {
		const double flexion = get_flexion(s);
		double t = std::clamp((flexion - start_deg) / (full_deg - start_deg), 0.0, 1.0);
		t = t * t * (3.0 - 2.0 * t);
		for (Target &target : targets) {
			if (target.shape[s] < 0 || std::fabs(target.last[s] - (float)t) < 0.002f) {
				continue;
			}
			MeshInstance3D *piece = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(target.mesh));
			if (piece == nullptr) {
				continue;
			}
			if (target.shape[s] >= piece->get_blend_shape_count() || piece->get_blend_shape_count() == 0) {
				// the mesh was swapped for one without the shapes (the cloth solver bakes its own): look the shape up again, else leave it
				const int found = piece->find_blend_shape_by_name(SHAPE_NAMES[s]);
				target.shape[s] = found;
				if (found < 0) {
					continue;
				}
			}
			piece->set_blend_shape_value(target.shape[s], (float)t);
			target.last[s] = (float)t;
		}
	}
}

void KneeCorrective::_process(double) {
	apply();
}

} // namespace godot

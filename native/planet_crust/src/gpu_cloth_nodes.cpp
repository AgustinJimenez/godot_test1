// GPUClothCollider and ClothPoseTap.
#include "gpu_cloth_native.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void ClothPoseTap::_bind_methods() {
	ClassDB::bind_method(D_METHOD("move_last"), &ClothPoseTap::move_last);
	ClassDB::bind_method(D_METHOD("get_poses"), &ClothPoseTap::get_poses);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "poses", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_poses");
}

void ClothPoseTap::_process_modification_with_delta(double) {
	Skeleton3D *bones = get_skeleton();
	if (bones == nullptr) {
		return;
	}
	const int count = bones->get_bone_count();
	poses.resize(count);
	for (int i = 0; i < count; i++) {
		poses[i] = bones->get_bone_global_pose(i);
	}
}

void ClothPoseTap::move_last() {
	Skeleton3D *bones = get_skeleton();
	if (bones != nullptr && get_parent() == bones) {
		bones->move_child(this, bones->get_child_count() - 1);
	}
}

Array ClothPoseTap::get_poses() const {
	Array out;
	for (const Transform3D &pose : poses) {
		out.append(pose);
	}
	return out;
}

void GPUClothCollider::_bind_methods() {
#define GETSET(NAME)                                                                     \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &GPUClothCollider::get_##NAME);          \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &GPUClothCollider::set_##NAME);
	GETSET(shape)
	GETSET(radius)
	GETSET(height)
	GETSET(extents)
	GETSET(target)
#undef GETSET
	ClassDB::bind_method(D_METHOD("pack_collider_data", "cloth_inverse"), &GPUClothCollider::pack_collider_data);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Sphere,Capsule,Box"), "set_shape", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height"), "set_height", "get_height");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "extents"), "set_extents", "get_extents");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "target"), "set_target", "get_target");
	BIND_ENUM_CONSTANT(SPHERE);
	BIND_ENUM_CONSTANT(CAPSULE);
	BIND_ENUM_CONSTANT(BOX);
}

void GPUClothCollider::_ready() {
	if (!target.is_empty()) {
		const Node *node = get_node_or_null(target);
		tracked_id = node != nullptr ? (uint64_t)node->get_instance_id() : 0;
	}
}

// Four vec4: a box (centre, half extents and type 1, its x and y axes) or a capsule (a and radius, b and type 0; a sphere has a == b).
PackedFloat32Array GPUClothCollider::pack_collider_data(const Transform3D &p_cloth_inv) const {
	PackedFloat32Array data;
	data.resize(16);
	data.fill(0.0f);
	const Node3D *tracked = tracked_id != 0 ? Object::cast_to<Node3D>(ObjectDB::get_instance(tracked_id)) : nullptr;
	const Transform3D at = tracked != nullptr ? tracked->get_global_transform() : get_global_transform();
	const Vector3 centre = p_cloth_inv.xform(at.origin);
	const Basis turned = p_cloth_inv.basis * at.basis;
	auto put = [&data](int offset, const Vector3 &v) {
		data.set(offset, v.x);
		data.set(offset + 1, v.y);
		data.set(offset + 2, v.z);
	};
	if (shape == BOX) {
		put(0, centre);
		put(4, extents);
		data.set(7, 1.0f);
		put(8, turned.xform(Vector3(1, 0, 0)).normalized());
		put(12, turned.xform(Vector3(0, 1, 0)).normalized());
		return data;
	}
	Vector3 a = centre;
	Vector3 b = centre;
	if (shape == CAPSULE) {
		const double half = MAX((height * 0.5) - radius, 0.0);
		const Vector3 up = turned.xform(Vector3(0, 1, 0)).normalized();
		a = centre - up * (real_t)half;
		b = centre + up * (real_t)half;
	}
	put(0, a);
	data.set(3, (float)radius);
	put(4, b);
	return data;
}

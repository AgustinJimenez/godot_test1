#include "foot_ik_trace_writer_native.h"

#include <godot_cpp/classes/file_access.hpp>

using namespace godot;

namespace {
constexpr int COMPACT_INTERVAL = 300;
constexpr const char *BODY_CHAIN_ROLES[] = { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder", "RightArm",
	"RightForeArm", "RightHand" };

Vector3 degrees(const Basis &p_basis) {
	return p_basis.get_euler() * (180.0 / Math_PI);
}
} // namespace

void FootIkTraceWriter::capture(const String &p_line) {
	lines.push_back(p_line);
	if (lines.size() > maximum_lines) {
		lines.pop_front();
	}
	captured++;
	const bool rewrite = captured == 1 || (lines.size() == maximum_lines && captured % COMPACT_INTERVAL == 0);
	const Ref<FileAccess> file = FileAccess::open(path, rewrite ? FileAccess::WRITE : FileAccess::READ_WRITE);
	if (file.is_null()) {
		return;
	}
	if (rewrite) {
		for (const String &line : lines) {
			file->store_line(line);
		}
	} else {
		file->seek_end();
		file->store_line(p_line);
	}
}

Dictionary FootIkTraceWriter::capture_joint_transforms(const Dictionary &p_probes) {
	Dictionary result;
	const Array names = p_probes.keys();
	for (int i = 0; i < names.size(); i++) {
		const Node3D *probe = Object::cast_to<Node3D>(p_probes[names[i]]);
		if (probe == nullptr) {
			continue;
		}
		const Transform3D at = probe->get_global_transform();
		Dictionary joint;
		joint["position"] = at.origin;
		joint["scale"] = at.basis.get_scale();
		joint["rotation_deg"] = degrees(at.basis);
		joint["rotation_quaternion"] = at.basis.orthonormalized().get_rotation_quaternion();
		result[names[i]] = joint;
	}
	return result;
}

Dictionary FootIkTraceWriter::measure_bone_lengths(const Dictionary &p_joints, const Dictionary &p_references) {
	const double upper_reference = p_references.get("upper", 0.0), lower_reference = p_references.get("lower", 0.0);
	double upper = 0.0, lower = 0.0;
	if (p_joints.has("hip") && p_joints.has("knee") && p_joints.has("foot")) {
		const auto place = [&](const char *p_name) { return (Vector3)((Dictionary)p_joints[p_name])["position"]; };
		upper = place("hip").distance_to(place("knee"));
		lower = place("knee").distance_to(place("foot"));
	}
	Dictionary result;
	result["upper"] = upper;
	result["upper_reference"] = upper_reference;
	result["upper_ratio"] = upper_reference > 0.0 ? upper / upper_reference : 0.0;
	result["lower"] = lower;
	result["lower_reference"] = lower_reference;
	result["lower_ratio"] = lower_reference > 0.0 ? lower / lower_reference : 0.0;
	return result;
}

Dictionary FootIkTraceWriter::capture_body_chain(const PlayerBody *p_body) {
	Dictionary result;
	const Skeleton3D *skeleton = p_body->skeleton;
	if (skeleton == nullptr) {
		return result;
	}
	const Transform3D body = p_body->get_global_transform(), body_inverse = body.affine_inverse();
	for (const char *role : BODY_CHAIN_ROLES) {
		const int bone = skeleton->find_bone(p_body->resolve_bone_name(role));
		if (bone < 0) {
			continue;
		}
		const Transform3D visual = p_body->get_visual_bone_global_pose(bone), world = body * visual;
		const Basis relative = (body_inverse.basis * world.basis).orthonormalized();
		const int parent = skeleton->get_bone_parent(bone);
		double length = 0.0, rest_length = 0.0;
		StringName parent_name;
		if (parent >= 0) {
			parent_name = skeleton->get_bone_name(parent);
			length = visual.origin.distance_to(p_body->get_visual_bone_global_pose(parent).origin);
			rest_length = skeleton->get_bone_global_rest(bone).origin.distance_to(skeleton->get_bone_global_rest(parent).origin);
		}
		Dictionary joint;
		joint["position"] = world.origin;
		joint["root_relative_position"] = body_inverse.xform(world.origin);
		joint["scale"] = world.basis.get_scale();
		joint["rotation_deg"] = degrees(world.basis);
		joint["rotation_quaternion"] = world.basis.orthonormalized().get_rotation_quaternion();
		joint["root_relative_rotation_deg"] = degrees(relative);
		joint["root_relative_rotation_quaternion"] = relative.get_rotation_quaternion();
		joint["parent_bone"] = parent_name;
		joint["parent_length"] = length;
		joint["parent_rest_length"] = rest_length;
		joint["parent_length_ratio"] = rest_length > 0.0 ? length / rest_length : 0.0;
		result[role] = joint;
	}
	return result;
}

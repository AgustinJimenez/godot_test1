#include "lab_hand_skin_native.h"

#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

namespace godot {

const char *const LAB_DIGITS[5] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };

bool lab_is_finger(const String &p_part) {
	return p_part != "Thumb" && p_part != "Palm";
}

String lab_hand_part(const String &p_bone_name) {
	for (const char *digit : LAB_DIGITS) {
		if (p_bone_name.contains(digit) && !p_bone_name.contains("Metacarpal")) { // (a metacarpal's skin is the palm's)
			return digit;
		}
	}
	return "Palm";
}

namespace {
double to_segment(const Vector3 &p_at, const Vector3 &p_a, const Vector3 &p_b) {
	return p_at.distance_to(Geometry3D::get_singleton()->get_closest_point_to_segment(p_at, p_a, p_b));
}

double degrees_of_sine(double p_sine) {
	return Math::rad_to_deg(Math::asin(CLAMP(p_sine, -1.0, 1.0)));
}
} // namespace

int LabHandSkin::bone(const String &p_role) const {
	return player == nullptr ? -1 : player->skeleton->find_bone(player->body->resolve_bone_name(StringName(p_role)));
}

void LabHandSkin::read(Player *p_player, const Ref<Mesh> &p_body, const Ref<Skin> &p_skin) {
	player = p_player;
	vertices.clear();
	bones.clear();
	const Skeleton3D *skeleton = player->skeleton;
	std::vector<int> stack = { bone("RightHand") };
	while (!stack.empty()) {
		const int at = stack.back();
		stack.pop_back();
		bones.insert(at);
		for (const int child : skeleton->get_bone_children(at)) {
			stack.push_back(child);
		}
	}
	if (p_body.is_null() || p_skin.is_null()) {
		return;
	}
	std::vector<int> bone_of; // bind -> bone
	for (int bind = 0; bind < p_skin->get_bind_count(); bind++) {
		const int direct = p_skin->get_bind_bone(bind);
		bone_of.push_back(direct >= 0 ? direct : skeleton->find_bone(p_skin->get_bind_name(bind)));
	}
	const Array arrays = p_body->surface_get_arrays(0);
	const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array binds = arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	const int64_t each = binds.size() / points.size();
	for (int64_t v = 0; v < points.size(); v++) {
		Vertex vertex;
		vertex.rest = points[v];
		double in_hand = 0.0, most = 0.0;
		int heaviest = -1;
		for (int64_t k = v * each; k < (v + 1) * each; k++) {
			const double weight = weights[k];
			if (weight <= 0.0) {
				continue;
			}
			const int at = bone_of[binds[k]];
			vertex.influences.push_back({ at, p_skin->get_bind_pose(binds[k]), weight });
			in_hand += bones.count(at) ? weight : 0.0;
			if (weight > most) {
				most = weight;
				heaviest = at;
			}
		}
		if (in_hand >= 0.5) {
			vertex.part = lab_hand_part(skeleton->get_bone_name(heaviest));
			vertices.push_back(vertex);
		}
	}
}

void LabHandSkin::keep_pose() {
	if (player == nullptr) {
		return; // (nothing is read yet)
	}
	const Skeleton3D *skeleton = player->skeleton;
	for (const int at : bones) {
		pose[at] = skeleton->get_bone_global_pose(at);
	}
	const int forearm = bone("RightForeArm");
	if (forearm >= 0) {
		pose[forearm] = skeleton->get_bone_global_pose(forearm);
	}
}

bool LabHandSkin::place(const Vertex &p_vertex, Vector3 &r_at) const {
	Vector3 sum;
	double weights = 0.0;
	for (const Influence &influence : p_vertex.influences) {
		const auto found = pose.find(influence.bone);
		if (found != pose.end()) {
			sum += found->second.xform(influence.bind.xform(p_vertex.rest)) * influence.weight;
			weights += influence.weight;
		}
	}
	r_at = sum / MAX(weights, 0.0001);
	return weights >= 0.5;
}

LabHandSkin::Frame LabHandSkin::frame() const {
	Frame out;
	if (player == nullptr || pose.empty()) {
		return out;
	}
	const Skeleton3D *skeleton = player->skeleton;
	const int hand = bone("RightHand");
	Vector3 knuckles;
	for (const char *digit : LAB_DIGITS) {
		if (lab_is_finger(digit)) {
			const int at = digit_bone(digit, 1);
			if (!posed(at) || !posed(hand)) {
				return out;
			}
			knuckles += pose.at(at).origin * 0.25;
		}
	}
	const Transform3D rest = skeleton->get_bone_global_rest(hand), now = pose.at(hand);
	Vector3 normal = (skeleton->get_bone_global_rest(digit_bone("Index", 1)).origin - rest.origin).cross(skeleton->get_bone_global_rest(digit_bone("Pinky", 1)).origin - rest.origin).normalized();
	normal = normal.y > 0.0 ? -normal : normal; // (the palm's side: the rest pose has the palms down)
	const Basis world = skeleton->get_global_transform().basis;
	out.known = true;
	out.normal = world.xform(now.basis.orthonormalized().xform(rest.basis.orthonormalized().inverse().xform(normal))).normalized();
	out.fingers = world.xform(knuckles - now.origin).normalized();
	return out;
}

Vector2 LabHandSkin::wrist_bend() const {
	Vector3 at[6];
	const char *roles[] = { "RightForeArm", "RightHand", "RightHandIndex1", "RightHandMiddle1", "RightHandRing1", "RightHandPinky1" };
	for (int i = 0; i < 6; i++) {
		const int one = bone(roles[i]);
		if (!posed(one)) {
			return Vector2();
		}
		at[i] = pose.at(one).origin;
	}
	const Vector3 wrist = at[1], forearm = (wrist - at[0]).normalized(), fingers = ((at[2] + at[3] + at[4] + at[5]) * 0.25 - wrist).normalized();
	const Vector3 normal = (at[5] - wrist).cross(at[2] - wrist).normalized(), side = normal.cross(forearm).normalized();
	return Vector2(Math::rad_to_deg(Math::atan2(fingers.dot(normal), fingers.dot(forearm))), Math::rad_to_deg(Math::atan2(fingers.dot(side), fingers.dot(forearm))));
}

Vector4 LabHandSkin::arm_angles() const {
	if (player == nullptr) {
		return Vector4();
	}
	const Skeleton3D *skeleton = player->skeleton;
	const int shoulder = bone("RightArm"), elbow = bone("RightForeArm"), chest = bone("Spine2");
	if (shoulder < 0 || chest < 0 || !posed(elbow)) {
		return Vector4();
	}
	const Vector3 arm = (pose.at(elbow).origin - skeleton->get_bone_global_pose(shoulder).origin).normalized(), ahead = player->get_global_basis().get_column(2);
	const Basis to_local = skeleton->get_global_transform().basis.orthonormalized().inverse();
	const Basis turned = skeleton->get_bone_global_pose(chest).basis.orthonormalized() * skeleton->get_bone_global_rest(chest).basis.orthonormalized().inverse();
	const Vector3 front = turned.xform(to_local.xform(Vector3(-ahead.x, 0.0, -ahead.z)).normalized()).normalized(), up = turned.xform(to_local.xform(Vector3(0, 1, 0))).normalized(), right = front.cross(up).normalized();
	const double out = degrees_of_sine(arm.dot(right));
	return Vector4(MAX(degrees_of_sine(-arm.dot(front)), 0.0), MAX(degrees_of_sine(arm.dot(up)), 0.0), MAX(out, 0.0), MAX(-out, 0.0));
}

// --- the flesh ---

// Per digit, for every vertex, its distance to the segment of the bone that moves it most, now against the bind pose. The order of the vertices does not depend on the pose.
std::map<String, std::vector<double>> LabHandSkin::thicknesses() {
	std::map<String, std::vector<double>> out;
	if (pose.empty()) {
		return out;
	}
	if (chains.empty()) {
		std::map<int, Vector3> bound;
		for (const Vertex &vertex : vertices) {
			for (const Influence &influence : vertex.influences) {
				bound[influence.bone] = influence.bind.affine_inverse().origin;
			}
		}
		for (const char *digit : LAB_DIGITS) {
			for (int joint = 1; joint <= 4; joint++) {
				const int at = digit_bone(digit, joint);
				if (at >= 0) {
					chains[digit].bones.push_back(at);
					chains[digit].bound.push_back(bound.count(at) ? bound[at] : player->skeleton->get_bone_global_rest(at).origin);
				}
			}
		}
	}
	for (const Vertex &vertex : vertices) {
		const auto chain = chains.find(vertex.part);
		if (chain == chains.end()) {
			continue;
		}
		const std::vector<int> &line = chain->second.bones;
		int joint = -1;
		double most = 0.0;
		for (const Influence &influence : vertex.influences) {
			const auto found = std::find(line.begin(), line.end(), influence.bone);
			if (influence.weight > most && found != line.end()) {
				most = influence.weight;
				joint = found - line.begin();
			}
		}
		joint = joint + 1 < (int)line.size() ? joint : joint - 1; // (the end bone: the segment before it)
		if (joint < 0) {
			continue;
		}
		const double rest = to_segment(vertex.rest, chain->second.bound[joint], chain->second.bound[joint + 1]);
		Vector3 at;
		if (rest >= 0.004 && posed(line[joint]) && posed(line[joint + 1]) && place(vertex, at)) {
			out[vertex.part].push_back(to_segment(at, pose[line[joint]].origin, pose[line[joint + 1]].origin) / rest);
		}
	}
	return out;
}

String LabHandSkin::deformation() {
	const std::map<String, std::vector<double>> now = thicknesses();
	if (now.empty() || extended.empty()) {
		return "(no extended-hand measure yet)";
	}
	String line;
	bool deformed = false;
	for (const char *digit : LAB_DIGITS) {
		const auto found = now.find(digit);
		const std::vector<double> &base = extended[digit];
		if (found == now.end() || base.size() != found->second.size() || base.empty()) {
			continue;
		}
		std::vector<double> values;
		int bad = 0;
		for (size_t i = 0; i < base.size(); i++) {
			values.push_back(found->second[i] / MAX(base[i], 0.05));
			bad += values.back() < 0.75 || values.back() > 1.35 ? 1 : 0;
		}
		std::sort(values.begin(), values.end());
		const double share = (double)bad / values.size();
		const bool flagged = share > 0.03 || values[0] < 0.5;
		deformed = deformed || flagged;
		line += vformat("  %s min %.2f p5 %.2f max %.2f bad %.0f%%%s", digit, values[0], values[(size_t)(values.size() * 0.05)], values.back(), share * 100.0, flagged ? " !" : "");
	}
	return (deformed ? "DEFORMED" : "ok") + line;
}

void LabHandSkin::print_radii() const {
	const Skeleton3D *skeleton = player->skeleton;
	const auto rest = [&](int p_bone) { return skeleton->get_bone_global_rest(p_bone).origin; };
	const Vector3 wrist = rest(bone("RightHand"));
	std::map<String, std::vector<Vector3>> lines;
	Vector3 knuckles;
	for (const char *digit : LAB_DIGITS) {
		std::vector<Vector3> &line = lines[digit];
		line.push_back(wrist);
		for (int joint = 1; joint <= 3; joint++) {
			line.push_back(rest(digit_bone(digit, joint)));
		}
		line.push_back(line[3] + (line[3] - line[2]) * 0.7); // the tip
		knuckles += lab_is_finger(digit) ? line[1] * 0.25 : Vector3();
	}
	Vector3 normal = (lines["Index"][1] - wrist).cross(lines["Pinky"][1] - wrist).normalized();
	normal = normal.y > 0.0 ? -normal : normal;
	std::map<String, std::vector<double>> found; // mm: a digit's skin to its bone line; the palm's over the plane of the wrist and the knuckles
	for (const Vertex &vertex : vertices) {
		double value = (vertex.rest - (wrist + knuckles) * 0.5).dot(normal);
		if (vertex.part != "Palm") {
			const std::vector<Vector3> &line = lines[vertex.part];
			value = INFINITY;
			for (int k = 0; k < 4; k++) {
				value = MIN(value, to_segment(vertex.rest, line[k], line[k + 1]));
			}
		}
		found[vertex.part].push_back(value * 1000.0);
	}
	for (auto &entry : found) {
		std::vector<double> &values = entry.second;
		std::sort(values.begin(), values.end());
		UtilityFunctions::print(vformat("SKIN_RADIUS %s: n=%d min=%.1fmm median=%.1fmm p90=%.1fmm max=%.1fmm", entry.first, (int)values.size(), values[0], values[values.size() / 2], values[(size_t)(values.size() * 0.9)], values.back()));
	}
}

} // namespace godot

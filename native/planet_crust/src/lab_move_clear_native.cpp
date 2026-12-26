#include "lab_move_clear_native.h"

#include "lab_walk_clips_native.h"

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/skin_reference.hpp>

#include <algorithm>

using namespace godot;

namespace {
constexpr double AIR = 0.008, SOFT = 0.018; // m left between them; m before that where it begins to give
constexpr double ENDS = 0.03; // m from the end of a segment over which it lets go
constexpr double FROM_SHOULDER = 0.5, RESTS = 0.030; // of the upper arm: over that it rests on the side of the chest as anyone's does; m the flesh and the shirt give under the rest of it
constexpr double BEFORE = 0.09; // m ahead of the middle of the trunk from where an arm is to be out of it by the nearest way: further back only by its own side, never behind him, or a hand that swings from back to front would jump through him
constexpr double OVER = 0.07; // m
constexpr int TRUNK = 4;
constexpr int FEW = 90, ROUNDS = 18;

// 0 to 3 up the trunk, then each thigh and its shin, as the segments; then the arms.
constexpr int PARTS = TRUNK + 6, ARMS = TRUNK + 4;

int part_of(const String &p_bone) {
	constexpr const char *UP[TRUNK] = { "Hips", "Spine", "Spine1", "Spine2" };
	for (int i = 0; i < TRUNK; i++) {
		if (p_bone == String(UP[i])) {
			return i;
		}
	}
	for (int side = 0; side < 2; side++) {
		const String name = WALK_SIDES[side];
		if (p_bone.begins_with(name + String("UpLeg"))) {
			return TRUNK + side * 2;
		}
		if (p_bone.begins_with(name + String("Leg"))) {
			return TRUNK + 1 + side * 2;
		}
		if (p_bone.begins_with(name + String("Arm")) || p_bone.begins_with(name + String("ForeArm")) || p_bone.begins_with(name + String("Hand"))) {
			return ARMS + side;
		}
	}
	return -1;
}

} // namespace

Vector3 MoveBody::posed(const Point &p_point, const std::vector<Transform3D> &p_poses) {
	Vector3 at;
	for (const Influence &one : p_point.influences) {
		at += p_poses[one.bone].xform(one.at) * one.weight;
	}
	return at;
}

void MoveBody::add_segment(const Skeleton3D *p_skeleton, const char *p_from, const char *p_to, bool p_trunk, double p_below, double p_above) {
	Segment segment;
	segment.bone = walk_bone(p_skeleton, p_from);
	const int to = walk_bone(p_skeleton, p_to);
	ERR_FAIL_COND(segment.bone < 0 || to < 0);
	const Vector3 way = p_skeleton->get_bone_global_rest(segment.bone).affine_inverse().xform(p_skeleton->get_bone_global_rest(to).origin);
	segment.trunk = p_trunk;
	segment.axis = way.normalized();
	segment.u = segment.axis.cross(Math::abs(segment.axis.x) < 0.7 ? Vector3(1, 0, 0) : Vector3(0, 0, 1)).normalized();
	segment.v = segment.axis.cross(segment.u);
	const Basis own = p_skeleton->get_bone_global_rest(segment.bone).basis.inverse();
	const auto across = [&](const Vector3 &p_way) { return (p_way - segment.axis * segment.axis.dot(p_way)).normalized(); };
	segment.left = across(own.xform(Vector3(1, 0, 0)));
	segment.front = across(own.xform(Vector3(0, 0, 1)));
	segment.low = -p_below;
	segment.high = MIN(way.length() + p_above, segment.low + Segment::HIGH * Segment::STEP);
	segments.push_back(segment);
}

bool MoveBody::prepare(Node3D *p_character, const Skeleton3D *p_skeleton) {
	std::vector<Transform3D> rest;
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		rest.push_back(p_skeleton->get_bone_global_rest(bone));
	}
	for (int side = 0; side < 2; side++) {
		arms[side].upper = walk_bone(p_skeleton, String(WALK_SIDES[side]) + "Arm");
		arms[side].lower = walk_bone(p_skeleton, String(WALK_SIDES[side]) + "ForeArm");
		if (arms[side].upper < 0 || arms[side].lower < 0) {
			return false;
		}
	}
	const TypedArray<Node> meshes = p_character->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < meshes.size(); i++) {
		const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(meshes[i]);
		if (!mesh->is_visible() || mesh->get_mesh().is_null() || mesh->get_skin_reference().is_null() || mesh->get_skin_reference()->get_skin().is_null()) {
			continue;
		}
		const Ref<Skin> skin_of = mesh->get_skin_reference()->get_skin();
		std::vector<int> bone_of, part;
		for (int bind = 0; bind < skin_of->get_bind_count(); bind++) {
			const int direct = skin_of->get_bind_bone(bind), bone = direct >= 0 ? direct : p_skeleton->find_bone(skin_of->get_bind_name(bind));
			bone_of.push_back(bone);
			part.push_back(bone >= 0 ? part_of(walk_bone_name(p_skeleton, bone)) : -1);
		}
		for (int surface = 0; surface < mesh->get_mesh()->get_surface_count(); surface++) {
			const Array arrays = mesh->get_mesh()->surface_get_arrays(surface);
			const PackedVector3Array vertices = walk_shown_vertices(mesh, surface, arrays[Mesh::ARRAY_VERTEX]);
			const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
			const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
			if (vertices.is_empty() || bones.is_empty() || weights.is_empty()) {
				continue;
			}
			const int64_t each = bones.size() / vertices.size();
			for (int64_t v = 0; v < vertices.size(); v++) {
				Point point;
				double of[PARTS] = {}, total = 0.0;
				for (int64_t slot = v * each; slot < (v + 1) * each; slot++) {
					const int bind = bones[slot];
					if (weights[slot] <= 0.0f || bind < 0 || bind >= (int)bone_of.size() || bone_of[bind] < 0) {
						continue;
					}
					point.influences.push_back({ bone_of[bind], weights[slot], skin_of->get_bind_pose(bind).xform(vertices[v]) });
					total += weights[slot];
					if (part[bind] >= 0) {
						of[part[bind]] += weights[slot];
					}
				}
				if (total <= 0.0) {
					continue;
				}
				for (Influence &one : point.influences) {
					one.weight /= total;
				}
				Point any = point;
				any.part = std::max_element(point.influences.begin(), point.influences.end(), [](const Influence &p_a, const Influence &p_b) { return p_a.weight < p_b.weight; })->bone;
				whole.push_back(any);
				const int most = (int)(std::max_element(of, of + PARTS) - of);
				if (of[most] < (most < ARMS ? 0.3 : 0.9) * total) {
					continue;
				}
				if (most < ARMS) {
					point.part = most;
					skin.push_back(point);
					continue;
				}
				Arm &arm = arms[most - ARMS];
				const Vector3 from = rest[arm.upper].origin, way = rest[arm.lower].origin - from;
				const double along = (posed(point, rest) - from).dot(way) / way.length_squared();
				if (along > FROM_SHOULDER) {
					point.part = along > 1.0 ? 1 : 0;
					arm.points.push_back(point);
				}
			}
		}
	}
	add_segment(p_skeleton, "Hips", "Spine", true, 0.12, 0.03);
	add_segment(p_skeleton, "Spine", "Spine1", true, 0.03, 0.03);
	add_segment(p_skeleton, "Spine1", "Spine2", true, 0.03, 0.03);
	add_segment(p_skeleton, "Spine2", "Neck", true, 0.03, 0.08);
	for (int side = 0; side < 2; side++) {
		const CharString upper = (String(WALK_SIDES[side]) + "UpLeg").utf8(), lower = (String(WALK_SIDES[side]) + "Leg").utf8(), foot = (String(WALK_SIDES[side]) + "Foot").utf8();
		add_segment(p_skeleton, upper.get_data(), lower.get_data(), false, 0.0, 0.04);
		add_segment(p_skeleton, lower.get_data(), foot.get_data(), false, 0.04, 0.0);
		// the few: each the one furthest from those before it
		Arm &arm = arms[side];
		if (arm.points.empty()) {
			return false;
		}
		std::vector<Vector3> at;
		for (const Point &point : arm.points) {
			at.push_back(posed(point, rest));
		}
		std::vector<double> off(at.size(), INFINITY);
		int next = 0;
		for (int i = 0; i < MIN(FEW, (int)at.size()); i++) {
			arm.few.push_back(next);
			for (size_t p = 0; p < at.size(); p++) {
				off[p] = MIN(off[p], (double)at[p].distance_squared_to(at[arm.few.back()]));
			}
			next = (int)(std::max_element(off.begin(), off.end()) - off.begin());
		}
	}
	fit(rest);
	return !skin.empty();
}

void MoveBody::fit(const std::vector<Transform3D> &p_poses) {
	std::vector<Transform3D> back;
	for (Segment &segment : segments) {
		back.push_back(p_poses[segment.bone].affine_inverse());
		std::fill(&segment.reach[0][0], &segment.reach[0][0] + Segment::HIGH * Segment::ROUND, 0.0f);
	}
	for (const Point &point : skin) {
		const Vector3 at = posed(point, p_poses);
		for (size_t s = 0; s < segments.size(); s++) {
			Segment &segment = segments[s];
			if (segment.trunk ? point.part >= TRUNK || Math::abs(point.part - (int)s) > 1 : point.part != (int)s) { // (of the trunk its neighbours too: bent, one goes on into the next)
				continue;
			}
			const Vector3 own = back[s].xform(at);
			const double along = own.dot(segment.axis);
			if (along < segment.low || along >= segment.high) {
				continue;
			}
			const double x = own.dot(segment.u), y = own.dot(segment.v);
			const int row = CLAMP((int)((along - segment.low) / Segment::STEP), 0, Segment::HIGH - 1), slice = (int)Math::floor(Math::fposmod(Math::atan2(y, x) / Math_TAU, 1.0) * Segment::ROUND) % Segment::ROUND;
			segment.reach[row][slice] = MAX(segment.reach[row][slice], (float)Math::sqrt(x * x + y * y));
		}
	}
	for (Segment &segment : segments) { // (where no point fell: as its neighbours)
		for (int row = 0; row < Segment::HIGH; row++) {
			float was[Segment::ROUND];
			std::copy(segment.reach[row], segment.reach[row] + Segment::ROUND, was);
			for (int slice = 0; slice < Segment::ROUND; slice++) {
				for (int off = 1; off <= 3 && segment.reach[row][slice] == 0.0f; off++) {
					segment.reach[row][slice] = MAX(was[(slice + off) % Segment::ROUND], was[(slice + Segment::ROUND - off) % Segment::ROUND]);
				}
			}
		}
	}
}

double MoveBody::Segment::outline(double p_along, double p_angle) const {
	const int rows = MIN((int)Math::ceil((high - low) / STEP), HIGH);
	const double row = CLAMP((p_along - low) / STEP - 0.5, 0.0, rows - 1.0), slice = Math::fposmod(p_angle / Math_TAU, 1.0) * ROUND - 0.5 + ROUND;
	const int r0 = (int)row, r1 = MIN(r0 + 1, rows - 1), s0 = (int)slice % ROUND, s1 = (s0 + 1) % ROUND;
	const double across = slice - Math::floor(slice);
	return Math::lerp(Math::lerp((double)reach[r0][s0], (double)reach[r0][s1], across), Math::lerp((double)reach[r1][s0], (double)reach[r1][s1], across), row - r0);
}

double MoveBody::inside(const Vector3 &p_at, const std::vector<Transform3D> &p_back, int p_side, Vector3 *r_way, int *r_segment) const {
	double most = -INFINITY;
	for (size_t s = 0; s < segments.size(); s++) {
		const Segment &segment = segments[s];
		const Vector3 own = p_back[s].xform(p_at);
		const double along = own.dot(segment.axis);
		if (along <= segment.low || along >= segment.high) {
			continue;
		}
		const double x = own.dot(segment.u), y = own.dot(segment.v), off = Math::sqrt(x * x + y * y), reach = segment.outline(along, Math::atan2(y, x));
		if (off > 0.4 || reach <= 0.0) {
			continue;
		}
		double depth = reach - off;
		if (r_way == nullptr) {
			if (depth > most) {
				most = depth;
				*r_segment = (int)s;
			}
			continue;
		}
		Vector3 way = off > 1e-5 ? (segment.u * x + segment.v * y) / off : segment.u;
		if (segment.trunk) {
			const Vector3 aside = segment.left * (p_side == 0 ? 1.0 : -1.0);
			const double before = Math::smoothstep(0.0, BEFORE, (double)own.dot(segment.front));
			depth = Math::lerp(segment.outline(along, Math::atan2(aside.dot(segment.v), aside.dot(segment.u))) - own.dot(aside), depth, before);
			way = aside.lerp(way, before);
			way = way.length_squared() > 1e-6 ? way.normalized() : aside;
		} else { // (off the top of a leg and to its outside, never in between the two)
			const bool same = (int)(s - TRUNK) / 2 == p_side;
			way = (way * off + segment.front * OVER + segment.left * (same ? (p_side == 0 ? OVER : -OVER) : 0.0)).normalized();
		}
		const double ends = CLAMP(MIN(along - segment.low, segment.high - along) / ENDS, 0.0, 1.0);
		depth = MAX(depth, 0.0) * ends + MIN(depth, 0.0) - (1.0 - ends) * SOFT;
		if (depth > most) {
			most = depth;
			*r_way = p_back[s].basis.inverse().xform(way);
		}
	}
	return most;
}

double MoveBody::deepest(int p_side, const std::vector<Transform3D> &p_poses, String *r_where) const {
	std::vector<Transform3D> back;
	for (const Segment &segment : segments) {
		back.push_back(p_poses[segment.bone].affine_inverse());
	}
	double most = 0.0;
	for (const Point &point : arms[p_side].points) {
		int segment = 0;
		const double depth = inside(posed(point, p_poses), back, p_side, nullptr, &segment) - (point.part == 0 ? RESTS : 0.0);
		if (depth > most) {
			most = depth;
			constexpr const char *IN[] = { "hips", "belly", "ribs", "chest", "left thigh", "left shin", "right thigh", "right shin" };
			*r_where = String(point.part == 0 ? "upper arm" : "forearm or hand") + String(" in the ") + String(IN[segment]);
		}
	}
	return most;
}

double MoveBody::in_block(const std::vector<Transform3D> &p_poses, const Transform3D &p_at, const Vector3 &p_low, const Vector3 &p_high, int *r_bone) const {
	double most = 0.0;
	if (p_at.origin.x < p_low.x - 1.5 || p_at.origin.x > p_high.x + 1.5 || p_at.origin.z < p_low.z - 1.5 || p_at.origin.z > p_high.z + 1.5) {
		return most;
	}
	for (const Point &point : whole) {
		const Vector3 at = p_at.xform(posed(point, p_poses)), over = (at - p_low).min(p_high - at);
		const double depth = MIN(MIN(MIN((double)over.x, (double)over.z), (double)(p_high.y - at.y)), p_low.y > 0.01 ? (double)(at.y - p_low.y) : INFINITY); // (one on the ground has no underside)
		if (depth > most) {
			most = depth;
			*r_bone = point.part;
		}
	}
	return most;
}

double MoveBody::farthest(const std::vector<Transform3D> &p_poses, const Transform3D &p_at, const Vector3 &p_way, int p_bone, int p_other) const {
	double most = -INFINITY;
	for (const Point &point : whole) {
		if (point.part == p_bone || point.part == p_other) {
			most = MAX(most, (double)p_way.dot(p_at.xform(posed(point, p_poses))));
		}
	}
	return most;
}

double MoveBody::in_wall(const Vector3 &p_at, const Vector3 &p_shoulder, Vector3 &r_way) const {
	double most = -INFINITY;
	for (const auto &[low, high] : walls) {
		const struct {
			double depth, seen;
			Vector3 way;
		} faces[] = { { high.x - p_at.x, p_shoulder.x - high.x, Vector3(1, 0, 0) }, { p_at.x - low.x, low.x - p_shoulder.x, Vector3(-1, 0, 0) }, { high.z - p_at.z, p_shoulder.z - high.z, Vector3(0, 0, 1) },
			{ p_at.z - low.z, low.z - p_shoulder.z, Vector3(0, 0, -1) }, { high.y - p_at.y, p_shoulder.y - high.y, Vector3(0, 1, 0) }, { low.y > 0.01 ? p_at.y - low.y : INFINITY, low.y > 0.01 ? low.y - p_shoulder.y : -1.0, Vector3(0, -1, 0) } };
		double depth = INFINITY, nearest = INFINITY;
		Vector3 way;
		for (const auto &face : faces) {
			depth = MIN(depth, face.depth);
			if (face.seen > 0.0 && face.depth < nearest && (face.way.y >= 0.0 || way == Vector3())) { // (down only if he is right under it)
				nearest = face.depth;
				way = face.way;
			}
		}
		if (depth > most && nearest < INFINITY) {
			most = depth;
			r_way = way;
		}
	}
	return most;
}

void MoveBody::keep_out(Skeleton3D *p_skeleton, int p_side, double p_amount, const Transform3D &p_at) {
	turned[p_side] = 0.0;
	if (p_amount <= 0.0 || segments.empty()) {
		return;
	}
	const std::vector<Transform3D> poses = walk_global_poses(p_skeleton);
	std::vector<Transform3D> back;
	for (const Segment &segment : segments) {
		back.push_back(poses[segment.bone].affine_inverse());
	}
	const Arm &arm = arms[p_side];
	std::vector<Vector3> at;
	for (int one : arm.few) {
		at.push_back(posed(arm.points[one], poses));
	}
	const Vector3 shoulder = poses[arm.upper].origin;
	Vector3 elbow = poses[arm.lower].origin;
	Basis upper, lower; // what they were turned by
	for (int round = 0; round < ROUNDS; round++) {
		bool any = false;
		for (int joint = 1; joint >= 0; joint--) { // the elbow, then the shoulder
			const Vector3 pivot = joint == 1 ? elbow : shoulder;
			Vector3 torque;
			double inertia = 0.0;
			const auto pushed = [&](size_t p_point, double p_depth, const Vector3 &p_way) {
				if (p_depth <= -SOFT) {
					return;
				}
				const double push = p_depth >= SOFT ? p_depth : (p_depth + SOFT) * (p_depth + SOFT) / (4.0 * SOFT); // (from nothing, with no corner)
				const Vector3 lever = at[p_point] - pivot;
				torque += lever.cross(p_way) * push * push;
				inertia += lever.length_squared() * push;
			};
			for (size_t p = 0; p < at.size(); p++) {
				if (joint == 1 && arm.points[arm.few[p]].part == 0) {
					continue;
				}
				Vector3 way;
				const double depth = inside(at[p], back, p_side, &way) + (arm.points[arm.few[p]].part == 0 ? AIR - RESTS : AIR);
				pushed(p, depth, way);
				if (!walls.empty()) {
					const double wall = in_wall(p_at.xform(at[p]), p_at.xform(shoulder), way) + AIR;
					pushed(p, wall, p_at.basis.xform_inv(way));
				}
			}
			if (inertia < 1e-9) {
				continue;
			}
			Vector3 by = torque / inertia * (joint == 1 ? 0.35 : 0.8); // (the elbow gives less than the shoulder)
			const double angle = MIN((double)by.length(), 0.35);
			if (angle < 1e-5) {
				continue;
			}
			any = true;
			const Basis turn(by.normalized(), angle);
			for (size_t p = 0; p < at.size(); p++) {
				if (joint == 0 || arm.points[arm.few[p]].part == 1) {
					at[p] = pivot + turn.xform(at[p] - pivot);
				}
			}
			lower = turn * lower;
			if (joint == 0) {
				upper = turn * upper;
				elbow = pivot + turn.xform(elbow - pivot);
			}
		}
		if (!any) {
			break;
		}
	}
	const auto share = [&](const Basis &p_turn) { return Basis(Quaternion().slerp(p_turn.get_rotation_quaternion(), p_amount)); };
	turned[p_side] = Math::rad_to_deg(share(upper).get_rotation_quaternion().get_angle());
	Transform3D pose = poses[arm.upper];
	pose.basis = share(upper) * pose.basis;
	p_skeleton->set_bone_global_pose(arm.upper, pose);
	pose = p_skeleton->get_bone_global_pose(arm.lower);
	pose.basis = share(lower) * poses[arm.lower].basis;
	p_skeleton->set_bone_global_pose(arm.lower, pose);
}

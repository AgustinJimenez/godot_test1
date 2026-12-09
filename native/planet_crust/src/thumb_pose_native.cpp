#include "thumb_pose_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

const double kPi = 3.14159265358979323846;

double sign(double v) {
	return v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0);
}

double deg_to_rad(double d) {
	return d * kPi / 180.0;
}

double angle_difference(double from, double to) {
	return UtilityFunctions::angle_difference(from, to);
}

Vector3 closest_on_segment(const Vector3 &point, const Vector3 &a, const Vector3 &b) {
	const Vector3 ab = b - a;
	const double length_sq = ab.length_squared();
	if (length_sq < 1e-20) {
		return a;
	}
	double t = (point - a).dot(ab) / length_sq;
	t = std::min(std::max(t, 0.0), 1.0);
	return a + ab * t;
}

// `_virtual_tip`
Vector3 virtual_tip(Skeleton3D *skel, const PackedInt32Array &chain) {
	const int last = chain[chain.size() - 1];
	const Transform3D rest_last = skel->get_bone_global_rest(last);
	const Transform3D rest_before = skel->get_bone_global_rest(chain[chain.size() - 2]);
	const Vector3 local_offset = rest_last.basis.inverse().xform((rest_last.origin - rest_before.origin) * 0.7);
	const Transform3D pose = skel->get_bone_global_pose(last);
	return pose.origin + pose.basis.xform(local_offset);
}

// `_thumb_wrap_shaft`: empty when the base is inside the circle or the palm gives no direction
std::vector<Vector3> wrap_shaft(const std::vector<Vector3> &original, const double *lengths, const Vector3 &center, const Vector3 &half_axis, const Vector3 &palm, double grip_radius, const double *thin,
		const double *thickness, double axial_max) {
	std::vector<Vector3> points;
	const Vector3 ax = half_axis.normalized();
	Vector3 e1 = palm - ax * palm.dot(ax);
	if (e1.length() < 0.001) {
		return points;
	}
	e1 = e1.normalized();
	const Vector3 e2 = ax.cross(e1);
	const Vector3 start = original[0] - center;
	const double advance = std::atan2(start.dot(e2), start.dot(e1)) > 0.0 ? -1.0 : 1.0;
	points.push_back(original[0]);
	for (int k = 0; k < 3; k++) {
		const double radius = grip_radius + thickness[k] - thin[k];
		const Vector3 rel = points[k] - center;
		const Vector2 q(rel.dot(e1), rel.dot(e2));
		const double axial_share = std::min(std::max((double)(original[k + 1] - original[k]).normalized().dot(ax), -axial_max), axial_max);
		const double plane_length = lengths[k] * std::sqrt(1.0 - axial_share * axial_share);
		const double distance = q.length();
		Vector2 d;
		if (distance < radius * 0.98 && distance > 0.0 && radius - distance < plane_length) {
			const Vector2 u_in = q / distance;
			const double x_in = (distance * distance + radius * radius - plane_length * plane_length) / (2.0 * distance);
			const double h_in = std::sqrt(std::max(radius * radius - x_in * x_in, 0.0));
			const Vector2 around_in(-u_in.y, u_in.x);
			const Vector2 end_in_a = u_in * x_in + around_in * h_in;
			const Vector2 end_in_b = u_in * x_in - around_in * h_in;
			const Vector2 end_in = angle_difference(q.angle(), end_in_a.angle()) * advance > 0.0 ? end_in_a : end_in_b;
			d = (end_in - q).normalized();
		} else if (distance <= radius * 1.02) {
			d = Vector2(-q.y, q.x).normalized() * (distance > 0.0 ? advance : 1.0);
		} else {
			const double beta = std::acos(radius / distance);
			const double tangent_at = q.angle() + advance * beta;
			const Vector2 tangent_point = Vector2(std::cos(tangent_at), std::sin(tangent_at)) * radius;
			d = (tangent_point - q).normalized();
			if ((tangent_point - q).length() > plane_length) {
				if (distance - radius >= plane_length) {
					d = -q / distance;
				} else {
					const Vector2 u = q / distance;
					const double x = (distance * distance + radius * radius - plane_length * plane_length) / (2.0 * distance);
					const double h = std::sqrt(std::max(radius * radius - x * x, 0.0));
					const Vector2 around(-u.y, u.x);
					const Vector2 end_a = u * x + around * h;
					const Vector2 end_b = u * x - around * h;
					const double angle_a = angle_difference(q.angle(), end_a.angle());
					const Vector2 end = angle_a * advance > 0.0 ? end_a : end_b;
					d = (end - q).normalized();
				}
			}
		}
		const Vector2 q_next = q + d * plane_length;
		points.push_back(center + e1 * q_next.x + e2 * q_next.y + ax * (rel.dot(ax) + axial_share * lengths[k]));
	}
	return points;
}

// `_thumb_wrap_start`
Vector3 wrap_start(Skeleton3D *skel, const Dictionary &p, const Vector3 &center, const Vector3 &half_axis) {
	const int index_mid = (int)p["index_mid"];
	const int index_base = (int)p["index_base"];
	const int pinky_base = (int)p["pinky_base"];
	const int thumb_base = (int)p["thumb_base"];
	if (index_mid < 0 || index_base < 0 || pinky_base < 0) {
		return Vector3();
	}
	const double min_half = (double)p["THUMB_WRAP_MIN_HALF"];
	Vector3 along = half_axis.length() >= min_half ? half_axis.normalized() : Vector3();
	if (along == Vector3()) {
		along = (skel->get_bone_global_pose(index_base).origin - skel->get_bone_global_pose(pinky_base).origin).normalized();
	}
	const Vector3 mid = skel->get_bone_global_pose(index_mid).origin - center;
	const Vector3 palm = p["palm"];
	const Vector3 ref = (palm - along * palm.dot(along)).normalized();
	const Vector3 side = along.cross(ref);
	if (thumb_base < 0) {
		return Vector3();
	}
	const Vector3 base_at = skel->get_bone_global_pose(thumb_base).origin - center;
	const double thumb_side = sign(base_at.dot(side));
	const double wrap_angle = (double)p["thumb_wrap_angle"];
	const Vector3 radial = ref * std::cos(deg_to_rad(wrap_angle)) + side * thumb_side * std::sin(deg_to_rad(wrap_angle));
	if (radial.length_squared() < 0.000001) {
		return Vector3();
	}
	const double toward_index = sign((skel->get_bone_global_pose(index_base).origin - skel->get_bone_global_pose(pinky_base).origin).dot(along));
	const double at = mid.dot(along) + toward_index * (double)p["THUMB_WRAP_PAST"];
	return center + along * at + radial.normalized() * ((double)p["grip_radius"] + 0.01);
}

void read3(const Variant &v, double *out) {
	const PackedFloat64Array a = v;
	for (int i = 0; i < 3; i++) {
		out[i] = a[i];
	}
}

// turns each of the first three bones to point at the next joint, base first
void point_bones(Skeleton3D *skel, const PackedInt32Array &chain, const Vector3 *p) {
	for (int k = 0; k < 3; k++) {
		Transform3D joint_pose = skel->get_bone_global_pose(chain[k]);
		const Vector3 from = (k + 1 < chain.size()) ? skel->get_bone_global_pose(chain[k + 1]).origin - joint_pose.origin : virtual_tip(skel, chain) - joint_pose.origin;
		const Vector3 to = p[k + 1] - joint_pose.origin;
		const Vector3 axis = from.cross(to);
		if (from.length_squared() > 0.0000001 && to.length_squared() > 0.0000001 && axis.length_squared() > 0.000000001) {
			joint_pose.basis = Basis(axis.normalized(), from.angle_to(to)) * joint_pose.basis;
			skel->set_bone_global_pose(chain[k], joint_pose);
		}
	}
}

} // namespace

void ThumbPoseNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("thumb_to_surface", "skeleton", "input"), &ThumbPoseNative::thumb_to_surface);
	ClassDB::bind_method(D_METHOD("lay_on_shaft", "skeleton", "input"), &ThumbPoseNative::lay_on_shaft);
}

Dictionary ThumbPoseNative::thumb_to_surface(Skeleton3D *skel, const Dictionary &p) const {
	Dictionary result;
	const PackedInt32Array chain = p["chain"];
	const Vector3 center = p["center"];
	const Vector3 half_axis = p["half_axis"];
	const Transform3D hand_pose = p["hand_pose"];
	const Vector3 palm = p["palm"];
	const bool surface_real = (bool)p["surface_real"];
	const double swing_share = (double)p["thumb_swing_share"];
	double way = (double)p["thumb_way"];
	const double grip_amount = (double)p["grip_amount"];
	const double grip_delta = (double)p["grip_delta"];
	const double grip_rate = (double)p["GRIP_RATE"];
	const bool refining = (bool)p["thumb_refining"];
	const double grip_radius = (double)p["grip_radius"];
	PackedVector3Array thumb_local = p["thumb_local"];
	double thumb_flex[2];
	double thin[3];
	double thickness[3];
	read3(p["shaft_thin"], thin);
	read3(p["THUMB_SHAFT_THICKNESS"], thickness);
	const PackedFloat64Array flex = p["thumb_flex"];
	thumb_flex[0] = flex[0];
	thumb_flex[1] = flex[1];

	std::vector<Vector3> original;
	for (int i = 0; i < chain.size(); i++) {
		original.push_back(skel->get_bone_global_pose(chain[i]).origin);
	}
	if (chain.size() == 3) {
		original.push_back(virtual_tip(skel, chain));
	}
	const double lengths[3] = { original[0].distance_to(original[1]), original[1].distance_to(original[2]), original[2].distance_to(original[3]) };
	const Vector3 first_was = (original[1] - original[0]).normalized();
	Vector3 first = first_was;
	const Vector3 aim = wrap_start(skel, p, center, half_axis);
	if (aim != Vector3()) {
		const Vector3 toward = (aim - original[0]).normalized();
		const double angle = first_was.angle_to(toward);
		if (angle > 0.0001) {
			first = first_was.slerp(toward, std::min(deg_to_rad((double)p["THUMB_SWING_MAX"]) / angle, 1.0) * swing_share).normalized();
		}
	}
	const Quaternion turn = first_was.angle_to(first) > 0.0001 ? Quaternion(first_was, first) : Quaternion();
	const Vector3 second_dir = turn.xform((original[2] - original[1]).normalized());
	const Vector3 third_dir = turn.xform((original[3] - original[2]).normalized());
	const Vector3 knuckle = original[0] + first * lengths[0];
	const Vector3 core = half_axis == Vector3() ? center : closest_on_segment(knuckle, center - half_axis, center + half_axis);
	const Vector3 toward_aim = surface_real ? (core - knuckle) : (aim != Vector3() ? (aim - knuckle) : palm);
	const Vector3 toward_dir = toward_aim.length() > 0.002 ? toward_aim.normalized() : Vector3();
	bool on_shaft = false;
	Vector3 hinge;
	if (toward_dir != Vector3()) {
		hinge = first.cross(toward_dir);
	}
	if (hinge.length_squared() < 0.0025) {
		hinge = first_was.cross(palm);
	}
	if (hinge.length_squared() < 0.0025) {
		hinge = first_was.cross(Vector3(0, 1, 0));
	}
	if (hinge.length_squared() < 0.0025) {
		hinge = first_was.cross(Vector3(1, 0, 0));
	}
	hinge = hinge.normalized();
	const double turning = hinge.cross(second_dir).dot(toward_dir);
	if (std::abs(turning) > 0.02) {
		way = turning > 0.0 ? 1.0 : -1.0;
	}
	const double bend_one = thumb_flex[0];
	const double bend_two = thumb_flex[1];
	Vector3 pts[4] = { original[0], knuckle, Vector3(), Vector3() };
	pts[2] = pts[1] + second_dir.rotated(hinge, way * bend_one) * lengths[1];
	pts[3] = pts[2] + third_dir.rotated(hinge, way * (bend_one + bend_two)) * lengths[2];
	PackedVector3Array shaft_original;
	if (surface_real && half_axis.length() >= (double)p["THUMB_WRAP_MIN_HALF"]) {
		const std::vector<Vector3> wrapped = wrap_shaft(original, lengths, center, half_axis, palm, grip_radius, thin, thickness, (double)p["THUMB_SHAFT_AXIAL"]);
		if (wrapped.size() == 4) {
			for (int i = 0; i < 4; i++) {
				pts[i] = wrapped[i];
			}
			on_shaft = true;
			for (size_t i = 0; i < original.size(); i++) {
				shaft_original.push_back(original[i]);
			}
		}
	}
	const Transform3D to_hand = hand_pose.affine_inverse();
	const double amount = grip_amount;
	const bool fresh = thumb_local.size() < 4 || grip_amount <= 0.05;
	if (thumb_local.size() < 4) {
		thumb_local.resize(4);
	}
	const Vector3 axis_hand = (on_shaft && half_axis.length() > 0.0001) ? to_hand.basis.xform(half_axis).normalized() : Vector3();
	const Vector3 core_hand = to_hand.xform(center);
	const double round_clear = (double)p["THUMB_ROUND_CLEAR"];
	for (int k = 1; k < 4; k++) {
		const Vector3 wanted = to_hand.xform(pts[k]);
		Vector3 smoothed = (fresh || refining) ? wanted : thumb_local[k].lerp(wanted, 1.0 - std::exp(-grip_rate * grip_delta));
		if (axis_hand != Vector3() && !fresh) {
			Vector3 radial = smoothed - core_hand;
			radial -= axis_hand * radial.dot(axis_hand);
			Vector3 wanted_radial = wanted - core_hand;
			wanted_radial -= axis_hand * wanted_radial.dot(axis_hand);
			const double least = wanted_radial.length() + round_clear * std::min(std::max((double)smoothed.distance_to(wanted) / 0.01, 0.0), 1.0);
			if (radial.length() > 0.0001 && radial.length() < least) {
				smoothed += radial.normalized() * (least - radial.length());
			}
		}
		thumb_local[k] = smoothed;
		pts[k] = hand_pose.xform(to_hand.xform(original[k]).lerp(smoothed, amount));
	}
	point_bones(skel, chain, pts);
	result["thumb_way"] = way;
	result["thumb_on_shaft"] = on_shaft;
	result["thumb_local"] = thumb_local;
	result["shaft_original"] = shaft_original;
	PackedFloat64Array len_out;
	for (int i = 0; i < 3; i++) {
		len_out.push_back(lengths[i]);
	}
	result["shaft_lengths"] = len_out;
	return result;
}

Dictionary ThumbPoseNative::lay_on_shaft(Skeleton3D *skel, const Dictionary &p) const {
	Dictionary result;
	result["ok"] = false;
	const PackedInt32Array chain = p["chain"];
	const PackedVector3Array shaft_original = p["shaft_original"];
	const PackedFloat64Array lengths_in = p["shaft_lengths"];
	if (shaft_original.size() < 4 || lengths_in.size() < 3) {
		return result;
	}
	std::vector<Vector3> original;
	for (int i = 0; i < shaft_original.size(); i++) {
		original.push_back(shaft_original[i]);
	}
	const double lengths[3] = { lengths_in[0], lengths_in[1], lengths_in[2] };
	double thin[3];
	double thickness[3];
	read3(p["shaft_thin"], thin);
	read3(p["THUMB_SHAFT_THICKNESS"], thickness);
	const std::vector<Vector3> pts = wrap_shaft(original, lengths, p["center"], p["half_axis"], p["palm"], (double)p["grip_radius"], thin, thickness, (double)p["THUMB_SHAFT_AXIAL"]);
	if (pts.size() < 4) {
		return result;
	}
	Vector3 arr[4] = { pts[0], pts[1], pts[2], pts[3] };
	point_bones(skel, chain, arr);
	const Transform3D hand_pose = skel->get_bone_global_pose((int)p["hand"]);
	const Transform3D to_hand = hand_pose.affine_inverse();
	PackedVector3Array thumb_local = p["thumb_local"];
	if (thumb_local.size() >= 4) {
		for (int k = 1; k < 4; k++) {
			thumb_local[k] = to_hand.xform(arr[k]);
		}
	}
	result["ok"] = true;
	result["thumb_local"] = thumb_local;
	return result;
}

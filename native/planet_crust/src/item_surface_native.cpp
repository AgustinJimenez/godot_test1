#include "item_surface_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

using namespace godot;

namespace {

// The point of the triangle abc nearest to p (Ericson, Real-Time Collision Detection).
Vector3 closest_on_triangle(const Vector3 &p, const Vector3 &a, const Vector3 &b, const Vector3 &c) {
	const Vector3 ab = b - a;
	const Vector3 ac = c - a;
	const Vector3 ap = p - a;
	const double d1 = ab.dot(ap);
	const double d2 = ac.dot(ap);
	if (d1 <= 0.0 && d2 <= 0.0) {
		return a;
	}
	const Vector3 bp = p - b;
	const double d3 = ab.dot(bp);
	const double d4 = ac.dot(bp);
	if (d3 >= 0.0 && d4 <= d3) {
		return b;
	}
	const double vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
		const double v = d1 / (d1 - d3);
		return a + ab * v;
	}
	const Vector3 cp = p - c;
	const double d5 = ab.dot(cp);
	const double d6 = ac.dot(cp);
	if (d6 >= 0.0 && d5 <= d6) {
		return c;
	}
	const double vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
		const double w = d2 / (d2 - d6);
		return a + ac * w;
	}
	const double va = d3 * d6 - d5 * d4;
	if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
		const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		return b + (c - b) * w;
	}
	const double denominator = 1.0 / (va + vb + vc);
	const double v = vb * denominator;
	const double w = vc * denominator;
	return a + ab * v + ac * w;
}

double box_distance_squared(const Vector3 &p, const Vector3 &low, const Vector3 &high) {
	double sum = 0.0;
	for (int axis = 0; axis < 3; axis++) {
		const double v = p[axis];
		if (v < low[axis]) {
			const double d = low[axis] - v;
			sum += d * d;
		} else if (v > high[axis]) {
			const double d = v - high[axis];
			sum += d * d;
		}
	}
	return sum;
}

// A ray (origin, direction, 0 .. length) against a box: the slab test.
bool ray_hits_box(const Vector3 &origin, const Vector3 &inverse_direction, double length, const Vector3 &low, const Vector3 &high) {
	double t_near = 0.0;
	double t_far = length;
	for (int axis = 0; axis < 3; axis++) {
		double t0 = (low[axis] - origin[axis]) * inverse_direction[axis];
		double t1 = (high[axis] - origin[axis]) * inverse_direction[axis];
		if (t0 > t1) {
			std::swap(t0, t1);
		}
		if (std::isnan(t0) || std::isnan(t1)) {
			if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
				return false;
			}
			continue;
		}
		t_near = std::max(t_near, t0);
		t_far = std::min(t_far, t1);
		if (t_near > t_far) {
			return false;
		}
	}
	return true;
}

// Moeller-Trumbore, both faces; the distance along the ray, or a negative number for a miss.
double ray_triangle(const Vector3 &origin, const Vector3 &direction, const Vector3 &a, const Vector3 &b, const Vector3 &c) {
	const Vector3 edge1 = b - a;
	const Vector3 edge2 = c - a;
	const Vector3 h = direction.cross(edge2);
	const double determinant = edge1.dot(h);
	if (std::fabs(determinant) < 1e-12) {
		return -1.0;
	}
	const double inverse = 1.0 / determinant;
	const Vector3 s = origin - a;
	const double u = inverse * s.dot(h);
	if (u < 0.0 || u > 1.0) {
		return -1.0;
	}
	const Vector3 q = s.cross(edge1);
	const double v = inverse * direction.dot(q);
	if (v < 0.0 || u + v > 1.0) {
		return -1.0;
	}
	return inverse * edge2.dot(q);
}

} // namespace

void ItemSurfaceNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "faces", "with_hull"), &ItemSurfaceNative::setup);
	ClassDB::bind_method(D_METHOD("place", "transform"), &ItemSurfaceNative::place);
	ClassDB::bind_method(D_METHOD("is_ready"), &ItemSurfaceNative::is_ready);
	ClassDB::bind_method(D_METHOD("has_convex_hull"), &ItemSurfaceNative::has_convex_hull);
	ClassDB::bind_method(D_METHOD("hull_status"), &ItemSurfaceNative::hull_status);
	ClassDB::bind_method(D_METHOD("distance", "world_point", "margin"), &ItemSurfaceNative::distance);
	ClassDB::bind_method(D_METHOD("is_inside_hull", "world_point"), &ItemSurfaceNative::is_inside_hull);
	ClassDB::bind_method(D_METHOD("is_inside_mesh", "world_point", "max_crossings", "ray_length"), &ItemSurfaceNative::is_inside_mesh);
	ClassDB::bind_method(D_METHOD("bone_gaps", "to_world", "points", "bones", "center", "half_axis", "grip_radius", "margin", "mesh_check"), &ItemSurfaceNative::bone_gaps);
}

int ItemSurfaceNative::build_node(int p_from, int p_to) {
	const int index = (int)nodes.size();
	nodes.push_back(Node());
	Vector3 low = triangles[order[p_from]].a;
	Vector3 high = low;
	Vector3 centroid_low = (triangles[order[p_from]].a + triangles[order[p_from]].b + triangles[order[p_from]].c) / 3.0;
	Vector3 centroid_high = centroid_low;
	for (int i = p_from; i < p_to; i++) {
		const Triangle &t = triangles[order[i]];
		for (const Vector3 &v : { t.a, t.b, t.c }) {
			low = low.min(v);
			high = high.max(v);
		}
		const Vector3 centroid = (t.a + t.b + t.c) / 3.0;
		centroid_low = centroid_low.min(centroid);
		centroid_high = centroid_high.max(centroid);
	}
	nodes[index].low = low;
	nodes[index].high = high;
	if (p_to - p_from <= 4) {
		nodes[index].first = p_from;
		nodes[index].count = p_to - p_from;
		return index;
	}
	const Vector3 extent = centroid_high - centroid_low;
	int axis = 0;
	if (extent.y > extent[axis]) {
		axis = 1;
	}
	if (extent.z > extent[axis]) {
		axis = 2;
	}
	const int middle = (p_from + p_to) / 2;
	std::nth_element(order.begin() + p_from, order.begin() + middle, order.begin() + p_to, [&](int l, int r) {
		const Triangle &a = triangles[l];
		const Triangle &b = triangles[r];
		return (a.a[axis] + a.b[axis] + a.c[axis]) < (b.a[axis] + b.b[axis] + b.c[axis]);
	});
	const int left = build_node(p_from, middle);
	const int right = build_node(middle, p_to);
	nodes[index].left = left;
	nodes[index].right = right;
	return index;
}

// The convex hull of the points (incremental: a first tetrahedron, then each point outside the hull replaces the faces it sees by faces to its horizon). The planes of its faces, outward.
void ItemSurfaceNative::build_hull(const PackedVector3Array &p_points) {
	hull.clear();
	has_hull = false;
	hull_state = 1;
	if (p_points.size() < 4) {
		return;
	}
	std::vector<Vector3> points;
	points.reserve(p_points.size());
	for (int64_t i = 0; i < p_points.size(); i++) {
		points.push_back(p_points[i]);
	}
	{ // the same point many times over (each corner of a mesh is in several triangles): once
		std::sort(points.begin(), points.end(), [](const Vector3 &a, const Vector3 &b) { return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : a.z < b.z); });
		points.erase(std::unique(points.begin(), points.end(), [](const Vector3 &a, const Vector3 &b) { return a.x == b.x && a.y == b.y && a.z == b.z; }), points.end());
	}
	if (points.size() > 3000) { // a big mesh: the points farthest out in 3000 directions (the same hull to a tenth of a millimetre)
		std::vector<Vector3> candidates;
		candidates.reserve(3000);
		const double golden = 3.14159265358979323846 * (3.0 - std::sqrt(5.0));
		for (int d = 0; d < 3000; d++) {
			const double y = 1.0 - (d + 0.5) * 2.0 / 3000.0;
			const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
			const Vector3 direction(std::cos(golden * d) * r, y, std::sin(golden * d) * r);
			size_t best = 0;
			double best_dot = -1e30;
			for (size_t i = 0; i < points.size(); i++) {
				const double dot = (double)points[i].dot(direction);
				if (dot > best_dot) {
					best_dot = dot;
					best = i;
				}
			}
			candidates.push_back(points[best]);
		}
		std::sort(candidates.begin(), candidates.end(), [](const Vector3 &a, const Vector3 &b) { return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : a.z < b.z); });
		candidates.erase(std::unique(candidates.begin(), candidates.end(), [](const Vector3 &a, const Vector3 &b) { return a.x == b.x && a.y == b.y && a.z == b.z; }), candidates.end());
		points = candidates;
	}
	const int64_t n = (int64_t)points.size();
	if (n < 4) {
		return;
	}
	Vector3 low = points[0];
	Vector3 high = low;
	for (int64_t i = 0; i < n; i++) {
		low = low.min(points[i]);
		high = high.max(points[i]);
	}
	const double scale = std::max(1e-6, (double)(high - low).length());
	const double eps = scale * 1e-5; // (a point this near a face counts as on it: well above the floating point noise of a hand-sized object, far below what the grip can feel)
	// the first tetrahedron: the two farthest apart along an axis, the point farthest from their line, the one farthest from their plane
	int extreme_a = 0;
	int extreme_b = 0;
	double widest = -1.0;
	for (int axis = 0; axis < 3; axis++) {
		int lo = 0;
		int hi = 0;
		for (int64_t i = 1; i < n; i++) {
			if (points[i][axis] < points[lo][axis]) {
				lo = (int)i;
			}
			if (points[i][axis] > points[hi][axis]) {
				hi = (int)i;
			}
		}
		const double width = points[hi][axis] - points[lo][axis];
		if (width > widest) {
			widest = width;
			extreme_a = lo;
			extreme_b = hi;
		}
	}
	if (extreme_a == extreme_b) {
		hull_state = 2;
		return;
	}
	int third = -1;
	double far_line = eps;
	const Vector3 line = (points[extreme_b] - points[extreme_a]).normalized();
	for (int64_t i = 0; i < n; i++) {
		const Vector3 d = points[i] - points[extreme_a];
		const double distance = (d - line * d.dot(line)).length();
		if (distance > far_line) {
			far_line = distance;
			third = (int)i;
		}
	}
	if (third < 0) {
		hull_state = 3;
		return;
	}
	const Vector3 plane_normal = (points[extreme_b] - points[extreme_a]).cross(points[third] - points[extreme_a]).normalized();
	int fourth = -1;
	double far_plane = eps;
	for (int64_t i = 0; i < n; i++) {
		const double distance = std::fabs((points[i] - points[extreme_a]).dot(plane_normal));
		if (distance > far_plane) {
			far_plane = distance;
			fourth = (int)i;
		}
	}
	if (fourth < 0) {
		hull_state = 4;
		return;
	}
	struct Face {
		int a, b, c;
		Vector3 normal;
		double offset;
		bool alive;
	};
	std::vector<Face> faces;
	std::unordered_map<uint64_t, int> edge_face; // the directed edge (a, b) -> the live face that has it
	auto key = [](int a, int b) { return ((uint64_t)(uint32_t)a << 32) | (uint32_t)b; };
	auto add_face = [&](int a, int b, int c, const Vector3 &inside) {
		Vector3 normal = (points[b] - points[a]).cross(points[c] - points[a]);
		const double length = normal.length();
		if (length < 1e-30) {
			return;
		}
		normal /= length;
		double offset = normal.dot(points[a]);
		if (normal.dot(inside) - offset > 0.0) { // (the face's front must be away from the inside: flip it)
			normal = -normal;
			offset = -offset;
			std::swap(b, c);
		}
		const int index = (int)faces.size();
		faces.push_back({ a, b, c, normal, offset, true });
		edge_face[key(a, b)] = index;
		edge_face[key(b, c)] = index;
		edge_face[key(c, a)] = index;
	};
	const Vector3 centre = (points[extreme_a] + points[extreme_b] + points[third] + points[fourth]) / 4.0;
	add_face(extreme_a, extreme_b, third, centre);
	add_face(extreme_a, extreme_b, fourth, centre);
	add_face(extreme_b, third, fourth, centre);
	add_face(extreme_a, third, fourth, centre);
	for (int64_t i = 0; i < n; i++) {
		if (i == extreme_a || i == extreme_b || i == third || i == fourth) {
			continue;
		}
		std::vector<int> visible;
		for (size_t f = 0; f < faces.size(); f++) {
			if (faces[f].alive && faces[f].normal.dot(points[i]) - faces[f].offset > eps) {
				visible.push_back((int)f);
			}
		}
		if (visible.empty()) {
			continue;
		}
		if (faces.size() > (size_t)(40 * n + 2000)) { // (a mesh the hull cannot be built for: no hull, rather than a hang)
			hull_state = 5;
			return;
		}
		std::vector<std::pair<int, int>> horizon;
		for (int f : visible) {
			const Face face = faces[f];
			const int edges[3][2] = { { face.a, face.b }, { face.b, face.c }, { face.c, face.a } };
			for (const auto &edge : edges) {
				const auto twin = edge_face.find(key(edge[1], edge[0]));
				const bool twin_visible = twin != edge_face.end() && faces[twin->second].alive && std::find(visible.begin(), visible.end(), twin->second) != visible.end();
				if (!twin_visible) {
					horizon.push_back({ edge[0], edge[1] });
				}
			}
		}
		for (int f : visible) {
			faces[f].alive = false;
			edge_face.erase(key(faces[f].a, faces[f].b));
			edge_face.erase(key(faces[f].b, faces[f].c));
			edge_face.erase(key(faces[f].c, faces[f].a));
		}
		for (const auto &edge : horizon) {
			add_face(edge.first, edge.second, (int)i, centre);
		}
	}
	for (const Face &face : faces) {
		if (face.alive) {
			hull.push_back({ face.normal, face.offset });
		}
	}
	has_hull = hull.size() >= 4;
	hull_state = has_hull ? 0 : 4;
}

void ItemSurfaceNative::setup(const PackedVector3Array &p_faces, bool p_with_hull) {
	triangles.clear();
	order.clear();
	nodes.clear();
	hull.clear();
	has_hull = false;
	const int64_t count = p_faces.size() / 3;
	triangles.resize(count);
	order.resize(count);
	for (int64_t i = 0; i < count; i++) {
		triangles[i] = { p_faces[i * 3], p_faces[i * 3 + 1], p_faces[i * 3 + 2] };
		order[i] = (int)i;
	}
	if (count > 0) {
		nodes.reserve(count * 2);
		build_node(0, (int)count);
	}
	if (p_with_hull) {
		build_hull(p_faces);
	}
	to_world = Transform3D();
	to_local = Transform3D();
}

void ItemSurfaceNative::place(const Transform3D &p_transform) {
	to_world = p_transform;
	to_local = p_transform.affine_inverse();
}

double ItemSurfaceNative::distance(const Vector3 &p_world_point, double p_margin) const {
	if (nodes.empty()) {
		return p_margin;
	}
	const Vector3 point = to_local.xform(p_world_point);
	double best = p_margin * p_margin;
	int stack[128];
	int top = 0;
	stack[top++] = 0;
	while (top > 0) {
		const Node &node = nodes[stack[--top]];
		if (box_distance_squared(point, node.low, node.high) >= best) {
			continue;
		}
		if (node.count > 0) {
			for (int i = 0; i < node.count; i++) {
				const Triangle &t = triangles[order[node.first + i]];
				const double d = (double)(point - closest_on_triangle(point, t.a, t.b, t.c)).length_squared();
				if (d < best) {
					best = d;
				}
			}
			continue;
		}
		// the nearer child last, so it is looked at first
		const Node &left = nodes[node.left];
		const Node &right = nodes[node.right];
		if (box_distance_squared(point, left.low, left.high) < box_distance_squared(point, right.low, right.high)) {
			stack[top++] = node.right;
			stack[top++] = node.left;
		} else {
			stack[top++] = node.left;
			stack[top++] = node.right;
		}
	}
	return std::sqrt(best);
}

bool ItemSurfaceNative::is_inside_hull(const Vector3 &p_world_point) const {
	if (!has_hull) {
		return false;
	}
	const Vector3 point = to_local.xform(p_world_point);
	for (const HullPlane &plane : hull) {
		if (plane.normal.dot(point) - plane.offset > 0.0) {
			return false;
		}
	}
	return true;
}

bool ItemSurfaceNative::ray_closest(const Vector3 &p_origin, const Vector3 &p_direction, double p_length, double &r_t) const {
	if (nodes.empty()) {
		return false;
	}
	const Vector3 inverse_direction(1.0 / p_direction.x, 1.0 / p_direction.y, 1.0 / p_direction.z);
	double best = p_length;
	bool found = false;
	int stack[128];
	int top = 0;
	stack[top++] = 0;
	while (top > 0) {
		const Node &node = nodes[stack[--top]];
		if (!ray_hits_box(p_origin, inverse_direction, best, node.low, node.high)) {
			continue;
		}
		if (node.count > 0) {
			for (int i = 0; i < node.count; i++) {
				const Triangle &t = triangles[order[node.first + i]];
				const double hit = ray_triangle(p_origin, p_direction, t.a, t.b, t.c);
				if (hit >= 0.0 && hit < best) {
					best = hit;
					found = true;
				}
			}
			continue;
		}
		stack[top++] = node.left;
		stack[top++] = node.right;
	}
	r_t = best;
	return found;
}

bool ItemSurfaceNative::is_inside_mesh(const Vector3 &p_world_point, int p_max_crossings, double p_ray_length) const {
	const Vector3 world_direction = Vector3(0.3, 1.0, 0.2).normalized(); // (not along an axis: a ray along a mesh's edge or seam counts it twice)
	const Vector3 direction = to_local.basis.xform(world_direction);
	Vector3 from = to_local.xform(p_world_point);
	int crossings = 0;
	for (int i = 0; i < p_max_crossings; i++) {
		double t = 0.0;
		if (!ray_closest(from, direction, p_ray_length, t)) {
			break;
		}
		crossings++;
		from = from + direction * (t + 0.0002);
	}
	return crossings % 2 == 1;
}

PackedFloat32Array ItemSurfaceNative::bone_gaps(const Transform3D &p_to_world, const PackedVector3Array &p_points, const PackedInt32Array &p_bones, const Vector3 &p_center, const Vector3 &p_half_axis,
		double p_grip_radius, double p_margin, double p_mesh_check) const {
	PackedFloat32Array out;
	out.resize(3);
	for (int i = 0; i < 3; i++) {
		out.set(i, std::numeric_limits<float>::infinity());
	}
	const int64_t n = std::min<int64_t>(p_points.size(), p_bones.size());
	const bool stand_in_is_segment = p_half_axis != Vector3();
	const Vector3 segment_a = p_center - p_half_axis;
	const Vector3 segment = p_half_axis * 2.0;
	const double segment_length_squared = (double)segment.length_squared();
	for (int64_t i = 0; i < n; i++) {
		const Vector3 point = p_points[i];
		const Vector3 world = p_to_world.xform(point);
		const double real = distance(world, p_margin);
		double stand_in;
		if (!stand_in_is_segment) {
			stand_in = (double)(point - p_center).length();
		} else {
			double along = segment_length_squared > 0.0 ? (double)(point - segment_a).dot(segment) / segment_length_squared : 0.0;
			along = std::min(1.0, std::max(0.0, along));
			stand_in = (double)(point - (segment_a + segment * along)).length();
		}
		bool inside = stand_in - p_grip_radius < 0.0;
		if (inside && has_hull) {
			inside = is_inside_hull(world);
		}
		if (inside && real > p_mesh_check) {
			inside = is_inside_mesh(world, 16, 1.0);
		}
		const float gap = (float)(inside ? -real : real);
		const int bone = std::min(std::max(p_bones[i], 0), 2);
		if (gap < out[bone]) {
			out.set(bone, gap);
		}
	}
	return out;
}

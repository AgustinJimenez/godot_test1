#include "climb_rope_sim_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void ClimbRopeSimNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "anchor", "length", "nodes"), &ClimbRopeSimNative::setup);
	ClassDB::bind_method(D_METHOD("step", "delta", "pin", "pin_pos", "body_on", "cap_a", "cap_b", "cap_radius", "floor_y", "gravity"), &ClimbRopeSimNative::step);
	ClassDB::bind_method(D_METHOD("positions"), &ClimbRopeSimNative::positions);
	ClassDB::bind_method(D_METHOD("set_positions", "positions"), &ClimbRopeSimNative::set_positions);
	ClassDB::bind_method(D_METHOD("set_bodies", "ids", "segment_length"), &ClimbRopeSimNative::set_bodies);
	ClassDB::bind_method(D_METHOD("sync_from_bodies"), &ClimbRopeSimNative::sync_from_bodies);
	ClassDB::bind_method(D_METHOD("push_by", "feet", "radius", "accel", "held", "skip"), &ClimbRopeSimNative::push_by);
	ClassDB::bind_method(D_METHOD("wake_all"), &ClimbRopeSimNative::wake_all);
	ClassDB::bind_method(D_METHOD("any_awake"), &ClimbRopeSimNative::any_awake);
	ClassDB::bind_method(D_METHOD("nearest", "point"), &ClimbRopeSimNative::nearest);
	ClassDB::bind_method(D_METHOD("tube", "radius", "sides"), &ClimbRopeSimNative::tube);
}

void ClimbRopeSimNative::setup(const Vector3 &p_anchor, double p_length, int p_nodes) {
	int n = std::max(p_nodes, 3);
	anchor = p_anchor;
	segment = p_length / (double)(n - 1);
	p.assign(n, Vector3());
	for (int i = 0; i < n; i++) {
		p[i] = anchor - Vector3(0, 1, 0) * (real_t)(segment * i);
	}
	q = p;
}

void ClimbRopeSimNative::step(double p_delta, int p_pin, const Vector3 &p_pin_pos, bool p_body_on, const Vector3 &p_cap_a, const Vector3 &p_cap_b, double p_cap_radius, double p_floor_y, double p_gravity) {
	int n = (int)p.size();
	if (n < 3 || p_delta <= 0.0) {
		return;
	}
	double dt = std::min(p_delta, 1.0 / 30.0);
	double damp = std::exp(-1.6 * dt);
	Vector3 pull = Vector3(0, -1, 0) * (real_t)(p_gravity * dt * dt);
	for (int i = 1; i < n; i++) {
		Vector3 v = (p[i] - q[i]) * (real_t)damp;
		q[i] = p[i];
		p[i] = p[i] + v + pull;
	}
	Vector3 ab = p_cap_b - p_cap_a;
	double ab2 = std::max((double)ab.length_squared(), 1e-9);
	for (int iteration = 0; iteration < 24; iteration++) {
		p[0] = anchor;
		if (p_pin >= 0 && p_pin < n) {
			p[p_pin] = p_pin_pos;
		}
		for (int i = 0; i < n - 1; i++) {
			Vector3 d = p[i + 1] - p[i];
			double length = d.length();
			if (length < 1e-9) {
				continue;
			}
			double error = (length - segment) / length;
			bool fixed_a = i == 0 || i == p_pin;
			bool fixed_b = (i + 1) == p_pin;
			double wa = fixed_a ? 0.0 : 1.0;
			double wb = fixed_b ? 0.0 : 1.0;
			double sum = wa + wb;
			if (sum <= 0.0) {
				continue;
			}
			p[i] += d * (real_t)(error * wa / sum);
			p[i + 1] -= d * (real_t)(error * wb / sum);
		}
		for (int i = 0; i + 2 < n; i++) { // (a little stiffness against bending: a rope hangs and sways, it does not coil like a snake)
			Vector3 d = p[i + 2] - p[i];
			double length = d.length();
			double rest = 2.0 * segment;
			if (length < 1e-9 || length >= rest * 0.985) {
				continue;
			}
			double push = (rest * 0.985 - length) / length * 0.12;
			bool fixed_a = i == 0 || i == p_pin;
			bool fixed_b = (i + 2) == p_pin;
			double wa = fixed_a ? 0.0 : 1.0;
			double wb = fixed_b ? 0.0 : 1.0;
			double sum = wa + wb;
			if (sum <= 0.0) {
				continue;
			}
			p[i] -= d * (real_t)(push * wa / sum);
			p[i + 2] += d * (real_t)(push * wb / sum);
		}
		for (int i = 1; i < n; i++) {
			if (p_body_on && !(p_pin >= 0 && std::abs(i - p_pin) <= 1)) { // (the body pushes the rope aside, except at the hands that hold it)
				double t = std::min(std::max((double)(p[i] - p_cap_a).dot(ab) / ab2, 0.0), 1.0);
				Vector3 closest = p_cap_a + ab * (real_t)t;
				Vector3 away = p[i] - closest;
				double distance = away.length();
				if (distance < p_cap_radius) {
					Vector3 dir = distance > 1e-6 ? away / (real_t)distance : Vector3(1, 0, 0);
					Vector3 pushed = closest + dir * (real_t)p_cap_radius;
					q[i] += (pushed - p[i]) * (real_t)0.85; // (moved out, not thrown: the push keeps only a small share of itself as speed)
					p[i] = pushed;
				}
			}
			if (p[i].y < p_floor_y + 0.03) {
				p[i].y = (real_t)(p_floor_y + 0.03);
				q[i].x = p[i].x + (q[i].x - p[i].x) * (real_t)0.5; // (it drags on the floor)
				q[i].z = p[i].z + (q[i].z - p[i].z) * (real_t)0.5;
			}
		}
	}
	p[0] = anchor;
	if (p_pin >= 0 && p_pin < n) {
		p[p_pin] = p_pin_pos;
	}
}

PackedVector3Array ClimbRopeSimNative::positions() const {
	PackedVector3Array r;
	r.resize((int)p.size());
	for (int i = 0; i < (int)p.size(); i++) {
		r[i] = p[i];
	}
	return r;
}

void ClimbRopeSimNative::set_positions(const PackedVector3Array &p_positions) {
	p.resize(p_positions.size());
	q.resize(p_positions.size());
	for (int i = 0; i < p_positions.size(); i++) {
		p[i] = p_positions[i];
		q[i] = p_positions[i];
	}
}

void ClimbRopeSimNative::set_bodies(const PackedInt64Array &p_ids, double p_segment_length) {
	bodies.clear();
	for (int i = 0; i < p_ids.size(); i++) {
		bodies.push_back((uint64_t)p_ids[i]);
	}
	body_half = p_segment_length * 0.5;
}

static RigidBody3D *body_of(uint64_t p_id) {
	return Object::cast_to<RigidBody3D>(ObjectDB::get_instance(p_id));
}

void ClimbRopeSimNative::sync_from_bodies() {
	int count = (int)bodies.size();
	if (count == 0) {
		return;
	}
	p.resize(count + 1);
	q.resize(count + 1);
	for (int i = 0; i < count; i++) {
		RigidBody3D *body = body_of(bodies[i]);
		if (body == nullptr) {
			continue;
		}
		Transform3D t = body->get_global_transform();
		Vector3 up_axis = t.basis.get_column(1);
		p[i] = t.origin + up_axis * (real_t)body_half;
		if (i == count - 1) {
			p[count] = t.origin - up_axis * (real_t)body_half;
		}
	}
	q = p;
}

void ClimbRopeSimNative::push_by(const Vector3 &p_feet, double p_radius, double p_accel, int p_held, int p_skip) {
	Vector3 a = p_feet + Vector3(0, 1, 0) * (real_t)0.4;
	Vector3 b = p_feet + Vector3(0, 1, 0) * (real_t)1.4;
	Vector3 ab = b - a;
	double ab2 = std::max((double)ab.length_squared(), 1e-9);
	for (int i = 0; i < (int)bodies.size(); i++) {
		if (p_held >= 0 && std::abs(i - p_held) <= p_skip) {
			continue; // (the segments the hands hold are not pushed)
		}
		RigidBody3D *body = body_of(bodies[i]);
		if (body == nullptr) {
			continue;
		}
		Vector3 at = body->get_global_position();
		double t = std::min(std::max((double)(at - a).dot(ab) / ab2, 0.0), 1.0);
		Vector3 away = at - (a + ab * (real_t)t);
		double distance = away.length();
		double depth = p_radius - distance;
		if (depth > 0.0) {
			// a gentle force out of the capsule, the stronger the deeper (an impulse threw the rope 25 m when the player stood on its line)
			Vector3 dir = distance > 0.05 ? away / (real_t)distance : Vector3((real_t)std::cos(i * 0.7), 0, (real_t)std::sin(i * 0.7));
			body->apply_central_force(dir * (real_t)(body->get_mass() * p_accel * std::min(depth / p_radius, 1.0)));
		}
	}
}

void ClimbRopeSimNative::wake_all() {
	for (uint64_t id : bodies) {
		RigidBody3D *body = body_of(id);
		if (body != nullptr) {
			body->set_sleeping(false);
		}
	}
}

bool ClimbRopeSimNative::any_awake() const {
	for (uint64_t id : bodies) {
		RigidBody3D *body = body_of(id);
		if (body != nullptr && !body->is_sleeping()) {
			return true;
		}
	}
	return false;
}

Dictionary ClimbRopeSimNative::nearest(const Vector3 &p_point) const {
	int best = 0;
	double best_distance = 1e30;
	Vector3 best_at = anchor;
	for (int i = 0; i + 1 < (int)p.size(); i++) {
		Vector3 d = p[i + 1] - p[i];
		double len2 = std::max((double)d.length_squared(), 1e-9);
		double t = std::min(std::max((double)(p_point - p[i]).dot(d) / len2, 0.0), 1.0);
		Vector3 at = p[i] + d * (real_t)t;
		double distance = at.distance_to(p_point);
		if (distance < best_distance) {
			best_distance = distance;
			best_at = at;
			best = t > 0.5 ? i + 1 : i;
		}
	}
	Dictionary r;
	r["index"] = best;
	r["position"] = best_at;
	r["distance"] = best_distance;
	return r;
}

Dictionary ClimbRopeSimNative::tube(double p_radius, int p_sides) const {
	int n = (int)p.size();
	int sides = std::max(p_sides, 3);
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedInt32Array indices;
	vertices.resize(n * sides);
	normals.resize(n * sides);
	for (int i = 0; i < n; i++) {
		Vector3 d = (p[std::min(i + 1, n - 1)] - p[std::max(i - 1, 0)]);
		d = d.length() > 1e-6 ? d.normalized() : Vector3(0, -1, 0);
		Vector3 ref = std::fabs((double)d.x) < 0.9 ? Vector3(1, 0, 0) : Vector3(0, 0, 1);
		Vector3 u = d.cross(ref).normalized();
		Vector3 v = d.cross(u).normalized();
		for (int s = 0; s < sides; s++) {
			double a = Math_TAU * (double)s / (double)sides;
			Vector3 radial = u * (real_t)std::cos(a) + v * (real_t)std::sin(a);
			vertices[i * sides + s] = p[i] + radial * (real_t)p_radius;
			normals[i * sides + s] = radial;
		}
	}
	for (int i = 0; i + 1 < n; i++) {
		for (int s = 0; s < sides; s++) {
			int a = i * sides + s;
			int b = i * sides + (s + 1) % sides;
			int c = (i + 1) * sides + s;
			int e = (i + 1) * sides + (s + 1) % sides;
			indices.push_back(a);
			indices.push_back(c);
			indices.push_back(b);
			indices.push_back(b);
			indices.push_back(c);
			indices.push_back(e);
		}
	}
	Dictionary r;
	r["vertices"] = vertices;
	r["normals"] = normals;
	r["indices"] = indices;
	return r;
}

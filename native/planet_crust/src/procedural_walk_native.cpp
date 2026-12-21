#include "procedural_walk_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>

#include <algorithm>
#include <map>
#include <cmath>
#include <vector>

using namespace godot;

void ProceduralWalkNative::_bind_methods() {
	ClassDB::bind_static_method("ProceduralWalkNative", D_METHOD("extract", "reference", "rig", "map", "options"), &ProceduralWalkNative::extract, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("ProceduralWalkNative", D_METHOD("generate", "profile", "rig", "map", "params"), &ProceduralWalkNative::generate, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("ProceduralWalkNative", D_METHOD("crouch_profile", "rig", "map", "params"), &ProceduralWalkNative::crouch_profile, DEFVAL(Dictionary()));
}

namespace {

constexpr double TAU_D = 6.283185307179586;

enum Role {
	HIPS, SPINE, SPINE1, SPINE2, NECK, HEAD,
	L_SHOULDER, L_ARM, L_FOREARM, L_HAND,
	R_SHOULDER, R_ARM, R_FOREARM, R_HAND,
	L_UPLEG, L_LEG, L_FOOT, L_TOE,
	R_UPLEG, R_LEG, R_FOOT, R_TOE,
	ROLE_COUNT
};

const char *ROLE_NAMES[ROLE_COUNT] = {
	"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head",
	"LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
	"RightShoulder", "RightArm", "RightForeArm", "RightHand",
	"LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase",
	"RightUpLeg", "RightLeg", "RightFoot", "RightToeBase"
};

bool is_ik_role(int r) { return r == L_UPLEG || r == L_LEG || r == R_UPLEG || r == R_LEG; }

// What the profile's rotation channels pose: every role except the two leg segments, which are solved.
bool is_rotation_role(int r) { return !is_ik_role(r); }

struct LegRoles {
	int up, leg, foot, toe;
};
const LegRoles LEGS[2] = { { L_UPLEG, L_LEG, L_FOOT, L_TOE }, { R_UPLEG, R_LEG, R_FOOT, R_TOE } };
const char *SIDE[2] = { "L", "R" };

Quaternion canonical(const Quaternion &q) {
	return q.w < 0 ? Quaternion(-q.x, -q.y, -q.z, -q.w) : q;
}

Vector3 rotation_vector(const Quaternion &p_q) {
	const Quaternion q = canonical(p_q.normalized());
	const Vector3 v(q.x, q.y, q.z);
	const double s = v.length();
	if (s < 1e-9) {
		return v * 2.0;
	}
	return v / s * (2.0 * std::atan2(s, (double)q.w));
}

Quaternion from_rotation_vector(const Vector3 &v) {
	const double a = v.length();
	if (a < 1e-9) {
		return Quaternion(v.x * 0.5, v.y * 0.5, v.z * 0.5, 1.0).normalized();
	}
	return Quaternion(v / a, a);
}

double twist_about(const Quaternion &p_t, const Vector3 &axis) {
	const Quaternion t = canonical(p_t);
	return 2.0 * std::atan2((double)(t.x * axis.x + t.y * axis.y + t.z * axis.z), (double)t.w);
}

Quaternion swing_to(const Vector3 &from, const Vector3 &to) {
	const Vector3 a = from.normalized(), b = to.normalized();
	if (a.dot(b) < -0.999999) {
		const Vector3 pivot = std::abs(a.x) < 0.9 ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		return Quaternion(a.cross(pivot).normalized(), Math_PI);
	}
	return Quaternion(a, b);
}

struct Rig {
	int n = 0;
	std::vector<int> parent;
	std::vector<Transform3D> rest_local, rest_global;
	std::vector<int> order;
	int role_bone[ROLE_COUNT];
	std::vector<String> bone_name;
	Vector3 left, up = Vector3(0, 1, 0), fwd;
	double leg_length = 0.0;

	Vector3 to_frame(const Vector3 &v) const { return Vector3(v.dot(left), v.dot(up), v.dot(fwd)); }
	Vector3 from_frame(const Vector3 &f) const { return left * f.x + up * f.y + fwd * f.z; }
	Quaternion rest_q(int b) const { return rest_local[b].basis.get_rotation_quaternion(); }
	Quaternion rest_global_q(int b) const { return rest_global[b].basis.get_rotation_quaternion(); }

	bool load(Skeleton3D *rig, const Dictionary &map, String &error) {
		if (!rig) {
			error = "no rig";
			return false;
		}
		n = rig->get_bone_count();
		parent.resize(n);
		rest_local.resize(n);
		rest_global.resize(n);
		bone_name.resize(n);
		for (int i = 0; i < n; ++i) {
			parent[i] = rig->get_bone_parent(i);
			rest_local[i] = rig->get_bone_rest(i);
			bone_name[i] = rig->get_bone_name(i);
		}
		std::vector<char> seen(n, 0);
		order.clear();
		for (int guard = 0; (int)order.size() < n && guard < n + 1; ++guard) {
			for (int i = 0; i < n; ++i) {
				if (!seen[i] && (parent[i] < 0 || seen[parent[i]])) {
					seen[i] = 1;
					order.push_back(i);
				}
			}
		}
		if ((int)order.size() != n) {
			error = "the rig's bone hierarchy is broken";
			return false;
		}
		for (int b : order) {
			rest_global[b] = parent[b] < 0 ? rest_local[b] : rest_global[parent[b]] * rest_local[b];
		}
		for (int r = 0; r < ROLE_COUNT; ++r) {
			role_bone[r] = -1;
			if (map.has(ROLE_NAMES[r])) {
				role_bone[r] = rig->find_bone(String(map[ROLE_NAMES[r]]));
			}
		}
		const int required[] = { HIPS, L_UPLEG, L_LEG, L_FOOT, R_UPLEG, R_LEG, R_FOOT };
		for (int r : required) {
			if (role_bone[r] < 0) {
				error = String("the map has no bone for ") + ROLE_NAMES[r];
				return false;
			}
		}
		for (const LegRoles &leg : LEGS) {
			if (parent[role_bone[leg.leg]] != role_bone[leg.up] || parent[role_bone[leg.foot]] != role_bone[leg.leg]) {
				error = "the legs are not direct thigh, shin, foot chains";
				return false;
			}
		}
		const Vector3 across = rest_global[role_bone[L_UPLEG]].origin - rest_global[role_bone[R_UPLEG]].origin;
		fwd = across.cross(up).normalized();
		left = up.cross(fwd);
		leg_length = 0.0;
		for (const LegRoles &leg : LEGS) {
			leg_length += rest_local[role_bone[leg.leg]].origin.length() + rest_local[role_bone[leg.foot]].origin.length();
		}
		leg_length *= 0.5;
		for (const LegRoles &leg : LEGS) {
			if (parent[role_bone[leg.up]] < 0 || rest_local[role_bone[leg.leg]].origin.length() < 1e-6 || rest_local[role_bone[leg.foot]].origin.length() < 1e-6) {
				error = "a leg segment has no length, or the thigh is the root bone";
				return false;
			}
		}
		if (leg_length <= 1e-6) {
			error = "the legs have no length";
			return false;
		}
		return true;
	}
};

// The reference clip: per bone the keys of its rotation and position tracks, sampled with a linear blend.
struct Track {
	std::vector<double> time;
	std::vector<Quaternion> rot;
	std::vector<Vector3> pos;
};

struct Clip {
	std::vector<Track> rot, pos;
	std::vector<char> has_rot, has_pos;
	double length = 0.0;
	bool cyclic = false;
	bool wraps = false; // the last key is a step before the end: the lap closes through the first key
	Quaternion unturn; // the whole pose turned about the up axis by this (identity unless `face_forward` found the clip facing another way)
	bool turned = false;

	void load(const Ref<Animation> &a, const Rig &rig) {
		rot.assign(rig.n, Track());
		pos.assign(rig.n, Track());
		has_rot.assign(rig.n, 0);
		has_pos.assign(rig.n, 0);
		length = a->get_length();
		for (int t = 0; t < a->get_track_count(); ++t) {
			const String name = a->track_get_path(t).get_concatenated_subnames();
			int bone = -1;
			for (int b = 0; b < rig.n; ++b) {
				if (rig.bone_name[b] == name) {
					bone = b;
					break;
				}
			}
			if (bone < 0) {
				continue;
			}
			const int type = a->track_get_type(t);
			if (type != Animation::TYPE_ROTATION_3D && type != Animation::TYPE_POSITION_3D) {
				continue;
			}
			Track &track = type == Animation::TYPE_ROTATION_3D ? rot[bone] : pos[bone];
			if (a->track_get_key_count(t) == 0 || !track.time.empty()) {
				continue; // an empty track, or a second track for the same bone: the first one is used
			}
			(type == Animation::TYPE_ROTATION_3D ? has_rot : has_pos)[bone] = 1;
			for (int k = 0; k < a->track_get_key_count(t); ++k) {
				track.time.push_back(a->track_get_key_time(t, k));
				if (type == Animation::TYPE_ROTATION_3D) {
					track.rot.push_back(Quaternion(a->track_get_key_value(t, k)));
				} else {
					track.pos.push_back(Vector3(a->track_get_key_value(t, k)));
				}
			}
		}
	}

	static int find(const Track &tr, double t) {
		const auto it = std::upper_bound(tr.time.begin(), tr.time.end(), t);
		return (int)(it - tr.time.begin()) - 1;
	}

	Quaternion rotation(const Track &tr, double t) const {
		const int i = find(tr, t);
		if (i < 0) {
			return tr.rot.front();
		}
		if (i >= (int)tr.time.size() - 1) {
			if (!wraps || t >= length) {
				return tr.rot.back();
			}
			Quaternion a = tr.rot.back(), b = tr.rot.front(); // between the last key and the first one of the next lap
			if (a.dot(b) < 0) {
				b = Quaternion(-b.x, -b.y, -b.z, -b.w);
			}
			return a.slerp(b, (t - tr.time.back()) / (length - tr.time.back()));
		}
		const double f = (t - tr.time[i]) / (tr.time[i + 1] - tr.time[i]);
		Quaternion a = tr.rot[i], b = tr.rot[i + 1];
		if (a.dot(b) < 0) {
			b = Quaternion(-b.x, -b.y, -b.z, -b.w);
		}
		return a.slerp(b, f);
	}

	Vector3 position(const Track &tr, double t) const {
		const int i = find(tr, t);
		if (i < 0) {
			return tr.pos.front();
		}
		if (i >= (int)tr.time.size() - 1) {
			if (!wraps || t >= length) {
				return tr.pos.back();
			}
			return tr.pos.back().lerp(tr.pos.front(), (t - tr.time.back()) / (length - tr.time.back()));
		}
		const double f = (t - tr.time[i]) / (tr.time[i + 1] - tr.time[i]);
		return tr.pos[i].lerp(tr.pos[i + 1], f);
	}

	// Global bone transforms at a time (a cyclic clip wraps).
	void pose(const Rig &rig, double t, std::vector<Transform3D> &g) const {
		if (cyclic && length > 0.0) {
			t = std::fmod(t, length);
			if (t < 0.0) {
				t += length;
			}
		}
		g.resize(rig.n);
		for (int b : rig.order) {
			Quaternion q = has_rot[b] ? rotation(rot[b], t) : rig.rest_q(b);
			const Vector3 p = has_pos[b] ? position(pos[b], t) : rig.rest_local[b].origin;
			const Transform3D local(Basis(q.normalized()), p);
			g[b] = rig.parent[b] < 0 ? local : g[rig.parent[b]] * local;
		}
		if (turned) {
			const Basis turn(unturn);
			for (Transform3D &t_g : g) {
				t_g = Transform3D(turn * t_g.basis, turn.xform(t_g.origin));
			}
		}
	}

	// A clip made facing another way (a pack clip faces the way its source video did) is turned about the up axis so the pelvis's mean heading is the rig's forward:
	// the generated walk then faces the same way whatever the reference faced.
	void face_forward(const Rig &rig, const std::vector<double> &times) {
		double side = 0.0, ahead = 0.0;
		std::vector<Transform3D> pose_g;
		turned = false;
		for (double t : times) {
			pose(rig, t, pose_g);
			const Quaternion delta = pose_g[rig.role_bone[HIPS]].basis.get_rotation_quaternion() * rig.rest_global_q(rig.role_bone[HIPS]).inverse();
			const Vector3 f = delta.xform(rig.fwd);
			side += f.dot(rig.left);
			ahead += f.dot(rig.fwd);
		}
		if (std::abs(side) + std::abs(ahead) < 1e-9) {
			return;
		}
		const double heading = std::atan2(side, ahead);
		if (std::abs(heading) < Math::deg_to_rad(2.0)) {
			return;
		}
		unturn = Quaternion(rig.up, -heading);
		turned = true;
	}
};

struct Channels {
	std::vector<String> names;
	std::vector<double> values;
	bool named = false;
	void add(const String &name, double v) {
		if (!named) {
			names.push_back(name);
		}
		values.push_back(v);
	}
	void add_vector(const String &name, const Vector3 &v) {
		add(name + String(".x"), v.x);
		add(name + String(".y"), v.y);
		add(name + String(".z"), v.z);
	}
};

// The thigh's and shin's turn about their own bone, left over once the bone points where the pelvis and the foot ask.
void leg_twists(const Rig &rig, const std::vector<Transform3D> &g, const LegRoles &leg, double &thigh, double &shin) {
	const int u = rig.role_bone[leg.up], l = rig.role_bone[leg.leg], f = rig.role_bone[leg.foot];
	const Vector3 hip = g[u].origin, knee = g[l].origin, ankle = g[f].origin;
	const Quaternion parent_q = g[rig.parent[u]].basis.get_rotation_quaternion();
	const Quaternion base_up = parent_q * rig.rest_q(u);
	const Vector3 axis_up = rig.rest_local[l].origin.normalized();
	const Quaternion swung_up = swing_to(base_up.xform(axis_up), knee - hip) * base_up;
	const Quaternion thigh_q = g[u].basis.get_rotation_quaternion();
	thigh = twist_about(swung_up.inverse() * thigh_q, axis_up);
	const Quaternion base_leg = thigh_q * rig.rest_q(l);
	const Vector3 axis_leg = rig.rest_local[f].origin.normalized();
	const Quaternion swung_leg = swing_to(base_leg.xform(axis_leg), ankle - knee) * base_leg;
	shin = twist_about(swung_leg.inverse() * g[l].basis.get_rotation_quaternion(), axis_leg);
}

// The same rotation as `v` (a rotation vector) written closest to the previous frame's, so a turn through 180 degrees stays a smooth curve.
Vector3 continue_from(const Vector3 &v, const Vector3 &previous) {
	const double a = v.length();
	if (a < 1e-9) {
		return v;
	}
	Vector3 best = v;
	for (int k = -1; k <= 1; k += 2) {
		const Vector3 alt = v * (1.0 + k * (2.0 * Math_PI) / a);
		if ((alt - previous).length_squared() < (best - previous).length_squared()) {
			best = alt;
		}
	}
	return best;
}

void measure(const Rig &rig, const std::vector<Transform3D> &g, Channels &out, double leg_length, const Channels *previous = nullptr) {
	out.values.clear();
	const int hips = rig.role_bone[HIPS];
	out.add_vector("Hips.p", rig.to_frame(g[hips].origin - rig.rest_global[hips].origin) / leg_length);
	for (int s = 0; s < 2; ++s) {
		const int foot = rig.role_bone[LEGS[s].foot];
		out.add_vector(String(SIDE[s]) + ".foot.p", rig.to_frame(g[foot].origin - rig.rest_global[foot].origin) / leg_length);
	}
	for (int r = 0; r < ROLE_COUNT; ++r) {
		const int b = rig.role_bone[r];
		if (b < 0 || !is_rotation_role(r)) {
			continue;
		}
		const Quaternion delta = g[b].basis.get_rotation_quaternion() * rig.rest_global_q(b).inverse();
		Vector3 turn = rig.to_frame(rotation_vector(delta));
		if (previous != nullptr) {
			const size_t at = out.values.size();
			turn = continue_from(turn, Vector3(previous->values[at], previous->values[at + 1], previous->values[at + 2]));
		}
		out.add_vector(String(ROLE_NAMES[r]) + ".r", turn);
	}
	for (int s = 0; s < 2; ++s) {
		const LegRoles &leg = LEGS[s];
		const Vector3 hip = g[rig.role_bone[leg.up]].origin, knee = g[rig.role_bone[leg.leg]].origin, ankle = g[rig.role_bone[leg.foot]].origin;
		const Vector3 u = (ankle - hip).normalized();
		Vector3 radial = (knee - hip) - u * (knee - hip).dot(u);
		Vector3 pole = radial.length() < 1e-4 ? rig.fwd : radial.normalized();
		out.add_vector(String(SIDE[s]) + ".knee.d", rig.to_frame(pole));
		double thigh, shin;
		leg_twists(rig, g, leg, thigh, shin);
		out.add(String(SIDE[s]) + ".thigh.t", thigh);
		out.add(String(SIDE[s]) + ".shin.t", shin);
	}
	out.named = true;
}

double fourier_value(const double *c, int harmonics, double phase) {
	double v = c[0];
	for (int k = 1; k <= harmonics; ++k) {
		const double a = TAU_D * k * phase;
		v += c[2 * k - 1] * std::cos(a) + c[2 * k] * std::sin(a);
	}
	return v;
}

struct Events {
	std::vector<double> strike[2], lift[2];
};

String group_of(const String &name) {
	if (name.ends_with(".x") || name.ends_with(".y") || name.ends_with(".z")) {
		return name.substr(0, name.length() - 2);
	}
	return name;
}

} // namespace

Dictionary ProceduralWalkNative::extract(const Ref<Animation> &p_reference, Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_options) {
	Dictionary result;
	Array messages;
	result["ok"] = false;
	result["messages"] = messages;
	Rig rig;
	String error;
	if (p_reference.is_null() || !rig.load(p_rig, p_map, error)) {
		messages.push_back(error.is_empty() ? String("no reference clip") : error);
		return result;
	}
	const int harmonics = std::max(2, (int)p_options.get("harmonics", 8));
	const int samples = std::max(4 * harmonics, (int)p_options.get("samples", 96));
	Clip clip;
	clip.load(p_reference, rig);
	const int hips = rig.role_bone[HIPS];
	if (!clip.has_rot[hips] || clip.rot[hips].time.size() < 8) {
		messages.push_back("the reference has no pelvis rotation keys");
		return result;
	}
	const Track &clock = clip.rot[hips];
	const Quaternion first = clock.rot.front(), last = clock.rot.back();
	const bool duplicate_end = clip.length > 0.0 && std::abs(clock.time.back() - clip.length) < 1e-4 && 1.0 - std::abs((double)first.dot(last)) < 1e-6;
	clip.wraps = !duplicate_end && p_reference->get_loop_mode() == Animation::LOOP_LINEAR && clip.length > clock.time.back() + 1e-4;
	clip.cyclic = duplicate_end || clip.wraps;
	std::vector<double> times = clock.time;
	if (duplicate_end) {
		times.pop_back();
	}
	clip.face_forward(rig, times);
	const int frames = (int)times.size();
	const double dt = (clock.time.back() - clock.time.front()) / (double)(clock.time.size() - 1);
	if (dt < 1e-5) {
		messages.push_back("the reference keys are not spread over time");
		return result;
	}

	// Foot heights per frame, then the planted state: the heel (ankle) or the toe is low.
	std::vector<double> ankle_y[2], toe_y[2];
	std::vector<Transform3D> g;
	for (int s = 0; s < 2; ++s) {
		ankle_y[s].resize(frames);
		toe_y[s].resize(frames);
	}
	bool have_toes = rig.role_bone[L_TOE] >= 0 && rig.role_bone[R_TOE] >= 0;
	for (int i = 0; i < frames; ++i) {
		clip.pose(rig, times[i], g);
		for (int s = 0; s < 2; ++s) {
			ankle_y[s][i] = g[rig.role_bone[LEGS[s].foot]].origin.dot(rig.up);
			toe_y[s][i] = have_toes ? g[rig.role_bone[LEGS[s].toe]].origin.dot(rig.up) : ankle_y[s][i];
		}
	}
	std::vector<double> planted[2];
	for (int s = 0; s < 2; ++s) {
		const double a_lo = *std::min_element(ankle_y[s].begin(), ankle_y[s].end()), a_hi = *std::max_element(ankle_y[s].begin(), ankle_y[s].end());
		const double t_lo = *std::min_element(toe_y[s].begin(), toe_y[s].end()), t_hi = *std::max_element(toe_y[s].begin(), toe_y[s].end());
		const double a_limit = a_lo + 0.25 * (a_hi - a_lo), t_limit = t_lo + 0.25 * (t_hi - t_lo);
		planted[s].resize(frames);
		for (int i = 0; i < frames; ++i) {
			planted[s][i] = std::min(ankle_y[s][i] - a_limit, toe_y[s][i] - t_limit);
		}
	}
	Events events;
	const int segments = clip.cyclic ? frames : frames - 1;
	for (int s = 0; s < 2; ++s) {
		for (int i = 0; i < segments; ++i) {
			const int j = (i + 1) % frames;
			const double p = planted[s][i], q = planted[s][j];
			const double span = (clip.cyclic && i == frames - 1) ? clip.length - times[i] : times[i + 1] - times[i];
			const double f = std::abs(p - q) < 1e-12 ? 0.0 : p / (p - q);
			double when = times[i] + f * span;
			if (clip.cyclic && when >= clip.length) {
				when -= clip.length;
			}
			if (p >= 0.0 && q < 0.0) {
				events.strike[s].push_back(when);
			} else if (p < 0.0 && q >= 0.0) {
				events.lift[s].push_back(when);
			}
		}
		std::sort(events.strike[s].begin(), events.strike[s].end());
		std::sort(events.lift[s].begin(), events.lift[s].end());
	}
	messages.push_back(String("contacts: left strikes ") + String::num_int64(events.strike[0].size()) + ", toe-offs " + String::num_int64(events.lift[0].size()) +
			", right strikes " + String::num_int64(events.strike[1].size()) + ", toe-offs " + String::num_int64(events.lift[1].size()) +
			(clip.cyclic ? " (the clip loops)" : " (the clip does not loop)"));
	if (events.strike[0].empty() || events.strike[1].empty() || events.lift[0].empty() || events.lift[1].empty()) {
		messages.push_back("a foot has no heel strike or toe-off: the contacts are ambiguous");
		return result;
	}
	if (events.strike[0].size() != events.lift[0].size() || events.strike[1].size() != events.lift[1].size() || events.strike[0].size() != events.strike[1].size()) {
		messages.push_back("the number of strikes and toe-offs differ between the feet");
	}

	// Candidate strides: from one left heel strike to the next.
	struct Stride {
		double start, end, cost;
	};
	std::vector<Stride> candidates;
	std::vector<double> left = events.strike[0];
	if (clip.cyclic) {
		left.push_back(left.front() + clip.length);
	}
	for (size_t k = 0; k + 1 < left.size(); ++k) {
		candidates.push_back({ left[k], left[k + 1], 0.0 });
	}
	if (candidates.empty()) {
		messages.push_back("fewer than two left heel strikes: no complete stride in the reference");
		return result;
	}
	std::vector<double> lengths;
	for (const Stride &c : candidates) {
		lengths.push_back(c.end - c.start);
	}
	std::sort(lengths.begin(), lengths.end());
	const double median = lengths[lengths.size() / 2];
	const double leg_length = rig.leg_length;
	Channels first_channels, end_channels;
	size_t best = 0;
	for (size_t k = 0; k < candidates.size(); ++k) {
		clip.pose(rig, candidates[k].start, g);
		measure(rig, g, first_channels, leg_length);
		clip.pose(rig, candidates[k].end, g);
		measure(rig, g, end_channels, leg_length);
		double cost = 0.0;
		for (size_t c = 0; c < first_channels.values.size(); ++c) {
			const double d = end_channels.values[c] - first_channels.values[c];
			cost += d * d;
		}
		const double rel = (candidates[k].end - candidates[k].start - median) / median;
		candidates[k].cost = cost + 0.5 * rel * rel;
		if (candidates[k].cost < candidates[best].cost) {
			best = k;
		}
	}
	const Stride stride = candidates[best];
	const double period = stride.end - stride.start;
	messages.push_back(String("stride ") + String::num(stride.start, 3) + " s to " + String::num(stride.end, 3) + " s (" + String::num(period, 3) + " s, " +
			String::num(120.0 / period, 1) + " steps/min), " + String::num_int64(candidates.size()) + " candidates");

	auto phase_of = [&](double when) {
		double f = std::fmod(when - stride.start, clip.cyclic ? clip.length : 1e9) / period;
		f = f - std::floor(f);
		return f;
	};
	auto in_stride = [&](double when, double &phase) {
		// A time inside [start, end) (a cyclic clip repeats every length).
		for (int wrap = -1; wrap <= 2; ++wrap) {
			const double w = when + (clip.cyclic ? wrap * clip.length : 0.0);
			if (w >= stride.start - 1e-9 && w < stride.end - 1e-9) {
				phase = (w - stride.start) / period;
				return true;
			}
			if (!clip.cyclic) {
				break;
			}
		}
		return false;
	};
	(void)phase_of;
	double strike_phase[2] = { 0.0, -1.0 }, lift_phase[2] = { -1.0, -1.0 };
	for (int s = 0; s < 2; ++s) {
		int count = 0;
		for (double when : events.strike[s]) {
			double ph;
			if (in_stride(when, ph)) {
				if (count == 0 || (s == 1 && std::abs(ph - 0.5) < std::abs(strike_phase[s] - 0.5))) {
					strike_phase[s] = s == 0 ? 0.0 : ph;
				}
				++count;
			}
		}
		if (count != 1) {
			messages.push_back(String("the ") + (s == 0 ? "left" : "right") + " foot has " + String::num_int64(count) + " heel strikes in the stride");
			if (count == 0) {
				return result;
			}
			if (count > 1) {
				messages.push_back("more than one heel strike per foot in the stride: the contacts are ambiguous");
				return result;
			}
		}
		// The toe-off that follows this foot's strike.
		double best_gap = 1e9;
		for (double when : events.lift[s]) {
			for (int wrap = 0; wrap <= (clip.cyclic ? 2 : 0); ++wrap) {
				const double w = when + wrap * clip.length;
				const double gap = (w - (stride.start + strike_phase[s] * period));
				if (gap > 0.0 && gap < best_gap) {
					best_gap = gap;
				}
			}
		}
		if (best_gap >= period) {
			messages.push_back(String("the ") + (s == 0 ? "left" : "right") + " foot has no toe-off after its heel strike in the stride");
			return result;
		}
		lift_phase[s] = std::fmod(strike_phase[s] + best_gap / period, 1.0);
	}

	// Sample the stride, make it periodic (the end-to-start difference is spread along it) and fit the harmonics.
	std::vector<Channels> sampled(samples);
	for (int j = 0; j < samples; ++j) {
		clip.pose(rig, stride.start + period * j / samples, g);
		measure(rig, g, sampled[j], leg_length, j > 0 ? &sampled[j - 1] : nullptr);
	}
	clip.pose(rig, stride.start, g);
	measure(rig, g, first_channels, leg_length, &sampled[0]);
	clip.pose(rig, stride.end, g);
	measure(rig, g, end_channels, leg_length, &sampled[samples - 1]);
	const std::vector<String> &names = first_channels.names;
	const int channel_count = (int)names.size();
	std::vector<double> seam(channel_count);
	for (int c = 0; c < channel_count; ++c) {
		seam[c] = end_channels.values[c] - first_channels.values[c];
	}
	Dictionary channels;
	std::vector<std::vector<double>> coefficients(channel_count, std::vector<double>(1 + 2 * harmonics, 0.0));
	for (int c = 0; c < channel_count; ++c) {
		std::vector<double> &co = coefficients[c];
		for (int j = 0; j < samples; ++j) {
			const double phase = (double)j / samples;
			const double v = sampled[j].values[c] - phase * seam[c];
			co[0] += v / samples;
			for (int k = 1; k <= harmonics; ++k) {
				co[2 * k - 1] += 2.0 * v * std::cos(TAU_D * k * phase) / samples;
				co[2 * k] += 2.0 * v * std::sin(TAU_D * k * phase) / samples;
			}
		}
		PackedFloat64Array packed;
		packed.resize(co.size());
		for (size_t i = 0; i < co.size(); ++i) {
			packed[i] = co[i];
		}
		channels[names[c]] = packed;
	}

	// The fit against every reference frame of the stride.
	Dictionary groups;
	double worst_position = 0.0, worst_rotation = 0.0;
	String worst_position_group, worst_rotation_group;
	double worst_position_time = 0.0, worst_rotation_time = 0.0;
	int checked = 0;
	Channels before = first_channels;
	for (double when = stride.start; when < stride.end - 1e-6; when += dt) {
		++checked;
		clip.pose(rig, when, g);
		Channels now;
		now.named = true;
		measure(rig, g, now, leg_length, &before);
		before = now;
		before.named = true;
		const double phase = (when - stride.start) / period;
		std::vector<double> sq(channel_count, 0.0);
		for (int c = 0; c < channel_count; ++c) {
			const double d = fourier_value(coefficients[c].data(), harmonics, phase) + phase * seam[c] - now.values[c];
			sq[c] = d;
		}
		for (int c = 0; c < channel_count; ++c) {
			const String group = group_of(names[c]);
			if (c + 2 < channel_count && group_of(names[c + 2]) == group && names[c].ends_with(".x")) {
				const double norm = std::sqrt(sq[c] * sq[c] + sq[c + 1] * sq[c + 1] + sq[c + 2] * sq[c + 2]);
				const bool position = group.ends_with(".p");
				const double shown = position ? norm * leg_length * 1000.0 : Math::rad_to_deg(norm);
				if (shown > (double)groups.get(group, 0.0)) {
					groups[group] = shown;
				}
				if (position && shown > worst_position) {
					worst_position = shown;
					worst_position_group = group;
					worst_position_time = when;
				}
				if (!position && !group.ends_with(".d") && shown > worst_rotation) {
					worst_rotation = shown;
					worst_rotation_group = group;
					worst_rotation_time = when;
				}
			} else if (group == names[c]) {
				const double shown = Math::rad_to_deg(std::abs(sq[c]));
				if (shown > (double)groups.get(group, 0.0)) {
					groups[group] = shown;
				}
				if (shown > worst_rotation) {
					worst_rotation = shown;
					worst_rotation_group = group;
					worst_rotation_time = when;
				}
			}
		}
	}
	double seam_position = 0.0, seam_rotation = 0.0;
	for (int c = 0; c + 2 < channel_count; ++c) {
		if (!names[c].ends_with(".x")) {
			continue;
		}
		const double norm = std::sqrt(seam[c] * seam[c] + seam[c + 1] * seam[c + 1] + seam[c + 2] * seam[c + 2]);
		if (group_of(names[c]).ends_with(".p")) {
			seam_position = std::max(seam_position, norm * leg_length * 1000.0);
		} else if (!group_of(names[c]).ends_with(".d")) {
			seam_rotation = std::max(seam_rotation, Math::rad_to_deg(norm));
		}
	}
	Dictionary fit;
	fit["frames_checked"] = checked;
	fit["worst_position_mm"] = worst_position;
	fit["worst_position_group"] = worst_position_group;
	fit["worst_position_time"] = worst_position_time - stride.start;
	fit["worst_rotation_deg"] = worst_rotation;
	fit["worst_rotation_group"] = worst_rotation_group;
	fit["worst_rotation_time"] = worst_rotation_time - stride.start;
	fit["seam_position_mm"] = seam_position;
	fit["seam_rotation_deg"] = seam_rotation;
	fit["groups"] = groups;

	// Rig measurements: the distance between the feet.
	const int lf = rig.role_bone[L_FOOT], rf = rig.role_bone[R_FOOT];
	const double rest_width = (rig.rest_global[lf].origin - rig.rest_global[rf].origin).dot(rig.left);
	const PackedFloat64Array &lx = channels["L.foot.p.x"], &rx = channels["R.foot.p.x"];
	const double width = rest_width + (lx[0] - rx[0]) * leg_length;

	PackedStringArray roles;
	for (int r = 0; r < ROLE_COUNT; ++r) {
		if (rig.role_bone[r] >= 0 && is_rotation_role(r)) {
			roles.push_back(ROLE_NAMES[r]);
		}
	}
	Dictionary contacts;
	contacts["left_heel_strike"] = strike_phase[0];
	contacts["left_toe_off"] = lift_phase[0];
	contacts["right_heel_strike"] = strike_phase[1];
	contacts["right_toe_off"] = lift_phase[1];
	result["ok"] = true;
	result["version"] = 1;
	result["period"] = period;
	result["cadence"] = 120.0 / period;
	result["harmonics"] = harmonics;
	result["leg_length"] = leg_length;
	result["step_width"] = width;
	result["contacts"] = contacts;
	result["channels"] = channels;
	result["roles"] = roles;
	result["fit"] = fit;
	result["reference_start"] = stride.start;
	result["reference_cyclic"] = clip.cyclic;
	result["candidates"] = (int)candidates.size();
	return result;
}

Ref<Animation> ProceduralWalkNative::generate(const Dictionary &p_profile, Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_params) {
	Ref<Animation> none;
	Rig rig;
	String error;
	if (!p_profile.has("channels") || !p_profile.has("period") || !rig.load(p_rig, p_map, error)) {
		if (!error.is_empty()) {
			ERR_PRINT("ProceduralWalkNative.generate: " + error);
		}
		return none;
	}
	const Dictionary channels = p_profile["channels"];
	const int harmonics = p_profile.get("harmonics", 8);
	const double leg_ratio = rig.leg_length / std::max(1e-6, (double)p_profile.get("leg_length", rig.leg_length));
	double period = p_profile["period"];
	const double cadence = p_params.get("cadence", 0.0);
	if (cadence > 1.0) {
		period = 120.0 / cadence;
	}
	const double fps = std::max(10.0, (double)p_params.get("fps", 60.0));
	const String skeleton_path = p_params.get("skeleton_path", "Skeleton3D");

	// Character traits: how much of a channel's swing about its mean to keep (1 = as fitted). Hip sway: the pelvis's side shift, yaw and roll;
	// torso twist: the spine's yaw; arm swing: the upper arms and forearms.
	std::vector<std::pair<String, double>> trait_scales;
	auto add_trait = [&](const char *key, std::initializer_list<const char *> names) {
		const double factor = p_params.get(key, 1.0);
		if (factor != 1.0) {
			for (const char *n : names) {
				trait_scales.emplace_back(String(n), factor);
			}
		}
	};
	add_trait("hip_sway", { "Hips.p.x", "Hips.r.y", "Hips.r.z" });
	add_trait("torso_twist", { "Spine.r.y", "Spine1.r.y", "Spine2.r.y" });
	add_trait("bounce", { "Hips.p.y" });
	add_trait("knee_drive", { "LeftFoot.p.y", "RightFoot.p.y", "L.foot.p.y", "R.foot.p.y" });
	add_trait("stride", { "L.foot.p.z", "R.foot.p.z" });
	add_trait("arm_swing", { "LeftArm.r.x", "LeftArm.r.y", "LeftArm.r.z", "LeftForeArm.r.x", "LeftForeArm.r.y", "LeftForeArm.r.z",
			"RightArm.r.x", "RightArm.r.y", "RightArm.r.z", "RightForeArm.r.x", "RightForeArm.r.y", "RightForeArm.r.z" });
	// The curves, looked up once.
	std::vector<std::vector<double>> store;
	auto channel = [&](const String &name) -> const double * {
		if (!channels.has(name)) {
			return nullptr;
		}
		const PackedFloat64Array a = channels[name];
		if ((int)a.size() < 1 + 2 * harmonics) {
			return nullptr;
		}
		store.emplace_back(a.ptr(), a.ptr() + a.size());
		for (const std::pair<String, double> &t : trait_scales) {
			if (t.first == name) {
				std::vector<double> &c = store.back();
				auto lowest = [&]() {
					double low = 1e30;
					for (int k = 0; k < 128; ++k) {
						low = std::min(low, fourier_value(c.data(), harmonics, k / 128.0));
					}
					return low;
				};
				const bool floor_bound = name.ends_with(".foot.p.y"); // (a foot's lowest point is the ground: scaling its lift must not sink the planted foot)
				const double before = floor_bound ? lowest() : 0.0;
				for (size_t i = 1; i < c.size(); ++i) {
					c[i] *= t.second;
				}
				if (floor_bound) {
					c[0] += before - lowest();
				}
			}
		}
		return store.back().data();
	};
	store.reserve(512);
	auto vector_channel = [&](const String &name, const double *out[3]) {
		out[0] = channel(name + String(".x"));
		out[1] = channel(name + String(".y"));
		out[2] = channel(name + String(".z"));
	};
	auto evaluate = [&](const double *c[3], double phase, const Vector3 &fallback) {
		if (!c[0] || !c[1] || !c[2]) {
			return fallback;
		}
		return Vector3(fourier_value(c[0], harmonics, phase), fourier_value(c[1], harmonics, phase), fourier_value(c[2], harmonics, phase));
	};
	const double *hips_p[3];
	vector_channel("Hips.p", hips_p);
	const double *foot_p[2][3], *knee_d[2][3], *thigh_t[2], *shin_t[2];
	for (int s = 0; s < 2; ++s) {
		vector_channel(String(SIDE[s]) + ".foot.p", foot_p[s]);
		vector_channel(String(SIDE[s]) + ".knee.d", knee_d[s]);
		thigh_t[s] = channel(String(SIDE[s]) + ".thigh.t");
		shin_t[s] = channel(String(SIDE[s]) + ".shin.t");
	}
	const double *rot_c[ROLE_COUNT][3];
	for (int r = 0; r < ROLE_COUNT; ++r) {
		rot_c[r][0] = rot_c[r][1] = rot_c[r][2] = nullptr;
		if (rig.role_bone[r] >= 0 && is_rotation_role(r)) {
			vector_channel(String(ROLE_NAMES[r]) + ".r", rot_c[r]);
		}
	}
	// The distance between the feet: the profile's, or the asked one (the ankles' lateral mean, metres).
	double half_shift = 0.0;
	if (p_params.has("step_width") && foot_p[0][0] && foot_p[1][0]) {
		const int lf = rig.role_bone[L_FOOT], rf = rig.role_bone[R_FOOT];
		const double rest_width = (rig.rest_global[lf].origin - rig.rest_global[rf].origin).dot(rig.left);
		const double current = rest_width + (foot_p[0][0][0] - foot_p[1][0][0]) * rig.leg_length;
		half_shift = (double)p_params["step_width"] * 0.5 - current * 0.5;
	}

	// Arm clearance: the whole arm (upper arm, forearm, hand) turns outward about the shoulder by this many degrees, so a bent elbow stays off the torso.
	const double clearance = Math::deg_to_rad((double)p_params.get("arm_clearance", 0.0));
	// Forearm tuck: the forearm and hand turn about the vertical toward the body's centre line, so the hands come back in after the elbows went out.
	const double tuck = Math::deg_to_rad((double)p_params.get("forearm_tuck", 0.0));
	// Forward lean: the spine and neck pitch forward by this many degrees at the top (shared along the chain; the head keeps most of its own pose).
	const double lean = Math::deg_to_rad((double)p_params.get("forward_lean", 0.0));
	const int count = std::max(4, (int)std::lround(period * fps));
	std::vector<char> driven(rig.n, 0);
	std::vector<std::vector<Quaternion>> rotation(rig.n);
	std::vector<Vector3> hips_position(count);
	std::vector<Transform3D> g(rig.n);
	std::vector<Quaternion> local_q(rig.n);
	std::vector<char> done(rig.n, 0);
	const int hips = rig.role_bone[HIPS];
	for (int frame = 0; frame < count; ++frame) {
		const double phase = (double)frame / count;
		std::fill(done.begin(), done.end(), 0);
		for (int b : rig.order) {
			if (done[b]) {
				continue;
			}
			const int p = rig.parent[b];
			const Transform3D parent_g = p < 0 ? Transform3D() : g[p];
			int role = -1;
			for (int r = 0; r < ROLE_COUNT; ++r) {
				if (rig.role_bone[r] == b) {
					role = r;
					break;
				}
			}
			if (role == L_UPLEG || role == R_UPLEG) {
				const int s = role == L_UPLEG ? 0 : 1;
				const int u = b, l = rig.role_bone[LEGS[s].leg], f = rig.role_bone[LEGS[s].foot];
				const Vector3 hip = parent_g.xform(rig.rest_local[u].origin);
				Vector3 ankle_offset = evaluate(foot_p[s], phase, Vector3()) * rig.leg_length;
				ankle_offset.x += s == 0 ? half_shift : -half_shift;
				const Vector3 ankle_target = rig.rest_global[f].origin + rig.from_frame(ankle_offset);
				const double l1 = rig.rest_local[l].origin.length(), l2 = rig.rest_local[f].origin.length();
				Vector3 to = ankle_target - hip;
				double d = to.length();
				const Vector3 axis = d > 1e-9 ? to / d : -rig.up;
				d = std::min(std::max(d, std::abs(l1 - l2) + 1e-4), (l1 + l2) * 0.9995);
				const double along = (l1 * l1 - l2 * l2 + d * d) / (2.0 * d);
				const double height = std::sqrt(std::max(0.0, l1 * l1 - along * along));
				Vector3 pole = rig.from_frame(evaluate(knee_d[s], phase, rig.to_frame(rig.fwd)));
				pole -= axis * pole.dot(axis);
				if (pole.length() < 1e-6) {
					pole = rig.fwd - axis * rig.fwd.dot(axis);
				}
				pole = pole.normalized();
				const Vector3 knee = hip + axis * along + pole * height;
				const Vector3 ankle = hip + axis * d;
				const Quaternion base_up = parent_g.basis.get_rotation_quaternion() * rig.rest_q(u);
				const Vector3 axis_up = rig.rest_local[l].origin.normalized();
				const double twist_up = thigh_t[s] ? fourier_value(thigh_t[s], harmonics, phase) : 0.0;
				const Quaternion thigh_q = (swing_to(base_up.xform(axis_up), knee - hip) * base_up * Quaternion(axis_up, twist_up)).normalized();
				const Vector3 knee_at = hip + thigh_q.xform(rig.rest_local[l].origin);
				const Quaternion base_leg = thigh_q * rig.rest_q(l);
				const Vector3 axis_leg = rig.rest_local[f].origin.normalized();
				const double twist_leg = shin_t[s] ? fourier_value(shin_t[s], harmonics, phase) : 0.0;
				const Quaternion shin_q = (swing_to(base_leg.xform(axis_leg), ankle - knee_at) * base_leg * Quaternion(axis_leg, twist_leg)).normalized();
				g[u] = Transform3D(Basis(thigh_q), hip);
				g[l] = Transform3D(Basis(shin_q), knee_at);
				const Vector3 ankle_at = knee_at + shin_q.xform(rig.rest_local[f].origin);
				// The foot: the profile's roll, from the solved ankle.
				Vector3 roll = evaluate(rot_c[LEGS[s].foot], phase, Vector3());
				const Quaternion foot_q = (from_rotation_vector(rig.from_frame(roll)) * rig.rest_global_q(f)).normalized();
				g[f] = Transform3D(Basis(foot_q), ankle_at);
				(void)ankle;
				const int bones[3] = { u, l, f };
				const Quaternion globals[3] = { thigh_q, shin_q, foot_q };
				for (int i = 0; i < 3; ++i) {
					const int pb = rig.parent[bones[i]];
					const Quaternion pq = i == 0 ? parent_g.basis.get_rotation_quaternion() : g[pb].basis.get_rotation_quaternion();
					if (rotation[bones[i]].empty()) {
						rotation[bones[i]].resize(count);
					}
					rotation[bones[i]][frame] = (pq.inverse() * globals[i]).normalized();
					driven[bones[i]] = 1;
					done[bones[i]] = 1;
				}
				continue;
			}
			if (role >= 0 && is_rotation_role(role) && rot_c[role][0] && role != LEGS[0].foot && role != LEGS[1].foot) {
				const Vector3 vec = rig.from_frame(evaluate(rot_c[role], phase, Vector3()));
				Quaternion global_q = (from_rotation_vector(vec) * rig.rest_global_q(b)).normalized();
				if (clearance != 0.0 && role >= L_ARM && role <= R_HAND && role != R_SHOULDER) {
					// Outward is the character's own side: the pelvis's turn from rest (a clip may face another way) carries the rig's axes along.
					const Quaternion facing = g[hips].basis.get_rotation_quaternion() * rig.rest_global_q(hips).inverse();
					const Vector3 axis = facing.xform(rig.fwd), side = facing.xform(rig.left), down = facing.xform(-rig.up);
					const double outward = Quaternion(axis, 1.0).xform(down).dot(side) > 0.0 ? 1.0 : -1.0;
					const bool left_arm = role <= L_HAND;
					global_q = (Quaternion(axis, (left_arm ? outward : -outward) * clearance) * global_q).normalized();
				}
				if (tuck != 0.0 && (role == L_FOREARM || role == L_HAND || role == R_FOREARM || role == R_HAND)) {
					const Quaternion facing = g[hips].basis.get_rotation_quaternion() * rig.rest_global_q(hips).inverse();
					const Vector3 up_now = facing.xform(rig.up), side = facing.xform(rig.left), fwd_now = facing.xform(rig.fwd);
					const bool left_arm = role == L_FOREARM || role == L_HAND;
					const double toward_left = Quaternion(up_now, 1.0).xform(fwd_now).dot(side) > 0.0 ? 1.0 : -1.0; // (the turn that swings the forearm toward the character's left)
					global_q = (Quaternion(up_now, (left_arm ? -toward_left : toward_left) * tuck) * global_q).normalized();
				}
				if (lean != 0.0 && (role == SPINE || role == SPINE1 || role == SPINE2 || role == NECK || role == HEAD)) {
					const double share = role == SPINE ? 0.4 : role == SPINE1 ? 0.7 : role == SPINE2 ? 1.0 : role == NECK ? 0.6 : 0.2;
					const Quaternion facing = g[hips].basis.get_rotation_quaternion() * rig.rest_global_q(hips).inverse();
					const Vector3 axis = facing.xform(rig.left), up_now = facing.xform(rig.up), fwd_now = facing.xform(rig.fwd);
					const double forward = Quaternion(axis, 1.0).xform(up_now).dot(fwd_now) > 0.0 ? 1.0 : -1.0;
					global_q = (Quaternion(axis, forward * lean * share) * global_q).normalized();
				}
				Vector3 origin = parent_g.xform(rig.rest_local[b].origin);
				if (role == HIPS) {
					origin = rig.rest_global[b].origin + rig.from_frame(evaluate(hips_p, phase, Vector3()) * rig.leg_length);
					hips_position[frame] = p < 0 ? origin : parent_g.affine_inverse().xform(origin);
				}
				g[b] = Transform3D(Basis(global_q), origin);
				if (rotation[b].empty()) {
					rotation[b].resize(count);
				}
				rotation[b][frame] = (parent_g.basis.get_rotation_quaternion().inverse() * global_q).normalized();
				driven[b] = 1;
				continue;
			}
			// A bone the profile does not drive stays in its rest pose under its parent.
			g[b] = parent_g * rig.rest_local[b];
		}
	}
	(void)leg_ratio;
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(period);
	anim->set_loop_mode(Animation::LOOP_LINEAR);
	for (int b = 0; b < rig.n; ++b) {
		if (!driven[b]) {
			continue;
		}
		const NodePath path(skeleton_path + String(":") + rig.bone_name[b]);
		if (b == hips) {
			const int pt = anim->add_track(Animation::TYPE_POSITION_3D);
			anim->track_set_path(pt, path);
			for (int i = 0; i < count; ++i) {
				anim->position_track_insert_key(pt, period * i / count, hips_position[i]);
			}
		}
		const int rt = anim->add_track(Animation::TYPE_ROTATION_3D);
		anim->track_set_path(rt, path);
		Quaternion previous;
		for (int i = 0; i < count; ++i) {
			Quaternion q = rotation[b][i];
			if (i > 0 && previous.dot(q) < 0) {
				q = Quaternion(-q.x, -q.y, -q.z, -q.w);
			}
			previous = q;
			anim->rotation_track_insert_key(rt, period * i / count, q);
		}
	}
	return anim;
}

// A crouched idle as a profile (the channels `generate` evaluates), made from the rig's own proportions and a few numbers. The channel layout is the walk's: two harmonics of the
// loop (period seconds): harmonic 1 is the slow weight shift and look about, harmonic 2 is the breath. Feet are planted all through (the legs are solved to them).
Dictionary ProceduralWalkNative::crouch_profile(Skeleton3D *p_rig, const Dictionary &p_map, const Dictionary &p_params) {
	Dictionary result;
	result["ok"] = false;
	Rig rig;
	String error;
	if (!rig.load(p_rig, p_map, error)) {
		result["messages"] = Array::make(error);
		return result;
	}
	const double period = std::max(2.0, (double)p_params.get("period", 8.0));
	// The styles: every number a crouch needs. "tactical": the arms held ready in front; "low": a deep, wide squat with one foot back, the head down, the hands hanging by the knees;
	// "rest": a wide deep squat with the torso well forward, the forearms resting on the knees and the hands draped over them (an idle between moves).
	struct Style {
		double drop, back, lean, stance_l, stagger_l, stance_r, stagger_r, toe_l, toe_r, hips_x, neck, head, head_yaw, breath;
		Vector3 knee_l, knee_r, upper_l, upper_r, fore_l, fore_r;
	};
	const String style_name = p_params.get("style", "tactical");
	Style st = { 0.22, 0.06, 16.0, 0.05, 0.10, 0.05, 0.10, 12.0, 12.0, 0.0, 7.0, 1.0, 0.0, 1.2,
			Vector3(0.25, 0, 1), Vector3(-0.25, 0, 1), Vector3(0.38, -0.80, 0.45), Vector3(-0.38, -0.80, 0.45), Vector3(-0.04, 0.12, 0.95), Vector3(0.04, 0.12, 0.95) };
	if (style_name == "low") {
		st = { 0.40, -0.04, 9.0, 0.02, 0.32, 0.09, 0.26, 8.0, 30.0, -0.01, 20.0, 34.0, 0.0, 1.2,
				Vector3(0.10, 0, 1), Vector3(-0.85, 0, 0.50), Vector3(0.30, -0.94, 0.04), Vector3(-0.30, -0.94, 0.10), Vector3(0.32, -0.88, 0.30), Vector3(-0.42, -0.68, 0.55) };
	} else if (style_name == "rest") {
		st = { 0.62, 0.27, 36.0, 0.20, 0.085, 0.20, 0.055, 22.0, 22.0, 0.0, 30.0, 16.0, 18.0, 1.6,
				Vector3(0.60, 0.30, 1), Vector3(-0.60, 0.30, 1), Vector3(0.45, -0.55, 0.70), Vector3(-0.45, -0.55, 0.70), Vector3(-0.05, -0.75, 0.65), Vector3(0.05, -0.75, 0.65) };
	} else if (style_name == "lunge") {
		// a low lunge: left foot forward and flat, the right knee dropped toward the floor, the torso pitched forward, the arms hanging loose ahead of the body, the head forward
		st = { 0.50, 0.02, 30.0, 0.05, 0.42, 0.07, 0.38, 8.0, 18.0, 0.0, 22.0, 18.0, 0.0, 1.4,
				Vector3(0.10, 0, 1), Vector3(-0.30, -0.35, 1), Vector3(0.22, -0.86, 0.38), Vector3(-0.30, -0.80, 0.50), Vector3(0.05, -0.55, 0.83), Vector3(-0.15, -0.75, 0.64) };
	}
	const double drop = p_params.get("drop", st.drop); // (the pelvis's drop, in leg lengths)
	const double back = p_params.get("back", st.back); // (the pelvis behind where the feet stand, in leg lengths)
	const double lean = Math::deg_to_rad((double)p_params.get("lean", st.lean)); // (the torso's forward pitch at the top)
	const double stance = p_params.get("stance", st.stance_l); // (each foot's lateral move outward from the rest stance, in leg lengths)
	const double breath = Math::deg_to_rad((double)p_params.get("breath", st.breath));
	const double sway = p_params.get("sway", 1.0);
	const double scan = Math::deg_to_rad((double)p_params.get("scan", 6.0));
	const int harmonics = 2;
	struct Series {
		double c[5] = { 0, 0, 0, 0, 0 };
	};
	std::map<String, Series> series;
	auto put = [&](const String &name, const Vector3 &mean) {
		series[name + String(".x")].c[0] = mean.x;
		series[name + String(".y")].c[0] = mean.y;
		series[name + String(".z")].c[0] = mean.z;
	};
	// a harmonic k of one axis: amplitude of cos and of sin
	auto wave = [&](const String &name, char axis, int k, double cos_amp, double sin_amp) {
		Series &s = series[name + String(".") + String::chr(axis)];
		s.c[2 * k - 1] += cos_amp;
		s.c[2 * k] += sin_amp;
	};
	auto frame_rot = [&](double pitch, double yaw, double roll) { return Vector3(pitch, yaw, roll); }; // (about the left axis: forward pitch; about up: yaw; about forward: roll)
	// pelvis
	put("Hips.p", Vector3(st.hips_x, -drop, -back));
	wave("Hips.p", 'x', 1, 0.0, 0.012 * sway);
	wave("Hips.p", 'y', 2, 0.0, 0.0015 * sway);
	put("Hips.r", frame_rot(lean * 0.35, 0.0, 0.0));
	wave("Hips.r", 'z', 1, 0.0, Math::deg_to_rad(1.4) * sway);
	// the torso: the pitch adds along the chain; the breath lifts the chest
	put("Spine.r", frame_rot(lean * 0.6, 0.0, 0.0));
	wave("Spine.r", 'z', 1, 0.0, -Math::deg_to_rad(0.9) * sway);
	put("Spine1.r", frame_rot(lean * 0.8, 0.0, 0.0));
	wave("Spine1.r", 'x', 2, 0.0, -breath * 0.5);
	put("Spine2.r", frame_rot(lean, 0.0, 0.0));
	wave("Spine2.r", 'x', 2, 0.0, -breath);
	// the neck and the head: how far down they look, where they face, and the slow look about
	const double yaw = Math::deg_to_rad(st.head_yaw);
	put("Neck.r", frame_rot(Math::deg_to_rad(st.neck), yaw * 0.5, 0.0));
	wave("Neck.r", 'y', 1, scan * 0.4, scan * 0.2);
	put("Head.r", frame_rot(Math::deg_to_rad(st.head), yaw, 0.0));
	wave("Head.r", 'y', 1, scan * 0.6, scan * 0.3);
	wave("Head.r", 'x', 2, 0.0, breath * 0.4);
	// the feet: planted, apart, one forward, toes out
	const int lf = rig.role_bone[L_FOOT], rf = rig.role_bone[R_FOOT];
	put("L.foot.p", Vector3(stance, 0.0, st.stagger_l));
	put("R.foot.p", Vector3(-st.stance_r - (stance - st.stance_l), 0.0, -st.stagger_r));
	put("LeftFoot.r", frame_rot(0.0, Math::deg_to_rad(st.toe_l), 0.0));
	put("RightFoot.r", frame_rot(0.0, -Math::deg_to_rad(st.toe_r), 0.0));
	put("L.knee.d", st.knee_l);
	put("R.knee.d", st.knee_r);
	// the arms: each bone aimed (the direction of the bone toward its child, in the character's frame: x left, y up, z forward)
	auto aim = [&](int bone, int child, const Vector3 &target_frame) {
		const Vector3 rest_dir = (rig.rest_global[child].origin - rig.rest_global[bone].origin).normalized();
		return rig.to_frame(rotation_vector(swing_to(rest_dir, rig.from_frame(target_frame.normalized()))));
	};
	for (int s = 0; s < 2; ++s) {
		const int arm = s == 0 ? L_ARM : R_ARM, fore = s == 0 ? L_FOREARM : R_FOREARM, hand = s == 0 ? L_HAND : R_HAND;
		const Vector3 upper = aim(rig.role_bone[arm], rig.role_bone[fore], s == 0 ? st.upper_l : st.upper_r);
		const Vector3 lower = aim(rig.role_bone[fore], rig.role_bone[hand], s == 0 ? st.fore_l : st.fore_r);
		put(String(ROLE_NAMES[arm]) + ".r", upper);
		put(String(ROLE_NAMES[fore]) + ".r", lower);
		put(String(ROLE_NAMES[hand]) + ".r", lower);
		wave(String(ROLE_NAMES[fore]) + ".r", 'x', 2, 0.0, breath * 0.3);
	}
	Dictionary channels;
	for (const std::pair<const String, Series> &entry : series) {
		PackedFloat64Array a;
		a.resize(1 + 2 * harmonics);
		for (int i = 0; i < 1 + 2 * harmonics; ++i) {
			a[i] = entry.second.c[i];
		}
		channels[entry.first] = a;
	}
	const double rest_width = (rig.rest_global[lf].origin - rig.rest_global[rf].origin).dot(rig.left);
	Dictionary contacts; // (both feet planted all through)
	contacts["left_heel_strike"] = 0.0;
	contacts["left_toe_off"] = 1.0;
	contacts["right_heel_strike"] = 0.0;
	contacts["right_toe_off"] = 1.0;
	result["ok"] = true;
	result["version"] = 1;
	result["period"] = period;
	result["cadence"] = 120.0 / period;
	result["harmonics"] = harmonics;
	result["leg_length"] = rig.leg_length;
	result["step_width"] = rest_width + 2.0 * stance * rig.leg_length;
	result["contacts"] = contacts;
	result["channels"] = channels;
	result["reference_start"] = 0.0;
	result["reference_cyclic"] = true;
	return result;
}
